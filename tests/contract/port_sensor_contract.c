// SPDX-License-Identifier: Apache-2.0

#include "port_sensor_contract.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static void check(contract_report_fn report, void *ctx, unsigned *failures, const char *name,
                  bool ok)
{
    report(ctx, name, ok);
    if (!ok) {
        (*failures)++;
    }
}

// A source must never report data for a quantity it did not declare.
static bool fields_outside_caps_are_unavailable(const sensor_sample_t *s, sensor_caps_t caps)
{
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        if (!sensor_caps_have(caps, (quantity_t)q) && s->by_quantity[q].status != VAL_UNAVAILABLE) {
            return false;
        }
    }
    return true;
}

// Everything a source does report carries the source's id, so the sensor
// manager can tell where a value came from (architecture 4.1).
static bool reported_fields_carry_the_source_id(const sensor_sample_t *s, uint8_t id)
{
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        const measurement_f32_t *m = &s->by_quantity[q];
        if (m->status != VAL_UNAVAILABLE && m->source_id != id) {
            return false;
        }
    }
    return true;
}

// Waits ready_in_ms() and reads, until a reading arrives or the attempts run
// out.
static hal_status_t read_when_ready(sensor_source_t *src, const port_sensor_contract_env_t *env,
                                    sensor_sample_t *sample)
{
    hal_status_t status = HAL_ERR_NOT_READY;
    for (unsigned attempt = 0; attempt < PORT_SENSOR_CONTRACT_READ_ATTEMPTS && status != HAL_OK;
         attempt++) {
        const uint32_t wait_ms = src->ready_in_ms(src);
        env->advance(env->ctx, wait_ms > 0u ? wait_ms : 1u);
        status = src->read(src, sample);
    }
    return status;
}

// A typical sea-level pressure, which every source that compensates for
// pressure must accept.
#define SEA_LEVEL_HPA 1013.25f

// set_ambient(), where the source has it: a pressure nobody measured is
// ignored, and a plausible one is taken.
static void check_set_ambient(sensor_source_t *src, contract_report_fn report, void *ctx,
                              unsigned *failures)
{
    if (src->set_ambient == NULL) {
        return;  // optional: this source corrects for nothing
    }
    sensor_ambient_t ambient;
    ambient.pressure_hpa = measurement_unavailable();
    check(report, ctx, failures, "sensor.set_ambient_ignores_what_is_not_ok",
          src->set_ambient(src, &ambient) == HAL_OK);

    ambient.pressure_hpa = measurement_ok(SEA_LEVEL_HPA, 0u, 0u);
    check(report, ctx, failures, "sensor.set_ambient_takes_a_plausible_pressure",
          src->set_ambient(src, &ambient) == HAL_OK);
}

// How far apart the suite says that it will measure: a pace at which a sensor sleeps
// between two measurements, and one at which it need not. The battery's and USB's of
// this device.
#define SLOW_INTERVAL_MS 300000u
#define QUICK_INTERVAL_MS 5000u

// Another pace told, where the source has a mode for it, and a measurement in it.
static void check_pace(sensor_source_t *src, const port_sensor_contract_env_t *env,
                       uint32_t interval_ms, contract_report_fn report, void *ctx,
                       unsigned *failures)
{
    if (src->set_interval != NULL) {
        const hal_status_t told = src->set_interval(src, interval_ms);
        check(report, ctx, failures, "sensor.set_interval_ok_or_unsupported",
              told == HAL_OK || told == HAL_ERR_UNSUPPORTED);
    }
    sensor_sample_t sample;
    const bool started = src->start(src) == HAL_OK;
    check(report, ctx, failures, "sensor.read_at_another_pace_ok",
          started && read_when_ready(src, env, &sample) == HAL_OK);
}

// Whether `s` has some quantity, each of them the source's own to give.
static bool is_a_look(const sensor_sample_t *s, const sensor_source_t *src)
{
    unsigned seen = 0u;
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        seen += (s->by_quantity[q].status != VAL_UNAVAILABLE) ? 1u : 0u;
    }
    return seen > 0u && fields_outside_caps_are_unavailable(s, src->caps) &&
           reported_fields_carry_the_source_id(s, src->id);
}

