// SPDX-License-Identifier: Apache-2.0
//
// core/sensing/sensor_manager.c over replay sources -- one standing in for the
// SCD41 (CO2, temperature, humidity), one for the BME68x (temperature,
// humidity, pressure, gas) -- each wrapped in fault_inject so a test can
// break it mid-run, on the fake clock, so an hour of backoff costs
// microseconds. The ids and priorities are this file's, as the composition's
// are on the board: nothing in the manager knows which sensor is which.

#ifndef HAC_TEST_TMP_DIR
#error "HAC_TEST_TMP_DIR must be defined by the build (see tests/CMakeLists.txt)"
#endif

#include "sensing/sensor_manager.h"

#include <stdio.h>
#include <string.h>

#include "fake_clock.h"
#include "hac_test.h"
#include "replay/fault_inject.h"
#include "replay/replay_source.h"

#define CO2_ID 1u
#define ENV_ID 2u
#define OTHER_ID 3u

#define INTERVAL_MS 5000u

// The two stand-ins report different temperatures and humidities, so a test
// can tell from the value alone which one the merge took.
#define CO2_SOURCE_PPM 600.0f
#define CO2_SOURCE_T_C 25.0f
#define CO2_SOURCE_RH 40.0f
#define ENV_SOURCE_T_C 21.0f
#define ENV_SOURCE_RH 50.0f
#define ENV_SOURCE_HPA 1000.0f
#define ENV_SOURCE_GAS_OHM 100000.0f

#define VALUE_EPS 0.001f

// A poll may legitimately return "now" when a source used up its steps; it
// must never do so for long, or the caller would spin.
#define MAX_POLLS_AT_ONE_INSTANT 2u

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

typedef struct {
    fake_clock_t clock;
    replay_source_t co2_replay;
    replay_source_t env_replay;
    fault_inject_t co2;
    fault_inject_t env;
    sensor_manager_t mgr;
    air_sample_t air;
    uint64_t deadline;
    uint32_t polls;
    bool spun;  // a poll returned "now" more than MAX_POLLS_AT_ONE_INSTANT times in a row
} fixture_t;

static const uint8_t PREFER_ENV[] = {ENV_ID, CO2_ID};
static const uint8_t ONLY_ENV[] = {ENV_ID};
static const uint8_t ONLY_CO2[] = {CO2_ID};

static void set_board_priorities(sensor_manager_t *m)
{
    // docs/architecture.md 6.3: temperature and humidity from the BME68x,
    // the SCD41 as fallback; CO2 from the SCD41 alone; the rest from the
    // BME68x alone.
    HAC_CHECK_EQ_INT(sensor_manager_set_priority(m, QUANTITY_TEMPERATURE, PREFER_ENV, 2u), HAL_OK);
    HAC_CHECK_EQ_INT(sensor_manager_set_priority(m, QUANTITY_HUMIDITY, PREFER_ENV, 2u), HAL_OK);
    HAC_CHECK_EQ_INT(sensor_manager_set_priority(m, QUANTITY_PRESSURE, ONLY_ENV, 1u), HAL_OK);
    HAC_CHECK_EQ_INT(sensor_manager_set_priority(m, QUANTITY_CO2, ONLY_CO2, 1u), HAL_OK);
    HAC_CHECK_EQ_INT(sensor_manager_set_priority(m, QUANTITY_GAS_RESISTANCE, ONLY_ENV, 1u), HAL_OK);
}

static void fixture_init(fixture_t *f, const sensor_manager_config_t *cfg)
{
    memset(f, 0, sizeof(*f));
    fake_clock_init(&f->clock);
    const port_clock_t *clock = fake_clock_port(&f->clock);

    char *co2_path =
        write_temp_csv("mgr_co2.csv", "t_offset_s,co2_ppm,temperature_c,humidity_rh,status\n"
                                      "0,600,25.0,40.0,ok\n"
                                      "3600,600,25.0,40.0,ok\n");
    HAC_CHECK(co2_path != NULL);
    HAC_CHECK_EQ_INT(replay_source_init(&f->co2_replay, co2_path,
                                        SENS_CAP_CO2 | SENS_CAP_TEMPERATURE | SENS_CAP_HUMIDITY,
                                        CO2_ID, clock, false),
                     HAL_OK);

    char *env_path = write_temp_csv(
        "mgr_env.csv", "t_offset_s,temperature_c,humidity_rh,pressure_hpa,gas_res_ohm,status\n"
                       "0,21.0,50.0,1000.0,100000,ok\n"
                       "3600,21.0,50.0,1000.0,100000,ok\n");
    HAC_CHECK(env_path != NULL);
    HAC_CHECK_EQ_INT(replay_source_init(&f->env_replay, env_path,
                                        SENS_CAP_TEMPERATURE | SENS_CAP_HUMIDITY |
                                            SENS_CAP_PRESSURE | SENS_CAP_GAS_RES,
                                        ENV_ID, clock, false),
                     HAL_OK);

    fault_inject_init(&f->co2, &f->co2_replay.port);
    fault_inject_init(&f->env, &f->env_replay.port);

    sensor_manager_init(&f->mgr, clock, NULL, cfg);
    HAC_CHECK_EQ_INT(sensor_manager_add(&f->mgr, &f->co2.port, INTERVAL_MS), HAL_OK);
    HAC_CHECK_EQ_INT(sensor_manager_add(&f->mgr, &f->env.port, INTERVAL_MS), HAL_OK);
    set_board_priorities(&f->mgr);
    memset(&f->air, 0, sizeof(f->air));
}

static void fixture_default(fixture_t *f)
{
    const sensor_manager_config_t cfg = sensor_manager_config_default();
    fixture_init(f, &cfg);
}

static void fixture_dispose(fixture_t *f)
{
    replay_source_deinit(&f->co2_replay);
    replay_source_deinit(&f->env_replay);
}

static void poll(fixture_t *f)
{
    f->deadline = sensor_manager_poll(&f->mgr, &f->air);
    f->polls++;
    HAC_CHECK(f->deadline >= f->clock.now_ms);  // never a deadline already passed
}

// Polls at every deadline the manager names until the clock reaches
// `end_ms`, then once more at `end_ms`, as an event loop would.
static void run_until(fixture_t *f, uint64_t end_ms)
{
    unsigned at_one_instant = 0u;
    poll(f);
    while (f->deadline <= end_ms) {
        if (f->deadline > f->clock.now_ms) {
            fake_clock_advance(&f->clock, f->deadline - f->clock.now_ms);
            at_one_instant = 0u;
        } else if (++at_one_instant > MAX_POLLS_AT_ONE_INSTANT) {
            f->spun = true;
            fake_clock_advance(&f->clock, 1u);  // keep the test finite
        }
        poll(f);
    }
    if (f->clock.now_ms < end_ms) {
        fake_clock_advance(&f->clock, end_ms - f->clock.now_ms);
        poll(f);
    }
}

static void run_for(fixture_t *f, uint64_t ms)
{
    run_until(f, f->clock.now_ms + ms);
}

static const sensor_manager_slot_t *slot(const fixture_t *f, size_t index)
{
    return sensor_manager_slot(&f->mgr, index);
}

// --- registration ------------------------------------------------------------

static void add_refuses_what_it_could_not_tell_apart(void)
{
    fixture_t f;
    fixture_default(&f);

    // Same id twice: the merge could not tell the two apart.
    HAC_CHECK_EQ_INT(sensor_manager_add(&f.mgr, &f.co2.port, INTERVAL_MS), HAL_ERR_INVALID_ARG);

    sensor_source_t nameless = f.co2_replay.port;
    nameless.id = 0u;  // "no source" in a measurement
    HAC_CHECK_EQ_INT(sensor_manager_add(&f.mgr, &nameless, INTERVAL_MS), HAL_ERR_INVALID_ARG);

    sensor_source_t other = f.co2_replay.port;
    other.id = 3u;
    HAC_CHECK_EQ_INT(sensor_manager_add(&f.mgr, &other, 0u), HAL_ERR_INVALID_ARG);
    HAC_CHECK_EQ_INT(sensor_manager_add(&f.mgr, NULL, INTERVAL_MS), HAL_ERR_INVALID_ARG);

    HAC_CHECK_EQ_INT(sensor_manager_add(&f.mgr, &other, INTERVAL_MS), HAL_OK);
    sensor_source_t fourth = f.co2_replay.port;
    fourth.id = 4u;
    HAC_CHECK_EQ_INT(sensor_manager_add(&f.mgr, &fourth, INTERVAL_MS), HAL_OK);
    sensor_source_t fifth = f.co2_replay.port;
    fifth.id = 5u;
    HAC_CHECK_EQ_INT(sensor_manager_add(&f.mgr, &fifth, INTERVAL_MS), HAL_ERR_NO_MEM);

    const uint8_t zero[] = {0u};
    HAC_CHECK_EQ_INT(sensor_manager_set_priority(&f.mgr, QUANTITY_CO2, zero, 1u),
                     HAL_ERR_INVALID_ARG);
    const uint8_t too_many[] = {1u, 2u, 3u, 4u, 5u};
    HAC_CHECK_EQ_INT(sensor_manager_set_priority(&f.mgr, QUANTITY_CO2, too_many, 5u),
                     HAL_ERR_INVALID_ARG);
    HAC_CHECK_EQ_INT(sensor_manager_set_priority(&f.mgr, QUANTITY_COUNT, ONLY_CO2, 1u),
                     HAL_ERR_INVALID_ARG);
    fixture_dispose(&f);
}

static void an_empty_manager_has_no_deadline_and_nothing_to_show(void)
{
    fake_clock_t clock;
    fake_clock_init(&clock);
    sensor_manager_t mgr;
    const sensor_manager_config_t cfg = sensor_manager_config_default();
    sensor_manager_init(&mgr, fake_clock_port(&clock), NULL, &cfg);

    air_sample_t air;
    memset(&air, 0, sizeof(air));
    HAC_CHECK_EQ_U64(sensor_manager_poll(&mgr, &air), SENSOR_MANAGER_NO_DEADLINE);
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        HAC_CHECK_EQ_INT(air.by_quantity[q].status, VAL_UNAVAILABLE);
    }
}

// --- the cycle ---------------------------------------------------------------

static void the_first_poll_initialises_starts_and_reads_every_source(void)
{
    fixture_t f;
    fixture_default(&f);
    poll(&f);

    HAC_CHECK_EQ_INT((int)f.co2.calls.inits, 1);
    HAC_CHECK_EQ_INT((int)f.env.calls.inits, 1);
    HAC_CHECK_EQ_INT((int)slot(&f, 0)->reads, 1);  // a replay source is ready at once
    HAC_CHECK_EQ_INT((int)slot(&f, 1)->reads, 1);

    HAC_CHECK_EQ_INT(f.air.co2_ppm.status, VAL_OK);
    HAC_CHECK_EQ_F32(f.air.co2_ppm.value, CO2_SOURCE_PPM, VALUE_EPS);
    HAC_CHECK_EQ_INT(f.air.co2_ppm.source_id, CO2_ID);
    HAC_CHECK_EQ_F32(f.air.temperature_c.value, ENV_SOURCE_T_C, VALUE_EPS);
    HAC_CHECK_EQ_INT(f.air.temperature_c.source_id, ENV_ID);
    HAC_CHECK_EQ_F32(f.air.humidity_rh.value, ENV_SOURCE_RH, VALUE_EPS);
    HAC_CHECK_EQ_F32(f.air.pressure_hpa.value, ENV_SOURCE_HPA, VALUE_EPS);
    HAC_CHECK_EQ_F32(f.air.gas_resistance_ohm.value, ENV_SOURCE_GAS_OHM, 1.0f);
    HAC_CHECK_EQ_INT(f.air.iaq.status, VAL_UNAVAILABLE);  // nobody claims it

    HAC_CHECK_EQ_U64(f.deadline, INTERVAL_MS);  // the next cycle
    fixture_dispose(&f);
}

static void each_source_is_read_once_per_interval(void)
{
    fixture_t f;
    fixture_default(&f);
    run_until(&f, 60000u);

    // t = 0, 5, ..., 60 s.
    HAC_CHECK_EQ_INT((int)slot(&f, 0)->reads, 13);
    HAC_CHECK_EQ_INT((int)slot(&f, 1)->reads, 13);
    HAC_CHECK_EQ_INT((int)f.env.calls.inits, 1);
    HAC_CHECK(!f.spun);
    HAC_CHECK_EQ_U64(f.air.co2_ppm.ts_ms, 60000u);
    fixture_dispose(&f);
}

static void a_field_without_priority_takes_the_sources_in_the_order_added(void)
{
    fixture_t f;
    fixture_default(&f);
    // No priority for temperature at all: the first source added -- the CO2
    // stand-in here -- wins a tie of two VAL_OK values.
    HAC_CHECK_EQ_INT(sensor_manager_set_priority(&f.mgr, QUANTITY_TEMPERATURE, NULL, 0u), HAL_OK);
    poll(&f);
    HAC_CHECK_EQ_INT(f.air.temperature_c.source_id, CO2_ID);
    HAC_CHECK_EQ_F32(f.air.temperature_c.value, CO2_SOURCE_T_C, VALUE_EPS);
    fixture_dispose(&f);
}

