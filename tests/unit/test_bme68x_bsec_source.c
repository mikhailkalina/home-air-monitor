// SPDX-License-Identifier: Apache-2.0
//
// bme68x_bsec_source -- Bosch's BSEC2 deciding when and how the BME68x
// measures, Bosch's Sensor API reading it -- over the fake bus and the BME680
// model, with BSEC's x86-64 Linux library linked (docs/adr/0020-bsec-iaq.md).
// Built only with HAC_BSEC: the library is not in this repository, so CI
// never runs this file. bme68x_bsec_status.c's mapping, which it relies on, is
// tested in every build (test_bme68x_bsec_status.c).
//
// What it proves: BSEC's heater profile and schedule reach the sensor's
// registers; BSEC is never called before its time and a late call is counted;
// BSEC's outputs come back as the sample with the statuses the ADR records,
// with no CO2 at all; failures look as they do in bme68x_source, and a
// measurement that failed is taken again; what BSEC learnt survives a second
// init() and, through the store, a restart, and BSEC goes on through a deep sleep as
// if there had been none; two sources do not share BSEC. Under
// the sensor manager, the way the firmware runs it, for simulated days.
//
// What it does not prove: anything about the air. The model hands back the
// gas resistance it is given, so BSEC's IAQ here is BSEC's answer to made-up
// numbers. Whether the index means anything on the board is the board's to
// show (docs/hardware/board_log.md, "BSEC on the board").

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "adp_clock_virtual.h"
#include "adp_i2c_fake.h"
#include "bme68x_bsec_limits.h"
#include "bme68x_bsec_source.h"
#include "bme68x_bsec_status.h"
#include "bme68x_limits.h"
#include "hac_test.h"
#include "i2c_models/bme680_model.h"
#include "scd4x_source.h"
#include "sensing/sensor_manager.h"

#ifndef HAC_BSEC
#error "test_bme68x_bsec_source.c needs a build with HAC_BSEC (tests/CMakeLists.txt)"
#endif

_Static_assert(sizeof(bme68x_bsec_kept_t) + sizeof(scd4x_kept_t) <= SENSOR_MANAGER_STATES_BYTES,
               "what the board's two sources go on with after a deep sleep must have room");

#define ADDR 0x77u
#define ALT_ADDR 0x76u
#define SOURCE_ID 2u

// BSEC 2.6.1.0's power-on conditioning with this configuration, and the
// profile it then keeps (seen on the host; the ADR, "Timing").
#define CONDITIONING_HEATER_C 380u
#define CONDITIONING_HEATER_MS 1000u
#define ULP_HEATER_C 400u
#define ULP_HEATER_MS 1943u
#define CONDITIONING_CALLS_MAX 2u  // each gives no reading, and BSEC calls again 3 s later
// The run-in's length where the conditioning burst raises the gas resistance as it
// does on the board (BURST_GAS): with its last reading the accuracy leaves 0.
#define READINGS_OF_THE_RUN_IN 4u

#define MINUTE_MS 60000u
#define HOUR_MS (60u * (uint64_t)MINUTE_MS)

// --- a log that remembers ----------------------------------------------------

#define LOG_LINES 128u
#define LOG_LINE_LEN 240u

typedef struct {
    port_log_t port;
    char lines[LOG_LINES][LOG_LINE_LEN];
    size_t count;
} capture_log_t;

static void capture_write(const port_log_t *self, log_level_t level, const char *tag,
                          const char *msg, const log_field_t *fields, size_t field_count)
{
    (void)level;
    capture_log_t *c = (capture_log_t *)self->impl;
    if (c->count >= LOG_LINES) {
        return;
    }
    char *line = c->lines[c->count++];
    size_t used = (size_t)snprintf(line, LOG_LINE_LEN, "%s: %s", tag, msg != NULL ? msg : "");
    for (size_t i = 0; i < field_count && used < LOG_LINE_LEN; i++) {
        const log_field_t *f = &fields[i];
        switch (f->kind) {
            case LOG_FIELD_STR:
                used +=
                    (size_t)snprintf(line + used, LOG_LINE_LEN - used, " %s=%s", f->key, f->v.str);
                break;
            case LOG_FIELD_U64:
                used += (size_t)snprintf(line + used, LOG_LINE_LEN - used, " %s=%llu", f->key,
                                         (unsigned long long)f->v.u64);
                break;
            case LOG_FIELD_I64:
                used += (size_t)snprintf(line + used, LOG_LINE_LEN - used, " %s=%lld", f->key,
                                         (long long)f->v.i64);
                break;
            case LOG_FIELD_BOOL:
                used += (size_t)snprintf(line + used, LOG_LINE_LEN - used, " %s=%s", f->key,
                                         f->v.b ? "true" : "false");
                break;
            case LOG_FIELD_F32:
            default:
                used += (size_t)snprintf(line + used, LOG_LINE_LEN - used, " %s=%.1f", f->key,
                                         (double)f->v.f32);
                break;
        }
    }
}

static int log_count(const capture_log_t *c, const char *needle)
{
    int n = 0;
    for (size_t i = 0; i < c->count; i++) {
        n += (strstr(c->lines[i], needle) != NULL) ? 1 : 0;
    }
    return n;
}

// With HAC_TEST_VERBOSE set, a test's log is printed: what BSEC did, for
// reading rather than checking.
static void log_dump(const capture_log_t *c, const char *test)
{
    if (getenv("HAC_TEST_VERBOSE") == NULL) {
        return;
    }
    printf("--- %s\n", test);
    for (size_t i = 0; i < c->count; i++) {
        printf("%s\n", c->lines[i]);
    }
}

static bool log_has(const capture_log_t *c, const char *a, const char *b)
{
    for (size_t i = 0; i < c->count; i++) {
        if (strstr(c->lines[i], a) != NULL && (b == NULL || strstr(c->lines[i], b) != NULL)) {
            return true;
        }
    }
    return false;
}

// --- the air ---------------------------------------------------------------------

// What a measurement finds of the one some seconds before it, as on the board
// (board_log.md, "BSEC's first reading after a start"): the heater's burst has
// left the sensor warmer, its humidity as much lower as that makes it, and the
// gas element's resistance higher.
#define BURST_FELT_MS 10000u
#define BURST_WARMTH_C 0.4f
#define BURST_HUMIDITY 0.976f
#define BURST_GAS 1.12f

// A room: steady temperature, humidity and pressure, gas resistance with a
// little noise, and -- between `polluted_from_ms` and `polluted_until_ms` --
// at 40 %, as a burst of VOCs would leave it.
typedef struct {
    bme680_model_reading_t base;
    uint32_t noise;
    uint64_t polluted_from_ms;
    uint64_t polluted_until_ms;
    bool measured;
    uint64_t measured_at_ms;  // the last time
} room_t;

static float noise(room_t *room)
{
    room->noise = room->noise * 1664525u + 1013904223u;
    return (float)(room->noise >> 8) / 16777216.0f - 0.5f;  // -0.5 .. 0.5
}

