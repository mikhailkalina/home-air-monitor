// SPDX-License-Identifier: Apache-2.0
//
// core/app/duty_cycle.c: the policy's decisions carried out on the sensor manager --
// each source's interval on each supply, the extra measurements and the looks, and when
// a sleeping device wakes.

#include "app/duty_cycle.h"

#include <stdint.h>
#include <string.h>

#include "fake_clock.h"
#include "hac_test.h"

#define CO2_ID 4u
#define AIR_ID 2u
#define THIRD_ID 7u
#define SHOT_MS 5000u
#define AIR_MS 1000u

// A source that measures for `takes_ms` and reads what the test has set.
typedef struct {
    sensor_source_t source;
    uint32_t takes_ms;
    float co2_ppm;
    float temperature_c;
    hal_status_t read_result;
    hal_status_t look_result;
    uint32_t looks;
} test_source_t;

typedef struct {
    fake_clock_t clock;
    test_source_t co2;
    test_source_t air;
    test_source_t third;  // only where a test adds it
    sensor_manager_t sensors;
    duty_cycle_t duty;
    duty_cycle_note_t note;  // the last step's
    uint32_t extras;         // measurements asked for between the regular ones
} rig_t;

static rig_t g;

static hal_status_t src_init(sensor_source_t *self)
{
    (void)self;
    return HAL_OK;
}

static uint32_t src_ready_in_ms(const sensor_source_t *self)
{
    return ((const test_source_t *)self->impl)->takes_ms;
}

static void fill(const test_source_t *t, sensor_sample_t *out)
{
    memset(out, 0, sizeof(*out));
    const uint64_t now_ms = g.clock.now_ms;
    out->temperature_c = measurement_ok(t->temperature_c, now_ms, t->source.id);
    if ((t->source.caps & SENS_CAP_CO2) != 0) {
        out->co2_ppm = measurement_ok(t->co2_ppm, now_ms, t->source.id);
    }
}

static hal_status_t src_read(sensor_source_t *self, sensor_sample_t *out)
{
    const test_source_t *t = self->impl;
    if (t->read_result == HAL_OK) {
        fill(t, out);
    }
    return t->read_result;
}

static hal_status_t src_look(sensor_source_t *self, sensor_sample_t *out)
{
    test_source_t *t = self->impl;
    t->looks++;
    fill(t, out);  // a failed one leaves something behind as well
    out->co2_ppm = measurement_unavailable();
    return t->look_result;
}

static void test_source(test_source_t *t, uint8_t id, int caps, uint32_t takes_ms)
{
    memset(t, 0, sizeof(*t));
    t->takes_ms = takes_ms;
    t->co2_ppm = 600.0f;
    t->temperature_c = 21.0f;
    t->source.name = "test";
    t->source.id = id;
    t->source.caps = (sensor_caps_t)caps;
    t->source.init = src_init;
    t->source.start = src_init;
    t->source.ready_in_ms = src_ready_in_ms;
    t->source.read = src_read;
    t->source.look = src_look;
    t->source.impl = t;
}

// The CO2 source composed to be measured every `co2_ms`.
static void rig_composed(uint32_t co2_ms)
{
    memset(&g, 0, sizeof(g));
    fake_clock_init(&g.clock);
    test_source(&g.co2, CO2_ID, SENS_CAP_CO2 | SENS_CAP_TEMPERATURE, SHOT_MS);
    test_source(&g.air, AIR_ID, SENS_CAP_TEMPERATURE, AIR_MS);
    const sensor_manager_config_t cfg = sensor_manager_config_default();
    sensor_manager_init(&g.sensors, &g.clock.port, NULL, &cfg);
    (void)sensor_manager_add(&g.sensors, &g.co2.source, co2_ms);
    (void)sensor_manager_add(&g.sensors, &g.air.source, 5000u);
    const uint8_t air_first[] = {AIR_ID, CO2_ID};
    (void)sensor_manager_set_priority(&g.sensors, QUANTITY_TEMPERATURE, air_first, 2u);
    duty_cycle_init(&g.duty, &g.sensors);
}

