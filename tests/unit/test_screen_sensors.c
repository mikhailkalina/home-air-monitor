// SPDX-License-Identifier: Apache-2.0
//
// The page "Sensors" (core/ui/screen_sensors.h): a tile for each reading, which says it as the home
// screen does and leads to its history, and the units under them, which answer where they are
// drawn. And in every language: what is written has room, and no character of it is missing. Its
// header is test_menu_header.c's; how it looks, the golden frames' (tests/golden/). Where things
// stand is written here by numbers of this file's own.

#include "ui/screen_sensors.h"

#include <stdint.h>

#include "config/look.h"
#include "domain/civil_time.h"
#include "domain/measurement.h"
#include "empty_box.h"
#include "fingers.h"
#include "frame/framebuffer.h"
#include "hac_test.h"
#include "pixels.h"
#include "ui/fonts/font_roboto.h"
#include "ui/home_icons.h"
#include "ui/icon.h"
#include "ui/ink.h"
#include "ui/language.h"
#include "ui/menu_parts.h"
#include "ui/view_model.h"

#define PANEL_W 960
#define PANEL_H 540
#define HEADER_H 73
#define NOW_MS 60000u

static uint8_t g_one_pixels[PANEL_W / 2 * PANEL_H];
static uint8_t g_other_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_one;
static framebuffer_t g_other;

// The tiles, each with what answers around it: with no gap between them.
static const struct {
    quantity_t quantity;
    rect_t place;
    rect_t reach;
} k_tiles[] = {
    {QUANTITY_CO2, {20u, 86u, 452u, 119u}, {12u, 80u, 468u, 132u}},
    {QUANTITY_IAQ, {488u, 86u, 452u, 119u}, {480u, 80u, 468u, 132u}},
    {QUANTITY_TEMPERATURE, {20u, 218u, 296u, 119u}, {12u, 212u, 312u, 132u}},
    {QUANTITY_HUMIDITY, {332u, 218u, 296u, 119u}, {324u, 212u, 312u, 132u}},
    {QUANTITY_PRESSURE, {644u, 218u, 296u, 119u}, {636u, 212u, 312u, 132u}},
};
#define TILES (sizeof(k_tiles) / sizeof(k_tiles[0]))

static const struct {
    look_item_t item;
    uint16_t y;
    uint16_t reach_y;
} k_units[] = {{LOOK_TEMPERATURE, 371u, 362u}, {LOOK_PRESSURE, 454u, 445u}};
#define UNITS (sizeof(k_units) / sizeof(k_units[0]))

static bool clear(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    return pixels_clear(&g_one, x0, y0, x1, y1);
}

static bool within(const rect_t *r, int32_t x, int32_t y)
{
    return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h;
}

static measurement_f32_t measured(float value)
{
    return (measurement_f32_t){.value = value, .status = VAL_OK, .ts_ms = NOW_MS};
}

// The widest that each may say.
static air_reading_t a_full_reading(void)
{
    air_reading_t r;
    air_reading_init(&r);
    r.air.co2_ppm = measured(40000.0f);
    r.air.iaq = measured(500.0f);
    r.air.temperature_c = measured(-38.8f);
    r.air.humidity_rh = measured(100.0f);
    r.air.pressure_hpa = measured(1088.8f);
    return r;
}

static void draw(framebuffer_t *fb, const air_reading_t *reading, const look_t *look)
{
    static view_model_t vm;
    const time_zone_t utc = time_zone_fixed(0);
    view_model_build(&vm, reading, NOW_MS, &utc, look);
    screen_sensors_render(fb, look, &vm);
}

// --- what answers ------------------------------------------------------------------------

static bool answers_right(const menu_answer_t *a, int32_t x, int32_t y)
{
    for (size_t i = 0u; i < TILES; ++i) {
        if (within(&k_tiles[i].reach, x, y)) {
            return a->action == MENU_HISTORY && a->quantity == k_tiles[i].quantity;
        }
    }
    for (size_t i = 0u; i < UNITS; ++i) {
        for (uint8_t option = 0u; option < look_option_count(k_units[i].item); ++option) {
            const rect_t reach = {(uint16_t)(284u + 165u * option), k_units[i].reach_y, 165u, 83u};
            if (within(&reach, x, y)) {
                return a->action == MENU_CHOICE && a->choices.count == 1u &&
                       a->choices.of[0].item == k_units[i].item &&
                       a->choices.of[0].option == option;
            }
        }
    }
    return a->action == MENU_NOTHING;
}

