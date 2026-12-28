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
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/ink.h"
#include "ui/screen_home.h"

#define PANEL_W 960
#define PANEL_H 540
// Clear of the frame's edges.
#define MARGIN_X 20
#define MARGIN_Y 6
#define BOTTOM_MARGIN 20

static uint8_t g_one_pixels[PANEL_W / 2 * PANEL_H];
static uint8_t g_other_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_one;
static framebuffer_t g_other;

static menu_answer_t answer_at(finger_at_t at)
{
    return screen_menu_answer(at.x, at.y);
}

// What of the menu's line `line` the options `a` and `b` of `item` change between them.
static bool changed_in_line(unsigned line, look_item_t item, uint8_t a, uint8_t b, rect_t *changed)
{
    look_t look = look_default();
    look.chosen[item] = a;
    screen_menu_render(&g_one, &look);
    look.chosen[item] = b;
    screen_menu_render(&g_other, &look);
    const size_t y = SCREEN_MENU_FIRST_LINE_Y + (size_t)line * SCREEN_MENU_LINE_H;
    framebuffer_t of_one;
    framebuffer_t of_other;
    framebuffer_init(&of_one, g_one_pixels + y * g_one.stride, SCREEN_MENU_LINE_H * g_one.stride,
                     PANEL_W, SCREEN_MENU_LINE_H, PIXFMT_GRAY4);
    framebuffer_init(&of_other, g_other_pixels + y * g_one.stride,
                     SCREEN_MENU_LINE_H * g_one.stride, PANEL_W, SCREEN_MENU_LINE_H, PIXFMT_GRAY4);
    const bool any = framebuffer_diff_dirty_rect(&of_one, &of_other, changed);
    changed->y = (uint16_t)(changed->y + y);
    return any;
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
        const look_item_t kind = (look_item_t)item;
        for (uint8_t right = 1u; right < look_option_count(kind); ++right) {
            const uint8_t left = (uint8_t)(right - 1u);
            rect_t both;
            HAC_CHECK(changed_in_line(item, kind, left, right, &both));
            // Two options side by side, of one width.
            rect_t first = both;
            first.w = SCREEN_MENU_OPTION_W;
            check_corners(kind, left, &first);
            rect_t second = both;
            second.x = (uint16_t)(both.x + both.w - SCREEN_MENU_OPTION_W);
            second.w = SCREEN_MENU_OPTION_W;
            check_corners(kind, right, &second);
        }
    }
}

// Where the picture of a style is: right of the letter in its option.
static rect_t picture_of(uint8_t style)
{
    const finger_at_t middle = on_option(LOOK_STYLE, style);
    return (rect_t){
        .x = (uint16_t)(middle.x - 20u), .y = (uint16_t)(middle.y - 24u), .w = 80u, .h = 48u};
}

// How many pixels the pictures `a` of one frame and `b` of the other differ in.
static unsigned pictures_differ(const framebuffer_t *one, rect_t a, const framebuffer_t *other,
                                rect_t b)
{
    unsigned differ = 0u;
    for (int32_t y = 0; y < a.h; ++y) {
        for (int32_t x = 0; x < a.w; ++x) {
            const uint8_t of_a = framebuffer_get_pixel(one, a.x + x, a.y + y);
            const uint8_t of_b = framebuffer_get_pixel(other, b.x + x, b.y + y);
            differ += (of_a != of_b) ? 1u : 0u;
        }
    }
    return differ;
}

