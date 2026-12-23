// SPDX-License-Identifier: Apache-2.0
//
// What the diagnostics screen shows of the board's own devices
// (docs/adr/0041-touch-rtc-and-battery-on-the-diagnostics-screen.md), from what
// the modules that own them say, in the core's words. The core cannot do this:
// no port stands between it and the RTC, and it knows no touch task. Pure, and
// tested on the host from this location (tests/unit/test_screen_facts.c).

#ifndef HAC_APPS_FIRMWARE_ESP32_SCREEN_FACTS_H
#define HAC_APPS_FIRMWARE_ESP32_SCREEN_FACTS_H

#include "adp_input.h"
#include "net_time.h"
#include "ui/diagnostics_view.h"
#include "wall_clock.h"

#ifdef __cplusplus
extern "C" {
#endif

// Where the wall clock came from, short enough for the screen's line; NULL for
// nowhere.
const char *screen_facts_clock_word(wall_clock_source_t source);

// The address only while the controller answers: one that was lost is looked for
// at both (ADR 0025), and the one it left is no longer where it is.
diag_touch_t screen_facts_touch(const adp_input_health_t *h);

// The boot's verdict, then every write's (wall_clock.h). `net_time` gives the
// drift measured at the last answer; NULL without a network.
diag_rtc_t screen_facts_rtc(const wall_clock_rtc_health_t *h, const net_time_status_t *net_time);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_SCREEN_FACTS_H