// Every point under the header.
static void a_reading_leads_to_its_history_and_a_unit_is_chosen(void)
{
    const look_t look = look_default();
    unsigned wrong = 0u;
    for (int32_t y = HEADER_H; y < PANEL_H; ++y) {
        for (int32_t x = 0; x < PANEL_W; ++x) {
            const menu_answer_t a = screen_sensors_answer(&look, (uint16_t)x, (uint16_t)y);
            wrong += answers_right(&a, x, y) ? 0u : 1u;
        }
    }
    HAC_CHECK_EQ_INT(wrong, 0);
}

// The tests of the other layers tap where fingers.h says.
static void fingers_find_them(void)
{
    const look_t look = look_default();
    for (size_t i = 0u; i < TILES; ++i) {
        const finger_at_t at = on_the_sensor(k_tiles[i].quantity);
        const menu_answer_t a = screen_sensors_answer(&look, at.x, at.y);
        HAC_CHECK_EQ_INT(a.action, MENU_HISTORY);
        HAC_CHECK_EQ_INT(a.quantity, k_tiles[i].quantity);
    }
    for (size_t i = 0u; i < UNITS; ++i) {
        for (uint8_t option = 0u; option < look_option_count(k_units[i].item); ++option) {
            const finger_at_t at = on_a_unit(k_units[i].item, option);
            const menu_answer_t a = screen_sensors_answer(&look, at.x, at.y);
            HAC_CHECK_EQ_INT(a.action, MENU_CHOICE);
            HAC_CHECK_EQ_INT(a.choices.of[0].item, k_units[i].item);
            HAC_CHECK_EQ_INT(a.choices.of[0].option, option);
        }
    }
}

// --- the units ---------------------------------------------------------------------------

static void the_unit_that_is_chosen_is_black(void)
{
    const air_reading_t reading = a_full_reading();
    for (size_t i = 0u; i < UNITS; ++i) {
        const uint8_t options = look_option_count(k_units[i].item);
        for (uint8_t chosen = 0u; chosen < options; ++chosen) {
            look_t look = look_default();
            look.chosen[k_units[i].item] = chosen;
            draw(&g_one, &reading, &look);
            for (uint8_t option = 0u; option < options; ++option) {
                const int32_t x = 288 + 165 * option;
                const uint8_t paper = (option == chosen) ? INK_PRIMARY : INK_BACKGROUND;
                HAC_CHECK(
                    pixels_all(&g_one, paper, x + 2, k_units[i].y + 10, x + 10, k_units[i].y + 55));
                HAC_CHECK(pixels_all(&g_one, paper, x + 147, k_units[i].y + 10, x + 155,
                                     k_units[i].y + 55));
                HAC_CHECK(!pixels_all(&g_one, paper, x + 10, k_units[i].y + 10, x + 147,
                                      k_units[i].y + 55));
            }
        }
    }
}

// Where the value of a tile is: under its name.
static rect_t value_of(size_t tile)
{
    const rect_t *place = &k_tiles[tile].place;
    return (rect_t){.x = (uint16_t)(place->x + 66u),
                    .y = (uint16_t)(place->y + 62u),
                    .w = (uint16_t)(place->w - 70u),
                    .h = 44u};
}

static bool same_value(size_t tile)
{
    const rect_t place = value_of(tile);
    return pixels_that_differ(&g_one, place, &g_other, place) == 0u;
}

static void a_choice_shows_at_once_in_the_reading_above_it(void)
{
    const air_reading_t reading = a_full_reading();
    look_t look = look_default();
    draw(&g_one, &reading, &look);
    look.chosen[LOOK_TEMPERATURE] = TEMPERATURE_FAHRENHEIT;
    draw(&g_other, &reading, &look);
    for (size_t i = 0u; i < TILES; ++i) {
        HAC_CHECK(same_value(i) == (k_tiles[i].quantity != QUANTITY_TEMPERATURE));
    }
}

// --- the readings ------------------------------------------------------------------------

// Whether nothing but `icon` begins the value of `tile`.
static bool shows(size_t tile, const icon_t *icon)
{
    const rect_t place = value_of(tile);
    framebuffer_clear(&g_other, INK_BACKGROUND);
    icon_draw(&g_other, place.x, k_tiles[tile].place.y + 82, icon, INK_SECONDARY);
    return same_value(tile);
}

