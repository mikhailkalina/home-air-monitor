// SPDX-License-Identifier: Apache-2.0
//
// The firmware's page (core/ui/screen_firmware.h) at the panel's real 960x540, byte-compared
// against tests/golden/screen_firmware_*.bin: with an offer, without one, and before anybody has
// said, with a version between two tags; and the menu's second page, whose tile says that there is
// one.

#include <stddef.h>
#include <stdint.h>

#include "config/look.h"
#include "domain/firmware.h"
#include "frame/framebuffer.h"
#include "golden_check.h"
#include "hac_test.h"
#include "ui/card_view.h"
#include "ui/firmware_view.h"
#include "ui/language.h"
#include "ui/network_view.h"
#include "ui/screen_firmware.h"
#include "ui/screen_menu.h"

#define PANEL_WIDTH 960u
#define PANEL_HEIGHT 540u

static uint8_t g_pixels[PANEL_WIDTH / 2u * PANEL_HEIGHT];

static const firmware_offer_t k_offer = {.version = "v0.6.2", .bytes = 1748336u};
static const firmware_facts_t k_offered = {
    .version = "v0.6.1", .news = FIRMWARE_NEWS_OFFER, .offer = &k_offer};

static framebuffer_t a_frame(void)
{
    framebuffer_t fb;
    framebuffer_init(&fb, g_pixels, sizeof(g_pixels), PANEL_WIDTH, PANEL_HEIGHT, PIXFMT_GRAY4);
    return fb;
}

static look_t in_language(language_id_t language)
{
    look_t look = look_default();
    look.chosen[LOOK_LANGUAGE] = (uint8_t)language;
    return look;
}

static void check(framebuffer_t *fb, const char *name)
{
    HAC_CHECK(golden_check_framebuffer(fb, HAC_GOLDEN_DIR, HAC_DUMP_DIR, name));
}

static void render(const firmware_facts_t *facts, language_id_t language, const char *name)
{
    const look_t look = in_language(language);
    firmware_view_t v;
    firmware_view_build(&v, facts, language_of(&look));
    framebuffer_t fb = a_frame();
    screen_firmware_render(&fb, &look, &v);
    check(&fb, name);
}

static void what_runs_and_what_is_newer(void)
{
    render(&k_offered, LANGUAGE_ENGLISH, "screen_firmware_offered");
    render(&k_offered, LANGUAGE_RUSSIAN, "screen_firmware_offered_russian");
    const firmware_facts_t none = {.version = "v0.6.2", .news = FIRMWARE_NEWS_NONE};
    render(&none, LANGUAGE_RUSSIAN, "screen_firmware_none_russian");
    const firmware_facts_t unknown = {.version = "v0.6.1-2-g47154f0-dirty",
                                      .news = FIRMWARE_NEWS_UNKNOWN};
    render(&unknown, LANGUAGE_GERMAN, "screen_firmware_unknown_german");
}

static void the_menu_says_that_there_is_one(void)
{
    const look_t look = in_language(LANGUAGE_RUSSIAN);
    firmware_view_t v;
    firmware_view_build(&v, &k_offered, language_of(&look));
    static const card_view_t k_card;
    static const network_view_t k_network;
    const screen_menu_facts_t facts = {.card = &k_card, .network = &k_network, .firmware = &v};
    screen_menu_view_t menu;
    screen_menu_build(&menu, 1u, &look, &facts);
    framebuffer_t fb = a_frame();
    screen_menu_render(&fb, &look, &menu);
    check(&fb, "screen_firmware_in_the_menu_russian");
}

int main(void)
{
    HAC_RUN(what_runs_and_what_is_newer);
    HAC_RUN(the_menu_says_that_there_is_one);
    return hac_test_summary();
}
