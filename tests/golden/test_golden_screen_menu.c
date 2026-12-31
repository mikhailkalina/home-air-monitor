// SPDX-License-Identifier: Apache-2.0
//
// The menu (core/ui/screen_menu.h), the page of the look (core/ui/screen_look.h), that of the
// sensors and of one of them (core/ui/screen_sensors.h, core/ui/screen_sensor.h) and that of the
// languages (core/ui/screen_languages.h) at the panel's real 960x540, byte-compared against
// tests/golden/screen_menu*.bin, screen_look*.bin, screen_sensor*.bin and screen_languages*.bin:
// with the default look, with another option chosen on each line, and in another language. The
// card's page is test_golden_screen_card.c's, the network's test_golden_screen_network.c's, the
// firmware's test_golden_screen_firmware.c's.

#include <stdint.h>

#include "config/look.h"
#include "frame/framebuffer.h"
#include "golden_check.h"
#include "hac_test.h"
#include "ui/card_view.h"
#include "ui/language.h"
#include "ui/network_view.h"
#include "ui/screen_languages.h"
#include "ui/screen_look.h"
#include "ui/screen_menu.h"
#include "ui/screen_sensor.h"
#include "ui/screen_sensors.h"

#define PANEL_WIDTH 960u
#define PANEL_HEIGHT 540u
static uint8_t g_pixels[PANEL_WIDTH / 2u * PANEL_HEIGHT];

// With a card that is written to, and a version between two tags.
static void draw_menu(framebuffer_t *fb, const look_t *look)
{
    const card_facts_t facts = {.medium = CARD_MEDIUM_THERE,
                                .space = CARD_SPACE_KNOWN,
                                .total_bytes = 15460u * CARD_VIEW_BYTES_PER_MB,
                                .free_bytes = 13210u * CARD_VIEW_BYTES_PER_MB};
    const card_view_time_t time = {.now_ms = 0u, .wall_ms = 0u, .zone = NULL};
    card_view_t card;
    card_view_build(&card, CARD_RECORDING, &facts, &time, language_of(look));
    const network_facts_t given = {.ssid = "Home", .wifi = NETWORK_WIFI_CONNECTED, .rssi_dbm = -60};
    network_view_t network;
    network_view_build(&network, &given, LINK_ONLINE, language_of(look));
    screen_menu_render(fb, look, card.summary, network.summary, "v0.6.1-2-g47154f0");
}

static void draw_look(framebuffer_t *fb, const look_t *look)
{
    screen_look_render(fb, look);
}

static void draw_sensors(framebuffer_t *fb, const look_t *look)
{
    screen_sensors_render(fb, look);
}

static void draw_co2(framebuffer_t *fb, const look_t *look)
{
    screen_sensor_render(fb, look, QUANTITY_CO2);
}

static void draw_pressure(framebuffer_t *fb, const look_t *look)
{
    screen_sensor_render(fb, look, QUANTITY_PRESSURE);
}

static void draw_languages(framebuffer_t *fb, const look_t *look)
{
    screen_languages_render(fb, look);
}

static void render(void (*draw)(framebuffer_t *fb, const look_t *look), const look_t *look,
                   const char *name)
{
    framebuffer_t fb;
    framebuffer_init(&fb, g_pixels, sizeof(g_pixels), PANEL_WIDTH, PANEL_HEIGHT, PIXFMT_GRAY4);
    draw(&fb, look);
    HAC_CHECK(golden_check_framebuffer(&fb, HAC_GOLDEN_DIR, HAC_DUMP_DIR, name));
}

static void the_menu_and_what_is_chosen(void)
{
    look_t look = look_default();
    render(draw_menu, &look, "screen_menu");
    render(draw_look, &look, "screen_look");
    render(draw_sensors, &look, "screen_sensors");
    render(draw_co2, &look, "screen_sensor_co2");
    look.chosen[LOOK_LAYOUT] = LAYOUT_CLIMATE;
    look.chosen[LOOK_STYLE] = STYLE_LINES;
    look.chosen[LOOK_TEMPERATURE] = TEMPERATURE_FAHRENHEIT;
    look.chosen[LOOK_PRESSURE] = PRESSURE_INHG;
    render(draw_look, &look, "screen_look_chosen");
    render(draw_pressure, &look, "screen_sensor_pressure");
}

static void in_the_language_that_is_chosen(void)
{
    look_t look = look_default();
    render(draw_languages, &look, "screen_languages");
    look.chosen[LOOK_LANGUAGE] = LANGUAGE_UKRAINIAN;
    look.chosen[LOOK_PRESSURE] = PRESSURE_MMHG;
    render(draw_menu, &look, "screen_menu_ukrainian");
    render(draw_look, &look, "screen_look_ukrainian");
    render(draw_sensors, &look, "screen_sensors_ukrainian");
    render(draw_pressure, &look, "screen_sensor_pressure_ukrainian");
    render(draw_languages, &look, "screen_languages_ukrainian");
}

int main(void)
{
    HAC_RUN(the_menu_and_what_is_chosen);
    HAC_RUN(in_the_language_that_is_chosen);
    return hac_test_summary();
}
