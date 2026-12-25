// SPDX-License-Identifier: Apache-2.0
//
// scd4x_source -- Sensirion's own driver behind sensor_source_t -- over the
// fake bus and the SCD41 model, at its boundaries: every way the bus and the
// sensor can fail, the datasheet's range limits, the warm-up, the reset that
// leaves the sensor measuring, and the HAL glue under it all. The happy path
// is the contract's (tests/contract/test_port_sensor_contract.c).

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "adp_clock_virtual.h"
#include "adp_i2c_fake.h"
#include "hac_test.h"
#include "i2c_models/scd41_model.h"
#include "scd4x_hal.h"
#include "scd4x_i2c.h"
#include "scd4x_limits.h"
#include "scd4x_source.h"
#include "sensirion_common.h"
#include "sensirion_i2c.h"
#include "sensirion_i2c_hal.h"

#define ADDR 0x62u
#define SOURCE_ID 3u

// --- a log that remembers ----------------------------------------------------

#define LOG_LINES 16u
#define LOG_LINE_LEN 200u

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
        if (f->kind == LOG_FIELD_STR) {
            used += (size_t)snprintf(line + used, LOG_LINE_LEN - used, " %s=%s", f->key, f->v.str);
        } else if (f->kind == LOG_FIELD_U64) {
            used += (size_t)snprintf(line + used, LOG_LINE_LEN - used, " %s=%llu", f->key,
                                     (unsigned long long)f->v.u64);
        } else if (f->kind == LOG_FIELD_BOOL) {
            used += (size_t)snprintf(line + used, LOG_LINE_LEN - used, " %s=%s", f->key,
                                     f->v.b ? "true" : "false");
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

// --- the rig -------------------------------------------------------------------

typedef struct {
    float co2_ppm;
    float temperature_c;
    float humidity_rh;
} air_t;

static void reading_from_air(void *ctx, uint64_t at_ms, scd41_model_reading_t *out)
{
    (void)at_ms;
    const air_t *air = (const air_t *)ctx;
    out->co2_ppm = air->co2_ppm;
    out->temperature_c = air->temperature_c;
    out->humidity_rh = air->humidity_rh;
}

typedef struct {
    adp_clock_virtual_t clock;
    adp_i2c_fake_t bus;
    scd41_model_t sensor;
    air_t air;
    capture_log_t log;
    scd4x_source_t source;
    sensor_source_t *src;
} rig_t;

// Static: the rig is large, and every test makes one.
static rig_t g_rig;

// Room for suspend()'s bytes.
#define STATE_BYTES 128u

// Further apart than the sensor measures by itself.
#define BATTERY_INTERVAL_MS 300000u

static void source_make(rig_t *r, scd4x_mode_t mode)
{
    const scd4x_source_config_t cfg = {
        .bus = adp_i2c_fake_port(&r->bus),
        .clock = adp_clock_virtual_port(&r->clock),
        .log = &r->log.port,
        .address = ADDR,
        .id = SOURCE_ID,
        .mode = mode,
    };
    (void)scd4x_source_setup(&r->source, &cfg);
    r->src = &r->source.port;
}

static rig_t *rig_make(scd4x_mode_t mode, bool attach)
{
    rig_t *r = &g_rig;
    memset(r, 0, sizeof *r);
    adp_clock_virtual_init(&r->clock, 1.0);
    adp_i2c_fake_init(&r->bus, &r->clock);
    scd41_model_init(&r->sensor, 0u);
    r->air = (air_t){.co2_ppm = 650.0f, .temperature_c = 21.5f, .humidity_rh = 45.0f};
    scd41_model_set_reading(&r->sensor, reading_from_air, &r->air);
    if (attach) {
        (void)adp_i2c_fake_attach(&r->bus, ADDR, scd41_model_port(&r->sensor));
    }
    r->log.port.write = capture_write;
    r->log.port.impl = &r->log;
    source_make(r, mode);
    return r;
}

static void rig_done(rig_t *r)
{
    r->src->deinit(r->src);
}

static void advance(rig_t *r, uint64_t ms)
{
    adp_clock_virtual_advance(&r->clock, ms);
}

// Enough "not yet"s to cover a whole interval at the retry rate: a sensor
// that skipped a reading has the next one up to an interval later.
#define READ_ATTEMPTS (SCD4X_PERIODIC_INTERVAL_MS / SCD4X_NOT_READY_RETRY_MS + 4u)

// Waits what ready_in_ms() asks and reads, until the source answers
// something other than "not yet".
static hal_status_t read_when_ready(rig_t *r, sensor_sample_t *out)
{
    hal_status_t status = HAL_ERR_NOT_READY;
    for (unsigned attempt = 0; attempt < READ_ATTEMPTS && status == HAL_ERR_NOT_READY; attempt++) {
        const uint32_t wait = r->src->ready_in_ms(r->src);
        advance(r, wait > 0u ? wait : 1u);
        status = r->src->read(r->src, out);
    }
    return status;
}

static uint8_t s_state[STATE_BYTES];
static size_t s_state_size;

static hal_status_t suspend(rig_t *r)
{
    s_state_size = sizeof s_state;
    return r->src->suspend(r->src, s_state, &s_state_size);
}

// Past the warm-up, so statuses say VAL_OK or VAL_ERROR.
static void start_and_warm_up(rig_t *r)
{
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    advance(r, SCD4X_RHT_WARMUP_MS);
    sensor_sample_t discard;
    (void)r->src->read(r->src, &discard);  // empty the sensor's buffer
}

static bool all_error(const sensor_sample_t *s)
{
    return s->co2_ppm.status == VAL_ERROR && s->temperature_c.status == VAL_ERROR &&
           s->humidity_rh.status == VAL_ERROR && s->pressure_hpa.status == VAL_UNAVAILABLE;
}

// --- init ----------------------------------------------------------------------

static void init_logs_the_serial_number_and_the_variant(void)
{
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(log_count(&r->log, "scd4x: sensor ready"), 1);
    HAC_CHECK_EQ_INT(log_count(&r->log, "serial=0xf8969f073bbe"), 1);  // datasheet Table 27
    HAC_CHECK_EQ_INT(log_count(&r->log, "variant=SCD41"), 1);
    HAC_CHECK_EQ_INT(log_count(&r->log, "mode=periodic"), 1);
    HAC_CHECK_EQ_INT(log_count(&r->log, "address=98"), 1);
    HAC_CHECK_EQ_INT(log_count(&r->log, "found_measuring=false"), 1);  // freshly powered
    HAC_CHECK(r->source.kept.variant == SCD4X_VARIANT_SCD41);
    rig_done(r);
}

// The board after a reset that kept the sensor's supply: it goes on measuring, as the
// firmware before the reset had it, and the source is set up afresh. `measured_for_ms` is
// what the composition knows of how long.
static rig_t *rig_after_a_reset(scd4x_mode_t mode, uint64_t measured_for_ms)
{
    rig_t *r = rig_make(mode, true);
    scd41_model_set_measuring(&r->sensor, 0u);
    advance(r, 12345u);
    r->source.cfg.measured_for_ms = measured_for_ms;
    return r;
}

static void init_goes_on_with_a_sensor_a_reset_left_measuring(void)
{
    rig_t *r = rig_after_a_reset(SCD4X_MODE_PERIODIC, SCD4X_RHT_WARMUP_MS);
    r->sensor.ambient_pressure_hpa = 987u;
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK(r->source.found_measuring);
    HAC_CHECK_EQ_INT(log_count(&r->log, "found_measuring=true"), 1);
    HAC_CHECK_EQ_INT(r->src->read(r->src, &s), HAL_ERR_NOT_READY);  // not started yet

    // What it measured last is there at once, and good: it never cooled.
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->ready_in_ms(r->src), 0);
    HAC_CHECK_EQ_INT(r->src->read(r->src, &s), HAL_OK);
    HAC_CHECK(s.co2_ppm.status == VAL_OK);
    HAC_CHECK(s.temperature_c.status == VAL_OK);
    HAC_CHECK(s.humidity_rh.status == VAL_OK);
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);  // and the next, 5 s later

    // Nothing stopped it or started it over: the refusals are the serial number's, asked twice.
    HAC_CHECK(r->sensor.state == SCD41_MODEL_PERIODIC);
    HAC_CHECK_EQ_INT((int)r->sensor.stats.rejected, 2);
    HAC_CHECK_EQ_INT((int)r->sensor.ambient_pressure_hpa, 987);
    for (size_t i = 0u; i < r->sensor.stats.history_len; i++) {
        const uint16_t command = r->sensor.stats.history[i];
        HAC_CHECK(command == SCD4X_GET_DATA_READY_STATUS_RAW_CMD_ID ||
                  command == SCD4X_READ_MEASUREMENT_RAW_CMD_ID);
    }
    rig_done(r);
}

