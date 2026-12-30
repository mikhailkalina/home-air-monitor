// SPDX-License-Identifier: Apache-2.0
//
// Days on a battery, every wait of the core's loop that may be a deep sleep being
// one (docs/adr/0051-what-survives-a-deep-sleep.md): the RAM is wiped, the clock
// jumps, and everything is set up again as a boot does it (tests/support/battery_rig.h).
//
// What they are held to is the same day of a device that waits those sleeps out awake,
// its RAM kept: the same readings and the same redraws at the same moments, the same
// picture after each, the same over MQTT and the same history in the flash. Whatever a module
// forgets to keep shows here as a difference.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "battery_rig.h"
#include "domain/measurement.h"
#include "hac_test.h"

#define HOUR_MS 3600000u
#define DAY_HOURS 24u
#define INTERVALS_AN_HOUR 12u

// A cell run down in the day, so that the gauge has something to follow.
#define FULL_CELL_MV 4150u
#define CELL_MV_PER_HOUR 20u

typedef struct {
    uint32_t hours;
    uint32_t stuck_from_hour;  // the bus, so that no sensor answers
    uint32_t stuck_to_hour;
    battery_rig_room_fn room;  // NULL: the scenario's meetings
} plan_t;

static battery_rig_day_t g_awake;
static battery_rig_day_t g_asleep;

static void run(battery_rig_day_t *day, const plan_t *plan, bool keeps_its_ram)
{
    const battery_rig_config_t cfg = {
        .room = plan->room,
        .reports = true,
        .keeps_its_ram = keeps_its_ram,
    };
    battery_rig_begin(&cfg, day);
    for (uint32_t hour = 0u; hour < plan->hours; ++hour) {
        battery_rig_set_supply(POWER_SOURCE_BATTERY,
                               (uint16_t)(FULL_CELL_MV - hour * CELL_MV_PER_HOUR));
        battery_rig_hold_bus(hour >= plan->stuck_from_hour && hour < plan->stuck_to_hour);
        battery_rig_run_until((uint64_t)(hour + 1u) * HOUR_MS);
    }
    battery_rig_end();
}

// --- the comparison -----------------------------------------------------------------

static bool same_measurement(const measurement_f32_t *a, const measurement_f32_t *b)
{
    return a->status == b->status && a->ts_ms == b->ts_ms && a->source_id == b->source_id &&
           a->accuracy == b->accuracy && memcmp(&a->value, &b->value, sizeof(a->value)) == 0;
}

static bool same_reading(const air_reading_t *a, const air_reading_t *b)
{
    bool same = a->power_source == b->power_source && a->link == b->link &&
                a->wall_time_ms == b->wall_time_ms &&
                same_measurement(&a->battery_percent, &b->battery_percent) &&
                same_measurement(&a->battery_mv, &b->battery_mv);
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        same = same && same_measurement(&a->air.by_quantity[q], &b->air.by_quantity[q]);
    }
    return same;
}

static void check_the_readings_are_the_same(const battery_rig_day_t *a, const battery_rig_day_t *b)
{
    HAC_CHECK_EQ_U64(a->reading_count, b->reading_count);
    for (size_t i = 0u; i < a->reading_count && i < b->reading_count; ++i) {
        const bool same = a->readings[i].at_ms == b->readings[i].at_ms &&
                          same_reading(&a->readings[i].reading, &b->readings[i].reading);
        HAC_CHECK(same);
        if (!same) {
            printf("  the readings part at the %zu-th, %llu ms and %llu ms\n", i,
                   (unsigned long long)a->readings[i].at_ms,
                   (unsigned long long)b->readings[i].at_ms);
            break;  // one tells enough
        }
    }
}

static void check_the_days_are_the_same(const battery_rig_day_t *a, const battery_rig_day_t *b)
{
    check_the_readings_are_the_same(a, b);
    HAC_CHECK_EQ_U64(a->redraw_count, b->redraw_count);
    for (size_t i = 0u; i < a->redraw_count && i < b->redraw_count; ++i) {
        HAC_CHECK_EQ_U64(a->redraws[i].at_ms, b->redraws[i].at_ms);
        HAC_CHECK_EQ_INT(a->redraws[i].action, b->redraws[i].action);
        HAC_CHECK_EQ_INT(a->redraws[i].result, b->redraws[i].result);
        HAC_CHECK_EQ_U64(a->redraws[i].glass, b->redraws[i].glass);
    }
    HAC_CHECK_EQ_INT(a->failures, b->failures);
    HAC_CHECK_EQ_INT(a->states, b->states);
    HAC_CHECK_EQ_INT(a->discovery, b->discovery);
    HAC_CHECK_EQ_INT(a->looks_that_found, b->looks_that_found);
    HAC_CHECK_EQ_INT(a->extra_measurements, b->extra_measurements);
    HAC_CHECK_EQ_INT(a->records, b->records);
    HAC_CHECK_EQ_U64(a->history, b->history);
    HAC_CHECK_EQ_U64(a->asleep_ms, b->asleep_ms);
    HAC_CHECK(memcmp(&a->meter.use, &b->meter.use, sizeof(a->meter.use)) == 0);
}

