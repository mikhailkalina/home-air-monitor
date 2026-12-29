// SPDX-License-Identifier: Apache-2.0
//
// The page of the languages, which a line of the menu opens (ui/screen_menu.h): a button for
// each (ui/language.h), written in itself. A tap on one puts it in force at once, as every
// choice in the menu, and the page stays, its title in that language; the header leads back to
// the menu (docs/adr/0061-ten-languages.md, docs/adr/0058-the-menu-and-the-look.md).

#ifndef HAC_CORE_UI_SCREEN_LANGUAGES_H
#define HAC_CORE_UI_SCREEN_LANGUAGES_H

#include <stdint.h>

#include "config/look.h"
#include "frame/framebuffer.h"
#include "ui/menu_parts.h"
#include "ui/view_model.h"

#ifdef __cplusplus
extern "C" {
#endif

// The buttons stand in two columns on the menu's lines. Public for the tests; nothing else
// should need them.
#define SCREEN_LANGUAGES_COLUMNS 2
#define SCREEN_LANGUAGES_ROWS 5
#define SCREEN_LANGUAGES_BUTTON_W 456
#define SCREEN_LANGUAGES_BUTTON_GAP 8

// What a tap at (x, y) asks for: MENU_BACK, MENU_CHOICE of LOOK_LANGUAGE, or nothing.
menu_answer_t screen_languages_answer(uint16_t x, uint16_t y);

// Repaints the whole of `fb`, clipping as screen_home_render() does. The language that `look`
// has chosen is white on black, and the header has the signs that the menu's has.
void screen_languages_render(framebuffer_t *fb, const look_t *look, const vm_signs_t *signs);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_SCREEN_LANGUAGES_H