static void a_reset_soon_after_the_start_leaves_the_rest_of_the_warm_up(void)
{
    // A terminal opened twenty seconds after the cable: the sensor is no warmer than it was.
    rig_t *r = rig_after_a_reset(SCD4X_MODE_PERIODIC, 20000u);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    const uint64_t started_ms = r->clock.now_ms;
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(r->src->read(r->src, &s), HAL_OK);
    HAC_CHECK(s.co2_ppm.status == VAL_WARMUP);
    HAC_CHECK(s.temperature_c.status == VAL_WARMUP);

    advance(r, SCD4X_CO2_WARMUP_MS - 20000u);
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK(s.co2_ppm.status == VAL_OK);
    HAC_CHECK(s.temperature_c.status == VAL_WARMUP);
    advance(r, started_ms + SCD4X_RHT_WARMUP_MS - 20000u - r->clock.now_ms);
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK(s.temperature_c.status == VAL_OK);
    rig_done(r);
}

static unsigned s_begins;

static void count_a_start(void)
{
    s_begins++;
}

// What the composition writes down for the next reset: when the measurement began that the
// reset will find, and not that a boot went on with one.
static void each_start_of_the_periodic_measurement_is_told_of(void)
{
    rig_t *r = rig_after_a_reset(SCD4X_MODE_PERIODIC, SCD4X_RHT_WARMUP_MS);
    r->source.cfg.periodic_begins = count_a_start;
    s_begins = 0u;
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);  // goes on
    HAC_CHECK_EQ_INT((int)s_begins, 0);
    HAC_CHECK_EQ_INT(r->src->set_interval(r->src, BATTERY_INTERVAL_MS), HAL_OK);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);  // a single shot
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK_EQ_INT((int)s_begins, 0);

    HAC_CHECK_EQ_INT(r->src->set_interval(r->src, SCD4X_PERIODIC_INTERVAL_MS), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK_EQ_INT((int)s_begins, 1);
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);  // the same measurement still
    HAC_CHECK_EQ_INT((int)s_begins, 1);

    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);  // started over
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK_EQ_INT((int)s_begins, 2);
    rig_done(r);
}

static void init_again_starts_a_measuring_sensor_over(void)
{
    // As the sensor manager does with one that fails: going on is for the first init().
    rig_t *r = rig_after_a_reset(SCD4X_MODE_PERIODIC, SCD4X_RHT_WARMUP_MS);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    r->sensor.stats.history_len = 0u;
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK(r->source.found_measuring);
    HAC_CHECK(r->sensor.stats.history_len >= 5u);
    HAC_CHECK_EQ_INT(r->sensor.stats.history[0], 0xE4B8);  // is it measuring: it answers
    HAC_CHECK_EQ_INT(r->sensor.stats.history[1], 0x3F86);  // stop_periodic_measurement
    HAC_CHECK_EQ_INT(r->sensor.stats.history[2], 0x3646);  // then reinit
    HAC_CHECK_EQ_INT(r->sensor.stats.history[3], 0x3682);  // then the serial number
    HAC_CHECK_EQ_INT(r->sensor.stats.history[4], 0x202F);  // and the variant
    HAC_CHECK(r->sensor.state == SCD41_MODEL_IDLE);

    sensor_sample_t s;
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK(r->sensor.state == SCD41_MODEL_PERIODIC);
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK(s.temperature_c.status == VAL_WARMUP);
    rig_done(r);
}

static void a_battery_starts_a_measuring_sensor_over(void)
{
    // USB went with the reset: the periodic measurement is not what the pace asks for.
    rig_t *r = rig_after_a_reset(SCD4X_MODE_SINGLE_SHOT, SCD4X_RHT_WARMUP_MS);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK(r->source.found_measuring);
    HAC_CHECK_EQ_INT(r->sensor.stats.history[1], 0x3F86);
    HAC_CHECK(r->sensor.state == SCD41_MODEL_IDLE);
    HAC_CHECK(r->source.kept.variant == SCD4X_VARIANT_SCD41);
    rig_done(r);
}

static void a_sensor_gone_on_with_can_change_its_mode(void)
{
    // Before the first start() and after it: stopped, asked who it is, which it could
    // not say while it measured, and told of the pace.
    for (int started = 0; started < 2; started++) {
        rig_t *r = rig_after_a_reset(SCD4X_MODE_PERIODIC, SCD4X_RHT_WARMUP_MS);
        HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
        if (started == 1) {
            HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
        }
        HAC_CHECK_EQ_INT(r->src->set_interval(r->src, BATTERY_INTERVAL_MS), HAL_OK);
        HAC_CHECK(r->sensor.state == SCD41_MODEL_IDLE);
        HAC_CHECK(r->source.kept.variant == SCD4X_VARIANT_SCD41);
        HAC_CHECK(strcmp(r->source.serial_text, "0xf8969f073bbe") == 0);
        HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
        HAC_CHECK_EQ_INT(log_count(&r->log, "self-calibration set"), 1);
        sensor_sample_t s;
        HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
        HAC_CHECK(s.co2_ppm.status == VAL_OK);
        HAC_CHECK(s.temperature_c.status == VAL_WARMUP);  // another mode, another warmth
        rig_done(r);
    }
}

static void an_scd40_gone_on_with_goes_on_as_it_can(void)
{
    rig_t *r = rig_after_a_reset(SCD4X_MODE_PERIODIC, SCD4X_RHT_WARMUP_MS);
    r->sensor.variant_word = SCD41_MODEL_VARIANT_SCD40;
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->set_interval(r->src, BATTERY_INTERVAL_MS), HAL_ERR_UNSUPPORTED);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK(r->sensor.state == SCD41_MODEL_PERIODIC);
    rig_done(r);
}

static void a_sensor_gone_on_with_is_stopped_for_a_sleep(void)
{
    rig_t *r = rig_after_a_reset(SCD4X_MODE_PERIODIC, SCD4X_RHT_WARMUP_MS);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(suspend(r), HAL_OK);
    HAC_CHECK(r->sensor.state == SCD41_MODEL_IDLE);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK(r->sensor.state == SCD41_MODEL_PERIODIC);
    rig_done(r);
}

static void without_the_stop_a_measuring_sensor_refuses_init(void)
{
    // What init()'s first command is for: Sensirion's driver, asked for the
    // serial number while the sensor measures, is refused.
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    scd41_model_set_measuring(&r->sensor, 0u);
    advance(r, 100u);
    HAC_CHECK_EQ_INT(
        scd4x_hal_claim(r, adp_i2c_fake_port(&r->bus), adp_clock_virtual_port(&r->clock)), HAL_OK);
    scd4x_init(ADDR);
    uint16_t words[3];
    HAC_CHECK(scd4x_get_serial_number(words, 3u) != NO_ERROR);
    HAC_CHECK_EQ_INT((int)r->sensor.stats.rejected, 1);
    scd4x_hal_release(r);
}

static void init_waits_out_the_power_up_time(void)
{
    // The supply has only just risen: the model refuses its address for
    // 30 ms. init() must not be refused.
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT((int)r->sensor.stats.nacked_while_busy, 0);
    rig_done(r);
}

static void every_vendor_wait_is_at_least_the_datasheets(void)
{
    // The model refuses its address inside every execution time, so a wait
    // in Sensirion's code shorter than the datasheet's would show here.
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    start_and_warm_up(r);
    sensor_sample_t s;
    for (int i = 0; i < 5; i++) {
        HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    }
    HAC_CHECK_EQ_INT(scd4x_source_set_ambient_pressure(&r->source, 1000.0f), HAL_OK);
    HAC_CHECK_EQ_INT(suspend(r), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT((int)r->sensor.stats.nacked_while_busy, 0);
    HAC_CHECK_EQ_INT((int)r->sensor.stats.rejected, 0);
    rig_done(r);
}

static void an_absent_sensor_fails_init_as_not_found(void)
{
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, false);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_ERR_NOT_FOUND);
    HAC_CHECK_EQ_INT(log_count(&r->log, "step=stop_periodic_measurement status=not_found"), 1);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_ERR_INVALID_ARG);
    HAC_CHECK_EQ_INT(r->src->read(r->src, &s), HAL_ERR_NOT_READY);
    rig_done(r);
}

