// SPDX-License-Identifier: Apache-2.0
//
// The network's page and its setup from a phone (core/ui/screen_network.h) at the panel's real
// 960x540, byte-compared against tests/golden/screen_network_*.bin: a network that is joined and a
// broker with a session, one of each that has no luck, neither; and the setup from the tap to the
// restart; in English, and some in the languages with the longest words for them.

#include <stdint.h>

#include "config/look.h"
#include "domain/network.h"
#include "frame/framebuffer.h"
#include "golden_check.h"
#include "hac_test.h"
#include "ui/language.h"
#include "ui/network_view.h"
#include "ui/screen_network.h"

#define PANEL_WIDTH 960u
#define PANEL_HEIGHT 540u

static uint8_t g_pixels[PANEL_WIDTH / 2u * PANEL_HEIGHT];

static void check(framebuffer_t *fb, const char *name)
{
    HAC_CHECK(golden_check_framebuffer(fb, HAC_GOLDEN_DIR, HAC_DUMP_DIR, name));
}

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

static void render(const network_facts_t *facts, link_status_t link, language_id_t language,
                   const char *name)
{
    const look_t look = in_language(language);
    network_view_t v;
    network_view_build(&v, facts, link, language_of(&look));
    framebuffer_t fb = a_frame();
    screen_network_render(&fb, &look, &v);
    check(&fb, name);
}

static void how_it_goes_with_the_network(void)
{
    const network_facts_t joined = {
        .ssid = "Home", .wifi = NETWORK_WIFI_CONNECTED, .rssi_dbm = -60, .broker = "192.168.1.10"};
    render(&joined, LINK_ONLINE, LANGUAGE_ENGLISH, "screen_network_joined");
    render(&joined, LINK_ONLINE, LANGUAGE_RUSSIAN, "screen_network_joined_russian");
    const network_facts_t refused = {.ssid = "A network with a name of all 32",
                                     .wifi = NETWORK_WIFI_REFUSED,
                                     .broker = "a-broker-with-a-long-name.example.net:8883"};
    render(&refused, LINK_NO_WIFI, LANGUAGE_GERMAN, "screen_network_refused_german");
    const network_facts_t none = {.wifi = NETWORK_WIFI_NOT_SET_UP};
    render(&none, LINK_OFF, LANGUAGE_ENGLISH, "screen_network_none");
}

static void render_setup(const network_setup_t *setup, language_id_t language, const char *name)
{
    const look_t look = in_language(language);
    framebuffer_t fb = a_frame();
    screen_network_setup_render(&fb, &look, setup);
    check(&fb, name);
}

static void its_setup_from_a_phone(void)
{
    network_setup_t setup = {.state = NETWORK_SETUP_OPENING};
    render_setup(&setup, LANGUAGE_ENGLISH, "screen_network_setup_opening");
    setup = (network_setup_t){.state = NETWORK_SETUP_OPEN,
                              .name = "HomeAir-5CF8",
                              .password = "48271935",
                              .address = "192.168.4.1"};
    render_setup(&setup, LANGUAGE_ENGLISH, "screen_network_setup_open");
    render_setup(&setup, LANGUAGE_RUSSIAN, "screen_network_setup_open_russian");
    setup = (network_setup_t){.state = NETWORK_SETUP_KEPT};
    render_setup(&setup, LANGUAGE_UKRAINIAN, "screen_network_setup_kept_ukrainian");
    setup = (network_setup_t){.state = NETWORK_SETUP_FAILED};
    render_setup(&setup, LANGUAGE_ENGLISH, "screen_network_setup_failed");
}

int main(void)
{
    HAC_RUN(how_it_goes_with_the_network);
    HAC_RUN(its_setup_from_a_phone);
    return hac_test_summary();
}
