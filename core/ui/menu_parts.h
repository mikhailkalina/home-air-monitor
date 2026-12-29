// SPDX-License-Identifier: Apache-2.0
//
// What the menu (ui/screen_menu.h) and the pages that it opens (ui/screen_look.h,
// ui/screen_languages.h, ui/screen_diagnostics.h) have in common
// (docs/adr/0058-the-menu-and-the-look.md): the header, which says in its middle where one is, with
// a house in the corner that leads home from every one of them and beside it, on a page, the button
// that leads back to the menu; lines of one height, a button that turns over when it is chosen, and
// what a tap may ask for.
//
// What is under a finger is asked in the language that the page was drawn in: the way back is as
// wide as the menu's name.

#ifndef HAC_CORE_UI_MENU_PARTS_H
#define HAC_CORE_UI_MENU_PARTS_H

#include <stdbool.h>
#include <stdint.h>

#include "config/look.h"
#include "frame/framebuffer.h"
#include "ui/button.h"
#include "ui/icon.h"
#include "ui/language.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MENU_NOTHING = 0,
    MENU_HOME,
    MENU_BACK,  // from a page to the menu
    MENU_LOOK,
    MENU_LANGUAGES,
    MENU_DIAGNOSTICS,
    MENU_CHOICE,  // `item` is to be `option`
} menu_action_t;

typedef struct {
    menu_action_t action;
    look_item_t item;
    uint8_t option;
} menu_answer_t;

// For a 960x540 frame. The header, with the line that ends it.
#define MENU_HEADER_H 73
#define MENU_TITLE_BASELINE 50
#define MENU_BACK_X 120  // the button's; the corner's is ui/button.h's
#define MENU_MARGIN 20
// The lines under it are as high as a finger and more; each answers over its whole height.
#define MENU_FIRST_LINE_Y MENU_HEADER_H
#define MENU_LINE_H 77
#define MENU_NO_LINE (-1)
// A line's name, after its picture, and what can be chosen at the right of it.
#define MENU_NAME_X 68
#define MENU_VALUE_X 288
// A button in its line.
#define MENU_BUTTON_Y 9
#define MENU_BUTTON_H 59
#define MENU_BASELINE 50  // of whatever is written on a line

// What a tap at (x, y) of the header asks for, on the page that is called `page`, WORD_MENU for the
// menu itself: MENU_HOME; MENU_BACK, but on the menu; or nothing, above all on the title.
menu_answer_t menu_header_answer(const language_t *language, word_t page, uint16_t x, uint16_t y);

// Which line a finger at the height `y` is on, from 0; MENU_NO_LINE on the header.
int32_t menu_line_at(uint16_t y);

// An empty page under the header, whose title is `page` in `language`.
void menu_draw_page(framebuffer_t *fb, const language_t *language, word_t page);

// Where the line `index` begins.
int32_t menu_line_y(int32_t index);

// The line `index`: its picture and its name.
void menu_draw_line(framebuffer_t *fb, int32_t index, const icon_t *icon, const char *name);

// A button `w` wide, its left end at `x`, in the line that begins at `line_y`: black when it
// is chosen, else a frame. Returns what to draw on it with.
button_inks_t menu_draw_button(framebuffer_t *fb, int32_t x, int32_t line_y, int32_t w,
                               bool chosen);

// `text` on a button of the line that begins at `line_y`, about `middle`.
void menu_draw_button_text(framebuffer_t *fb, int32_t middle, int32_t line_y, const char *text,
                           uint8_t ink);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_MENU_PARTS_H