static void where_there_is_no_number_is_why(void)
{
    static const value_status_t k_none[] = {VAL_UNAVAILABLE, VAL_WARMUP, VAL_ERROR};
    const look_t look = look_default();
    for (size_t i = 0u; i < sizeof(k_none) / sizeof(k_none[0]); ++i) {
        air_reading_t reading = a_full_reading();
        reading.air.co2_ppm.status = k_none[i];
        reading.air.humidity_rh.status = k_none[i];
        draw(&g_one, &reading, &look);
        HAC_CHECK(shows(0u, &home_icons.state_34[k_none[i]]));
        HAC_CHECK(shows(3u, &home_icons.state_34[k_none[i]]));
    }
}

// An old number has its clock after it, and one that its source has not calibrated yet its mark.
static void a_number_not_to_be_taken_as_it_stands_is_marked(void)
{
    const look_t look = look_default();
    air_reading_t reading = a_full_reading();
    draw(&g_other, &reading, &look);
    reading.air.co2_ppm.status = VAL_STALE;
    reading.air.iaq.accuracy = ACC_LOW;
    draw(&g_one, &reading, &look);
    for (size_t i = 0u; i < TILES; ++i) {
        const bool marked =
            k_tiles[i].quantity == QUANTITY_CO2 || k_tiles[i].quantity == QUANTITY_IAQ;
        HAC_CHECK(same_value(i) == !marked);
    }
}

// --- room --------------------------------------------------------------------------------

static void check_the_tiles(void)
{
    for (size_t i = 0u; i < TILES; ++i) {
        const rect_t *p = &k_tiles[i].place;
        const int32_t right = p->x + p->w;
        HAC_CHECK(clear(p->x + 3, p->y + 10, p->x + 12, p->y + p->h - 10));
        HAC_CHECK(!clear(p->x + 12, p->y + 18, p->x + 60, p->y + 54));   // its picture
        HAC_CHECK(!clear(p->x + 66, p->y + 18, right - 10, p->y + 54));  // its name
        HAC_CHECK(!clear(p->x + 66, p->y + 66, right - 10, p->y + 98));  // and its number
        HAC_CHECK(clear(right - 10, p->y + 10, right - 3, p->y + p->h - 10));
        HAC_CHECK(clear(p->x + 12, p->y + 104, right - 12, p->y + p->h - 3));
    }
}

static void check_the_page(const look_t *look)
{
    (void)look;
    check_the_tiles();
    for (size_t i = 0u; i < UNITS; ++i) {  // a row's name ends before its buttons
        HAC_CHECK(!clear(20, k_units[i].y, 60, k_units[i].y + 65));
        HAC_CHECK(!clear(70, k_units[i].y, 110, k_units[i].y + 65));
        HAC_CHECK(clear(276, k_units[i].y, 288, k_units[i].y + 65));
    }
    HAC_CHECK(clear(0, HEADER_H, 20, PANEL_H));
    HAC_CHECK(clear(PANEL_W - 20, HEADER_H, PANEL_W, PANEL_H));
    HAC_CHECK(clear(0, 519, PANEL_W, PANEL_H));
    HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_text_32, INK_PRIMARY, INK_BACKGROUND));
    HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_text_32, INK_BACKGROUND, INK_PRIMARY));
    HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_value_30, INK_SECONDARY, INK_BACKGROUND));
    HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_unit_30, INK_SECONDARY, INK_BACKGROUND));
}

// With the longest numbers that there are, in the longest unit of each.
static void what_is_written_has_room_in_every_language(void)
{
    const air_reading_t reading = a_full_reading();
    look_t look = look_default();
    look.chosen[LOOK_PRESSURE] = PRESSURE_MMHG;
    for (uint8_t language = 0u; language < LANGUAGE_COUNT; ++language) {
        look.chosen[LOOK_LANGUAGE] = language;
        draw(&g_one, &reading, &look);
        check_the_page(&look);
    }
}

int main(void)
{
    framebuffer_init(&g_one, g_one_pixels, sizeof(g_one_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    framebuffer_init(&g_other, g_other_pixels, sizeof(g_other_pixels), PANEL_W, PANEL_H,
                     PIXFMT_GRAY4);
    HAC_RUN(a_reading_leads_to_its_history_and_a_unit_is_chosen);
    HAC_RUN(fingers_find_them);
    HAC_RUN(the_unit_that_is_chosen_is_black);
    HAC_RUN(a_choice_shows_at_once_in_the_reading_above_it);
    HAC_RUN(where_there_is_no_number_is_why);
    HAC_RUN(a_number_not_to_be_taken_as_it_stands_is_marked);
    HAC_RUN(what_is_written_has_room_in_every_language);
    return hac_test_summary();
}
