// SPDX-License-Identifier: Apache-2.0
//
// Host runner for port_sensor_contract.c, the shared body, against every
// sensor_source_t this build has: replay_source (CSV playback);
// scd4x_source -- Sensirion's own driver -- over the fake I2C bus with the
// SCD41 command-level model on it, in both of its modes, and its
// set_ambient(); and bme68x_source
// -- Bosch's own driver -- over the same bus with the BME680 register-level
// model; and, in a build with Bosch's BSEC2 library (HAC_BSEC), the same
// sensor measured as BSEC asks, bme68x_bsec_source. Each prints one
// "contract port_sensor <implementation> <check> PASS|FAIL" line per check.

#ifndef HAC_TEST_TMP_DIR
#error "HAC_TEST_TMP_DIR must be defined by the build (see tests/contract/CMakeLists.txt)"
#endif

#include "port_sensor_contract.h"

#include <stdio.h>
#include <string.h>

#include "adp_clock_virtual.h"
#include "adp_i2c_fake.h"
#include "bme68x_source.h"
#include "contract_print.h"
#include "hac_test.h"
#include "i2c_models/bme680_model.h"
#include "i2c_models/scd41_model.h"
#include "replay/replay_source.h"
#include "scd4x_source.h"
#if HAC_BSEC
#include "bme68x_bsec_source.h"
#endif

// The SCD4x's one address (datasheet Table 8). The fake bus knows nothing
// about the board; this is the sensor's, not board_config.h's.
#define SCD41_ADDR 0x62u
#define SCD41_SOURCE_ID 1u

// One of the BME680's two addresses (its datasheet, 6.2), and again the
// sensor's, not the board's.
#define BME680_ADDR 0x77u
#define BME680_SOURCE_ID 2u

static void report_to_hac_test(void *ctx, const char *check, bool ok)
{
    contract_print_check((const contract_print_ctx_t *)ctx, check, ok);
    hac_test_check(ok, check, __FILE__, __LINE__);
}

// What the suite asks of its runner: the clock moved on, and the source's own setup
// run again over it.
typedef struct {
    adp_clock_virtual_t *clock;
    sensor_source_t *(*set_up)(void *rig);
    void *rig;
} runner_t;

static void advance_virtual_clock(void *ctx, uint64_t ms)
{
    adp_clock_virtual_advance(((runner_t *)ctx)->clock, ms);
}

static sensor_source_t *set_up_again(void *ctx)
{
    const runner_t *runner = (const runner_t *)ctx;
    return runner->set_up(runner->rig);
}

static char *write_temp_csv(const char *name, const char *content)
{
    static char path[512];
    snprintf(path, sizeof(path), "%s/%s", HAC_TEST_TMP_DIR, name);

    FILE *f = fopen(path, "wb");
    if (f == NULL) {
        return NULL;
    }
    fwrite(content, 1, strlen(content), f);
    fclose(f);
    return path;
}

static void run(runner_t runner, const char *implementation)
{
    const port_sensor_contract_env_t env = {
        .advance = advance_virtual_clock, .set_up_again = set_up_again, .ctx = &runner};
    contract_print_ctx_t ctx = {.port = "port_sensor", .implementation = implementation};
    const unsigned failures =
        port_sensor_contract_run(set_up_again(&runner), &env, report_to_hac_test, &ctx);
    HAC_CHECK_EQ_INT((int)failures, 0);
}

typedef struct {
    adp_clock_virtual_t clock;
    const char *path;
    sensor_caps_t caps;
    uint8_t id;
    replay_source_t source;
} replay_rig_t;

static sensor_source_t *replay_set_up(void *ctx)
{
    replay_rig_t *r = (replay_rig_t *)ctx;
    replay_source_deinit(&r->source);  // its rows: a process that ends gives them back
    HAC_CHECK_EQ_INT(replay_source_init(&r->source, r->path, r->caps, r->id,
                                        adp_clock_virtual_port(&r->clock), true),
                     HAL_OK);
    return &r->source.port;
}