static void an_scd40_is_refused_single_shot_mode_but_measures_periodically(void)
{
    rig_t *r = rig_make(SCD4X_MODE_SINGLE_SHOT, true);
    r->sensor.variant_word = SCD41_MODEL_VARIANT_SCD40;
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_ERR_UNSUPPORTED);
    rig_done(r);

    r = rig_make(SCD4X_MODE_PERIODIC, true);
    r->sensor.variant_word = SCD41_MODEL_VARIANT_SCD40;
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(log_count(&r->log, "variant=SCD40"), 1);
    rig_done(r);
}

static void only_one_source_can_hold_the_hal(void)
{
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);

    scd4x_source_t second;
    const scd4x_source_config_t cfg = r->source.cfg;
    HAC_CHECK_EQ_INT(scd4x_source_setup(&second, &cfg), HAL_OK);
    HAC_CHECK_EQ_INT(second.port.init(&second.port), HAL_ERR_BUSY);
    second.port.deinit(&second.port);

    rig_done(r);  // releases it
    HAC_CHECK_EQ_INT(second.port.init(&second.port), HAL_OK);
    second.port.deinit(&second.port);
}

// --- periodic readings ---------------------------------------------------------

static void readings_are_warmup_first_then_ok(void)
{
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(r->src->ready_in_ms(r->src), 0);  // not started
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->ready_in_ms(r->src), SCD4X_PERIODIC_INTERVAL_MS);
    HAC_CHECK_EQ_INT(r->src->read(r->src, &s), HAL_ERR_NOT_READY);  // too early

    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK(s.co2_ppm.status == VAL_WARMUP);
    HAC_CHECK(s.temperature_c.status == VAL_WARMUP);
    HAC_CHECK(s.humidity_rh.status == VAL_WARMUP);
    HAC_CHECK_EQ_INT(s.co2_ppm.source_id, SOURCE_ID);

    // CO2 is good first; the sensor's own warmth settles more slowly.
    advance(r, SCD4X_CO2_WARMUP_MS);
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK(s.co2_ppm.status == VAL_OK);
    HAC_CHECK_EQ_F32(s.co2_ppm.value, 650.0f, 0.0f);
    HAC_CHECK(s.temperature_c.status == VAL_WARMUP);
    HAC_CHECK(s.humidity_rh.status == VAL_WARMUP);

    advance(r, SCD4X_RHT_WARMUP_MS - SCD4X_CO2_WARMUP_MS);
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK(s.temperature_c.status == VAL_OK);
    HAC_CHECK(s.humidity_rh.status == VAL_OK);
    HAC_CHECK_EQ_F32(s.temperature_c.value, 21.5f, 0.01f);
    HAC_CHECK_EQ_F32(s.humidity_rh.value, 45.0f, 0.01f);
    HAC_CHECK_EQ_U64(s.co2_ppm.ts_ms, r->clock.now_ms);
    HAC_CHECK(s.pressure_hpa.status == VAL_UNAVAILABLE);
    HAC_CHECK(s.gas_resistance_ohm.status == VAL_UNAVAILABLE);
    rig_done(r);
}

static void each_warm_up_ends_at_its_own_time_after_the_first_start(void)
{
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    const uint64_t started_ms = r->clock.now_ms;

    uint64_t co2_ok_ms = 0u;
    uint64_t rht_ok_ms = 0u;
    while (rht_ok_ms == 0u && r->clock.now_ms < started_ms + 2u * SCD4X_RHT_WARMUP_MS) {
        sensor_sample_t s;
        HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
        HAC_CHECK(s.temperature_c.status == s.humidity_rh.status);
        if (co2_ok_ms == 0u && s.co2_ppm.status == VAL_OK) {
            co2_ok_ms = r->clock.now_ms;
        }
        if (s.temperature_c.status == VAL_OK) {
            rht_ok_ms = r->clock.now_ms;
        }
    }
    // The first reading at or after the end, so within one interval of it.
    HAC_CHECK(co2_ok_ms >= started_ms + SCD4X_CO2_WARMUP_MS);
    HAC_CHECK(co2_ok_ms <= started_ms + SCD4X_CO2_WARMUP_MS + 2u * SCD4X_PERIODIC_INTERVAL_MS);
    HAC_CHECK(rht_ok_ms >= started_ms + SCD4X_RHT_WARMUP_MS);
    HAC_CHECK(rht_ok_ms <= started_ms + SCD4X_RHT_WARMUP_MS + 2u * SCD4X_PERIODIC_INTERVAL_MS);
    rig_done(r);
}

static void a_sensor_started_over_warms_up_again(void)
{
    // As the sensor manager does with one that stopped answering.
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    start_and_warm_up(r);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK(s.temperature_c.status == VAL_OK);

    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK(s.co2_ppm.status == VAL_WARMUP);
    HAC_CHECK(s.temperature_c.status == VAL_WARMUP);
    HAC_CHECK(s.humidity_rh.status == VAL_WARMUP);
    rig_done(r);
}

static void a_sensor_with_nothing_new_is_not_ready(void)
{
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    start_and_warm_up(r);
    r->sensor.faults.hold_data = true;

    sensor_sample_t s;
    memset(&s, 0xA5, sizeof s);
    advance(r, SCD4X_PERIODIC_INTERVAL_MS);
    HAC_CHECK_EQ_INT(r->src->read(r->src, &s), HAL_ERR_NOT_READY);
    HAC_CHECK_EQ_INT(r->src->ready_in_ms(r->src), SCD4X_NOT_READY_RETRY_MS);
    uint8_t untouched[sizeof s];
    memset(untouched, 0xA5, sizeof untouched);
    HAC_CHECK(memcmp(&s, untouched, sizeof s) == 0);  // out is left alone

    r->sensor.faults.hold_data = false;
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    rig_done(r);
}

static void a_read_header_refused_after_the_command_is_not_yet_not_gone(void)
{
    // read_measurement acknowledged, its read header refused: the sensor has
    // nothing buffered (datasheet 3.6.2). That is "not yet", even past the
    // shot's window and its grace, where a refused address would be "gone".
    rig_t *r = rig_make(SCD4X_MODE_SINGLE_SHOT, true);
    r->sensor.faults.hold_data = true;
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);

    sensor_sample_t s;
    advance(r, SCD4X_SINGLE_SHOT_MS + SCD4X_BUSY_GRACE_MS);
    HAC_CHECK_EQ_INT(r->src->read(r->src, &s), HAL_ERR_NOT_READY);
    HAC_CHECK_EQ_INT((int)r->sensor.stats.reads_without_data, 1);
    HAC_CHECK_EQ_INT(r->src->ready_in_ms(r->src), SCD4X_NOT_READY_RETRY_MS);
    HAC_CHECK_EQ_INT(log_count(&r->log, "read failed"), 0);

    r->sensor.faults.hold_data = false;
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);  // another shot
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    rig_done(r);
}

// --- failures ------------------------------------------------------------------

static void a_bad_crc_is_an_io_error_and_every_field_an_error(void)
{
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    start_and_warm_up(r);
    advance(r, SCD4X_PERIODIC_INTERVAL_MS);
    r->sensor.faults.corrupt_crc = 1u;

    sensor_sample_t s;
    HAC_CHECK_EQ_INT(r->src->read(r->src, &s), HAL_ERR_IO);
    HAC_CHECK(all_error(&s));
    HAC_CHECK_EQ_U64(s.co2_ppm.ts_ms, r->clock.now_ms);
    HAC_CHECK_EQ_INT(s.co2_ppm.source_id, SOURCE_ID);
    // Not polled faster than the sensor measures.
    HAC_CHECK_EQ_INT(r->src->ready_in_ms(r->src), SCD4X_PERIODIC_INTERVAL_MS);

    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);  // and it recovers
    HAC_CHECK(s.co2_ppm.status == VAL_OK);
    rig_done(r);
}

static void a_bad_crc_on_the_measurement_itself_is_an_io_error(void)
{
    // Single shot reads no data-ready word first, so the corrupted word is
    // the measurement's.
    rig_t *r = rig_make(SCD4X_MODE_SINGLE_SHOT, true);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    advance(r, SCD4X_SINGLE_SHOT_MS);
    r->sensor.faults.corrupt_crc = 1u;
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(r->src->read(r->src, &s), HAL_ERR_IO);
    HAC_CHECK(all_error(&s));
    HAC_CHECK_EQ_INT(r->src->read(r->src, &s), HAL_ERR_NOT_READY);  // the shot is gone
    rig_done(r);
}

