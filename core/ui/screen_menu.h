// SPDX-License-Identifier: Apache-2.0
//
// The menu: how the home screen is to look (config/look.h), and the way to the page of the
// languages (ui/screen_languages.h) and to the diagnostics screen. The title on the home screen
// opens it (ui/screen_home.h), its header leads back there (ui/menu_parts.h), and every choice
// is one tap: it is in force at once, with nothing to confirm. The line of the diagnostics
// says which firmware runs, and the header has the signs of the home screen's bar, where they
// are there (ui/bar_signs.h).
//
// One table of lines and options draws the screen and says what is under a finger, so that
// the two cannot disagree. A finger is wider than a button: each line answers over its whole
// height, each option half way to the next one.
//
// A style is a letter with a picture beside it: the chosen layout in that style, in little, from
// its own table (ui/home_layout.h). The menu itself is the same in every style.
//
// Each line begins with a picture of what it is for, the same in every language: for whoever
// cannot read the one that is on, a globe and that language's own name lead to the others.

#ifndef HAC_CORE_UI_SCREEN_MENU_H
#define HAC_CORE_UI_SCREEN_MENU_H

#include <stdint.h>

#include "config/look.h"
#include "frame/framebuffer.h"
#include "ui/menu_parts.h"
#include "ui/view_model.h"

#ifdef __cplusplus
extern "C" {
#endif

// Where a line's name is, after its picture and under the title, and its options, for a 960x540
// frame. Public for the tests; nothing else should need them.
#define SCREEN_MENU_NAME_X MENU_TITLE_X
#define SCREEN_MENU_OPTION_X 288
#define SCREEN_MENU_OPTION_W 157
#define SCREEN_MENU_OPTION_GAP 7
#define SCREEN_MENU_VERSION_W 614  // of the firmware's line, to 20 px before the angle on

// What a tap at (x, y) asks for.
menu_answer_t screen_menu_answer(uint16_t x, uint16_t y);

// Repaints the whole of `fb`, clipping as screen_home_render() does. What `look` has chosen
// is white on black, and the words are its language's. `version` is the firmware's, NULL for
// none; of a long one there is only the beginning, for the diagnostics screen has all of it.
void screen_menu_render(framebuffer_t *fb, const look_t *look, const vm_signs_t *signs,
                        const char *version);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_SCREEN_MENU_H
