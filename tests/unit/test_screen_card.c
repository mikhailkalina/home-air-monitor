// SPDX-License-Identifier: Apache-2.0
//
// The card's page and the one that asks before it is given up (core/ui/screen_card.h): what is
// under a finger is what is drawn there; how far the bar is filled; and in every language, for
// every status, that what is written has room and no character of it is missing. Their headers are
// test_menu_header.c's; how they look, the golden frames' (tests/golden/).

#include "ui/screen_card.h"

#include <stdint.h>
#include <string.h>

#include "config/look.h"
#include "empty_box.h"
#include "fingers.h"
#include "frame/framebuffer.h"
#include "hac_test.h"
#include "pixels.h"
#include "ui/card_view.h"
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/ink.h"
#include "ui/language.h"
#include "ui/menu_parts.h"

#define PANEL_W 960
#define PANEL_H 540
#define MB (1024ull * 1024u)
#define GB (1024ull * MB)
#define DAY_MS 86400000u
#define NOW_MS (3u * DAY_MS)
#define WALL_MS 1798207500000u  // 2026-12-25T14:05:00Z: a date with four digits in any language
#define LEFT 32
#define RIGHT 928
#define TITLE_X 95
#define TITLE_GAP 16  // at the least, from the title to when the card was looked at

static uint8_t g_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_fb;
static const time_zone_t g_zone = {120, 0, {0u, 0u, 0u, 0}, {0u, 0u, 0u, 0}};

static bool clear(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    return pixels_clear(&g_fb, x0, y0, x1, y1);
}

// The longest that its parts can be: a room of four digits, looked at yesterday.
static card_facts_t widest(void)
{
    return (card_facts_t){.medium = CARD_MEDIUM_THERE,
                          .type = "SDHC",
                          .space = CARD_SPACE_KNOWN,
                          .total_bytes = 1888u * GB,
                          .free_bytes = 1000u * GB,
                          .checked = true,
                          .checked_ms = NOW_MS - DAY_MS};
}

static card_view_t draw(const look_t *look, card_status_t status, const card_facts_t *facts)
{
    const card_view_time_t time = {.now_ms = NOW_MS, .wall_ms = WALL_MS, .zone = &g_zone};
    card_view_t v;
    card_view_build(&v, status, facts, &time, language_of(look));
    screen_card_render(&g_fb, look, &v);
    return v;
}

// --- its buttons -------------------------------------------------------------------------

typedef menu_answer_t (*answer_fn)(uint16_t x, uint16_t y);

static card_button_t g_button;

static menu_answer_t of_the_page(uint16_t x, uint16_t y)
{
    const look_t look = look_default();
    return screen_card_answer(&look, g_button, x, y);
}

static menu_answer_t of_the_question(uint16_t x, uint16_t y)
{
    const look_t look = look_default();
    return screen_card_eject_answer(&look, x, y);
}

// Under the header: `action` from `x0` to `x1` over a button's height and its reach, and nothing
// anywhere else but in `other`.
static void check_a_button(answer_fn answer, int32_t x0, int32_t x1, menu_action_t action,
                           card_work_t work)
{
    for (int32_t y = MENU_HEADER_H; y < PANEL_H; y += 1) {
        const bool in_its_row = y >= 438 && y < 528;
        for (int32_t x = x0 - 10; x < x1 + 10 && x < PANEL_W; x += 5) {
            const menu_answer_t a = answer((uint16_t)x, (uint16_t)y);
            HAC_CHECK_EQ_INT(a.action, in_its_row ? action : MENU_NOTHING);
            HAC_CHECK_EQ_INT(a.work, in_its_row ? work : CARD_WORK_NONE);
        }
    }
    // It is drawn where it answers: its outline, and white around that.
    HAC_CHECK(pixels_all(&g_fb, INK_SECONDARY, x0 + 20, 448, x1 - 20, 450));
    HAC_CHECK(pixels_all(&g_fb, INK_SECONDARY, x0 + 20, 516, x1 - 20, 518));
    HAC_CHECK(pixels_all(&g_fb, INK_SECONDARY, x0, 470, x0 + 2, 500));
    HAC_CHECK(pixels_all(&g_fb, INK_SECONDARY, x1 - 2, 470, x1, 500));
    HAC_CHECK(clear(x0 - 10, 438, x1 + 10, 448) && clear(x0 - 10, 518, x1 + 10, 528));
}

