// SPDX-License-Identifier: Apache-2.0
//
// The menu: a tile for each page that it opens -- how the home screen is to look
// (ui/screen_look.h), the sensors (ui/screen_sensors.h), the languages (ui/screen_languages.h), the
// network (ui/screen_network.h), the recordings' card (ui/screen_card.h), the diagnostics
// (ui/screen_diagnostics.h), the firmware (ui/screen_firmware.h) -- in two columns of three, and
// what is left on a page of its own, to which two arrows in the header lead. A tile says what is
// chosen there or how it is, and all of it is the button. The stripes in the home screen's corner
// open the menu (ui/screen_home.h), and the house in its own leads back there (ui/menu_parts.h).
//
// Each begins with a picture of what it is for, the same in every language: for whoever cannot
// read the one that is on, a globe and that language's own name lead to the others
// (docs/adr/0058-the-menu-and-the-look.md).

#ifndef HAC_CORE_UI_SCREEN_MENU_H
#define HAC_CORE_UI_SCREEN_MENU_H

#include <stdbool.h>
#include <stdint.h>

#include "config/look.h"
#include "frame/framebuffer.h"
#include "ui/card_view.h"
#include "ui/diagnostics_view.h"
#include "ui/firmware_view.h"
#include "ui/language.h"
#include "ui/menu_parts.h"
#include "ui/network_view.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SCREEN_MENU_PER_PAGE 6
#define SCREEN_MENU_TILES 7
#define SCREEN_MENU_PAGES ((SCREEN_MENU_TILES + SCREEN_MENU_PER_PAGE - 1) / SCREEN_MENU_PER_PAGE)

// Only what the page that is up needs: what a tile of the other one would say is not known here,
// and so asks for no redraw.
typedef struct {
    uint8_t page;  // from 0
    // What stands under each tile's name, cut to what there is room for, by its place on the page;
    // "" where no tile is.
    char values[SCREEN_MENU_PER_PAGE][LANGUAGE_TEXT_MAX];
} screen_menu_view_t;

// Views of the present, all in one language, that of `look`.
typedef struct {
    const card_view_t *card;
    const network_view_t *network;
    const firmware_view_t *firmware;
    diag_health_t health;
} screen_menu_facts_t;

void screen_menu_build(screen_menu_view_t *v, uint8_t page, const look_t *look,
                       const screen_menu_facts_t *facts);

// Whether the screen showing `b` has nothing to redraw for `a`, in one look.
bool screen_menu_equal(const screen_menu_view_t *a, const screen_menu_view_t *b);

// The tile at the `slot`-th place of a page. Public for the tests; nothing else should need it.
rect_t screen_menu_place(uint8_t slot);

// What a tap at (x, y) asks for of the menu showing `v`: a page, MENU_PAGE_BEFORE or
// MENU_PAGE_AFTER, what the header does, or nothing.
menu_answer_t screen_menu_answer(const look_t *look, const screen_menu_view_t *v, uint16_t x,
                                 uint16_t y);

// Repaints the whole of `fb`, clipping as screen_home_render() does.
void screen_menu_render(framebuffer_t *fb, const look_t *look, const screen_menu_view_t *v);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_SCREEN_MENU_H
