// SPDX-License-Identifier: Apache-2.0
//
// The menu (core/ui/screen_menu.h): what is under a finger is what is drawn there. For each
// option the drawing is asked by choosing it, which turns it over: every pixel that does so
// must answer as that option. How it looks is the golden frames' (tests/golden/).

#include "ui/screen_menu.h"

#include <stdint.h>
#include <string.h>

#include "config/look.h"
#include "domain/measurement.h"
#include "fingers.h"
#include "frame/framebuffer.h"
#include "hac_test.h"
#include "ui/fonts/font_dejavu_sans.h"
#include "ui/gfx.h"
#include "ui/ink.h"
#include "ui/screen_home.h"
#include "ui/view_model.h"

#define PANEL_W 960
#define PANEL_H 540
#define MARGIN_Y 6  // of the frame's edges, clear

static uint8_t g_one_pixels[PANEL_W / 2 * PANEL_H];
static uint8_t g_other_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_one;
static framebuffer_t g_other;

static menu_answer_t answer_at(finger_at_t at)
{
    return screen_menu_answer(at.x, at.y);
}

// What the options `a` and `b` of `item` turn over between them.
static bool turned_over(look_item_t item, uint8_t a, uint8_t b, rect_t *changed)
{
    look_t look = look_default();
    look.chosen[item] = a;
    screen_menu_render(&g_one, &look);
    look.chosen[item] = b;
    screen_menu_render(&g_other, &look);
    return framebuffer_diff_dirty_rect(&g_one, &g_other, changed);
}

// The first of two options is drawn at the left end of what they turn over, the second at its
// right end; each answers there, corner by corner, as itself.
static void check_corners(look_item_t item, uint8_t option, const rect_t *r)
{
    const uint16_t xs[] = {r->x, (uint16_t)(r->x + r->w - 1u)};
    const uint16_t ys[] = {r->y, (uint16_t)(r->y + r->h - 1u)};
    for (size_t i = 0u; i < 4u; ++i) {
        const menu_answer_t a = screen_menu_answer(xs[i % 2u], ys[i / 2u]);
        HAC_CHECK_EQ_INT(a.action, MENU_CHOICE);
        HAC_CHECK_EQ_INT(a.item, item);
        HAC_CHECK_EQ_INT(a.option, option);
    }
}

static void every_option_answers_where_it_is_drawn(void)
{
    for (unsigned item = 0u; item < LOOK_ITEM_COUNT; ++item) {
        for (uint8_t option = 1u; option < look_option_count((look_item_t)item); ++option) {
            rect_t both;
            HAC_CHECK(turned_over((look_item_t)item, (uint8_t)(option - 1u), option, &both));
            // Two options side by side, of one width.
            rect_t first = both;
            first.w = SCREEN_MENU_OPTION_W;
            check_corners((look_item_t)item, (uint8_t)(option - 1u), &first);
            rect_t second = both;
            second.x = (uint16_t)(both.x + both.w - SCREEN_MENU_OPTION_W);
            second.w = SCREEN_MENU_OPTION_W;
            check_corners((look_item_t)item, option, &second);
        }
    }
}

// The tests of the other layers tap where fingers.h says.
static void a_tap_in_the_middle_of_an_option_chooses_it(void)
{
    for (unsigned item = 0u; item < LOOK_ITEM_COUNT; ++item) {
        for (uint8_t option = 0u; option < look_option_count((look_item_t)item); ++option) {
            const menu_answer_t a = answer_at(on_option((look_item_t)item, option));
            HAC_CHECK_EQ_INT(a.action, MENU_CHOICE);
            HAC_CHECK_EQ_INT(a.item, item);
            HAC_CHECK_EQ_INT(a.option, option);
        }
        // Past the last one there is nothing.
        const uint8_t none = look_option_count((look_item_t)item);
        HAC_CHECK_EQ_INT(answer_at(on_option((look_item_t)item, none)).action, MENU_NOTHING);
        // Nor is a line's name an option.
        HAC_CHECK_EQ_INT(answer_at(in_menu_line(item, 60u)).action, MENU_NOTHING);
    }
}

