// SPDX-License-Identifier: Apache-2.0
//
// What the menu (ui/screen_menu.h) and the pages that it opens (ui/screen_look.h,
// ui/screen_languages.h, ui/screen_diagnostics.h) have in common: the header, which says where one
// is, whose angle and title lead one level back, and which has the signs of the home screen's bar
// (ui/bar_signs.h, docs/adr/0058-the-menu-and-the-look.md); lines of one height, a button that
// turns over when it is chosen, and what a tap may ask for.
//
// What is under a finger is asked with the look that the page was drawn with: how far its title
// reaches is the language's.

#ifndef HAC_CORE_UI_MENU_PARTS_H
#define HAC_CORE_UI_MENU_PARTS_H

#include <stdbool.h>
#include <stdint.h>

#include "config/look.h"
#include "frame/framebuffer.h"
#include "ui/home_icons.h"
#include "ui/view_model.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MENU_NOTHING = 0,
    MENU_BACK,  // to the page that this one was opened from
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

// For a 960x540 frame. The header, with the line that ends it, and its title's first letter.
#define MENU_HEADER_H 73
#define MENU_TITLE_X 68
#define MENU_TITLE_BASELINE 50
#define MENU_MARGIN 20
// The lines under it are as high as a finger and more; each answers over its whole height.
#define MENU_FIRST_LINE_Y MENU_HEADER_H
#define MENU_LINE_H 77
#define MENU_NO_LINE (-1)
// A line's name, after its picture and under the title, and what stands at the right of it: what
// can be chosen, or what is.
#define MENU_NAME_X MENU_TITLE_X
#define MENU_VALUE_X 288
// A button in its line.
#define MENU_BUTTON_Y 9
#define MENU_BUTTON_H 59
#define MENU_BASELINE 50  // of whatever is written on a line

// Whether a finger at (x, y) is on the way back: the angle and `title`, which is the page's, over
// the header's whole height. The signs lead nowhere.
bool menu_leads_back(const char *title, uint16_t x, uint16_t y);

// Which line a finger at the height `y` is on, from 0; MENU_NO_LINE on the header.
int32_t menu_line_at(uint16_t y);

// An empty page under the header, whose title it is, with the signs that there are.
void menu_draw_page(framebuffer_t *fb, const char *title, const vm_signs_t *signs);

// Where the line `index` begins.
int32_t menu_line_y(int32_t index);

// The line `index`: its picture and its name, and the rule that parts it from the one above.
void menu_draw_line(framebuffer_t *fb, int32_t index, const icon_t *icon, const char *name);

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