static void run_replay(const char *path, sensor_caps_t caps, uint8_t id, const char *implementation)
{
    HAC_CHECK(path != NULL);
    static replay_rig_t rig;
    memset(&rig, 0, sizeof rig);
    adp_clock_virtual_init(&rig.clock, 1.0);
    rig.path = path;
    rig.caps = caps;
    rig.id = id;
    run((runner_t){.clock = &rig.clock, .set_up = replay_set_up, .rig = &rig}, implementation);
}

static void replay_source_satisfies_the_sensor_source_contract(void)
{
    char *path =
        write_temp_csv("contract_full.csv", "t_offset_s,temperature_c,humidity_rh,co2_ppm,status\n"
                                            "0,21.5,45.0,620,ok\n"
                                            "60,22.0,46.0,650,ok\n");
    run_replay(path, SENS_CAP_TEMPERATURE | SENS_CAP_HUMIDITY | SENS_CAP_CO2, 1u, "replay_source");
}

static void a_co2_only_replay_source_reports_nothing_outside_its_capability(void)
{
    char *path = write_temp_csv("contract_co2_only.csv", "t_offset_s,co2_ppm,status\n0,600,ok\n");
    run_replay(path, SENS_CAP_CO2, 2u, "replay_source(co2_only)");
}

typedef struct {
    adp_clock_virtual_t clock;
    adp_i2c_fake_t bus;
    scd41_model_t sensor;
    scd4x_mode_t mode;
    scd4x_source_t source;
} scd4x_rig_t;

static sensor_source_t *scd4x_set_up(void *ctx)
{
    scd4x_rig_t *r = (scd4x_rig_t *)ctx;
    const scd4x_source_config_t cfg = {
        .bus = adp_i2c_fake_port(&r->bus),
        .clock = adp_clock_virtual_port(&r->clock),
        .log = NULL,
        .address = SCD41_ADDR,
        .id = SCD41_SOURCE_ID,
        .mode = r->mode,
    };
    HAC_CHECK_EQ_INT(scd4x_source_setup(&r->source, &cfg), HAL_OK);
    return &r->source.port;
}

static void scd4x_rig_init(scd4x_rig_t *r, scd4x_mode_t mode)
{
    adp_clock_virtual_init(&r->clock, 1.0);
    adp_i2c_fake_init(&r->bus, &r->clock);
    scd41_model_init(&r->sensor, r->clock.now_ms);
    HAC_CHECK(adp_i2c_fake_attach(&r->bus, SCD41_ADDR, scd41_model_port(&r->sensor)));
    r->mode = mode;
}

static runner_t scd4x_runner(scd4x_rig_t *r)
{
    return (runner_t){.clock = &r->clock, .set_up = scd4x_set_up, .rig = r};
}

static void scd4x_source_satisfies_the_sensor_source_contract_in_periodic_mode(void)
{
    static scd4x_rig_t rig;
    scd4x_rig_init(&rig, SCD4X_MODE_PERIODIC);
    run(scd4x_runner(&rig), "scd4x_source(periodic)+scd41_model");

    // Over the real protocol, two refusals and no more: the suite's second
    // init() met the sensor still measuring, and the serial-number request
    // init() sends before its stop -- to find out exactly that, twice -- was
    // refused, as a measuring SCD4x refuses it (scd4x_source.h, "Resets").
    HAC_CHECK_EQ_INT((int)rig.sensor.stats.rejected, 2);
    HAC_CHECK(!rig.source.found_measuring);  // after the sleep: suspend() had stopped it
    HAC_CHECK_EQ_INT((int)rig.sensor.stats.nacked_while_busy, 0);
    // The second init()'s reinit put the pressure back to its default
    // (datasheet 3.7.5), so this is what the sensor holds afterwards, not
    // the 1013.25 the suite handed it before -- which reached it as 1013 too.
    HAC_CHECK_EQ_INT((int)rig.sensor.ambient_pressure_hpa, 1013);
}

static void scd4x_source_satisfies_it_going_on_with_a_sensor_a_reset_left_measuring(void)
{
    static scd4x_rig_t rig;
    scd4x_rig_init(&rig, SCD4X_MODE_PERIODIC);
    scd41_model_set_measuring(&rig.sensor, 0u);
    adp_clock_virtual_advance(&rig.clock, 60000u);
    run(scd4x_runner(&rig), "scd4x_source(goes on)+scd41_model");
    HAC_CHECK_EQ_INT((int)rig.sensor.stats.nacked_while_busy, 0);
}