static void check_look_before_init(sensor_source_t *src, contract_report_fn report, void *ctx,
                                   unsigned *failures)
{
    sensor_sample_t sample;
    if (src->look != NULL) {
        check(report, ctx, failures, "sensor.look_before_init_not_ready",
              src->look(src, &sample) == HAL_ERR_NOT_READY);
    }
}

// look(), where the source has it and is at a pace that leaves it time: between two
// measurements, during one, and the measurement unharmed by it.
static void check_look(sensor_source_t *src, const port_sensor_contract_env_t *env,
                       contract_report_fn report, void *ctx, unsigned *failures)
{
    if (src->look == NULL) {
        return;  // optional: this source has nothing quicker than a measurement
    }
    sensor_sample_t sample;
    const hal_status_t status = src->look(src, &sample);
    if (status == HAL_ERR_UNSUPPORTED) {
        return;  // this sensor has none after all: an SCD40
    }
    check(report, ctx, failures, "sensor.look_sees_what_the_source_measures",
          status == HAL_OK && is_a_look(&sample, src));
    check(report, ctx, failures, "sensor.start_after_a_look_ok", src->start(src) == HAL_OK);
    check(report, ctx, failures, "sensor.look_during_a_measurement_is_busy",
          src->look(src, &sample) == HAL_ERR_BUSY);
    check(report, ctx, failures, "sensor.read_after_a_look_ok",
          read_when_ready(src, env, &sample) == HAL_OK);
}

// suspend()'s bytes, and more than any source has to write.
static uint8_t s_state[PORT_SENSOR_CONTRACT_STATE_BYTES];

// suspend(), the sleep, and the source going on after it: with resume() if it left
// something to go on with, with init() if it did not. Returns the source that
// went on.
static sensor_source_t *check_deep_sleep(sensor_source_t *src,
                                         const port_sensor_contract_env_t *env,
                                         contract_report_fn report, void *ctx, unsigned *failures)
{
    size_t size = 0u;
    const hal_status_t no_room = src->suspend(src, s_state, &size);
    check(report, ctx, failures, "sensor.suspend_writes_no_more_than_the_room",
          size == 0u && (no_room == HAL_ERR_NO_MEM || no_room == HAL_OK));

    size = sizeof s_state;
    const hal_status_t suspended = src->suspend(src, s_state, &size);
    check(report, ctx, failures, "sensor.suspend_ok",
          suspended == HAL_OK && size <= sizeof s_state);
    if (suspended != HAL_OK || size > sizeof s_state) {
        size = 0u;
    }

    src = env->set_up_again(env->ctx);
    if (size > 0u) {
        check(report, ctx, failures, "sensor.resume_refuses_part_of_the_state",
              src->resume(src, s_state, size - 1u) == HAL_ERR_INVALID_ARG);
        check(report, ctx, failures, "sensor.resume_ok", src->resume(src, s_state, size) == HAL_OK);
    } else {
        check(report, ctx, failures, "sensor.init_after_a_sleep_ok", src->init(src) == HAL_OK);
    }

    sensor_sample_t sample;
    check(report, ctx, failures, "sensor.read_after_a_sleep_not_ready",
          src->read(src, &sample) == HAL_ERR_NOT_READY);
    check(report, ctx, failures, "sensor.start_after_a_sleep_ok", src->start(src) == HAL_OK);
    const hal_status_t status = read_when_ready(src, env, &sample);
    check(report, ctx, failures, "sensor.read_after_a_sleep_ok",
          status == HAL_OK && reported_fields_carry_the_source_id(&sample, src->id));
    return src;
}

