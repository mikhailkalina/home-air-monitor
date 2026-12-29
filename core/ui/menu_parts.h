// SPDX-License-Identifier: Apache-2.0
//
// What the menu (ui/screen_menu.h) and the pages that it opens (ui/screen_languages.h,
// ui/screen_diagnostics.h) have in common: the header, which says where one is and leads one
// level back, all over it (docs/adr/0058-the-menu-and-the-look.md); and the menu's and its
// languages', lines of one height, a button that turns over when it is chosen, and what a tap may
// ask for.

#ifndef HAC_CORE_UI_MENU_PARTS_H
#define HAC_CORE_UI_MENU_PARTS_H

#include <stdbool.h>
#include <stdint.h>

#include "config/look.h"
#include "frame/framebuffer.h"
#include "ui/fonts/font.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MENU_NOTHING = 0,
    MENU_BACK,  // to the page that this one was opened from
    MENU_LANGUAGES,
    MENU_DIAGNOSTICS,
    MENU_CHOICE,  // `item` is to be `option`
} menu_action_t;

typedef struct {
    menu_action_t action;
    look_item_t item;
    uint8_t option;
} menu_answer_t;

// For a 960x540 frame. The header, with the line that ends it, and its title's first letter.
#define MENU_HEADER_H 73
#define MENU_TITLE_X 68
#define MENU_MARGIN 20
// The lines under it are as high as a finger and more; each answers over its whole height.
#define MENU_FIRST_LINE_Y MENU_HEADER_H
#define MENU_LINE_H 77
// A button in its line.
#define MENU_BUTTON_Y 9
#define MENU_BUTTON_H 59
#define MENU_BASELINE 50  // of whatever is written on a line

// Whether a finger at the height `y` is on the header, which leads back.
bool menu_on_header(uint16_t y);

// An empty page under the header, whose title it is.
void menu_draw_page(framebuffer_t *fb, const char *title);

// `text` at the other end of the header, in the grey `gray`.
void menu_draw_beside_title(framebuffer_t *fb, const font_t *font, const char *text, uint8_t gray);

typedef struct {
    uint8_t ink;
    uint8_t paper;
} menu_inks_t;

// A button `w` wide, its left end at `x`, in the line that begins at `line_y`: black when it
// is chosen, else a frame. Returns what to draw on it with.
menu_inks_t menu_draw_button(framebuffer_t *fb, int32_t x, int32_t line_y, int32_t w, bool chosen);

// `text` on a button of the line that begins at `line_y`, about `middle`.
void menu_draw_button_text(framebuffer_t *fb, int32_t middle, int32_t line_y, const char *text,
                           uint8_t ink);

// The angle at the right end of a line that opens a page.
void menu_draw_angle_on(framebuffer_t *fb, int32_t line_y);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_MENU_PARTS_H