static void scd4x_set_ambient_reaches_the_sensor_as_whole_hectopascals(void)
{
    static scd4x_rig_t rig;
    scd4x_rig_init(&rig, SCD4X_MODE_PERIODIC);
    adp_clock_virtual_advance(&rig.clock, SCD41_MODEL_POWER_UP_MS);
    sensor_source_t *src = scd4x_set_up(&rig);
    HAC_CHECK_EQ_INT(src->init(src), HAL_OK);
    HAC_CHECK_EQ_INT(src->start(src), HAL_OK);

    sensor_ambient_t ambient = {.pressure_hpa = measurement_ok(951.6f, 0u, 2u)};
    HAC_CHECK_EQ_INT(src->set_ambient(src, &ambient), HAL_OK);  // while it measures
    HAC_CHECK_EQ_INT((int)rig.sensor.ambient_pressure_hpa, 952);

    // Outside 700-1200 hPa (datasheet 3.7.5): refused, and the sensor keeps
    // what it had.
    ambient.pressure_hpa = measurement_ok(1300.0f, 0u, 2u);
    HAC_CHECK_EQ_INT(src->set_ambient(src, &ambient), HAL_ERR_INVALID_ARG);
    HAC_CHECK_EQ_INT((int)rig.sensor.ambient_pressure_hpa, 952);
    HAC_CHECK_EQ_INT((int)rig.sensor.stats.rejected, 0);
    src->deinit(src);  // one SCD4x per image (scd4x_hal.h): let the next rig claim it
}

static void scd4x_source_satisfies_the_sensor_source_contract_in_single_shot_mode(void)
{
    static scd4x_rig_t rig;
    scd4x_rig_init(&rig, SCD4X_MODE_SINGLE_SHOT);
    run(scd4x_runner(&rig), "scd4x_source(single_shot)+scd41_model");

    HAC_CHECK_EQ_INT((int)rig.sensor.stats.rejected, 0);
    HAC_CHECK_EQ_INT((int)rig.sensor.stats.nacked_while_busy, 0);
}

typedef struct {
    adp_clock_virtual_t clock;
    adp_i2c_fake_t bus;
    bme680_model_t sensor;
    bme68x_source_t source;
} bme68x_rig_t;

static sensor_source_t *bme68x_set_up(void *ctx)
{
    bme68x_rig_t *r = (bme68x_rig_t *)ctx;
    const bme68x_source_config_t cfg = {
        .bus = adp_i2c_fake_port(&r->bus),
        .clock = adp_clock_virtual_port(&r->clock),
        .log = NULL,
        .address = BME680_ADDR,
        .id = BME680_SOURCE_ID,
    };
    HAC_CHECK_EQ_INT(bme68x_source_setup(&r->source, &cfg), HAL_OK);
    return &r->source.port;
}

static void bme680_on_a_bus(adp_clock_virtual_t *clock, adp_i2c_fake_t *bus, bme680_model_t *sensor)
{
    adp_clock_virtual_init(clock, 1.0);
    adp_i2c_fake_init(bus, clock);
    bme680_model_init(sensor, clock->now_ms);
    HAC_CHECK(adp_i2c_fake_attach(bus, BME680_ADDR, bme680_model_port(sensor)));
}

static void bme68x_source_satisfies_the_sensor_source_contract(void)
{
    static bme68x_rig_t rig;
    bme680_on_a_bus(&rig.clock, &rig.bus, &rig.sensor);
    run((runner_t){.clock = &rig.clock, .set_up = bme68x_set_up, .rig = &rig},
        "bme68x_source+bme680_model");

    // Over the real register protocol: nothing read early, nothing written
    // that the sensor dropped, nothing refused. Five measurements: one before
    // the suite's second init(), one after, one at each pace, and one after the
    // sleep, which reset nothing.
    HAC_CHECK_EQ_INT((int)rig.sensor.stats.completed, 5);
    HAC_CHECK_EQ_INT((int)rig.sensor.stats.soft_resets, 2);
    HAC_CHECK_EQ_INT((int)rig.sensor.stats.early_reads, 0);
    HAC_CHECK_EQ_INT((int)rig.sensor.stats.ignored_writes, 0);
    HAC_CHECK_EQ_INT((int)rig.sensor.stats.read_only_writes, 0);
    HAC_CHECK_EQ_INT((int)rig.sensor.stats.address_nacks, 0);
}

