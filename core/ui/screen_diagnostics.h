// SPDX-License-Identifier: Apache-2.0
//
// The diagnostics screen (docs/adr/0025-touch-input-gt911.md): a line of the
// menu brings it, its header leads back there, and home, and five minutes
// untouched take it away (core/app/screen_controller.h). It draws a
// diag_view_t (core/ui/diagnostics_view.h) under the header of the menu's pages
// (core/ui/menu_parts.h), which alone is in the language that is chosen.
//
//   [home] [< Menu]          Diagnostics
//   ----------------------------------------------------------------------
//   scd4x        running      failures 0             restarts 0
//   bme68x       failing      failures 3             restarts 1
//   touch        running      failures 0             at 0x5D
//   rtc          running      failures 0             drift -20.8 ppm
//   ----------------------------------------------------------------------
//   CO2          ok           -                      from scd4x
//   Temperature  ok           follows scd4x          from bme68x
//   ...                                               (five readings)
//   ----------------------------------------------------------------------
//   Wi-Fi        up           sim-ap  -61 dBm        192.0.2.10
//   MQTT         online       sent 412  refused 0    last 14:07
//   SD card      recording    SDHC 14.4 GB           14.2 GB free
//   Power        battery      74 %  3976 mV          clock from sntp
//
// It is one table: what a line is about, its state, more of that, and the last column, each at one
// x from the first line to the last. What a line is about is in Roboto 30/520 and what is said of
// it in 30/440. The columns are as wide as the widest thing that each can say -- "bme68x_bsec",
// "Temperature", "restarting", "failures 999+", "waits for scd4x", "from bme68x_bsec",
// "255.255.255.255", "last 28/12 23:58", "drift -99.9 ppm" -- measured off the font. Two texts run
// over theirs, and only where nothing else is: "sent 999k+  refused 999+" moves the last message's
// time to the right, and the simulator's "clock from --wall-time" begins further left. A source's
// name, alone or in "waits for ..." and "follows ...", and the network's name are shortened to
// their columns. tests/unit/test_screen_diagnostics_layout.c holds the worst cases to that by
// pixels. Trouble -- a failing source, an error, an uncalibrated number, a device missing or an RTC
// with no time, the link not up, no session, a refusal, a card that nothing is recorded to, a clock
// not set, a gauge in error -- is black; what is well is grey, so the eye goes to what is wrong.
//
// The sources' section has room for SCREEN_DIAG_SOURCE_LINES lines: the
// sensor sources first, then the devices beside them -- the touch controller,
// the RTC -- while room remains: with the board's two sources, both
// (docs/adr/0041-touch-rtc-and-battery-on-the-diagnostics-screen.md). The clock is the time that
// the device goes by and not the RTC's: while that has "no time" the network sets it all the same.
// It has no line of its own but the end of the power's.
//
// Under the header there is room for these thirteen lines and no more: four of
// sources and devices, five readings, the network's two
// (docs/adr/0031-the-network-on-the-screen.md), the card's and the power's. The held link
// is not among them, for the MQTT line says the same, live (docs/adr/0038).

#ifndef HAC_CORE_UI_SCREEN_DIAGNOSTICS_H
#define HAC_CORE_UI_SCREEN_DIAGNOSTICS_H

#include "frame/framebuffer.h"
#include "ui/diagnostics_view.h"
#include "ui/language.h"
#include "ui/menu_parts.h"
#include "ui/view_model.h"

#ifdef __cplusplus
extern "C" {
#endif

// The layout's fixed points, for the 960x540 panel; public for the layout
// test. Rules are SCREEN_DIAG_RULE_PX thick.
#define SCREEN_DIAG_MARGIN MENU_MARGIN
#define SCREEN_DIAG_RULE_PX 3

// A line's letters and digits take 23 rows above its baseline and 6 below; SCREEN_DIAG_PITCH
// apart the lines keep 5 px clear, 2 where a network's name has brackets or a "$". A rule keeps 3
// px clear of the text above and below it.
#define SCREEN_DIAG_PITCH 34

#define SCREEN_DIAG_SLOTS_BASELINE 100  // the first source's line
#define SCREEN_DIAG_SLOTS_RULE_Y 213
// The sources' and the devices' lines together (above).
#define SCREEN_DIAG_SOURCE_LINES DIAG_MAX_SLOTS

#define SCREEN_DIAG_FIELDS_BASELINE 243  // the first reading's line; VM_FIELD_COUNT of them
#define SCREEN_DIAG_FIELDS_RULE_Y 390

#define SCREEN_DIAG_WIFI_BASELINE 420
#define SCREEN_DIAG_MQTT_BASELINE (SCREEN_DIAG_WIFI_BASELINE + SCREEN_DIAG_PITCH)
#define SCREEN_DIAG_CARD_BASELINE (SCREEN_DIAG_MQTT_BASELINE + SCREEN_DIAG_PITCH)
#define SCREEN_DIAG_POWER_BASELINE (SCREEN_DIAG_CARD_BASELINE + SCREEN_DIAG_PITCH)

// The columns, one table for every line of the screen, as x of each text's left end.
#define SCREEN_DIAG_NAME_X SCREEN_DIAG_MARGIN
#define SCREEN_DIAG_STATE_X 220
// The failures, how a reading goes on, the network's name and signal, the messages sent and
// refused, the card's type and size, the battery.
#define SCREEN_DIAG_DETAIL_X 360
// The restarts, a device's detail, a reading's source, the address, the last message, what is
// free of the card, the clock.
#define SCREEN_DIAG_LAST_X 686

// What a column's text keeps clear of the next column, and of another text in its own.
#define SCREEN_DIAG_COLUMN_GAP 14

// What a tap at (x, y) asks for: MENU_HOME, MENU_BACK, or nothing, for only the header leads
// anywhere.
menu_answer_t screen_diagnostics_answer(const language_t *language, uint16_t x, uint16_t y);

// Repaints the whole of `fb`, its header in `language`. Laid out for 960x540; every primitive
// clips, so a smaller buffer renders a cropped screen rather than corrupting memory.
void screen_diagnostics_render(framebuffer_t *fb, const diag_view_t *v, const language_t *language);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_SCREEN_DIAGNOSTICS_H