static void the_title_closes_it_and_the_last_line_opens_the_diagnostics(void)
{
    HAC_CHECK_EQ_INT(answer_at(on_title()).action, MENU_CLOSE);
    HAC_CHECK_EQ_INT(screen_menu_answer(0u, 0u).action, MENU_CLOSE);
    HAC_CHECK_EQ_INT(screen_menu_answer(PANEL_W - 1, 0u).action, MENU_CLOSE);
    HAC_CHECK_EQ_INT(answer_at(on_diagnostics()).action, MENU_DIAGNOSTICS);
    HAC_CHECK_EQ_INT(answer_at(in_menu_line(LOOK_ITEM_COUNT, PANEL_W - 1)).action,
                     MENU_DIAGNOSTICS);  // the arrow at its end, and the whole line between
    HAC_CHECK_EQ_INT(answer_at(on_a_reading()).action, MENU_NOTHING);
    HAC_CHECK_EQ_INT(screen_menu_answer(PANEL_W - 1, PANEL_H - 1).action, MENU_NOTHING);
}

// The way in is the title, whatever stands beside and under it is not.
static void the_home_screens_title_ends_before_the_time_and_the_readings(void)
{
    const finger_at_t title = on_title();
    HAC_CHECK(screen_home_on_title(title.x, title.y));
    HAC_CHECK(screen_home_on_title(0u, 0u));
    HAC_CHECK(screen_home_on_title(SCREEN_HOME_UPDATED_X - 1, SCREEN_HOME_BAR_RULE_Y));
    HAC_CHECK(!screen_home_on_title(SCREEN_HOME_UPDATED_X, title.y));
    HAC_CHECK(!screen_home_on_title(title.x, 120u));  // the headline's number
    const finger_at_t reading = on_a_reading();
    HAC_CHECK(!screen_home_on_title(reading.x, reading.y));
}

// The options' frames hold what they say: a unit has some white on both sides.
static void every_unit_fits_its_option(void)
{
    const int32_t room = SCREEN_MENU_OPTION_W - 2 * 8;
    for (unsigned i = 0u; i < TEMPERATURE_UNIT_COUNT; ++i) {
        const char *unit = view_model_temperature_unit((temperature_unit_t)i);
        HAC_CHECK(gfx_measure_text_ink(&font_dejavu_sans_32, unit) <= room);
    }
    for (unsigned i = 0u; i < PRESSURE_UNIT_COUNT; ++i) {
        const char *unit = view_model_pressure_unit((pressure_unit_t)i);
        HAC_CHECK(gfx_measure_text_ink(&font_dejavu_sans_32, unit) <= room);
    }
}

static bool clear(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    for (int32_t y = y0; y < y1; ++y) {
        for (int32_t x = x0; x < x1; ++x) {
            if (framebuffer_get_pixel(&g_one, x, y) != INK_BACKGROUND) {
                return false;
            }
        }
    }
    return true;
}

static void nothing_is_drawn_in_the_margins(void)
{
    const look_t look = look_default();
    screen_menu_render(&g_one, &look);
    HAC_CHECK(clear(0, 0, SCREEN_HOME_MARGIN, PANEL_H));
    HAC_CHECK(clear(PANEL_W - SCREEN_HOME_MARGIN, 0, PANEL_W, PANEL_H));
    HAC_CHECK(clear(0, 0, PANEL_W, MARGIN_Y));
    HAC_CHECK(clear(0, SCREEN_HOME_BOTTOM, PANEL_W, PANEL_H));
    // A line's name ends before its options.
    for (unsigned line = 0u; line < LOOK_ITEM_COUNT; ++line) {
        const int32_t y = SCREEN_MENU_FIRST_LINE_Y + (int32_t)line * SCREEN_MENU_LINE_H;
        HAC_CHECK(
            clear(SCREEN_MENU_OPTION_X - 20, y, SCREEN_MENU_OPTION_X, y + SCREEN_MENU_LINE_H - 1));
    }
}

int main(void)
{
    framebuffer_init(&g_one, g_one_pixels, sizeof(g_one_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    framebuffer_init(&g_other, g_other_pixels, sizeof(g_other_pixels), PANEL_W, PANEL_H,
                     PIXFMT_GRAY4);
    HAC_RUN(every_option_answers_where_it_is_drawn);
    HAC_RUN(a_tap_in_the_middle_of_an_option_chooses_it);
    HAC_RUN(the_title_closes_it_and_the_last_line_opens_the_diagnostics);
    HAC_RUN(the_home_screens_title_ends_before_the_time_and_the_readings);
    HAC_RUN(every_unit_fits_its_option);
    HAC_RUN(nothing_is_drawn_in_the_margins);
    return hac_test_summary();
}