#if HAC_BSEC
typedef struct {
    adp_clock_virtual_t clock;
    adp_i2c_fake_t bus;
    bme680_model_t sensor;
    bme68x_bsec_source_t source;
} bsec_rig_t;

static sensor_source_t *bsec_set_up(void *ctx)
{
    bsec_rig_t *r = (bsec_rig_t *)ctx;
    const bme68x_bsec_source_config_t cfg = {
        .bus = adp_i2c_fake_port(&r->bus),
        .clock = adp_clock_virtual_port(&r->clock),
        .log = NULL,
        .address = BME680_ADDR,
        .id = BME680_SOURCE_ID,
    };
    HAC_CHECK_EQ_INT(bme68x_bsec_source_setup(&r->source, &cfg), HAL_OK);
    return &r->source.port;
}

// BSEC decides when the sensor measures: after each of the suite's two init()s
// it conditions the heater first, and the reading comes a few seconds later; after
// the sleep it goes on with the call it had named (bme68x_bsec_source.h).
static void bme68x_bsec_source_satisfies_the_sensor_source_contract(void)
{
    static bsec_rig_t rig;
    bme680_on_a_bus(&rig.clock, &rig.bus, &rig.sensor);
    run((runner_t){.clock = &rig.clock, .set_up = bsec_set_up, .rig = &rig},
        "bme68x_bsec_source+bme680_model");

    // Every measurement BSEC asked for, and nothing read early or written while
    // the sensor measured.
    HAC_CHECK(rig.source.kept.measurements > 3u);
    HAC_CHECK_EQ_INT((int)rig.sensor.stats.completed, (int)rig.source.kept.measurements);
    HAC_CHECK_EQ_INT((int)rig.source.kept.late_calls, 0);
    HAC_CHECK_EQ_INT((int)rig.sensor.stats.soft_resets, 2);
    HAC_CHECK_EQ_INT((int)rig.sensor.stats.early_reads, 0);
    HAC_CHECK_EQ_INT((int)rig.sensor.stats.ignored_writes, 0);
    HAC_CHECK_EQ_INT((int)rig.sensor.stats.address_nacks, 0);
}
#endif

// --- the suite has teeth ------------------------------------------------
//
// Each case wraps a working source in one that breaks exactly one rule of
// ports/port_sensor.h, and asserts that the check meant for it -- and only
// that check -- fails.

typedef enum {
    MUTANT_REPORTS_OUTSIDE_CAPS,      // fills a field it has no capability for
    MUTANT_READS_BEFORE_START,        // returns data before start()
    MUTANT_INIT_ONLY_ONCE,            // a second init() reports a failure
    MUTANT_AMBIENT_WANTS_EVERYTHING,  // set_ambient() refuses a pressure nobody measured
    MUTANT_AMBIENT_REFUSES_PRESSURE,  // set_ambient() refuses a plausible pressure
    MUTANT_START_FAILS_ONCE_SUSPENDED,
    MUTANT_SUSPEND_IGNORES_THE_ROOM,  // writes its state into room for none
    MUTANT_SUSPEND_FAILS,             // suspend() reports a failure
    MUTANT_RESUME_FAILS,              // resume() refuses its own bytes
    MUTANT_RESUME_TAKES_ANYTHING,     // resume() takes part of the state
    MUTANT_RESUME_MEASURES,           // read() gives a reading right after resume()
    MUTANT_INTERVAL_REFUSED,          // set_interval() reports a failure
    MUTANT_INTERVAL_STOPS_IT,         // and once told another pace, start() fails
    MUTANT_LOOKS_BEFORE_INIT,
    MUTANT_LOOKS_AT_NOTHING,       // look() gives an empty sample
    MUTANT_LOOKS_OUTSIDE_CAPS,     // look() fills a field it has no capability for
    MUTANT_LOOKS_WHILE_MEASURING,  // look() never is busy
    MUTANT_LOOK_HARMS_START,       // start() fails after a look()
    MUTANT_LOOK_HARMS_READ,        // read() fails once after a look() was busy
    MUTANT_POWER_DOWN_FAILS,       // power_down() reports a failure
    MUTANT_POWER_DOWN_FOR_SHOW,    // start() works after it
    MUTANT_POWER_DOWN_FOR_GOOD,    // init() does not bring the sensor back
} mutant_kind_t;