static void reading_from_room(void *ctx, uint64_t at_ms, bme680_model_reading_t *out)
{
    room_t *room = (room_t *)ctx;
    *out = room->base;
    out->gas_resistance_ohm *= 1.0f + 0.05f * noise(room);
    if (at_ms >= room->polluted_from_ms && at_ms < room->polluted_until_ms) {
        out->gas_resistance_ohm *= 0.4f;
    }
    if (room->measured && at_ms - room->measured_at_ms < BURST_FELT_MS) {
        out->temperature_c += BURST_WARMTH_C;
        out->humidity_rh *= BURST_HUMIDITY;
        out->gas_resistance_ohm *= BURST_GAS;
    }
    room->measured = true;
    room->measured_at_ms = at_ms;
}

// --- the rig ---------------------------------------------------------------------

// The store, as NVS is: the last record saved, or an error to give.
typedef struct {
    port_storage_t port;
    bme68x_bsec_record_t kept;
    bool has;
    hal_status_t result;  // of every call, if not HAL_OK
    uint32_t loads;
    uint32_t saves;
} fake_store_t;

static hal_status_t store_load(port_storage_t *self, const char *key, void *record, size_t size)
{
    fake_store_t *store = (fake_store_t *)self->impl;
    HAC_CHECK(strcmp(key, BME68X_BSEC_STATE_KEY) == 0);
    store->loads++;
    if (store->result != HAL_OK) {
        return store->result;
    }
    if (!store->has || size != sizeof store->kept) {
        return HAL_ERR_NOT_FOUND;
    }
    memcpy(record, &store->kept, size);
    return HAL_OK;
}

static hal_status_t store_save(port_storage_t *self, const char *key, const void *record,
                               size_t size)
{
    fake_store_t *store = (fake_store_t *)self->impl;
    HAC_CHECK(strcmp(key, BME68X_BSEC_STATE_KEY) == 0);
    store->saves++;
    if (store->result != HAL_OK) {
        return store->result;
    }
    HAC_CHECK_EQ_INT((int)size, (int)sizeof store->kept);
    memcpy(&store->kept, record, sizeof store->kept);
    store->has = true;
    return HAL_OK;
}

typedef struct {
    bme680_model_t sensor;
    room_t room;
    bme68x_bsec_source_t source;
    sensor_source_t *src;
} unit_t;

typedef struct {
    adp_clock_virtual_t clock;
    adp_i2c_fake_t bus;
    capture_log_t log;
    fake_store_t store;  // unit a's
    unit_t a;            // at ADDR
    unit_t b;            // at ALT_ADDR, for the test of two
} rig_t;

static rig_t g_rig;  // large -- two BSEC instances -- and every test makes one

static void source_make(rig_t *r, unit_t *u, uint8_t addr, uint8_t id)
{
    const bme68x_bsec_source_config_t cfg = {
        .bus = adp_i2c_fake_port(&r->bus),
        .clock = adp_clock_virtual_port(&r->clock),
        .log = &r->log.port,
        .address = addr,
        .id = id,
        .storage = (id == SOURCE_ID) ? &r->store.port : NULL,
    };
    (void)bme68x_bsec_source_setup(&u->source, &cfg);
    u->src = &u->source.port;
}

static void unit_make(rig_t *r, unit_t *u, uint8_t addr, uint8_t id)
{
    bme680_model_init(&u->sensor, 0u);
    u->room = (room_t){
        .base = {.temperature_c = 24.3f,
                 .humidity_rh = 51.7f,
                 .pressure_hpa = 998.4f,
                 .gas_resistance_ohm = 87000.0f},
        .noise = 12345u + addr,
        .polluted_from_ms = UINT64_MAX,
        .polluted_until_ms = UINT64_MAX,
    };
    bme680_model_set_reading(&u->sensor, reading_from_room, &u->room);
    (void)adp_i2c_fake_attach(&r->bus, addr, bme680_model_port(&u->sensor));
    source_make(r, u, addr, id);
}

// Everything but the store, as a boot finds it.
static void rig_boot(rig_t *r)
{
    adp_clock_virtual_init(&r->clock, 1.0);
    memset(&r->bus, 0, sizeof r->bus);
    adp_i2c_fake_init(&r->bus, &r->clock);
    memset(&r->log, 0, sizeof r->log);
    r->log.port.write = capture_write;
    r->log.port.impl = &r->log;
    unit_make(r, &r->a, ADDR, SOURCE_ID);
}

static rig_t *rig_make(void)
{
    rig_t *r = &g_rig;
    memset(r, 0, sizeof *r);
    r->store.port = (port_storage_t){.kv_get = store_load, .kv_set = store_save, .impl = &r->store};
    rig_boot(r);
    return r;
}

static void advance(rig_t *r, uint64_t ms)
{
    adp_clock_virtual_advance(&r->clock, ms);
}

static uint64_t now_of(rig_t *r)
{
    return r->clock.now_ms;
}

// Waits what ready_in_ms() asks and reads, until the source answers
// something other than "not yet".
static hal_status_t read_when_ready(rig_t *r, sensor_source_t *src, sensor_sample_t *out)
{
    hal_status_t status = HAL_ERR_NOT_READY;
    for (unsigned attempt = 0; attempt < 16u && status == HAL_ERR_NOT_READY; attempt++) {
        const uint32_t wait = src->ready_in_ms(src);
        advance(r, wait > 0u ? wait : 1u);
        status = src->read(src, out);
    }
    return status;
}

static bool is_the_room_s(const sensor_sample_t *s, const room_t *room)
{
    return s->temperature_c.status == VAL_OK && s->humidity_rh.status == VAL_OK &&
           fabsf(s->temperature_c.value - room->base.temperature_c) < 0.05f &&
           fabsf(s->humidity_rh.value - room->base.humidity_rh) < 0.2f;
}

// The sensor manager over the rig's sources, as the firmware composes it.
typedef struct {
    sensor_manager_t mgr;
    air_sample_t air;
    // What the IAQ field said, first to last.
    bool saw_iaq_warmup, saw_iaq_unreliable, saw_iaq_ok, iaq_ok_after_warmup;
    bool saw_gas_warmup, saw_gas_ok;
    bool saw_co2;
    uint32_t polls;
    uint32_t stalls;  // polls after which the loop was held
} run_t;

static run_t g_run;

static void manager_make(rig_t *r, run_t *run, unit_t *u)
{
    memset(run, 0, sizeof *run);
    const sensor_manager_config_t cfg = sensor_manager_config_default();
    sensor_manager_init(&run->mgr, adp_clock_virtual_port(&r->clock), NULL, &cfg);
    HAC_CHECK_EQ_INT(sensor_manager_add(&run->mgr, u->src, HAC_BSEC_PERIOD_MS), HAL_OK);
    memset(&run->air, 0, sizeof(run->air));
}