static void a_priority_may_name_a_source_that_does_not_exist(void)
{
    fixture_t f;
    fixture_default(&f);
    const uint8_t ghost_first[] = {7u, CO2_ID};
    HAC_CHECK_EQ_INT(sensor_manager_set_priority(&f.mgr, QUANTITY_HUMIDITY, ghost_first, 2u),
                     HAL_OK);
    poll(&f);
    HAC_CHECK_EQ_INT(f.air.humidity_rh.source_id, CO2_ID);
    fixture_dispose(&f);
}

static void a_source_cannot_fill_a_field_it_does_not_claim(void)
{
    fixture_t f;
    fixture_default(&f);
    // The CO2 stand-in's file has temperature, but this source says it
    // measures CO2 only: its temperature must never reach the reading.
    f.co2_replay.port.caps = SENS_CAP_CO2;
    f.co2.port.caps = SENS_CAP_CO2;
    fault_inject_set(&f.env, FAULT_BUS_NACK);
    run_for(&f, INTERVAL_MS);

    HAC_CHECK_EQ_INT(f.air.temperature_c.status, VAL_ERROR);
    HAC_CHECK_EQ_INT(f.air.temperature_c.source_id, ENV_ID);
    HAC_CHECK_EQ_INT(slot(&f, 0)->sample.temperature_c.status, VAL_UNAVAILABLE);
    fixture_dispose(&f);
}

// --- requirements 15.1 -------------------------------------------------------

// "The device must not hang when a single sensor fails", and "a sensor error
// must be shown on screen": the BME68x stand-in stops answering for ten
// minutes in the middle of an hour.
static void requirement_15_1_one_failed_sensor_does_not_stop_the_device(void)
{
    fixture_t f;
    fixture_default(&f);
    run_until(&f, 20u * 60000u);
    HAC_CHECK_EQ_INT(f.air.temperature_c.source_id, ENV_ID);

    fault_inject_set(&f.env, FAULT_ABSENT);  // unplugged
    run_for(&f, INTERVAL_MS);

    // Its own fields are errors at once; temperature and humidity come from
    // the fallback; CO2 never noticed.
    HAC_CHECK_EQ_INT(f.air.pressure_hpa.status, VAL_ERROR);
    HAC_CHECK_EQ_INT(f.air.pressure_hpa.source_id, ENV_ID);
    HAC_CHECK_EQ_INT(f.air.gas_resistance_ohm.status, VAL_ERROR);
    HAC_CHECK_EQ_INT(f.air.temperature_c.status, VAL_OK);
    HAC_CHECK_EQ_INT(f.air.temperature_c.source_id, CO2_ID);
    HAC_CHECK_EQ_F32(f.air.temperature_c.value, CO2_SOURCE_T_C, VALUE_EPS);
    HAC_CHECK_EQ_INT(f.air.humidity_rh.source_id, CO2_ID);
    HAC_CHECK_EQ_INT(f.air.co2_ppm.status, VAL_OK);

    const uint32_t co2_reads_before = slot(&f, 0)->reads;
    run_for(&f, 10u * 60000u);

    // Ten minutes later: CO2 kept its pace, the failed sensor was tried
    // again and again -- but not at the CO2 sensor's pace.
    HAC_CHECK_EQ_INT((int)(slot(&f, 0)->reads - co2_reads_before), 120);
    HAC_CHECK_EQ_U64(f.air.co2_ppm.ts_ms, f.clock.now_ms);
    HAC_CHECK_EQ_INT(f.air.pressure_hpa.status, VAL_ERROR);
    HAC_CHECK(f.env.calls.inits > 3u);
    HAC_CHECK(f.env.calls.inits < 12u);
    HAC_CHECK(!f.spun);

    fault_inject_clear(&f.env);  // plugged back
    run_for(&f, SENSOR_MANAGER_DEFAULT_BACKOFF_MAX_MS);

    // Found again without a restart, and the fields are its own again.
    HAC_CHECK_EQ_INT(f.air.pressure_hpa.status, VAL_OK);
    HAC_CHECK_EQ_INT(f.air.temperature_c.source_id, ENV_ID);
    HAC_CHECK_EQ_F32(f.air.temperature_c.value, ENV_SOURCE_T_C, VALUE_EPS);
    HAC_CHECK(!slot(&f, 1)->failing);
    HAC_CHECK_EQ_INT((int)slot(&f, 1)->reinit_attempts, 0);
    fixture_dispose(&f);
}

static void a_failed_co2_sensor_shows_an_error_with_no_fallback(void)
{
    fixture_t f;
    fixture_default(&f);
    run_for(&f, 60000u);

    fault_inject_set(&f.co2, FAULT_BUS_NACK);
    run_for(&f, INTERVAL_MS);
    HAC_CHECK_EQ_INT(f.air.co2_ppm.status, VAL_ERROR);
    HAC_CHECK_EQ_INT(f.air.co2_ppm.source_id, CO2_ID);
    HAC_CHECK_EQ_INT(f.air.temperature_c.status, VAL_OK);  // never came from it
    HAC_CHECK_EQ_INT(f.air.temperature_c.source_id, ENV_ID);
    fixture_dispose(&f);
}

// --- failure and recovery ----------------------------------------------------

static void a_single_failed_read_is_retried_at_the_next_interval_not_reinitialised(void)
{
    fixture_t f;
    fixture_default(&f);
    run_for(&f, 30000u);

    fault_inject_set(&f.env, FAULT_BUS_TIMEOUT);
    run_for(&f, INTERVAL_MS);
    HAC_CHECK_EQ_INT(f.air.pressure_hpa.status, VAL_ERROR);
    fault_inject_clear(&f.env);
    run_for(&f, INTERVAL_MS);

    HAC_CHECK_EQ_INT(f.air.pressure_hpa.status, VAL_OK);
    HAC_CHECK_EQ_INT((int)f.env.calls.inits, 1);
    HAC_CHECK_EQ_INT((int)slot(&f, 1)->failures, 1);
    fixture_dispose(&f);
}

static void the_third_failure_in_a_row_starts_the_source_over(void)
{
    fixture_t f;
    fixture_default(&f);
    run_for(&f, 30000u);  // last read at 30 s

    fault_inject_set(&f.env, FAULT_BUS_NACK);
    run_until(&f, 45000u);  // reads at 35, 40, 45 s fail
    HAC_CHECK_EQ_INT((int)slot(&f, 1)->failures, 3);
    HAC_CHECK_EQ_INT(slot(&f, 1)->state, SENSOR_SLOT_BACKOFF);
    HAC_CHECK_EQ_INT((int)f.env.calls.inits, 1);

    run_until(&f, 45000u + SENSOR_MANAGER_DEFAULT_BACKOFF_FIRST_MS);
    HAC_CHECK_EQ_INT((int)f.env.calls.inits, 2);  // init() again, without deinit()
    fixture_dispose(&f);
}

static void an_absent_source_is_tried_at_a_doubling_backoff_up_to_the_ceiling(void)
{
    fixture_t f;
    fixture_default(&f);
    fault_inject_set(&f.env, FAULT_ABSENT);  // absent from boot

    // 0, then +5, +10, +20, +40, +80, +120, +120, ... seconds.
    const uint64_t attempts_at_s[] = {0u, 5u, 15u, 35u, 75u, 155u, 275u, 395u, 515u};
    for (size_t i = 0u; i < sizeof(attempts_at_s) / sizeof(attempts_at_s[0]); ++i) {
        const uint64_t at_ms = attempts_at_s[i] * 1000u;
        if (at_ms > 0u) {
            run_until(&f, at_ms - 1u);
            HAC_CHECK_EQ_INT((int)f.env.calls.inits, (int)i);  // not a moment early
        }
        run_until(&f, at_ms);
        HAC_CHECK_EQ_INT((int)f.env.calls.inits, (int)i + 1);
    }

    // From boot: its fields are errors, not "n/a" -- it was looked for.
    HAC_CHECK_EQ_INT(f.air.pressure_hpa.status, VAL_ERROR);
    HAC_CHECK(!slot(&f, 1)->ever_ready);
    HAC_CHECK_EQ_INT((int)f.env.calls.reads, 0);  // never read what never initialised
    HAC_CHECK(!f.spun);
    fixture_dispose(&f);
}

static void a_source_that_initialises_but_never_reads_still_backs_off(void)
{
    fixture_t f;
    fixture_default(&f);
    fault_inject_set(&f.env, FAULT_BUS_NACK);  // init() works, every read fails
    run_until(&f, 3600000u);

    // Each round is an init() and three failed reads 5 s apart, then a
    // backoff that keeps doubling to the ceiling, since no read succeeds:
    // inits at 0, 15, 35, 65, 115 and 205 s, then every 130 s from 335 s to
    // 3585 s -- 6 + 26.
    HAC_CHECK_EQ_INT((int)f.env.calls.inits, 32);
    HAC_CHECK_EQ_INT((int)slot(&f, 1)->reads, 0);
    HAC_CHECK(!f.spun);
    fixture_dispose(&f);
}

// --- stalls and staleness ----------------------------------------------------

static void a_sensor_that_stops_delivering_goes_stale_then_error_then_is_started_over(void)
{
    fixture_t f;
    fixture_default(&f);
    run_for(&f, 60000u);  // last good read at 60 s

    fault_inject_set(&f.env, FAULT_SILENT);
    run_until(&f, 60000u + SENSOR_MANAGER_DEFAULT_MAX_AGE_MS - 1u);
    HAC_CHECK_EQ_INT(f.air.pressure_hpa.status, VAL_OK);  // still fresh enough

    // Past the max age: stale, and the fallback takes temperature over.
    run_until(&f, 60000u + SENSOR_MANAGER_DEFAULT_MAX_AGE_MS + 1u);
    HAC_CHECK_EQ_INT(f.air.pressure_hpa.status, VAL_STALE);
    HAC_CHECK_EQ_INT(f.air.temperature_c.source_id, CO2_ID);

    // The cycle that began at 65 s has waited out the stall timeout: a
    // failure, and the field is an error now rather than an old number.
    run_until(&f, 65000u + SENSOR_MANAGER_DEFAULT_STALL_TIMEOUT_MS);
    HAC_CHECK_EQ_INT(f.air.pressure_hpa.status, VAL_ERROR);
    HAC_CHECK_EQ_INT((int)slot(&f, 1)->failures, 1);

    // Three stalls in a row start it over.
    run_for(&f, 3u * (SENSOR_MANAGER_DEFAULT_STALL_TIMEOUT_MS + INTERVAL_MS));
    HAC_CHECK(f.env.calls.inits >= 2u);
    HAC_CHECK(!f.spun);
    fixture_dispose(&f);
}

static void a_stuck_sensor_ages_out_and_loses_to_the_fallback(void)
{
    fixture_t f;
    fixture_default(&f);
    run_for(&f, 60000u);

    // Answers every time, with the same old sample and its old timestamp.
    fault_inject_set(&f.env, FAULT_STUCK);
    run_for(&f, SENSOR_MANAGER_DEFAULT_MAX_AGE_MS + INTERVAL_MS);
    HAC_CHECK_EQ_INT(f.air.pressure_hpa.status, VAL_STALE);
    HAC_CHECK_EQ_INT(f.air.temperature_c.status, VAL_OK);
    HAC_CHECK_EQ_INT(f.air.temperature_c.source_id, CO2_ID);
    fixture_dispose(&f);
}

// --- a slow source beside a quick one (docs/adr/0049) ---------------------------

// The two as the board has them under BSEC: one reads every five minutes, one
// every five seconds. What each says is the test's to set, so that a value tells
// whose number it is and how it moved.
#define SLOW_INTERVAL_MS 300000u

typedef struct {
    sensor_source_t port;
    const port_clock_t *clock;
    air_sample_t says;  // values and statuses; the read stamps them
    hal_status_t read_result;
    uint32_t takes_ms;  // from a start() to its reading
    uint64_t started_ms;
    bool measuring;
    uint32_t reads;
    uint32_t inits;

    // Deep sleep: what it keeps, `state_bytes` of `token`'s byte, and its answers.
    uint8_t token;
    size_t state_bytes;
    hal_status_t suspend_result;
    hal_status_t resume_result;
    uint32_t suspends;
    uint32_t resumes;
    hal_status_t power_down_result;
    uint32_t power_downs;

    // The pace: what it was last told, how often, and what it answers; and the looks.
    uint32_t told_ms;
    uint32_t tellings;
    hal_status_t interval_result;
    uint32_t looks;
} told_source_t;

static told_source_t *told(sensor_source_t *self)
{
    return (told_source_t *)self->impl;
}

static hal_status_t told_init(sensor_source_t *self)
{
    told(self)->inits++;
    return HAL_OK;
}

static hal_status_t told_start(sensor_source_t *self)
{
    told_source_t *s = told(self);
    s->started_ms = s->clock->now_ms(s->clock);
    s->measuring = true;
    return HAL_OK;
}

