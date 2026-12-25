// SPDX-License-Identifier: Apache-2.0
//
// platform/host/energy_model.c: each thing done is charged once, and a day of each term
// of docs/phase-5-plan.md's table comes to what it came to there.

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
    HAC_CHECK_EQ_F32(charge_of(&use), 424.7f, 0.01f);
    use.co2_measurements = 1u;
    HAC_CHECK_EQ_F32(charge_of(&use), 517.7f, 0.01f);
    use.air_measurements = 1u;
    HAC_CHECK_EQ_F32(charge_of(&use), 547.7f, 0.01f);
    use.looks = 1u;
    HAC_CHECK_EQ_F32(charge_of(&use), 550.1f, 0.01f);
    use.reports = 1u;
    HAC_CHECK_EQ_F32(charge_of(&use), 875.1f, 0.01f);
    use.failed_radio_ms = 2000u;
    HAC_CHECK_EQ_F32(charge_of(&use), 1075.1f, 0.01f);
    use.partial_refreshes = 1u;
    HAC_CHECK_EQ_F32(charge_of(&use), 1092.1f, 0.01f);
    use.full_refreshes = 1u;
    HAC_CHECK_EQ_F32(charge_of(&use), 1167.1f, 0.01f);
    use.card_writes = 1u;
    HAC_CHECK_EQ_F32(charge_of(&use), 1178.1f, 0.01f);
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
    const energy_use_t measured = {.co2_measurements = 288u};
    HAC_CHECK_EQ_F32(over_the_floor_ma(measured), 0.31f, 0.005f);
    const energy_use_t reports = {.reports = 24u};
    HAC_CHECK_EQ_F32(over_the_floor_ma(reports), 0.09f, 0.005f);
    const energy_use_t card = {.card_writes = 288u};
    HAC_CHECK_EQ_F32(over_the_floor_ma(card), 0.04f, 0.005f);
    const energy_use_t wakes = {.wakes = 288u};
    HAC_CHECK_EQ_F32(over_the_floor_ma(wakes), 0.016f, 0.001f);
    const energy_use_t looks = {.wakes = 576u, .looks = 576u};
    HAC_CHECK_EQ_F32(over_the_floor_ma(looks), 0.047f, 0.001f);
}

static void days_are_the_cells_charge_over_the_current(void)
{
    // 2,060 mAh at 1.5 mA: the "7 to 8 weeks" of the plan's total.
    HAC_CHECK_EQ_F32((float)energy_model_days(1.5), 57.2f, 0.1f);
}

int main(void)
{
    HAC_RUN(each_thing_is_charged_for);
    HAC_RUN(no_time_is_no_current_and_no_days);
    HAC_RUN(the_plans_terms_come_out_as_in_the_plan);
    HAC_RUN(days_are_the_cells_charge_over_the_current);
    return hac_test_summary();
}