// Beside each letter the layout that is chosen, as that style has it: another picture in each
// style, and another for the other layout where a line or a card of it stands elsewhere, as all
// but the list's do. No other line changes with the layout.
static void a_styles_picture_is_of_the_chosen_layout(void)
{
    for (uint8_t style = 0u; style < STYLE_COUNT; ++style) {
        const rect_t picture = picture_of(style);
        rect_t changed;
        (void)changed_in_line(LOOK_STYLE, LOOK_LAYOUT, LAYOUT_AIR, LAYOUT_CLIMATE, &changed);
        const unsigned differ = pictures_differ(&g_one, picture, &g_other, picture);
        HAC_CHECK((differ > 0u) == (style != STYLE_LIST));
        HAC_CHECK(
            !changed_in_line(LOOK_TEMPERATURE, LOOK_LAYOUT, LAYOUT_AIR, LAYOUT_CLIMATE, &changed));
        HAC_CHECK(
            !changed_in_line(LOOK_PRESSURE, LOOK_LAYOUT, LAYOUT_AIR, LAYOUT_CLIMATE, &changed));
        // The two that are not chosen, which are drawn in the same inks.
        const uint8_t next = (uint8_t)((style + 1u) % STYLE_COUNT);
        const uint8_t last = (uint8_t)((style + 2u) % STYLE_COUNT);
        look_t look = look_default();
        look.chosen[LOOK_STYLE] = style;
        screen_menu_render(&g_one, &look);
        HAC_CHECK(pictures_differ(&g_one, picture_of(next), &g_one, picture_of(last)) > 20u);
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
    HAC_CHECK(screen_home_on_title(265u, 71u));
    HAC_CHECK(!screen_home_on_title(266u, title.y));
    HAC_CHECK(!screen_home_on_title(title.x, 72u));
    // All of the title is in it, and nothing of the arrow before the time.
    HAC_CHECK(SCREEN_HOME_TITLE_X + gfx_measure_text_ink(&font_roboto_text_40, SCREEN_HOME_TITLE) <
              SCREEN_HOME_TITLE_TARGET_W);
    HAC_CHECK(SCREEN_HOME_UPDATED_X > SCREEN_HOME_TITLE_TARGET_W);
    const finger_at_t reading = on_a_reading();
    HAC_CHECK(!screen_home_on_title(reading.x, reading.y));
}

static bool all(uint8_t gray, int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    for (int32_t y = y0; y < y1; ++y) {
        for (int32_t x = x0; x < x1; ++x) {
            if (framebuffer_get_pixel(&g_one, x, y) != gray) {
                return false;
            }
        }
    }
    return true;
}

static bool clear(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    return all(INK_BACKGROUND, x0, y0, x1, y1);
}

// An option's frame holds what it says, which has some paper on every side.
#define FRAME_PX 2
#define PAPER_PX 5
static void what_an_option_says_fits_it(void)
{
    const look_t look = look_default();
    screen_menu_render(&g_one, &look);
    for (unsigned i = 0u; i < LOOK_ITEM_COUNT; ++i) {
        const look_item_t item = (look_item_t)i;
        for (uint8_t option = 0u; option < look_option_count(item); ++option) {
            const int32_t middle = on_option(item, option).x;
            const int32_t left = middle - SCREEN_MENU_OPTION_W / 2 + FRAME_PX;
            const int32_t right = middle + SCREEN_MENU_OPTION_W / 2 - FRAME_PX;
            const int32_t y = on_option(item, option).y;
            const uint8_t paper = (look.chosen[item] == option) ? INK_PRIMARY : INK_BACKGROUND;
            HAC_CHECK(all(paper, left, y - 20, left + PAPER_PX, y + 20));
            HAC_CHECK(all(paper, right - PAPER_PX, y - 20, right, y + 20));
            HAC_CHECK(!all(paper, left, y - 20, right, y + 20));
            if (item == LOOK_STYLE) {  // its letter and its picture
                const int32_t picture = picture_of(option).x;
                HAC_CHECK(all(paper, picture - PAPER_PX, y - 20, picture, y + 20));
            }
        }
    }
}

// `box` with its left top corner at (x, y) of the menu, whatever surrounds it there.
static bool is_at(const framebuffer_t *box, int32_t x, int32_t y)
{
    for (int32_t row = 0; row < box->height; ++row) {
        for (int32_t col = 0; col < box->width; ++col) {
            if (framebuffer_get_pixel(&g_one, x + col, y + row) !=
                framebuffer_get_pixel(box, col, row)) {
                return false;
            }
        }
    }
    return true;
}

// The empty box that stands for a character `font` lacks (ui/gfx.h) is nowhere on the menu.
static bool has_no_empty_box(const font_t *font, uint8_t ink)
{
    static uint8_t pixels[32 * 32];
    framebuffer_t box;
    const uint16_t side = (uint16_t)(font->line_height / 2u);
    HAC_CHECK(font_glyph(font, 0x1u) == NULL);
    framebuffer_init(&box, pixels, sizeof(pixels), (uint16_t)(side - 2u), side, PIXFMT_GRAY4);
    framebuffer_clear(&box, INK_BACKGROUND);
    (void)gfx_draw_text(&box, -1, side, font, "\x01", ink);
    for (int32_t y = 0; y + box.height <= PANEL_H; ++y) {
        for (int32_t x = 0; x + box.width <= PANEL_W; ++x) {
            if (is_at(&box, x, y)) {
                return false;
            }
        }
    }
    return true;
}

// Its fonts have the characters of its words, and only those (apps/tools/font_gen/). Each option
// is black on white in one of two looks at the least.
static void no_character_of_it_is_missing(void)
{
    look_t look = look_default();
    for (uint8_t option = 0u; option < 2u; ++option) {
        for (unsigned item = 0u; item < LOOK_ITEM_COUNT; ++item) {
            look.chosen[item] = option;
        }
        screen_menu_render(&g_one, &look);
        HAC_CHECK(has_no_empty_box(&font_roboto_text_32, INK_PRIMARY));
        HAC_CHECK(has_no_empty_box(&font_roboto_text_40, INK_SECONDARY));
    }
}

static void nothing_is_drawn_in_the_margins(void)
{
    const look_t look = look_default();
    screen_menu_render(&g_one, &look);
    HAC_CHECK(clear(0, 0, MARGIN_X, PANEL_H));
    HAC_CHECK(clear(PANEL_W - MARGIN_X, 0, PANEL_W, PANEL_H));
    HAC_CHECK(clear(0, 0, PANEL_W, MARGIN_Y));
    HAC_CHECK(clear(0, PANEL_H - BOTTOM_MARGIN, PANEL_W, PANEL_H));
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
    HAC_RUN(a_styles_picture_is_of_the_chosen_layout);
    HAC_RUN(a_tap_in_the_middle_of_an_option_chooses_it);
    HAC_RUN(the_title_closes_it_and_the_last_line_opens_the_diagnostics);
    HAC_RUN(the_home_screens_title_ends_before_the_time_and_the_readings);
    HAC_RUN(what_an_option_says_fits_it);
    HAC_RUN(no_character_of_it_is_missing);
    HAC_RUN(nothing_is_drawn_in_the_margins);
    return hac_test_summary();
}