static uint32_t told_ready_in_ms(const sensor_source_t *self)
{
    const told_source_t *s = (const told_source_t *)self->impl;
    const uint64_t ready_ms = s->started_ms + s->takes_ms;
    const uint64_t now = s->clock->now_ms(s->clock);
    return (now < ready_ms) ? (uint32_t)(ready_ms - now) : 0u;
}

static hal_status_t told_read(sensor_source_t *self, sensor_sample_t *out)
{
    told_source_t *s = told(self);
    if (!s->measuring) {
        return HAL_ERR_NOT_READY;
    }
    s->measuring = false;
    s->reads++;
    if (s->read_result != HAL_OK) {
        return s->read_result;
    }
    *out = s->says;
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        out->by_quantity[q].ts_ms = s->clock->now_ms(s->clock);
        out->by_quantity[q].source_id = self->id;
    }
    return HAL_OK;
}

static hal_status_t told_suspend(sensor_source_t *self, void *state, size_t *size)
{
    told_source_t *s = told(self);
    s->suspends++;
    if (s->suspend_result != HAL_OK) {
        return s->suspend_result;
    }
    s->measuring = false;  // as a periodic sensor's measuring ends with suspend()
    if (*size < s->state_bytes) {
        return HAL_ERR_NO_MEM;
    }
    memset(state, s->token, s->state_bytes);
    *size = s->state_bytes;
    return HAL_OK;
}

static hal_status_t told_resume(sensor_source_t *self, const void *state, size_t size)
{
    told_source_t *s = told(self);
    s->resumes++;
    HAC_CHECK_EQ_U64(size, s->state_bytes);
    s->token = ((const uint8_t *)state)[size - 1u];
    return s->resume_result;
}

static hal_status_t told_power_down(sensor_source_t *self)
{
    told_source_t *s = told(self);
    s->power_downs++;
    return s->power_down_result;
}

static hal_status_t told_set_interval(sensor_source_t *self, uint32_t interval_ms)
{
    told_source_t *s = told(self);
    s->tellings++;
    if (s->measuring) {
        return HAL_ERR_BUSY;
    }
    s->told_ms = interval_ms;
    return s->interval_result;
}

static hal_status_t told_look(sensor_source_t *self, sensor_sample_t *out)
{
    told(self)->looks++;
    *out = told(self)->says;
    return HAL_OK;
}

static void told_make(told_source_t *s, uint8_t id, sensor_caps_t caps, const port_clock_t *clock)
{
    memset(s, 0, sizeof(*s));
    s->clock = clock;
    s->port.name = "told";
    s->port.id = id;
    s->port.caps = caps;
    s->port.init = told_init;
    s->port.start = told_start;
    s->port.ready_in_ms = told_ready_in_ms;
    s->port.read = told_read;
    s->port.suspend = told_suspend;
    s->port.resume = told_resume;
    s->port.set_interval = told_set_interval;
    s->port.look = told_look;
    s->state_bytes = 4u;
    s->port.impl = s;
}

static void told_says(told_source_t *s, float temperature_c, float humidity_rh)
{
    s->says.temperature_c = measurement_ok(temperature_c, 0u, 0u);
    s->says.humidity_rh = measurement_ok(humidity_rh, 0u, 0u);
    s->says.pressure_hpa = measurement_ok(ENV_SOURCE_HPA, 0u, 0u);
}

typedef struct {
    fake_clock_t clock;
    told_source_t quick;
    told_source_t slow;
    sensor_manager_t mgr;
    air_sample_t air;
} pair_t;

static void pair_init(pair_t *p)
{
    memset(p, 0, sizeof(*p));
    fake_clock_init(&p->clock);
    const port_clock_t *clock = fake_clock_port(&p->clock);
    told_make(&p->quick, CO2_ID, SENS_CAP_TEMPERATURE | SENS_CAP_HUMIDITY, clock);
    told_make(&p->slow, ENV_ID, SENS_CAP_TEMPERATURE | SENS_CAP_HUMIDITY | SENS_CAP_PRESSURE,
              clock);
    told_says(&p->quick, 22.0f, 40.0f);
    told_says(&p->slow, 21.5f, 43.0f);
    const sensor_manager_config_t cfg = sensor_manager_config_default();
    sensor_manager_init(&p->mgr, clock, NULL, &cfg);
    HAC_CHECK_EQ_INT(sensor_manager_add(&p->mgr, &p->quick.port, INTERVAL_MS), HAL_OK);
    HAC_CHECK_EQ_INT(sensor_manager_add(&p->mgr, &p->slow.port, SLOW_INTERVAL_MS), HAL_OK);
    set_board_priorities(&p->mgr);
}

static void pair_run_until(pair_t *p, uint64_t end_ms)
{
    uint64_t due = sensor_manager_poll(&p->mgr, &p->air);
    while (due <= end_ms) {
        fake_clock_advance(&p->clock, due - p->clock.now_ms);
        due = sensor_manager_poll(&p->mgr, &p->air);
    }
    fake_clock_advance(&p->clock, end_ms - p->clock.now_ms);
    (void)sensor_manager_poll(&p->mgr, &p->air);
}

// When the two sensors' readings of one wake come, on a battery: BSEC's, and the SCD41's
// single shot.
#define WAKE_SLOW_MS 3000u
#define WAKE_QUICK_MS 5000u

// Both every five minutes, as on a battery.
static void pair_init_on_battery(pair_t *p)
{
    pair_init(p);
    p->mgr.slots[0].interval_ms = SLOW_INTERVAL_MS;
    p->slow.takes_ms = WAKE_SLOW_MS;
    p->quick.takes_ms = WAKE_QUICK_MS;
}

// A measurement of the quick one besides the regular ones, and its reading.
static void pair_measures_besides(pair_t *p)
{
    sensor_manager_measure_now(&p->mgr, CO2_ID);
    pair_run_until(p, p->clock.now_ms + p->quick.takes_ms);
}

static void a_slow_source_is_read_at_its_own_pace_and_stays_fresh_between(void)
{
    pair_t p;
    pair_init(&p);
    pair_run_until(&p, 2u * SLOW_INTERVAL_MS - 1u);
    HAC_CHECK_EQ_INT((int)p.slow.reads, 2);  // at 0 and at 300 s
    HAC_CHECK_EQ_INT((int)p.quick.reads, 120);
    // Five minutes old and nothing beside it: still a reading, not a stale one.
    HAC_CHECK_EQ_INT(p.air.pressure_hpa.status, VAL_OK);
    HAC_CHECK_EQ_U64(p.air.pressure_hpa.ts_ms, SLOW_INTERVAL_MS);
}

static void between_its_readings_the_value_moves_with_the_quicker_source(void)
{
    pair_t p;
    pair_init(&p);
    pair_run_until(&p, 0u);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 21.5f, VALUE_EPS);

    // A window opened: the quick one falls by two degrees and seven percent.
    told_says(&p.quick, 20.0f, 33.0f);
    pair_run_until(&p, 60000u);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 19.5f, VALUE_EPS);
    HAC_CHECK_EQ_F32(p.air.humidity_rh.value, 36.0f, VALUE_EPS);
    HAC_CHECK_EQ_INT(p.air.temperature_c.status, VAL_OK);
    HAC_CHECK_EQ_INT(p.air.temperature_c.source_id, ENV_ID);  // its level
    HAC_CHECK_EQ_U64(p.air.temperature_c.ts_ms, 60000u);      // the quick one's time

    // Its own next reading is what counts, whatever the sum had come to.
    told_says(&p.slow, 19.2f, 37.0f);
    pair_run_until(&p, SLOW_INTERVAL_MS);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 19.2f, VALUE_EPS);
    HAC_CHECK_EQ_F32(p.air.humidity_rh.value, 37.0f, VALUE_EPS);
    pair_run_until(&p, SLOW_INTERVAL_MS + 60000u);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 19.2f, VALUE_EPS);
}

static void a_sum_of_two_humidities_stays_on_the_scale(void)
{
    pair_t p;
    pair_init(&p);
    told_says(&p.slow, 21.5f, 95.0f);
    pair_run_until(&p, 0u);
    told_says(&p.quick, 22.0f, 60.0f);
    pair_run_until(&p, 10000u);
    HAC_CHECK_EQ_F32(p.air.humidity_rh.value, 100.0f, VALUE_EPS);
    told_says(&p.quick, 22.0f, 0.0f);
    told_says(&p.slow, 21.5f, 5.0f);
    pair_run_until(&p, SLOW_INTERVAL_MS);
    told_says(&p.quick, 22.0f, 40.0f);
    pair_run_until(&p, 2u * SLOW_INTERVAL_MS);
    told_says(&p.quick, 22.0f, 10.0f);
    pair_run_until(&p, 2u * SLOW_INTERVAL_MS + 10000u);
    HAC_CHECK_EQ_F32(p.air.humidity_rh.value, 0.0f, VALUE_EPS);
}

static void without_the_quicker_source_the_last_reading_stands(void)
{
    pair_t p;
    pair_init(&p);
    pair_run_until(&p, 0u);
    told_says(&p.quick, 20.0f, 33.0f);
    p.quick.read_result = HAL_ERR_IO;
    pair_run_until(&p, 60000u);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 21.5f, VALUE_EPS);
    HAC_CHECK_EQ_INT(p.air.temperature_c.status, VAL_OK);
    HAC_CHECK_EQ_U64(p.air.temperature_c.ts_ms, 0u);

    // Back, but with nothing known of it at the slow one's last reading: the
    // number does not move until there is.
    pair_t q;
    pair_init(&q);
    q.quick.read_result = HAL_ERR_IO;
    pair_run_until(&q, 10000u);
    q.quick.read_result = HAL_OK;
    pair_run_until(&q, SLOW_INTERVAL_MS - 1u);
    HAC_CHECK_EQ_F32(q.air.temperature_c.value, 21.5f, VALUE_EPS);
    pair_run_until(&q, SLOW_INTERVAL_MS);
    told_says(&q.quick, 23.0f, 40.0f);
    pair_run_until(&q, SLOW_INTERVAL_MS + 10000u);
    HAC_CHECK_EQ_F32(q.air.temperature_c.value, 22.5f, VALUE_EPS);
}

static void a_quicker_source_moves_nothing_while_it_warms_up(void)
{
    // As the SCD41 after a start, off by as much as a degree.
    pair_t p;
    pair_init(&p);
    p.quick.says.temperature_c.status = VAL_WARMUP;
    pair_run_until(&p, 60000u);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 21.5f, VALUE_EPS);

    // Warm, but it was not at the slow one's last reading: nothing to move from.
    told_says(&p.quick, 23.0f, 40.0f);
    pair_run_until(&p, SLOW_INTERVAL_MS - 1u);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 21.5f, VALUE_EPS);
    pair_run_until(&p, SLOW_INTERVAL_MS);

    // Started over on its own: the number waits, and then goes on from where the
    // two stood together.
    told_says(&p.quick, 24.0f, 40.0f);
    p.quick.says.temperature_c.status = VAL_WARMUP;
    pair_run_until(&p, SLOW_INTERVAL_MS + 60000u);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 21.5f, VALUE_EPS);
    HAC_CHECK_EQ_INT(p.air.temperature_c.status, VAL_OK);
    told_says(&p.quick, 23.2f, 40.0f);
    pair_run_until(&p, SLOW_INTERVAL_MS + 120000u);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 21.7f, VALUE_EPS);
}

// Whose number it is, for the diagnostics screen and the log.
static void check_follow(const pair_t *p, quantity_t quantity, value_follow_t how, uint8_t other,
                         int line)
{
    const measurement_follow_t *f = &p->mgr.follows[quantity];
    hac_test_check(f->how == how && f->source_id == other, measurement_follow_name(how),
                   measurement_follow_name(f->how), line);
}

static void a_merged_number_says_how_it_goes_on(void)
{
    // The quick one warms up: the number waits for it.
    pair_t p;
    pair_init(&p);
    p.quick.says.temperature_c.status = VAL_WARMUP;
    pair_run_until(&p, 0u);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_WAITS, CO2_ID, __LINE__);
    check_follow(&p, QUANTITY_HUMIDITY, FOLLOW_MEASURED, CO2_ID, __LINE__);
    // Nothing else measures the pressure, and nothing measures the gas.
    check_follow(&p, QUANTITY_PRESSURE, FOLLOW_NONE, 0u, __LINE__);
    check_follow(&p, QUANTITY_GAS_RESISTANCE, FOLLOW_NONE, 0u, __LINE__);

    // Warm a while after the slow one's last reading: nothing to compare with yet.
    pair_run_until(&p, SENSOR_MANAGER_BESIDE_MS);
    told_says(&p.quick, 23.0f, 40.0f);
    pair_run_until(&p, SLOW_INTERVAL_MS - 1u);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_WAITS, CO2_ID, __LINE__);
    check_follow(&p, QUANTITY_HUMIDITY, FOLLOW_MOVED, CO2_ID, __LINE__);

    // The two together, and from the quick one's next reading on it moves.
    pair_run_until(&p, SLOW_INTERVAL_MS);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_MEASURED, CO2_ID, __LINE__);
    pair_run_until(&p, SLOW_INTERVAL_MS + INTERVAL_MS);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_MOVED, CO2_ID, __LINE__);

    // The quick one gone: the last number stands, and waits.
    p.quick.read_result = HAL_ERR_IO;
    pair_run_until(&p, SLOW_INTERVAL_MS + 60000u);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_WAITS, CO2_ID, __LINE__);
}