static void rig(void)
{
    rig_composed(5000u);
}

// Only the regular measurements and what CO2 asks for.
static void rig_without_looks(void)
{
    rig();
    g.co2.source.look = NULL;
}

// One pass, as app_core makes it: the supply, the extras, the poll, the next deadline.
static uint64_t step(power_source_t source, float mv)
{
    const measurement_f32_t battery = measurement_ok(mv, g.clock.now_ms, 3u);
    (void)duty_cycle_supply(&g.duty, source, &battery, g.clock.now_ms);
    duty_cycle_extras(&g.duty, g.clock.now_ms, &g.note);
    g.extras += (g.note.extra == POWER_EXTRA_MEASUREMENT) ? 1u : 0u;
    air_sample_t merged;
    const uint64_t poll_ms = sensor_manager_poll(&g.sensors, &merged);
    const uint64_t extra_ms = duty_cycle_next_ms(&g.duty, g.clock.now_ms);
    return (extra_ms < poll_ms) ? extra_ms : poll_ms;
}

static void run_until(power_source_t source, float mv, uint64_t end_ms)
{
    while (g.clock.now_ms < end_ms) {
        const uint64_t next_ms = step(source, mv);
        HAC_CHECK(next_ms > g.clock.now_ms);
        g.clock.now_ms = (next_ms < end_ms) ? next_ms : end_ms;
    }
}

static uint32_t interval_ms(size_t index)
{
    return sensor_manager_slot(&g.sensors, index)->interval_ms;
}

static uint32_t reads(size_t index)
{
    return sensor_manager_slot(&g.sensors, index)->reads;
}

// --- the intervals ------------------------------------------------------------------

static void each_supply_has_its_intervals(void)
{
    rig();
    (void)step(POWER_SOURCE_USB, 4200.0f);
    HAC_CHECK_EQ_INT(interval_ms(0u), 5000);
    HAC_CHECK_EQ_INT(interval_ms(1u), 5000);
    (void)step(POWER_SOURCE_BATTERY, 3900.0f);
    HAC_CHECK_EQ_INT(interval_ms(0u), DUTY_CYCLE_BATTERY_MS);
    HAC_CHECK_EQ_INT(interval_ms(1u), DUTY_CYCLE_BATTERY_MS);
    (void)step(POWER_SOURCE_USB, 4200.0f);
    HAC_CHECK_EQ_INT(interval_ms(0u), 5000);
    HAC_CHECK_EQ_INT(interval_ms(1u), 5000);
}

static void a_source_slower_than_that_stays_so(void)
{
    rig_without_looks();
    g.sensors.slots[1].interval_ms = 900000u;
    duty_cycle_init(&g.duty, &g.sensors);
    (void)step(POWER_SOURCE_BATTERY, 3900.0f);
    HAC_CHECK_EQ_INT(interval_ms(1u), 900000);
}

static void without_a_co2_source_there_is_nothing_to_pace(void)
{
    rig();
    g.co2.source.caps = SENS_CAP_TEMPERATURE;
    duty_cycle_init(&g.duty, &g.sensors);
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 1000000u);
    HAC_CHECK_EQ_INT(interval_ms(0u), DUTY_CYCLE_BATTERY_MS);
    HAC_CHECK_EQ_INT(g.co2.looks, 0);
    HAC_CHECK_EQ_INT(g.extras, 0);
}

// --- the extras ---------------------------------------------------------------------

