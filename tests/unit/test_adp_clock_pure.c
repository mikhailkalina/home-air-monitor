// SPDX-License-Identifier: Apache-2.0
//
// The board's clock across a deep sleep, platform/esp32_t5s3/adp_clock_pure.c: compiled
// from where the firmware compiles it.

#include "adp_clock_pure.h"

#include "hac_test.h"

#define DAY_US (24ull * 3600u * 1000u * 1000u)

static void a_boot_that_is_no_wake_starts_from_0(void)
{
    const adp_clock_kept_t nothing = {0};
    const adp_clock_start_t start = adp_clock_start(&nothing, 7u * DAY_US, 250000u);
    HAC_CHECK_EQ_U64(start.base_ms, 0u);
    HAC_CHECK_EQ_U64(start.slept_ms, 0u);
}

// Slept from 10 minutes for 5, and looked 80 ms into the boot, whose own timer had missed
// the bootloader's 200: now_ms() is 15 minutes then, and goes on by the boot's timer.
static void a_wake_goes_on_from_the_sleep(void)
{
    const adp_clock_kept_t kept = {.now_ms = 600000u, .rtc_us = DAY_US};
    const adp_clock_start_t start = adp_clock_start(&kept, DAY_US + 300000000u, 80000u);
    HAC_CHECK_EQ_U64(start.slept_ms, 300000u);
    HAC_CHECK_EQ_U64(start.base_ms, 600000u + 300000u - 80u);
}

// Day after day of sleeps: no wake loses more than the millisecond it is counted in.
static void many_sleeps_do_not_wear_the_time_away(void)
{
    adp_clock_kept_t kept = {.now_ms = 1000u, .rtc_us = 5000000u};
    uint64_t rtc_us = kept.rtc_us;
    const uint64_t wakes = 288u * 7u;
    for (uint64_t i = 0u; i < wakes; ++i) {
        rtc_us += 299000999u;  // the sleep, and the boot until its timer is asked
        const adp_clock_start_t start = adp_clock_start(&kept, rtc_us, 100900u);
        rtc_us += 1000000u;  // awake for a second
        kept.now_ms = start.base_ms + (100900u + 1000000u) / 1000u;
        kept.rtc_us = rtc_us;
    }
    const uint64_t passed_ms = (rtc_us - 5000000u) / 1000u;
    HAC_CHECK(kept.now_ms - 1000u <= passed_ms);
    HAC_CHECK(kept.now_ms - 1000u + wakes >= passed_ms);
}

// The RTC timer lost what it had: it did not live through this, whatever RTC memory says.
static void an_rtc_timer_gone_back_is_no_sleep(void)
{
    const adp_clock_kept_t kept = {.now_ms = 600000u, .rtc_us = DAY_US};
    const adp_clock_start_t start = adp_clock_start(&kept, DAY_US - 1u, 80000u);
    HAC_CHECK_EQ_U64(start.base_ms, 0u);
    HAC_CHECK_EQ_U64(start.slept_ms, 0u);
}

// The boot's timer ahead of the RTC's: never behind the time before the sleep.
static void time_never_goes_back(void)
{
    const adp_clock_kept_t kept = {.now_ms = 600000u, .rtc_us = DAY_US};
    const adp_clock_start_t start = adp_clock_start(&kept, DAY_US + 50000u, 80000u);
    HAC_CHECK_EQ_U64(start.slept_ms, 50u);
    HAC_CHECK_EQ_U64(start.base_ms, 600000u);
}

int main(void)
{
    HAC_RUN(a_boot_that_is_no_wake_starts_from_0);
    HAC_RUN(a_wake_goes_on_from_the_sleep);
    HAC_RUN(many_sleeps_do_not_wear_the_time_away);
    HAC_RUN(an_rtc_timer_gone_back_is_no_sleep);
    HAC_RUN(time_never_goes_back);
    return hac_test_summary();
}
