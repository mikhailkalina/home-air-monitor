// SPDX-License-Identifier: Apache-2.0
//
// The header that the menu and each page under it have (core/ui/menu_parts.h), by the owner's
// drawing (docs/adr/0058-the-menu-and-the-look.md): in every language a house in the corner, on a
// page the button one level up with the name of what is there, the page's own name in the middle or
// right after a button that is long, and nothing else -- and under a finger the same: home, the way
// back, and nothing.

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "config/look.h"
#include "domain/measurement.h"
#include "empty_box.h"
#include "fingers.h"
#include "frame/framebuffer.h"
#include "hac_test.h"
#include "pixels.h"
#include "ui/button.h"
#include "ui/diagnostics_view.h"
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/home_icons.h"
#include "ui/ink.h"
#include "ui/language.h"
#include "ui/menu_parts.h"
#include "ui/screen_diagnostics.h"
#include "ui/screen_firmware.h"
#include "ui/screen_history.h"
#include "ui/screen_languages.h"
#include "ui/screen_look.h"
#include "ui/screen_menu.h"
#include "ui/screen_network.h"
#include "ui/screen_sensor.h"
#include "ui/screen_sensors.h"
#include "ui/view_model.h"

#define PANEL_W 960
#define PANEL_H 540
#define HOUSE_REACH_W 100
#define BACK_X 120
#define BACK_Y 9
#define BACK_BOTTOM 64
#define BACK_ANGLE_X 140
#define BACK_WORD_X 172
#define BACK_REACH_X 110
#define BACK_REACH_PAST 15
#define TITLE_AFTER_BACK 24
#define REACH_H 72
#define RULE_Y 70
#define RULE_PX 3
#define HEADER_H (RULE_Y + RULE_PX)

static uint8_t g_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_fb;
static quantity_t g_quantity;  // whose page or history it is

static void draw_menu(const look_t *look)
{
    screen_menu_render(&g_fb, look, "", "", "f47154f");
}

static void draw_look(const look_t *look)
{
    screen_look_render(&g_fb, look);
}

static void draw_languages(const look_t *look)
{
    screen_languages_render(&g_fb, look);
}

static void draw_diagnostics(const look_t *look)
{
    static diag_view_t view;
    air_reading_t reading;
    air_reading_init(&reading);
    const diag_facts_t facts = {.reading = &reading};
    diag_view_build(&view, &facts);
    screen_diagnostics_render(&g_fb, &view, language_of(look));
}

static menu_answer_t diagnostics_answer(const look_t *look, uint16_t x, uint16_t y)
{
    return screen_diagnostics_answer(language_of(look), x, y);
}

static void draw_network(const look_t *look)
{
    const network_view_t view = {.summary = ""};
    screen_network_render(&g_fb, look, &view);
}

static void draw_firmware(const look_t *look)
{
    const firmware_facts_t facts = {.version = "f47154f"};
    firmware_view_t view;
    firmware_view_build(&view, &facts, language_of(look));
    screen_firmware_render(&g_fb, look, &view);
}

static menu_answer_t firmware_answer(const look_t *look, uint16_t x, uint16_t y)
{
    return screen_firmware_answer(look, true, x, y);
}

static void draw_sensors(const look_t *look)
{
    screen_sensors_render(&g_fb, look);
}

static void draw_sensor(const look_t *look)
{
    screen_sensor_render(&g_fb, look, g_quantity);
}

static menu_answer_t sensor_answer(const look_t *look, uint16_t x, uint16_t y)
{
    return screen_sensor_answer(look, g_quantity, x, y);
}

// Up to now, with nothing recorded: neither of its two steps leads anywhere.
static const graph_stretch_t k_no_time = {.period = GRAPH_HOUR};

static void draw_history(const look_t *look)
{
    const time_zone_t utc = time_zone_fixed(0);
    screen_history_render(&g_fb, look, g_quantity, &k_no_time, NULL, &utc);
}

static menu_answer_t history_answer(const look_t *look, uint16_t x, uint16_t y)
{
    return screen_history_answer(look, g_quantity, &k_no_time, x, y);
}

typedef struct {
    void (*draw)(const look_t *look);
    menu_answer_t (*answer)(const look_t *look, uint16_t x, uint16_t y);
    word_t title;  // WORD_COUNT: the reading's name
} page_t;