typedef struct {
    sensor_source_t port;
    sensor_source_t *inner;
    mutant_kind_t kind;
    unsigned inits;
    bool suspended;
    bool resumed;
    bool told;    // another pace
    bool looked;  // since the last start()
    bool refused_a_look;
    bool powered_down;  // also after it is set up again: it is the sensor's
} mutant_t;

static hal_status_t mutant_init(sensor_source_t *self)
{
    mutant_t *m = (mutant_t *)self->impl;
    const hal_status_t status = m->inner->init(m->inner);
    m->inits++;
    if (m->kind == MUTANT_INIT_ONLY_ONCE && m->inits > 1u) {
        return HAL_ERR_IO;  // the inner source did start over; only the answer lies
    }
    if (m->kind == MUTANT_POWER_DOWN_FOR_GOOD && m->powered_down) {
        return HAL_ERR_NOT_FOUND;  // the same
    }
    return status;
}

static hal_status_t mutant_set_ambient(sensor_source_t *self, const sensor_ambient_t *ambient)
{
    mutant_t *m = (mutant_t *)self->impl;
    const bool measured = ambient->pressure_hpa.status == VAL_OK;
    if (m->kind == MUTANT_AMBIENT_WANTS_EVERYTHING && !measured) {
        return HAL_ERR_INVALID_ARG;
    }
    if (m->kind == MUTANT_AMBIENT_REFUSES_PRESSURE && measured) {
        return HAL_ERR_INVALID_ARG;
    }
    return m->inner->set_ambient(m->inner, ambient);
}

static hal_status_t mutant_start(sensor_source_t *self)
{
    mutant_t *m = (mutant_t *)self->impl;
    m->resumed = false;
    if (m->kind == MUTANT_INTERVAL_STOPS_IT && m->told) {
        m->told = false;
        return HAL_ERR_NOT_READY;
    }
    const hal_status_t status = m->inner->start(m->inner);
    const bool lies = (m->kind == MUTANT_START_FAILS_ONCE_SUSPENDED && m->suspended) ||
                      (m->kind == MUTANT_LOOK_HARMS_START && m->looked);
    m->looked = false;
    m->suspended = false;
    if (m->kind == MUTANT_POWER_DOWN_FOR_SHOW && m->powered_down) {
        return HAL_OK;
    }
    return lies ? HAL_ERR_NOT_READY : status;  // the inner source did start
}

static uint32_t mutant_ready_in_ms(const sensor_source_t *self)
{
    const mutant_t *m = (const mutant_t *)self->impl;
    return m->inner->ready_in_ms(m->inner);
}

static hal_status_t mutant_read(sensor_source_t *self, sensor_sample_t *out)
{
    mutant_t *m = (mutant_t *)self->impl;
    hal_status_t status = m->inner->read(m->inner, out);
    if ((m->kind == MUTANT_READS_BEFORE_START ||
         (m->kind == MUTANT_RESUME_MEASURES && m->resumed)) &&
        status == HAL_ERR_NOT_READY) {
        out->co2_ppm = measurement_ok(400.0f, 0u, self->id);
        status = HAL_OK;
    }
    if (m->kind == MUTANT_REPORTS_OUTSIDE_CAPS && status == HAL_OK) {
        out->pressure_hpa = measurement_ok(1013.0f, 0u, self->id);
    }
    if (m->kind == MUTANT_LOOK_HARMS_READ && m->refused_a_look) {
        return HAL_ERR_IO;
    }
    return status;
}

