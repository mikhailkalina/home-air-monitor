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
#include "ui/view_model.h"

#define PANEL_W 960
#define PANEL_H 540
#define PAPER_PX 5  // between a button's frame and its name

static uint8_t g_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_fb;
static const vm_signs_t k_signs = {.battery = {.percent = "87", .bars = 3u},
                                   .wifi = VM_WIFI_STRONG,
                                   .broker = VM_BROKER_SENT,
                                   .touch = TOUCH_WORKS};

static menu_answer_t answer(uint16_t x, uint16_t y)
{
    const look_t look = look_default();
    return screen_languages_answer(&look, x, y);
}

static menu_answer_t answer_at(finger_at_t at)
{
    return answer(at.x, at.y);
}

static bool all(uint8_t gray, int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    return pixels_all(&g_fb, gray, x0, y0, x1, y1);
}

// Its frame alone, for that is what `on_language()` finds its middle by.
static rect_t button_of(language_id_t language)
{
    const finger_at_t middle = on_language(language);
    return (rect_t){.x = (uint16_t)(middle.x - SCREEN_LANGUAGES_BUTTON_W / 2),
                    .y = (uint16_t)(middle.y - MENU_LINE_H / 2 + MENU_BUTTON_Y),
                    .w = SCREEN_LANGUAGES_BUTTON_W,
                    .h = MENU_BUTTON_H};
}

static void every_language_has_a_button_and_answers_all_over_it(void)
{
    for (unsigned i = 0u; i < LANGUAGE_COUNT; ++i) {
        HAC_CHECK(on_language((language_id_t)i).x != 0u);  // it is there
        const rect_t r = button_of((language_id_t)i);
        const uint16_t xs[] = {r.x, (uint16_t)(r.x + r.w - 1u)};
        const uint16_t ys[] = {r.y, (uint16_t)(r.y + r.h - 1u)};
        for (size_t corner = 0u; corner < 4u; ++corner) {
            const menu_answer_t a = answer(xs[corner % 2u], ys[corner / 2u]);
            HAC_CHECK_EQ_INT(a.action, MENU_CHOICE);
            HAC_CHECK_EQ_INT(a.item, LOOK_LANGUAGE);
            HAC_CHECK_EQ_INT(a.option, i);
        }
    }
}

static void the_chosen_one_alone_is_black_and_each_name_fits(void)
{
    look_t look = look_default();
    for (uint8_t chosen = 0u; chosen < LANGUAGE_COUNT; ++chosen) {
        look.chosen[LOOK_LANGUAGE] = chosen;
        screen_languages_render(&g_fb, &look, &k_signs);
        for (unsigned i = 0u; i < LANGUAGE_COUNT; ++i) {
            const rect_t r = button_of((language_id_t)i);
            const uint8_t paper = (i == chosen) ? INK_PRIMARY : INK_BACKGROUND;
            const int32_t left = r.x + 2;
            const int32_t right = r.x + r.w - 2;
            const int32_t top = r.y + 2;
            const int32_t bottom = r.y + r.h - 2;
            HAC_CHECK(all(paper, left, top, left + PAPER_PX, bottom));
            HAC_CHECK(all(paper, right - PAPER_PX, top, right, bottom));
            HAC_CHECK(!all(paper, left, top, right, bottom));
            const uint8_t frame = (i == chosen) ? INK_PRIMARY : INK_SECONDARY;
            HAC_CHECK(all(frame, r.x, r.y, r.x + r.w, r.y + 2));
        }
    }
}

// Each name is black on white in all looks but one.
static void no_character_of_it_is_missing(void)
{
    look_t look = look_default();
    for (uint8_t chosen = 0u; chosen < LANGUAGE_COUNT; ++chosen) {
        look.chosen[LOOK_LANGUAGE] = chosen;
        screen_languages_render(&g_fb, &look, &k_signs);
        HAC_CHECK(!has_an_empty_box(&g_fb, &font_roboto_text_32, INK_PRIMARY, INK_BACKGROUND));
    }
}

static void beside_the_buttons_is_nothing(void)
{
    HAC_CHECK_EQ_INT(answer(600u, 72u).action, MENU_NOTHING);
    HAC_CHECK_EQ_INT(answer(0u, 100u).action, MENU_NOTHING);
    HAC_CHECK_EQ_INT(answer(PANEL_W - 1, 100u).action, MENU_NOTHING);
    HAC_CHECK_EQ_INT(answer_at(in_menu_line(SCREEN_LANGUAGES_ROWS, 300u)).action, MENU_NOTHING);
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
