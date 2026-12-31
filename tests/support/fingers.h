// SPDX-License-Identifier: Apache-2.0
//
// Where a finger goes on the screens, for the tests that tap their way through them. That a
// tap there means what the screen draws there is the test's of each: unit/test_menu_header.c,
// unit/test_screen_menu.c, unit/test_screen_look.c, unit/test_screen_sensors.c,
// unit/test_screen_history.c, unit/test_screen_languages.c, unit/test_screen_card.c,
// unit/test_screen_network.c and unit/test_screen_firmware.c.

#ifndef HAC_TESTS_FINGERS_H
#define HAC_TESTS_FINGERS_H

#include <stdint.h>

#include "config/look.h"
#include "domain/measurement.h"
#include "ui/graph_view.h"
#include "ui/menu_parts.h"
#include "ui/screen_card.h"
#include "ui/screen_history.h"
#include "ui/screen_languages.h"
#include "ui/screen_look.h"
#include "ui/screen_menu.h"
#include "ui/screen_sensor.h"
#include "ui/screen_sensors.h"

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

// A reading on the home screen, CO2 in the default look, and nothing on the menu, where it is a
// line's name.
static inline finger_at_t on_a_reading(void)
{
    return (finger_at_t){60u, 100u};
}

// The time in the home screen's bar, which is nothing; on a page with a short name on its
// way back, neither is this.
static inline finger_at_t on_the_title(void)
{
    return (finger_at_t){400u, 36u};
}

// In the middle of a line of one of the menu's pages, and of the menu itself.
static inline finger_at_t in_menu_line(unsigned line, uint16_t x)
{
    const unsigned middle = line * MENU_LINE_H + MENU_LINE_H / 2u;
    return (finger_at_t){x, (uint16_t)(MENU_FIRST_LINE_Y + middle)};
}

static inline finger_at_t in_line_of_the_menu(screen_menu_line_t line, uint16_t x)
{
    const unsigned middle = (unsigned)line * SCREEN_MENU_LINE_H + SCREEN_MENU_LINE_H / 2u;
    return (finger_at_t){x, (uint16_t)(MENU_FIRST_LINE_Y + middle)};
}

// Its lines answer at the right of their names.
static inline finger_at_t on_the_look(void)
{
    return in_line_of_the_menu(SCREEN_MENU_LOOK, 600u);
}

static inline finger_at_t on_the_sensors(void)
{
    return in_line_of_the_menu(SCREEN_MENU_SENSORS, 600u);
}

static inline finger_at_t on_the_languages(void)
{
    return in_line_of_the_menu(SCREEN_MENU_LANGUAGES, 600u);
}

static inline finger_at_t on_the_card(void)
{
    return in_line_of_the_menu(SCREEN_MENU_CARD, 600u);
}

static inline finger_at_t on_the_network(void)
{
    return in_line_of_the_menu(SCREEN_MENU_NETWORK, 600u);
}

static inline finger_at_t on_diagnostics(void)
{
    return in_line_of_the_menu(SCREEN_MENU_DIAGNOSTICS, 600u);
}

static inline finger_at_t on_the_firmware(void)
{
    return in_line_of_the_menu(SCREEN_MENU_FIRMWARE, 600u);
}

// The options of a choice by their numbers: on the look's page a line for each of its two, in
// look_item_t's order, and on a sensor's page its units.
static inline finger_at_t on_option(look_item_t item, unsigned option)
{
    const unsigned x =
        MENU_VALUE_X + MENU_OPTION_W / 2u + option * (MENU_OPTION_W + MENU_OPTION_GAP);
    const unsigned line = (item <= LOOK_STYLE) ? (unsigned)item : (unsigned)SCREEN_SENSOR_UNITS;
    return in_menu_line(line, (uint16_t)x);
}

// On the sensors' page, the line of `quantity`.
static inline finger_at_t on_the_sensor(quantity_t quantity)
{
    unsigned line = 0u;
    while (line < SCREEN_SENSORS_LINE_COUNT && screen_sensors_lines[line] != quantity) {
        ++line;
    }
    return in_menu_line(line, 600u);
}

// On a sensor's page.
static inline finger_at_t on_the_history(void)
{
    return in_menu_line(SCREEN_SENSOR_HISTORY, 600u);
}

// On a history.
static inline finger_at_t on_period(graph_period_t period)
{
    const unsigned step = SCREEN_HISTORY_PERIOD_W + SCREEN_HISTORY_PERIOD_GAP;
    const unsigned x = MENU_MARGIN + SCREEN_HISTORY_PERIOD_W / 2u + (unsigned)period * step;
    return (finger_at_t){(uint16_t)x, SCREEN_HISTORY_PERIODS_Y + 38u};
}

static inline finger_at_t on_the_step_back(void)
{
    return (finger_at_t){SCREEN_HISTORY_EARLIER_X + 32u, 36u};
}

static inline finger_at_t on_the_step_forth(void)
{
    return (finger_at_t){SCREEN_HISTORY_LATER_X + 32u, 36u};
}

// The one button at the foot of the card's page, of the network's, of its setup and of the
// firmware's; and on the page that asks before the card is given up, the way back out of it and the
// one that means it.
static inline finger_at_t on_the_foot(void)
{
    return (finger_at_t){480u, MENU_FOOT_Y + MENU_FOOT_H / 2u};
}

static inline finger_at_t on_cancel(void)
{
    return (finger_at_t){245u, MENU_FOOT_Y + MENU_FOOT_H / 2u};
}

static inline finger_at_t on_eject(void)
{
    return (finger_at_t){715u, MENU_FOOT_Y + MENU_FOOT_H / 2u};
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
