// SPDX-License-Identifier: Apache-2.0
//
// What adp_clock's time goes on from after a deep sleep, without ESP-IDF, so that the
// host tests it (tests/unit/test_adp_clock_pure.c).

#ifndef HAC_PLATFORM_ESP32_T5S3_ADP_CLOCK_PURE_H
#define HAC_PLATFORM_ESP32_T5S3_ADP_CLOCK_PURE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Written just before a deep sleep, kept through it in RTC memory.
typedef struct {
    uint64_t now_ms;  // now_ms() then; 0: nothing was kept
    uint64_t rtc_us;  // the RTC timer then, which runs through the sleep
} adp_clock_kept_t;

typedef struct {
    uint64_t base_ms;   // now_ms() when this boot's own timer was at 0
    uint64_t slept_ms;  // from `kept` until the boot's timer is at `uptime_us`: the sleep and
                        // the boot after it; 0 at a boot that is no wake
} adp_clock_start_t;

// At a boot whose own timer is at `uptime_us` and the RTC timer at `rtc_us`. With nothing
// kept, or an RTC timer that has gone back -- it did not live through whatever this was --
// from 0.
adp_clock_start_t adp_clock_start(const adp_clock_kept_t *kept, uint64_t rtc_us,
                                  uint64_t uptime_us);

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_ESP32_T5S3_ADP_CLOCK_PURE_H
