// SPDX-License-Identifier: Apache-2.0
//
// core/app/power_status.c over the simulator's power port: the source into the
// reading at every step, a reading of the cell only when the gauge is due,
// a refused one a failed burst, and the gauge's numbers into the reading
// (docs/adr/0043-usb-sensed-and-the-rail-down-when-idle.md).

#include "app/power_status.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "adp_power_sim.h"
#include "hac_test.h"

#define INTERVAL BATTERY_GAUGE_DEFAULT_SAMPLE_INTERVAL_MS
#define SOURCE_ID 3u

// The gauge test's round table.
static const battery_curve_point_t k_curve[] = {
    {3300u, 0u},
    {3700u, 20u},
    {3800u, 50u},
    {4200u, 100u},
};

static battery_gauge_config_t config(void)
{
    battery_gauge_config_t cfg = battery_gauge_config_default();
    cfg.curve = k_curve;
    cfg.curve_points = sizeof(k_curve) / sizeof(k_curve[0]);
    cfg.lowest_cell_mv = 2500u;
    cfg.highest_cell_mv = 4400u;
    cfg.source_id = SOURCE_ID;
    return cfg;
}

static adp_power_sim_t g_sim;
static power_status_t g_ps;

static void fresh(power_source_t source, uint16_t mv)
{
    adp_power_sim_init(&g_sim, source, mv);
    const battery_gauge_config_t cfg = config();
    power_status_init(&g_ps, adp_power_sim_port(&g_sim), &cfg);
}

static void the_source_reaches_the_reading_at_every_step(void)
{
    fresh(POWER_SOURCE_USB, 4220u);
    air_reading_t r;
    memset(&r, 0, sizeof(r));
    power_status_step(&g_ps, 0u, &r);
    HAC_CHECK_EQ_INT((int)r.power_source, (int)POWER_SOURCE_USB);
    adp_power_sim_set(&g_sim, POWER_SOURCE_BATTERY, 3800u);
    power_status_step(&g_ps, 1u, &r);  // not due: the source changes all the same
    HAC_CHECK_EQ_INT((int)r.power_source, (int)POWER_SOURCE_BATTERY);
}

static void the_cell_is_read_only_when_the_gauge_is_due(void)
{
    fresh(POWER_SOURCE_BATTERY, 3800u);
    air_reading_t r;
    memset(&r, 0, sizeof(r));
    power_status_step(&g_ps, 0u, &r);
    HAC_CHECK_EQ_INT((int)g_sim.reads, 1);
    HAC_CHECK_EQ_INT((int)g_ps.last_status, (int)HAL_OK);
    HAC_CHECK_EQ_INT(g_ps.last_mv, 3800);
    power_status_step(&g_ps, INTERVAL - 1u, &r);
    HAC_CHECK_EQ_INT((int)g_sim.reads, 1);
    power_status_step(&g_ps, INTERVAL, &r);
    HAC_CHECK_EQ_INT((int)g_sim.reads, 2);
    HAC_CHECK_EQ_INT((int)r.battery_percent.status, (int)VAL_OK);
    HAC_CHECK(r.battery_percent.value > 49.0f && r.battery_percent.value < 51.0f);
    HAC_CHECK_EQ_INT((int)r.battery_percent.source_id, (int)SOURCE_ID);
    HAC_CHECK(r.battery_mv.value > 3799.0f && r.battery_mv.value < 3801.0f);
}

static void a_refused_reading_is_a_failed_burst(void)
{
    fresh(POWER_SOURCE_BATTERY, 3800u);
    air_reading_t r;
    memset(&r, 0, sizeof(r));
    power_status_step(&g_ps, 0u, &r);  // one good burst
    adp_power_sim_refuse(&g_sim, true);
    uint64_t t = 0u;
    for (unsigned i = 0u; i < 3u; ++i) {
        t += INTERVAL;
        power_status_step(&g_ps, t, &r);
        HAC_CHECK_EQ_INT((int)g_ps.last_status, (int)HAL_ERR_BUSY);
        HAC_CHECK_EQ_INT(g_ps.last_mv, 3800);  // the last good one's
    }
    HAC_CHECK_EQ_INT((int)r.battery_percent.status, (int)VAL_OK);  // the gauge keeps its number
    // Silence past the gauge's limit: an error, as without a port.
    power_status_step(&g_ps, t + BATTERY_GAUGE_DEFAULT_MAX_SILENCE_MS + INTERVAL, &r);
    HAC_CHECK_EQ_INT((int)r.battery_percent.status, (int)VAL_ERROR);
}

