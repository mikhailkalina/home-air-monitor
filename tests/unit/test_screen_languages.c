// SPDX-License-Identifier: Apache-2.0
//
// The page of the languages (core/ui/screen_languages.h): each has a button, the one that is
// chosen is the black one, and a finger on a button chooses what is written there. Its header is
// test_menu_header.c's; how it looks, the golden frames' (tests/golden/).

#include "ui/screen_languages.h"

#include <stdbool.h>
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
#define PAPER_PX 5    // between a button's frame and its name
#define CORNER_PX 10  // of a button's side, its rounded corner

static uint8_t g_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_fb;

static menu_answer_t answer(uint16_t x, uint16_t y)
{
    const look_t look = look_default();
    return screen_languages_answer(&look, x, y);
}

static bool all(uint8_t gray, int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    return pixels_all(&g_fb, gray, x0, y0, x1, y1);
}

static void every_language_has_a_button_and_answers_all_over_it(void)
{
    for (unsigned i = 0u; i < LANGUAGE_COUNT; ++i) {
        const rect_t r = screen_languages_place((language_id_t)i);
        HAC_CHECK(r.w != 0u);  // it is there
        const uint16_t xs[] = {r.x, (uint16_t)(r.x + r.w - 1u)};
        const uint16_t ys[] = {r.y, (uint16_t)(r.y + r.h - 1u)};
        for (size_t corner = 0u; corner < 4u; ++corner) {
            const menu_answer_t a = answer(xs[corner % 2u], ys[corner / 2u]);
            HAC_CHECK_EQ_INT(a.action, MENU_CHOICE);
            HAC_CHECK_EQ_INT(a.choices.count, 1);
            HAC_CHECK_EQ_INT(a.choices.of[0].item, LOOK_LANGUAGE);
            HAC_CHECK_EQ_INT(a.choices.of[0].option, i);
        }
        // The tests of the other layers tap where fingers.h says.
        const finger_at_t at = on_language((language_id_t)i);
        HAC_CHECK_EQ_INT(answer(at.x, at.y).choices.of[0].option, i);
    }
}

static void the_chosen_one_alone_is_black_and_each_name_fits(void)
{
    look_t look = look_default();
    for (uint8_t chosen = 0u; chosen < LANGUAGE_COUNT; ++chosen) {
        look.chosen[LOOK_LANGUAGE] = chosen;
        screen_languages_render(&g_fb, &look);
        for (unsigned i = 0u; i < LANGUAGE_COUNT; ++i) {
            const rect_t r = screen_languages_place((language_id_t)i);
            const uint8_t paper = (i == chosen) ? INK_PRIMARY : INK_BACKGROUND;
            const int32_t left = r.x + 2;
            const int32_t right = r.x + r.w - 2;
            const int32_t top = r.y + CORNER_PX;
            const int32_t bottom = r.y + r.h - CORNER_PX;
            HAC_CHECK(all(paper, left, top, left + PAPER_PX, bottom));
            HAC_CHECK(all(paper, right - PAPER_PX, top, right, bottom));
            HAC_CHECK(!all(paper, left, top, right, bottom));
            const uint8_t frame = (i == chosen) ? INK_PRIMARY : INK_SECONDARY;
            HAC_CHECK(all(frame, r.x + CORNER_PX, r.y, r.x + r.w - CORNER_PX, r.y + 2));
        }
    }
}

// Each name is black on white in all looks but one.
static void no_character_of_it_is_missing(void)
{
    look_t look = look_default();
    for (uint8_t chosen = 0u; chosen < LANGUAGE_COUNT; ++chosen) {
        look.chosen[LOOK_LANGUAGE] = chosen;
        screen_languages_render(&g_fb, &look);
        HAC_CHECK(!has_an_empty_box(&g_fb, &font_roboto_text_32, INK_PRIMARY, INK_BACKGROUND));
    }
}

static void beside_the_buttons_is_nothing(void)
{
    HAC_CHECK_EQ_INT(answer(600u, 72u).action, MENU_NOTHING);
    HAC_CHECK_EQ_INT(answer(0u, 100u).action, MENU_NOTHING);
    HAC_CHECK_EQ_INT(answer(PANEL_W - 1, 100u).action, MENU_NOTHING);
    HAC_CHECK_EQ_INT(answer(300u, 73u + 5u * 77u).action, MENU_NOTHING);  // under the last row
    HAC_CHECK_EQ_INT(answer(300u, PANEL_H - 1).action, MENU_NOTHING);
}

int main(void)
{
    framebuffer_init(&g_fb, g_pixels, sizeof(g_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    HAC_RUN(every_language_has_a_button_and_answers_all_over_it);
    HAC_RUN(the_chosen_one_alone_is_black_and_each_name_fits);
    HAC_RUN(no_character_of_it_is_missing);
    HAC_RUN(beside_the_buttons_is_nothing);
    return hac_test_summary();
}