static void a_byte_refused_mid_transfer_is_an_io_error(void)
{
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    start_and_warm_up(r);
    advance(r, SCD4X_PERIODIC_INTERVAL_MS);
    r->sensor.faults.nack_data = 1u;

    sensor_sample_t s;
    HAC_CHECK_EQ_INT(r->src->read(r->src, &s), HAL_ERR_IO);
    HAC_CHECK(all_error(&s));
    rig_done(r);
}

static void a_sensor_that_stops_answering_is_not_found_and_logged_once(void)
{
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    start_and_warm_up(r);

    sensor_sample_t s;
    r->sensor.faults.nack_address = 2u;
    advance(r, SCD4X_PERIODIC_INTERVAL_MS);
    HAC_CHECK_EQ_INT(r->src->read(r->src, &s), HAL_ERR_NOT_FOUND);
    HAC_CHECK(all_error(&s));
    advance(r, r->src->ready_in_ms(r->src));
    HAC_CHECK_EQ_INT(r->src->read(r->src, &s), HAL_ERR_NOT_FOUND);
    HAC_CHECK_EQ_INT(log_count(&r->log, "read failed"), 1);

    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK_EQ_INT(log_count(&r->log, "reading again"), 1);
    rig_done(r);
}

static void a_stalled_bus_is_a_timeout(void)
{
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    start_and_warm_up(r);
    advance(r, SCD4X_PERIODIC_INTERVAL_MS);
    adp_i2c_fake_hold_scl(&r->bus, true);
    const uint64_t before = r->clock.now_ms;

    sensor_sample_t s;
    HAC_CHECK_EQ_INT(r->src->read(r->src, &s), HAL_ERR_TIMEOUT);
    HAC_CHECK(all_error(&s));
    HAC_CHECK_EQ_U64(r->clock.now_ms - before, PORT_I2C_TRANSFER_TIMEOUT_MS);  // one deadline
    adp_i2c_fake_hold_scl(&r->bus, false);
    rig_done(r);
}

// --- a bus that is another caller's -------------------------------------------

// As when USB is plugged in on a battery: the touch controller is being read while the
// radio starts (docs/hardware/board_log.md, "The SCD41's start that failed at a USB plug").
static void another_callers_transfer_is_waited_out(void)
{
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    adp_i2c_fake_hold_bus(&r->bus, ADP_I2C_FAKE_LONGEST_HOLD_MS);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK(r->sensor.state == SCD41_MODEL_PERIODIC);

    advance(r, SCD4X_PERIODIC_INTERVAL_MS);
    adp_i2c_fake_hold_bus(&r->bus, ADP_I2C_FAKE_LONGEST_HOLD_MS);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(r->src->read(r->src, &s), HAL_OK);
    rig_done(r);
}

// Longer than any transfer waits: said as it is, and nothing begun.
static void a_start_on_a_bus_that_stays_taken_is_not_now(void)
{
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    adp_i2c_fake_hold_bus(&r->bus, 2u * PORT_I2C_TRANSFER_TIMEOUT_MS);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_ERR_BUSY);
    HAC_CHECK(r->sensor.state == SCD41_MODEL_IDLE);
    advance(r, PORT_I2C_TRANSFER_TIMEOUT_MS);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK(r->sensor.state == SCD41_MODEL_PERIODIC);
    rig_done(r);
}

// --- single shot: busy, not absent -------------------------------------------

static void a_single_shot_is_not_disturbed_while_it_measures(void)
{
    rig_t *r = rig_make(SCD4X_MODE_SINGLE_SHOT, true);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->ready_in_ms(r->src), SCD4X_SINGLE_SHOT_MS);

    const uint32_t transfers = r->bus.transfers;
    sensor_sample_t s;
    advance(r, SCD4X_SINGLE_SHOT_MS - 1u);
    HAC_CHECK_EQ_INT(r->src->read(r->src, &s), HAL_ERR_NOT_READY);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_ERR_BUSY);
    HAC_CHECK_EQ_INT(scd4x_source_set_ambient_pressure(&r->source, 1013.0f), HAL_ERR_BUSY);
    HAC_CHECK_EQ_INT(suspend(r), HAL_ERR_BUSY);
    HAC_CHECK_EQ_INT((int)(r->bus.transfers - transfers), 0);  // the bus was left alone

    advance(r, 1u);
    HAC_CHECK_EQ_INT(suspend(r), HAL_ERR_BUSY);  // not collected yet
    HAC_CHECK_EQ_INT(r->src->read(r->src, &s), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->read(r->src, &s), HAL_ERR_NOT_READY);  // one shot, one reading
    HAC_CHECK_EQ_INT((int)r->sensor.stats.nacked_while_busy, 0);
    rig_done(r);
}

static void a_slow_single_shot_is_busy_within_the_grace(void)
{
    rig_t *r = rig_make(SCD4X_MODE_SINGLE_SHOT, true);
    r->sensor.faults.single_shot_overrun_ms = SCD4X_BUSY_GRACE_MS / 2u;
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);

    sensor_sample_t s;
    advance(r, SCD4X_SINGLE_SHOT_MS);
    HAC_CHECK_EQ_INT(r->src->read(r->src, &s), HAL_ERR_NOT_READY);  // refused: still measuring
    HAC_CHECK_EQ_INT(r->sensor.stats.nacked_while_busy, 1);
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    rig_done(r);
}

static void a_single_shot_refused_past_the_grace_is_not_found(void)
{
    rig_t *r = rig_make(SCD4X_MODE_SINGLE_SHOT, true);
    r->sensor.faults.single_shot_overrun_ms = 3u * SCD4X_BUSY_GRACE_MS;
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);

    sensor_sample_t s;
    advance(r, SCD4X_SINGLE_SHOT_MS);
    hal_status_t status = HAL_ERR_NOT_READY;
    while (status == HAL_ERR_NOT_READY && r->clock.now_ms < 2u * SCD4X_SINGLE_SHOT_MS) {
        status = r->src->read(r->src, &s);
        advance(r, r->src->ready_in_ms(r->src));
    }
    HAC_CHECK_EQ_INT(status, HAL_ERR_NOT_FOUND);
    HAC_CHECK(all_error(&s));
    rig_done(r);
}

// --- ranges --------------------------------------------------------------------

static sensor_sample_t reading_of(rig_t *r, float co2, float t, float rh)
{
    r->air = (air_t){.co2_ppm = co2, .temperature_c = t, .humidity_rh = rh};
    sensor_sample_t s;
    memset(&s, 0, sizeof s);
    advance(r, SCD4X_PERIODIC_INTERVAL_MS);
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    return s;
}

static void values_outside_the_datasheets_range_are_errors(void)
{
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    start_and_warm_up(r);

    sensor_sample_t s = reading_of(r, 0.0f, 21.0f, 40.0f);
    HAC_CHECK(s.co2_ppm.status == VAL_ERROR);  // 0 ppm: "no CO2 value"
    HAC_CHECK(s.temperature_c.status == VAL_OK);
    s = reading_of(r, (float)SCD4X_CO2_MIN_PPM, 21.0f, 40.0f);
    HAC_CHECK(s.co2_ppm.status == VAL_OK);
    s = reading_of(r, (float)SCD4X_CO2_MAX_PPM, 21.0f, 40.0f);
    HAC_CHECK(s.co2_ppm.status == VAL_OK);
    HAC_CHECK_EQ_F32(s.co2_ppm.value, 40000.0f, 0.0f);
    s = reading_of(r, (float)SCD4X_CO2_MAX_PPM + 1.0f, 21.0f, 40.0f);
    HAC_CHECK(s.co2_ppm.status == VAL_ERROR);

    // -10 C and 60 C land on exact words (13107 and 39321).
    s = reading_of(r, 600.0f, SCD4X_TEMPERATURE_MIN_C, 40.0f);
    HAC_CHECK(s.temperature_c.status == VAL_OK);
    HAC_CHECK_EQ_F32(s.temperature_c.value, -10.0f, 0.0f);
    s = reading_of(r, 600.0f, SCD4X_TEMPERATURE_MAX_C, 40.0f);
    HAC_CHECK(s.temperature_c.status == VAL_OK);
    HAC_CHECK_EQ_F32(s.temperature_c.value, 60.0f, 0.0f);
    s = reading_of(r, 600.0f, SCD4X_TEMPERATURE_MIN_C - 0.01f, 40.0f);
    HAC_CHECK(s.temperature_c.status == VAL_ERROR);
    HAC_CHECK(s.co2_ppm.status == VAL_OK);  // each field judged alone
    s = reading_of(r, 600.0f, SCD4X_TEMPERATURE_MAX_C + 0.01f, 40.0f);
    HAC_CHECK(s.temperature_c.status == VAL_ERROR);

    s = reading_of(r, 600.0f, 21.0f, SCD4X_HUMIDITY_MIN_RH);
    HAC_CHECK(s.humidity_rh.status == VAL_OK);
    s = reading_of(r, 600.0f, 21.0f, SCD4X_HUMIDITY_MAX_RH);
    HAC_CHECK(s.humidity_rh.status == VAL_OK);
    HAC_CHECK_EQ_F32(s.humidity_rh.value, 100.0f, 0.0f);
    rig_done(r);
}

