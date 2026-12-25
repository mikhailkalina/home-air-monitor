// SPDX-License-Identifier: Apache-2.0
//
// core/app/power_policy.c at its boundaries: the mode by the supply and the cell's
// voltage, how long an empty cell must read so, the pace after a CO2 that has moved, and
// the looks between two measurements.

#include "app/power_policy.h"

#include <stdint.h>
#include <string.h>

#include "hac_test.h"

#define MINUTE_MS 60000u
#define REGULAR_MS 300000u

static power_policy_t fresh(bool dynamic)
{
    power_policy_t p;
    power_policy_init(&p, dynamic);
    return p;
}

static power_mode_t on_cell(power_policy_t *p, float mv, uint64_t now_ms)
{
    const measurement_f32_t m = measurement_ok(mv, now_ms, 3u);
    return power_policy_supply(p, POWER_SOURCE_BATTERY, &m, now_ms);
}

static air_sample_t air(float co2_ppm, float temperature_c, float humidity_rh)
{
    air_sample_t a;
    memset(&a, 0, sizeof(a));
    a.co2_ppm = measurement_ok(co2_ppm, 0u, 1u);
    a.temperature_c = measurement_ok(temperature_c, 0u, 1u);
    a.humidity_rh = measurement_ok(humidity_rh, 0u, 1u);
    return a;
}

static void measured(power_policy_t *p, float co2_ppm, uint64_t now_ms)
{
    const air_sample_t a = air(co2_ppm, 21.0f, 45.0f);
    power_policy_measured(p, &a, now_ms);
}

static void check_extra(const power_policy_t *p, uint64_t regular_ms, power_extra_t extra,
                        uint64_t expected_ms)
{
    uint64_t at_ms = 0u;
    HAC_CHECK_EQ_INT(power_policy_extra(p, regular_ms, &at_ms), extra);
    HAC_CHECK_EQ_U64(at_ms, expected_ms);
}

// --- the mode ---------------------------------------------------------------------------

static void only_a_battery_is_a_battery(void)
{
    power_policy_t p = fresh(false);
    const measurement_f32_t mv = measurement_ok(3900.0f, 0u, 3u);
    HAC_CHECK_EQ_INT(power_policy_supply(&p, POWER_SOURCE_USB, &mv, 0u), POWER_MODE_USB);
    HAC_CHECK_EQ_INT(power_policy_supply(&p, POWER_SOURCE_UNKNOWN, &mv, 0u), POWER_MODE_USB);
    HAC_CHECK_EQ_INT(power_policy_supply(&p, POWER_SOURCE_BATTERY, &mv, 0u), POWER_MODE_BATTERY);
}

static void a_low_cell_is_low_until_it_is_clearly_not(void)
{
    power_policy_t p = fresh(false);
    HAC_CHECK_EQ_INT(on_cell(&p, 3601.0f, 0u), POWER_MODE_BATTERY);
    HAC_CHECK_EQ_INT(on_cell(&p, 3600.0f, 1u), POWER_MODE_LOW);
    HAC_CHECK_EQ_INT(on_cell(&p, 3700.0f, 2u), POWER_MODE_LOW);
    HAC_CHECK_EQ_INT(on_cell(&p, 3701.0f, 3u), POWER_MODE_BATTERY);
    HAC_CHECK_EQ_INT(on_cell(&p, 3700.0f, 4u), POWER_MODE_BATTERY);
}

static void an_empty_cell_must_read_so_for_ten_minutes(void)
{
    power_policy_t p = fresh(false);
    HAC_CHECK_EQ_INT(on_cell(&p, 3500.0f, 1000u), POWER_MODE_LOW);
    HAC_CHECK_EQ_INT(on_cell(&p, 3500.0f, 1000u + 10u * MINUTE_MS - 1u), POWER_MODE_LOW);
    // A sag that is over starts the ten minutes again.
    HAC_CHECK_EQ_INT(on_cell(&p, 3501.0f, 1000u + 10u * MINUTE_MS), POWER_MODE_LOW);
    const uint64_t again_ms = 2000u + 10u * MINUTE_MS;
    HAC_CHECK_EQ_INT(on_cell(&p, 3450.0f, again_ms), POWER_MODE_LOW);
    HAC_CHECK_EQ_INT(on_cell(&p, 3450.0f, again_ms + 10u * MINUTE_MS), POWER_MODE_CRITICAL);
}

