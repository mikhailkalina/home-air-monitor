// SPDX-License-Identifier: Apache-2.0
//
// The page of the look (core/ui/screen_look.h): a picture of each home screen that there is, which
// answers as a whole with its layout and its style, and the one that is chosen in black. And in
// every language: what is written has room, and no character of it is missing. Its header is
// test_menu_header.c's; how it looks, the golden frames' (tests/golden/). Where things stand is
// written here by numbers of this file's own.

#include "ui/screen_look.h"

#include <stdint.h>

#include "config/look.h"
#include "empty_box.h"
#include "fingers.h"
#include "frame/framebuffer.h"
#include "hac_test.h"
#include "pixels.h"
#include "ui/fonts/font_roboto.h"
#include "ui/ink.h"
#include "ui/language.h"
#include "ui/menu_parts.h"

#define PANEL_W 960
#define PANEL_H 540
#define HEADER_H 73
#define BUTTON_W 416
#define BUTTON_H 123
// The home screen on it, in the middle.
#define PICTURE_W 186
#define PICTURE_H 91

static uint8_t g_one_pixels[PANEL_W / 2 * PANEL_H];
static uint8_t g_other_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_one;
static framebuffer_t g_other;

static int32_t left_of(int layout)
{
    return 92 + 432 * layout;
}

static int32_t top_of(int style)
{
    return 128 + 134 * style;
}

static rect_t picture_of(int layout, int style)
{
    return (rect_t){.x = (uint16_t)(left_of(layout) + (BUTTON_W - PICTURE_W) / 2),
                    .y = (uint16_t)(top_of(style) + (BUTTON_H - PICTURE_H) / 2),
                    .w = PICTURE_W,
                    .h = PICTURE_H};
}

static look_t look_of(int layout, int style)
{
    look_t look = look_default();
    look.chosen[LOOK_LAYOUT] = (uint8_t)layout;
    look.chosen[LOOK_STYLE] = (uint8_t)style;
    return look;
}

static bool clear(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    return pixels_clear(&g_one, x0, y0, x1, y1);
}

// Whether `a` chooses this home screen, both its choices.
static bool chooses(const menu_answer_t *a, int layout, int style)
{
    const look_choices_t *c = &a->choices;
    return a->action == MENU_CHOICE && c->count == 2u && c->of[0].item == LOOK_LAYOUT &&
           c->of[0].option == layout && c->of[1].item == LOOK_STYLE && c->of[1].option == style;
}

// Every point under the header.
static void a_picture_answers_as_a_whole_with_two_choices(void)
{
    const look_t look = look_default();
    unsigned wrong = 0u;
    for (int32_t y = HEADER_H; y < PANEL_H; ++y) {
        for (int32_t x = 0; x < PANEL_W; ++x) {
            const menu_answer_t a = screen_look_answer(&look, (uint16_t)x, (uint16_t)y);
            bool right = a.action == MENU_NOTHING;
            for (int i = 0; i < LAYOUT_COUNT * STYLE_COUNT; ++i) {
                const int32_t in_x = x - left_of(i % LAYOUT_COUNT);
                const int32_t in_y = y - top_of(i / LAYOUT_COUNT);
                if (in_x >= 0 && in_x < BUTTON_W && in_y >= 0 && in_y < BUTTON_H) {
                    right = chooses(&a, i % LAYOUT_COUNT, i / LAYOUT_COUNT);
                }
            }
            wrong += right ? 0u : 1u;
        }
    }
    HAC_CHECK_EQ_INT(wrong, 0);
}

// The tests of the other layers tap where fingers.h says.
static void fingers_find_the_pictures(void)
{
    const look_t look = look_default();
    for (int i = 0; i < LAYOUT_COUNT * STYLE_COUNT; ++i) {
        const int layout = i % LAYOUT_COUNT;
        const int style = i / LAYOUT_COUNT;
        const finger_at_t at = on_the_picture((layout_id_t)layout, (style_id_t)style);
        const menu_answer_t a = screen_look_answer(&look, at.x, at.y);
        HAC_CHECK(chooses(&a, layout, style));
    }
}

static void the_chosen_one_alone_is_black(void)
{
    for (int chosen = 0; chosen < LAYOUT_COUNT * STYLE_COUNT; ++chosen) {
        const look_t look = look_of(chosen % LAYOUT_COUNT, chosen / LAYOUT_COUNT);
        screen_look_render(&g_one, &look);
        for (int i = 0; i < LAYOUT_COUNT * STYLE_COUNT; ++i) {
            const int32_t x = left_of(i % LAYOUT_COUNT);
            const int32_t y = top_of(i / LAYOUT_COUNT);
            const uint8_t paper = (i == chosen) ? INK_PRIMARY : INK_BACKGROUND;
            const uint8_t line = (i == chosen) ? INK_PRIMARY : INK_SECONDARY;
            HAC_CHECK(pixels_all(&g_one, line, x + 10, y, x + BUTTON_W - 10, y + 2));
            HAC_CHECK(pixels_all(&g_one, paper, x + 2, y + 10, x + 100, y + BUTTON_H - 10));
        }
    }
}