static void an_out_of_range_value_is_an_error_even_during_warm_up(void)
{
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    r->air.co2_ppm = 0.0f;
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK(s.co2_ppm.status == VAL_ERROR);
    HAC_CHECK(s.temperature_c.status == VAL_WARMUP);
    rig_done(r);
}

// --- ambient pressure, suspend --------------------------------------------------

static void ambient_pressure_reaches_the_sensor_within_its_range(void)
{
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    HAC_CHECK_EQ_INT(scd4x_source_set_ambient_pressure(&r->source, 1000.0f), HAL_ERR_INVALID_ARG);
    start_and_warm_up(r);  // measuring: the command is allowed (3.7.5)

    HAC_CHECK_EQ_INT(scd4x_source_set_ambient_pressure(&r->source, 1013.25f), HAL_OK);
    HAC_CHECK_EQ_INT(r->sensor.ambient_pressure_hpa, 1013);
    HAC_CHECK_EQ_INT(scd4x_source_set_ambient_pressure(&r->source, SCD4X_AMBIENT_PRESSURE_MIN_HPA),
                     HAL_OK);
    HAC_CHECK_EQ_INT(r->sensor.ambient_pressure_hpa, 700);
    HAC_CHECK_EQ_INT(scd4x_source_set_ambient_pressure(&r->source, SCD4X_AMBIENT_PRESSURE_MAX_HPA),
                     HAL_OK);
    HAC_CHECK_EQ_INT(r->sensor.ambient_pressure_hpa, 1200);

    const uint32_t transfers = r->bus.transfers;
    HAC_CHECK_EQ_INT(scd4x_source_set_ambient_pressure(&r->source, 699.9f), HAL_ERR_INVALID_ARG);
    HAC_CHECK_EQ_INT(scd4x_source_set_ambient_pressure(&r->source, 1200.1f), HAL_ERR_INVALID_ARG);
    HAC_CHECK_EQ_INT(scd4x_source_set_ambient_pressure(&r->source, NAN), HAL_ERR_INVALID_ARG);
    HAC_CHECK_EQ_INT((int)(r->bus.transfers - transfers), 0);
    HAC_CHECK_EQ_INT(r->sensor.ambient_pressure_hpa, 1200);
    HAC_CHECK_EQ_INT((int)r->sensor.stats.rejected, 0);
    rig_done(r);
}

static void suspend_stops_periodic_measurement_and_start_resumes_it(void)
{
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    start_and_warm_up(r);
    HAC_CHECK_EQ_INT(suspend(r), HAL_OK);
    HAC_CHECK_EQ_INT((int)s_state_size, 0);  // stopped: after a sleep it starts with init()
    HAC_CHECK(r->sensor.state == SCD41_MODEL_IDLE);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(r->src->read(r->src, &s), HAL_ERR_NOT_READY);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK(r->sensor.state == SCD41_MODEL_PERIODIC);
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    // The warm-ups are counted once, from the first start.
    HAC_CHECK(s.co2_ppm.status == VAL_OK);
    HAC_CHECK(s.temperature_c.status == VAL_OK);
    rig_done(r);
}

// --- the HAL glue --------------------------------------------------------------

static void after_a_deep_sleep_the_single_shots_go_on(void)
{
    rig_t *r = rig_make(SCD4X_MODE_SINGLE_SHOT, true);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(scd4x_source_set_ambient_pressure(&r->source, 951.0f), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK(s.temperature_c.status == VAL_WARMUP);
    HAC_CHECK_EQ_INT(suspend(r), HAL_OK);

    // Past the warm-up, which counts from the first shot and not from the wake.
    advance(r, SCD4X_RHT_WARMUP_MS);
    memset(&r->source, 0xA5, sizeof r->source);
    source_make(r, SCD4X_MODE_SINGLE_SHOT);
    const uint32_t transfers = r->bus.transfers;
    HAC_CHECK_EQ_INT(r->src->resume(r->src, s_state, s_state_size), HAL_OK);
    HAC_CHECK_EQ_INT((int)(r->bus.transfers - transfers), 0);
    HAC_CHECK(r->source.kept.variant == SCD4X_VARIANT_SCD41);
    HAC_CHECK_EQ_INT(r->sensor.ambient_pressure_hpa, 951);  // init() would have lost it

    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK(s.co2_ppm.status == VAL_OK);
    HAC_CHECK(s.temperature_c.status == VAL_OK);
    rig_done(r);
}

// --- asleep (docs/adr/0054) ------------------------------------------------------

// A sensor put to sleep, and the ESP32 reset: nothing is known of it.
static rig_t *rig_asleep(scd4x_mode_t next_mode)
{
    rig_t *r = rig_make(SCD4X_MODE_SINGLE_SHOT, true);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(log_count(&r->log, "woken=false"), 1);
    HAC_CHECK_EQ_INT(suspend(r), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->power_down(r->src), HAL_OK);
    HAC_CHECK(r->sensor.state == SCD41_MODEL_SLEEP);
    source_make(r, next_mode);
    return r;
}

static void a_sensor_asleep_hears_only_init(void)
{
    rig_t *r = rig_make(SCD4X_MODE_SINGLE_SHOT, true);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(r->src->power_down(r->src), HAL_ERR_NOT_READY);  // before init()
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->power_down(r->src), HAL_OK);

    const uint32_t transfers = r->bus.transfers;
    HAC_CHECK(r->src->start(r->src) != HAL_OK);
    HAC_CHECK(r->src->read(r->src, &s) != HAL_OK);
    HAC_CHECK(r->src->look(r->src, &s) != HAL_OK);
    HAC_CHECK(r->src->power_down(r->src) != HAL_OK);
    HAC_CHECK_EQ_INT(suspend(r), HAL_OK);
    HAC_CHECK_EQ_U64(s_state_size, 0u);  // nothing to go on with
    HAC_CHECK_EQ_INT((int)(r->bus.transfers - transfers), 0);
    HAC_CHECK(r->sensor.state == SCD41_MODEL_SLEEP);

    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK(r->sensor.state == SCD41_MODEL_IDLE);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    rig_done(r);
}

// Whatever reset the chip meanwhile: nothing but the sensor's silence says that it is asleep,
// and it is not to be taken for one that measures. `wake_up_alone`: the datasheet's sensor,
// and not the board's, which any command wakes.
static void init_wakes_a_sensor(bool wake_up_alone, uint32_t in_ms)
{
    rig_t *r = rig_asleep(SCD4X_MODE_PERIODIC);
    r->sensor.only_wake_up_wakes = wake_up_alone;
    r->sensor.wakes_in_ms = in_ms;
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(log_count(&r->log, "woken=true"), 1);
    HAC_CHECK(!r->source.found_measuring);
    HAC_CHECK(r->source.kept.variant == SCD4X_VARIANT_SCD41);     // it says who it is again
    HAC_CHECK_EQ_INT((int)r->sensor.stats.nacked_while_busy, 0);  // its 30 ms waited out
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK(r->sensor.state == SCD41_MODEL_PERIODIC);
    rig_done(r);
}

static void init_wakes_a_sensor_that_an_earlier_boot_put_to_sleep(void)
{
    init_wakes_a_sensor(false, 0u);
    init_wakes_a_sensor(false, SCD4X_WAKE_UP_MS);
    init_wakes_a_sensor(true, 0u);
    init_wakes_a_sensor(true, SCD4X_WAKE_UP_MS);
}

// Sensirion's operation guide for the sensor, Table 1: "First measurement after wake-up must
// be discarded". On a battery the next one is minutes later, and good.
static void the_first_measurement_after_a_wake_up_is_discarded(void)
{
    rig_t *r = rig_asleep(SCD4X_MODE_SINGLE_SHOT);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK(s.co2_ppm.status == VAL_WARMUP);
    HAC_CHECK(s.temperature_c.status == VAL_WARMUP);
    HAC_CHECK(s.humidity_rh.status == VAL_WARMUP);

    advance(r, BATTERY_INTERVAL_MS);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK(s.co2_ppm.status == VAL_OK);
    HAC_CHECK(s.temperature_c.status == VAL_OK);
    rig_done(r);
}