static void only_usb_ends_an_empty_cell(void)
{
    power_policy_t p = fresh(false);
    (void)on_cell(&p, 3000.0f, 0u);
    HAC_CHECK_EQ_INT(on_cell(&p, 3000.0f, 10u * MINUTE_MS), POWER_MODE_CRITICAL);
    HAC_CHECK_EQ_INT(on_cell(&p, 3900.0f, 20u * MINUTE_MS), POWER_MODE_CRITICAL);
    const measurement_f32_t mv = measurement_ok(4220.0f, 0u, 3u);
    HAC_CHECK_EQ_INT(power_policy_supply(&p, POWER_SOURCE_USB, &mv, 21u * MINUTE_MS),
                     POWER_MODE_USB);
    // Unplugged at once, the cell is judged afresh.
    HAC_CHECK_EQ_INT(on_cell(&p, 3000.0f, 22u * MINUTE_MS), POWER_MODE_LOW);
    HAC_CHECK_EQ_INT(on_cell(&p, 3000.0f, 31u * MINUTE_MS), POWER_MODE_LOW);
}

static void a_voltage_nobody_knows_changes_nothing(void)
{
    power_policy_t p = fresh(false);
    const measurement_f32_t none = measurement_unavailable();
    HAC_CHECK_EQ_INT(power_policy_supply(&p, POWER_SOURCE_BATTERY, &none, 0u), POWER_MODE_BATTERY);
    (void)on_cell(&p, 3550.0f, 1u);
    HAC_CHECK_EQ_INT(power_policy_supply(&p, POWER_SOURCE_BATTERY, &none, 2u), POWER_MODE_LOW);
}

// --- the pace ---------------------------------------------------------------------------

static void still_air_asks_for_nothing(void)
{
    power_policy_t p = fresh(false);
    check_extra(&p, REGULAR_MS, POWER_EXTRA_NONE, POWER_POLICY_NO_DEADLINE);
    (void)on_cell(&p, 3900.0f, 0u);
    measured(&p, 600.0f, 0u);
    measured(&p, 700.0f, REGULAR_MS);  // by exactly the delta: still
    check_extra(&p, 2u * REGULAR_MS, POWER_EXTRA_NONE, POWER_POLICY_NO_DEADLINE);
}

static void co2_that_moves_is_followed_until_two_readings_hold_still(void)
{
    power_policy_t p = fresh(false);
    (void)on_cell(&p, 3900.0f, 0u);
    measured(&p, 600.0f, 0u);
    measured(&p, 701.0f, 1000u);
    check_extra(&p, REGULAR_MS, POWER_EXTRA_MEASUREMENT, 61000u);
    measured(&p, 790.0f, 61000u);  // the first still one: a single shot's scatter
    check_extra(&p, REGULAR_MS, POWER_EXTRA_MEASUREMENT, 121000u);
    measured(&p, 900.0f, 121000u);  // on again, and the count starts over
    measured(&p, 905.0f, 181000u);
    check_extra(&p, 2u * REGULAR_MS, POWER_EXTRA_MEASUREMENT, 241000u);
    measured(&p, 830.0f, 241000u);
    check_extra(&p, 2u * REGULAR_MS, POWER_EXTRA_NONE, POWER_POLICY_NO_DEADLINE);
}

static void a_reading_that_failed_is_not_followed(void)
{
    power_policy_t p = fresh(false);
    (void)on_cell(&p, 3900.0f, 0u);
    measured(&p, 600.0f, 0u);
    air_sample_t failed = air(0.0f, 0.0f, 0.0f);
    failed.co2_ppm = measurement_status(VAL_WARMUP, 1000u, 1u);
    power_policy_measured(&p, &failed, 1000u);
    check_extra(&p, REGULAR_MS, POWER_EXTRA_NONE, POWER_POLICY_NO_DEADLINE);
}

// An extra one is dropped rather than taken just before the regular one.
static void nothing_comes_just_before_the_regular_measurement(void)
{
    power_policy_t p = fresh(false);
    (void)on_cell(&p, 3900.0f, 0u);
    measured(&p, 600.0f, 0u);
    measured(&p, 800.0f, 0u);
    check_extra(&p, 90000u, POWER_EXTRA_MEASUREMENT, 60000u);
    check_extra(&p, 89999u, POWER_EXTRA_NONE, POWER_POLICY_NO_DEADLINE);
}

static void the_pace_is_a_batterys(void)
{
    power_policy_t p = fresh(true);
    (void)on_cell(&p, 3900.0f, 0u);
    measured(&p, 600.0f, 0u);
    measured(&p, 800.0f, 0u);
    (void)on_cell(&p, 3550.0f, 1u);
    check_extra(&p, REGULAR_MS, POWER_EXTRA_MEASUREMENT, 60000u);  // on a low one too
    const measurement_f32_t mv = measurement_ok(4220.0f, 0u, 3u);
    (void)power_policy_supply(&p, POWER_SOURCE_USB, &mv, 2u);
    check_extra(&p, REGULAR_MS, POWER_EXTRA_NONE, POWER_POLICY_NO_DEADLINE);
    (void)on_cell(&p, 3000.0f, 3u);
    HAC_CHECK_EQ_INT(on_cell(&p, 3000.0f, 3u + 10u * MINUTE_MS), POWER_MODE_CRITICAL);
    check_extra(&p, UINT64_MAX, POWER_EXTRA_NONE, POWER_POLICY_NO_DEADLINE);
}