// Polls the manager at its deadlines for `ms`, holding the loop `stall_ms`
// longer every `stall_every` polls -- as the firmware's event loop is held by
// a refresh of the panel.
static void manager_run(rig_t *r, run_t *run, uint64_t ms, uint32_t stall_every, uint64_t stall_ms)
{
    const uint64_t end = now_of(r) + ms;
    while (now_of(r) < end) {
        const uint64_t due = sensor_manager_poll(&run->mgr, &run->air);
        run->polls++;
        const measurement_f32_t *iaq = &run->air.iaq;
        if (iaq->status == VAL_WARMUP) {
            run->saw_iaq_warmup = true;
            run->saw_iaq_unreliable = run->saw_iaq_unreliable || iaq->accuracy == ACC_UNRELIABLE;
        }
        if (iaq->status == VAL_OK) {
            run->iaq_ok_after_warmup = run->iaq_ok_after_warmup || run->saw_iaq_warmup;
            run->saw_iaq_ok = true;
        }
        run->saw_gas_warmup =
            run->saw_gas_warmup || run->air.gas_resistance_ohm.status == VAL_WARMUP;
        run->saw_gas_ok = run->saw_gas_ok || run->air.gas_resistance_ohm.status == VAL_OK;
        run->saw_co2 = run->saw_co2 || run->air.co2_ppm.status != VAL_UNAVAILABLE;

        uint64_t next = (due > now_of(r)) ? due : now_of(r) + 1u;
        if (stall_every != 0u && run->polls % stall_every == 0u) {
            next += stall_ms;
            run->stalls++;
        }
        advance(r, next - now_of(r));
    }
}

static bool all_five_error(const sensor_sample_t *s)
{
    return s->temperature_c.status == VAL_ERROR && s->humidity_rh.status == VAL_ERROR &&
           s->pressure_hpa.status == VAL_ERROR && s->gas_resistance_ohm.status == VAL_ERROR &&
           s->iaq.status == VAL_ERROR;
}

// What gas_wait_0 holds, as a duration (BME680 datasheet 5.3.3.3).
static uint32_t gas_wait_ms(const bme680_model_t *m)
{
    static const uint32_t FACTOR[] = {1u, 4u, 16u, 64u};
    const uint8_t v = bme680_model_peek(m, BME680_MODEL_REG_GAS_WAIT_0);
    return (uint32_t)(v & 0x3Fu) * FACTOR[v >> 6];
}

// --- capabilities and init ---------------------------------------------------------

static void it_claims_iaq_and_never_co2(void)
{
    rig_t *r = rig_make();
    const sensor_caps_t caps = r->a.src->caps;
    HAC_CHECK((caps & SENS_CAP_IAQ) != 0u);
    HAC_CHECK((caps & SENS_CAP_TEMPERATURE) != 0u);
    HAC_CHECK((caps & SENS_CAP_HUMIDITY) != 0u);
    HAC_CHECK((caps & SENS_CAP_PRESSURE) != 0u);
    HAC_CHECK((caps & SENS_CAP_GAS_RES) != 0u);
    HAC_CHECK((caps & SENS_CAP_CO2) == 0u);  // requirements 4.1: eCO2 is not CO2
    HAC_CHECK((caps & SENS_CAP_VOC) == 0u);
    HAC_CHECK(strcmp(r->a.src->name, "bme68x_bsec") == 0);
}

static void init_names_bsec_its_configuration_and_a_fresh_state(void)
{
    rig_t *r = rig_make();
    HAC_CHECK_EQ_INT(r->a.src->init(r->a.src), HAL_OK);
    HAC_CHECK(log_has(&r->log, "sensor ready", "bsec=2.6.1.0"));
    HAC_CHECK(log_has(&r->log, "sensor ready", "config=" HAC_BSEC_TEST_CONFIG_NAME));
    HAC_CHECK(log_has(&r->log, "sensor ready", "variant=BME680"));
    HAC_CHECK(log_has(&r->log, "sensor ready", "state=fresh"));
    HAC_CHECK_EQ_INT((int)r->store.loads, 1);  // nothing stored yet, which is no failure
    HAC_CHECK_EQ_INT(log_count(&r->log, "stored BSEC state"), 0);
    HAC_CHECK_EQ_INT(log_count(&r->log, "calibration ("), 5);
}

static void an_absent_sensor_fails_init_and_bsec_is_not_started(void)
{
    rig_t *r = rig_make();
    r->a.sensor.faults.nack_address = 1000u;
    HAC_CHECK_EQ_INT(r->a.src->init(r->a.src), HAL_ERR_NOT_FOUND);
    HAC_CHECK(!r->a.source.bsec_started);
    HAC_CHECK(log_has(&r->log, "sensor not usable", "step=init"));
}

static void setup_refuses_a_missing_bus_or_clock(void)
{
    bme68x_bsec_source_t s;
    bme68x_bsec_source_config_t cfg = {0};
    HAC_CHECK_EQ_INT(bme68x_bsec_source_setup(&s, &cfg), HAL_ERR_INVALID_ARG);
    HAC_CHECK_EQ_INT(bme68x_bsec_source_setup(NULL, &cfg), HAL_ERR_INVALID_ARG);
    HAC_CHECK_EQ_INT(bme68x_bsec_source_setup(&s, NULL), HAL_ERR_INVALID_ARG);
}

// --- BSEC's schedule ------------------------------------------------------------

static void before_start_nothing_touches_the_sensor(void)
{
    rig_t *r = rig_make();
    HAC_CHECK_EQ_INT(r->a.src->init(r->a.src), HAL_OK);
    const uint32_t calls = r->a.sensor.stats.calls;
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(r->a.src->read(r->a.src, &s), HAL_ERR_NOT_READY);
    HAC_CHECK_EQ_INT(r->a.src->ready_in_ms(r->a.src), 0);
    HAC_CHECK_EQ_INT((int)r->a.sensor.stats.calls, (int)calls);
    HAC_CHECK_EQ_INT((int)r->a.source.kept.measurements, 0);
}

static void the_first_measurement_is_bsec_s_conditioning_profile(void)
{
    rig_t *r = rig_make();
    HAC_CHECK_EQ_INT(r->a.src->init(r->a.src), HAL_OK);
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_OK);

    HAC_CHECK_EQ_INT((int)r->a.source.kept.measurements, 1);
    HAC_CHECK(r->a.sensor.measuring);
    // The heater's target and time, as BSEC asked, in the sensor's registers:
    // the target as Bosch's code encodes it for 25 C ambient, the time as
    // the sensor's 6-bit-and-multiplier register can hold 1000 ms.
    HAC_CHECK_EQ_INT(bme680_model_peek(&r->a.sensor, BME680_MODEL_REG_RES_HEAT_0),
                     bme680_model_res_heat(&r->a.sensor.calibration, CONDITIONING_HEATER_C,
                                           HAC_BME68X_HEATER_AMBIENT_C));
    HAC_CHECK(gas_wait_ms(&r->a.sensor) <= CONDITIONING_HEATER_MS);
    HAC_CHECK(gas_wait_ms(&r->a.sensor) >= CONDITIONING_HEATER_MS - 16u);
    HAC_CHECK(log_has(&r->log, "heater profile", "heater_c=380 heater_ms=1000"));

    // Collected when the heater's second and the conversions are done, and not
    // before. It gives no reading; that comes with one of BSEC's next calls.
    const uint32_t wait = r->a.src->ready_in_ms(r->a.src);
    HAC_CHECK(wait > CONDITIONING_HEATER_MS);
    HAC_CHECK(wait < CONDITIONING_HEATER_MS + 100u);
    advance(r, wait);
    sensor_sample_t s;
    memset(&s, 0xA5, sizeof s);
    const sensor_sample_t untouched = s;
    HAC_CHECK_EQ_INT(r->a.src->read(r->a.src, &s), HAL_ERR_NOT_READY);
    HAC_CHECK(memcmp(&s, &untouched, sizeof s) == 0);
    HAC_CHECK(!r->a.source.measuring);
    HAC_CHECK(r->a.src->ready_in_ms(r->a.src) <= 3000u);

    HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);
    HAC_CHECK(r->a.source.kept.measurements <= CONDITIONING_CALLS_MAX + 1u);
    HAC_CHECK(now_of(r) < 10000u);
    HAC_CHECK_EQ_INT((int)r->a.sensor.stats.early_reads, 0);
    HAC_CHECK_EQ_INT((int)r->a.sensor.stats.ignored_writes, 0);
}