static hal_status_t mutant_set_interval(sensor_source_t *self, uint32_t interval_ms)
{
    mutant_t *m = (mutant_t *)self->impl;
    const hal_status_t status = m->inner->set_interval(m->inner, interval_ms);
    m->told = true;
    m->refused_a_look = false;
    return (m->kind == MUTANT_INTERVAL_REFUSED) ? HAL_ERR_IO : status;
}

static hal_status_t mutant_look(sensor_source_t *self, sensor_sample_t *out)
{
    mutant_t *m = (mutant_t *)self->impl;
    hal_status_t status = m->inner->look(m->inner, out);
    m->looked = status == HAL_OK;
    m->refused_a_look = status == HAL_ERR_BUSY;
    if (m->kind == MUTANT_LOOKS_AT_NOTHING && status == HAL_OK) {
        memset(out, 0, sizeof *out);
    }
    if (m->kind == MUTANT_LOOKS_OUTSIDE_CAPS && status == HAL_OK) {
        out->pressure_hpa = measurement_ok(1013.0f, 0u, self->id);
    }
    if ((m->kind == MUTANT_LOOKS_BEFORE_INIT && status == HAL_ERR_NOT_READY) ||
        (m->kind == MUTANT_LOOKS_WHILE_MEASURING && status == HAL_ERR_BUSY)) {
        status = HAL_OK;
    }
    return status;
}

static hal_status_t mutant_suspend(sensor_source_t *self, void *state, size_t *size)
{
    mutant_t *m = (mutant_t *)self->impl;
    const bool no_room = *size == 0u;
    if (m->kind == MUTANT_SUSPEND_IGNORES_THE_ROOM && no_room) {
        *size = PORT_SENSOR_CONTRACT_STATE_BYTES;
    }
    const hal_status_t status = m->inner->suspend(m->inner, state, size);
    m->suspended = status == HAL_OK;
    return (m->kind == MUTANT_SUSPEND_FAILS && status == HAL_OK) ? HAL_ERR_IO : status;
}

static hal_status_t mutant_resume(sensor_source_t *self, const void *state, size_t size)
{
    mutant_t *m = (mutant_t *)self->impl;
    const hal_status_t status = m->inner->resume(m->inner, state, size);
    m->suspended = false;
    m->resumed = status == HAL_OK;
    if (m->kind == MUTANT_RESUME_FAILS && status == HAL_OK) {
        return HAL_ERR_IO;
    }
    return (m->kind == MUTANT_RESUME_TAKES_ANYTHING) ? HAL_OK : status;
}

static hal_status_t mutant_power_down(sensor_source_t *self)
{
    mutant_t *m = (mutant_t *)self->impl;
    const hal_status_t status = m->inner->power_down(m->inner);
    m->powered_down = true;
    return (m->kind == MUTANT_POWER_DOWN_FAILS) ? HAL_ERR_IO : status;
}

static void mutant_deinit(sensor_source_t *self)
{
    mutant_t *m = (mutant_t *)self->impl;
    m->inner->deinit(m->inner);
}

#define MAX_RECORDED_FAILURES 8u

typedef struct {
    const char *failed[MAX_RECORDED_FAILURES];
    unsigned count;
} failure_log_t;

static void record_failures(void *ctx, const char *check, bool ok)
{
    failure_log_t *log = (failure_log_t *)ctx;
    if (!ok && log->count < MAX_RECORDED_FAILURES) {
        log->failed[log->count++] = check;
    }
}

static bool failed(const failure_log_t *log, const char *check)
{
    for (unsigned i = 0; i < log->count; i++) {
        if (strcmp(log->failed[i], check) == 0) {
            return true;
        }
    }
    return false;
}

typedef struct {
    scd4x_rig_t scd4x;
    mutant_kind_t kind;
    mutant_t mutant;
} mutant_rig_t;