static void a_number_that_has_moved_stands_where_it_is_when_the_other_source_fails(void)
{
    pair_t p;
    pair_init(&p);
    pair_run_until(&p, 0u);
    told_says(&p.quick, 20.0f, 33.0f);
    pair_run_until(&p, 60000u);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 19.5f, VALUE_EPS);
    p.quick.read_result = HAL_ERR_IO;
    pair_run_until(&p, 120000u);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_WAITS, CO2_ID, __LINE__);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 19.5f, VALUE_EPS);
    HAC_CHECK_EQ_F32(p.air.humidity_rh.value, 36.0f, VALUE_EPS);
    HAC_CHECK_EQ_INT(p.air.temperature_c.status, VAL_OK);
    HAC_CHECK_EQ_INT(p.air.temperature_c.source_id, ENV_ID);
    HAC_CHECK_EQ_U64(p.air.temperature_c.ts_ms, 60000u);  // when it was last known
    HAC_CHECK_EQ_F32(p.air.pressure_hpa.value, ENV_SOURCE_HPA, VALUE_EPS);

    // Back, it moves from the reading beside, not from where it stood.
    p.quick.read_result = HAL_OK;
    told_says(&p.quick, 21.0f, 38.0f);
    pair_run_until(&p, 280000u);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_MOVED, CO2_ID, __LINE__);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 20.5f, VALUE_EPS);

    // The preferred one's own next reading ends it, the other gone or not.
    p.quick.read_result = HAL_ERR_IO;
    told_says(&p.slow, 20.9f, 41.0f);
    pair_run_until(&p, SLOW_INTERVAL_MS + 60000u);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_WAITS, CO2_ID, __LINE__);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 20.9f, VALUE_EPS);
    HAC_CHECK_EQ_F32(p.air.humidity_rh.value, 41.0f, VALUE_EPS);
    HAC_CHECK_EQ_U64(p.air.temperature_c.ts_ms, SLOW_INTERVAL_MS);
}

static void a_number_with_nothing_beside_it_follows_nothing(void)
{
    // The fallback's own number, while the slow one fails.
    pair_t p;
    pair_init(&p);
    p.slow.read_result = HAL_ERR_IO;
    pair_run_until(&p, 60000u);
    HAC_CHECK_EQ_INT(p.air.temperature_c.source_id, CO2_ID);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_NONE, 0u, __LINE__);

    // No number at all.
    p.quick.read_result = HAL_ERR_IO;
    pair_run_until(&p, 120000u);
    HAC_CHECK_EQ_INT(p.air.temperature_c.status, VAL_ERROR);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_NONE, 0u, __LINE__);

    // The fallback's at the battery's pace: nobody is named after it.
    pair_t q;
    pair_init_on_battery(&q);
    q.slow.read_result = HAL_ERR_IO;
    pair_run_until(&q, SLOW_INTERVAL_MS + 60000u);
    HAC_CHECK_EQ_INT(q.air.temperature_c.source_id, CO2_ID);
    check_follow(&q, QUANTITY_TEMPERATURE, FOLLOW_NONE, 0u, __LINE__);
}

// --- both sources at the battery's pace (docs/adr/0049, third amendment) --------

static void a_measurement_besides_moves_the_number_of_the_other(void)
{
    pair_t p;
    pair_init_on_battery(&p);
    pair_run_until(&p, WAKE_SLOW_MS);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 21.5f, VALUE_EPS);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_WAITS, CO2_ID, __LINE__);
    pair_run_until(&p, WAKE_QUICK_MS);  // the same wake's, and it stands beside the other's
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 21.5f, VALUE_EPS);
    HAC_CHECK_EQ_U64(p.air.temperature_c.ts_ms, WAKE_SLOW_MS);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_MEASURED, CO2_ID, __LINE__);

    // A window opened, and CO2 measured besides.
    told_says(&p.quick, 20.0f, 33.0f);
    pair_run_until(&p, 100000u);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 21.5f, VALUE_EPS);
    pair_measures_besides(&p);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 19.5f, VALUE_EPS);
    HAC_CHECK_EQ_F32(p.air.humidity_rh.value, 36.0f, VALUE_EPS);
    HAC_CHECK_EQ_INT(p.air.temperature_c.source_id, ENV_ID);
    HAC_CHECK_EQ_U64(p.air.temperature_c.ts_ms, 100000u + WAKE_QUICK_MS);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_MOVED, CO2_ID, __LINE__);

    // The next wake of both: from there on it moves by what changes after that, not by
    // what has changed since the measurement of three minutes before.
    told_says(&p.slow, 19.7f, 37.0f);
    told_says(&p.quick, 19.0f, 35.0f);
    pair_run_until(&p, SLOW_INTERVAL_MS + WAKE_QUICK_MS);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 19.7f, VALUE_EPS);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_MEASURED, CO2_ID, __LINE__);
    told_says(&p.quick, 19.4f, 35.0f);
    pair_measures_besides(&p);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 20.1f, VALUE_EPS);
    HAC_CHECK_EQ_F32(p.air.humidity_rh.value, 37.0f, VALUE_EPS);
}

// How `slow`'s number goes on, whose reading came `slow_ms` into a wake, when `quick`'s
// came `quick_ms` into it and was followed by another.
static value_follow_t follow_of_readings(uint32_t slow_ms, uint32_t quick_ms)
{
    pair_t p;
    pair_init_on_battery(&p);
    p.slow.takes_ms = slow_ms;
    p.quick.takes_ms = quick_ms;
    pair_run_until(&p, 100000u);
    pair_measures_besides(&p);
    HAC_CHECK_EQ_INT((int)p.quick.reads, 2);
    return p.mgr.follows[QUANTITY_TEMPERATURE].how;
}

// The SCD41's first reading after a reset comes just after BSEC's.
static void the_first_reading_after_the_others_stands_beside_it_too(void)
{
    pair_t p;
    pair_init(&p);
    p.quick.says.temperature_c.status = VAL_WARMUP;
    pair_run_until(&p, 1000u);
    told_says(&p.quick, 22.0f, 40.0f);
    pair_run_until(&p, INTERVAL_MS);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_MEASURED, CO2_ID, __LINE__);
    pair_run_until(&p, SENSOR_MANAGER_BESIDE_MS + 1000u);
    told_says(&p.quick, 21.0f, 40.0f);
    pair_run_until(&p, 60000u);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 20.5f, VALUE_EPS);
}

static void only_readings_of_one_moment_stand_beside_each_other(void)
{
    const uint32_t far_ms = SENSOR_MANAGER_BESIDE_MS + 1u;
    HAC_CHECK_EQ_INT(follow_of_readings(0u, SENSOR_MANAGER_BESIDE_MS), FOLLOW_MOVED);
    HAC_CHECK_EQ_INT(follow_of_readings(0u, far_ms), FOLLOW_WAITS);
    HAC_CHECK_EQ_INT(follow_of_readings(SENSOR_MANAGER_BESIDE_MS, 0u), FOLLOW_MOVED);
    HAC_CHECK_EQ_INT(follow_of_readings(far_ms, 0u), FOLLOW_WAITS);
}

static void after_a_change_of_its_interval_a_source_is_compared_afresh(void)
{
    // USB pulled out: from its periodic measurement the SCD41 goes to single shots, which
    // read four degrees less.
    pair_t p;
    pair_init(&p);
    pair_run_until(&p, 60000u);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_MOVED, CO2_ID, __LINE__);
    HAC_CHECK(sensor_manager_set_interval(&p.mgr, CO2_ID, SLOW_INTERVAL_MS));
    told_says(&p.quick, 18.0f, 49.0f);
    pair_measures_besides(&p);
    HAC_CHECK_EQ_INT(p.air.temperature_c.status, VAL_OK);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 21.5f, VALUE_EPS);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_WAITS, CO2_ID, __LINE__);

    // The two together again, and it goes on.
    sensor_manager_move_next(&p.mgr, CO2_ID, SLOW_INTERVAL_MS);
    pair_run_until(&p, SLOW_INTERVAL_MS);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_MEASURED, CO2_ID, __LINE__);
    told_says(&p.quick, 17.5f, 49.0f);
    pair_run_until(&p, SLOW_INTERVAL_MS + 100000u);
    pair_measures_besides(&p);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 21.0f, VALUE_EPS);
}

// A window opened on USB, the number 2 C down with it, and USB pulled out a minute later.
static void pair_loses_usb_while_airing(pair_t *p)
{
    pair_init(p);
    pair_run_until(p, 0u);
    told_says(&p->quick, 20.0f, 33.0f);
    pair_run_until(p, 60000u);
    HAC_CHECK_EQ_F32(p->air.temperature_c.value, 19.5f, VALUE_EPS);
    HAC_CHECK(sensor_manager_set_interval(&p->mgr, CO2_ID, SLOW_INTERVAL_MS));
}

static void a_change_of_supply_leaves_the_number_where_it_was(void)
{
    // As on the board on 2026-12-25: it fell back to the BME680's reading of before the
    // window was opened.
    pair_t p;
    pair_loses_usb_while_airing(&p);
    (void)sensor_manager_poll(&p.mgr, &p.air);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 19.5f, VALUE_EPS);
    HAC_CHECK_EQ_F32(p.air.humidity_rh.value, 36.0f, VALUE_EPS);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_WAITS, CO2_ID, __LINE__);
    told_says(&p.quick, 16.0f, 42.0f);  // a single shot's, four degrees low
    pair_measures_besides(&p);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 19.5f, VALUE_EPS);

    told_says(&p.slow, 19.2f, 37.0f);
    pair_run_until(&p, SLOW_INTERVAL_MS);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 19.2f, VALUE_EPS);
    HAC_CHECK_EQ_F32(p.air.humidity_rh.value, 37.0f, VALUE_EPS);
}

static void a_reading_from_before_the_change_stands_beside_none_after_it(void)
{
    // Pulled out two seconds before the other's reading: the last periodic one is near
    // enough in time, and still of the other way of measuring.
    pair_t p;
    pair_init(&p);
    pair_run_until(&p, SLOW_INTERVAL_MS - 2000u);
    HAC_CHECK(sensor_manager_set_interval(&p.mgr, CO2_ID, SLOW_INTERVAL_MS));
    told_says(&p.quick, 18.0f, 49.0f);
    pair_run_until(&p, SLOW_INTERVAL_MS + 100000u);
    pair_measures_besides(&p);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 21.5f, VALUE_EPS);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_WAITS, CO2_ID, __LINE__);

    // Nor is one that was under way at the change and is read after it, just before the
    // other's.
    pair_t q;
    pair_init_on_battery(&q);
    q.slow.takes_ms = WAKE_QUICK_MS + 1000u;
    pair_run_until(&q, 1000u);
    HAC_CHECK(sensor_manager_set_interval(&q.mgr, CO2_ID, INTERVAL_MS));
    pair_run_until(&q, WAKE_QUICK_MS);
    HAC_CHECK_EQ_INT((int)q.quick.reads, 1);
    told_says(&q.quick, 26.0f, 31.0f);
    pair_run_until(&q, 60000u);
    HAC_CHECK_EQ_F32(q.air.temperature_c.value, 21.5f, VALUE_EPS);
    check_follow(&q, QUANTITY_TEMPERATURE, FOLLOW_MOVED, CO2_ID, __LINE__);  // the next one is
}

static void a_source_that_measures_one_way_is_compared_through_a_change(void)
{
    pair_t p;
    pair_init(&p);
    p.quick.port.set_interval = NULL;
    pair_run_until(&p, 60000u);
    HAC_CHECK(sensor_manager_set_interval(&p.mgr, CO2_ID, SLOW_INTERVAL_MS));
    told_says(&p.quick, 21.0f, 40.0f);
    pair_measures_besides(&p);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 20.5f, VALUE_EPS);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_MOVED, CO2_ID, __LINE__);
}

static void a_slow_source_that_fails_is_asked_again_within_seconds(void)
{
    pair_t p;
    pair_init(&p);
    pair_run_until(&p, SLOW_INTERVAL_MS - 1u);
    p.slow.read_result = HAL_ERR_IO;
    pair_run_until(&p, SLOW_INTERVAL_MS);
    HAC_CHECK_EQ_INT(p.air.pressure_hpa.status, VAL_ERROR);
    HAC_CHECK_EQ_INT(p.air.temperature_c.source_id, CO2_ID);  // the fallback, as it is
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 22.0f, VALUE_EPS);

    // The third failure is ten seconds after the first, and then its init().
    pair_run_until(&p, SLOW_INTERVAL_MS + 2u * SENSOR_MANAGER_DEFAULT_FAILURE_RETRY_MS);
    HAC_CHECK_EQ_INT((int)p.mgr.slots[1].failures, 3);
    p.slow.read_result = HAL_OK;
    pair_run_until(&p, SLOW_INTERVAL_MS + 2u * SENSOR_MANAGER_DEFAULT_FAILURE_RETRY_MS +
                           SENSOR_MANAGER_DEFAULT_BACKOFF_FIRST_MS);
    HAC_CHECK_EQ_INT((int)p.slow.inits, 2);
    HAC_CHECK_EQ_INT(p.air.pressure_hpa.status, VAL_OK);
    HAC_CHECK_EQ_INT(p.air.temperature_c.source_id, ENV_ID);
}