static void co2_that_moves_is_measured_a_minute_later(void)
{
    rig_without_looks();
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 299000u);
    HAC_CHECK_EQ_INT(reads(0u), 1);
    g.co2.co2_ppm = 800.0f;
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 330000u);
    HAC_CHECK_EQ_INT(reads(0u), 2);
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 590000u);
    // Two still ones a minute apart, and the pace is over.
    HAC_CHECK_EQ_INT(reads(0u), 4);
    HAC_CHECK_EQ_INT(g.extras, 2);
    HAC_CHECK_EQ_INT(reads(1u), 2);  // the other one has its own pace
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 700000u);
    HAC_CHECK_EQ_INT(reads(0u), 5);  // and the regular ones went on when they were due
}

static void a_look_that_finds_a_change_is_followed_by_a_measurement(void)
{
    rig();
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 90000u);
    HAC_CHECK_EQ_INT(reads(0u), 1);
    HAC_CHECK_EQ_INT(g.co2.looks, 0);
    (void)step(POWER_SOURCE_BATTERY, 3900.0f);  // stepped for something else: not yet
    HAC_CHECK_EQ_INT(g.co2.looks, 0);
    g.co2.temperature_c = 21.3f;
    while (g.co2.looks == 0u && g.clock.now_ms < 300000u) {
        g.clock.now_ms = step(POWER_SOURCE_BATTERY, 3900.0f);
    }
    HAC_CHECK_EQ_INT(g.note.extra, POWER_EXTRA_LOOK);
    HAC_CHECK_EQ_INT(g.note.status, HAL_OK);
    HAC_CHECK(g.note.moved);
    HAC_CHECK_EQ_F32(g.note.seen.temperature_c.value, 21.3f, 0.001f);
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 120000u);
    HAC_CHECK_EQ_INT(reads(0u), 2);
    HAC_CHECK_EQ_INT(reads(1u), 1);
}

static void a_look_that_fails_is_no_failure_of_the_source(void)
{
    rig();
    g.co2.look_result = HAL_ERR_IO;
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 90000u);
    g.co2.temperature_c = 25.0f;  // what it left behind is not believed
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 290000u);
    HAC_CHECK_EQ_INT(g.co2.looks, 2);
    HAC_CHECK_EQ_INT(reads(0u), 1);
    HAC_CHECK_EQ_INT(sensor_manager_slot(&g.sensors, 0u)->failures, 0);
}

static void a_source_that_cannot_look_is_not_woken_for_it(void)
{
    rig_without_looks();
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 60000u);
    HAC_CHECK_EQ_U64(duty_cycle_wake_ms(&g.duty, g.clock.now_ms),
                     sensor_manager_slot(&g.sensors, 0u)->next_start_ms);
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 290000u);
    HAC_CHECK_EQ_INT(reads(0u), 1);
    HAC_CHECK_EQ_INT(g.extras, 0);
}

static void a_failing_source_is_asked_for_nothing_extra(void)
{
    rig();
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 90000u);
    g.co2.read_result = HAL_ERR_IO;
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 310000u);
    const uint32_t looks = g.co2.looks;
    HAC_CHECK_EQ_INT(looks, 2);
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 900000u);
    HAC_CHECK_EQ_INT(g.co2.looks, looks);
    HAC_CHECK_EQ_INT(g.extras, 0);
}

static void on_usb_there_are_no_extras(void)
{
    rig();
    run_until(POWER_SOURCE_USB, 4200.0f, 20000u);
    g.co2.co2_ppm = 900.0f;
    run_until(POWER_SOURCE_USB, 4200.0f, 400000u);
    HAC_CHECK_EQ_INT(g.co2.looks, 0);
    HAC_CHECK_EQ_INT(g.extras, 0);
    // Nor are its times moved: the other source's may lie anywhere between them.
    sensor_manager_move_next(&g.sensors, AIR_ID, g.clock.now_ms + 2300u);
    const uint64_t next_ms = sensor_manager_slot(&g.sensors, 0u)->next_start_ms;
    run_until(POWER_SOURCE_USB, 4200.0f, 460000u);
    HAC_CHECK_EQ_U64((sensor_manager_slot(&g.sensors, 0u)->next_start_ms - next_ms) % 5000u, 0u);
}

