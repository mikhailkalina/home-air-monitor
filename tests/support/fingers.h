// SPDX-License-Identifier: Apache-2.0
//
// Where a finger goes on the screens, for the tests that tap their way through them: numbers of
// this file's own, which a screen that moves its buttons has to be brought to. That a
// tap there means what the screen draws there is the test's of each: unit/test_menu_header.c,
// unit/test_screen_menu.c, unit/test_screen_look.c, unit/test_screen_sensors.c,
// unit/test_screen_history.c, unit/test_screen_languages.c, unit/test_screen_card.c,
// unit/test_screen_network.c and unit/test_screen_firmware.c.

#ifndef HAC_TESTS_FINGERS_H
#define HAC_TESTS_FINGERS_H

#include <stdint.h>

#include "config/look.h"
#include "domain/measurement.h"
#include "ui/graph_stretch.h"
#include "ui/screen_languages.h"

typedef struct {
    uint16_t x;
    uint16_t y;
} finger_at_t;

// --- the header --------------------------------------------------------------------------

// The button in the corner: on the home screen it opens the menu, on that and its pages it leads
// home.
static inline finger_at_t on_the_corner(void)
{
    return (finger_at_t){60u, 30u};
}

// The button after it, which leads from every page to the menu.
static inline finger_at_t on_the_way_to_the_menu(void)
{
    return (finger_at_t){150u, 36u};
}

// The next one: from a history to the sensors, from the card's question and from the network's
// setup to the page that they came from. In English, for it begins where the one before it ends.
static inline finger_at_t on_the_way_up(void)
{
    return (finger_at_t){260u, 36u};
}

// The time in the home screen's bar, which is nothing, and a page's name, which is not either.
static inline finger_at_t on_the_title(void)
{
    return (finger_at_t){400u, 36u};
}

// --- the home screen -----------------------------------------------------------------------

// A reading, CO2 in the default look.
static inline finger_at_t on_a_reading(void)
{
    return (finger_at_t){60u, 100u};
}

// --- the menu ------------------------------------------------------------------------------

// The tile at the `slot`-th place of a page, a row after the other.
static inline finger_at_t on_a_tile(unsigned slot)
{
    return (finger_at_t){(uint16_t)(246u + 468u * (slot % 2u)),
                         (uint16_t)(155u + 150u * (slot / 2u))};
}

// Of its first page.
static inline finger_at_t on_the_look(void)
{
    return on_a_tile(0u);
}

static inline finger_at_t on_the_sensors(void)
{
    return on_a_tile(1u);
}

static inline finger_at_t on_the_languages(void)
{
    return on_a_tile(2u);
}

static inline finger_at_t on_the_network(void)
{
    return on_a_tile(3u);
}

static inline finger_at_t on_the_card(void)
{
    return on_a_tile(4u);
}

static inline finger_at_t on_diagnostics(void)
{
    return on_a_tile(5u);
}

// Of its second.
static inline finger_at_t on_the_firmware(void)
{
    return on_a_tile(0u);
}

// Between four tiles: nothing.
static inline finger_at_t between_the_tiles(void)
{
    return (finger_at_t){480u, 380u};
}

static inline finger_at_t on_the_page_before(void)
{
    return (finger_at_t){742u, 36u};
}

static inline finger_at_t on_the_page_after(void)
{
    return (finger_at_t){907u, 36u};
}

// --- its pages -----------------------------------------------------------------------------

// On the look's page, the picture of a home screen.
static inline finger_at_t on_the_picture(layout_id_t layout, style_id_t style)
{
    return (finger_at_t){(uint16_t)(300u + 432u * (unsigned)layout),
                         (uint16_t)(189u + 134u * (unsigned)style)};
}

// On the sensors' page, a unit, of LOOK_TEMPERATURE or of LOOK_PRESSURE.
static inline finger_at_t on_a_unit(look_item_t item, unsigned option)
{
    return (finger_at_t){(uint16_t)(366u + 165u * option),
                         (uint16_t)((item == LOOK_TEMPERATURE) ? 403u : 486u)};
}

// ... and the tile of `quantity`.
static inline finger_at_t on_the_sensor(quantity_t quantity)
{
    switch (quantity) {
        case QUANTITY_CO2:
            return (finger_at_t){246u, 146u};
        case QUANTITY_IAQ:
            return (finger_at_t){714u, 146u};
        case QUANTITY_TEMPERATURE:
            return (finger_at_t){168u, 278u};
        case QUANTITY_HUMIDITY:
            return (finger_at_t){480u, 278u};
        case QUANTITY_PRESSURE:
            return (finger_at_t){792u, 278u};
        case QUANTITY_VOC_INDEX:
        case QUANTITY_GAS_RESISTANCE:
        case QUANTITY_COUNT:
        default:
            return (finger_at_t){0u, 539u};
    }
}

// On a history.
static inline finger_at_t on_period(graph_period_t period)
{
    return (finger_at_t){(uint16_t)(168u + 156u * (unsigned)period), 501u};
}

static inline finger_at_t on_the_step_back(void)
{
    return (finger_at_t){50u, 501u};
}

static inline finger_at_t on_the_step_forth(void)
{
    return (finger_at_t){910u, 501u};
}

// The one button at the foot of the card's page, of the network's, of its setup and of the
// firmware's; and on the page that asks before the card is given up, the way back out of it and the
// one that means it.
static inline finger_at_t on_the_foot(void)
{
    return (finger_at_t){480u, 483u};
}

static inline finger_at_t on_cancel(void)
{
    return (finger_at_t){245u, 483u};
}

static inline finger_at_t on_eject(void)
{
    return (finger_at_t){715u, 483u};
}

static inline finger_at_t on_language(language_id_t language)
{
    const rect_t place = screen_languages_place(language);
    return (finger_at_t){(uint16_t)(place.x + place.w / 2u), (uint16_t)(place.y + place.h / 2u)};
}

#endif  // HAC_TESTS_FINGERS_H
