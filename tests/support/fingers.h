// SPDX-License-Identifier: Apache-2.0
//
// Where a finger goes on the screens, for the tests that tap their way through them. That a
// tap there means what the screen draws there is unit/test_menu_header.c's,
// unit/test_screen_menu.c's, unit/test_screen_look.c's and unit/test_screen_languages.c's.

#ifndef HAC_TESTS_FINGERS_H
#define HAC_TESTS_FINGERS_H

#include <stdint.h>

#include "config/look.h"
#include "ui/menu_parts.h"
#include "ui/screen_languages.h"
#include "ui/screen_look.h"
#include "ui/screen_menu.h"

typedef struct {
    uint16_t x;
    uint16_t y;
} finger_at_t;

// The button in the corner: on the home screen it opens the menu, on that and its pages it leads
// home.
static inline finger_at_t on_the_corner(void)
{
    return (finger_at_t){60u, 30u};
}

// The button beside it that leads from a page back to the menu.
static inline finger_at_t on_back(void)
{
    return (finger_at_t){200u, 36u};
}

// A reading on the home screen, and nothing on the menu, where it is a line's name.
static inline finger_at_t on_a_reading(void)
{
    return (finger_at_t){60u, 100u};
}

// In the middle of a line of the menu or of one of its pages.
static inline finger_at_t in_menu_line(unsigned line, uint16_t x)
{
    const unsigned middle = line * MENU_LINE_H + MENU_LINE_H / 2u;
    return (finger_at_t){x, (uint16_t)(MENU_FIRST_LINE_Y + middle)};
}

// The menu's lines answer at the right of their names.
static inline finger_at_t on_the_look(void)
{
    return in_menu_line(SCREEN_MENU_LOOK, 600u);
}

static inline finger_at_t on_the_languages(void)
{
    return in_menu_line(SCREEN_MENU_LANGUAGES, 600u);
}

static inline finger_at_t on_diagnostics(void)
{
    return in_menu_line(SCREEN_MENU_DIAGNOSTICS, 600u);
}

// The look's page has a line for each thing to choose, in look_item_t's order, and its options on
// it by their numbers.
static inline finger_at_t on_option(look_item_t item, unsigned option)
{
    const unsigned x = MENU_VALUE_X + SCREEN_LOOK_OPTION_W / 2u +
                       option * (SCREEN_LOOK_OPTION_W + SCREEN_LOOK_OPTION_GAP);
    return in_menu_line((unsigned)item, (uint16_t)x);
}

// The languages' buttons are found by what they answer.
static inline finger_at_t on_language(language_id_t language)
{
    const look_t look = look_default();
    for (unsigned i = 0u; i < SCREEN_LANGUAGES_COLUMNS * SCREEN_LANGUAGES_ROWS; ++i) {
        const unsigned column = i % SCREEN_LANGUAGES_COLUMNS;
        const unsigned x = MENU_MARGIN + SCREEN_LANGUAGES_BUTTON_W / 2u +
                           column * (SCREEN_LANGUAGES_BUTTON_W + SCREEN_LANGUAGES_BUTTON_GAP);
        const finger_at_t at = in_menu_line(i / SCREEN_LANGUAGES_COLUMNS, (uint16_t)x);
        if (screen_languages_answer(&look, at.x, at.y).option == (uint8_t)language) {
            return at;
        }
    }
    return (finger_at_t){0u, 0u};
}

#endif  // HAC_TESTS_FINGERS_H
