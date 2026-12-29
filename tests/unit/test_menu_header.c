// SPDX-License-Identifier: Apache-2.0
//
// The header that the menu and each of its pages have (core/ui/menu_parts.h), by the owner's
// drawing (docs/adr/0058-the-menu-and-the-look.md): in every language a house in the corner, on a
// page the button back to the menu, the page's own name in the middle, and nothing else -- and
// under a finger the same: home, the menu, and nothing.

#include <stdint.h>
#include <stdlib.h>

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
#include "ui/screen_languages.h"
#include "ui/screen_look.h"
#include "ui/screen_menu.h"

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
#define REACH_H 72
#define RULE_Y 70
#define RULE_PX 3
#define HEADER_H (RULE_Y + RULE_PX)

static uint8_t g_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_fb;

static void draw_menu(const look_t *look)
{
    screen_menu_render(&g_fb, look, "f47154f");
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

static void on_every_page_in_every_language(void (*check)(const page_t *page, const look_t *look))
{
    look_t look = look_default();
    for (size_t i = 0u; i < sizeof(k_pages) / sizeof(k_pages[0]); ++i) {
        for (uint8_t language = 0u; language < LANGUAGE_COUNT; ++language) {
            look.chosen[LOOK_LANGUAGE] = language;
            k_pages[i].draw(&look);
            check(&k_pages[i], &look);
        }
    }
}

static bool clear(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    return pixels_clear(&g_fb, x0, y0, x1, y1);
}

// Where the way back ends: 20 px after its word, as its angle begins 20 px after its outline.
static int32_t back_end(const look_t *look)
{
    const char *menu = language_of(look)->words[WORD_MENU];
    return BACK_WORD_X + gfx_text_ink(&font_roboto_text_32, menu).width + 20;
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

static void check_the_way_back(const look_t *look)
{
    const int32_t end = back_end(look);
    HAC_CHECK(clear(HOUSE_REACH_W, 0, BACK_X, RULE_Y));
    HAC_CHECK(pixels_all(&g_fb, INK_SECONDARY, BACK_X, BACK_Y + 10, BACK_X + 2, BACK_BOTTOM - 10));
    HAC_CHECK(pixels_all(&g_fb, INK_SECONDARY, end - 2, BACK_Y + 10, end, BACK_BOTTOM - 10));
    HAC_CHECK_EQ_INT(ink_edge(BACK_X + 10, end - 10, false), BACK_X + 10);  // the outline's
    // Within it, between its lines: the angle, and the menu's name.
    HAC_CHECK(clear(BACK_X + 2, BACK_Y + 10, BACK_ANGLE_X, BACK_BOTTOM - 10));
    HAC_CHECK(framebuffer_get_pixel(&g_fb, BACK_ANGLE_X, 36) == INK_PRIMARY);
    HAC_CHECK(
        clear(BACK_ANGLE_X + home_icons.back.width, BACK_Y + 2, BACK_WORD_X, BACK_BOTTOM - 2));
    HAC_CHECK(!clear(BACK_WORD_X, 24, BACK_WORD_X + 1, 48));
    HAC_CHECK(!clear(end - 21, 24, end - 20, 48));
    HAC_CHECK(clear(end - 20, BACK_Y + 2, end - 10, BACK_BOTTOM - 2));
}

static void check_what_it_has(const page_t *page, const look_t *look)
{
    int32_t after = HOUSE_REACH_W;
    if (page->title != WORD_MENU) {
        check_the_way_back(look);
        after = back_end(look);
    }
    // The name, in the middle of the panel to half a pixel, clear of what is before it, and
    // nothing after it.
    const int32_t left = ink_edge(after, PANEL_W, false);
    const int32_t right = ink_edge(after, PANEL_W, true) + 1;
    const char *title = language_of(look)->words[page->title];
    HAC_CHECK_EQ_INT(right - left, gfx_text_ink(&font_roboto_text_40, title).width);
    HAC_CHECK(abs(left + right - PANEL_W) <= 1);
    HAC_CHECK(left > after + 60);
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
    const bool on_menu = page->title == WORD_MENU;
    const int32_t back_until = on_menu ? 0 : back_end(look) + BACK_REACH_PAST;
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
                     on_menu ? MENU_NOTHING : MENU_BACK);
}

static void the_house_leads_home_and_the_button_beside_it_to_the_menu(void)
{
    on_every_page_in_every_language(check_what_answers);
}

int main(void)
{
    framebuffer_init(&g_fb, g_pixels, sizeof(g_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    HAC_RUN(every_page_has_the_same_header_with_its_own_name);
    HAC_RUN(the_house_leads_home_and_the_button_beside_it_to_the_menu);
    return hac_test_summary();
}
