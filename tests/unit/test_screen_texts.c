// SPDX-License-Identifier: Apache-2.0
//
// The screens that are lines of text in the middle of the panel, an update's
// (core/ui/screen_firmware_update.h) and an empty cell's (core/ui/screen_battery_empty.h), in
// every language: each line has room, and no character of it is missing. How they look is the
// golden frames' (tests/golden/).

#include <stdbool.h>
#include <stdint.h>

#include "config/look.h"
#include "domain/civil_time.h"
#include "empty_box.h"
#include "frame/framebuffer.h"
#include "hac_test.h"
#include "ui/fonts/font_dejavu_sans.h"
#include "ui/ink.h"
#include "ui/language.h"
#include "ui/screen_battery_empty.h"
#include "ui/screen_firmware_update.h"

#define PANEL_W 960
#define PANEL_H 540
#define MARGIN_X 20
#define TOTAL_BYTES 1450256u
#define SINCE_MS 1798207500000u  // 2026-12-25T14:05:00Z

static uint8_t g_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_fb;

static bool clear(int32_t x0, int32_t x1)
{
    for (int32_t y = 0; y < PANEL_H; ++y) {
        for (int32_t x = x0; x < x1; ++x) {
            if (framebuffer_get_pixel(&g_fb, x, y) != INK_BACKGROUND) {
                return false;
            }
        }
    }
    return true;
}

static void check_the_screen(uint8_t language)
{
    const char *name = look_option_name(LOOK_LANGUAGE, language);
    const font_t *fonts[] = {&font_dejavu_sans_32, &font_dejavu_sans_48};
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
    }
}

int main(void)
{
    framebuffer_init(&g_fb, g_pixels, sizeof(g_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    HAC_RUN(an_update_can_be_told_in_every_language);
    HAC_RUN(an_empty_cell_can_be_told_in_every_language);
    return hac_test_summary();
}