// --- the wake -----------------------------------------------------------------------

static void what_is_due_a_few_seconds_apart_shares_a_wake(void)
{
    rig_without_looks();
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 60000u);
    sensor_manager_move_next(&g.sensors, CO2_ID, 300000u);
    sensor_manager_move_next(&g.sensors, AIR_ID, 300000u + DUTY_CYCLE_GATHER_MS);
    HAC_CHECK_EQ_U64(duty_cycle_wake_ms(&g.duty, g.clock.now_ms), 300000u + DUTY_CYCLE_GATHER_MS);
    sensor_manager_move_next(&g.sensors, AIR_ID, 300001u + DUTY_CYCLE_GATHER_MS);
    HAC_CHECK_EQ_U64(duty_cycle_wake_ms(&g.duty, g.clock.now_ms), 300000u);
}

static void a_look_wakes_it_too(void)
{
    rig();
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 60000u);
    const uint64_t measured_ms = g.duty.policy.kept.last_ms;
    HAC_CHECK_EQ_U64(duty_cycle_wake_ms(&g.duty, g.clock.now_ms),
                     measured_ms + POWER_POLICY_LOOK_MS);
}

static void an_empty_cell_is_not_woken(void)
{
    rig_without_looks();
    run_until(POWER_SOURCE_BATTERY, 3000.0f, POWER_POLICY_CRITICAL_HOLD_MS - 1000u);
    HAC_CHECK(duty_cycle_wake_ms(&g.duty, g.clock.now_ms) != DUTY_CYCLE_NO_DEADLINE);
    run_until(POWER_SOURCE_BATTERY, 3000.0f, 2u * POWER_POLICY_CRITICAL_HOLD_MS);
    HAC_CHECK_EQ_U64(duty_cycle_wake_ms(&g.duty, g.clock.now_ms), DUTY_CYCLE_NO_DEADLINE);
}

// --- one grid for both ----------------------------------------------------------------

// How far the CO2 source's start is from the other's, at their next ones.
static uint64_t apart_ms(uint32_t grid_ms)
{
    const uint64_t a = sensor_manager_slot(&g.sensors, 0u)->next_start_ms % grid_ms;
    const uint64_t b = sensor_manager_slot(&g.sensors, 1u)->next_start_ms % grid_ms;
    const uint64_t d = (a > b) ? a - b : b - a;
    return (d < grid_ms - d) ? d : grid_ms - d;
}

static void check_aligns(uint32_t interval, uint64_t offset_ms)
{
    rig_composed(interval);
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 20000u);
    sensor_manager_move_next(&g.sensors, AIR_ID, 300000u + offset_ms);
    uint64_t last_ms = sensor_manager_slot(&g.sensors, 0u)->next_start_ms - interval;
    uint32_t seen = reads(0u);
    while (g.clock.now_ms < 6000000u) {
        g.clock.now_ms = step(POWER_SOURCE_BATTERY, 3900.0f);
        const sensor_manager_slot_t *co2 = sensor_manager_slot(&g.sensors, 0u);
        if (co2->reads == seen) {
            continue;
        }
        seen = co2->reads;
        // Never more than a tenth from its interval.
        const uint64_t taken_ms = co2->next_start_ms - last_ms;
        HAC_CHECK(taken_ms >= 2u * interval - interval / 10u);
        HAC_CHECK(taken_ms <= 2u * interval + interval / 10u + interval / 10u);
        last_ms = co2->next_start_ms - interval;
    }
    HAC_CHECK(apart_ms(DUTY_CYCLE_BATTERY_MS) <= 100u);
}

static void the_co2s_times_move_onto_the_others(void)
{
    check_aligns(300000u, 100000u);  // later
    check_aligns(300000u, 200000u);  // sooner, by the shorter way
    check_aligns(600000u, 100000u);  // every other one of its
}

