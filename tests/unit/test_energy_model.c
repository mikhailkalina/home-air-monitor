// SPDX-License-Identifier: Apache-2.0
//
// platform/host/energy_model.c: each thing done is charged once, a wake comes to what the
// battery firmware's own did on the board, and a day of each term of
// docs/phase-5-plan.md's table to what it comes to there.

#include "energy_model.h"

#include <string.h>

#include "hac_test.h"

#define DAY_MS 86400000u

static float charge_of(const energy_use_t *use)
{
    return (float)(energy_model_average_ma(use) * ((double)use->elapsed_ms / 1000.0));
}

static void each_thing_is_charged_for(void)
{
    energy_use_t use = {.elapsed_ms = 1000000u};
    HAC_CHECK_EQ_F32(charge_of(&use), 420.0f, 0.01f);
    use.wakes = 1u;
    HAC_CHECK_EQ_F32(charge_of(&use), 437.2f, 0.01f);
    use.co2_measurements = 1u;
    HAC_CHECK_EQ_F32(charge_of(&use), 525.2f, 0.01f);
    use.air_measurements = 1u;
    HAC_CHECK_EQ_F32(charge_of(&use), 569.2f, 0.01f);
    use.looks = 1u;
    HAC_CHECK_EQ_F32(charge_of(&use), 571.6f, 0.01f);
    use.reports = 1u;
    HAC_CHECK_EQ_F32(charge_of(&use), 1046.6f, 0.01f);
    use.failed_radio_ms = 2000u;
    HAC_CHECK_EQ_F32(charge_of(&use), 1246.6f, 0.01f);
    use.partial_refreshes = 1u;
    HAC_CHECK_EQ_F32(charge_of(&use), 1368.6f, 0.01f);
    use.full_refreshes = 1u;
    HAC_CHECK_EQ_F32(charge_of(&use), 1621.6f, 0.01f);
    use.card_writes = 1u;
    HAC_CHECK_EQ_F32(charge_of(&use), 1632.6f, 0.01f);
}

// What one wake costs, and nothing of the sleep around it.
static float wake_mc(energy_use_t use)
{
    use.wakes = 1u;
    const energy_charge_t c = energy_model_charge(&use);
    return (float)(c.sensors_mc + c.looks_mc + c.reports_mc + c.redraws_mc + c.card_mc +
                   c.wakes_mc);
}

// The table of docs/hardware/board_log.md, "The battery mode on the board", 2026-12-24: the
// recording has whole wakes, the model their parts.
static void a_wake_comes_to_what_the_board_drew(void)
{
    const energy_use_t look = {.looks = 1u};
    HAC_CHECK_EQ_F32(wake_mc(look), 19.6f, 0.5f);
    energy_use_t measured = {.co2_measurements = 1u, .card_writes = 1u};
    HAC_CHECK_EQ_F32(wake_mc(measured), 116.0f, 1.0f);
    measured.air_measurements = 1u;
    HAC_CHECK_EQ_F32(wake_mc(measured), 160.0f, 1.0f);
    const float both = wake_mc(measured);
    energy_use_t more = measured;
    more.partial_refreshes = 1u;
    HAC_CHECK(wake_mc(more) - both >= 114.0f && wake_mc(more) - both <= 130.0f);
    more = measured;
    more.full_refreshes = 1u;
    HAC_CHECK_EQ_F32(wake_mc(more) - both, 253.0f, 1.0f);
    more = measured;
    more.reports = 1u;
    HAC_CHECK(wake_mc(more) - both >= 420.0f && wake_mc(more) - both <= 530.0f);
}

static void no_time_is_no_current_and_no_days(void)
{
    const energy_use_t use = {.wakes = 3u};
    HAC_CHECK_EQ_F32((float)energy_model_average_ma(&use), 0.0f, 0.0f);
    HAC_CHECK_EQ_F32((float)energy_model_days(0.0), 0.0f, 0.0f);
}

// What a day of `use` draws beyond the sleep's floor.
static float over_the_floor_ma(energy_use_t use)
{
    use.elapsed_ms = DAY_MS;
    return (float)(energy_model_average_ma(&use) - ENERGY_ASLEEP_MA);
}

// The table of docs/phase-5-plan.md, "The energy model", a day of each of its terms.
static void the_plans_terms_come_out_as_in_the_plan(void)
{
    const energy_use_t co2 = {.co2_measurements = 288u};
    HAC_CHECK_EQ_F32(over_the_floor_ma(co2), 0.29f, 0.005f);
    const energy_use_t air = {.air_measurements = 288u};
    HAC_CHECK_EQ_F32(over_the_floor_ma(air), 0.15f, 0.005f);
    const energy_use_t hourly = {.reports = 24u};
    HAC_CHECK_EQ_F32(over_the_floor_ma(hourly), 0.13f, 0.005f);
    const energy_use_t for_changes = {.reports = 50u};
    HAC_CHECK_EQ_F32(over_the_floor_ma(for_changes), 0.27f, 0.006f);
    const energy_use_t redraws = {.partial_refreshes = 100u, .full_refreshes = 10u};
    HAC_CHECK_EQ_F32(over_the_floor_ma(redraws), 0.17f, 0.005f);
    const energy_use_t card = {.card_writes = 288u};
    HAC_CHECK_EQ_F32(over_the_floor_ma(card), 0.04f, 0.005f);
    const energy_use_t wakes = {.wakes = 288u};
    HAC_CHECK_EQ_F32(over_the_floor_ma(wakes), 0.06f, 0.005f);
    const energy_use_t looks = {.wakes = 576u, .looks = 576u};
    HAC_CHECK_EQ_F32(over_the_floor_ma(looks), 0.13f, 0.005f);
}

static void days_are_the_cells_charge_over_the_current(void)
{
    HAC_CHECK_EQ_F32((float)energy_model_days(1.5), 57.2f, 0.1f);
}

int main(void)
{
    HAC_RUN(each_thing_is_charged_for);
    HAC_RUN(a_wake_comes_to_what_the_board_drew);
    HAC_RUN(no_time_is_no_current_and_no_days);
    HAC_RUN(the_plans_terms_come_out_as_in_the_plan);
    HAC_RUN(days_are_the_cells_charge_over_the_current);
    return hac_test_summary();
}
