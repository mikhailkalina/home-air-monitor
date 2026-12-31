// SPDX-License-Identifier: Apache-2.0
//
// A home screen in little, from its own table (ui/home_layout.h): what is under its bar, in one ink
// on paper. In two sizes: on the page of the looks (ui/screen_look.h) large enough for the symbols
// of its two large readings, and on that page's tile in the menu (ui/screen_menu.h) for outlines
// alone (docs/adr/0058-the-menu-and-the-look.md).

#ifndef HAC_CORE_UI_HOME_PICTURE_H
#define HAC_CORE_UI_HOME_PICTURE_H

#include <stdint.h>

#include "frame/framebuffer.h"
#include "ui/home_layout.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HOME_PICTURE_W 186
#define HOME_PICTURE_H 91
#define HOME_PICTURE_SMALL_W 66
#define HOME_PICTURE_SMALL_H 40

// With its upper left corner at (x, y), in greys of ui/ink.h.
void home_picture_draw(framebuffer_t *fb, int32_t x, int32_t y, const home_layout_t *layout,
                       uint8_t ink, uint8_t paper);
void home_picture_draw_small(framebuffer_t *fb, int32_t x, int32_t y, const home_layout_t *layout,
                             uint8_t ink, uint8_t paper);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_HOME_PICTURE_H