// A little past the other's time it is moved back to it, not on to the next one.
static void it_moves_the_shorter_way(void)
{
    rig_without_looks();
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 20000u);
    const uint64_t air_ms = sensor_manager_slot(&g.sensors, 1u)->next_start_ms;
    sensor_manager_move_next(&g.sensors, CO2_ID, air_ms + 20000u);
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 400000u);
    HAC_CHECK(apart_ms(300000u) <= 100u);
}

// Of two others, the one that is measured more rarely sets the times: each of its
// wakes then serves all three.
static void the_slowest_of_the_others_sets_the_times(void)
{
    rig_without_looks();
    test_source(&g.third, THIRD_ID, SENS_CAP_PRESSURE, AIR_MS);
    (void)sensor_manager_add(&g.sensors, &g.third.source, 900000u);
    duty_cycle_init(&g.duty, &g.sensors);
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 20000u);
    sensor_manager_move_next(&g.sensors, THIRD_ID, 300000u + 100000u);
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 6000000u);
    const uint64_t co2_ms = sensor_manager_slot(&g.sensors, 0u)->next_start_ms;
    const uint64_t third_ms = sensor_manager_slot(&g.sensors, 2u)->next_start_ms;
    HAC_CHECK((third_ms - co2_ms + 100u) % 300000u <= 200u);
}

static void intervals_with_no_common_step_are_left_alone(void)
{
    rig_composed(420000u);
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 400000u);
    const uint64_t first_ms = sensor_manager_slot(&g.sensors, 0u)->next_start_ms;
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 800000u);
    HAC_CHECK_EQ_U64(sensor_manager_slot(&g.sensors, 0u)->next_start_ms, first_ms + 420000u);
}

// --- a report's wait for CO2 -----------------------------------------------------------------

static uint64_t awaited_ms(void)
{
    return duty_cycle_co2_awaited_ms(&g.duty, g.clock.now_ms);
}

// A reading serves for as long as a wake takes to gather and to draw; then the next one is
// waited for, when it is started, and then when it is read.
static void a_report_waits_for_the_next_co2_reading(void)
{
    rig_without_looks();
    run_until(POWER_SOURCE_BATTERY, 3900.0f, SHOT_MS + 1u);
    HAC_CHECK_EQ_INT(reads(0u), 1);
    g.clock.now_ms = SHOT_MS + DUTY_CYCLE_CO2_FRESH_MS;
    HAC_CHECK_EQ_U64(awaited_ms(), 0u);
    g.clock.now_ms++;
    HAC_CHECK_EQ_U64(awaited_ms(), 300000u);
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 300001u);
    HAC_CHECK_EQ_U64(awaited_ms(), 300000u + SHOT_MS);
    g.clock.now_ms = 300000u + SHOT_MS;  // due, and not polled yet
    HAC_CHECK_EQ_U64(awaited_ms(), 300001u + SHOT_MS);
    (void)step(POWER_SOURCE_BATTERY, 3900.0f);
    HAC_CHECK_EQ_INT(reads(0u), 2);
    HAC_CHECK_EQ_U64(awaited_ms(), 0u);
}

// An extra measurement is one as good; a look has no CO2.
static void an_extra_measurement_is_waited_for_and_a_look_is_not(void)
{
    rig();
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 50000u);
    HAC_CHECK_EQ_U64(duty_cycle_next_ms(&g.duty, g.clock.now_ms), SHOT_MS + POWER_POLICY_LOOK_MS);
    HAC_CHECK_EQ_U64(awaited_ms(), 300000u);
    g.co2.co2_ppm = 900.0f;
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 330000u);
    HAC_CHECK_EQ_U64(awaited_ms(), 300000u + SHOT_MS + POWER_POLICY_PACE_MS);
}