static void a_sensor_is_put_to_sleep_only_from_idle(void)
{
    rig_t *r = rig_make(SCD4X_MODE_SINGLE_SHOT, true);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->power_down(r->src), HAL_ERR_BUSY);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);  // the shot is none the worse
    rig_done(r);

    // One that a reset left measuring, too, until suspend() has stopped it.
    r = rig_after_a_reset(SCD4X_MODE_PERIODIC, SCD4X_RHT_WARMUP_MS);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->power_down(r->src), HAL_ERR_BUSY);
    HAC_CHECK_EQ_INT(suspend(r), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->power_down(r->src), HAL_OK);
    HAC_CHECK(r->sensor.state == SCD41_MODEL_SLEEP);
    rig_done(r);
}

static void a_sensor_that_could_not_be_put_to_sleep_goes_on(void)
{
    rig_t *r = rig_make(SCD4X_MODE_SINGLE_SHOT, true);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    r->sensor.faults.nack_data = 1u;
    HAC_CHECK_EQ_INT(r->src->power_down(r->src), HAL_ERR_IO);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    rig_done(r);

    r = rig_make(SCD4X_MODE_PERIODIC, true);
    r->sensor.variant_word = SCD41_MODEL_VARIANT_SCD40;  // it has no such command
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    const uint32_t transfers = r->bus.transfers;
    HAC_CHECK_EQ_INT(r->src->power_down(r->src), HAL_ERR_UNSUPPORTED);
    HAC_CHECK_EQ_INT((int)(r->bus.transfers - transfers), 0);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    rig_done(r);
}

static void resume_takes_only_its_own_state(void)
{
    rig_t *r = rig_make(SCD4X_MODE_SINGLE_SHOT, true);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    s_state_size = sizeof(scd4x_kept_t) - 1u;
    HAC_CHECK_EQ_INT(r->src->suspend(r->src, s_state, &s_state_size), HAL_ERR_NO_MEM);
    HAC_CHECK_EQ_INT(suspend(r), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->resume(r->src, s_state, s_state_size + 1u), HAL_ERR_INVALID_ARG);
    rig_done(r);
}