static void a_slow_source_may_take_long_over_a_measurement(void)
{
    // As BSEC's does, whose next call may be minutes from the manager's start().
    pair_t p;
    pair_init(&p);
    p.slow.takes_ms = 200000u;
    pair_run_until(&p, 199999u);
    HAC_CHECK_EQ_INT((int)p.mgr.slots[1].failures, 0);
    HAC_CHECK_EQ_INT((int)p.slow.reads, 0);
    pair_run_until(&p, 200000u);
    HAC_CHECK_EQ_INT((int)p.slow.reads, 1);

    // Patience has an end: twice what it said.
    p.slow.read_result = HAL_ERR_NOT_READY;
    pair_run_until(&p, SLOW_INTERVAL_MS + 399999u);
    HAC_CHECK_EQ_INT((int)p.mgr.slots[1].failures, 0);
    pair_run_until(&p, SLOW_INTERVAL_MS + 400000u);
    HAC_CHECK_EQ_INT((int)p.mgr.slots[1].failures, 1);
}

static void a_source_measured_seldom_stalls_as_soon_as_any(void)
{
    // An SCD41's single shot, which said that it would be a moment: a device on a
    // battery is awake for as long as it waits.
    pair_t p;
    pair_init(&p);
    p.slow.read_result = HAL_ERR_NOT_READY;
    pair_run_until(&p, SENSOR_MANAGER_DEFAULT_STALL_TIMEOUT_MS - 1u);
    HAC_CHECK_EQ_INT((int)p.mgr.slots[1].failures, 0);
    pair_run_until(&p, SENSOR_MANAGER_DEFAULT_STALL_TIMEOUT_MS);
    HAC_CHECK_EQ_INT((int)p.mgr.slots[1].failures, 1);
}

static void the_time_of_a_value_never_goes_back(void)
{
    // The slow one's reading is two seconds younger than the quick one's last.
    pair_t p;
    pair_init(&p);
    p.slow.takes_ms = 2000u;
    pair_run_until(&p, 3000u);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 21.5f, VALUE_EPS);
    HAC_CHECK_EQ_U64(p.air.temperature_c.ts_ms, 2000u);
}

static void a_value_moves_with_one_quicker_source_not_from_one_to_another(void)
{
    // Two quick ones, two degrees apart. The one the value moved with fails: the
    // other's number, set against the first's, would be a move that never was.
    pair_t p;
    pair_init(&p);
    told_source_t third;
    told_make(&third, OTHER_ID, SENS_CAP_TEMPERATURE, fake_clock_port(&p.clock));
    told_says(&third, 24.0f, 0.0f);
    HAC_CHECK_EQ_INT(sensor_manager_add(&p.mgr, &third.port, INTERVAL_MS), HAL_OK);
    static const uint8_t all[] = {ENV_ID, CO2_ID, OTHER_ID};
    HAC_CHECK_EQ_INT(sensor_manager_set_priority(&p.mgr, QUANTITY_TEMPERATURE, all, sizeof(all)),
                     HAL_OK);
    pair_run_until(&p, 0u);
    p.quick.read_result = HAL_ERR_IO;
    pair_run_until(&p, 10000u);
    HAC_CHECK_EQ_INT((int)third.reads, 3);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 21.5f, VALUE_EPS);
}

static void two_quick_sources_do_not_move_each_other(void)
{
    // As without BSEC: the preferred one's number, whatever the other says
    // between two of its readings.
    pair_t p;
    pair_init(&p);
    p.mgr.slots[1].interval_ms = INTERVAL_MS;
    p.quick.takes_ms = 2000u;
    pair_run_until(&p, INTERVAL_MS);
    told_says(&p.quick, 10.0f, 10.0f);
    pair_run_until(&p, INTERVAL_MS + 3000u);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 21.5f, VALUE_EPS);
    HAC_CHECK_EQ_U64(p.air.temperature_c.ts_ms, INTERVAL_MS);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_NONE, 0u, __LINE__);

    // Nor at any pace at which its own next reading is as near as the other's may be.
    p.mgr.slots[1].interval_ms = SENSOR_MANAGER_BESIDE_MS;
    pair_run_until(&p, p.clock.now_ms);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_NONE, 0u, __LINE__);
    p.mgr.slots[1].interval_ms = SENSOR_MANAGER_BESIDE_MS + 1u;
    pair_run_until(&p, p.clock.now_ms);
    HAC_CHECK(p.mgr.follows[QUANTITY_TEMPERATURE].how != FOLLOW_NONE);
}

// --- another pace (docs/adr/0052) ------------------------------------------------

static void another_interval_counts_from_the_last_measurement(void)
{
    pair_t p;
    pair_init(&p);
    pair_run_until(&p, 60000u);
    HAC_CHECK_EQ_INT(p.quick.told_ms, INTERVAL_MS);  // told of the first one too
    HAC_CHECK_EQ_INT((int)p.quick.tellings, 1);
    HAC_CHECK(sensor_manager_set_interval(&p.mgr, CO2_ID, SLOW_INTERVAL_MS));
    HAC_CHECK(sensor_manager_set_interval(&p.mgr, CO2_ID, SLOW_INTERVAL_MS));
    const uint32_t reads = p.quick.reads;
    pair_run_until(&p, 60000u + SLOW_INTERVAL_MS - 1u);
    HAC_CHECK_EQ_INT((int)(p.quick.reads - reads), 0);
    HAC_CHECK_EQ_INT(p.quick.told_ms, SLOW_INTERVAL_MS);
    HAC_CHECK_EQ_INT((int)p.quick.tellings, 2);
    pair_run_until(&p, 60000u + SLOW_INTERVAL_MS);
    HAC_CHECK_EQ_INT((int)(p.quick.reads - reads), 1);

    // And back, long after its last one: at once.
    pair_run_until(&p, 60000u + SLOW_INTERVAL_MS + 100000u);
    HAC_CHECK(sensor_manager_set_interval(&p.mgr, CO2_ID, INTERVAL_MS));
    pair_run_until(&p, p.clock.now_ms);
    HAC_CHECK_EQ_INT((int)(p.quick.reads - reads), 2);

    HAC_CHECK(!sensor_manager_set_interval(&p.mgr, 99u, INTERVAL_MS));
    HAC_CHECK(!sensor_manager_set_interval(&p.mgr, CO2_ID, 0u));
}

static void a_measuring_source_hears_of_the_interval_afterwards(void)
{
    pair_t p;
    pair_init(&p);
    p.quick.takes_ms = 2000u;
    pair_run_until(&p, 1000u);
    HAC_CHECK(sensor_manager_set_interval(&p.mgr, CO2_ID, SLOW_INTERVAL_MS));
    pair_run_until(&p, 1999u);
    HAC_CHECK_EQ_INT(p.quick.told_ms, INTERVAL_MS);
    pair_run_until(&p, 2000u);
    HAC_CHECK_EQ_INT((int)p.quick.reads, 1);
    HAC_CHECK_EQ_INT(p.quick.told_ms, SLOW_INTERVAL_MS);  // in the step that read it
}

// USB plugged in during a single shot, which takes as long as the periodic measurement's
// interval: the next one is due the moment it is read, and the sensor hears of the change
// before that all the same.
static void a_source_due_again_at_once_hears_of_the_interval_first(void)
{
    pair_t p;
    pair_init_on_battery(&p);
    pair_run_until(&p, 1000u);
    HAC_CHECK(sensor_manager_set_interval(&p.mgr, CO2_ID, WAKE_QUICK_MS));
    pair_run_until(&p, WAKE_QUICK_MS);
    HAC_CHECK_EQ_INT((int)p.quick.reads, 1);
    HAC_CHECK_EQ_INT(p.mgr.slots[0].state, SENSOR_SLOT_MEASURING);  // the next one
    HAC_CHECK_EQ_INT(p.quick.told_ms, WAKE_QUICK_MS);
}

static void a_source_that_fails_at_the_change_has_failed(void)
{
    pair_t p;
    pair_init(&p);
    pair_run_until(&p, 0u);
    p.quick.interval_result = HAL_ERR_UNSUPPORTED;  // it goes on as it did: no failure
    HAC_CHECK(sensor_manager_set_interval(&p.mgr, CO2_ID, 2u * INTERVAL_MS));
    pair_run_until(&p, 1000u);
    HAC_CHECK_EQ_INT((int)p.mgr.slots[0].failures, 0);
    p.quick.interval_result = HAL_ERR_IO;
    HAC_CHECK(sensor_manager_set_interval(&p.mgr, CO2_ID, 3u * INTERVAL_MS));
    pair_run_until(&p, 2000u);
    HAC_CHECK_EQ_INT((int)p.mgr.slots[0].failures, 1);
    HAC_CHECK_EQ_INT((int)p.quick.tellings, 3);  // not asked again and again
}

// Busy with something of its own: told at the next poll, and no failure.
static void a_source_too_busy_to_listen_is_told_again(void)
{
    pair_t p;
    pair_init(&p);
    pair_run_until(&p, 0u);
    p.quick.interval_result = HAL_ERR_BUSY;
    HAC_CHECK(sensor_manager_set_interval(&p.mgr, CO2_ID, 2u * INTERVAL_MS));
    (void)sensor_manager_poll(&p.mgr, &p.air);
    HAC_CHECK_EQ_INT((int)p.mgr.slots[0].failures, 0);
    p.quick.interval_result = HAL_OK;
    p.quick.told_ms = 0u;
    (void)sensor_manager_poll(&p.mgr, &p.air);
    HAC_CHECK_EQ_INT(p.quick.told_ms, 2u * INTERVAL_MS);
}

// ... and what a failed one is tried again at is its backoff, not its interval.
static void a_new_interval_does_not_put_off_a_retry(void)
{
    pair_t p;
    pair_init(&p);
    pair_run_until(&p, 1000u);
    p.quick.read_result = HAL_ERR_IO;
    pair_run_until(&p, INTERVAL_MS);
    const uint64_t due_ms = p.mgr.slots[0].due_ms;
    HAC_CHECK(p.mgr.slots[0].consecutive_failures > 0u);
    HAC_CHECK(sensor_manager_set_interval(&p.mgr, CO2_ID, SLOW_INTERVAL_MS));
    HAC_CHECK_EQ_U64(p.mgr.slots[0].due_ms, due_ms);
}

static void a_measurement_besides_moves_no_other(void)
{
    pair_t p;
    pair_init(&p);
    pair_run_until(&p, 100000u);
    const uint32_t reads = p.slow.reads;
    sensor_manager_measure_now(&p.mgr, ENV_ID);
    pair_run_until(&p, 100000u);
    HAC_CHECK_EQ_INT((int)(p.slow.reads - reads), 1);
    pair_run_until(&p, SLOW_INTERVAL_MS - 1u);
    HAC_CHECK_EQ_INT((int)(p.slow.reads - reads), 1);
    pair_run_until(&p, SLOW_INTERVAL_MS);  // when it was due
    HAC_CHECK_EQ_INT((int)(p.slow.reads - reads), 2);

    // Not of one that is measuring.
    p.slow.takes_ms = 5000u;
    pair_run_until(&p, 2u * SLOW_INTERVAL_MS + 1000u);
    HAC_CHECK_EQ_INT(p.mgr.slots[1].state, SENSOR_SLOT_MEASURING);
    const uint64_t due_ms = p.mgr.slots[1].due_ms;
    sensor_manager_measure_now(&p.mgr, ENV_ID);
    sensor_manager_move_next(&p.mgr, ENV_ID, 0u);
    HAC_CHECK_EQ_U64(p.mgr.slots[1].due_ms, due_ms);
}

static void the_next_measurement_moves_and_those_after_it(void)
{
    pair_t p;
    pair_init(&p);
    pair_run_until(&p, 1000u);
    sensor_manager_move_next(&p.mgr, ENV_ID, 280000u);
    pair_run_until(&p, 279999u);
    HAC_CHECK_EQ_INT((int)p.slow.reads, 1);
    pair_run_until(&p, 280000u);
    HAC_CHECK_EQ_INT((int)p.slow.reads, 2);
    pair_run_until(&p, 280000u + SLOW_INTERVAL_MS - 1u);
    HAC_CHECK_EQ_INT((int)p.slow.reads, 2);
    pair_run_until(&p, 280000u + SLOW_INTERVAL_MS);
    HAC_CHECK_EQ_INT((int)p.slow.reads, 3);
}

