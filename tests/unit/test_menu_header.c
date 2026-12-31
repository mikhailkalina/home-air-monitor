// SPDX-License-Identifier: Apache-2.0
//
// The header that the menu and each page under it have (core/ui/menu_parts.h), by the owner's
// drawing (docs/adr/0058-the-menu-and-the-look.md): in every language a house in the corner, a
// button for each page above this one, and this one's own name, joined by short lines of one
// length -- and under a finger the same: home, the page that is named there, and nothing on the
// name. All by numbers of this file's own.

#include <stdint.h>
#include <string.h>

#include "config/look.h"
#include "domain/measurement.h"
#include "empty_box.h"
#include "fingers.h"
#include "frame/framebuffer.h"
#include "hac_test.h"
#include "pixels.h"
#include "ui/button.h"
#include "ui/card_view.h"
#include "ui/diagnostics_view.h"
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/ink.h"
#include "ui/language.h"
#include "ui/menu_parts.h"
#include "ui/screen_card.h"
#include "ui/screen_diagnostics.h"
#include "ui/screen_firmware.h"
#include "ui/screen_history.h"
#include "ui/screen_languages.h"
#include "ui/screen_look.h"
#include "ui/screen_menu.h"
#include "ui/screen_network.h"
#include "ui/screen_sensors.h"
#include "ui/view_model.h"

#define PANEL_W 960
#define PANEL_H 540
#define MARGIN 20
// A button, from top to bottom, and the house's.
#define TOP 9
#define BOTTOM 64
#define HOUSE_X 20
#define HOUSE_END 85
#define HOUSE_REACH_W 100
#define ROUND 10  // of a button's corner
// From a button to the next one, or to where the name's ink is 8 px on.
#define JOINT_W 15
#define JOINT_Y 35
#define JOINT_PX 2
#define NAME_GAP 8
#define PAD 10  // on either side of a word in its button
#define REACH_PAST 7
#define REACH_H 72
#define RULE_Y 70
#define HEADER_H 73
// What stands at the right: the menu's two arrows, a history's times.
#define ARROWS_X 710
#define ARROWS_REACH_X 703
#define TIMES_GAP 14

static uint8_t g_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_fb;
static quantity_t g_quantity;  // whose history it is

// --- the pages ---------------------------------------------------------------------------

static const screen_menu_view_t k_empty_menu;

static void draw_menu(const look_t *look)
{
    screen_menu_render(&g_fb, look, &k_empty_menu);
}

static menu_answer_t menu_answer(const look_t *look, uint16_t x, uint16_t y)
{
    return screen_menu_answer(look, &k_empty_menu, x, y);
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

static void draw_card(const look_t *look)
{
    static card_view_t view;
    const card_facts_t facts = {0};
    const card_view_time_t time = {0};
    card_view_build(&view, CARD_ABSENT, &facts, &time, language_of(look));
    screen_card_render(&g_fb, look, &view);
}

static menu_answer_t card_answer(const look_t *look, uint16_t x, uint16_t y)
{
    return screen_card_answer(look, CARD_BUTTON_NONE, x, y);
}

static void draw_card_eject(const look_t *look)
{
    screen_card_eject_render(&g_fb, look);
}

static void draw_network(const look_t *look)
{
    const network_view_t view = {0};
    screen_network_render(&g_fb, look, &view);
}

static void draw_setup(const look_t *look)
{
    const network_setup_t setup = {.state = NETWORK_SETUP_OPENING};
    screen_network_setup_render(&g_fb, look, &setup);
}

static menu_answer_t setup_answer(const look_t *look, uint16_t x, uint16_t y)
{
    return screen_network_setup_answer(look, NETWORK_SETUP_OPENING, x, y);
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
    static view_model_t vm;
    const time_zone_t utc = time_zone_fixed(0);
    air_reading_t reading;
    air_reading_init(&reading);
    view_model_build(&vm, &reading, 0u, &utc, look);
    screen_sensors_render(&g_fb, look, &vm);
}

// The clock never set, so that its times are dashes, and none shorter.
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
    word_t under;  // the page between this one and the menu; WORD_COUNT for none
    menu_action_t up;
} page_t;

