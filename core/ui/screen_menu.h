// SPDX-License-Identifier: Apache-2.0
//
// The menu: how the home screen is to look (config/look.h), and the way to the diagnostics
// screen. The title on the home screen opens it (ui/screen_home.h), the same title closes it,
// and every choice is one tap: it is in force at once, with nothing to confirm.
//
// One table of lines and options draws the screen and says what is under a finger, so that
// the two cannot disagree. A finger is wider than a button: each line answers over its whole
// height, each option half way to the next one.
//
// A style is a letter with a picture beside it: the chosen layout in that style, in little, from
// its own table (ui/home_layout.h). The menu itself is the same in every style.

#ifndef HAC_CORE_UI_SCREEN_MENU_H
#define HAC_CORE_UI_SCREEN_MENU_H

#include <stdint.h>

#include "config/look.h"
#include "frame/framebuffer.h"

#ifdef __cplusplus
extern "C" {
#endif

// Where the lines and the options are, for a 960x540 frame. Public for the tests; nothing
// else should need them.
#define SCREEN_MENU_FIRST_LINE_Y 61
#define SCREEN_MENU_LINE_H 79
#define SCREEN_MENU_OPTION_X 276
#define SCREEN_MENU_OPTION_W 160
#define SCREEN_MENU_OPTION_GAP 7

typedef enum {
    MENU_NOTHING = 0,
    MENU_CLOSE,
    MENU_DIAGNOSTICS,
    MENU_CHOICE,  // `item` is to be `option`
} menu_action_t;

typedef struct {
    menu_action_t action;
    look_item_t item;
    uint8_t option;
} menu_answer_t;

// What a tap at (x, y) asks for.
menu_answer_t screen_menu_answer(uint16_t x, uint16_t y);

// Repaints the whole of `fb`, clipping as screen_home_render() does. What `look` has chosen
// is white on black.
void screen_menu_render(framebuffer_t *fb, const look_t *look);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_SCREEN_MENU_H