static void the_first_reading_after_a_start_is_the_room_s(void)
{
    rig_t *r = rig_make();
    HAC_CHECK_EQ_INT(r->a.src->init(r->a.src), HAL_OK);
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_OK);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);
    HAC_CHECK(r->a.source.kept.measurements > 1u);  // the heater ran before it
    HAC_CHECK(is_the_room_s(&s, &r->a.room));
    HAC_CHECK_EQ_F32(s.pressure_hpa.value, r->a.room.base.pressure_hpa, 0.05f);
    HAC_CHECK_EQ_INT(s.temperature_c.source_id, SOURCE_ID);

    // The ones after it are of their own measurements: the room warms.
    r->a.room.base.temperature_c += 2.0f;
    HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);
    HAC_CHECK(is_the_room_s(&s, &r->a.room));

    // Started over in another air: this start's first measurement, not the
    // last one's.
    r->a.room.base.temperature_c -= 5.0f;
    r->a.room.base.humidity_rh += 10.0f;
    advance(r, MINUTE_MS);
    HAC_CHECK_EQ_INT(r->a.src->init(r->a.src), HAL_OK);
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_OK);
    HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);
    HAC_CHECK(is_the_room_s(&s, &r->a.room));
}

static void a_first_measurement_that_failed_leaves_it_to_the_next(void)
{
    rig_t *r = rig_make();
    HAC_CHECK_EQ_INT(r->a.src->init(r->a.src), HAL_OK);
    r->a.sensor.faults.nack_address = 1u;
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_ERR_NOT_FOUND);
    advance(r, 5000u);
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_OK);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);
    HAC_CHECK(is_the_room_s(&s, &r->a.room));
}

static void after_a_reading_it_waits_for_bsec_s_next_call(void)
{
    rig_t *r = rig_make();
    HAC_CHECK_EQ_INT(r->a.src->init(r->a.src), HAL_OK);
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_OK);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);

    // Counted from the call, not from the reading some two seconds after it.
    const uint64_t call = r->a.source.measured_at_ms;
    HAC_CHECK(now_of(r) > call + ULP_HEATER_MS);
    HAC_CHECK_EQ_U64(r->a.source.kept.next_call_ms, call + HAC_BSEC_PERIOD_MS);
    HAC_CHECK_EQ_U64(r->a.src->ready_in_ms(r->a.src), call + HAC_BSEC_PERIOD_MS - now_of(r));
}

static void bsec_is_never_called_before_its_time(void)
{
    rig_t *r = rig_make();
    HAC_CHECK_EQ_INT(r->a.src->init(r->a.src), HAL_OK);
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_OK);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);
    const uint32_t measurements = r->a.source.kept.measurements;

    // A start() and reads a millisecond before BSEC's time: nothing happens.
    advance(r, r->a.src->ready_in_ms(r->a.src) - 1u);
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_OK);
    HAC_CHECK_EQ_INT(r->a.src->read(r->a.src, &s), HAL_ERR_NOT_READY);
    HAC_CHECK_EQ_INT((int)r->a.source.kept.measurements, (int)measurements);
    HAC_CHECK_EQ_INT(r->a.src->ready_in_ms(r->a.src), 1);

    // At it, read() makes the call and starts the measurement.
    advance(r, 1u);
    HAC_CHECK_EQ_INT(r->a.src->read(r->a.src, &s), HAL_ERR_NOT_READY);
    HAC_CHECK_EQ_INT((int)r->a.source.kept.measurements, (int)measurements + 1);
    HAC_CHECK_EQ_INT((int)r->a.source.kept.late_calls, 0);
    HAC_CHECK_EQ_INT(log_count(&r->log, "BSEC called late"), 0);
}

static void a_late_call_is_counted_and_logged_with_how_late(void)
{
    rig_t *r = rig_make();
    HAC_CHECK_EQ_INT(r->a.src->init(r->a.src), HAL_OK);
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_OK);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);

    // Within BSEC's 6.25 %: not late.
    advance(r, r->a.src->ready_in_ms(r->a.src) + 18000u);
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_OK);
    HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);
    HAC_CHECK_EQ_INT((int)r->a.source.kept.late_calls, 0);

    // Beyond it: answered, measured, counted.
    const uint32_t measurements = r->a.source.kept.measurements;
    advance(r, r->a.src->ready_in_ms(r->a.src) + 19000u);
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_OK);
    HAC_CHECK_EQ_INT((int)r->a.source.kept.measurements, (int)measurements + 1);
    HAC_CHECK_EQ_INT((int)r->a.source.kept.late_calls, 1);
    HAC_CHECK(log_has(&r->log, "BSEC called late", "late_ms=19000"));
    HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);
    HAC_CHECK(s.temperature_c.status == VAL_OK);
}

// --- what comes back -----------------------------------------------------------

static void under_the_manager_iaq_warms_up_and_then_reads(void)
{
    rig_t *r = rig_make();
    run_t *run = &g_run;
    manager_make(r, run, &r->a);
    // Clean air, then an hour of VOCs, then clean again.
    r->a.room.polluted_from_ms = 20u * HOUR_MS;
    r->a.room.polluted_until_ms = 21u * HOUR_MS;
    manager_run(r, run, 48u * HOUR_MS, 0u, 0u);

    const bme68x_bsec_source_t *s = &r->a.source;
    // One measurement per BSEC period, every call on time.
    const uint32_t periods = (uint32_t)(48u * HOUR_MS / HAC_BSEC_PERIOD_MS);
    HAC_CHECK(s->kept.measurements >= periods);
    HAC_CHECK(s->kept.measurements <= periods + CONDITIONING_CALLS_MAX);
    HAC_CHECK_EQ_INT((int)s->kept.late_calls, 0);
    HAC_CHECK_EQ_INT((int)r->a.sensor.stats.early_reads, 0);
    HAC_CHECK_EQ_INT((int)r->a.sensor.stats.ignored_writes, 0);

    // IAQ: a warm-up first, then a reading, carrying BSEC's accuracy on the
    // core's scale.
    HAC_CHECK(run->saw_iaq_warmup);
    HAC_CHECK(run->saw_iaq_unreliable);
    HAC_CHECK_EQ_INT(run->air.iaq.accuracy, bme68x_bsec_iaq_accuracy(s->kept.iaq_accuracy));
    HAC_CHECK(run->iaq_ok_after_warmup);
    HAC_CHECK(log_has(&r->log, "iaq accuracy", "to=low"));
    HAC_CHECK(s->kept.iaq_accuracy >= 1u);
    // The burst moved it.
    HAC_CHECK(log_has(&r->log, "iaq accuracy", "to=medium"));

    // Gas: warming up until BSEC's run-in is done, then a reading.
    HAC_CHECK(run->saw_gas_warmup);
    HAC_CHECK(run->saw_gas_ok);
    HAC_CHECK(s->kept.stabilized && s->kept.run_in_done);

    // BSEC settled on its ultra-low-power profile.
    HAC_CHECK(log_has(&r->log, "heater profile", "heater_c=400 heater_ms=1943"));
    HAC_CHECK_EQ_INT(s->kept.heater_temp_c, ULP_HEATER_C);
    HAC_CHECK_EQ_INT(s->kept.heater_dur_ms, ULP_HEATER_MS);

    // Never CO2, whatever BSEC estimates.
    HAC_CHECK(!run->saw_co2);
    HAC_CHECK(run->air.voc_index.status == VAL_UNAVAILABLE);

    // Temperature and humidity are BSEC's heat-compensated values: at a
    // measurement every 300 s it finds no heat of the sensor's own to take off.
    // Pressure is the sensor's.
    HAC_CHECK(run->air.temperature_c.status == VAL_OK);
    HAC_CHECK_EQ_F32(run->air.temperature_c.value, r->a.room.base.temperature_c, 0.1f);
    HAC_CHECK(run->air.humidity_rh.status == VAL_OK);
    HAC_CHECK_EQ_F32(run->air.humidity_rh.value, r->a.room.base.humidity_rh, 0.5f);
    HAC_CHECK_EQ_F32(run->air.pressure_hpa.value, r->a.room.base.pressure_hpa, 0.05f);
    HAC_CHECK_EQ_INT(run->air.iaq.source_id, SOURCE_ID);
    log_dump(&r->log, __func__);
}