// power_down(), where the source has it: nothing is asked of the sensor after it, until
// init() of a source set up afresh, as after the sleep or a reset; and then it measures.
static sensor_source_t *check_power_down(sensor_source_t *src,
                                         const port_sensor_contract_env_t *env,
                                         contract_report_fn report, void *ctx, unsigned *failures)
{
    if (src->power_down == NULL) {
        return src;  // optional: this sensor draws no less than it does idle
    }
    size_t size = sizeof s_state;
    if (src->suspend(src, s_state, &size) != HAL_OK) {
        return src;  // check_deep_sleep() has said so
    }
    const hal_status_t status = src->power_down(src);
    if (status == HAL_ERR_UNSUPPORTED) {
        return src;  // this sensor cannot after all: an SCD40
    }
    check(report, ctx, failures, "sensor.power_down_ok", status == HAL_OK);
    check(report, ctx, failures, "sensor.start_when_powered_down_refused",
          src->start(src) != HAL_OK);

    src = env->set_up_again(env->ctx);
    check(report, ctx, failures, "sensor.init_after_power_down_ok", src->init(src) == HAL_OK);
    sensor_sample_t sample;
    check(report, ctx, failures, "sensor.read_after_power_down_ok",
          src->start(src) == HAL_OK && read_when_ready(src, env, &sample) == HAL_OK);
    return src;
}

unsigned port_sensor_contract_run(sensor_source_t *src, const port_sensor_contract_env_t *env,
                                  contract_report_fn report, void *report_ctx)
{
    unsigned failures = 0;

    check(report, report_ctx, &failures, "sensor.name_present", src->name != NULL);
    check(report, report_ctx, &failures, "sensor.caps_not_empty", src->caps != 0);
    check_look_before_init(src, report, report_ctx, &failures);
    check(report, report_ctx, &failures, "sensor.init_ok", src->init(src) == HAL_OK);

    sensor_sample_t sample;
    check(report, report_ctx, &failures, "sensor.read_before_start_not_ready",
          src->read(src, &sample) == HAL_ERR_NOT_READY);

    check(report, report_ctx, &failures, "sensor.start_ok", src->start(src) == HAL_OK);

    hal_status_t status = read_when_ready(src, env, &sample);
    check(report, report_ctx, &failures, "sensor.read_after_ready_in_ms_ok", status == HAL_OK);
    if (status == HAL_OK) {
        check(report, report_ctx, &failures, "sensor.fields_outside_caps_unavailable",
              fields_outside_caps_are_unavailable(&sample, src->caps));
        check(report, report_ctx, &failures, "sensor.reported_fields_carry_source_id",
              reported_fields_carry_the_source_id(&sample, src->id));
    }

    check_set_ambient(src, report, report_ctx, &failures);

    // The sensor manager starts a failing source over with init() alone,
    // never deinit() first (port_sensor.h): it must come back, and forget
    // the measurement it was in.
    check(report, report_ctx, &failures, "sensor.init_again_ok", src->init(src) == HAL_OK);
    check(report, report_ctx, &failures, "sensor.init_again_forgets_the_measurement",
          src->read(src, &sample) == HAL_ERR_NOT_READY);
    // And suspended for a sleep that does not come after all, it goes on.
    size_t size = sizeof s_state;
    check(report, report_ctx, &failures, "sensor.start_after_suspend_ok",
          src->suspend(src, s_state, &size) == HAL_OK && src->start(src) == HAL_OK);
    status = read_when_ready(src, env, &sample);
    check(report, report_ctx, &failures, "sensor.read_after_init_again_ok", status == HAL_OK);

    // The slow one last: nothing sleeps between measurements seconds apart.
    check_pace(src, env, QUICK_INTERVAL_MS, report, report_ctx, &failures);
    check_pace(src, env, SLOW_INTERVAL_MS, report, report_ctx, &failures);
    check_look(src, env, report, report_ctx, &failures);

    src = check_deep_sleep(src, env, report, report_ctx, &failures);
    src = check_power_down(src, env, report, report_ctx, &failures);
    src->deinit(src);  // must not crash; the source is unusable after this
    return failures;
}
