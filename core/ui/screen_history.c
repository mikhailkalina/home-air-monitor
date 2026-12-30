// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_history.h"

#include <math.h>
#include <stddef.h>

#include "text/text_append.h"
#include "ui/button.h"
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/home_icons.h"
#include "ui/ink.h"
#include "ui/language.h"
#include "ui/view_model.h"

// The three numbers, each after its word.
#define NUMBERS_BASELINE 134
#define NUMBERS_STEP 312
#define NUMBER_GAP 16

#define GRAPH_RIGHT (SCREEN_HISTORY_GRAPH_X + (int32_t)SCREEN_HISTORY_COLUMNS - 1)
#define GRAPH_BOTTOM (SCREEN_HISTORY_GRAPH_Y + SCREEN_HISTORY_GRAPH_H - 1)
#define AXIS_PX 2
#define LEVEL_FREE_PX 6     // a line across that is nearer to the axis than this is not drawn
#define LEVEL_TEXT_GAP 10   // from what is written to the line
#define LEVEL_TEXT_DOWN 10  // from the line's middle to the text's baseline
#define TIME_TEXT_DOWN 34   // from the axis
#define NO_DATA_DOWN 10     // from the graph's middle to the baseline
#define DASH_PX 9
#define DASH_STEP 16
#define CURVE_PX 3
#define RING_R 7
#define RING_LINE 4
#define RING_FREE 2  // white around it

// --- the header --------------------------------------------------------------------------

// The way back is the same whatever the title says.
static menu_header_t header_of(const vm_quantity_t *of)
{
    return (menu_header_t){.back = of->name, .title = ""};
}

// What the graph is of, or when it was: in smaller letters, or it would reach the buttons.
static void say_title(menu_header_t *header, char *title, size_t cap, const vm_quantity_t *of,
                      const graph_stretch_t *stretch, const time_zone_t *zone,
                      const language_t *language)
{
    header->title = title;
    if (graph_stretch_is_past(stretch)) {
        header->title_font = &font_roboto_text_32;
        graph_view_when(title, cap, stretch, zone, language);
        return;
    }
    size_t len = text_append_str(title, cap, 0u, language->words[WORD_HISTORY]);
    if (of->unit[0] != '\0') {
        len = text_append_str(title, cap, len, ", ");
        (void)text_append_str(title, cap, len, of->unit);
    }
}

// A button, or where it leads nowhere what would be on it.
static void draw_step(framebuffer_t *fb, int32_t x, const icon_t *angle, bool leads)
{
    const rect_t place = {(uint16_t)x, BUTTON_BAR_Y, BUTTON_CORNER_W, BUTTON_BAR_H};
    if (leads) {
        (void)button_draw(fb, &place, false);
    }
    icon_draw(fb, x + (BUTTON_CORNER_W - angle->width) / 2, BUTTON_BAR_Y + BUTTON_BAR_H / 2, angle,
              leads ? INK_PRIMARY : INK_HOME_FAINT);
}

static void draw_steps(framebuffer_t *fb, const graph_stretch_t *stretch)
{
    draw_step(fb, SCREEN_HISTORY_EARLIER_X, &home_icons.back, graph_stretch_has_earlier(stretch));
    draw_step(fb, SCREEN_HISTORY_LATER_X, &home_icons.on, graph_stretch_is_past(stretch));
}

// What a tap on the header's right end asks for.
static menu_action_t step_at(const graph_stretch_t *stretch, uint16_t x)
{
    const int32_t between =
        (SCREEN_HISTORY_EARLIER_X + BUTTON_CORNER_W + SCREEN_HISTORY_LATER_X) / 2;
    if (x >= between) {
        return graph_stretch_is_past(stretch) ? MENU_LATER : MENU_NOTHING;
    }
    return graph_stretch_has_earlier(stretch) ? MENU_EARLIER : MENU_NOTHING;
}

menu_answer_t screen_history_answer(const look_t *look, quantity_t quantity,
                                    const graph_stretch_t *stretch, uint16_t x, uint16_t y)
{
    if (y < BUTTON_BAR_REACH_H && x >= SCREEN_HISTORY_STEP_REACH_X) {
        return (menu_answer_t){.action = step_at(stretch, x)};
    }
    if (menu_line_at(y) == MENU_NO_LINE) {
        const vm_quantity_t of = view_model_describe(quantity, look);
        const menu_header_t header = header_of(&of);
        return menu_header_answer(&header, x, y);
    }
    const int32_t from_left = x - MENU_MARGIN + SCREEN_HISTORY_PERIOD_GAP / 2;
    const int32_t period = from_left / (SCREEN_HISTORY_PERIOD_W + SCREEN_HISTORY_PERIOD_GAP);
    if (y < SCREEN_HISTORY_PERIODS_Y || from_left < 0 || period >= GRAPH_PERIOD_COUNT) {
        return (menu_answer_t){.action = MENU_NOTHING};
    }
    return (menu_answer_t){.action = MENU_PERIOD, .period = (graph_period_t)period};
}

