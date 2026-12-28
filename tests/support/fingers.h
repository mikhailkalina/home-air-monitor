// SPDX-License-Identifier: Apache-2.0
//
// Where a finger goes on the screens, for the tests that tap their way through them. That a
// tap there means what the screen draws there is unit/test_screen_menu.c's.

#ifndef HAC_TESTS_FINGERS_H
#define HAC_TESTS_FINGERS_H

#include <stdint.h>

#include "config/look.h"
#include "ui/screen_menu.h"

typedef struct {
    uint16_t x;
    uint16_t y;
} finger_at_t;

// The title: opens the menu, and closes it.
static inline finger_at_t on_title(void)
{
    return (finger_at_t){60u, 30u};
}

// A reading on the home screen, and nothing on the menu.
static inline finger_at_t on_a_reading(void)
{
    return (finger_at_t){480u, 482u};
}

static inline finger_at_t in_menu_line(unsigned line, uint16_t x)
{
    const unsigned middle = line * SCREEN_MENU_LINE_H + SCREEN_MENU_LINE_H / 2u;
    return (finger_at_t){x, (uint16_t)(SCREEN_MENU_FIRST_LINE_Y + middle)};
}

// The menu has a line for each thing to choose, in look_item_t's order, and its options on it by
// their numbers.
static inline finger_at_t on_option(look_item_t item, unsigned option)
{
    const unsigned x = SCREEN_MENU_OPTION_X + SCREEN_MENU_OPTION_W / 2u +
                       option * (SCREEN_MENU_OPTION_W + SCREEN_MENU_OPTION_GAP);
    return in_menu_line((unsigned)item, (uint16_t)x);
}

// ... and the diagnostics' after them.
static inline finger_at_t on_diagnostics(void)
{
    return in_menu_line(LOOK_ITEM_COUNT, 60u);
}

#endif  // HAC_TESTS_FINGERS_H
