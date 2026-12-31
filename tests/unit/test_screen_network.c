// SPDX-License-Identifier: Apache-2.0
//
// The network's page and its setup from a phone (core/ui/screen_network.h): what is under a finger
// is what is drawn there; the code is the one of what stands beside it, with white enough around
// it for a camera; and in every language, whatever there is to say has room and no character of it
// is missing. Their headers are test_menu_header.c's; how they look, the golden frames'
// (tests/golden/).

#include "ui/screen_network.h"

#include <stddef.h>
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
#include "ui/network_view.h"
#include "ui/qr_code.h"

#define PANEL_W 960
#define PANEL_H 540
#define LEFT 32
#define RIGHT 928
#define NAME_X 200
#define CODE_PX (QR_CODE_MODULES * SCREEN_NETWORK_MODULE_PX)
#define QUIET_PX (QR_CODE_QUIET_MODULES * SCREEN_NETWORK_MODULE_PX)

static uint8_t g_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_fb;

static bool clear(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    return pixels_clear(&g_fb, x0, y0, x1, y1);
}

static network_setup_t open_one(void)
{
    // As wide as its name and its password can be.
    return (network_setup_t){.state = NETWORK_SETUP_OPEN,
                             .name = "HomeAir-DDDD",
                             .password = "88888888",
                             .address = "192.168.4.1"};
}

static void draw(const look_t *look, const network_facts_t *facts, link_status_t link)
{
    network_view_t v;
    network_view_build(&v, facts, link, language_of(look));
    screen_network_render(&g_fb, look, &v);
}

// --- what is under a finger --------------------------------------------------------------

typedef menu_answer_t (*answer_fn)(uint16_t x, uint16_t y);

static menu_answer_t of_the_page(uint16_t x, uint16_t y)
{
    const look_t look = look_default();
    return screen_network_answer(&look, x, y);
}

static menu_answer_t of_the_open_setup(uint16_t x, uint16_t y)
{
    const look_t look = look_default();
    return screen_network_setup_answer(&look, NETWORK_SETUP_OPEN, x, y);
}

// Under the header one button, over the whole width, and nothing else.
static void check_the_button(answer_fn answer, menu_action_t action)
{
    for (uint16_t y = MENU_HEADER_H; y < PANEL_H; ++y) {
        const bool in_its_row = y >= 438u && y < 528u;
        for (uint16_t x = 10u; x < 950u; x = (uint16_t)(x + 20u)) {
            HAC_CHECK_EQ_INT(answer(x, y).action, in_its_row ? action : MENU_NOTHING);
        }
    }
    HAC_CHECK(pixels_all(&g_fb, INK_SECONDARY, 40, 448, 920, 450));
    HAC_CHECK(pixels_all(&g_fb, INK_SECONDARY, 40, 516, 920, 518));
    const finger_at_t at = on_the_foot();
    HAC_CHECK_EQ_INT(answer(at.x, at.y).action, action);
}

static void each_page_has_one_button(void)
{
    const look_t look = look_default();
    const network_facts_t none = {.wifi = NETWORK_WIFI_NOT_SET_UP};
    draw(&look, &none, LINK_OFF);
    check_the_button(of_the_page, MENU_NETWORK_SETUP);
    const network_setup_t setup = open_one();
    screen_network_setup_render(&g_fb, &look, &setup);
    check_the_button(of_the_open_setup, MENU_NETWORK);
}

static void the_setup_can_be_left_until_something_is_kept(void)
{
    const look_t look = look_default();
    const finger_at_t foot = on_the_foot();
    for (int state = NETWORK_SETUP_CLOSED; state <= NETWORK_SETUP_FAILED; ++state) {
        network_setup_t setup = open_one();
        setup.state = (network_setup_state_t)state;
        const bool kept = setup.state == NETWORK_SETUP_KEPT;
        HAC_CHECK_EQ_INT(screen_network_setup_answer(&look, setup.state, foot.x, foot.y).action,
                         kept ? MENU_NOTHING : MENU_NETWORK);
        screen_network_setup_render(&g_fb, &look, &setup);
        HAC_CHECK(clear(0, 430, PANEL_W, PANEL_H) == kept);
    }
}

// --- the code ----------------------------------------------------------------------------

static void the_code_is_the_one_that_joins_what_stands_beside_it(void)
{
    const look_t look = look_default();
    const network_setup_t setup = open_one();
    screen_network_setup_render(&g_fb, &look, &setup);
    char text[QR_CODE_TEXT_MAX + 1u];
    network_view_join_text(text, sizeof(text), &setup);
    qr_code_t code;
    HAC_CHECK(qr_code_make(&code, text));
    for (int32_t y = 0; y < QR_CODE_MODULES; ++y) {
        for (int32_t x = 0; x < QR_CODE_MODULES; ++x) {
            const int32_t left = SCREEN_NETWORK_CODE_X + x * SCREEN_NETWORK_MODULE_PX;
            const int32_t top = SCREEN_NETWORK_CODE_Y + y * SCREEN_NETWORK_MODULE_PX;
            HAC_CHECK(pixels_all(&g_fb, qr_code_dark(&code, x, y) ? INK_PRIMARY : INK_BACKGROUND,
                                 left, top, left + SCREEN_NETWORK_MODULE_PX,
                                 top + SCREEN_NETWORK_MODULE_PX));
        }
    }
}

// --- in every language -------------------------------------------------------------------

