// SPDX-License-Identifier: Apache-2.0
//
// The page "Screen", which a line of the menu opens (ui/screen_menu.h): how the home screen is to
// look (config/look.h), its layout and its style; its units are on their sensors' pages
// (ui/screen_sensor.h). Every choice is one tap: it is in force at once, with nothing to confirm,
// and the page stays; its header leads back to the menu, and home (ui/menu_parts.h,
// docs/adr/0058-the-menu-and-the-look.md).
//
// One table of lines and options draws the screen and says what is under a finger, so that
// the two cannot disagree. A finger is wider than a button: each line answers over its whole
// height, each option half way to the next one.
//
// A style is a letter with a picture beside it: the chosen layout in that style, in little, from
// its own table (ui/home_layout.h). The page itself is the same in every style.

#ifndef HAC_CORE_UI_SCREEN_LOOK_H
#define HAC_CORE_UI_SCREEN_LOOK_H

#include <stdint.h>

#include "config/look.h"
#include "frame/framebuffer.h"
#include "ui/menu_parts.h"

#ifdef __cplusplus
extern "C" {
#endif

// What a tap at (x, y) asks for: MENU_HOME, MENU_BACK, MENU_CHOICE, or nothing.
menu_answer_t screen_look_answer(const look_t *look, uint16_t x, uint16_t y);

// Repaints the whole of `fb`, clipping as screen_home_render() does. What `look` has chosen
// is white on black, and the words are its language's.
void screen_look_render(framebuffer_t *fb, const look_t *look);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_SCREEN_LOOK_H
