// SPDX-License-Identifier: Apache-2.0
//
// The page of the look (core/ui/screen_look.h): what is under a finger is what is drawn there. For
// each option the drawing is asked by choosing it, which turns it over: every pixel that does so
// must answer as that option. And in every language: what is written has room, and no
// character of it is missing. Its header is test_menu_header.c's; how it looks, the golden
// frames' (tests/golden/).

#include "ui/screen_look.h"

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
#include "ui/screen_menu.h"
#include "ui/view_model.h"

#define PANEL_W 960
#define PANEL_H 540
#define LINE_COUNT ((unsigned)LOOK_LANGUAGE)  // a line for each choice but the language

static uint8_t g_one_pixels[PANEL_W / 2 * PANEL_H];
static uint8_t g_other_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_one;
static framebuffer_t g_other;
static const vm_signs_t k_signs = {.battery = {.percent = "87", .bars = 3u},
                                   .wifi = VM_WIFI_STRONG,
                                   .broker = VM_BROKER_SENT,
                                   .touch = TOUCH_WORKS};
static look_t g_english;  // the default

static menu_answer_t answer_at(finger_at_t at)
{
    return screen_look_answer(&g_english, at.x, at.y);
}

// What of the page's line `line` the options `a` and `b` of `item` change between them.
static bool changed_in_line(unsigned line, look_item_t item, uint8_t a, uint8_t b, rect_t *changed)
{
    look_t look = look_default();
    look.chosen[item] = a;
    screen_look_render(&g_one, &look, &k_signs);
    look.chosen[item] = b;
    screen_look_render(&g_other, &look, &k_signs);
    const size_t y = MENU_FIRST_LINE_Y + (size_t)line * MENU_LINE_H;
    framebuffer_t of_one;
    framebuffer_t of_other;
    framebuffer_init(&of_one, g_one_pixels + y * g_one.stride, MENU_LINE_H * g_one.stride, PANEL_W,
                     MENU_LINE_H, PIXFMT_GRAY4);
    framebuffer_init(&of_other, g_other_pixels + y * g_one.stride, MENU_LINE_H * g_one.stride,
                     PANEL_W, MENU_LINE_H, PIXFMT_GRAY4);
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
        const menu_answer_t a = screen_look_answer(&g_english, xs[i % 2u], ys[i / 2u]);
        HAC_CHECK_EQ_INT(a.action, MENU_CHOICE);
        HAC_CHECK_EQ_INT(a.item, item);
        HAC_CHECK_EQ_INT(a.option, option);
    }
}

