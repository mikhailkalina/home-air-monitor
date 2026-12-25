// SPDX-License-Identifier: Apache-2.0

#include "adp_clock_pure.h"

#define US_PER_MS 1000u

adp_clock_start_t adp_clock_start(const adp_clock_kept_t *kept, uint64_t rtc_us, uint64_t uptime_us)
{
    adp_clock_start_t start = {.base_ms = 0u, .slept_ms = 0u};
    if (kept->now_ms == 0u || rtc_us < kept->rtc_us) {
        return start;
    }
    start.slept_ms = (rtc_us - kept->rtc_us) / US_PER_MS;
    const uint64_t uptime_ms = uptime_us / US_PER_MS;
    const uint64_t now_ms = kept->now_ms + start.slept_ms;
    // A boot shorter than its own timer says is the RTC timer's calibration changed
    // meanwhile: the time before the sleep is still not gone back behind.
    start.base_ms = (now_ms > kept->now_ms + uptime_ms) ? now_ms - uptime_ms : kept->now_ms;
    return start;
}