static void a_loop_held_by_full_refreshes_is_never_late(void)
{
    rig_t *r = rig_make();
    run_t *run = &g_run;
    manager_make(r, run, &r->a);
    // Every other poll held for 3.7 s, twice what a full refresh takes (ADR
    // 0035): far more often than the panel is ever refreshed.
    manager_run(r, run, 24u * HOUR_MS, 2u, 3700u);

    HAC_CHECK(run->stalls > 100u);
    HAC_CHECK_EQ_INT((int)r->a.source.kept.late_calls, 0);
    HAC_CHECK_EQ_INT(log_count(&r->log, "BSEC called late"), 0);
    HAC_CHECK(run->iaq_ok_after_warmup);
}

static void gas_the_sensor_did_not_mark_valid_takes_iaq_with_it(void)
{
    rig_t *r = rig_make();
    HAC_CHECK_EQ_INT(r->a.src->init(r->a.src), HAL_OK);
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_OK);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);
    r->a.sensor.faults.gas_invalid = true;
    HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);
    HAC_CHECK(s.gas_resistance_ohm.status == VAL_ERROR);
    HAC_CHECK(s.iaq.status == VAL_ERROR);
    HAC_CHECK(s.temperature_c.status == VAL_OK);
    HAC_CHECK(s.humidity_rh.status == VAL_OK);
    HAC_CHECK(s.pressure_hpa.status == VAL_OK);
    HAC_CHECK(s.co2_ppm.status == VAL_UNAVAILABLE);
    HAC_CHECK(log_has(&r->log, "gas not measured", "gas_valid=false"));
}

static void a_temperature_outside_the_range_is_not_handed_to_bsec(void)
{
    rig_t *r = rig_make();
    HAC_CHECK_EQ_INT(r->a.src->init(r->a.src), HAL_OK);
    r->a.room.base.temperature_c = 86.0f;
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_OK);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);
    HAC_CHECK(all_five_error(&s));
    HAC_CHECK(s.co2_ppm.status == VAL_UNAVAILABLE);
    // BSEC saw nothing to judge.
    HAC_CHECK(!r->a.source.kept.have_accuracy);
}

// --- failures ------------------------------------------------------------------

static void a_sensor_that_stops_answering_is_not_found_and_logged_once(void)
{
    rig_t *r = rig_make();
    HAC_CHECK_EQ_INT(r->a.src->init(r->a.src), HAL_OK);
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_OK);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);

    r->a.sensor.faults.nack_address = 1000u;
    for (int i = 0; i < 3; i++) {
        advance(r, r->a.src->ready_in_ms(r->a.src));
        HAC_CHECK_EQ_INT(r->a.src->read(r->a.src, &s), HAL_ERR_NOT_FOUND);
        HAC_CHECK(all_five_error(&s));
    }
    HAC_CHECK_EQ_INT(log_count(&r->log, "read failed"), 1);
}

static void a_measurement_that_failed_is_taken_again_while_bsec_would_have_it(void)
{
    rig_t *r = rig_make();
    HAC_CHECK_EQ_INT(r->a.src->init(r->a.src), HAL_OK);
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_OK);
    sensor_sample_t s;
    for (unsigned i = 1u; i < READINGS_OF_THE_RUN_IN; i++) {
        HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);
    }
    const bme68x_bsec_source_t *source = &r->a.source;
    const uint8_t accuracy = source->kept.iaq_accuracy;
    HAC_CHECK_EQ_INT(accuracy, 0);

    // The bus fails at BSEC's call for the last of them, and works again five
    // seconds later.
    advance(r, r->a.src->ready_in_ms(r->a.src));
    r->a.sensor.faults.nack_address = 1u;
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_ERR_NOT_FOUND);
    const uint64_t next_call = source->kept.next_call_ms;
    advance(r, 5000u);
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_OK);
    HAC_CHECK(source->measuring);
    HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);
    HAC_CHECK(s.temperature_c.status == VAL_OK);
    HAC_CHECK(source->kept.iaq_accuracy > accuracy);  // BSEC took it for the one it wanted
    HAC_CHECK_EQ_INT(source->kept.heater_temp_c, ULP_HEATER_C);
    HAC_CHECK_EQ_U64(source->kept.next_call_ms, next_call);  // its schedule as it was
    HAC_CHECK_EQ_INT(log_count(&r->log, "BSEC warned"), 0);

    // Collected: a start() before BSEC's next call measures nothing more.
    const uint32_t measurements = source->kept.measurements;
    advance(r, 1000u);
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_OK);
    HAC_CHECK_EQ_INT((int)source->kept.measurements, (int)measurements);

    // Later than BSEC tolerates, the measurement is given up.
    advance(r, r->a.src->ready_in_ms(r->a.src));
    r->a.sensor.faults.nack_address = 1u;
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_ERR_NOT_FOUND);
    advance(r, HAC_BSEC_LATE_TOLERANCE_MS + 1u);
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_OK);
    HAC_CHECK(!source->measuring);
}

static void a_measurement_that_never_ends_is_a_timeout_not_a_hang(void)
{
    rig_t *r = rig_make();
    HAC_CHECK_EQ_INT(r->a.src->init(r->a.src), HAL_OK);
    r->a.sensor.faults.overrun_ms = BME680_MODEL_NEVER;
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_OK);
    sensor_sample_t s;
    hal_status_t status = HAL_ERR_NOT_READY;
    for (int i = 0; i < 40 && status == HAL_ERR_NOT_READY; i++) {
        advance(r, r->a.src->ready_in_ms(r->a.src) + 1u);
        status = r->a.src->read(r->a.src, &s);
    }
    HAC_CHECK_EQ_INT(status, HAL_ERR_TIMEOUT);
    HAC_CHECK(all_five_error(&s));
    HAC_CHECK(log_has(&r->log, "read failed", "step=measurement_overdue"));
}