static void sleep_and_compare(const char *what, const plan_t *plan)
{
    run(&g_awake, plan, true);
    run(&g_asleep, plan, false);
    const energy_use_t *use = &g_asleep.meter.use;
    printf("  %s: %u sleeps, asleep %.1f %% of the time; %u + %u measurements, %u looks, %u "
           "failures, %zu redraws, %u reports\n",
           what, use->wakes, 100.0 * (double)g_asleep.asleep_ms / (double)use->elapsed_ms,
           use->co2_measurements, use->air_measurements, use->looks, g_asleep.failures,
           g_asleep.redraw_count, use->reports);
    check_the_days_are_the_same(&g_awake, &g_asleep);
}

// --- the days -------------------------------------------------------------------------

// The scenario's meetings every eight minutes: CO2 on the move all day, so the SCD41 is
// measured every minute, and a report follows whenever one may.
static void a_day_asleep_is_a_day_awake(void)
{
    const plan_t plan = {.hours = DAY_HOURS};
    sleep_and_compare("a day of meetings", &plan);
    HAC_CHECK(g_asleep.meter.use.wakes > DAY_HOURS * INTERVALS_AN_HOUR);
    HAC_CHECK(g_asleep.asleep_ms > (uint64_t)DAY_HOURS * HOUR_MS / 100u * 80u);
    HAC_CHECK_EQ_INT(g_asleep.failures, 0);
    HAC_CHECK(g_asleep.redraw_count > DAY_HOURS);
    HAC_CHECK(g_asleep.meter.use.reports > DAY_HOURS);
    HAC_CHECK_EQ_INT(g_asleep.wills, 0);
    // BSEC's stand-in: once an interval, whatever CO2 does, and never started over.
    HAC_CHECK_EQ_INT(g_asleep.meter.use.air_measurements, DAY_HOURS * INTERVALS_AN_HOUR);
    // The history has each wake that measured, and one a minute at the most.
    HAC_CHECK(g_asleep.records >= DAY_HOURS * INTERVALS_AN_HOUR);
    HAC_CHECK(g_asleep.records <= DAY_HOURS * 60u + 1u);
}

// CO2 still, and a heater on: a tenth of a degree in three minutes, for a look to find.
static battery_rig_air_t a_room_that_warms(uint64_t at_ms)
{
    return (battery_rig_air_t){.co2_ppm = 620.0f,
                               .temperature_c = 16.0f + 2.0f * (float)at_ms / (float)HOUR_MS,
                               .humidity_rh = 45.0f};
}

static void hours_with_looks_are_the_same_too(void)
{
    const plan_t plan = {.hours = 6u, .room = a_room_that_warms};
    sleep_and_compare("six hours with looks", &plan);
    HAC_CHECK(g_asleep.meter.use.looks > plan.hours * INTERVALS_AN_HOUR);
    HAC_CHECK(g_asleep.looks_that_found > plan.hours);
}

// Two hours with nothing answering on the bus: the attempts at a doubling backoff,
// the errors on the screen and the coming back, all across the sleeps between.
static void hours_with_a_stuck_bus_are_the_same_too(void)
{
    const plan_t plan = {.hours = 6u, .stuck_from_hour = 2u, .stuck_to_hour = 4u};
    sleep_and_compare("six hours, two of them with a stuck bus", &plan);
    HAC_CHECK(g_asleep.failures > 0u);
    HAC_CHECK(g_asleep.meter.use.wakes > plan.hours * INTERVALS_AN_HOUR);
    const air_reading_t *last = &g_asleep.readings[g_asleep.reading_count - 1u].reading;
    HAC_CHECK_EQ_INT(last->air.co2_ppm.status, VAL_OK);
    HAC_CHECK_EQ_INT(last->air.temperature_c.status, VAL_OK);
}

int main(void)
{
    HAC_RUN(a_day_asleep_is_a_day_awake);
    HAC_RUN(hours_with_looks_are_the_same_too);
    HAC_RUN(hours_with_a_stuck_bus_are_the_same_too);
    return hac_test_summary();
}
