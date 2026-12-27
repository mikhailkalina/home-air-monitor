// SPDX-License-Identifier: Apache-2.0
//
// The home screen of docs/requirements.md 14.4: CO2, temperature, humidity, pressure and
// IAQ, each with its state, under a bar with the local time of the last update, what the
// device is to a PC, whether touch works, the way to Home Assistant and the battery. The bar's
// states are icons, each in its own place (docs/adr/0057-the-home-screen-in-icons.md).
//
// It draws a view_model_t where a layout says (ui/home_layout.h) and as a
// theme says (ui/theme.h), and nothing else
// (docs/adr/0056-themes-and-layouts-are-tables.md). Any question of the form
// "what should this say when ..." is answered in core/ui/view_model.c, which
// is why the status logic can be unit tested without rendering a pixel.

#ifndef HAC_CORE_UI_SCREEN_HOME_H
#define HAC_CORE_UI_SCREEN_HOME_H

#include <stdbool.h>
#include <stdint.h>

#include "frame/framebuffer.h"
#include "ui/home_layout.h"
#include "ui/theme.h"
#include "ui/view_model.h"

#ifdef __cplusplus
extern "C" {
#endif

// The fixed points of the bar, which is every layout's, for the 960x540
// panel. Public so that a test can check that nothing on the
// screen runs into anything else (tests/unit/test_screen_home_layout.c);
// nothing else should need them. Rules are SCREEN_HOME_RULE_PX thick, enough
// to be seen at arm's length.
#define SCREEN_HOME_MARGIN 20
#define SCREEN_HOME_RULE_PX 3
#define SCREEN_HOME_BAR_RULE_Y 58
#define SCREEN_HOME_BOTTOM 522  // nothing is drawn from here down

#define SCREEN_HOME_TITLE "Home Air"
// The arrow before the time, and the time: room for the title before them, and after them
// for the longest time beside five icons.
#define SCREEN_HOME_UPDATED_X 236
#define SCREEN_HOME_TIME_X 276
// Between two of the icons, which stand from the right margin: the battery, Wi-Fi, the
// broker, touch, USB.
#define SCREEN_HOME_ICON_GAP 22

// A headline's frame for its word: SCREEN_HOME_WORD_W wide, at the right end
// of the widget's place. The widest word of the languages to come is 222px
// (docs/phase-6-ui.md).
#define SCREEN_HOME_WORD_W 258

// Whether a finger at (x, y) is on the title, a tap on which opens the menu
// (ui/screen_menu.h): the title and what is empty around it.
bool screen_home_on_title(uint16_t x, uint16_t y);

// Repaints the whole of `fb`. Every primitive clips, so a buffer smaller than
// the 960x540 a layout is made for renders a cropped screen rather than
// corrupting memory.
void screen_home_render(framebuffer_t *fb, const view_model_t *vm, const home_layout_t *layout,
                        const theme_t *theme);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_SCREEN_HOME_H
