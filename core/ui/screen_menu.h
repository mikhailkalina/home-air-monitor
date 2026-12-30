// SPDX-License-Identifier: Apache-2.0
//
// The menu: a line for each page that it opens -- how the home screen is to look
// (ui/screen_look.h), the sensors (ui/screen_sensors.h), the languages (ui/screen_languages.h), the
// recordings' card (ui/screen_card.h), the network (ui/screen_network.h), the diagnostics
// (ui/screen_diagnostics.h) -- and at the right of its name a button that says what is found
// there, or for the languages the one that is chosen, and for the card and the network how they
// are. The last line opens nothing and has no button: it says which
// firmware runs, and no other screen does. The stripes in the home screen's corner open the menu
// (ui/screen_home.h), and the house in its own leads back there (ui/menu_parts.h).
//
// Each line begins with a picture of what it is for, the same in every language: for whoever
// cannot read the one that is on, a globe and that language's own name lead to the others.

#ifndef HAC_CORE_UI_SCREEN_MENU_H
#define HAC_CORE_UI_SCREEN_MENU_H

#include <stdint.h>

#include "config/look.h"
#include "frame/framebuffer.h"
#include "ui/menu_parts.h"

#ifdef __cplusplus
extern "C" {
#endif

// The lines, by their places. Public for the tests; nothing else should need them.
typedef enum {
    SCREEN_MENU_LOOK = 0,
    SCREEN_MENU_SENSORS,
    SCREEN_MENU_LANGUAGES,
    SCREEN_MENU_CARD,
    SCREEN_MENU_NETWORK,
    SCREEN_MENU_DIAGNOSTICS,
    SCREEN_MENU_FIRMWARE,  // the last one always: a new line goes above it (ADR 0058)
    SCREEN_MENU_LINE_COUNT,
} screen_menu_line_t;

// There are too many of them for MENU_LINE_H: 7.2 mm on this panel, a finger still.
#define SCREEN_MENU_LINE_H 66

// What a tap at (x, y) asks for: MENU_HOME, a page, or nothing.
menu_answer_t screen_menu_answer(const look_t *look, uint16_t x, uint16_t y);

// Repaints the whole of `fb`, clipping as screen_home_render() does. The words are the language's
// that `look` has chosen. `card` and `network` are what those lines say (card_view_t's summary and
// network_view_t's). `version` is the firmware's, as git has it; NULL for none. There is room for
// the 31 characters that ESP-IDF lets one have, if they are letters and digits as git's are.
void screen_menu_render(framebuffer_t *fb, const look_t *look, const char *card,
                        const char *network, const char *version);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_SCREEN_MENU_H