// --- the numbers -----------------------------------------------------------------------

static void draw_numbers(framebuffer_t *fb, const graph_view_t *g, const language_t *language)
{
    const struct {
        word_t word;
        const char *number;
    } k_numbers[] = {{WORD_MIN, g->low}, {WORD_MEAN, g->mean}, {WORD_MAX, g->high}};
    const uint8_t ink = ink_in(fb, INK_PRIMARY);
    int32_t x = MENU_MARGIN;
    for (size_t i = 0u; i < sizeof(k_numbers) / sizeof(k_numbers[0]); ++i, x += NUMBERS_STEP) {
        const char *word = language->words[k_numbers[i].word];
        const gfx_ink_t inked = gfx_text_ink(&font_roboto_value_30, word);
        (void)gfx_draw_text(fb, x - inked.left, NUMBERS_BASELINE, &font_roboto_value_30, word, ink);
        const int32_t left = gfx_text_ink(&font_roboto_written_56, k_numbers[i].number).left;
        (void)gfx_draw_text(fb, x + inked.width + NUMBER_GAP - left, NUMBERS_BASELINE,
                            &font_roboto_written_56, k_numbers[i].number, ink);
    }
}

// --- the graph -------------------------------------------------------------------------

static int32_t y_at(float height)
{
    return GRAPH_BOTTOM - (int32_t)lroundf(height * (float)(SCREEN_HISTORY_GRAPH_H - 1));
}

static void draw_levels(framebuffer_t *fb, const graph_view_t *g)
{
    const font_t *font = &font_roboto_unit_28;
    for (size_t i = 0u; i < g->level_count; ++i) {
        const graph_mark_t *mark = &g->levels[i];
        const int32_t y = y_at(mark->at);
        if (GRAPH_BOTTOM - y > LEVEL_FREE_PX) {
            gfx_hline(fb, SCREEN_HISTORY_GRAPH_X, y, SCREEN_HISTORY_COLUMNS,
                      ink_in(fb, INK_HOME_RULE));
        }
        const gfx_ink_t inked = gfx_text_ink(font, mark->text);
        const int32_t x = SCREEN_HISTORY_GRAPH_X - LEVEL_TEXT_GAP - inked.width;
        (void)gfx_draw_text(fb, x - inked.left, y + LEVEL_TEXT_DOWN, font, mark->text,
                            ink_in(fb, INK_PRIMARY));
    }
}

// What is written under a line stands about it, but for one that would run out into the margin: no
// two lines are so near that their texts would meet (tests/unit/test_screen_history.c).
static void draw_times(framebuffer_t *fb, const graph_view_t *g)
{
    const font_t *font = &font_roboto_unit_28;
    for (size_t i = 0u; i < g->time_count; ++i) {
        const graph_mark_t *mark = &g->times[i];
        const int32_t line_x = SCREEN_HISTORY_GRAPH_X +
                               (int32_t)lroundf(mark->at * (float)(SCREEN_HISTORY_COLUMNS - 1u));
        gfx_vline(fb, line_x, SCREEN_HISTORY_GRAPH_Y, SCREEN_HISTORY_GRAPH_H,
                  ink_in(fb, INK_HOME_RULE));
        const gfx_ink_t inked = gfx_text_ink(font, mark->text);
        const int32_t x = line_x - inked.width / 2;
        if (x + inked.width <= (int32_t)fb->width - MENU_MARGIN) {
            (void)gfx_draw_text(fb, x - inked.left, GRAPH_BOTTOM + TIME_TEXT_DOWN, font, mark->text,
                                ink_in(fb, INK_PRIMARY));
        }
    }
}

static void draw_mean(framebuffer_t *fb, int32_t y)
{
    for (int32_t x = SCREEN_HISTORY_GRAPH_X; x <= GRAPH_RIGHT; x += DASH_STEP) {
        const int32_t left = GRAPH_RIGHT + 1 - x;
        gfx_fill_rect(fb, x, y - 1, (left < DASH_PX) ? left : DASH_PX, 2, ink_in(fb, INK_PRIMARY));
    }
}

// The curve in one column, from one height to the other.
static void draw_stroke(framebuffer_t *fb, int32_t x, int32_t y_a, int32_t y_b)
{
    const int32_t top = (y_a < y_b) ? y_a : y_b;
    const int32_t high = (y_a < y_b) ? y_b - y_a : y_a - y_b;
    gfx_fill_rect(fb, x - CURVE_PX / 2, top - CURVE_PX / 2, CURVE_PX, high + CURVE_PX,
                  ink_in(fb, INK_PRIMARY));
}

// From a column with values to the next one, straight over those without.
static void draw_between(framebuffer_t *fb, int32_t x_a, int32_t y_a, int32_t x_b, int32_t y_b)
{
    int32_t y = y_a;
    for (int32_t x = x_a + 1; x <= x_b; ++x) {
        const int32_t next = y_a + (y_b - y_a) * (x - x_a) / (x_b - x_a);
        draw_stroke(fb, x, y, next);
        y = next;
    }
}

