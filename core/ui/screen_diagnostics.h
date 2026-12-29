// SPDX-License-Identifier: Apache-2.0
//
// The diagnostics screen (docs/adr/0025-touch-input-gt911.md): the last line
// of the menu brings it, its title leads back there, and five minutes
// untouched take it away (core/app/screen_controller.h). It draws a
// diag_view_t (core/ui/diagnostics_view.h) under the menu's header
// (core/ui/menu_parts.h), whose title alone is in the language that is chosen.
//
//   <  Diagnostics                              (the home screen's signs)
//   ----------------------------------------------------------------------
//   scd4x        running      failures 0          restarts 0
//   bme68x       failing      failures 3          restarts 1
//   touch        running      failures 0          at 0x5D
//   rtc          running      failures 0          drift -20.8 ppm
//   ----------------------------------------------------------------------
//   CO2          ok     -                from scd4x
//   Temperature  ok     follows scd4x    from bme68x
//   ...                                               (five readings)
//   ----------------------------------------------------------------------
//   Wi-Fi  up      sim-ap        -61 dBm                   192.0.2.10
//   MQTT   online  sent 412      refused 0                 last 14:07
//   Clock  set     from sntp
//   Battery 74 % 3976 mV                                  Recording: on
//
// All text under the header 32px, laid out in fixed columns wide enough for the widest thing
// each can say -- "restarting", "failures 999+", "unreliable",
// "Temperature", "joining", "sent 999k+", "refused 999+", "-127 dBm",
// "255.255.255.255", "last 15.10 23:58", "drift -99.9 ppm" -- measured off
// the font; a source's name, alone or in "waits for ..." and "follows ...",
// and the network's name are shortened to their columns.
// tests/unit/test_screen_diagnostics_layout.c holds the worst cases to that by pixels. Trouble -- a
// failing source, an error, an uncalibrated number, a device missing or an RTC with no time, the
// link not up, no session, a refusal, a clock not set, a recorder that cannot write, a gauge in
// error -- is black; what is well is grey, so the eye goes to what is wrong.
//
// The sources' section has room for SCREEN_DIAG_SOURCE_LINES lines: the
// sensor sources first, then the devices beside them -- the touch controller,
// the RTC -- in the sources' columns, while room remains: with the board's two
// sources, both. The battery has the last line's left half, the recorder its right one
// (docs/adr/0041-touch-rtc-and-battery-on-the-diagnostics-screen.md). The clock's line is of the
// time that the device goes by and not the RTC's: while that has "no time" the network sets it all
// the same.
//
// Under the header there is room for these thirteen lines and no more: four of
// sources and devices, five readings, the network's two
// (docs/adr/0031-the-network-on-the-screen.md), the clock's and the battery's. The held link
// is not among them, for the MQTT line says the same, live (docs/adr/0038): it is a sign in the
// header, as everywhere.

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

// A line of 32px text is 24 px above its baseline and 8 below, with its own row;
// SCREEN_DIAG_PITCH apart they keep 2 px clear, brackets and all. A rule keeps 3 px
// clear of the text above and below it.
#define SCREEN_DIAG_PITCH 34

#define SCREEN_DIAG_SLOTS_BASELINE 100  // the first source's line
#define SCREEN_DIAG_SLOTS_RULE_Y 213
// The sources' and the devices' lines together (above).
#define SCREEN_DIAG_SOURCE_LINES DIAG_MAX_SLOTS

#define SCREEN_DIAG_FIELDS_BASELINE 243  // the first reading's line; VM_FIELD_COUNT of them
#define SCREEN_DIAG_FIELDS_RULE_Y 390

#define SCREEN_DIAG_NET_BASELINE 420  // the Wi-Fi line; the MQTT and the clock's below it
#define SCREEN_DIAG_FOOT_BASELINE 522

// The columns, as x of each text's left end. A device's line uses the same:
// its name, its state, its failures, and its detail where a source's restarts
// are.
#define SCREEN_DIAG_SLOT_NAME_X SCREEN_DIAG_MARGIN
#define SCREEN_DIAG_SLOT_STATE_X 262
#define SCREEN_DIAG_SLOT_FAILURES_X 440
#define SCREEN_DIAG_SLOT_RESTARTS_X 690

#define SCREEN_DIAG_FIELD_LABEL_X SCREEN_DIAG_MARGIN
#define SCREEN_DIAG_FIELD_STATUS_X 250
#define SCREEN_DIAG_FIELD_NOTE_X 360  // the accuracy, or how it goes on
#define SCREEN_DIAG_FIELD_SOURCE_X 620

// The network's lines: the label, the state, the network's name or the
// messages sent, the signal or the refusals; the address or the time of the
// last message right-aligned at the margin.
#define SCREEN_DIAG_NET_LABEL_X SCREEN_DIAG_MARGIN
#define SCREEN_DIAG_NET_STATE_X 130
#define SCREEN_DIAG_NET_DETAIL_X 250
#define SCREEN_DIAG_NET_COUNT_X 452

// What a column's text keeps clear of the next column.
#define SCREEN_DIAG_COLUMN_GAP 14

// What a tap at (x, y) asks for: MENU_BACK, or nothing, for nothing else on it leads anywhere.
menu_answer_t screen_diagnostics_answer(const language_t *language, uint16_t x, uint16_t y);

// Repaints the whole of `fb`, its title in `language`, `signs` beside it. Laid out for 960x540;
// every primitive clips, so a smaller buffer renders a cropped screen rather than
// corrupting memory.
void screen_diagnostics_render(framebuffer_t *fb, const diag_view_t *v, const language_t *language,
                               const vm_signs_t *signs);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_SCREEN_DIAGNOSTICS_H
