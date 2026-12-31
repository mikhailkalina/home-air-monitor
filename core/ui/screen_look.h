// SPDX-License-Identifier: Apache-2.0
//
// The page "Screen", which a tile of the menu opens (ui/screen_menu.h): how the home screen is to
// look (config/look.h). A picture of it (ui/home_picture.h) for each of its layouts in each of its
// styles, the layouts side by side under their names, the styles one under the other beside their
// letters. A tap on one chooses both at once, with nothing to confirm, and the page stays; its
// header leads back to the menu, and home (ui/menu_parts.h,
// docs/adr/0058-the-menu-and-the-look.md). The units are on the sensors' page
// (ui/screen_sensors.h).

#ifndef HAC_CORE_UI_SCREEN_LOOK_H
#define HAC_CORE_UI_SCREEN_LOOK_H

#include <stdint.h>

#include "config/look.h"
#include "frame/framebuffer.h"
#include "ui/menu_parts.h"

#ifdef __cplusplus
extern "C" {
#endif

// The button with the picture of `layout` in `style`, which answers within its outline alone.
// Public for the tests; nothing else should need it.
rect_t screen_look_place(layout_id_t layout, style_id_t style);

// What a tap at (x, y) asks for: MENU_CHOICE of a layout and a style, what the header does, or
// nothing.
menu_answer_t screen_look_answer(const look_t *look, uint16_t x, uint16_t y);

// Repaints the whole of `fb`, clipping as screen_home_render() does. What `look` has chosen
// is white on black, and the words are its language's.
void screen_look_render(framebuffer_t *fb, const look_t *look);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_SCREEN_LOOK_H
