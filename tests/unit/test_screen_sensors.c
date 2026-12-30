// SPDX-License-Identifier: Apache-2.0
//
// The page "Sensors" (core/ui/screen_sensors.h) and that of each of them (core/ui/screen_sensor.h):
// what answers, and where; that a unit answers where it is drawn; and in every language that what
// is written has room and no character of it is missing. Their headers are test_menu_header.c's;
// how they look, the golden frames' (tests/golden/).

#include "ui/screen_sensors.h"

#include <stdint.h>

#include "config/look.h"
#include "empty_box.h"
#include "fingers.h"
#include "frame/framebuffer.h"
#include "hac_test.h"
#include "pixels.h"
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/ink.h"
#include "ui/language.h"
#include "ui/menu_parts.h"
#include "ui/screen_home.h"
#include "ui/screen_sensor.h"
#include "ui/view_model.h"

#define PANEL_W 960
#define PANEL_H 540
#define NAME_GAP 10    // from the longest name to the buttons, at the least
#define BUTTON_PAD 16  // from a button's end to what is on it
#define ANGLE_X 906    // PANEL_W, less the margin, that and the angle's 18
#define FRAME_PX 2
#define PAPER_PX 5

static uint8_t g_one_pixels[PANEL_W / 2 * PANEL_H];
static uint8_t g_other_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_one;
static framebuffer_t g_other;

static bool clear(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    return pixels_clear(&g_one, x0, y0, x1, y1);
}

static int32_t top_of(unsigned line)
{
    return MENU_FIRST_LINE_Y + (int32_t)line * MENU_LINE_H;
}

static void in_every_language(void (*check)(const look_t *look))
{
    look_t look = look_default();
    for (uint8_t language = 0u; language < LANGUAGE_COUNT; ++language) {
        look.chosen[LOOK_LANGUAGE] = language;
        check(&look);
    }
}

// --- the list ----------------------------------------------------------------------------

// Each reading of the home screen, once.
static void every_reading_of_the_home_screen_has_a_line(void)
{
    HAC_CHECK_EQ_INT(SCREEN_SENSORS_LINE_COUNT, VM_FIELD_COUNT);
    for (int field = 0; field < VM_FIELD_COUNT; ++field) {
        unsigned lines = 0u;
        for (unsigned i = 0u; i < SCREEN_SENSORS_LINE_COUNT; ++i) {
            lines +=
                (screen_sensors_lines[i] == view_model_own_quantity((vm_field_t)field)) ? 1u : 0u;
        }
        HAC_CHECK_EQ_INT((int)lines, 1);
    }
}

static void a_line_leads_to_its_own_sensor(void)
{
    const look_t look = look_default();
    for (unsigned line = 0u; line < SCREEN_SENSORS_LINE_COUNT; ++line) {
        for (int32_t y = top_of(line); y < top_of(line + 1u); ++y) {
            const menu_answer_t a = screen_sensors_answer(&look, MENU_WAY_ON_X, (uint16_t)y);
            HAC_CHECK_EQ_INT(a.action, MENU_SENSOR);
            HAC_CHECK_EQ_INT(a.quantity, screen_sensors_lines[line]);
            const menu_answer_t name =
                screen_sensors_answer(&look, MENU_WAY_ON_X - 1u, (uint16_t)y);
            HAC_CHECK_EQ_INT(name.action, MENU_NOTHING);
        }
        const finger_at_t at = on_the_sensor(screen_sensors_lines[line]);
        HAC_CHECK_EQ_INT(screen_sensors_answer(&look, at.x, at.y).quantity,
                         screen_sensors_lines[line]);
    }
    HAC_CHECK_EQ_INT(
        screen_sensors_answer(&look, 600u, (uint16_t)top_of(SCREEN_SENSORS_LINE_COUNT)).action,
        MENU_NOTHING);
}

// Where the outline of a line's button begins.
static int32_t button_x(unsigned line)
{
    const int32_t y = top_of(line) + MENU_LINE_H / 2;
    int32_t x = MENU_NAME_X;
    while (x < PANEL_W && !pixels_all(&g_one, INK_SECONDARY, x, y - 10, x + 2, y + 10)) {
        ++x;
    }
    return x;
}

