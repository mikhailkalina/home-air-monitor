// SPDX-License-Identifier: Apache-2.0
//
// The page of the languages, which a tile of the menu opens (ui/screen_menu.h): a button for
// each (ui/language.h), written in itself. A tap on one puts it in force at once, as every
// choice in the menu, and the page stays, its header in that language, which leads back to the
// menu, and home (ui/menu_parts.h, docs/adr/0061-ten-languages.md).

#ifndef HAC_CORE_UI_SCREEN_LANGUAGES_H
#define HAC_CORE_UI_SCREEN_LANGUAGES_H

#include <stdint.h>

#include "config/look.h"
#include "frame/framebuffer.h"
#include "ui/language.h"
#include "ui/menu_parts.h"

#ifdef __cplusplus
extern "C" {
#endif

// The buttons stand in two columns.
#define SCREEN_LANGUAGES_COLUMNS 2
#define SCREEN_LANGUAGES_ROWS 5

// The button of `language`; a finger reaches it from halfway to the next one, too. Public for the
// tests; nothing else should need it.
rect_t screen_languages_place(language_id_t language);

// What a tap at (x, y) asks for: MENU_CHOICE of LOOK_LANGUAGE, what the header does, or nothing.
menu_answer_t screen_languages_answer(const look_t *look, uint16_t x, uint16_t y);

// Repaints the whole of `fb`, clipping as screen_home_render() does. The language that `look`
// has chosen is white on black.
void screen_languages_render(framebuffer_t *fb, const look_t *look);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_SCREEN_LANGUAGES_H