static void in_every_language(void (*check)(const look_t *look))
{
    look_t look = look_default();
    for (uint8_t language = 0u; language < LANGUAGE_COUNT; ++language) {
        look.chosen[LOOK_LANGUAGE] = language;
        check(&look);
    }
}

static void check_the_characters(const char *what)
{
    static const struct {
        const font_t *font;
        uint8_t ink;
    } k_fonts[] = {
        {&font_roboto_text_40, INK_PRIMARY},
        {&font_roboto_text_32, INK_PRIMARY},
        {&font_roboto_value_30, INK_SECONDARY},
        {&font_roboto_unit_28, INK_SECONDARY},
    };
    for (size_t i = 0u; i < sizeof(k_fonts) / sizeof(k_fonts[0]); ++i) {
        hac_test_check(!has_an_empty_box(&g_fb, k_fonts[i].font, k_fonts[i].ink, INK_BACKGROUND),
                       "no character is missing", what, __LINE__);
    }
}

// What each is, ends before how it is; that, and the two sentences, before the margin.
static void check_the_page(const look_t *look)
{
    static const link_status_t k_links[] = {LINK_ONLINE, LINK_NO_BROKER, LINK_NO_WIFI,
                                            LINK_SENT,   LINK_FAILED,    LINK_UNKNOWN};
    const char *name = language_of(look)->name;
    for (int wifi = NETWORK_WIFI_NOT_SET_UP; wifi <= NETWORK_WIFI_FAILED; ++wifi) {
        for (size_t i = 0u; i < sizeof(k_links) / sizeof(k_links[0]); ++i) {
            const bool given = wifi != NETWORK_WIFI_NOT_SET_UP;
            const network_facts_t f = {.ssid = given ? "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW" : NULL,
                                       .wifi = (network_wifi_t)wifi,
                                       .rssi_dbm = -100,
                                       .broker = given ? "@@@@@@@@@@@@@@@@@@@@@@@@@@@@@" : NULL};
            draw(look, &f, k_links[i]);
            hac_test_check(clear(0, MENU_HEADER_H, LEFT - 4, 438) &&
                               clear(RIGHT, MENU_HEADER_H, PANEL_W, 438) &&
                               clear(NAME_X - 10, MENU_HEADER_H, NAME_X, 330),
                           "within the margins", name, __LINE__);
            check_the_characters(name);
        }
    }
}

// The steps end before the white that a camera needs around the code, and what stands under that
// is no wider than the panel lets it be.
static void check_the_setup(const look_t *look)
{
    const char *name = language_of(look)->name;
    const network_setup_t setup = open_one();
    screen_network_setup_render(&g_fb, look, &setup);
    const int32_t right = SCREEN_NETWORK_CODE_X + CODE_PX;
    const int32_t bottom = SCREEN_NETWORK_CODE_Y + CODE_PX;
    hac_test_check(clear(SCREEN_NETWORK_CODE_X - QUIET_PX, MENU_HEADER_H, SCREEN_NETWORK_CODE_X,
                         bottom + QUIET_PX / 2),
                   "white at its left", name, __LINE__);
    hac_test_check(clear(SCREEN_NETWORK_CODE_X, SCREEN_NETWORK_CODE_Y - QUIET_PX, right,
                         SCREEN_NETWORK_CODE_Y),
                   "white above it", name, __LINE__);
    hac_test_check(clear(right, MENU_HEADER_H, right + QUIET_PX, bottom + QUIET_PX / 2),
                   "white at its right", name, __LINE__);
    hac_test_check(clear(0, MENU_HEADER_H, LEFT, 438) && clear(PANEL_W - 10, 0, PANEL_W, 438),
                   "within the margins", name, __LINE__);
    const int32_t under_w =
        gfx_text_ink(&font_roboto_unit_28, language_of(look)->words[WORD_OR_WITH_CAMERA]).width;
    hac_test_check(SCREEN_NETWORK_CODE_X + CODE_PX / 2 + under_w / 2 <= PANEL_W - MENU_MARGIN,
                   "what is under it has room", name, __LINE__);
    check_the_characters(name);
}

static void check_what_stands_in_its_place(const look_t *look)
{
    static const network_setup_state_t k_states[] = {NETWORK_SETUP_OPENING, NETWORK_SETUP_KEPT,
                                                     NETWORK_SETUP_FAILED};
    for (size_t i = 0u; i < sizeof(k_states) / sizeof(k_states[0]); ++i) {
        const network_setup_t setup = {.state = k_states[i]};
        screen_network_setup_render(&g_fb, look, &setup);
        hac_test_check(clear(0, MENU_HEADER_H, LEFT, 438) &&
                           clear(RIGHT, MENU_HEADER_H, PANEL_W, 438),
                       "within the margins", language_of(look)->name, __LINE__);
        check_the_characters(language_of(look)->name);
    }
}

static void whatever_there_is_to_say_has_room_in_every_language(void)
{
    in_every_language(check_the_page);
    in_every_language(check_the_setup);
    in_every_language(check_what_stands_in_its_place);
}

int main(void)
{
    framebuffer_init(&g_fb, g_pixels, sizeof(g_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    HAC_RUN(each_page_has_one_button);
    HAC_RUN(the_setup_can_be_left_until_something_is_kept);
    HAC_RUN(the_code_is_the_one_that_joins_what_stands_beside_it);
    HAC_RUN(whatever_there_is_to_say_has_room_in_every_language);
    return hac_test_summary();
}