// Whether `text`, and nothing else, stands on the button of `line`, up to its angle.
static bool says(unsigned line, const char *text)
{
    framebuffer_clear(&g_other, INK_BACKGROUND);
    const int32_t x = button_x(line) + BUTTON_PAD;
    (void)gfx_draw_text(&g_other, x, top_of(line) + 49, &font_roboto_value_30, text, INK_PRIMARY);
    const rect_t place = {.x = (uint16_t)(x - 10),
                          .y = (uint16_t)(top_of(line) + 12),
                          .w = (uint16_t)(ANGLE_X - x),
                          .h = MENU_LINE_H - 24};
    return pixels_that_differ(&g_one, place, &g_other, place) == 0u;
}

static void check_the_list(const look_t *look)
{
    const char *const *words = language_of(look)->words;
    screen_sensors_render(&g_one, look);
    const int32_t x = button_x(0u);
    HAC_CHECK(x >= MENU_WAY_ON_X);
    for (unsigned line = 0u; line < SCREEN_SENSORS_LINE_COUNT; ++line) {
        const vm_quantity_t of = view_model_describe(screen_sensors_lines[line], look);
        const int32_t end = MENU_NAME_X + gfx_measure_text_ink(&font_roboto_text_32, of.name);
        HAC_CHECK_EQ_INT(button_x(line), x);
        HAC_CHECK(end + NAME_GAP <= x);
        HAC_CHECK(!clear(MENU_MARGIN, top_of(line), MENU_NAME_X - 10, top_of(line + 1u)));
        HAC_CHECK(!clear(MENU_NAME_X, top_of(line), end, top_of(line + 1u)));
        // What is behind it: a history, and the units where there is a choice of them.
        const bool units = of.chosen_by != LOOK_ITEM_COUNT;
        HAC_CHECK(says(line, words[units ? WORD_SENSORS_HOLD : WORD_HISTORY]));
        HAC_CHECK(units == (screen_sensors_lines[line] == QUANTITY_TEMPERATURE ||
                            screen_sensors_lines[line] == QUANTITY_PRESSURE));
    }
    HAC_CHECK(clear(0, 0, MENU_MARGIN, PANEL_H));
    HAC_CHECK(clear(PANEL_W - MENU_MARGIN, 0, PANEL_W, PANEL_H));
    HAC_CHECK(clear(0, top_of(SCREEN_SENSORS_LINE_COUNT) - 1, PANEL_W, PANEL_H));
    HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_text_32, INK_PRIMARY, INK_BACKGROUND));
    HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_value_30, INK_PRIMARY, INK_BACKGROUND));
}

static void the_list_has_room_in_every_language(void)
{
    in_every_language(check_the_list);
}

// --- a sensor's page -----------------------------------------------------------------------

static void every_sensor_has_a_way_to_its_history(void)
{
    const look_t look = look_default();
    for (unsigned i = 0u; i < SCREEN_SENSORS_LINE_COUNT; ++i) {
        const quantity_t quantity = screen_sensors_lines[i];
        const finger_at_t at = on_the_history();
        const menu_answer_t a = screen_sensor_answer(&look, quantity, at.x, at.y);
        HAC_CHECK_EQ_INT(a.action, MENU_HISTORY);
        HAC_CHECK_EQ_INT(a.quantity, quantity);
        // Not by its name, and under the units there is nothing.
        HAC_CHECK_EQ_INT(screen_sensor_answer(&look, quantity, 100u, at.y).action, MENU_NOTHING);
        HAC_CHECK_EQ_INT(
            screen_sensor_answer(&look, quantity, 600u, (uint16_t)top_of(SCREEN_SENSOR_UNITS + 1u))
                .action,
            MENU_NOTHING);
    }
}

// A unit answers in the middle of its button and at its corners, and is black there once chosen.
static void check_the_options(quantity_t quantity, look_item_t item)
{
    look_t look = look_default();
    for (uint8_t option = 0u; option < look_option_count(item); ++option) {
        const finger_at_t middle = on_option(item, option);
        const uint16_t xs[] = {(uint16_t)(middle.x - MENU_OPTION_W / 2), middle.x,
                               (uint16_t)(middle.x + MENU_OPTION_W / 2)};
        for (size_t i = 0u; i < 3u; ++i) {
            const menu_answer_t a = screen_sensor_answer(&look, quantity, xs[i], middle.y);
            HAC_CHECK_EQ_INT(a.action, MENU_CHOICE);
            HAC_CHECK_EQ_INT(a.item, item);
            HAC_CHECK_EQ_INT(a.option, option);
        }
        for (uint8_t chosen = 0u; chosen < look_option_count(item); ++chosen) {
            look.chosen[item] = chosen;
            screen_sensor_render(&g_one, &look, quantity);
            const int32_t left = middle.x - MENU_OPTION_W / 2 + FRAME_PX;
            HAC_CHECK(pixels_all(&g_one, (chosen == option) ? INK_PRIMARY : INK_BACKGROUND, left,
                                 middle.y - 15, left + PAPER_PX, middle.y + 15));
        }
    }
    const finger_at_t past = on_option(item, look_option_count(item));
    if (past.x < PANEL_W) {
        HAC_CHECK_EQ_INT(screen_sensor_answer(&look, quantity, past.x, past.y).action,
                         MENU_NOTHING);
    }
}