static const page_t k_pages[] = {
    {draw_menu, menu_answer, WORD_MENU, WORD_COUNT, MENU_NOTHING},
    {draw_look, screen_look_answer, WORD_SCREEN, WORD_COUNT, MENU_NOTHING},
    {draw_sensors, screen_sensors_answer, WORD_SENSORS, WORD_COUNT, MENU_NOTHING},
    {draw_languages, screen_languages_answer, WORD_LANGUAGE, WORD_COUNT, MENU_NOTHING},
    {draw_network, screen_network_answer, WORD_NETWORK, WORD_COUNT, MENU_NOTHING},
    {draw_setup, setup_answer, WORD_SETUP_FROM_A_PHONE, WORD_NETWORK, MENU_NETWORK},
    {draw_card, card_answer, WORD_CARD, WORD_COUNT, MENU_NOTHING},
    {draw_card_eject, screen_card_eject_answer, WORD_EJECTION, WORD_CARD, MENU_CARD},
    {draw_diagnostics, diagnostics_answer, WORD_DIAGNOSTICS, WORD_COUNT, MENU_NOTHING},
    {draw_firmware, firmware_answer, WORD_FIRMWARE, WORD_COUNT, MENU_NOTHING},
};
static const page_t k_history = {draw_history, history_answer, WORD_COUNT, WORD_SENSORS,
                                 MENU_SENSORS};

static void in_every_language(const page_t *page, void (*check)(const page_t *, const look_t *))
{
    look_t look = look_default();
    for (uint8_t language = 0u; language < LANGUAGE_COUNT; ++language) {
        look.chosen[LOOK_LANGUAGE] = language;
        page->draw(&look);
        check(page, &look);
    }
}

static void on_every_page_in_every_language(void (*check)(const page_t *page, const look_t *look))
{
    static const quantity_t k_quantities[] = {QUANTITY_CO2, QUANTITY_IAQ, QUANTITY_TEMPERATURE,
                                              QUANTITY_HUMIDITY, QUANTITY_PRESSURE};
    for (size_t i = 0u; i < sizeof(k_pages) / sizeof(k_pages[0]); ++i) {
        in_every_language(&k_pages[i], check);
    }
    for (size_t i = 0u; i < sizeof(k_quantities) / sizeof(k_quantities[0]); ++i) {
        g_quantity = k_quantities[i];
        in_every_language(&k_history, check);
    }
}

// --- the way -----------------------------------------------------------------------------

// The buttons after the house: what each says, where it ends, and what it asks for.
typedef struct {
    size_t count;
    struct {
        const char *name;
        int32_t x;
        int32_t end;
        menu_action_t asks;
    } to[2];
} way_t;

static void add(way_t *way, const char *name, menu_action_t asks)
{
    const int32_t x = (way->count == 0u) ? HOUSE_END + JOINT_W : way->to[0].end + JOINT_W;
    way->to[way->count].name = name;
    way->to[way->count].x = x;
    way->to[way->count].end = x + 2 * PAD + gfx_text_ink(&font_roboto_text_32, name).width;
    way->to[way->count].asks = asks;
    way->count++;
}

static way_t way_to(const page_t *page, const look_t *look)
{
    const char *const *words = language_of(look)->words;
    way_t way = {0};
    if (page->title != WORD_MENU) {
        add(&way, words[WORD_MENU], MENU_OPEN);
    }
    if (page->under != WORD_COUNT) {
        add(&way, words[page->under], page->up);
    }
    return way;
}

static const char *title_of(const page_t *page, const look_t *look)
{
    return (page->title == WORD_COUNT) ? view_model_describe(g_quantity, look).name
                                       : language_of(look)->words[page->title];
}

static bool all(uint8_t gray, int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    return pixels_all(&g_fb, gray, x0, y0, x1, y1);
}