static void every_option_answers_where_it_is_drawn(void)
{
    for (unsigned item = 0u; item < LINE_COUNT; ++item) {
        const look_item_t kind = (look_item_t)item;
        for (uint8_t right = 1u; right < look_option_count(kind); ++right) {
            const uint8_t left = (uint8_t)(right - 1u);
            rect_t both;
            HAC_CHECK(changed_in_line(item, kind, left, right, &both));
            // Two options side by side, of one width.
            rect_t first = both;
            first.w = SCREEN_LOOK_OPTION_W;
            check_corners(kind, left, &first);
            rect_t second = both;
            second.x = (uint16_t)(both.x + both.w - SCREEN_LOOK_OPTION_W);
            second.w = SCREEN_LOOK_OPTION_W;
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

// Beside each letter the layout that is chosen, as that style has it: another picture in each
// style, and another for the other layout where a line or a card of it stands elsewhere, as all
// but the list's do. No other line changes with the layout.
static void a_styles_picture_is_of_the_chosen_layout(void)
{
    for (uint8_t style = 0u; style < STYLE_COUNT; ++style) {
        const rect_t picture = picture_of(style);
        rect_t changed;
        (void)changed_in_line(LOOK_STYLE, LOOK_LAYOUT, LAYOUT_AIR, LAYOUT_CLIMATE, &changed);
        const unsigned differ = pixels_that_differ(&g_one, picture, &g_other, picture);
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
        screen_look_render(&g_one, &look, &k_signs);
        HAC_CHECK(pixels_that_differ(&g_one, picture_of(next), &g_one, picture_of(last)) > 20u);
    }
}

// The tests of the other layers tap where fingers.h says.
static void a_tap_in_the_middle_of_an_option_chooses_it(void)
{
    for (unsigned item = 0u; item < LINE_COUNT; ++item) {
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
    HAC_CHECK_EQ_INT(answer_at(in_menu_line(LINE_COUNT, 366u)).action, MENU_NOTHING);
}

static bool all(uint8_t gray, int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    return pixels_all(&g_one, gray, x0, y0, x1, y1);
}

static bool clear(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    return all(INK_BACKGROUND, x0, y0, x1, y1);
}

static void in_every_language(void (*check)(const look_t *look))
{
    look_t look = look_default();
    for (uint8_t language = 0u; language < LANGUAGE_COUNT; ++language) {
        look.chosen[LOOK_LANGUAGE] = language;
        screen_look_render(&g_one, &look, &k_signs);
        check(&look);
    }
}

// An option's frame holds what it says, which has some paper on every side.
#define FRAME_PX 2
#define PAPER_PX 5
static void check_what_the_options_say(const look_t *look)
{
    for (unsigned i = 0u; i < LINE_COUNT; ++i) {
        const look_item_t item = (look_item_t)i;
        for (uint8_t option = 0u; option < look_option_count(item); ++option) {
            const int32_t middle = on_option(item, option).x;
            const int32_t left = middle - SCREEN_LOOK_OPTION_W / 2 + FRAME_PX;
            const int32_t right = middle + SCREEN_LOOK_OPTION_W / 2 - FRAME_PX;
            const int32_t y = on_option(item, option).y;
            const uint8_t paper = (look->chosen[item] == option) ? INK_PRIMARY : INK_BACKGROUND;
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

static void what_an_option_says_fits_it(void)
{
    in_every_language(check_what_the_options_say);
}

// Each option is black on white in one of two looks at the least.
static void check_its_characters(const look_t *look)
{
    look_t other = *look;
    for (uint8_t option = 0u; option < 2u; ++option) {
        for (unsigned item = 0u; item < LINE_COUNT; ++item) {
            other.chosen[item] = option;
        }
        screen_look_render(&g_one, &other, &k_signs);
        HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_text_32, INK_PRIMARY, INK_BACKGROUND));
        HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_text_40, INK_PRIMARY, INK_BACKGROUND));
    }
}

static void no_character_of_it_is_missing(void)
{
    in_every_language(check_its_characters);
}

// A line's name ends before its options, and nothing is in the panel's margins or under the last
// line.
static void check_the_margins(const look_t *look)
{
    (void)look;
    for (unsigned line = 0u; line < LINE_COUNT; ++line) {
        const int32_t y = MENU_FIRST_LINE_Y + (int32_t)line * MENU_LINE_H;
        HAC_CHECK(clear(MENU_VALUE_X - 20, y, MENU_VALUE_X, y + MENU_LINE_H - 1));
        HAC_CHECK(!clear(MENU_MARGIN, y, MENU_NAME_X - 10, y + MENU_LINE_H - 1));  // its picture
        HAC_CHECK(!clear(MENU_NAME_X, y, MENU_NAME_X + 30, y + MENU_LINE_H - 1));
    }
    HAC_CHECK(clear(0, 0, MENU_MARGIN, PANEL_H));
    HAC_CHECK(clear(PANEL_W - MENU_MARGIN, 0, PANEL_W, PANEL_H));
    HAC_CHECK(clear(0, MENU_FIRST_LINE_Y + (int32_t)LINE_COUNT * MENU_LINE_H, PANEL_W, PANEL_H));
}

static void nothing_is_drawn_in_the_margins(void)
{
    in_every_language(check_the_margins);
}

int main(void)
{
    framebuffer_init(&g_one, g_one_pixels, sizeof(g_one_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    framebuffer_init(&g_other, g_other_pixels, sizeof(g_other_pixels), PANEL_W, PANEL_H,
                     PIXFMT_GRAY4);
    g_english = look_default();
    HAC_RUN(every_option_answers_where_it_is_drawn);
    HAC_RUN(a_styles_picture_is_of_the_chosen_layout);
    HAC_RUN(a_tap_in_the_middle_of_an_option_chooses_it);
    HAC_RUN(what_an_option_says_fits_it);
    HAC_RUN(no_character_of_it_is_missing);
    HAC_RUN(nothing_is_drawn_in_the_margins);
    return hac_test_summary();
}