static void a_look_is_no_reading(void)
{
    pair_t p;
    pair_init(&p);
    pair_run_until(&p, 1000u);
    const uint32_t reads = p.mgr.slots[0].reads;
    told_says(&p.quick, 30.0f, 20.0f);
    sensor_sample_t seen;
    HAC_CHECK_EQ_INT(sensor_manager_look(&p.mgr, CO2_ID, &seen), HAL_OK);
    HAC_CHECK_EQ_F32(seen.temperature_c.value, 30.0f, VALUE_EPS);
    (void)sensor_manager_poll(&p.mgr, &p.air);
    HAC_CHECK_EQ_INT(p.mgr.slots[0].reads, reads);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 21.5f, VALUE_EPS);

    HAC_CHECK_EQ_INT(sensor_manager_look(&p.mgr, 99u, &seen), HAL_ERR_NOT_READY);
    p.slow.port.look = NULL;
    HAC_CHECK_EQ_INT(sensor_manager_look(&p.mgr, ENV_ID, &seen), HAL_ERR_UNSUPPORTED);
    p.quick.read_result = HAL_ERR_IO;
    pair_run_until(&p, INTERVAL_MS);
    HAC_CHECK_EQ_INT(sensor_manager_look(&p.mgr, CO2_ID, &seen), HAL_ERR_NOT_READY);
    HAC_CHECK_EQ_INT((int)p.quick.looks, 1);
}

static void measuring_is_what_is_read_soon(void)
{
    pair_t p;
    pair_init(&p);
    p.slow.takes_ms = 8000u;
    (void)sensor_manager_poll(&p.mgr, &p.air);
    HAC_CHECK(sensor_manager_measuring(&p.mgr, 0u, 8000u));
    HAC_CHECK(!sensor_manager_measuring(&p.mgr, 0u, 7999u));
    pair_run_until(&p, 8000u);
    HAC_CHECK(!sensor_manager_measuring(&p.mgr, 8000u, 8000u));
}

// One that fails is not worth a wake each time it is tried: only its interval is.
static void a_failing_source_wakes_nobody_sooner_than_its_interval(void)
{
    pair_t p;
    pair_init(&p);
    (void)sensor_manager_set_interval(&p.mgr, CO2_ID, SLOW_INTERVAL_MS);
    pair_run_until(&p, 1000u);
    HAC_CHECK_EQ_U64(sensor_manager_wake_ms(&p.mgr, 0u, 1000u), SLOW_INTERVAL_MS);
    p.slow.started_ms = 0u;
    p.slow.takes_ms = 310000u;  // as BSEC says when its next call is
    HAC_CHECK_EQ_U64(sensor_manager_wake_ms(&p.mgr, 1u, 1000u), 310000u);
    p.slow.takes_ms = 0u;
    p.quick.read_result = HAL_ERR_IO;
    pair_run_until(&p, SLOW_INTERVAL_MS + 60000u);
    HAC_CHECK(p.mgr.slots[0].reinit_attempts > 0u);
    HAC_CHECK_EQ_INT(p.mgr.slots[0].state, SENSOR_SLOT_BACKOFF);
    HAC_CHECK_EQ_U64(sensor_manager_wake_ms(&p.mgr, 0u, p.clock.now_ms),
                     p.mgr.slots[0].failed_ms + SLOW_INTERVAL_MS);
    HAC_CHECK_EQ_U64(sensor_manager_wake_ms(&p.mgr, 2u, 0u), SENSOR_MANAGER_NO_DEADLINE);
}

static void the_preferred_source_is_the_first_named_that_measures_it(void)
{
    pair_t p;
    pair_init(&p);
    HAC_CHECK(sensor_manager_preferred(&p.mgr, QUANTITY_TEMPERATURE) == &p.mgr.slots[1]);
    HAC_CHECK(sensor_manager_preferred(&p.mgr, QUANTITY_PRESSURE) == &p.mgr.slots[1]);
    HAC_CHECK(sensor_manager_preferred(&p.mgr, QUANTITY_CO2) == NULL);  // neither measures it
    p.quick.port.caps = SENS_CAP_CO2;
    HAC_CHECK(sensor_manager_preferred(&p.mgr, QUANTITY_CO2) == &p.mgr.slots[0]);
}

// --- through a deep sleep (docs/adr/0051) ---------------------------------------

static sensor_manager_kept_t g_kept;

// The chip boots: the manager and the sources are set up afresh, saying what they
// said, and go on from what was kept, `asleep_ms` later.
static void pair_boots(pair_t *p, uint32_t asleep_ms)
{
    const pair_t was = *p;
    fake_clock_t clock = p->clock;
    fake_clock_advance(&clock, asleep_ms);
    pair_init(p);
    p->clock.now_ms = clock.now_ms;
    p->quick.says = was.quick.says;
    p->slow.says = was.slow.says;
    p->quick.resume_result = was.quick.resume_result;
    p->slow.resume_result = was.slow.resume_result;
    p->quick.state_bytes = was.quick.state_bytes;
    p->slow.state_bytes = was.slow.state_bytes;
    sensor_manager_resume(&p->mgr, &g_kept);
}

static void after_a_sleep_every_source_goes_on_where_it_was(void)
{
    pair_t p;
    pair_init(&p);
    pair_run_until(&p, SLOW_INTERVAL_MS + 2000u);
    p.quick.token = 0x51u;
    p.slow.token = 0x52u;
    const uint64_t quick_due = p.mgr.slots[0].due_ms;
    const uint64_t slow_due = p.mgr.slots[1].due_ms;
    const uint32_t quick_reads = p.mgr.slots[0].reads;
    HAC_CHECK_EQ_INT(sensor_manager_suspend(&p.mgr, &g_kept), HAL_OK);
    HAC_CHECK_EQ_INT(p.quick.suspends, 1);
    HAC_CHECK_EQ_INT(p.slow.suspends, 1);

    pair_boots(&p, 1000u);
    HAC_CHECK_EQ_INT(p.quick.resumes, 1);
    HAC_CHECK_EQ_INT(p.slow.resumes, 1);
    HAC_CHECK_EQ_INT(p.quick.token, 0x51);  // each its own state, not the other's
    HAC_CHECK_EQ_INT(p.slow.token, 0x52);
    HAC_CHECK_EQ_INT(p.quick.told_ms, 0);  // set up afresh, it has yet to hear of its interval
    (void)sensor_manager_poll(&p.mgr, &p.air);
    HAC_CHECK_EQ_INT(p.quick.told_ms, INTERVAL_MS);
    HAC_CHECK_EQ_U64(p.mgr.slots[0].due_ms, quick_due);
    HAC_CHECK_EQ_U64(p.mgr.slots[1].due_ms, slow_due);
    HAC_CHECK(p.mgr.slots[0].source == &p.quick.port);
    HAC_CHECK(p.mgr.slots[1].source == &p.slow.port);

    // What was read before is there at once, and nothing is asked of a sensor.
    HAC_CHECK_EQ_U64(sensor_manager_poll(&p.mgr, &p.air), quick_due);
    HAC_CHECK_EQ_INT(p.air.temperature_c.status, VAL_OK);
    HAC_CHECK_EQ_INT(p.air.temperature_c.source_id, ENV_ID);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 21.5f, VALUE_EPS);
    HAC_CHECK_EQ_INT(p.quick.reads + p.slow.reads, 0);

    // The slow one's value still moves with the quicker one, from its reading before
    // the sleep.
    told_says(&p.quick, 22.4f, 40.0f);
    pair_run_until(&p, quick_due);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 21.9f, VALUE_EPS);
    HAC_CHECK_EQ_INT(p.quick.inits + p.slow.inits, 0);
    HAC_CHECK_EQ_INT(p.mgr.slots[0].reads, quick_reads + 1u);
}

static void at_the_batterys_pace_the_number_moves_across_the_sleeps(void)
{
    pair_t p;
    pair_init_on_battery(&p);
    pair_run_until(&p, 6000u);
    HAC_CHECK_EQ_INT(sensor_manager_suspend(&p.mgr, &g_kept), HAL_OK);
    pair_boots(&p, 94000u);
    p.quick.takes_ms = WAKE_QUICK_MS;
    told_says(&p.quick, 21.4f, 42.0f);
    (void)sensor_manager_poll(&p.mgr, &p.air);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_MEASURED, CO2_ID, __LINE__);
    pair_measures_besides(&p);  // told of its interval again, which is the one it had
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 20.9f, VALUE_EPS);
    HAC_CHECK_EQ_F32(p.air.humidity_rh.value, 45.0f, VALUE_EPS);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_MOVED, CO2_ID, __LINE__);
}

static void a_number_that_stands_does_so_across_the_sleeps(void)
{
    pair_t p;
    pair_loses_usb_while_airing(&p);
    (void)sensor_manager_poll(&p.mgr, &p.air);
    HAC_CHECK_EQ_INT(sensor_manager_suspend(&p.mgr, &g_kept), HAL_OK);
    pair_boots(&p, 60000u);
    (void)sensor_manager_poll(&p.mgr, &p.air);
    check_follow(&p, QUANTITY_TEMPERATURE, FOLLOW_WAITS, CO2_ID, __LINE__);
    HAC_CHECK_EQ_F32(p.air.temperature_c.value, 19.5f, VALUE_EPS);
    HAC_CHECK_EQ_F32(p.air.humidity_rh.value, 36.0f, VALUE_EPS);
    HAC_CHECK_EQ_U64(p.air.temperature_c.ts_ms, 60000u);
}

static void a_measuring_source_keeps_the_device_awake(void)
{
    pair_t p;
    pair_init(&p);
    p.quick.takes_ms = 2000u;
    p.slow.takes_ms = 3000u;
    (void)sensor_manager_poll(&p.mgr, &p.air);
    HAC_CHECK_EQ_INT(p.mgr.slots[0].state, SENSOR_SLOT_MEASURING);
    p.slow.suspend_result = HAL_ERR_BUSY;
    HAC_CHECK_EQ_INT(sensor_manager_suspend(&p.mgr, &g_kept), HAL_ERR_BUSY);

    // And nothing is lost: the quick source, suspended first, is started again.
    pair_run_until(&p, 3u * INTERVAL_MS);
    HAC_CHECK_EQ_INT(p.quick.inits, 1);
    HAC_CHECK_EQ_INT(p.quick.reads, 3);  // the first 2 s late, then on time
    HAC_CHECK_EQ_INT(p.mgr.slots[0].failures, 0);
    HAC_CHECK_EQ_INT(p.slow.reads, 1);
}

// A periodic SCD41 is one: its measuring stops with suspend(), and there is nothing
// to go on with.
static void a_source_with_nothing_to_go_on_with_starts_over_when_it_is_due(void)
{
    pair_t p;
    pair_init(&p);
    pair_run_until(&p, INTERVAL_MS + 1000u);
    p.quick.state_bytes = 0u;
    HAC_CHECK_EQ_INT(sensor_manager_suspend(&p.mgr, &g_kept), HAL_OK);
    pair_boots(&p, 1000u);
    HAC_CHECK_EQ_INT(p.quick.resumes, 0);
    HAC_CHECK_EQ_INT(p.slow.resumes, 1);
    HAC_CHECK_EQ_U64(sensor_manager_poll(&p.mgr, &p.air), 2u * INTERVAL_MS);
    HAC_CHECK_EQ_INT(p.quick.inits, 0);  // its last reading is good until then
    pair_run_until(&p, 2u * INTERVAL_MS);
    HAC_CHECK_EQ_INT(p.quick.inits, 1);
    HAC_CHECK_EQ_INT(p.quick.reads, 1);
}

static void a_source_that_refuses_its_state_starts_over(void)
{
    pair_t p;
    pair_init(&p);
    pair_run_until(&p, INTERVAL_MS + 1000u);
    p.slow.resume_result = HAL_ERR_INVALID_ARG;
    HAC_CHECK_EQ_INT(sensor_manager_suspend(&p.mgr, &g_kept), HAL_OK);
    pair_boots(&p, 1000u);
    HAC_CHECK_EQ_INT(p.mgr.slots[0].state, SENSOR_SLOT_IDLE);
    HAC_CHECK_EQ_INT(p.mgr.slots[1].state, SENSOR_SLOT_UNINIT);
    pair_run_until(&p, SLOW_INTERVAL_MS);
    HAC_CHECK_EQ_INT(p.slow.inits, 1);
    HAC_CHECK_EQ_INT(p.slow.reads, 1);
}

// Neither a sensor that fails nor a state too large is a reason to stay awake: a
// broken sensor would run the cell down (requirement 15.1).
static void what_cannot_be_kept_does_not_prevent_the_sleep(void)
{
    pair_t p;
    pair_init(&p);
    pair_run_until(&p, INTERVAL_MS);
    p.quick.suspend_result = HAL_ERR_IO;
    p.slow.state_bytes = SENSOR_MANAGER_STATES_BYTES + 1u;
    HAC_CHECK_EQ_INT(sensor_manager_suspend(&p.mgr, &g_kept), HAL_OK);
    HAC_CHECK_EQ_INT(g_kept.slots[0].state_bytes, 0);
    HAC_CHECK_EQ_INT(g_kept.slots[1].state_bytes, 0);
    pair_boots(&p, 1000u);
    HAC_CHECK_EQ_INT(p.mgr.slots[0].state, SENSOR_SLOT_UNINIT);
    HAC_CHECK_EQ_INT(p.mgr.slots[1].state, SENSOR_SLOT_UNINIT);

    // To the last byte there is room.
    pair_init(&p);
    pair_run_until(&p, INTERVAL_MS);
    p.slow.state_bytes = SENSOR_MANAGER_STATES_BYTES - p.quick.state_bytes;
    HAC_CHECK_EQ_INT(sensor_manager_suspend(&p.mgr, &g_kept), HAL_OK);
    pair_boots(&p, 1000u);
    HAC_CHECK_EQ_INT(p.slow.resumes, 1);
}