// --- the looks --------------------------------------------------------------------------

static void two_looks_between_two_measurements(void)
{
    power_policy_t p = fresh(true);
    (void)on_cell(&p, 3900.0f, 0u);
    measured(&p, 600.0f, 0u);
    check_extra(&p, REGULAR_MS, POWER_EXTRA_LOOK, 100000u);
    const air_sample_t same = air(0.0f, 21.0f, 45.0f);
    HAC_CHECK(!power_policy_looked(&p, &same, 100000u));
    check_extra(&p, REGULAR_MS, POWER_EXTRA_LOOK, 200000u);
    HAC_CHECK(!power_policy_looked(&p, &same, 200000u));
    check_extra(&p, REGULAR_MS, POWER_EXTRA_NONE, POWER_POLICY_NO_DEADLINE);
}

static void a_look_compares_with_the_last_measurement(void)
{
    power_policy_t p = fresh(true);
    (void)on_cell(&p, 3900.0f, 0u);
    const air_sample_t was = air(600.0f, 0.0f, 45.0f);  // 0 C: where 0.1 more is exactly 0.1f
    power_policy_measured(&p, &was, 0u);
    air_sample_t seen = air(0.0f, 0.1f, 45.5f);
    HAC_CHECK(!power_policy_looked(&p, &seen, 1u));
    seen = air(0.0f, 0.11f, 45.0f);
    HAC_CHECK(power_policy_looked(&p, &seen, 2u));
    seen = air(0.0f, 0.0f, 44.4f);
    HAC_CHECK(power_policy_looked(&p, &seen, 3u));
    // One that saw nothing found nothing.
    memset(&seen, 0, sizeof(seen));
    HAC_CHECK(!power_policy_looked(&p, &seen, 4u));
}

static void no_looks_without_the_setting_the_charge_or_the_warmth(void)
{
    power_policy_t p = fresh(false);
    (void)on_cell(&p, 3900.0f, 0u);
    measured(&p, 600.0f, 0u);
    check_extra(&p, REGULAR_MS, POWER_EXTRA_NONE, POWER_POLICY_NO_DEADLINE);

    p = fresh(true);
    (void)on_cell(&p, 3550.0f, 0u);
    measured(&p, 600.0f, 0u);
    check_extra(&p, REGULAR_MS, POWER_EXTRA_NONE, POWER_POLICY_NO_DEADLINE);

    p = fresh(true);
    (void)on_cell(&p, 3900.0f, 0u);
    air_sample_t warming = air(600.0f, 20.0f, 45.0f);
    warming.temperature_c = measurement_status(VAL_WARMUP, 0u, 1u);
    power_policy_measured(&p, &warming, 0u);
    check_extra(&p, REGULAR_MS, POWER_EXTRA_NONE, POWER_POLICY_NO_DEADLINE);
}

static void every_mode_has_a_name(void)
{
    HAC_CHECK_EQ_INT(strcmp(power_mode_name(POWER_MODE_USB), "usb"), 0);
    HAC_CHECK_EQ_INT(strcmp(power_mode_name(POWER_MODE_BATTERY), "battery"), 0);
    HAC_CHECK_EQ_INT(strcmp(power_mode_name(POWER_MODE_LOW), "low"), 0);
    HAC_CHECK_EQ_INT(strcmp(power_mode_name(POWER_MODE_CRITICAL), "critical"), 0);
}

int main(void)
{
    HAC_RUN(only_a_battery_is_a_battery);
    HAC_RUN(a_low_cell_is_low_until_it_is_clearly_not);
    HAC_RUN(an_empty_cell_must_read_so_for_ten_minutes);
    HAC_RUN(only_usb_ends_an_empty_cell);
    HAC_RUN(a_voltage_nobody_knows_changes_nothing);
    HAC_RUN(still_air_asks_for_nothing);
    HAC_RUN(co2_that_moves_is_followed_until_two_readings_hold_still);
    HAC_RUN(a_reading_that_failed_is_not_followed);
    HAC_RUN(nothing_comes_just_before_the_regular_measurement);
    HAC_RUN(the_pace_is_a_batterys);
    HAC_RUN(two_looks_between_two_measurements);
    HAC_RUN(a_look_compares_with_the_last_measurement);
    HAC_RUN(no_looks_without_the_setting_the_charge_or_the_warmth);
    HAC_RUN(every_mode_has_a_name);
    return hac_test_summary();
}