// A minute on USB fills the median with the charger's float; an unplug must
// not show it. The gauge starts over at the change and reads the cell at once,
// though the old cadence was not due, and the median holds only that burst.
// Plugged back, the same the other way.
static void a_change_of_source_starts_the_gauge_over(void)
{
    fresh(POWER_SOURCE_USB, 4220u);
    air_reading_t r;
    memset(&r, 0, sizeof(r));
    uint64_t t = 0u;
    for (unsigned i = 0u; i < BATTERY_GAUGE_WINDOW; ++i, t += INTERVAL) {
        power_status_step(&g_ps, t, &r);
    }
    HAC_CHECK(r.battery_percent.value > 99.0f);
    const unsigned reads = g_sim.reads;

    adp_power_sim_set(&g_sim, POWER_SOURCE_BATTERY, 3800u);
    power_status_step(&g_ps, t - INTERVAL + 1u, &r);  // not due by the old cadence
    HAC_CHECK_EQ_INT((int)g_sim.reads, (int)reads + 1);
    HAC_CHECK_EQ_INT((int)r.battery_percent.status, (int)VAL_OK);
    HAC_CHECK(r.battery_percent.value > 49.0f && r.battery_percent.value < 51.0f);
    HAC_CHECK(r.battery_mv.value > 3799.0f && r.battery_mv.value < 3801.0f);

    adp_power_sim_set(&g_sim, POWER_SOURCE_USB, 4220u);
    power_status_step(&g_ps, t - INTERVAL + 2u, &r);
    HAC_CHECK_EQ_INT((int)g_sim.reads, (int)reads + 2);
    HAC_CHECK(r.battery_mv.value > 4219.0f && r.battery_mv.value < 4221.0f);

    // The same source again: nothing starts over, nothing is read.
    power_status_step(&g_ps, t - INTERVAL + 3u, &r);
    HAC_CHECK_EQ_INT((int)g_sim.reads, (int)reads + 2);
}

// A cold boot in the middle of the window: the gauge just set up goes on with it. A
// cable plugged in during the sleep is a change of supply like any other.
static void it_goes_on_after_a_deep_sleep(void)
{
    fresh(POWER_SOURCE_BATTERY, 3800u);
    air_reading_t r;
    memset(&r, 0, sizeof(r));
    for (uint64_t t = 0u; t < 3u * INTERVAL; t += INTERVAL) {
        power_status_step(&g_ps, t, &r);
    }
    power_status_kept_t kept;
    power_status_keep(&g_ps, &kept);

    fresh(POWER_SOURCE_BATTERY, 3800u);
    power_status_resume(&g_ps, &kept);
    memset(&r, 0, sizeof(r));
    power_status_step(&g_ps, 3u * INTERVAL - 1u, &r);
    HAC_CHECK_EQ_INT((int)g_sim.reads, 0);  // not due yet
    HAC_CHECK_EQ_INT((int)r.battery_percent.status, (int)VAL_OK);
    HAC_CHECK(r.battery_percent.value > 49.0f && r.battery_percent.value < 51.0f);

    fresh(POWER_SOURCE_USB, 4220u);
    power_status_resume(&g_ps, &kept);
    power_status_step(&g_ps, 3u * INTERVAL - 1u, &r);
    HAC_CHECK_EQ_INT((int)g_sim.reads, 1);
    HAC_CHECK(r.battery_mv.value > 4219.0f && r.battery_mv.value < 4221.0f);
}

int main(void)
{
    HAC_RUN(the_source_reaches_the_reading_at_every_step);
    HAC_RUN(the_cell_is_read_only_when_the_gauge_is_due);
    HAC_RUN(a_refused_reading_is_a_failed_burst);
    HAC_RUN(a_change_of_source_starts_the_gauge_over);
    HAC_RUN(it_goes_on_after_a_deep_sleep);
    return hac_test_summary();
}
