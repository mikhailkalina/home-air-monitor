// SPDX-License-Identifier: Apache-2.0
//
// The header that the menu and each of its pages have (core/ui/menu_parts.h), by the owner's
// drawing (docs/adr/0058-the-menu-and-the-look.md): the same on all of them, in every language,
// but for its title, and the way one level back under a finger on its angle and that title, and
// nowhere else.

#include <stdint.h>

#include "config/look.h"
#include "domain/measurement.h"
#include "empty_box.h"
#include "frame/framebuffer.h"
#include "hac_test.h"
#include "pixels.h"
#include "ui/bar_signs.h"
#include "ui/diagnostics_view.h"
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/home_icons.h"
#include "ui/ink.h"
#include "ui/language.h"
#include "ui/menu_parts.h"
#include "ui/screen_diagnostics.h"
#include "ui/screen_home.h"
#include "ui/screen_languages.h"
#include "ui/screen_look.h"
#include "ui/screen_menu.h"
#include "ui/view_model.h"

#define PANEL_W 960
#define PANEL_H 540
#define ANGLE_X 32
#define ANGLE_Y 20
#define ANGLE_W 18
#define ANGLE_H 32
#define TITLE_X 68
#define TITLE_REACH 20  // of a finger past the title's end
#define RULE_Y 70
#define RULE_PX 3
#define HEADER_H (RULE_Y + RULE_PX)

static uint8_t g_pixels[PANEL_W / 2 * PANEL_H];
static uint8_t g_home_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_fb;
static framebuffer_t g_home;
static air_reading_t g_reading;  // every sign there, as wide as it can be
static vm_signs_t g_signs;

static void draw_menu(const look_t *look)
{
    screen_menu_render(&g_fb, look, &g_signs, "f47154f");
}

static void draw_look(const look_t *look)
{
    screen_look_render(&g_fb, look, &g_signs);
}

static void draw_languages(const look_t *look)
{
    screen_languages_render(&g_fb, look, &g_signs);
}

static void draw_diagnostics(const look_t *look)
{
    static diag_view_t view;
    const diag_facts_t facts = {.reading = &g_reading};
    diag_view_build(&view, &facts);
    screen_diagnostics_render(&g_fb, &view, language_of(look), &g_signs);
}

static menu_answer_t diagnostics_answer(const look_t *look, uint16_t x, uint16_t y)
{
    return screen_diagnostics_answer(language_of(look), x, y);
}

typedef struct {
    void (*draw)(const look_t *look);
    menu_answer_t (*answer)(const look_t *look, uint16_t x, uint16_t y);
    word_t title;
} page_t;

static const page_t k_pages[] = {
    {draw_menu, screen_menu_answer, WORD_MENU},
    {draw_look, screen_look_answer, WORD_SCREEN},
    {draw_languages, screen_languages_answer, WORD_LANGUAGE},
    {draw_diagnostics, diagnostics_answer, WORD_DIAGNOSTICS},
};

static void on_every_page_in_every_language(void (*check)(const page_t *page, const look_t *look,
                                                          int32_t title_end))
{
    look_t look = look_default();
    for (size_t i = 0u; i < sizeof(k_pages) / sizeof(k_pages[0]); ++i) {
        for (uint8_t language = 0u; language < LANGUAGE_COUNT; ++language) {
            look.chosen[LOOK_LANGUAGE] = language;
            const char *title = languages[language].words[k_pages[i].title];
            k_pages[i].draw(&look);
            check(&k_pages[i], &look, TITLE_X + gfx_measure_text_ink(&font_roboto_text_40, title));
        }
    }
}