static void every_unit_answers_where_it_is_drawn(void)
{
    check_the_options(QUANTITY_TEMPERATURE, LOOK_TEMPERATURE);
    check_the_options(QUANTITY_PRESSURE, LOOK_PRESSURE);
}

// The units are what the readings are shown in, each on a button that has room for it.
static void check_the_units(const look_t *look, quantity_t quantity, look_item_t item)
{
    for (uint8_t option = 0u; option < look_option_count(item); ++option) {
        look_t with_it = *look;
        with_it.chosen[item] = option;
        screen_sensor_render(&g_one, &with_it, quantity);
        const char *unit = view_model_describe(quantity, &with_it).unit;
        const int32_t room = MENU_OPTION_W - 2 * (FRAME_PX + PAPER_PX);
        HAC_CHECK(gfx_measure_text_ink(&font_roboto_text_32, unit) <= room);
        HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_text_32, INK_PRIMARY, INK_BACKGROUND));
        HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_text_32, INK_BACKGROUND, INK_PRIMARY));
    }
}

static void check_a_page(const look_t *look, quantity_t quantity)
{
    const char *const *words = language_of(look)->words;
    const bool units = view_model_describe(quantity, look).chosen_by != LOOK_ITEM_COUNT;
    screen_sensor_render(&g_one, look, quantity);
    HAC_CHECK(says(SCREEN_SENSOR_HISTORY, words[WORD_HISTORY_HOLDS]));
    const unsigned lines = units ? 2u : 1u;
    static const word_t k_names[] = {WORD_HISTORY, WORD_UNITS};
    for (unsigned line = 0u; line < lines; ++line) {
        const int32_t end =
            MENU_NAME_X + gfx_measure_text_ink(&font_roboto_text_32, words[k_names[line]]);
        HAC_CHECK(end + NAME_GAP <= MENU_VALUE_X);
        HAC_CHECK(clear(end, top_of(line), MENU_VALUE_X, top_of(line + 1u) - 1));
        HAC_CHECK(!clear(MENU_NAME_X, top_of(line), end, top_of(line + 1u) - 1));
    }
    HAC_CHECK(clear(0, top_of(lines), PANEL_W, PANEL_H));
    HAC_CHECK(clear(0, 0, MENU_MARGIN, PANEL_H));
    HAC_CHECK(clear(PANEL_W - MENU_MARGIN, 0, PANEL_W, PANEL_H));
    HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_value_30, INK_PRIMARY, INK_BACKGROUND));
}

static void check_the_pages(const look_t *look)
{
    for (unsigned i = 0u; i < SCREEN_SENSORS_LINE_COUNT; ++i) {
        check_a_page(look, screen_sensors_lines[i]);
    }
    check_the_units(look, QUANTITY_TEMPERATURE, LOOK_TEMPERATURE);
    check_the_units(look, QUANTITY_PRESSURE, LOOK_PRESSURE);
}

static void the_pages_have_room_in_every_language(void)
{
    in_every_language(check_the_pages);
}

int main(void)
{
    framebuffer_init(&g_one, g_one_pixels, sizeof(g_one_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    framebuffer_init(&g_other, g_other_pixels, sizeof(g_other_pixels), PANEL_W, PANEL_H,
                     PIXFMT_GRAY4);
    HAC_RUN(every_reading_of_the_home_screen_has_a_line);
    HAC_RUN(a_line_leads_to_its_own_sensor);
    HAC_RUN(the_list_has_room_in_every_language);
    HAC_RUN(every_sensor_has_a_way_to_its_history);
    HAC_RUN(every_unit_answers_where_it_is_drawn);
    HAC_RUN(the_pages_have_room_in_every_language);
    return hac_test_summary();
}
