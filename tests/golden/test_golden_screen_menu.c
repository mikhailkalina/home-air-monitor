// SPDX-License-Identifier: Apache-2.0
//
// The menu (core/ui/screen_menu.h), the page of the look (core/ui/screen_look.h), that of the
// sensors (core/ui/screen_sensors.h) and that of the languages (core/ui/screen_languages.h) at the
// panel's real 960x540, byte-compared against tests/golden/screen_menu*.bin, screen_look*.bin,
// screen_sensors*.bin and screen_languages*.bin: with the default look, with another option chosen
// of each, and in another language. The card's page is test_golden_screen_card.c's, the network's
// test_golden_screen_network.c's, the firmware's, and its tile, test_golden_screen_firmware.c's.

#include <stdint.h>

#include "config/look.h"
#include "domain/civil_time.h"
#include "domain/measurement.h"
#include "frame/framebuffer.h"
#include "golden_check.h"
#include "hac_test.h"
#include "ui/card_view.h"
#include "ui/firmware_view.h"
#include "ui/language.h"
#include "ui/network_view.h"
#include "ui/screen_languages.h"
#include "ui/screen_look.h"
#include "ui/screen_menu.h"
#include "ui/screen_sensors.h"
#include "ui/view_model.h"

#define PANEL_WIDTH 960u
#define PANEL_HEIGHT 540u
static uint8_t g_pixels[PANEL_WIDTH / 2u * PANEL_HEIGHT];

static air_reading_t g_reading;

static measurement_f32_t measured(float value)
{
    return (measurement_f32_t){.value = value, .status = VAL_OK, .accuracy = ACC_HIGH};
}

static void an_ordinary_reading(void)
{
    air_reading_init(&g_reading);
    g_reading.air.co2_ppm = measured(738.0f);
    g_reading.air.iaq = measured(84.0f);
    g_reading.air.temperature_c = measured(23.4f);
    g_reading.air.humidity_rh = measured(45.0f);
    g_reading.air.pressure_hpa = measured(1012.0f);
}

// With a card that is written to, a network, and no newer firmware than the one that runs.
static void draw_page(framebuffer_t *fb, const look_t *look, uint8_t page, diag_health_t health)
{
    const language_t *language = language_of(look);
    const card_facts_t facts = {.medium = CARD_MEDIUM_THERE,
                                .space = CARD_SPACE_KNOWN,
                                .total_bytes = 14740ull * CARD_VIEW_BYTES_PER_MB,
                                .free_bytes = 9830ull * CARD_VIEW_BYTES_PER_MB};
    const card_view_time_t time = {.now_ms = 0u, .wall_ms = 0u, .zone = NULL};
    card_view_t card;
    card_view_build(&card, CARD_RECORDING, &facts, &time, language);
    const network_facts_t given = {.ssid = "Home", .wifi = NETWORK_WIFI_CONNECTED, .rssi_dbm = -60};
    network_view_t network;
    network_view_build(&network, &given, LINK_ONLINE, language);
    const firmware_facts_t runs = {.version = "v0.6.4", .news = FIRMWARE_NEWS_NONE};
    firmware_view_t firmware;
    firmware_view_build(&firmware, &runs, language);
    const screen_menu_facts_t said = {
        .card = &card, .network = &network, .firmware = &firmware, .health = health};
    screen_menu_view_t v;
    screen_menu_build(&v, page, look, &said);
    screen_menu_render(fb, look, &v);
}

static void draw_menu(framebuffer_t *fb, const look_t *look)
{
    draw_page(fb, look, 0u, (diag_health_t){.known = true});
}

static void draw_menu_with_troubles(framebuffer_t *fb, const look_t *look)
{
    draw_page(fb, look, 0u, (diag_health_t){.known = true, .troubles = 2u});
}

static void draw_second_page(framebuffer_t *fb, const look_t *look)
{
    draw_page(fb, look, 1u, (diag_health_t){.known = true});
}

static void draw_look(framebuffer_t *fb, const look_t *look)
{
    screen_look_render(fb, look);
}

static void draw_sensors(framebuffer_t *fb, const look_t *look)
{
    const time_zone_t utc = time_zone_fixed(0);
    view_model_t vm;
    view_model_build(&vm, &g_reading, 0u, &utc, look);
    screen_sensors_render(fb, look, &vm);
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
    an_ordinary_reading();
    render(draw_menu, &look, "screen_menu");
    render(draw_second_page, &look, "screen_menu_second_page");
    render(draw_look, &look, "screen_look");
    render(draw_sensors, &look, "screen_sensors");
    look.chosen[LOOK_LAYOUT] = LAYOUT_CLIMATE;
    look.chosen[LOOK_STYLE] = STYLE_LINES;
    look.chosen[LOOK_TEMPERATURE] = TEMPERATURE_FAHRENHEIT;
    look.chosen[LOOK_PRESSURE] = PRESSURE_INHG;
    render(draw_look, &look, "screen_look_chosen");
    render(draw_sensors, &look, "screen_sensors_chosen");
}

// One sensor that does not answer, one that warms up, and what they had said going stale.
static void a_day_with_troubles(void)
{
    look_t look = look_default();
    look.chosen[LOOK_LANGUAGE] = LANGUAGE_GERMAN;
    an_ordinary_reading();
    g_reading.air.co2_ppm.status = VAL_ERROR;
    g_reading.air.iaq.status = VAL_WARMUP;
    g_reading.air.temperature_c.status = VAL_STALE;
    g_reading.air.pressure_hpa.status = VAL_UNAVAILABLE;
    render(draw_menu_with_troubles, &look, "screen_menu_trouble_german");
    render(draw_sensors, &look, "screen_sensors_trouble_german");
}

static void in_the_language_that_is_chosen(void)
{
    look_t look = look_default();
    an_ordinary_reading();
    render(draw_languages, &look, "screen_languages");
    look.chosen[LOOK_LANGUAGE] = LANGUAGE_UKRAINIAN;
    look.chosen[LOOK_PRESSURE] = PRESSURE_MMHG;
    render(draw_menu, &look, "screen_menu_ukrainian");
    render(draw_look, &look, "screen_look_ukrainian");
    render(draw_sensors, &look, "screen_sensors_ukrainian");
    render(draw_languages, &look, "screen_languages_ukrainian");
}

int main(void)
{
    HAC_RUN(the_menu_and_what_is_chosen);
    HAC_RUN(a_day_with_troubles);
    HAC_RUN(in_the_language_that_is_chosen);
    return hac_test_summary();
}