static void the_page_has_one_button_for_the_one_thing_to_ask(void)
{
    static const struct {
        card_status_t status;
        card_button_t button;
        menu_action_t action;
        card_work_t work;
    } k_cases[] = {
        {CARD_RECORDING, CARD_BUTTON_EJECT, MENU_CARD_EJECT, CARD_WORK_NONE},
        {CARD_ABSENT, CARD_BUTTON_CHECK, MENU_CARD_ASK, CARD_WORK_MOUNT},
        {CARD_EJECTED, CARD_BUTTON_USE, MENU_CARD_ASK, CARD_WORK_MOUNT},
    };
    const look_t look = look_default();
    const card_facts_t f = widest();
    for (size_t i = 0u; i < sizeof(k_cases) / sizeof(k_cases[0]); ++i) {
        g_button = draw(&look, k_cases[i].status, &f).button;
        HAC_CHECK_EQ_INT(g_button, k_cases[i].button);
        check_a_button(of_the_page, 20, 940, k_cases[i].action, k_cases[i].work);
        const finger_at_t at = on_the_cards_button();
        HAC_CHECK_EQ_INT(of_the_page(at.x, at.y).action, k_cases[i].action);
    }
}

static void or_none_where_there_is_nothing_to_ask(void)
{
    const look_t look = look_default();
    const card_facts_t f = widest();
    g_button = draw(&look, CARD_LENT, &f).button;
    HAC_CHECK_EQ_INT(g_button, CARD_BUTTON_NONE);
    HAC_CHECK(clear(0, 430, PANEL_W, PANEL_H));
    for (uint16_t y = MENU_HEADER_H; y < PANEL_H; ++y) {
        HAC_CHECK_EQ_INT(of_the_page(480u, y).action, MENU_NOTHING);
    }
}

static void the_question_has_two(void)
{
    const look_t look = look_default();
    screen_card_eject_render(&g_fb, &look);
    check_a_button(of_the_question, 20, 470, MENU_BACK, CARD_WORK_NONE);
    screen_card_eject_render(&g_fb, &look);
    // From 480 on it is the other's, where the reach of both meets.
    HAC_CHECK_EQ_INT(of_the_question(479u, 480u).action, MENU_BACK);
    HAC_CHECK_EQ_INT(of_the_question(480u, 480u).action, MENU_CARD_ASK);
    check_a_button(of_the_question, 490, 940, MENU_CARD_ASK, CARD_WORK_EJECT);
    const finger_at_t cancel = on_cancel();
    const finger_at_t eject = on_eject();
    HAC_CHECK_EQ_INT(of_the_question(cancel.x, cancel.y).action, MENU_BACK);
    HAC_CHECK_EQ_INT(of_the_question(eject.x, eject.y).work, CARD_WORK_EJECT);
}

// --- the bar -----------------------------------------------------------------------------

// How many of its columns are black in its middle, beside its line.
static int32_t filled(uint64_t total_bytes, uint64_t free_bytes)
{
    const look_t look = look_default();
    card_facts_t f = widest();
    f.total_bytes = total_bytes;
    f.free_bytes = free_bytes;
    (void)draw(&look, CARD_RECORDING, &f);
    const int32_t y = SCREEN_CARD_BAR_Y + SCREEN_CARD_BAR_H / 2;
    const int32_t from = SCREEN_CARD_BAR_X + SCREEN_CARD_BAR_PAD;
    int32_t x = from;
    while (x < from + 884 && framebuffer_get_pixel(&g_fb, x, y) == INK_PRIMARY) {
        ++x;
    }
    HAC_CHECK(clear(x, y - 10, from + 884, y + 10));  // and nothing after it
    HAC_CHECK(pixels_all(&g_fb, INK_PRIMARY, SCREEN_CARD_BAR_X + 893, y - 3, 928, y + 3));
    return x - from;
}

static void the_bar_is_filled_as_the_card_is(void)
{
    HAC_CHECK_EQ_INT(filled(10u * GB, 10u * GB), 0);
    HAC_CHECK_EQ_INT(filled(10u * GB, 5u * GB), 442);
    HAC_CHECK_EQ_INT(filled(3u * GB, 2u * GB), 294);
    HAC_CHECK_EQ_INT(filled(10u * GB, 0u), 884);
}

// --- in every language -------------------------------------------------------------------

static void check_the_characters(const char *what)
{
    static const struct {
        const font_t *font;
        uint8_t ink;
    } k_fonts[] = {
        {&font_roboto_text_40, INK_PRIMARY},    {&font_roboto_text_48, INK_PRIMARY},
        {&font_roboto_digits_108, INK_PRIMARY}, {&font_roboto_text_32, INK_PRIMARY},
        {&font_roboto_text_32, INK_SECONDARY},  {&font_roboto_value_30, INK_SECONDARY},
        {&font_roboto_unit_28, INK_SECONDARY},
    };
    for (size_t i = 0u; i < sizeof(k_fonts) / sizeof(k_fonts[0]); ++i) {
        hac_test_check(!has_an_empty_box(&g_fb, k_fonts[i].font, k_fonts[i].ink, INK_BACKGROUND),
                       "no character is missing", what, __LINE__);
    }
}