static const page_t k_pages[] = {
    {draw_menu, screen_menu_answer, WORD_MENU},
    {draw_look, screen_look_answer, WORD_SCREEN},
    {draw_sensors, screen_sensors_answer, WORD_SENSORS},
    {draw_languages, screen_languages_answer, WORD_LANGUAGE},
    {draw_network, screen_network_answer, WORD_NETWORK},
    {draw_diagnostics, diagnostics_answer, WORD_DIAGNOSTICS},
    {draw_firmware, firmware_answer, WORD_FIRMWARE},
};
static const page_t k_pages_of_a_sensor[] = {
    {draw_sensor, sensor_answer, WORD_COUNT},
    {draw_history, history_answer, WORD_HISTORY},
};

static void in_every_language(const page_t *page, void (*check)(const page_t *, const look_t *))
{
    look_t look = look_default();
    look.chosen[LOOK_PRESSURE] = PRESSURE_MMHG;  // the one unit that is a word
    for (uint8_t language = 0u; language < LANGUAGE_COUNT; ++language) {
        look.chosen[LOOK_LANGUAGE] = language;
        page->draw(&look);
        check(page, &look);
    }
}

static void on_every_page_in_every_language(void (*check)(const page_t *page, const look_t *look))
{
    for (size_t i = 0u; i < sizeof(k_pages) / sizeof(k_pages[0]); ++i) {
        in_every_language(&k_pages[i], check);
    }
    for (int i = 0; i < 2 * SCREEN_SENSORS_LINE_COUNT; ++i) {
        g_quantity = screen_sensors_lines[i / 2];
        in_every_language(&k_pages_of_a_sensor[i % 2], check);
    }
}

// What stands on the way back; NULL on the menu.
static const char *back_of(const page_t *page, const look_t *look)
{
    const char *const *words = language_of(look)->words;
    if (page->title == WORD_COUNT) {
        return words[WORD_SENSORS];
    }
    if (page->title == WORD_HISTORY) {
        return view_model_describe(g_quantity, look).name;
    }
    return (page->title == WORD_MENU) ? NULL : words[WORD_MENU];
}

static const char *title_of(const page_t *page, const look_t *look)
{
    static char title[LANGUAGE_TEXT_MAX];
    const vm_quantity_t of = view_model_describe(g_quantity, look);
    if (page->title == WORD_COUNT) {
        return of.name;
    }
    (void)strcpy(title, language_of(look)->words[page->title]);
    if (page->title == WORD_HISTORY && g_quantity != QUANTITY_IAQ) {
        (void)strcat(strcat(title, ", "), of.unit);
    }
    return title;
}

static bool clear(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    return pixels_clear(&g_fb, x0, y0, x1, y1);
}

// Where the way back ends: 20 px after its word, as its angle begins 20 px after its outline.
static int32_t back_end(const char *back)
{
    return BACK_WORD_X + gfx_text_ink(&font_roboto_text_32, back).width + 20;
}

// The first or the last column from `x0` to `x1` with ink over the rule.
static int32_t ink_edge(int32_t x0, int32_t x1, bool last)
{
    int32_t edge = -1;
    for (int32_t x = x0; x < x1; ++x) {
        if (!clear(x, 0, x + 1, RULE_Y) && (last || edge < 0)) {
            edge = x;
        }
    }
    return edge;
}

static void check_the_way_back(const char *back)
{
    const int32_t end = back_end(back);
    HAC_CHECK(clear(HOUSE_REACH_W, 0, BACK_X, RULE_Y));
    HAC_CHECK(pixels_all(&g_fb, INK_SECONDARY, BACK_X, BACK_Y + 10, BACK_X + 2, BACK_BOTTOM - 10));
    HAC_CHECK(pixels_all(&g_fb, INK_SECONDARY, end - 2, BACK_Y + 10, end, BACK_BOTTOM - 10));
    HAC_CHECK_EQ_INT(ink_edge(BACK_X + 10, end - 10, false), BACK_X + 10);  // the outline's
    // Within it, between its lines: the angle, and a name.
    HAC_CHECK(clear(BACK_X + 2, BACK_Y + 10, BACK_ANGLE_X, BACK_BOTTOM - 10));
    HAC_CHECK(framebuffer_get_pixel(&g_fb, BACK_ANGLE_X, 36) == INK_PRIMARY);
    HAC_CHECK(
        clear(BACK_ANGLE_X + home_icons.back.width, BACK_Y + 2, BACK_WORD_X, BACK_BOTTOM - 2));
    HAC_CHECK(!clear(BACK_WORD_X, 24, BACK_WORD_X + 1, 48));
    HAC_CHECK(!clear(end - 21, 24, end - 20, 56));  // CO2's figure hangs lower than a letter
    HAC_CHECK(clear(end - 20, BACK_Y + 2, end - 10, BACK_BOTTOM - 2));
}