// Only single shots leave a state, so a source set up for a USB supply goes on with
// them too, until it hears of another interval.
static void what_goes_on_after_a_sleep_goes_on_in_single_shots(void)
{
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    HAC_CHECK_EQ_INT(r->src->set_interval(r->src, BATTERY_INTERVAL_MS), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(suspend(r), HAL_OK);
    HAC_CHECK(s_state_size > 0u);
    source_make(r, SCD4X_MODE_PERIODIC);
    HAC_CHECK_EQ_INT(r->src->resume(r->src, s_state, s_state_size), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK(r->sensor.state == SCD41_MODEL_IDLE);
    HAC_CHECK(r->sensor.single_shot_pending);
    rig_done(r);
}

// --- the interval, and what it makes of the mode ----------------------------------

static void the_interval_chooses_the_mode_before_init(void)
{
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    const uint32_t transfers = r->bus.transfers;
    HAC_CHECK_EQ_INT(r->src->set_interval(r->src, SCD4X_PERIODIC_INTERVAL_MS), HAL_OK);
    HAC_CHECK(r->source.mode == SCD4X_MODE_PERIODIC);  // as often as it measures itself
    HAC_CHECK_EQ_INT(r->src->set_interval(r->src, SCD4X_PERIODIC_INTERVAL_MS + 1u), HAL_OK);
    HAC_CHECK(r->source.mode == SCD4X_MODE_SINGLE_SHOT);
    HAC_CHECK_EQ_INT((int)(r->bus.transfers - transfers), 0);

    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(log_count(&r->log, "mode=single_shot"), 1);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK(r->sensor.single_shot_pending);
    rig_done(r);
}

static void a_longer_interval_ends_the_periodic_measurement(void)
{
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    start_and_warm_up(r);
    HAC_CHECK_EQ_INT(r->src->set_interval(r->src, BATTERY_INTERVAL_MS), HAL_OK);
    HAC_CHECK(r->sensor.state == SCD41_MODEL_IDLE);
    const uint64_t changed_ms = r->clock.now_ms;
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(r->src->read(r->src, &s), HAL_ERR_NOT_READY);
    HAC_CHECK_EQ_INT(r->src->look(r->src, &s), HAL_OK);  // no measurement is under way
    // Said again, it is no change.
    const uint32_t transfers = r->bus.transfers;
    HAC_CHECK_EQ_INT(r->src->set_interval(r->src, 2u * BATTERY_INTERVAL_MS), HAL_OK);
    HAC_CHECK_EQ_INT((int)(r->bus.transfers - transfers), 0);

    // CO2 goes on; temperature and humidity settle again, by the sensor's new warmth.
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK(s.co2_ppm.status == VAL_OK);
    HAC_CHECK(s.temperature_c.status == VAL_WARMUP && s.humidity_rh.status == VAL_WARMUP);
    advance(r, changed_ms + SCD4X_RHT_WARMUP_MS - r->clock.now_ms);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK(s.temperature_c.status == VAL_OK && s.humidity_rh.status == VAL_OK);
    HAC_CHECK_EQ_INT((int)r->sensor.stats.rejected, 0);
    rig_done(r);
}

static void a_shorter_interval_waits_for_the_shot_under_way(void)
{
    rig_t *r = rig_make(SCD4X_MODE_SINGLE_SHOT, true);
    start_and_warm_up(r);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->set_interval(r->src, SCD4X_PERIODIC_INTERVAL_MS), HAL_ERR_BUSY);
    HAC_CHECK(r->source.mode == SCD4X_MODE_SINGLE_SHOT);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->set_interval(r->src, SCD4X_PERIODIC_INTERVAL_MS), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK(r->sensor.state == SCD41_MODEL_PERIODIC);
    rig_done(r);
}

static void an_scd40_goes_on_as_it_can(void)
{
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    r->sensor.variant_word = SCD41_MODEL_VARIANT_SCD40;
    start_and_warm_up(r);
    HAC_CHECK_EQ_INT(r->src->set_interval(r->src, BATTERY_INTERVAL_MS), HAL_ERR_UNSUPPORTED);
    HAC_CHECK(r->sensor.state == SCD41_MODEL_PERIODIC);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK(s.temperature_c.status == VAL_OK);
    rig_done(r);
}

// The sensor did not hear the stop: the failure is told, and init() brings it to the
// mode it was asked for.
static void a_change_that_fails_is_kept_for_init(void)
{
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    start_and_warm_up(r);
    r->sensor.faults.nack_address = 1u;
    HAC_CHECK_EQ_INT(r->src->set_interval(r->src, BATTERY_INTERVAL_MS), HAL_ERR_NOT_FOUND);
    HAC_CHECK(r->sensor.state == SCD41_MODEL_PERIODIC);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK(r->sensor.state == SCD41_MODEL_IDLE);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK(r->sensor.single_shot_pending);
    rig_done(r);
}

// HAL_ERR_BUSY promises that nothing has changed (ports/port_sensor.h): not the mode the
// source goes on in, nor what it takes the sensor to be doing.
static void a_change_that_finds_the_bus_taken_has_changed_nothing(void)
{
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    start_and_warm_up(r);
    adp_i2c_fake_hold_bus(&r->bus, 2u * PORT_I2C_TRANSFER_TIMEOUT_MS);
    HAC_CHECK_EQ_INT(r->src->set_interval(r->src, BATTERY_INTERVAL_MS), HAL_ERR_BUSY);
    HAC_CHECK(r->source.mode == SCD4X_MODE_PERIODIC);
    HAC_CHECK(r->sensor.state == SCD41_MODEL_PERIODIC);
    advance(r, PORT_I2C_TRANSFER_TIMEOUT_MS);

    // Still measuring, and read as before.
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK(s.temperature_c.status == VAL_OK);

    // Asked again, it changes: the sensor is stopped first.
    HAC_CHECK_EQ_INT(r->src->set_interval(r->src, BATTERY_INTERVAL_MS), HAL_OK);
    HAC_CHECK(r->sensor.state == SCD41_MODEL_IDLE);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK(r->sensor.single_shot_pending);
    HAC_CHECK_EQ_INT((int)r->sensor.stats.rejected, 0);
    rig_done(r);
}

// --- a look at temperature and humidity ---------------------------------------------

static void a_look_reads_temperature_and_humidity_alone(void)
{
    rig_t *r = rig_make(SCD4X_MODE_SINGLE_SHOT, true);
    start_and_warm_up(r);
    r->air.temperature_c = 23.0f;
    r->air.humidity_rh = 55.0f;
    const uint64_t before_ms = r->clock.now_ms;
    sensor_sample_t s;
    memset(&s, 0xA5, sizeof s);
    HAC_CHECK_EQ_INT(r->src->look(r->src, &s), HAL_OK);
    HAC_CHECK(r->clock.now_ms - before_ms <= 60u);  // 50 ms of the sensor's, and the bus
    HAC_CHECK_EQ_F32(s.temperature_c.value, 23.0f, 0.01f);
    HAC_CHECK_EQ_F32(s.humidity_rh.value, 55.0f, 0.01f);
    HAC_CHECK(s.temperature_c.status == VAL_OK && s.humidity_rh.status == VAL_OK);
    HAC_CHECK(s.co2_ppm.status == VAL_UNAVAILABLE);
    HAC_CHECK(s.pressure_hpa.status == VAL_UNAVAILABLE);
    HAC_CHECK_EQ_INT(s.temperature_c.source_id, SOURCE_ID);

    // The next shot goes on as if nothing had been.
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK_EQ_F32(s.co2_ppm.value, 650.0f, 0.5f);
    HAC_CHECK_EQ_INT((int)r->sensor.stats.rejected, 0);
    rig_done(r);
}

static void a_look_is_refused_when_the_sensor_cannot(void)
{
    rig_t *r = rig_make(SCD4X_MODE_SINGLE_SHOT, true);
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(r->src->look(r->src, &s), HAL_ERR_NOT_READY);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->look(r->src, &s), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    const uint32_t transfers = r->bus.transfers;
    HAC_CHECK_EQ_INT(r->src->look(r->src, &s), HAL_ERR_BUSY);
    HAC_CHECK_EQ_INT((int)(r->bus.transfers - transfers), 0);
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
    HAC_CHECK(s.temperature_c.status == VAL_WARMUP);
    HAC_CHECK_EQ_INT(r->src->look(r->src, &s), HAL_OK);
    HAC_CHECK(s.temperature_c.status == VAL_WARMUP);  // a look's too
    r->sensor.faults.nack_address = 1u;
    HAC_CHECK_EQ_INT(r->src->look(r->src, &s), HAL_ERR_NOT_FOUND);
    HAC_CHECK_EQ_INT(log_count(&r->log, "failed"), 0);  // no reading's failure
    rig_done(r);

    r = rig_make(SCD4X_MODE_PERIODIC, true);
    start_and_warm_up(r);
    HAC_CHECK_EQ_INT(r->src->look(r->src, &s), HAL_ERR_UNSUPPORTED);
    rig_done(r);
}

static void measuring_more_often_wears_the_calibrations_memory(void)
{
    HAC_CHECK_EQ_INT(scd4x_self_calibration_life_percent(300000u), 100);
    HAC_CHECK_EQ_INT(scd4x_self_calibration_life_percent(600000u), 100);
    HAC_CHECK_EQ_INT(scd4x_self_calibration_life_percent(150000u), 50);
    HAC_CHECK_EQ_INT(scd4x_self_calibration_life_percent(60000u), 20);
}

// The sensor counts every single shot as five minutes; its periods are multiples of 4 h.
static void the_calibrations_periods_follow_the_interval(void)
{
    HAC_CHECK_EQ_INT(scd4x_self_calibration_period_h(156u, 300000u), 156);
    HAC_CHECK_EQ_INT(scd4x_self_calibration_period_h(44u, 300000u), 44);
    HAC_CHECK_EQ_INT(scd4x_self_calibration_period_h(156u, 600000u), 80);
    HAC_CHECK_EQ_INT(scd4x_self_calibration_period_h(44u, 600000u), 24);
    HAC_CHECK_EQ_INT(scd4x_self_calibration_period_h(156u, 60000u), 780);
    HAC_CHECK_EQ_INT(scd4x_self_calibration_period_h(156u, 253372u), 184);  // 341 shots a day
    // 0 would be a correction at once.
    HAC_CHECK_EQ_INT(scd4x_self_calibration_period_h(44u, 24u * 3600u * 1000u), 4);
}

// The two periods in the model's RAM, by the commands that set them.
#define SET_INITIAL_PERIOD 0x2445u
#define SET_STANDARD_PERIOD 0x244eu

static uint16_t setting_of(const rig_t *r, uint16_t set_code)
{
    for (size_t i = 0u; i < SCD41_MODEL_SETTINGS; ++i) {
        if (r->sensor.settings[i].set_code == set_code) {
            return r->sensor.settings[i].value;
        }
    }
    return UINT16_MAX;
}

static void check_periods(const rig_t *r, unsigned initial_h, unsigned standard_h)
{
    HAC_CHECK_EQ_U64(setting_of(r, SET_INITIAL_PERIOD), initial_h);
    HAC_CHECK_EQ_U64(setting_of(r, SET_STANDARD_PERIOD), standard_h);
}

static void one_shot(rig_t *r)
{
    sensor_sample_t s;
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    HAC_CHECK_EQ_INT(read_when_ready(r, &s), HAL_OK);
}

static void the_calibration_is_set_for_the_interval_before_a_shot(void)
{
    rig_t *r = rig_make(SCD4X_MODE_PERIODIC, true);
    HAC_CHECK_EQ_INT(r->src->set_interval(r->src, 600000u), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    one_shot(r);
    check_periods(r, 24u, 80u);
    // Once, and again only for another interval.
    one_shot(r);
    HAC_CHECK_EQ_INT(log_count(&r->log, "self-calibration set"), 1);
    HAC_CHECK_EQ_INT(r->src->set_interval(r->src, 60000u), HAL_OK);
    one_shot(r);
    check_periods(r, 220u, 780u);
    // init() has the sensor load its EEPROM's, which nothing here has written.
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    check_periods(r, 44u, 156u);
    one_shot(r);
    check_periods(r, 220u, 780u);
    // Back on USB it keeps the time itself.
    HAC_CHECK_EQ_INT(r->src->set_interval(r->src, SCD4X_PERIODIC_INTERVAL_MS), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_OK);
    check_periods(r, 44u, 156u);
    // ... and off it once more, the periodic measurement under way.
    HAC_CHECK_EQ_INT(r->src->set_interval(r->src, 600000u), HAL_OK);
    one_shot(r);
    check_periods(r, 24u, 80u);
    HAC_CHECK_EQ_INT((int)r->sensor.stats.rejected, 0);
    rig_done(r);
}

// The sensor keeps its supply through a deep sleep, and with it what it was told.
static void a_sleep_leaves_the_calibration_as_it_was_set(void)
{
    rig_t *r = rig_make(SCD4X_MODE_SINGLE_SHOT, true);
    HAC_CHECK_EQ_INT(r->src->set_interval(r->src, 600000u), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    one_shot(r);
    HAC_CHECK_EQ_INT(suspend(r), HAL_OK);
    memset(&r->source, 0xA5, sizeof r->source);
    source_make(r, SCD4X_MODE_SINGLE_SHOT);
    HAC_CHECK_EQ_INT(r->src->resume(r->src, s_state, s_state_size), HAL_OK);
    one_shot(r);  // whether or not it hears of the interval first
    HAC_CHECK_EQ_INT(r->src->set_interval(r->src, 600000u), HAL_OK);
    one_shot(r);
    check_periods(r, 24u, 80u);
    HAC_CHECK_EQ_INT(log_count(&r->log, "self-calibration set"), 1);
    // ... and a changed setting is told.
    HAC_CHECK_EQ_INT(r->src->set_interval(r->src, BATTERY_INTERVAL_MS), HAL_OK);
    one_shot(r);
    check_periods(r, 44u, 156u);
    rig_done(r);
}

static void a_calibration_not_set_is_tried_at_the_next_start(void)
{
    rig_t *r = rig_make(SCD4X_MODE_SINGLE_SHOT, true);
    HAC_CHECK_EQ_INT(r->src->set_interval(r->src, 600000u), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    r->sensor.faults.nack_data = 1u;
    HAC_CHECK_EQ_INT(r->src->start(r->src), HAL_ERR_IO);
    HAC_CHECK(!r->sensor.single_shot_pending);
    HAC_CHECK_EQ_INT(log_count(&r->log, "self-calibration not set"), 1);
    one_shot(r);
    check_periods(r, 24u, 80u);
    rig_done(r);
}

#define VARIANT_SCD43 0x5440u  // the datasheet's variant bits, Table 31

// Only the SCD41 has the periods; another part measures without.
static void an_scd43_is_not_told_of_periods(void)
{
    rig_t *r = rig_make(SCD4X_MODE_SINGLE_SHOT, true);
    r->sensor.variant_word = VARIANT_SCD43;
    HAC_CHECK_EQ_INT(r->src->set_interval(r->src, 600000u), HAL_OK);
    HAC_CHECK_EQ_INT(r->src->init(r->src), HAL_OK);
    one_shot(r);
    check_periods(r, 44u, 156u);
    rig_done(r);
}

static void the_hal_sleeps_at_least_as_long_as_asked(void)
{
    adp_clock_virtual_t clock;
    adp_clock_virtual_init(&clock, 1.0);
    adp_i2c_fake_t bus;
    adp_i2c_fake_init(&bus, &clock);
    int owner = 0;
    HAC_CHECK_EQ_INT(
        scd4x_hal_claim(&owner, adp_i2c_fake_port(&bus), adp_clock_virtual_port(&clock)), HAL_OK);

    sensirion_i2c_hal_sleep_usec(1u);
    HAC_CHECK_EQ_U64(clock.now_ms, 1u);
    sensirion_i2c_hal_sleep_usec(1000u);
    HAC_CHECK_EQ_U64(clock.now_ms, 2u);
    sensirion_i2c_hal_sleep_usec(1001u);
    HAC_CHECK_EQ_U64(clock.now_ms, 4u);
    sensirion_i2c_hal_sleep_usec(0u);
    HAC_CHECK_EQ_U64(clock.now_ms, 4u);
    scd4x_hal_release(&owner);
}

static void an_unclaimed_hal_touches_no_bus(void)
{
    uint8_t d[3] = {0};
    HAC_CHECK_EQ_INT(sensirion_i2c_hal_read(ADDR, d, sizeof d), I2C_BUS_ERROR);
    HAC_CHECK_EQ_INT(scd4x_hal_last_transfer().status, HAL_ERR_INVALID_ARG);
    HAC_CHECK(scd4x_hal_last_transfer().was_read);
    HAC_CHECK_EQ_INT(sensirion_i2c_hal_write(ADDR, d, sizeof d), I2C_BUS_ERROR);
    HAC_CHECK(!scd4x_hal_last_transfer().was_read);

    int owner = 0;
    HAC_CHECK_EQ_INT(scd4x_hal_claim(&owner, NULL, NULL), HAL_ERR_INVALID_ARG);
    HAC_CHECK_EQ_INT(sensirion_i2c_hal_select_bus(0u), NO_ERROR);
    HAC_CHECK_EQ_INT(sensirion_i2c_hal_select_bus(1u), NOT_IMPLEMENTED_ERROR);
}

static void the_hal_reports_what_the_port_said(void)
{
    adp_clock_virtual_t clock;
    adp_clock_virtual_init(&clock, 1.0);
    adp_i2c_fake_t bus;
    adp_i2c_fake_init(&bus, &clock);
    int owner = 0;
    HAC_CHECK_EQ_INT(
        scd4x_hal_claim(&owner, adp_i2c_fake_port(&bus), adp_clock_virtual_port(&clock)), HAL_OK);

    uint8_t d[2] = {0x36, 0x82};
    HAC_CHECK_EQ_INT(sensirion_i2c_hal_write(ADDR, d, sizeof d), I2C_NACK_ERROR);  // nothing there
    HAC_CHECK_EQ_INT(scd4x_hal_last_transfer().status, HAL_ERR_NOT_FOUND);
    adp_i2c_fake_hold_scl(&bus, true);
    HAC_CHECK_EQ_INT(sensirion_i2c_hal_read(ADDR, d, sizeof d), I2C_BUS_ERROR);
    HAC_CHECK_EQ_INT(scd4x_hal_last_transfer().status, HAL_ERR_TIMEOUT);
    scd4x_hal_release(&owner);
}

int main(void)
{
    HAC_RUN(init_logs_the_serial_number_and_the_variant);
    HAC_RUN(init_goes_on_with_a_sensor_a_reset_left_measuring);
    HAC_RUN(a_reset_soon_after_the_start_leaves_the_rest_of_the_warm_up);
    HAC_RUN(each_start_of_the_periodic_measurement_is_told_of);
    HAC_RUN(init_again_starts_a_measuring_sensor_over);
    HAC_RUN(a_battery_starts_a_measuring_sensor_over);
    HAC_RUN(a_sensor_gone_on_with_can_change_its_mode);
    HAC_RUN(an_scd40_gone_on_with_goes_on_as_it_can);
    HAC_RUN(a_sensor_gone_on_with_is_stopped_for_a_sleep);
    HAC_RUN(without_the_stop_a_measuring_sensor_refuses_init);
    HAC_RUN(init_waits_out_the_power_up_time);
    HAC_RUN(every_vendor_wait_is_at_least_the_datasheets);
    HAC_RUN(an_absent_sensor_fails_init_as_not_found);
    HAC_RUN(an_scd40_is_refused_single_shot_mode_but_measures_periodically);
    HAC_RUN(only_one_source_can_hold_the_hal);
    HAC_RUN(readings_are_warmup_first_then_ok);
    HAC_RUN(each_warm_up_ends_at_its_own_time_after_the_first_start);
    HAC_RUN(a_sensor_started_over_warms_up_again);
    HAC_RUN(a_sensor_with_nothing_new_is_not_ready);
    HAC_RUN(a_read_header_refused_after_the_command_is_not_yet_not_gone);
    HAC_RUN(a_bad_crc_is_an_io_error_and_every_field_an_error);
    HAC_RUN(a_bad_crc_on_the_measurement_itself_is_an_io_error);
    HAC_RUN(a_byte_refused_mid_transfer_is_an_io_error);
    HAC_RUN(a_sensor_that_stops_answering_is_not_found_and_logged_once);
    HAC_RUN(a_stalled_bus_is_a_timeout);
    HAC_RUN(another_callers_transfer_is_waited_out);
    HAC_RUN(a_start_on_a_bus_that_stays_taken_is_not_now);
    HAC_RUN(a_single_shot_is_not_disturbed_while_it_measures);
    HAC_RUN(a_slow_single_shot_is_busy_within_the_grace);
    HAC_RUN(a_single_shot_refused_past_the_grace_is_not_found);
    HAC_RUN(values_outside_the_datasheets_range_are_errors);
    HAC_RUN(an_out_of_range_value_is_an_error_even_during_warm_up);
    HAC_RUN(ambient_pressure_reaches_the_sensor_within_its_range);
    HAC_RUN(suspend_stops_periodic_measurement_and_start_resumes_it);
    HAC_RUN(after_a_deep_sleep_the_single_shots_go_on);
    HAC_RUN(a_sensor_asleep_hears_only_init);
    HAC_RUN(init_wakes_a_sensor_that_an_earlier_boot_put_to_sleep);
    HAC_RUN(the_first_measurement_after_a_wake_up_is_discarded);
    HAC_RUN(a_sensor_is_put_to_sleep_only_from_idle);
    HAC_RUN(a_sensor_that_could_not_be_put_to_sleep_goes_on);
    HAC_RUN(resume_takes_only_its_own_state);
    HAC_RUN(what_goes_on_after_a_sleep_goes_on_in_single_shots);
    HAC_RUN(the_interval_chooses_the_mode_before_init);
    HAC_RUN(a_longer_interval_ends_the_periodic_measurement);
    HAC_RUN(a_shorter_interval_waits_for_the_shot_under_way);
    HAC_RUN(an_scd40_goes_on_as_it_can);
    HAC_RUN(a_change_that_fails_is_kept_for_init);
    HAC_RUN(a_change_that_finds_the_bus_taken_has_changed_nothing);
    HAC_RUN(a_look_reads_temperature_and_humidity_alone);
    HAC_RUN(a_look_is_refused_when_the_sensor_cannot);
    HAC_RUN(measuring_more_often_wears_the_calibrations_memory);
    HAC_RUN(the_calibrations_periods_follow_the_interval);
    HAC_RUN(the_calibration_is_set_for_the_interval_before_a_shot);
    HAC_RUN(a_sleep_leaves_the_calibration_as_it_was_set);
    HAC_RUN(a_calibration_not_set_is_tried_at_the_next_start);
    HAC_RUN(an_scd43_is_not_told_of_periods);
    HAC_RUN(the_hal_sleeps_at_least_as_long_as_asked);
    HAC_RUN(an_unclaimed_hal_touches_no_bus);
    HAC_RUN(the_hal_reports_what_the_port_said);
    return hac_test_summary();
}
