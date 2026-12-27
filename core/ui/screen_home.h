// SPDX-License-Identifier: Apache-2.0
//
// The MVP home screen of docs/requirements.md 14.4: CO2, temperature,
// humidity, pressure, IAQ, battery and link status -- "online", "no broker",
// "no Wi-Fi" or nothing (docs/adr/0031-the-network-on-the-screen.md) -- the
// local time of the last update, and the sensor error / stale indicators.
//
// It draws a view_model_t where a layout says (ui/home_layout.h) and as a
// theme says (ui/theme.h), and nothing else
// (docs/adr/0056-themes-and-layouts-are-tables.md). Any question of the form
// "what should this say when ..." is answered in core/ui/view_model.c, which
// is why the status logic can be unit tested without rendering a pixel.

#ifndef HAC_CORE_UI_SCREEN_HOME_H
#define HAC_CORE_UI_SCREEN_HOME_H

#include "frame/framebuffer.h"
#include "ui/home_layout.h"
#include "ui/theme.h"
#include "ui/view_model.h"

#ifdef __cplusplus
extern "C" {
#endif

// The fixed points of the bar and the footer, which are every layout's, for
// the 960x540 panel. Public so that a test can check that nothing on the
// screen runs into anything else (tests/unit/test_screen_home_layout.c);
// nothing else should need them. Rules are SCREEN_HOME_RULE_PX thick, enough
// to be seen at arm's length.
#define SCREEN_HOME_MARGIN 20
#define SCREEN_HOME_RULE_PX 3

#define SCREEN_HOME_BAR_RULE_Y 58
#define SCREEN_HOME_FOOT_RULE_Y 458

// A headline's frame for its word: SCREEN_HOME_WORD_W wide, at the right end
// of the widget's place.
#define SCREEN_HOME_WORD_W 270

// The status bar's title, short to leave room for the sign after it: "Battery 100 %"
// beside "no broker" takes the rest of the bar.
#define SCREEN_HOME_TITLE "Home Air"

// The sign that touch works (view_model.h), after the title, its middle that of the bar's
// capitals.
#define SCREEN_HOME_TOUCH_X 220
#define SCREEN_HOME_TOUCH_Y 11

// Repaints the whole of `fb`. Every primitive clips, so a buffer smaller than
// the 960x540 a layout is made for renders a cropped screen rather than
// corrupting memory.
void screen_home_render(framebuffer_t *fb, const view_model_t *vm, const home_layout_t *layout,
                        const theme_t *theme);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_SCREEN_HOME_H
