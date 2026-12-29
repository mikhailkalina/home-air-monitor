// SPDX-License-Identifier: Apache-2.0
//
// The screens that are lines of text in the middle of the panel, an update's
// (core/ui/screen_firmware_update.h) and an empty cell's (core/ui/screen_battery_empty.h), in
// every language: each line has room, and no character of it is missing; and how far the update's
// bar is filled. How they look is the golden frames' (tests/golden/).

#include <stdbool.h>
#include <stdint.h>

#include "config/look.h"
#include "domain/civil_time.h"
#include "empty_box.h"
#include "frame/framebuffer.h"
#include "hac_test.h"
#include "pixels.h"
#include "ui/fonts/font_roboto.h"
#include "ui/ink.h"
#include "ui/language.h"
#include "ui/screen_battery_empty.h"
#include "ui/screen_firmware_update.h"

#define PANEL_W 960
#define PANEL_H 540
#define MARGIN_X 20
#define TOTAL_BYTES 1450256u
#define SINCE_MS 1798207500000u  // 2026-12-25T14:05:00Z
#define SINCE_TOP 400            // of the panel's rows, what an empty cell's last line has

static uint8_t g_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_fb;

static bool clear(int32_t x0, int32_t x1)
{
    return pixels_clear(&g_fb, x0, 0, x1, PANEL_H);
}

static void check_the_screen(uint8_t language)
{
    const char *name = look_option_name(LOOK_LANGUAGE, language);
    const font_t *fonts[] = {&font_roboto_value_30, &font_roboto_text_40, &font_roboto_written_56};
    hac_test_check(clear(0, MARGIN_X) && clear(PANEL_W - MARGIN_X, PANEL_W), "it fits", name,
                   __LINE__);
    for (size_t i = 0u; i < sizeof(fonts) / sizeof(fonts[0]); ++i) {
        hac_test_check(!has_an_empty_box(&g_fb, fonts[i], INK_PRIMARY, INK_BACKGROUND),
                       "no character is missing", name, __LINE__);
    }
}

static void an_update_can_be_told_in_every_language(void)
{
    for (uint8_t language = 0u; language < LANGUAGE_COUNT; ++language) {
        for (unsigned stage = FIRMWARE_UPDATE_CHECKING; stage <= FIRMWARE_UPDATE_REFUSED; ++stage) {
            const firmware_update_progress_t p = {.stage = (firmware_update_stage_t)stage,
                                                  .written_bytes = TOTAL_BYTES,
                                                  .total_bytes = TOTAL_BYTES};
            screen_firmware_update_render(&g_fb, &p, &languages[language]);
            check_the_screen(language);
        }
    }
}

static void an_empty_cell_can_be_told_in_every_language(void)
{
    const time_zone_t zone = time_zone_eu(120);
    for (uint8_t language = 0u; language < LANGUAGE_COUNT; ++language) {
        screen_battery_empty_render(&g_fb, SINCE_MS, &zone, &languages[language]);
        check_the_screen(language);
        screen_battery_empty_render(&g_fb, 0u, &zone, &languages[language]);  // no time is known
        check_the_screen(language);
        HAC_CHECK(pixels_clear(&g_fb, 0, SINCE_TOP, PANEL_W, PANEL_H));
    }
}

// Where the bar is filled, within its line and the white along it.
#define FILL_X 85
#define FILL_W 790
#define FILL_Y 335
#define FILL_H 28
#define CORNER 10

static void check_the_bar(uint64_t written, uint64_t total, int32_t filled)
{
    const firmware_update_progress_t p = {
        .stage = FIRMWARE_UPDATE_WRITING, .written_bytes = written, .total_bytes = total};
    screen_firmware_update_render(&g_fb, &p, &languages[LANGUAGE_ENGLISH]);
    const int32_t middle = FILL_Y + FILL_H / 2;
    const int32_t end = FILL_X + filled;
    HAC_CHECK(pixels_all(&g_fb, INK_PRIMARY, FILL_X, middle, end, middle + 1));
    HAC_CHECK(pixels_clear(&g_fb, end, FILL_Y, FILL_X + FILL_W, FILL_Y + FILL_H));
    if (filled > 0) {  // round at both ends, and as high as it is to be
        const int32_t x = FILL_X + filled / 2;
        HAC_CHECK(pixels_all(&g_fb, INK_PRIMARY, x, FILL_Y, x + 1, FILL_Y + FILL_H));
        HAC_CHECK(pixels_clear(&g_fb, FILL_X, FILL_Y, FILL_X + 1, FILL_Y + 1));
        HAC_CHECK(pixels_clear(&g_fb, end - 1, FILL_Y, end, FILL_Y + 1));
    }
    // White all around it, then the line, whose corners are round.
    HAC_CHECK(pixels_clear(&g_fb, FILL_X + CORNER, FILL_Y - 3, FILL_X + FILL_W - CORNER, FILL_Y));
    HAC_CHECK(pixels_clear(&g_fb, FILL_X - 3, middle, FILL_X, middle + 1));
    HAC_CHECK(pixels_all(&g_fb, INK_PRIMARY, FILL_X - 5, middle, FILL_X - 3, middle + 1));
}

static void the_bar_is_as_full_as_is_written(void)
{
    static const struct {
        uint8_t percent;
        int32_t filled;
    } k_bars[] = {{0u, 0}, {1u, 7}, {50u, 395}, {99u, 782}, {100u, FILL_W}};
    for (size_t i = 0u; i < sizeof(k_bars) / sizeof(k_bars[0]); ++i) {
        check_the_bar(k_bars[i].percent, 100u, k_bars[i].filled);
    }
    check_the_bar(TOTAL_BYTES, 0u, 0);  // of how much is not known
}

int main(void)
{
    framebuffer_init(&g_fb, g_pixels, sizeof(g_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    HAC_RUN(an_update_can_be_told_in_every_language);
    HAC_RUN(an_empty_cell_can_be_told_in_every_language);
    HAC_RUN(the_bar_is_as_full_as_is_written);
    return hac_test_summary();
}