static void co2_that_will_not_come_is_not_waited_for(void)
{
    rig();
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 50000u);
    sensor_manager_move_next(&g.sensors, CO2_ID, g.clock.now_ms + DUTY_CYCLE_CO2_WAIT_MS);
    HAC_CHECK_EQ_U64(awaited_ms(), g.clock.now_ms + DUTY_CYCLE_CO2_WAIT_MS);
    sensor_manager_move_next(&g.sensors, CO2_ID, g.clock.now_ms + DUTY_CYCLE_CO2_WAIT_MS + 1u);
    HAC_CHECK_EQ_U64(awaited_ms(), 0u);

    // One failure is enough, though the next try is seconds away.
    g.co2.read_result = HAL_ERR_IO;
    sensor_manager_measure_now(&g.sensors, CO2_ID);
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 50001u + SHOT_MS);
    HAC_CHECK_EQ_INT(sensor_manager_slot(&g.sensors, 0u)->failures, 1);
    g.clock.now_ms += DUTY_CYCLE_CO2_FRESH_MS + 1u;
    HAC_CHECK_EQ_U64(awaited_ms(), 0u);
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 200000u);
    HAC_CHECK_EQ_INT(sensor_manager_slot(&g.sensors, 0u)->state, SENSOR_SLOT_BACKOFF);
    HAC_CHECK_EQ_U64(awaited_ms(), 0u);

    rig();
    g.co2.source.caps = SENS_CAP_TEMPERATURE;
    duty_cycle_init(&g.duty, &g.sensors);
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 50000u);
    HAC_CHECK_EQ_U64(awaited_ms(), 0u);
}

// --- through a sleep ----------------------------------------------------------------------

static void it_goes_on_after_a_sleep(void)
{
    rig();
    run_until(POWER_SOURCE_BATTERY, 3900.0f, 60000u);
    duty_cycle_kept_t kept;
    duty_cycle_keep(&g.duty, &kept);
    const uint64_t wake_ms = duty_cycle_wake_ms(&g.duty, g.clock.now_ms);
    memset(&g.duty, 0xA5, sizeof(g.duty));
    duty_cycle_init(&g.duty, &g.sensors);
    duty_cycle_resume(&g.duty, &kept);
    HAC_CHECK_EQ_U64(duty_cycle_wake_ms(&g.duty, g.clock.now_ms), wake_ms);
    // What was read before it is not taken for a new reading.
    (void)duty_cycle_next_ms(&g.duty, 70000u);
    HAC_CHECK_EQ_U64(duty_cycle_wake_ms(&g.duty, g.clock.now_ms), wake_ms);
}

int main(void)
{
    HAC_RUN(each_supply_has_its_intervals);
    HAC_RUN(a_source_slower_than_that_stays_so);
    HAC_RUN(without_a_co2_source_there_is_nothing_to_pace);
    HAC_RUN(co2_that_moves_is_measured_a_minute_later);
    HAC_RUN(a_look_that_finds_a_change_is_followed_by_a_measurement);
    HAC_RUN(a_look_that_fails_is_no_failure_of_the_source);
    HAC_RUN(a_source_that_cannot_look_is_not_woken_for_it);
    HAC_RUN(a_failing_source_is_asked_for_nothing_extra);
    HAC_RUN(on_usb_there_are_no_extras);
    HAC_RUN(what_is_due_a_few_seconds_apart_shares_a_wake);
    HAC_RUN(a_look_wakes_it_too);
    HAC_RUN(an_empty_cell_is_not_woken);
    HAC_RUN(the_co2s_times_move_onto_the_others);
    HAC_RUN(it_moves_the_shorter_way);
    HAC_RUN(the_slowest_of_the_others_sets_the_times);
    HAC_RUN(intervals_with_no_common_step_are_left_alone);
    HAC_RUN(a_report_waits_for_the_next_co2_reading);
    HAC_RUN(an_extra_measurement_is_waited_for_and_a_look_is_not);
    HAC_RUN(co2_that_will_not_come_is_not_waited_for);
    HAC_RUN(it_goes_on_after_a_sleep);
    return hac_test_summary();
}