static void draw_curve(framebuffer_t *fb, const graph_view_t *g, const history_series_t *s)
{
    int32_t last_x = 0;
    int32_t last_y = 0;
    for (uint32_t i = 0u; i < s->columns; ++i) {
        const history_column_t *c = &s->column[i];
        if (!c->any) {
            continue;
        }
        const int32_t x = SCREEN_HISTORY_GRAPH_X + (int32_t)i;
        if (c->joined) {
            draw_between(fb, last_x, last_y, x, y_at(graph_view_height(g, c->first)));
        }
        draw_stroke(fb, x, y_at(graph_view_height(g, c->high)), y_at(graph_view_height(g, c->low)));
        last_x = x;
        last_y = y_at(graph_view_height(g, c->last));
    }
}

static void draw_disc(framebuffer_t *fb, int32_t x, int32_t y, int32_t r, uint8_t gray)
{
    gfx_fill_round_rect(fb, x - r, y - r, 2 * r + 1, 2 * r + 1, r, ink_in(fb, gray));
}

static void draw_ring(framebuffer_t *fb, const graph_view_t *g, const history_series_t *s,
                      uint32_t at_s, int16_t value)
{
    const int32_t x = SCREEN_HISTORY_GRAPH_X + (int32_t)history_series_column(s, at_s);
    const int32_t y = y_at(graph_view_height(g, value));
    draw_disc(fb, x, y, RING_R + RING_FREE, INK_BACKGROUND);
    draw_disc(fb, x, y, RING_R, INK_PRIMARY);
    draw_disc(fb, x, y, RING_R - RING_LINE, INK_BACKGROUND);
}

static void draw_axis(framebuffer_t *fb)
{
    gfx_fill_rect(fb, SCREEN_HISTORY_GRAPH_X, GRAPH_BOTTOM, SCREEN_HISTORY_COLUMNS, AXIS_PX,
                  ink_in(fb, INK_SECONDARY));
}

static void draw_graph(framebuffer_t *fb, const graph_view_t *g, const history_series_t *s)
{
    draw_levels(fb, g);
    draw_times(fb, g);
    draw_axis(fb);
    draw_mean(fb, y_at(graph_view_height(g, history_series_mean(s))));
    draw_curve(fb, g, s);
    draw_ring(fb, g, s, s->low_s, s->low);
    draw_ring(fb, g, s, s->high_s, s->high);
}

static void draw_no_data(framebuffer_t *fb, const language_t *language)
{
    draw_axis(fb);
    gfx_draw_text_centred(fb, SCREEN_HISTORY_GRAPH_Y + SCREEN_HISTORY_GRAPH_H / 2 + NO_DATA_DOWN,
                          &font_roboto_value_30, language->words[WORD_NO_DATA],
                          ink_in(fb, INK_PRIMARY));
}

// --- all of it ----------------------------------------------------------------------------

static void draw_periods(framebuffer_t *fb, graph_period_t chosen, const language_t *language)
{
    static const word_t k_words[GRAPH_PERIOD_COUNT] = {[GRAPH_HOUR] = WORD_HOUR,
                                                       [GRAPH_8_HOURS] = WORD_8_HOURS,
                                                       [GRAPH_DAY] = WORD_DAY,
                                                       [GRAPH_WEEK] = WORD_WEEK,
                                                       [GRAPH_MONTH] = WORD_MONTH};
    int32_t x = MENU_MARGIN;
    for (int32_t i = 0; i < GRAPH_PERIOD_COUNT; ++i) {
        const button_inks_t inks = menu_draw_button(fb, x, SCREEN_HISTORY_PERIODS_Y,
                                                    SCREEN_HISTORY_PERIOD_W, i == (int32_t)chosen);
        menu_draw_button_text(fb, x + SCREEN_HISTORY_PERIOD_W / 2, SCREEN_HISTORY_PERIODS_Y,
                              language->words[k_words[i]], inks.ink);
        x += SCREEN_HISTORY_PERIOD_W + SCREEN_HISTORY_PERIOD_GAP;
    }
}

void screen_history_render(framebuffer_t *fb, const look_t *look, quantity_t quantity,
                           const graph_stretch_t *stretch, const history_series_t *series,
                           const time_zone_t *zone)
{
    const language_t *language = language_of(look);
    const vm_quantity_t of = view_model_describe(quantity, look);
    char title[LANGUAGE_TEXT_MAX];
    menu_header_t header = header_of(&of);
    say_title(&header, title, sizeof(title), &of, stretch, zone, language);
    menu_draw_page(fb, &header);
    draw_steps(fb, stretch);

    graph_view_t g;
    graph_view_build(&g, series, quantity, stretch->period, zone, look);
    draw_numbers(fb, &g, language);
    if (g.any) {
        draw_graph(fb, &g, series);
    } else {
        draw_no_data(fb, language);
    }
    draw_periods(fb, stretch->period, language);
}
