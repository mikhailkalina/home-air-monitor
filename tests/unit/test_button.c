// SPDX-License-Identifier: Apache-2.0
//
// What there is to tap (core/ui/button.h): one outline with round corners on every screen, turned
// over where it is chosen and faint where it asks for nothing; and the corner's button, on the home
// screen and on the menu's pages the same but for what is in it.

#include "ui/button.h"

#include <stdint.h>

#include "config/look.h"
#include "domain/civil_time.h"
#include "domain/measurement.h"
#include "fingers.h"
#include "frame/framebuffer.h"
#include "hac_test.h"
#include "pixels.h"
#include "ui/home_icons.h"
#include "ui/ink.h"
#include "ui/screen_home.h"
#include "ui/screen_menu.h"
#include "ui/view_model.h"

#define PANEL_W 960
#define PANEL_H 540
#define RADIUS 10
#define LINE_PX 2

static uint8_t g_pixels[PANEL_W / 2 * PANEL_H];
static uint8_t g_menu_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_fb;
static framebuffer_t g_menu;

static bool all(uint8_t gray, int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    return pixels_all(&g_fb, gray, x0, y0, x1, y1);
}

// Straight sides `LINE_PX` thick between the corners, `inside` within them, and at each corner
// nothing of it but what a quarter of a circle leaves.
static void check_a_button(const rect_t *r, uint8_t line, uint8_t inside)
{
    const int32_t right = r->x + r->w;
    const int32_t bottom = r->y + r->h;
    HAC_CHECK(all(line, r->x + RADIUS, r->y, right - RADIUS, r->y + LINE_PX));
    HAC_CHECK(all(line, r->x + RADIUS, bottom - LINE_PX, right - RADIUS, bottom));
    HAC_CHECK(all(line, r->x, r->y + RADIUS, r->x + LINE_PX, bottom - RADIUS));
    HAC_CHECK(all(line, right - LINE_PX, r->y + RADIUS, right, bottom - RADIUS));
    HAC_CHECK(all(inside, r->x + RADIUS, r->y + LINE_PX, right - RADIUS, bottom - LINE_PX));
    HAC_CHECK(all(inside, r->x + LINE_PX, r->y + RADIUS, right - LINE_PX, bottom - RADIUS));
    const int32_t corners[4][2] = {
        {r->x, r->y}, {right - 3, r->y}, {r->x, bottom - 3}, {right - 3, bottom - 3}};
    for (size_t i = 0u; i < 4u; ++i) {
        const int32_t x = corners[i][0];
        const int32_t y = corners[i][1];
        HAC_CHECK(all(INK_BACKGROUND, x, y, x + 3, y + 3));
    }
    // And nothing around it.
    HAC_CHECK(all(INK_BACKGROUND, r->x - 5, r->y - 5, right + 5, r->y));
    HAC_CHECK(all(INK_BACKGROUND, r->x - 5, bottom, right + 5, bottom + 5));
    HAC_CHECK(all(INK_BACKGROUND, r->x - 5, r->y, r->x, bottom));
    HAC_CHECK(all(INK_BACKGROUND, right, r->y, right + 5, bottom));
}

static void a_button_is_an_outline_black_if_chosen_and_faint_if_off(void)
{
    static const struct {
        button_state_t state;
        uint8_t line;
        button_inks_t inks;
    } k_cases[] = {
        {BUTTON_AVAILABLE, INK_SECONDARY, {INK_PRIMARY, INK_SECONDARY, INK_BACKGROUND}},
        {BUTTON_CHOSEN, INK_PRIMARY, {INK_BACKGROUND, INK_BACKGROUND, INK_PRIMARY}},
        {BUTTON_OFF, INK_HOME_FAINT, {INK_HOME_FAINT, INK_HOME_FAINT, INK_BACKGROUND}},
    };
    const rect_t place = {100u, 50u, 157u, 59u};
    for (size_t i = 0u; i < sizeof(k_cases) / sizeof(k_cases[0]); ++i) {
        framebuffer_clear(&g_fb, INK_BACKGROUND);
        const button_inks_t inks = button_draw(&g_fb, &place, k_cases[i].state);
        HAC_CHECK_EQ_INT(inks.ink, k_cases[i].inks.ink);
        HAC_CHECK_EQ_INT(inks.second, k_cases[i].inks.second);
        HAC_CHECK_EQ_INT(inks.paper, k_cases[i].inks.paper);
        check_a_button(&place, k_cases[i].line, k_cases[i].inks.paper);
    }
}

// Its left and its upper edge are its own, and the others the next one's.
static void two_buttons_side_by_side_share_no_column(void)
{
    const rect_t reach = {90u, 463u, 156u, 77u};
    HAC_CHECK(button_reached(&reach, 90u, 463u));
    HAC_CHECK(button_reached(&reach, 245u, 539u));
    HAC_CHECK(!button_reached(&reach, 89u, 463u));
    HAC_CHECK(!button_reached(&reach, 246u, 463u));
    HAC_CHECK(!button_reached(&reach, 90u, 462u));
    HAC_CHECK(!button_reached(&reach, 90u, 540u));
}