static bool clear(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    return pixels_clear(&g_fb, x0, y0, x1, y1);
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

// From the button that ends at `x` on: the one line, two pixels thick, and nothing over or under
// it.
static void check_a_joint(int32_t x)
{
    HAC_CHECK(all(INK_SECONDARY, x, JOINT_Y, x + JOINT_W, JOINT_Y + JOINT_PX));
    HAC_CHECK(clear(x, 0, x + JOINT_W, JOINT_Y));
    HAC_CHECK(clear(x, JOINT_Y + JOINT_PX, x + JOINT_W, RULE_Y));
}

static void check_an_outline(int32_t x, int32_t end)
{
    HAC_CHECK(all(INK_SECONDARY, x, TOP + ROUND, x + 2, BOTTOM - ROUND));
    HAC_CHECK(all(INK_SECONDARY, end - 2, TOP + ROUND, end, BOTTOM - ROUND));
    HAC_CHECK(all(INK_SECONDARY, x + ROUND, TOP, end - ROUND, TOP + 2));
    HAC_CHECK(all(INK_SECONDARY, x + ROUND, BOTTOM - 2, end - ROUND, BOTTOM));
}

static void check_the_way(const page_t *page, const look_t *look)
{
    const way_t way = way_to(page, look);
    check_an_outline(HOUSE_X, HOUSE_END);
    check_a_joint(HOUSE_END);
    for (size_t i = 0u; i < way.count; ++i) {
        const int32_t x = way.to[i].x;
        const int32_t end = way.to[i].end;
        check_an_outline(x, end);
        // Its word, with as much paper before it as after it.
        HAC_CHECK(clear(x + 2, TOP + ROUND, x + PAD, BOTTOM - ROUND));
        HAC_CHECK(!clear(x + PAD, TOP + 2, x + PAD + 1, BOTTOM - 2));
        HAC_CHECK(!clear(end - PAD - 1, TOP + 2, end - PAD, BOTTOM - 2));
        HAC_CHECK(clear(end - PAD, TOP + ROUND, end - 2, BOTTOM - ROUND));
        check_a_joint(end);
    }
}

// How much of a header is the name's: all but what stands at its right.
static int32_t name_until(const page_t *page)
{
    if (page->title == WORD_MENU) {
        return ARROWS_X;
    }
    if (page->title != WORD_COUNT) {
        return PANEL_W;
    }
    // Two rows of the numbers' height, in which a time's dashes and the line between them are:
    // the first ink after the name with so much paper before it.
    int32_t paper = 0;
    int32_t x = PANEL_W - MARGIN - 1;
    while (paper < TIMES_GAP + 20) {
        paper = clear(x, 0, x + 1, RULE_Y) ? paper + 1 : 0;
        --x;
    }
    return x + 1 + paper;
}

static void check_the_name(const page_t *page, const look_t *look)
{
    static const font_t *const k_fonts[] = {&font_roboto_text_40, &font_roboto_text_36,
                                            &font_roboto_text_32};
    const way_t way = way_to(page, look);
    const int32_t after = (way.count == 0u) ? HOUSE_END : way.to[way.count - 1u].end;
    const int32_t from = after + JOINT_W;
    const int32_t until = name_until(page);
    HAC_CHECK_EQ_INT(ink_edge(from, until, false), from + NAME_GAP);
    const int32_t width = ink_edge(from, until, true) + 1 - from - NAME_GAP;
    const char *title = title_of(page, look);
    size_t font = 0u;
    while (font < 2u && gfx_text_ink(k_fonts[font], title).width != width) {
        ++font;
    }
    HAC_CHECK_EQ_INT(gfx_text_ink(k_fonts[font], title).width, width);
    // In the largest letters that there is room for.
    HAC_CHECK(font == 0u || (page->title == WORD_COUNT &&
                             from + NAME_GAP + gfx_text_ink(k_fonts[font - 1u], title).width >
                                 until - TIMES_GAP - 1));
    if (page->title == WORD_COUNT) {
        HAC_CHECK(from + NAME_GAP + width <= until - TIMES_GAP);
    }
    HAC_CHECK(!has_an_empty_box(&g_fb, k_fonts[font], INK_PRIMARY, INK_BACKGROUND));
    HAC_CHECK(!has_an_empty_box(&g_fb, &font_roboto_text_32, INK_PRIMARY, INK_BACKGROUND));
}

static void check_the_rule(const page_t *page, const look_t *look)
{
    (void)page;
    (void)look;
    HAC_CHECK(all(INK_SECONDARY, MARGIN, RULE_Y, PANEL_W - MARGIN, HEADER_H));
    HAC_CHECK(clear(0, RULE_Y - 3, PANEL_W, RULE_Y));
    HAC_CHECK(clear(0, HEADER_H, PANEL_W, HEADER_H + 3));
}

static void one_line_joins_the_house_to_each_page_on_the_way(void)
{
    on_every_page_in_every_language(check_the_way);
}

static void the_name_follows_in_the_largest_letters_that_fit(void)
{
    on_every_page_in_every_language(check_the_name);
}

static void a_rule_ends_every_header(void)
{
    on_every_page_in_every_language(check_the_rule);
}

// --- what answers ------------------------------------------------------------------------

// Down to the rule, column by column: what follows a button's reach is the next one's, and from the
// last one on nothing answers, the name least of all.
static void check_what_answers(const page_t *page, const look_t *look)
{
    const way_t way = way_to(page, look);
    const int32_t until = (page->title == WORD_MENU) ? ARROWS_REACH_X : PANEL_W;
    size_t next = 0u;
    for (int32_t x = 0; x < until; ++x) {
        while (next < way.count && x >= way.to[next].end + REACH_PAST) {
            ++next;
        }
        const menu_action_t asks = (x < HOUSE_REACH_W)  ? MENU_HOME
                                   : (next < way.count) ? way.to[next].asks
                                                        : MENU_NOTHING;
        HAC_CHECK_EQ_INT(page->answer(look, (uint16_t)x, 0u).action, asks);
        HAC_CHECK_EQ_INT(page->answer(look, (uint16_t)x, REACH_H - 1).action, asks);
        HAC_CHECK_EQ_INT(page->answer(look, (uint16_t)x, REACH_H).action, MENU_NOTHING);
    }
}

static void each_button_leads_to_the_page_that_it_names(void)
{
    on_every_page_in_every_language(check_what_answers);
}

// The tests of the other layers tap where fingers.h says.
static void check_the_fingers(const page_t *page, const look_t *look)
{
    const menu_action_t menu = (page->title == WORD_MENU) ? MENU_NOTHING : MENU_OPEN;
    HAC_CHECK_EQ_INT(page->answer(look, on_the_corner().x, on_the_corner().y).action, MENU_HOME);
    const finger_at_t to_the_menu = on_the_way_to_the_menu();
    HAC_CHECK_EQ_INT(page->answer(look, to_the_menu.x, to_the_menu.y).action, menu);
    if (page->under != WORD_COUNT && look->chosen[LOOK_LANGUAGE] == LANGUAGE_ENGLISH) {
        const finger_at_t up = on_the_way_up();
        HAC_CHECK_EQ_INT(page->answer(look, up.x, up.y).action, page->up);
    }
}

static void the_tests_fingers_find_them(void)
{
    on_every_page_in_every_language(check_the_fingers);
}

int main(void)
{
    framebuffer_init(&g_fb, g_pixels, sizeof(g_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    HAC_RUN(one_line_joins_the_house_to_each_page_on_the_way);
    HAC_RUN(the_name_follows_in_the_largest_letters_that_fit);
    HAC_RUN(a_rule_ends_every_header);
    HAC_RUN(each_button_leads_to_the_page_that_it_names);
    HAC_RUN(the_tests_fingers_find_them);
    return hac_test_summary();
}