static void check_the_page(const card_view_t *v)
{
    hac_test_check(clear(0, 74, 20, PANEL_H) && clear(RIGHT, 74, PANEL_W, 335) &&
                       clear(RIGHT, 375, PANEL_W, 438),
                   "within the margins", v->title, __LINE__);
    const int32_t title_end = TITLE_X + gfx_text_ink(&font_roboto_text_40, v->title).width;
    const int32_t checked = gfx_text_ink(&font_roboto_unit_28, v->checked).width;
    hac_test_check(title_end <= RIGHT - checked - (checked > 0 ? TITLE_GAP : 0),
                   "the title ends before when it was looked at", v->title, __LINE__);
    hac_test_check(LEFT + gfx_text_ink(&font_roboto_value_30, v->advice).width <= RIGHT,
                   "the advice has room", v->advice, __LINE__);
    if (v->instead == NULL) {
        const int32_t free_end = LEFT +
                                 gfx_text_ink(&font_roboto_digits_108, v->free_number).width + 18 +
                                 gfx_text_ink(&font_roboto_text_48, v->free_unit).width;
        const int32_t total_w = gfx_text_ink(&font_roboto_text_32, v->total).width;
        hac_test_check(free_end + 40 <= RIGHT - total_w, "the number has room", v->total, __LINE__);
    }
    check_the_characters(v->title);
}

static void in_every_language(void (*check)(const look_t *look))
{
    look_t look = look_default();
    for (uint8_t language = 0u; language < LANGUAGE_COUNT; ++language) {
        look.chosen[LOOK_LANGUAGE] = language;
        check(&look);
    }
}

static void check_with(const look_t *look, card_status_t status, const card_facts_t *facts)
{
    const card_view_t v = draw(look, status, facts);
    check_the_page(&v);
}

static void check_every_status(const look_t *look)
{
    for (int status = 0; status < CARD_STATUS_COUNT; ++status) {
        const card_facts_t f = widest();
        check_with(look, (card_status_t)status, &f);
    }
    card_facts_t f = widest();
    f.free_bytes = 1u;  // "< 1"
    check_with(look, CARD_LOW, &f);
    f.space = CARD_SPACE_COUNTING;
    check_with(look, CARD_RECORDING, &f);
    f.space = CARD_SPACE_UNKNOWN;
    check_with(look, CARD_LOW, &f);
    f.eject_failed = true;
    check_with(look, CARD_RECORDING, &f);
    f.work = CARD_WORK_EJECT;
    check_with(look, CARD_RECORDING, &f);
}

static void check_the_question(const look_t *look)
{
    screen_card_eject_render(&g_fb, look);
    const char *title = language_of(look)->words[WORD_EJECT_QUESTION];
    hac_test_check(clear(0, 74, 20, PANEL_H) && clear(940, 74, PANEL_W, PANEL_H),
                   "within the margins", title, __LINE__);
    check_the_characters(title);
    // Its buttons' names are in them, with white at either side.
    HAC_CHECK(clear(22, 455, 40, 510) && clear(450, 455, 468, 510));
    HAC_CHECK(clear(492, 455, 510, 510) && clear(920, 455, 938, 510));
}

static void whatever_there_is_to_say_has_room_in_every_language(void)
{
    in_every_language(check_every_status);
    in_every_language(check_the_question);
}

// The menu cuts what is too long for its line: nothing of a card's is.
static void check_the_menus_line(const look_t *look)
{
    const char *const *words = language_of(look)->words;
    int32_t names_end = MENU_WAY_ON_X;
    const word_t names[] = {WORD_SCREEN, WORD_SENSORS,     WORD_LANGUAGE,
                            WORD_CARD,   WORD_DIAGNOSTICS, WORD_FIRMWARE};
    for (size_t i = 0u; i < sizeof(names) / sizeof(names[0]); ++i) {
        const int32_t end =
            MENU_NAME_X + gfx_measure_text_ink(&font_roboto_text_32, words[names[i]]) + 10;
        names_end = (end > names_end) ? end : names_end;
    }
    const int32_t room = MENU_WAY_ON_VALUE_END - (names_end + 16);
    for (int status = 0; status < CARD_STATUS_COUNT; ++status) {
        for (int space = CARD_SPACE_COUNTING; space <= CARD_SPACE_UNKNOWN; ++space) {
            card_facts_t f = widest();
            f.space = (card_space_t)space;
            f.free_bytes = 1000u * MB;
            const card_view_t v = draw(look, (card_status_t)status, &f);
            const int32_t w = gfx_measure_text(&font_roboto_value_30, v.summary);
            hac_test_check(w <= room, "the menu's line has room", v.summary, __LINE__);
        }
    }
}

static void the_menus_line_is_never_cut(void)
{
    in_every_language(check_the_menus_line);
}

int main(void)
{
    framebuffer_init(&g_fb, g_pixels, sizeof(g_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    HAC_RUN(the_page_has_one_button_for_the_one_thing_to_ask);
    HAC_RUN(or_none_where_there_is_nothing_to_ask);
    HAC_RUN(the_question_has_two);
    HAC_RUN(the_bar_is_filled_as_the_card_is);
    HAC_RUN(whatever_there_is_to_say_has_room_in_every_language);
    HAC_RUN(the_menus_line_is_never_cut);
    return hac_test_summary();
}
