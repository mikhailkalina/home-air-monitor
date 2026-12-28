// SPDX-License-Identifier: Apache-2.0
//
// The home screen of docs/requirements.md 14.4: CO2, temperature, humidity, pressure and
// IAQ, each with its state, under a bar with the way to the menu, the local time of the last
// update, what the device is to a PC, whether touch works, the way to Home Assistant and the
// battery. The bar is the same in every style and layout, and its states are icons, each in its
// own place (docs/adr/0057-the-home-screen-in-icons.md).
//
// It draws a view_model_t as the table of the chosen style and layout says
// (ui/home_layout.h), and nothing else (docs/adr/0060-styles-and-layouts.md). Any question of
// the form "what should this say when ..." is answered in core/ui/view_model.c, which
// is why the status logic can be unit tested without rendering a pixel.

#ifndef HAC_CORE_UI_SCREEN_HOME_H
#define HAC_CORE_UI_SCREEN_HOME_H

#include <stdbool.h>
#include <stdint.h>

#include "config/look.h"
#include "frame/framebuffer.h"
#include "ui/view_model.h"

#ifdef __cplusplus
extern "C" {
#endif

// The fixed points of the bar, for the 960x540 panel. Public so that a test can check that
// nothing on the screen runs into anything else (tests/unit/test_screen_home_layout.c);
// nothing else should need them.
#define SCREEN_HOME_MARGIN 32
#define SCREEN_HOME_BAR_H 72       // what ends it comes next: the line, or the cards' ground
#define SCREEN_HOME_BAR_MIDDLE 36  // of every icon; the texts' digits stand about it
#define SCREEN_HOME_RULE_PX 2

#define SCREEN_HOME_TITLE "Home Air"
#define SCREEN_HOME_MENU_X 32
#define SCREEN_HOME_TITLE_X 86
// The arrow before the time, and the time: room after them for the longest one.
#define SCREEN_HOME_UPDATED_X 276
#define SCREEN_HOME_TIME_X 326
#define SCREEN_HOME_USB_X 557
#define SCREEN_HOME_TOUCH_X 637
#define SCREEN_HOME_BROKER_X 695
#define SCREEN_HOME_WIFI_X 775
#define SCREEN_HOME_BATTERY_X 853  // to the right margin

// The menu's icon and the title: to the left of here a tap on the bar is meant for them.
#define SCREEN_HOME_TITLE_TARGET_W 266

// Whether a finger at (x, y) is on the title, a tap on which opens the menu
// (ui/screen_menu.h): the title, the icon before it and what is empty around them.
bool screen_home_on_title(uint16_t x, uint16_t y);

// Repaints the whole of `fb` as `look` has chosen. Every primitive clips, so a buffer smaller
// than the 960x540 a layout is made for renders a cropped screen rather than corrupting memory.
void screen_home_render(framebuffer_t *fb, const view_model_t *vm, const look_t *look);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_SCREEN_HOME_H