static void a_failing_source_keeps_its_backoff_through_a_sleep(void)
{
    pair_t p;
    pair_init(&p);
    p.quick.read_result = HAL_ERR_IO;
    for (uint64_t t = 1000u; t < 60000u && p.mgr.slots[0].state != SENSOR_SLOT_BACKOFF;
         t += 1000u) {
        pair_run_until(&p, t);
    }
    HAC_CHECK_EQ_INT(p.mgr.slots[0].state, SENSOR_SLOT_BACKOFF);
    const uint64_t due = p.mgr.slots[0].due_ms;
    const uint32_t attempts = p.mgr.slots[0].reinit_attempts;
    p.quick.suspends = 0u;
    HAC_CHECK_EQ_INT(sensor_manager_suspend(&p.mgr, &g_kept), HAL_OK);
    HAC_CHECK_EQ_INT(p.quick.suspends, 0);  // there is nothing to suspend
    pair_boots(&p, 1000u);
    HAC_CHECK_EQ_INT(p.quick.resumes, 0);
    HAC_CHECK_EQ_INT(p.mgr.slots[0].state, SENSOR_SLOT_BACKOFF);
    HAC_CHECK_EQ_U64(p.mgr.slots[0].due_ms, due);
    HAC_CHECK_EQ_INT(p.mgr.slots[0].reinit_attempts, attempts);
}

// The block names sources by id: a firmware with others, or in another order, gives
// each its own state and starts the rest.
static void states_find_their_sources_by_id(void)
{
    pair_t p;
    pair_init(&p);
    pair_run_until(&p, INTERVAL_MS + 1000u);
    p.quick.token = 0x51u;
    p.slow.token = 0x52u;
    HAC_CHECK_EQ_INT(sensor_manager_suspend(&p.mgr, &g_kept), HAL_OK);

    told_source_t other;
    told_make(&other, OTHER_ID, SENS_CAP_CO2, fake_clock_port(&p.clock));
    told_make(&p.slow, ENV_ID, SENS_CAP_TEMPERATURE, fake_clock_port(&p.clock));
    const sensor_manager_config_t cfg = sensor_manager_config_default();
    sensor_manager_init(&p.mgr, fake_clock_port(&p.clock), NULL, &cfg);
    HAC_CHECK_EQ_INT(sensor_manager_add(&p.mgr, &other.port, INTERVAL_MS), HAL_OK);
    HAC_CHECK_EQ_INT(sensor_manager_add(&p.mgr, &p.slow.port, 2u * INTERVAL_MS), HAL_OK);
    sensor_manager_resume(&p.mgr, &g_kept);
    HAC_CHECK_EQ_INT(p.slow.token, 0x52);
    HAC_CHECK_EQ_INT(p.mgr.slots[1].interval_ms, SLOW_INTERVAL_MS);  // the one it slept at
    HAC_CHECK_EQ_INT(other.resumes, 0);
    (void)sensor_manager_poll(&p.mgr, &p.air);
    HAC_CHECK_EQ_INT(other.inits, 1);
    HAC_CHECK_EQ_INT(p.slow.inits, 0);
}

static void a_sleep_that_did_not_come_changes_nothing(void)
{
    pair_t p;
    pair_init(&p);
    p.quick.takes_ms = 2000u;
    pair_run_until(&p, INTERVAL_MS + 1000u);
    HAC_CHECK_EQ_INT(p.mgr.slots[0].state, SENSOR_SLOT_MEASURING);
    HAC_CHECK_EQ_INT(sensor_manager_suspend(&p.mgr, &g_kept), HAL_OK);
    sensor_manager_stay_awake(&p.mgr);
    pair_run_until(&p, 2u * INTERVAL_MS + 2000u);
    HAC_CHECK_EQ_INT(p.quick.inits, 1);
    HAC_CHECK_EQ_INT(p.quick.reads, 3);  // the one stopped was asked for again
    HAC_CHECK_EQ_INT(p.mgr.slots[0].failures, 0);
}

// The quick source has a sleep of its own, as the SCD41 has, and the slow one has none.
static void pair_powers_down(pair_t *p, hal_status_t result)
{
    p->quick.port.power_down = told_power_down;
    p->quick.power_down_result = result;
    HAC_CHECK_EQ_INT(sensor_manager_suspend(&p->mgr, &g_kept), HAL_OK);
    HAC_CHECK_EQ_INT(p->quick.power_downs, 0);  // not before every source has let it sleep
    sensor_manager_power_down(&p->mgr, &g_kept);
    HAC_CHECK_EQ_INT(p->quick.power_downs, 1);
}

// Not when its interval says, which on a battery is minutes away: a sensor that sleeps has
// no reading that is still good.
static void a_source_powered_down_starts_over_at_once_after_the_sleep(void)
{
    pair_t p;
    pair_init_on_battery(&p);
    pair_run_until(&p, 6000u);
    pair_powers_down(&p, HAL_OK);
    pair_boots(&p, 1000u);
    HAC_CHECK_EQ_INT(p.quick.resumes, 0);
    HAC_CHECK_EQ_INT(p.slow.resumes, 1);  // from its own bytes, behind those that are void
    HAC_CHECK_EQ_INT(p.mgr.slots[0].state, SENSOR_SLOT_UNINIT);
    HAC_CHECK(p.mgr.slots[0].source == &p.quick.port);
    (void)sensor_manager_poll(&p.mgr, &p.air);
    HAC_CHECK_EQ_INT(p.quick.inits, 1);
    HAC_CHECK_EQ_INT(p.slow.inits, 0);
    HAC_CHECK_EQ_INT(p.mgr.slots[0].failures, 0);
}

static void a_source_that_cannot_be_powered_down_goes_on(void)
{
    pair_t p;
    pair_init_on_battery(&p);
    pair_run_until(&p, 6000u);
    const uint64_t due = p.mgr.slots[0].due_ms;
    pair_powers_down(&p, HAL_ERR_IO);
    pair_boots(&p, 1000u);
    HAC_CHECK_EQ_INT(p.quick.resumes, 1);
    HAC_CHECK_EQ_INT(p.mgr.slots[0].state, SENSOR_SLOT_IDLE);
    HAC_CHECK_EQ_U64(p.mgr.slots[0].due_ms, due);
}

static void a_source_that_is_not_there_is_not_powered_down(void)
{
    pair_t p;
    pair_init(&p);
    p.quick.port.power_down = told_power_down;
    HAC_CHECK_EQ_INT(sensor_manager_suspend(&p.mgr, &g_kept), HAL_OK);
    sensor_manager_power_down(&p.mgr, &g_kept);
    HAC_CHECK_EQ_INT(p.quick.power_downs, 0);
}

// --- the merge's order of statuses -------------------------------------------

static void a_warming_primary_loses_to_a_working_fallback(void)
{
    fixture_t f;
    fixture_default(&f);
    fault_inject_set(&f.env, FAULT_FORCE_STATUS);
    fault_inject_set_forced_status(&f.env, VAL_WARMUP);
    poll(&f);

    HAC_CHECK_EQ_INT(f.air.temperature_c.status, VAL_OK);
    HAC_CHECK_EQ_INT(f.air.temperature_c.source_id, CO2_ID);
    HAC_CHECK_EQ_INT(f.air.pressure_hpa.status, VAL_WARMUP);  // no fallback: shown as is
    fixture_dispose(&f);
}

static void a_warming_primary_beats_a_failed_fallback(void)
{
    fixture_t f;
    fixture_default(&f);
    fault_inject_set(&f.env, FAULT_FORCE_STATUS);
    fault_inject_set_forced_status(&f.env, VAL_WARMUP);
    fault_inject_set(&f.co2, FAULT_BUS_NACK);
    poll(&f);

    HAC_CHECK_EQ_INT(f.air.temperature_c.status, VAL_WARMUP);
    HAC_CHECK_EQ_INT(f.air.temperature_c.source_id, ENV_ID);
    fixture_dispose(&f);
}

static void with_both_failed_the_primary_error_is_shown(void)
{
    fixture_t f;
    fixture_default(&f);
    fault_inject_set(&f.env, FAULT_BUS_NACK);
    fault_inject_set(&f.co2, FAULT_BUS_NACK);
    poll(&f);

    HAC_CHECK_EQ_INT(f.air.temperature_c.status, VAL_ERROR);
    HAC_CHECK_EQ_INT(f.air.temperature_c.source_id, ENV_ID);
    fixture_dispose(&f);
}

// --- a poll takes time ----------------------------------------------------------

// A source whose read() waits on the clock first, as the drivers wait out
// their sensors' command times: the sample is stamped later than the moment
// the poll began.
typedef struct {
    sensor_source_t port;
    sensor_source_t *inner;
    const port_clock_t *clock;
} slow_source_t;

#define SLOW_READ_MS 50u

static sensor_source_t *slow_inner(const sensor_source_t *self)
{
    return ((const slow_source_t *)self->impl)->inner;
}

static hal_status_t slow_init(sensor_source_t *self)
{
    return slow_inner(self)->init(slow_inner(self));
}

static hal_status_t slow_start(sensor_source_t *self)
{
    return slow_inner(self)->start(slow_inner(self));
}

static uint32_t slow_ready_in_ms(const sensor_source_t *self)
{
    return slow_inner(self)->ready_in_ms(slow_inner(self));
}

static hal_status_t slow_read(sensor_source_t *self, sensor_sample_t *out)
{
    const slow_source_t *s = (const slow_source_t *)self->impl;
    s->clock->delay_ms(s->clock, SLOW_READ_MS);
    return s->inner->read(s->inner, out);
}

static hal_status_t slow_suspend(sensor_source_t *self, void *state, size_t *size)
{
    return slow_inner(self)->suspend(slow_inner(self), state, size);
}

static hal_status_t slow_resume(sensor_source_t *self, const void *state, size_t size)
{
    return slow_inner(self)->resume(slow_inner(self), state, size);
}

static void slow_deinit(sensor_source_t *self)
{
    slow_inner(self)->deinit(slow_inner(self));
}

// Found in the simulator's fake-i2c mode: a loop that aged the readings
// against the time it read before the poll saw every fresh value stamped "in
// the future", of unknown age, and so stale. The merge must use the time
// after the poll, and so must whoever ages them afterwards.
static void a_value_read_during_a_slow_poll_is_fresh_not_of_unknown_age(void)
{
    fixture_t f;
    fixture_default(&f);

    slow_source_t slow = {
        .port = f.env.port,
        .inner = &f.env.port,
        .clock = fake_clock_port(&f.clock),
    };
    slow.port.init = slow_init;
    slow.port.start = slow_start;
    slow.port.ready_in_ms = slow_ready_in_ms;
    slow.port.read = slow_read;
    slow.port.suspend = slow_suspend;
    slow.port.resume = slow_resume;
    slow.port.deinit = slow_deinit;
    slow.port.impl = &slow;
    f.mgr.slots[1].source = &slow.port;

    const uint64_t poll_began = f.clock.now_ms;
    poll(&f);
    HAC_CHECK(f.air.pressure_hpa.ts_ms > poll_began);
    HAC_CHECK_EQ_INT(f.air.pressure_hpa.status, VAL_OK);

    measurement_apply_age(&f.air.pressure_hpa, f.clock.now_ms, SENSOR_MANAGER_DEFAULT_MAX_AGE_MS);
    HAC_CHECK_EQ_INT(f.air.pressure_hpa.status, VAL_OK);
    fixture_dispose(&f);
}

// --- ambient compensation (docs/adr/0018) ------------------------------------

// Wraps a source and gives it a set_ambient() that records what it was
// handed -- standing in for the SCD4x, whose own set_ambient() is checked
// against the SCD41 model in tests/contract/test_port_sensor_contract.c.
typedef struct {
    sensor_source_t port;
    sensor_source_t *inner;
    uint32_t calls;
    float last_hpa;
    hal_status_t answer;
} ambient_recorder_t;

static sensor_source_t *inner_of(const sensor_source_t *self)
{
    return ((const ambient_recorder_t *)self->impl)->inner;
}

static hal_status_t rec_init(sensor_source_t *self)
{
    return inner_of(self)->init(inner_of(self));
}

static hal_status_t rec_start(sensor_source_t *self)
{
    return inner_of(self)->start(inner_of(self));
}

static uint32_t rec_ready_in_ms(const sensor_source_t *self)
{
    return inner_of(self)->ready_in_ms(inner_of(self));
}