// Six home screens and six pictures, each the same but for its inks where it is the chosen one.
static void each_home_screen_has_a_picture_of_its_own(void)
{
    const look_t look = look_of(LAYOUT_AIR, STYLE_CARDS);
    const look_t with_another = look_of(LAYOUT_CLIMATE, STYLE_LIST);
    screen_look_render(&g_one, &look);
    screen_look_render(&g_other, &with_another);
    for (int i = 0; i < LAYOUT_COUNT * STYLE_COUNT; ++i) {
        const rect_t picture = picture_of(i % LAYOUT_COUNT, i / LAYOUT_COUNT);
        unsigned turned_over = 0u;
        for (int32_t y = picture.y; y < picture.y + PICTURE_H; ++y) {
            for (int32_t x = picture.x; x < picture.x + PICTURE_W; ++x) {
                turned_over +=
                    framebuffer_get_pixel(&g_one, x, y) + framebuffer_get_pixel(&g_other, x, y) ==
                            INK_PRIMARY + INK_BACKGROUND
                        ? 1u
                        : 0u;
            }
        }
        const bool chosen_in_one = i == 0 || i == LAYOUT_CLIMATE + LAYOUT_COUNT * (int)STYLE_LIST;
        HAC_CHECK_EQ_INT(turned_over, chosen_in_one ? PICTURE_W * PICTURE_H : 0);
        // In `other` the first one is not chosen, and the last is.
        const framebuffer_t *mine = (i == 0) ? &g_other : &g_one;
        for (int j = 0; j < i; ++j) {
            const rect_t before = picture_of(j % LAYOUT_COUNT, j / LAYOUT_COUNT);
            const framebuffer_t *theirs = (j == 0) ? &g_other : &g_one;
            HAC_CHECK(pixels_that_differ(mine, picture, theirs, before) > 100u);
        }
    }
}

// The layouts' names over their columns, the styles' letters before their rows, and nothing beside
// them.
static void check_what_is_written(const look_t *look)
{
    (void)look;
    for (int layout = 0; layout < LAYOUT_COUNT; ++layout) {
        const int32_t x = left_of(layout);
        HAC_CHECK(!clear(x, HEADER_H, x + BUTTON_W, top_of(0)));
        HAC_CHECK(clear(x, HEADER_H, x + 100, top_of(0)));
        HAC_CHECK(clear(x + BUTTON_W - 100, HEADER_H, x + BUTTON_W, top_of(0)));
        HAC_CHECK(clear(x, top_of(0) - 8, x + BUTTON_W, top_of(0)));
    }
    for (int style = 0; style < STYLE_COUNT; ++style) {
        HAC_CHECK(!clear(20, top_of(style) + 40, left_of(0), top_of(style) + 80));
    }
    HAC_CHECK(clear(0, HEADER_H, 20, PANEL_H));
    HAC_CHECK(clear(72, HEADER_H, left_of(0), PANEL_H));
    HAC_CHECK(clear(left_of(0) + BUTTON_W, HEADER_H, left_of(1), PANEL_H));
    HAC_CHECK(clear(left_of(1) + BUTTON_W, HEADER_H, PANEL_W, PANEL_H));
    HAC_CHECK(clear(0, top_of(2) + BUTTON_H, PANEL_W, PANEL_H));
    HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_text_32, INK_PRIMARY, INK_BACKGROUND));
    HAC_CHECK(!has_an_empty_box(&g_one, &font_roboto_text_40, INK_PRIMARY, INK_BACKGROUND));
}

static void what_is_written_has_room_in_every_language(void)
{
    look_t look = look_default();
    for (uint8_t language = 0u; language < LANGUAGE_COUNT; ++language) {
        look.chosen[LOOK_LANGUAGE] = language;
        screen_look_render(&g_one, &look);
        check_what_is_written(&look);
    }
}

int main(void)
{
    framebuffer_init(&g_one, g_one_pixels, sizeof(g_one_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    framebuffer_init(&g_other, g_other_pixels, sizeof(g_other_pixels), PANEL_W, PANEL_H,
                     PIXFMT_GRAY4);
    HAC_RUN(a_picture_answers_as_a_whole_with_two_choices);
    HAC_RUN(fingers_find_the_pictures);
    HAC_RUN(the_chosen_one_alone_is_black);
    HAC_RUN(each_home_screen_has_a_picture_of_its_own);
    HAC_RUN(what_is_written_has_room_in_every_language);
    return hac_test_summary();
}