static sensor_source_t *mutant_set_up(void *ctx)
{
    mutant_rig_t *r = (mutant_rig_t *)ctx;
    sensor_source_t *inner = scd4x_set_up(&r->scd4x);
    r->mutant = (mutant_t){
        .port = *inner, .inner = inner, .kind = r->kind, .powered_down = r->mutant.powered_down};
    r->mutant.port.name = "mutant";
    r->mutant.port.init = mutant_init;
    r->mutant.port.start = mutant_start;
    r->mutant.port.ready_in_ms = mutant_ready_in_ms;
    r->mutant.port.read = mutant_read;
    r->mutant.port.suspend = mutant_suspend;
    r->mutant.port.resume = mutant_resume;
    r->mutant.port.deinit = mutant_deinit;
    r->mutant.port.set_ambient = mutant_set_ambient;
    r->mutant.port.set_interval = mutant_set_interval;
    r->mutant.port.look = mutant_look;
    r->mutant.port.power_down = mutant_power_down;
    r->mutant.port.impl = &r->mutant;
    return &r->mutant.port;
}

// Over the single shot: the mode whose source has something to go on with.
static failure_log_t run_against_mutant(mutant_kind_t kind)
{
    static mutant_rig_t rig;
    scd4x_rig_init(&rig.scd4x, SCD4X_MODE_SINGLE_SHOT);
    rig.kind = kind;
    rig.mutant.powered_down = false;
    runner_t runner = {.clock = &rig.scd4x.clock, .set_up = mutant_set_up, .rig = &rig};
    const port_sensor_contract_env_t env = {
        .advance = advance_virtual_clock, .set_up_again = set_up_again, .ctx = &runner};
    failure_log_t log = {.count = 0u};
    (void)port_sensor_contract_run(set_up_again(&runner), &env, record_failures, &log);
    return log;
}

static void the_contract_catches_a_source_reporting_outside_its_capabilities(void)
{
    const failure_log_t log = run_against_mutant(MUTANT_REPORTS_OUTSIDE_CAPS);
    HAC_CHECK(failed(&log, "sensor.fields_outside_caps_unavailable"));
    HAC_CHECK_EQ_INT((int)log.count, 1);
}

// Data with no measurement asked for breaks the rule three times in the suite:
// before the first start(), right after the second init() and after the sleep.
static void the_contract_catches_a_source_reading_before_start(void)
{
    const failure_log_t log = run_against_mutant(MUTANT_READS_BEFORE_START);
    HAC_CHECK(failed(&log, "sensor.read_before_start_not_ready"));
    HAC_CHECK(failed(&log, "sensor.init_again_forgets_the_measurement"));
    HAC_CHECK(failed(&log, "sensor.read_after_a_sleep_not_ready"));
    HAC_CHECK_EQ_INT((int)log.count, 3);
}

static void the_contract_catches_a_source_that_cannot_start_over(void)
{
    const failure_log_t log = run_against_mutant(MUTANT_INIT_ONLY_ONCE);
    HAC_CHECK(failed(&log, "sensor.init_again_ok"));
    HAC_CHECK_EQ_INT((int)log.count, 1);
}

static void the_contract_catches_set_ambient_refusing_an_unmeasured_pressure(void)
{
    const failure_log_t log = run_against_mutant(MUTANT_AMBIENT_WANTS_EVERYTHING);
    HAC_CHECK(failed(&log, "sensor.set_ambient_ignores_what_is_not_ok"));
    HAC_CHECK_EQ_INT((int)log.count, 1);
}

static void the_contract_catches_set_ambient_refusing_a_plausible_pressure(void)
{
    const failure_log_t log = run_against_mutant(MUTANT_AMBIENT_REFUSES_PRESSURE);
    HAC_CHECK(failed(&log, "sensor.set_ambient_takes_a_plausible_pressure"));
    HAC_CHECK_EQ_INT((int)log.count, 1);
}