// --- what BSEC has learnt --------------------------------------------------------

static void init_again_keeps_what_bsec_learnt_since_boot(void)
{
    rig_t *r = rig_make();
    run_t *run = &g_run;
    manager_make(r, run, &r->a);
    manager_run(r, run, 20u * MINUTE_MS, 0u, 0u);
    HAC_CHECK(r->a.source.kept.iaq_accuracy >= 1u);
    const uint8_t accuracy = r->a.source.kept.iaq_accuracy;

    // The sensor unplugged and back: a power cycle, and the manager's init().
    bme680_model_power_cycle(&r->a.sensor, now_of(r));
    advance(r, 30000u);
    r->log.count = 0u;
    HAC_CHECK_EQ_INT(r->a.src->init(r->a.src), HAL_OK);
    HAC_CHECK(log_has(&r->log, "sensor ready", "state=kept_since_boot"));
    HAC_CHECK_EQ_INT(log_count(&r->log, "calibration ("), 0);  // logged once per boot
    HAC_CHECK_EQ_INT((int)r->store.loads, 1);                  // the store's is older

    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_OK);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);
    HAC_CHECK(r->a.source.kept.have_accuracy);
    HAC_CHECK_EQ_INT(r->a.source.kept.iaq_accuracy, accuracy);
    HAC_CHECK(s.iaq.status == VAL_WARMUP);
    HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);
    HAC_CHECK(s.iaq.status == VAL_OK);
    log_dump(&r->log, __func__);
}

// 2026-12-23T12:00:00Z.
#define A_WALL_TIME_MS 1798027200000ull

// `hours` of a room whose air is polluted for one of them, until BSEC has seen
// both ends of its scale; the state is stored on the way.
static void learn(rig_t *r, run_t *run, uint64_t hours)
{
    adp_clock_virtual_set_wall(&r->clock, A_WALL_TIME_MS);
    manager_make(r, run, &r->a);
    r->a.room.polluted_from_ms = 20u * HOUR_MS;
    r->a.room.polluted_until_ms = 21u * HOUR_MS;
    manager_run(r, run, hours * HOUR_MS, 0u, 0u);
}

// The board off for `off_ms` and on again, its first reading taken. The wall
// clock runs on meanwhile, or comes back unset.
static void restart(rig_t *r, uint64_t off_ms, bool wall_kept, sensor_sample_t *s)
{
    const port_clock_t *clock = adp_clock_virtual_port(&r->clock);
    const uint64_t wall_ms = clock->wall_ms(clock);
    rig_boot(r);
    if (wall_kept) {
        adp_clock_virtual_set_wall(&r->clock, wall_ms + off_ms);
    }
    HAC_CHECK_EQ_INT(r->a.src->init(r->a.src), HAL_OK);
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_OK);
    HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, s), HAL_OK);
    HAC_CHECK(now_of(r) < 10000u);
}

static void bsec_s_state_is_stored_once_an_hour(void)
{
    rig_t *r = rig_make();
    run_t *run = &g_run;
    adp_clock_virtual_set_wall(&r->clock, A_WALL_TIME_MS);
    manager_make(r, run, &r->a);
    manager_run(r, run, HAC_BSEC_STATE_SAVE_INTERVAL_MS - 1u, 0u, 0u);
    HAC_CHECK_EQ_INT((int)r->store.saves, 0);
    manager_run(r, run, HAC_BSEC_PERIOD_MS, 0u, 0u);
    HAC_CHECK_EQ_INT((int)r->store.saves, 1);
    manager_run(r, run, 24u * HOUR_MS, 0u, 0u);
    HAC_CHECK((int)r->store.saves >= 23 && (int)r->store.saves <= 25);

    HAC_CHECK(strcmp(r->store.kept.config, HAC_BSEC_TEST_CONFIG_NAME) == 0);
    HAC_CHECK_EQ_INT((int)r->store.kept.state_len, (int)HAC_BSEC_STATE_BYTES);
    HAC_CHECK_EQ_U64(r->store.kept.wall_ms, A_WALL_TIME_MS + (uint64_t)r->store.kept.bsec_ms);
    HAC_CHECK(log_has(&r->log, "BSEC state saved", "accuracy=low"));
}

static void a_restart_keeps_what_bsec_learnt(void)
{
    rig_t *r = rig_make();
    learn(r, &g_run, 48u);
    const uint8_t accuracy = r->a.source.kept.iaq_accuracy;
    HAC_CHECK(accuracy >= 2u);
    const int64_t bsec_ms = (int64_t)now_of(r);

    // Off for ten minutes: at the first reading, seconds after the boot, BSEC has
    // no run-in to repeat.
    sensor_sample_t s;
    restart(r, 10u * MINUTE_MS, true, &s);
    HAC_CHECK(log_has(&r->log, "sensor ready", "state=restored"));
    HAC_CHECK(r->a.source.kept.run_in_done);
    HAC_CHECK(is_the_room_s(&s, &r->a.room));
    HAC_CHECK_EQ_INT(log_count(&r->log, "BSEC called late"), 0);
    // Its gas resistance is not the room's, right after the heater's burst, so
    // neither is its IAQ.
    HAC_CHECK(s.gas_resistance_ohm.status == VAL_WARMUP);
    HAC_CHECK(s.iaq.status == VAL_WARMUP);
    HAC_CHECK_EQ_INT(s.iaq.accuracy, ACC_UNRELIABLE);
    // BSEC's time went on by those ten minutes, though the clock began at 0.
    HAC_CHECK(r->a.source.kept.bsec_ahead_ms == bsec_ms + (int64_t)(10u * MINUTE_MS));

    // And on: its next call is a period after this one, on the clock's time.
    HAC_CHECK_EQ_U64(r->a.source.kept.next_call_ms,
                     r->a.source.measured_at_ms + HAC_BSEC_PERIOD_MS);
    HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);
    HAC_CHECK(s.gas_resistance_ohm.status == VAL_OK);
    HAC_CHECK(s.iaq.status == VAL_OK);
    HAC_CHECK(!measurement_low_accuracy(&s.iaq));

    // The burst's gas, beyond what BSEC had seen, took the accuracy down to
    // medium; it is back with the third reading, as on the board.
    HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);
    HAC_CHECK_EQ_INT(r->a.source.kept.iaq_accuracy, accuracy);
    HAC_CHECK_EQ_INT((int)r->a.source.kept.late_calls, 0);

    // A second restart, before anything was stored again: still from the first.
    restart(r, 10u * MINUTE_MS, true, &s);
    HAC_CHECK(r->a.source.kept.run_in_done);
    HAC_CHECK(r->a.source.kept.iaq_accuracy >= 2u);
}