// `icon` in the middle of the corner's button on `fb`, to the pixel that a half may be off, and
// nothing beside it there.
static void check_the_corner(const framebuffer_t *fb, const icon_t *icon, uint8_t gray)
{
    const int32_t x = BUTTON_CORNER_X + (BUTTON_CORNER_W - icon->width) / 2;
    const int32_t y = BUTTON_BAR_Y + (BUTTON_BAR_H - icon->height) / 2;
    const int32_t row_bytes = (icon->width + 7) / 8;
    unsigned otherwise = 0u;
    for (int32_t row = BUTTON_BAR_Y + RADIUS; row < BUTTON_BAR_Y + BUTTON_BAR_H - RADIUS; ++row) {
        for (int32_t col = BUTTON_CORNER_X + LINE_PX;
             col < BUTTON_CORNER_X + BUTTON_CORNER_W - LINE_PX; ++col) {
            const int32_t of_x = col - x;
            const int32_t of_y = row - y;
            const bool in = of_x >= 0 && of_x < icon->width && of_y >= 0 && of_y < icon->height &&
                            (icon->bits[of_y * row_bytes + of_x / 8] & (0x80u >> (of_x % 8))) != 0u;
            const uint8_t drawn = framebuffer_get_pixel(fb, col, row);
            otherwise += drawn != (in ? gray : INK_BACKGROUND) ? 1u : 0u;
        }
    }
    HAC_CHECK_EQ_INT(otherwise, 0);
}

// A finger that has opened the menu is on the way back from it: the two are one button, whose
// outline stands still while what is in it turns from stripes into a house.
static void draw_home(touch_status_t touch)
{
    const look_t look = look_default();
    const time_zone_t zone = time_zone_eu(0);
    air_reading_t reading;
    air_reading_init(&reading);
    reading.touch = touch;
    static view_model_t home;
    view_model_build(&home, &reading, 0u, &zone, &look);
    screen_home_render(&g_fb, &home, &look);
}

static void the_corners_button_is_one_on_all_screens(void)
{
    static const screen_menu_view_t k_nothing_to_say;
    const look_t look = look_default();
    draw_home(TOUCH_WORKS);
    screen_menu_render(&g_menu, &look, &k_nothing_to_say);

    const rect_t button = {BUTTON_CORNER_X, BUTTON_BAR_Y, BUTTON_CORNER_W, BUTTON_BAR_H};
    HAC_CHECK(all(INK_SECONDARY, button.x + RADIUS, button.y, button.x + button.w - RADIUS,
                  button.y + LINE_PX));
    check_the_corner(&g_fb, &home_icons.menu, INK_PRIMARY);
    check_the_corner(&g_menu, &home_icons.house, INK_SECONDARY);
    // Above the icons and below them, corners and all.
    const rect_t above = {0u, 0u, BUTTON_CORNER_REACH_W - 5u, 20u};
    const rect_t below = {0u, 53u, BUTTON_CORNER_REACH_W - 5u, 14u};
    HAC_CHECK_EQ_INT(pixels_that_differ(&g_fb, above, &g_menu, above), 0);
    HAC_CHECK_EQ_INT(pixels_that_differ(&g_fb, below, &g_menu, below), 0);
}

// Asleep the device answers no finger, and its one button in the bar says so, outline and all.
static void the_corner_is_faint_while_no_touch_is_answered(void)
{
    draw_home(TOUCH_OFF);
    const int32_t right = BUTTON_CORNER_X + BUTTON_CORNER_W;
    HAC_CHECK(all(INK_HOME_FAINT, BUTTON_CORNER_X + RADIUS, BUTTON_BAR_Y, right - RADIUS,
                  BUTTON_BAR_Y + LINE_PX));
    HAC_CHECK(all(INK_HOME_FAINT, BUTTON_CORNER_X, BUTTON_BAR_Y + RADIUS, BUTTON_CORNER_X + LINE_PX,
                  BUTTON_BAR_Y + BUTTON_BAR_H - RADIUS));
    check_the_corner(&g_fb, &home_icons.menu, INK_HOME_FAINT);
}

static void a_finger_reaches_the_corner_past_its_outline(void)
{
    for (uint16_t y = 0u; y < PANEL_H; ++y) {
        for (uint16_t x = 0u; x < PANEL_W; ++x) {
            if (button_on_corner(x, y) != (x < 100u && y < 72u)) {
                HAC_CHECK(!"the corner answers where it should");
                return;
            }
        }
    }
    const finger_at_t at = on_the_corner();
    HAC_CHECK(button_on_corner(at.x, at.y));
}

int main(void)
{
    framebuffer_init(&g_fb, g_pixels, sizeof(g_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    framebuffer_init(&g_menu, g_menu_pixels, sizeof(g_menu_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    HAC_RUN(a_button_is_an_outline_black_if_chosen_and_faint_if_off);
    HAC_RUN(two_buttons_side_by_side_share_no_column);
    HAC_RUN(the_corners_button_is_one_on_all_screens);
    HAC_RUN(the_corner_is_faint_while_no_touch_is_answered);
    HAC_RUN(a_finger_reaches_the_corner_past_its_outline);
    return hac_test_summary();
}