static void the_contract_catches_a_source_that_suspends_or_resumes_wrongly(void)
{
    static const struct {
        mutant_kind_t kind;
        const char *check;
        int failures;
    } CASES[] = {
        {MUTANT_START_FAILS_ONCE_SUSPENDED, "sensor.start_after_suspend_ok", 1},
        {MUTANT_SUSPEND_IGNORES_THE_ROOM, "sensor.suspend_writes_no_more_than_the_room", 1},
        // And the start after the first suspend(), and that start's reading.
        {MUTANT_SUSPEND_FAILS, "sensor.suspend_ok", 3},
        {MUTANT_RESUME_FAILS, "sensor.resume_ok", 1},
        {MUTANT_RESUME_TAKES_ANYTHING, "sensor.resume_refuses_part_of_the_state", 1},
        {MUTANT_RESUME_MEASURES, "sensor.read_after_a_sleep_not_ready", 1},
        {MUTANT_POWER_DOWN_FAILS, "sensor.power_down_ok", 1},
        {MUTANT_POWER_DOWN_FOR_SHOW, "sensor.start_when_powered_down_refused", 1},
        {MUTANT_POWER_DOWN_FOR_GOOD, "sensor.init_after_power_down_ok", 1},
    };
    for (unsigned i = 0u; i < sizeof CASES / sizeof CASES[0]; ++i) {
        const failure_log_t log = run_against_mutant(CASES[i].kind);
        HAC_CHECK(failed(&log, CASES[i].check));
        HAC_CHECK_EQ_INT((int)log.count, CASES[i].failures);
    }
}

static void the_contract_catches_a_pace_or_a_look_gone_wrong(void)
{
    static const struct {
        mutant_kind_t kind;
        const char *check;
        int failures;
    } CASES[] = {
        {MUTANT_INTERVAL_REFUSED, "sensor.set_interval_ok_or_unsupported", 2},  // both paces
        {MUTANT_INTERVAL_STOPS_IT, "sensor.read_at_another_pace_ok", 2},
        {MUTANT_LOOKS_BEFORE_INIT, "sensor.look_before_init_not_ready", 1},
        {MUTANT_LOOKS_AT_NOTHING, "sensor.look_sees_what_the_source_measures", 1},
        {MUTANT_LOOKS_OUTSIDE_CAPS, "sensor.look_sees_what_the_source_measures", 1},
        {MUTANT_LOOKS_WHILE_MEASURING, "sensor.look_during_a_measurement_is_busy", 1},
        {MUTANT_LOOK_HARMS_START, "sensor.start_after_a_look_ok", 1},
        {MUTANT_LOOK_HARMS_READ, "sensor.read_after_a_look_ok", 1},
    };
    for (unsigned i = 0u; i < sizeof CASES / sizeof CASES[0]; ++i) {
        const failure_log_t log = run_against_mutant(CASES[i].kind);
        HAC_CHECK(failed(&log, CASES[i].check));
        HAC_CHECK_EQ_INT((int)log.count, CASES[i].failures);
    }
}

int main(void)
{
    HAC_RUN(replay_source_satisfies_the_sensor_source_contract);
    HAC_RUN(a_co2_only_replay_source_reports_nothing_outside_its_capability);
    HAC_RUN(scd4x_source_satisfies_the_sensor_source_contract_in_periodic_mode);
    HAC_RUN(scd4x_source_satisfies_the_sensor_source_contract_in_single_shot_mode);
    HAC_RUN(scd4x_source_satisfies_it_going_on_with_a_sensor_a_reset_left_measuring);
    HAC_RUN(scd4x_set_ambient_reaches_the_sensor_as_whole_hectopascals);
    HAC_RUN(bme68x_source_satisfies_the_sensor_source_contract);
#if HAC_BSEC
    HAC_RUN(bme68x_bsec_source_satisfies_the_sensor_source_contract);
#endif
    HAC_RUN(the_contract_catches_a_source_reporting_outside_its_capabilities);
    HAC_RUN(the_contract_catches_a_source_reading_before_start);
    HAC_RUN(the_contract_catches_a_source_that_cannot_start_over);
    HAC_RUN(the_contract_catches_set_ambient_refusing_an_unmeasured_pressure);
    HAC_RUN(the_contract_catches_set_ambient_refusing_a_plausible_pressure);
    HAC_RUN(the_contract_catches_a_source_that_suspends_or_resumes_wrongly);
    HAC_RUN(the_contract_catches_a_pace_or_a_look_gone_wrong);
    return hac_test_summary();
}
