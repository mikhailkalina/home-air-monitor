// SPDX-License-Identifier: Apache-2.0
//
// What the menu (ui/screen_menu.h) and the page of its languages (ui/screen_languages.h) are
// both made of: the title that leads home, lines of one height, a button that turns over when
// it is chosen, and what a tap may ask for.

#ifndef HAC_CORE_UI_MENU_PARTS_H
#define HAC_CORE_UI_MENU_PARTS_H

#include <stdbool.h>
#include <stdint.h>

#include "config/look.h"
#include "frame/framebuffer.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MENU_NOTHING = 0,
    MENU_CLOSE,
    MENU_LANGUAGES,
    MENU_DIAGNOSTICS,
    MENU_CHOICE,  // `item` is to be `option`
} menu_action_t;

typedef struct {
    menu_action_t action;
    look_item_t item;
    uint8_t option;
} menu_answer_t;

// For a 960x540 frame. Under the title, and as high as a finger and more; each answers over
// its whole height.
#define MENU_FIRST_LINE_Y 61
#define MENU_LINE_H 79
#define MENU_MARGIN 20
// A button in its line.
#define MENU_BUTTON_Y 9
#define MENU_BUTTON_H 61

// An empty page under the title, whose arrow says that it leads back home.
void menu_draw_page(framebuffer_t *fb);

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

// The arrow at the right end of a line that opens something.
void menu_draw_arrow_on(framebuffer_t *fb, int32_t line_y);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_MENU_PARTS_H
