// SPDX-License-Identifier: Apache-2.0
//
// The firmware's page (core/ui/screen_firmware.h): its button is there with an offer and answers
// where it is drawn, and without one nothing under the header answers; and in every language, with
// the longest versions there are, whatever it says has room and no character of it is missing. Its
// header is test_menu_header.c's; how it looks, the golden frames' (tests/golden/).

#include "ui/screen_firmware.h"

#include <stddef.h>
#include <stdint.h>

#include "config/look.h"
#include "domain/firmware.h"
#include "empty_box.h"
#include "fingers.h"
#include "frame/framebuffer.h"
#include "hac_test.h"
#include "pixels.h"
#include "ui/firmware_view.h"
#include "ui/fonts/font_roboto.h"
#include "ui/ink.h"
#include "ui/language.h"
#include "ui/menu_parts.h"

#define PANEL_W 960
#define PANEL_H 540
#define LEFT 32
#define RIGHT 928
#define FOOT_REACH_Y 438
#define FOOT_REACH_BOTTOM 528

// As long as ESP-IDF lets one be (esp_app_desc_t), and as wide as git makes them; and the longest
// that is offered.
#define LONGEST_VERSION "phase-6-languages-88-g0b480a1-d"
static const firmware_offer_t k_offer = {.version = "v65535.65535.65535", .bytes = 1748336u};

static uint8_t g_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_fb;

static bool clear(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    return pixels_clear(&g_fb, x0, y0, x1, y1);
}

static void draw(const look_t *look, firmware_news_t news)
{
    const firmware_facts_t facts = {.version = LONGEST_VERSION,
                                    .news = news,
                                    .offer = (news == FIRMWARE_NEWS_OFFER) ? &k_offer : NULL};
    firmware_view_t v;
    firmware_view_build(&v, &facts, language_of(look));
    screen_firmware_render(&g_fb, look, &v);
}

static void its_button_is_there_with_an_offer_alone(void)
{
    const look_t look = look_default();
    for (int offered = 0; offered <= 1; ++offered) {
        draw(&look, (offered != 0) ? FIRMWARE_NEWS_OFFER : FIRMWARE_NEWS_NONE);
        for (uint16_t y = MENU_HEADER_H; y < PANEL_H; ++y) {
            const bool on_it = offered != 0 && y >= FOOT_REACH_Y && y < FOOT_REACH_BOTTOM;
            for (uint16_t x = 10u; x < 950u; x = (uint16_t)(x + 20u)) {
                HAC_CHECK_EQ_INT(screen_firmware_answer(&look, offered != 0, x, y).action,
                                 on_it ? MENU_FIRMWARE_INSTALL : MENU_NOTHING);
            }
        }
        HAC_CHECK(clear(0, FOOT_REACH_Y, PANEL_W, PANEL_H) == (offered == 0));
    }
    HAC_CHECK(pixels_all(&g_fb, INK_SECONDARY, 40, 448, 920, 450));
    HAC_CHECK(pixels_all(&g_fb, INK_SECONDARY, 40, 516, 920, 518));
    const finger_at_t at = on_the_foot();
    HAC_CHECK_EQ_INT(screen_firmware_answer(&look, true, at.x, at.y).action, MENU_FIRMWARE_INSTALL);
}

static void check_the_characters(const char *language)
{
    static const struct {
        const font_t *font;
        uint8_t ink;
    } k_fonts[] = {
        {&font_roboto_text_40, INK_PRIMARY},
        {&font_roboto_text_32, INK_PRIMARY},
        {&font_roboto_value_30, INK_SECONDARY},
    };
    for (size_t i = 0u; i < sizeof(k_fonts) / sizeof(k_fonts[0]); ++i) {
        hac_test_check(!has_an_empty_box(&g_fb, k_fonts[i].font, k_fonts[i].ink, INK_BACKGROUND),
                       "no character is missing", language, __LINE__);
    }
}

static void whatever_there_is_to_say_has_room_in_every_language(void)
{
    look_t look = look_default();
    for (uint8_t language = 0u; language < LANGUAGE_COUNT; ++language) {
        look.chosen[LOOK_LANGUAGE] = language;
        for (int news = FIRMWARE_NEWS_UNKNOWN; news <= FIRMWARE_NEWS_OFFER; ++news) {
            draw(&look, (firmware_news_t)news);
            const char *name = language_of(&look)->name;
            hac_test_check(clear(0, MENU_HEADER_H, LEFT, FOOT_REACH_Y) &&
                               clear(RIGHT, MENU_HEADER_H, PANEL_W, FOOT_REACH_Y),
                           "within the margins", name, __LINE__);
            check_the_characters(name);
        }
    }
}

int main(void)
{
    framebuffer_init(&g_fb, g_pixels, sizeof(g_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    HAC_RUN(its_button_is_there_with_an_offer_alone);
    HAC_RUN(whatever_there_is_to_say_has_room_in_every_language);
    return hac_test_summary();
}