static hal_status_t rec_read(sensor_source_t *self, sensor_sample_t *out)
{
    return inner_of(self)->read(inner_of(self), out);
}

static hal_status_t rec_suspend(sensor_source_t *self, void *state, size_t *size)
{
    return inner_of(self)->suspend(inner_of(self), state, size);
}

static hal_status_t rec_resume(sensor_source_t *self, const void *state, size_t size)
{
    return inner_of(self)->resume(inner_of(self), state, size);
}

static void rec_deinit(sensor_source_t *self)
{
    inner_of(self)->deinit(inner_of(self));
}

static hal_status_t rec_set_ambient(sensor_source_t *self, const sensor_ambient_t *ambient)
{
    ambient_recorder_t *r = (ambient_recorder_t *)self->impl;
    r->calls++;
    r->last_hpa = ambient->pressure_hpa.value;
    HAC_CHECK_EQ_INT(ambient->pressure_hpa.status, VAL_OK);  // only what was measured
    return r->answer;
}

// A fixture whose CO2 stand-in takes the pressure, and whose BME68x stand-in
// reports a steady 1000 hPa, or one that climbs 10 hPa over 100 s and then
// holds.
typedef struct {
    fixture_t f;
    ambient_recorder_t rec;
} ambient_fixture_t;

static void ambient_fixture_init(ambient_fixture_t *a, bool climbing)
{
    fixture_t *f = &a->f;
    fixture_default(f);

    replay_source_deinit(&f->env_replay);
    char *env_path =
        climbing ? write_temp_csv(
                       "mgr_env_climbing.csv",
                       "t_offset_s,temperature_c,humidity_rh,pressure_hpa,gas_res_ohm,status\n"
                       "0,21.0,50.0,1000.0,100000,ok\n"
                       "100,21.0,50.0,1010.0,100000,ok\n"
                       "3600,21.0,50.0,1010.0,100000,ok\n")
                 : write_temp_csv(
                       "mgr_env_steady.csv",
                       "t_offset_s,temperature_c,humidity_rh,pressure_hpa,gas_res_ohm,status\n"
                       "0,21.0,50.0,1000.0,100000,ok\n"
                       "3600,21.0,50.0,1000.0,100000,ok\n");
    HAC_CHECK(env_path != NULL);
    HAC_CHECK_EQ_INT(replay_source_init(&f->env_replay, env_path,
                                        SENS_CAP_TEMPERATURE | SENS_CAP_HUMIDITY |
                                            SENS_CAP_PRESSURE | SENS_CAP_GAS_RES,
                                        ENV_ID, fake_clock_port(&f->clock), true),
                     HAL_OK);
    fault_inject_init(&f->env, &f->env_replay.port);

    memset(&a->rec, 0, sizeof(a->rec));
    a->rec.inner = &f->co2.port;
    a->rec.answer = HAL_OK;
    a->rec.port = f->co2.port;
    a->rec.port.init = rec_init;
    a->rec.port.start = rec_start;
    a->rec.port.ready_in_ms = rec_ready_in_ms;
    a->rec.port.read = rec_read;
    a->rec.port.suspend = rec_suspend;
    a->rec.port.resume = rec_resume;
    a->rec.port.deinit = rec_deinit;
    a->rec.port.set_ambient = rec_set_ambient;
    a->rec.port.impl = &a->rec;

    // The same manager, with the recorder in the CO2 stand-in's place.
    const sensor_manager_config_t cfg = sensor_manager_config_default();
    sensor_manager_init(&f->mgr, fake_clock_port(&f->clock), NULL, &cfg);
    HAC_CHECK_EQ_INT(sensor_manager_add(&f->mgr, &a->rec.port, INTERVAL_MS), HAL_OK);
    HAC_CHECK_EQ_INT(sensor_manager_add(&f->mgr, &f->env.port, INTERVAL_MS), HAL_OK);
    set_board_priorities(&f->mgr);
}

static void the_pressure_reaches_a_compensating_source_at_once_then_only_on_change(void)
{
    ambient_fixture_t a;
    ambient_fixture_init(&a, true);

    poll(&a.f);
    HAC_CHECK_EQ_INT((int)a.rec.calls, 1);  // the first poll that measured a pressure
    HAC_CHECK_EQ_F32(a.rec.last_hpa, 1000.0f, VALUE_EPS);

    // Climbing 0.5 hPa per 5 s read: handed over every second or third read,
    // never for less than a hectopascal.
    run_until(&a.f, 100000u);
    HAC_CHECK(a.rec.calls >= 6u);
    HAC_CHECK(a.rec.calls <= 11u);
    HAC_CHECK(a.rec.last_hpa >= 1009.0f - VALUE_EPS);

    const uint32_t settled = a.rec.calls;
    run_until(&a.f, 600000u);
    HAC_CHECK(a.rec.calls <= settled + 1u);  // at most the last step to 1010
    HAC_CHECK_EQ_F32(a.rec.last_hpa, 1010.0f, 0.5f);
    fixture_dispose(&a.f);
}

static void a_compensating_source_gets_the_pressure_again_after_it_is_started_over(void)
{
    ambient_fixture_t a;
    ambient_fixture_init(&a, false);
    run_until(&a.f, 200000u);
    const uint32_t before = a.rec.calls;

    // Its init() restores the sensor's own default, so the unchanged
    // pressure must be handed over again once it is back.
    fault_inject_set(&a.f.co2, FAULT_BUS_NACK);
    run_for(&a.f, 3u * INTERVAL_MS);
    HAC_CHECK_EQ_INT(sensor_manager_slot(&a.f.mgr, 0)->state, SENSOR_SLOT_BACKOFF);
    fault_inject_clear(&a.f.co2);
    run_for(&a.f, SENSOR_MANAGER_DEFAULT_BACKOFF_FIRST_MS);

    HAC_CHECK_EQ_INT((int)a.f.co2.calls.inits, 2);
    HAC_CHECK_EQ_INT((int)a.rec.calls, (int)before + 1);
    fixture_dispose(&a.f);
}

static void a_busy_answer_is_asked_again_and_a_refused_value_is_not(void)
{
    ambient_fixture_t a;
    ambient_fixture_init(&a, false);

    a.rec.answer = HAL_ERR_BUSY;
    poll(&a.f);
    HAC_CHECK_EQ_INT((int)a.rec.calls, 1);
    run_for(&a.f, INTERVAL_MS);
    HAC_CHECK(a.rec.calls > 1u);  // asked again at the next poll
    HAC_CHECK(!sensor_manager_slot(&a.f.mgr, 0)->ambient_sent);

    a.rec.answer = HAL_ERR_INVALID_ARG;
    run_for(&a.f, INTERVAL_MS);
    HAC_CHECK(sensor_manager_slot(&a.f.mgr, 0)->ambient_sent);
    const uint32_t refused = a.rec.calls;
    run_for(&a.f, 60000u);
    HAC_CHECK_EQ_INT((int)a.rec.calls, (int)refused);  // the same value is not offered again
    fixture_dispose(&a.f);
}

static void nothing_is_handed_over_while_the_pressure_is_not_measured(void)
{
    ambient_fixture_t a;
    ambient_fixture_init(&a, false);
    fault_inject_set(&a.f.env, FAULT_ABSENT);
    run_until(&a.f, 60000u);

    HAC_CHECK_EQ_INT(a.f.air.pressure_hpa.status, VAL_ERROR);
    HAC_CHECK_EQ_INT((int)a.rec.calls, 0);
    fixture_dispose(&a.f);
}

int main(void)
{
    HAC_RUN(add_refuses_what_it_could_not_tell_apart);
    HAC_RUN(an_empty_manager_has_no_deadline_and_nothing_to_show);
    HAC_RUN(the_first_poll_initialises_starts_and_reads_every_source);
    HAC_RUN(each_source_is_read_once_per_interval);
    HAC_RUN(a_field_without_priority_takes_the_sources_in_the_order_added);
    HAC_RUN(a_priority_may_name_a_source_that_does_not_exist);
    HAC_RUN(a_source_cannot_fill_a_field_it_does_not_claim);
    HAC_RUN(requirement_15_1_one_failed_sensor_does_not_stop_the_device);
    HAC_RUN(a_failed_co2_sensor_shows_an_error_with_no_fallback);
    HAC_RUN(a_single_failed_read_is_retried_at_the_next_interval_not_reinitialised);
    HAC_RUN(the_third_failure_in_a_row_starts_the_source_over);
    HAC_RUN(an_absent_source_is_tried_at_a_doubling_backoff_up_to_the_ceiling);
    HAC_RUN(a_source_that_initialises_but_never_reads_still_backs_off);
    HAC_RUN(a_sensor_that_stops_delivering_goes_stale_then_error_then_is_started_over);
    HAC_RUN(a_stuck_sensor_ages_out_and_loses_to_the_fallback);
    HAC_RUN(a_slow_source_is_read_at_its_own_pace_and_stays_fresh_between);
    HAC_RUN(between_its_readings_the_value_moves_with_the_quicker_source);
    HAC_RUN(a_sum_of_two_humidities_stays_on_the_scale);
    HAC_RUN(without_the_quicker_source_the_last_reading_stands);
    HAC_RUN(a_quicker_source_moves_nothing_while_it_warms_up);
    HAC_RUN(a_merged_number_says_how_it_goes_on);
    HAC_RUN(a_number_that_has_moved_stands_where_it_is_when_the_other_source_fails);
    HAC_RUN(a_number_with_nothing_beside_it_follows_nothing);
    HAC_RUN(a_measurement_besides_moves_the_number_of_the_other);
    HAC_RUN(the_first_reading_after_the_others_stands_beside_it_too);
    HAC_RUN(only_readings_of_one_moment_stand_beside_each_other);
    HAC_RUN(after_a_change_of_its_interval_a_source_is_compared_afresh);
    HAC_RUN(a_change_of_supply_leaves_the_number_where_it_was);
    HAC_RUN(a_reading_from_before_the_change_stands_beside_none_after_it);
    HAC_RUN(a_source_that_measures_one_way_is_compared_through_a_change);
    HAC_RUN(a_slow_source_that_fails_is_asked_again_within_seconds);
    HAC_RUN(a_slow_source_may_take_long_over_a_measurement);
    HAC_RUN(a_source_measured_seldom_stalls_as_soon_as_any);
    HAC_RUN(the_time_of_a_value_never_goes_back);
    HAC_RUN(a_value_moves_with_one_quicker_source_not_from_one_to_another);
    HAC_RUN(two_quick_sources_do_not_move_each_other);

    HAC_RUN(another_interval_counts_from_the_last_measurement);
    HAC_RUN(a_measuring_source_hears_of_the_interval_afterwards);
    HAC_RUN(a_source_due_again_at_once_hears_of_the_interval_first);
    HAC_RUN(a_source_that_fails_at_the_change_has_failed);
    HAC_RUN(a_source_too_busy_to_listen_is_told_again);
    HAC_RUN(a_new_interval_does_not_put_off_a_retry);
    HAC_RUN(a_measurement_besides_moves_no_other);
    HAC_RUN(the_next_measurement_moves_and_those_after_it);
    HAC_RUN(a_look_is_no_reading);
    HAC_RUN(measuring_is_what_is_read_soon);
    HAC_RUN(a_failing_source_wakes_nobody_sooner_than_its_interval);
    HAC_RUN(the_preferred_source_is_the_first_named_that_measures_it);

    HAC_RUN(after_a_sleep_every_source_goes_on_where_it_was);
    HAC_RUN(at_the_batterys_pace_the_number_moves_across_the_sleeps);
    HAC_RUN(a_number_that_stands_does_so_across_the_sleeps);
    HAC_RUN(a_measuring_source_keeps_the_device_awake);
    HAC_RUN(a_source_with_nothing_to_go_on_with_starts_over_when_it_is_due);
    HAC_RUN(a_source_that_refuses_its_state_starts_over);
    HAC_RUN(what_cannot_be_kept_does_not_prevent_the_sleep);
    HAC_RUN(a_failing_source_keeps_its_backoff_through_a_sleep);
    HAC_RUN(states_find_their_sources_by_id);
    HAC_RUN(a_sleep_that_did_not_come_changes_nothing);
    HAC_RUN(a_source_powered_down_starts_over_at_once_after_the_sleep);
    HAC_RUN(a_source_that_cannot_be_powered_down_goes_on);
    HAC_RUN(a_source_that_is_not_there_is_not_powered_down);

    HAC_RUN(a_warming_primary_loses_to_a_working_fallback);
    HAC_RUN(a_warming_primary_beats_a_failed_fallback);
    HAC_RUN(with_both_failed_the_primary_error_is_shown);
    HAC_RUN(a_value_read_during_a_slow_poll_is_fresh_not_of_unknown_age);
    HAC_RUN(the_pressure_reaches_a_compensating_source_at_once_then_only_on_change);
    HAC_RUN(a_compensating_source_gets_the_pressure_again_after_it_is_started_over);
    HAC_RUN(a_busy_answer_is_asked_again_and_a_refused_value_is_not);
    HAC_RUN(nothing_is_handed_over_while_the_pressure_is_not_measured);
    return hac_test_summary();
}
