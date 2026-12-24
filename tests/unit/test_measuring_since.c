// SPDX-License-Identifier: Apache-2.0
//
// How long the SCD41 has been measuring, across the chip's resets
// (apps/firmware_esp32/main/measuring_since.c). Its RTC memory is an ordinary variable here,
// which nothing resets between two calls: a reset that kept the supply is no call at all.

#include "hac_test.h"
#include "measuring_since.h"

// The first boot of this firmware over a sensor that an earlier one started.
static void with_nothing_noted_it_counts_from_that_boot(void)
{
    HAC_CHECK_EQ_U64(measuring_since_ms(500000u), 0u);
    HAC_CHECK_EQ_U64(measuring_since_ms(800000u), 300000u);  // the next reset
}

static void it_counts_from_the_last_start_and_not_from_the_supply(void)
{
    measuring_since_note(600000u);
    HAC_CHECK_EQ_U64(measuring_since_ms(600000u), 0u);
    HAC_CHECK_EQ_U64(measuring_since_ms(620000u), 20000u);
    measuring_since_note(630000u);  // on a battery in between, or started over
    HAC_CHECK_EQ_U64(measuring_since_ms(640000u), 10000u);
}

static void a_short_cut_of_the_power_ends_it(void)
{
    measuring_since_note(600000u);
    HAC_CHECK_EQ_U64(measuring_since_ms(599999u), 0u);
    HAC_CHECK_EQ_U64(measuring_since_ms(700000u), 100001u);
}

int main(void)
{
    HAC_RUN(with_nothing_noted_it_counts_from_that_boot);
    HAC_RUN(it_counts_from_the_last_start_and_not_from_the_supply);
    HAC_RUN(a_short_cut_of_the_power_ends_it);
    return hac_test_summary();
}