// The angle, the page's own name, the signs and the line under them, with nothing between them.
static void check_what_it_has(const page_t *page, const look_t *look, int32_t title_end)
{
    (void)page;
    (void)look;
    HAC_CHECK(pixels_clear(&g_fb, 0, 0, ANGLE_X, RULE_Y));
    HAC_CHECK(pixels_clear(&g_fb, 0, 0, TITLE_X, ANGLE_Y));
    HAC_CHECK(pixels_clear(&g_fb, 0, ANGLE_Y + ANGLE_H, TITLE_X, RULE_Y));
    HAC_CHECK(pixels_clear(&g_fb, ANGLE_X + ANGLE_W, 0, TITLE_X, RULE_Y));
    HAC_CHECK(framebuffer_get_pixel(&g_fb, ANGLE_X, ANGLE_Y + ANGLE_H / 2) == INK_PRIMARY);

    HAC_CHECK(!pixels_clear(&g_fb, TITLE_X, 0, TITLE_X + 10, RULE_Y));
    HAC_CHECK(!pixels_clear(&g_fb, title_end - 3, 0, title_end, RULE_Y));
    HAC_CHECK(!has_an_empty_box(&g_fb, &font_roboto_text_40, INK_PRIMARY, INK_BACKGROUND));

    // No time before the signs, for no reading is here, and none of them moves.
    HAC_CHECK(title_end + TITLE_REACH < BAR_SIGNS_USB_X);
    HAC_CHECK(pixels_clear(&g_fb, title_end, 0, BAR_SIGNS_USB_X, RULE_Y));
    const rect_t signs = {.x = BAR_SIGNS_USB_X, .w = PANEL_W - BAR_SIGNS_USB_X, .h = RULE_Y};
    HAC_CHECK_EQ_INT(pixels_that_differ(&g_fb, signs, &g_home, signs), 0);

    HAC_CHECK(
        pixels_all(&g_fb, INK_SECONDARY, MENU_MARGIN, RULE_Y, PANEL_W - MENU_MARGIN, HEADER_H));
    HAC_CHECK(pixels_clear(&g_fb, 0, RULE_Y - 3, PANEL_W, RULE_Y));
    HAC_CHECK(pixels_clear(&g_fb, 0, HEADER_H, PANEL_W, HEADER_H + 3));
}

static void every_page_has_the_same_header_with_its_own_name(void)
{
    HAC_CHECK_EQ_INT(home_icons.back.width, ANGLE_W);
    HAC_CHECK_EQ_INT(home_icons.back.height, ANGLE_H);
    HAC_CHECK(!pixels_clear(&g_home, BAR_SIGNS_USB_X, 0, PANEL_W, RULE_Y));
    on_every_page_in_every_language(check_what_it_has);
}

// Over its whole height the angle and the name lead back; the rest of it, the signs above all,
// leads nowhere, and neither does what is under it at the left edge.
static void check_what_leads_back(const page_t *page, const look_t *look, int32_t title_end)
{
    const int32_t end = title_end + TITLE_REACH;
    for (int32_t x = 0; x < PANEL_W; ++x) {
        const menu_action_t action = (x < end) ? MENU_BACK : MENU_NOTHING;
        HAC_CHECK_EQ_INT(page->answer(look, (uint16_t)x, 0u).action, action);
        HAC_CHECK_EQ_INT(page->answer(look, (uint16_t)x, HEADER_H - 1).action, action);
    }
    HAC_CHECK_EQ_INT(page->answer(look, 0u, HEADER_H).action, MENU_NOTHING);
}

static void the_angle_and_the_name_alone_lead_back(void)
{
    on_every_page_in_every_language(check_what_leads_back);
}

int main(void)
{
    framebuffer_init(&g_fb, g_pixels, sizeof(g_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    framebuffer_init(&g_home, g_home_pixels, sizeof(g_home_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    air_reading_init(&g_reading);
    g_reading.power_source = POWER_SOURCE_BATTERY;
    g_reading.battery_percent = measurement_ok(100.0f, 0u, 3u);
    g_reading.battery_bars = BATTERY_BARS;
    g_reading.link = LINK_SENT;
    g_reading.wifi_rssi_dbm = -50;
    g_reading.touch = TOUCH_WORKS;
    g_reading.usb = USB_LINK_SERIAL;
    view_model_build_signs(&g_signs, &g_reading);
    const look_t look = look_default();
    const time_zone_t zone = time_zone_eu(0);
    static view_model_t home;
    view_model_build(&home, &g_reading, 0u, &zone, &look);
    screen_home_render(&g_home, &home, &look);

    HAC_RUN(every_page_has_the_same_header_with_its_own_name);
    HAC_RUN(the_angle_and_the_name_alone_lead_back);
    return hac_test_summary();
}