static void after_a_long_gap_or_one_of_unknown_length_bsec_runs_in_again(void)
{
    // Four days off, by a wall clock that knows it; then a wall clock that lost
    // its time. What was learnt is kept for after the run-in.
    for (int known = 0; known < 2; known++) {
        rig_t *r = rig_make();
        learn(r, &g_run, 48u);
        const uint8_t accuracy = r->a.source.kept.iaq_accuracy;
        sensor_sample_t s;
        restart(r, 96u * HOUR_MS, known == 1, &s);
        HAC_CHECK(log_has(&r->log, "sensor ready", "state=restored"));
        HAC_CHECK(!r->a.source.kept.run_in_done);
        HAC_CHECK(s.iaq.status == VAL_WARMUP);
        for (unsigned i = 1u; i < READINGS_OF_THE_RUN_IN; i++) {
            HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);
        }
        HAC_CHECK(r->a.source.kept.run_in_done);
        HAC_CHECK_EQ_INT(r->a.source.kept.iaq_accuracy, accuracy);
    }
}

static void a_wall_clock_that_was_not_set_or_went_back_tells_no_gap(void)
{
    for (int set = 0; set < 2; set++) {
        rig_t *r = rig_make();
        learn(r, &g_run, 2u);
        r->store.kept.wall_ms = (set == 0) ? 0u : r->store.kept.wall_ms + 24u * HOUR_MS;
        sensor_sample_t s;
        restart(r, 0u, true, &s);
        HAC_CHECK(r->a.source.kept.bsec_ahead_ms == 0);
        HAC_CHECK(!r->a.source.kept.run_in_done);
    }
}

static void a_state_of_another_configuration_is_not_used(void)
{
    // BSEC itself would take it.
    rig_t *r = rig_make();
    learn(r, &g_run, 48u);
    memcpy(r->store.kept.config, "bme680_iaq_33v_3s_4d", sizeof "bme680_iaq_33v_3s_4d");
    sensor_sample_t s;
    restart(r, 0u, true, &s);
    HAC_CHECK(log_has(&r->log, "stored BSEC state is not this configuration's",
                      "stored_config=bme680_iaq_33v_3s_4d"));
    HAC_CHECK(log_has(&r->log, "sensor ready", "state=fresh"));
    HAC_CHECK_EQ_INT(r->a.source.kept.iaq_accuracy, 0);
    HAC_CHECK(r->a.source.kept.bsec_ahead_ms == 0);

    // Nor a name without an end, nor a length beyond the record's.
    learn(r, &g_run, 2u);
    memset(r->store.kept.config, 'x', sizeof r->store.kept.config);
    restart(r, 0u, true, &s);
    HAC_CHECK(log_has(&r->log, "stored BSEC state is not this configuration's",
                      "stored_config=xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx stored_bytes="));
    learn(r, &g_run, 2u);
    r->store.kept.state_len = HAC_BSEC_STATE_BYTES + 1u;
    restart(r, 0u, true, &s);
    HAC_CHECK(
        log_has(&r->log, "stored BSEC state is not this configuration's", "stored_bytes=181"));
}

static void a_state_bsec_refuses_starts_it_afresh(void)
{
    rig_t *r = rig_make();
    learn(r, &g_run, 48u);
    r->store.kept.state[HAC_BSEC_STATE_BYTES / 2u] ^= 0x5Au;
    sensor_sample_t s;
    restart(r, 0u, true, &s);
    HAC_CHECK(log_has(&r->log, "BSEC state not taken", "step=bsec_set_state"));
    HAC_CHECK(log_has(&r->log, "sensor ready", "state=fresh"));
    HAC_CHECK_EQ_INT(r->a.source.kept.iaq_accuracy, 0);
    HAC_CHECK(r->a.source.kept.bsec_ahead_ms == 0);
}

static void a_store_that_fails_is_logged_and_costs_only_the_state(void)
{
    rig_t *r = rig_make();
    r->store.result = HAL_ERR_IO;
    run_t *run = &g_run;
    manager_make(r, run, &r->a);
    manager_run(r, run, 3u * HOUR_MS + MINUTE_MS, 0u, 0u);
    HAC_CHECK(log_has(&r->log, "stored BSEC state not read", "step=load"));
    HAC_CHECK(log_has(&r->log, "sensor ready", "state=fresh"));
    HAC_CHECK_EQ_INT(log_count(&r->log, "BSEC state not saved"), (int)r->store.saves);
    HAC_CHECK((int)r->store.saves >= 2 && (int)r->store.saves <= 3);  // not at every reading
    HAC_CHECK(run->air.iaq.status == VAL_OK);
}

// --- deep sleep ------------------------------------------------------------------

#define READINGS_IN_A_DAY (24u * (unsigned)(HOUR_MS / HAC_BSEC_PERIOD_MS))
#define A_WAKE_MS 1000u  // awake this long before BSEC's call

static bool the_same_sample(const sensor_sample_t *a, const sensor_sample_t *b)
{
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        const measurement_f32_t *x = &a->by_quantity[q];
        const measurement_f32_t *y = &b->by_quantity[q];
        if (memcmp(&x->value, &y->value, sizeof x->value) != 0 || x->status != y->status ||
            x->ts_ms != y->ts_ms || x->source_id != y->source_id || x->accuracy != y->accuracy) {
            return false;
        }
    }
    return true;
}

// The board asleep and awake again: nothing left of the source in memory, and
// BSEC's instance at another address than it was.
static void sleep_and_wake(rig_t *r, uint64_t ms)
{
    static uint8_t state[2048];
    size_t size = sizeof state;
    HAC_CHECK_EQ_INT(r->a.src->suspend(r->a.src, state, &size), HAL_OK);
    advance(r, ms);

    bme68x_bsec_source_t *const was = (bme68x_bsec_source_t *)r->a.src->impl;
    memset(was, 0xA5, sizeof *was);
    unit_t *const moved = &r->b;
    if (was == &r->a.source) {
        source_make(r, moved, ADDR, SOURCE_ID);
        r->a.src = moved->src;
    } else {
        source_make(r, &r->a, ADDR, SOURCE_ID);
    }
    HAC_CHECK_EQ_INT(r->a.src->resume(r->a.src, state, size), HAL_OK);
}

static void a_day_with_a_sleep_after_every_reading_reads_as_one_without(void)
{
    static sensor_sample_t awake[READINGS_IN_A_DAY];
    for (int sleeping = 0; sleeping < 2; sleeping++) {
        rig_t *r = rig_make();
        r->a.room.polluted_from_ms = 10u * HOUR_MS;
        r->a.room.polluted_until_ms = 11u * HOUR_MS;
        HAC_CHECK_EQ_INT(r->a.src->init(r->a.src), HAL_OK);
        HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_OK);
        for (unsigned i = 0u; i < READINGS_IN_A_DAY; i++) {
            sensor_sample_t s;
            HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);
            if (sleeping == 0) {
                awake[i] = s;
                continue;
            }
            HAC_CHECK(the_same_sample(&awake[i], &s));
            const uint32_t transfers = r->bus.transfers;
            sleep_and_wake(r, r->a.src->ready_in_ms(r->a.src) - A_WAKE_MS);
            HAC_CHECK_EQ_INT((int)(r->bus.transfers - transfers), 0);  // the sensor's own rest
        }
        HAC_CHECK_EQ_INT((int)r->a.sensor.stats.soft_resets, 1);  // init's
        HAC_CHECK_EQ_INT(log_count(&r->log, "BSEC called late"), 0);
    }
}