static void check_what_it_has(const page_t *page, const look_t *look)
{
    int32_t after = HOUSE_REACH_W;
    const char *back = back_of(page, look);
    if (back != NULL) {
        check_the_way_back(back);
        after = back_end(back);
    }
    // The name, in the middle of the panel to half a pixel or as near to it as the way back lets
    // it, and nothing after it but a history's two steps.
    const int32_t until = (page->title == WORD_HISTORY) ? SCREEN_HISTORY_STEP_REACH_X : PANEL_W;
    const int32_t left = ink_edge(after, until, false);
    const int32_t right = ink_edge(after, until, true) + 1;
    HAC_CHECK_EQ_INT(right - left, gfx_text_ink(&font_roboto_text_40, title_of(page, look)).width);
    HAC_CHECK(left >= after + TITLE_AFTER_BACK);
    HAC_CHECK(abs(left + right - PANEL_W) <= 1 || left == after + TITLE_AFTER_BACK);
    HAC_CHECK(right <= until - ((until == PANEL_W) ? MENU_MARGIN : 0));
    HAC_CHECK(!has_an_empty_box(&g_fb, &font_roboto_text_40, INK_PRIMARY, INK_BACKGROUND));
    HAC_CHECK(!has_an_empty_box(&g_fb, &font_roboto_text_32, INK_PRIMARY, INK_BACKGROUND));

    HAC_CHECK(
        pixels_all(&g_fb, INK_SECONDARY, MENU_MARGIN, RULE_Y, PANEL_W - MENU_MARGIN, HEADER_H));
    HAC_CHECK(clear(0, RULE_Y - 3, PANEL_W, RULE_Y));
    HAC_CHECK(clear(0, HEADER_H, PANEL_W, HEADER_H + 3));
}

static void every_page_has_the_same_header_with_its_own_name(void)
{
    on_every_page_in_every_language(check_what_it_has);
}

// Over the whole height down to the line, which is nothing any more; between the two buttons is a
// strip that is neither, and from the way back on nothing answers, the name least of all.
static void check_what_answers(const page_t *page, const look_t *look)
{
    const char *back = back_of(page, look);
    const int32_t back_until = (back == NULL) ? 0 : back_end(back) + BACK_REACH_PAST;
    for (int32_t x = 0; x < PANEL_W; ++x) {
        menu_action_t action = MENU_NOTHING;
        if (x < HOUSE_REACH_W) {
            action = MENU_HOME;
        } else if (x >= BACK_REACH_X && x < back_until) {
            action = MENU_BACK;
        }
        HAC_CHECK_EQ_INT(page->answer(look, (uint16_t)x, 0u).action, action);
        HAC_CHECK_EQ_INT(page->answer(look, (uint16_t)x, REACH_H - 1).action, action);
        HAC_CHECK_EQ_INT(page->answer(look, (uint16_t)x, REACH_H).action, MENU_NOTHING);
    }
    HAC_CHECK_EQ_INT(page->answer(look, 0u, HEADER_H).action, MENU_NOTHING);
    // The tests of the other layers tap where fingers.h says.
    HAC_CHECK_EQ_INT(page->answer(look, on_the_corner().x, on_the_corner().y).action, MENU_HOME);
    HAC_CHECK_EQ_INT(page->answer(look, on_back().x, on_back().y).action,
                     (back == NULL) ? MENU_NOTHING : MENU_BACK);
}

static void the_house_leads_home_and_the_button_beside_it_one_level_up(void)
{
    on_every_page_in_every_language(check_what_answers);
}

int main(void)
{
    framebuffer_init(&g_fb, g_pixels, sizeof(g_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    HAC_RUN(every_page_has_the_same_header_with_its_own_name);
    HAC_RUN(the_house_leads_home_and_the_button_beside_it_one_level_up);
    return hac_test_summary();
}