static void asleep_or_awake_bsec_s_state_is_stored_once_an_hour(void)
{
    rig_t *r = rig_make();
    HAC_CHECK_EQ_INT(r->a.src->init(r->a.src), HAL_OK);
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_OK);
    for (unsigned i = 0u; i < READINGS_IN_A_DAY; i++) {
        sensor_sample_t s;
        HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);
        sleep_and_wake(r, r->a.src->ready_in_ms(r->a.src) - A_WAKE_MS);
    }
    HAC_CHECK((int)r->store.saves >= 22 && (int)r->store.saves <= 24);
    HAC_CHECK_EQ_INT((int)r->store.loads, 1);
}

// After a restart BSEC's time is ahead of the clock's, and stays so through a sleep:
// a call at the clock's time alone would be days early.
static void a_sleep_after_a_restart_keeps_bsec_s_time(void)
{
    rig_t *r = rig_make();
    learn(r, &g_run, 48u);
    sensor_sample_t s;
    restart(r, 10u * MINUTE_MS, true, &s);
    const int64_t ahead_ms = r->a.source.kept.bsec_ahead_ms;
    HAC_CHECK(ahead_ms > (int64_t)(48u * HOUR_MS));
    sleep_and_wake(r, r->a.src->ready_in_ms(r->a.src) - A_WAKE_MS);
    const bme68x_bsec_source_t *awake = (const bme68x_bsec_source_t *)r->a.src->impl;
    HAC_CHECK(awake->kept.bsec_ahead_ms == ahead_ms);
    HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);
    HAC_CHECK(s.iaq.status == VAL_OK);
    HAC_CHECK(!measurement_low_accuracy(&s.iaq));
    HAC_CHECK_EQ_INT(log_count(&r->log, "BSEC called late"), 0);
}

static void suspend_waits_for_the_measurement_and_resume_wants_the_whole_state(void)
{
    rig_t *r = rig_make();
    uint8_t state[2048];
    size_t size = sizeof state;
    HAC_CHECK_EQ_INT(r->a.src->suspend(r->a.src, state, &size), HAL_OK);
    HAC_CHECK_EQ_INT((int)size, 0);  // before init(): nothing to go on with

    HAC_CHECK_EQ_INT(r->a.src->init(r->a.src), HAL_OK);
    HAC_CHECK_EQ_INT(r->a.src->start(r->a.src), HAL_OK);
    size = sizeof state;
    HAC_CHECK_EQ_INT(r->a.src->suspend(r->a.src, state, &size), HAL_ERR_BUSY);
    advance(r, r->a.src->ready_in_ms(r->a.src));
    HAC_CHECK_EQ_INT(r->a.src->suspend(r->a.src, state, &size), HAL_ERR_BUSY);  // not collected
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(read_when_ready(r, r->a.src, &s), HAL_OK);
    size = sizeof(bme68x_bsec_kept_t) - 1u;
    HAC_CHECK_EQ_INT(r->a.src->suspend(r->a.src, state, &size), HAL_ERR_NO_MEM);
    size = sizeof state;
    HAC_CHECK_EQ_INT(r->a.src->suspend(r->a.src, state, &size), HAL_OK);
    HAC_CHECK_EQ_INT((int)size, (int)sizeof(bme68x_bsec_kept_t));
    HAC_CHECK_EQ_INT(r->a.src->resume(r->a.src, state, size + 1u), HAL_ERR_INVALID_ARG);
}

static void two_sources_do_not_share_bsec(void)
{
    rig_t *r = rig_make();
    unit_make(r, &r->b, ALT_ADDR, SOURCE_ID + 1u);
    run_t *run = &g_run;
    manager_make(r, run, &r->a);
    manager_run(r, run, 20u * MINUTE_MS, 0u, 0u);
    HAC_CHECK(r->a.source.kept.iaq_accuracy >= 1u);

    // A second sensor, its own instance: BSEC starts from nothing there,
    // while the first carries on where it was.
    HAC_CHECK_EQ_INT(sensor_manager_add(&run->mgr, r->b.src, HAC_BSEC_PERIOD_MS), HAL_OK);
    manager_run(r, run, 30000u, 0u, 0u);
    HAC_CHECK(r->b.source.kept.measurements >= 2u);
    HAC_CHECK(r->b.source.kept.have_accuracy);
    HAC_CHECK_EQ_INT(r->b.source.kept.iaq_accuracy, 0);
    HAC_CHECK(log_has(&r->log, "sensor ready", "state=fresh"));
    HAC_CHECK(r->a.source.kept.iaq_accuracy >= 1u);
    HAC_CHECK_EQ_INT((int)r->a.source.kept.late_calls, 0);
    HAC_CHECK_EQ_INT((int)r->b.source.kept.late_calls, 0);
}

int main(void)
{
    HAC_RUN(it_claims_iaq_and_never_co2);
    HAC_RUN(init_names_bsec_its_configuration_and_a_fresh_state);
    HAC_RUN(an_absent_sensor_fails_init_and_bsec_is_not_started);
    HAC_RUN(setup_refuses_a_missing_bus_or_clock);
    HAC_RUN(before_start_nothing_touches_the_sensor);
    HAC_RUN(the_first_measurement_is_bsec_s_conditioning_profile);
    HAC_RUN(the_first_reading_after_a_start_is_the_room_s);
    HAC_RUN(a_first_measurement_that_failed_leaves_it_to_the_next);
    HAC_RUN(after_a_reading_it_waits_for_bsec_s_next_call);
    HAC_RUN(bsec_is_never_called_before_its_time);
    HAC_RUN(a_late_call_is_counted_and_logged_with_how_late);
    HAC_RUN(under_the_manager_iaq_warms_up_and_then_reads);
    HAC_RUN(a_loop_held_by_full_refreshes_is_never_late);
    HAC_RUN(gas_the_sensor_did_not_mark_valid_takes_iaq_with_it);
    HAC_RUN(a_temperature_outside_the_range_is_not_handed_to_bsec);
    HAC_RUN(a_sensor_that_stops_answering_is_not_found_and_logged_once);
    HAC_RUN(a_measurement_that_failed_is_taken_again_while_bsec_would_have_it);
    HAC_RUN(a_measurement_that_never_ends_is_a_timeout_not_a_hang);
    HAC_RUN(init_again_keeps_what_bsec_learnt_since_boot);
    HAC_RUN(bsec_s_state_is_stored_once_an_hour);
    HAC_RUN(a_restart_keeps_what_bsec_learnt);
    HAC_RUN(after_a_long_gap_or_one_of_unknown_length_bsec_runs_in_again);
    HAC_RUN(a_wall_clock_that_was_not_set_or_went_back_tells_no_gap);
    HAC_RUN(a_state_of_another_configuration_is_not_used);
    HAC_RUN(a_state_bsec_refuses_starts_it_afresh);
    HAC_RUN(a_store_that_fails_is_logged_and_costs_only_the_state);
    HAC_RUN(a_day_with_a_sleep_after_every_reading_reads_as_one_without);
    HAC_RUN(asleep_or_awake_bsec_s_state_is_stored_once_an_hour);
    HAC_RUN(a_sleep_after_a_restart_keeps_bsec_s_time);
    HAC_RUN(suspend_waits_for_the_measurement_and_resume_wants_the_whole_state);
    HAC_RUN(two_sources_do_not_share_bsec);
    return hac_test_summary();
}
