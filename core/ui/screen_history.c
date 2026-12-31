// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_history.h"

#include <math.h>
#include <stdbool.h>
#include <stddef.h>

#include "ui/button.h"
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/home_icons.h"
#include "ui/ink.h"
#include "ui/language.h"
#include "ui/view_model.h"

#define RIGHT_EDGE 940  // where whatever is at the right ends

// From when to when, at the header's right: two dates with their times and a line between them.
#define RANGE_BASELINE 46
#define RANGE_TIME_GAP 10
#define RANGE_DASH_GAP 9
#define RANGE_DASH_W 16
#define RANGE_DASH_Y 35
#define RANGE_DASH_PX 2
#define RANGE_TITLE_GAP 14

// Under the header: the unit over the numbers at the graph's side, and three numbers after what
// each of them is.
#define NUMBERS_BASELINE 134
#define UNIT_RIGHT 90
#define UNIT_ROOM 70  // CHOICE, the owner's: from here on in a smaller size
#define NUMBERS_X 156
#define NUMBERS_STEP 280
#define NUMBER_X 46  // from its sign's place
#define SIGN_Y 94
#define SIGN_LINE_X 14
#define SIGN_LINE_W 2
#define SIGN_LINE_H 40
#define SIGN_BAR_X 1
#define SIGN_BAR_W 28
#define SIGN_BAR_H 8

#define GRAPH_RIGHT (SCREEN_HISTORY_GRAPH_X + (int32_t)SCREEN_HISTORY_COLUMNS - 1)
#define AXIS_PX 2
// CHOICE, the owner's: how far down from the top the bottom of what is shown is at the most, and
// the least reading. Its ring is so 20 px from the axis or more.
#define SPAN_MAX 234.0f
#define SPAN_TO_LOW 228.0f
#define LEVEL_TEXT_GAP 10   // from what is written to the line
#define LEVEL_TEXT_DOWN 10  // from the line's middle to the text's baseline
#define TIMES_BASELINE 457
#define TIMES_GAP 12     // from one to the next
#define NO_DATA_DOWN 10  // from the graph's middle to the baseline
#define DASH_PX 9
#define DASH_STEP 16
#define CURVE_PX 3
#define RING_R 7
#define RING_LINE 4
#define RING_FREE 2  // white around it

// The row at the foot: the periods between the arrows. Each answers half way to the next one, and
// past its outline up and down.
#define FOOT_Y 472
#define FOOT_H 59
#define FOOT_REACH_Y 463
#define FOOT_REACH_H 77
#define PERIODS_X 95
#define PERIOD_STEP 156
#define PERIOD_W 146
#define PERIOD_REACH 5
#define PERIOD_TEXT_W 130   // CHOICE, the owner's: what is wider is in a smaller size
#define PERIOD_BASELINE 40  // from its top
#define ARROW_REACH_W 80
#define ARROW_REACH_X 10  // from what it answers to its outline: at the frame's side ...
#define ARROW_REACH_IN 5  // ... and at the periods'

static const menu_arrow_t k_arrows[MENU_ARROW_COUNT] = {
    [MENU_ARROW_BACK] = {{MENU_MARGIN, FOOT_Y, BUTTON_CORNER_W, FOOT_H},
                         {MENU_MARGIN - ARROW_REACH_X, FOOT_REACH_Y, ARROW_REACH_W, FOOT_REACH_H},
                         MENU_EARLIER},
    [MENU_ARROW_ON] = {{RIGHT_EDGE - BUTTON_CORNER_W, FOOT_Y, BUTTON_CORNER_W, FOOT_H},
                       {RIGHT_EDGE - BUTTON_CORNER_W - ARROW_REACH_IN, FOOT_REACH_Y, ARROW_REACH_W,
                        FOOT_REACH_H},
                       MENU_LATER},
};

// --- what a tap asks for -------------------------------------------------------------------

static menu_header_t header_of(const look_t *look, const vm_quantity_t *of)
{
    return menu_header_under(language_of(look), WORD_SENSORS, MENU_SENSORS, of->name);
}

static menu_arrows_state_t arrows_of(const graph_stretch_t *stretch)
{
    return (menu_arrows_state_t){.leads = {[MENU_ARROW_BACK] = graph_stretch_has_earlier(stretch),
                                           [MENU_ARROW_ON] = graph_stretch_is_past(stretch)}};
}

rect_t screen_history_period_place(graph_period_t period)
{
    return (rect_t){(uint16_t)(PERIODS_X + (int32_t)period * PERIOD_STEP), FOOT_Y, PERIOD_W,
                    FOOT_H};
}

rect_t screen_history_arrow_place(menu_arrow_side_t side)
{
    return k_arrows[side].place;
}

menu_answer_t screen_history_answer(const look_t *look, quantity_t quantity,
                                    const graph_stretch_t *stretch, uint16_t x, uint16_t y)
{
    if (menu_on_header(y)) {
        const vm_quantity_t of = view_model_describe(quantity, look);
        const menu_header_t header = header_of(look, &of);
        return menu_header_answer(&header, x, y);
    }
    for (int32_t i = 0; i < GRAPH_PERIOD_COUNT; ++i) {
        const rect_t place = screen_history_period_place((graph_period_t)i);
        const rect_t reach = {(uint16_t)(place.x - PERIOD_REACH), FOOT_REACH_Y, PERIOD_STEP,
                              FOOT_REACH_H};
        if (button_reached(&reach, x, y)) {
            return (menu_answer_t){.action = MENU_PERIOD, .period = (graph_period_t)i};
        }
    }
    const menu_arrows_state_t arrows = arrows_of(stretch);
    return menu_arrows_answer(k_arrows, &arrows, x, y);
}

// --- from when to when -----------------------------------------------------------------------

#define RANGE_PARTS 4u

typedef struct {
    const char *text;
    int32_t after;  // up to the next one
} range_part_t;

static void part_range(range_part_t parts[RANGE_PARTS], const graph_range_t *r)
{
    parts[0] = (range_part_t){r->from.date, RANGE_TIME_GAP};
    parts[1] = (range_part_t){r->from.time, 2 * RANGE_DASH_GAP + RANGE_DASH_W};
    parts[2] = (range_part_t){r->to.date, RANGE_TIME_GAP};
    parts[3] = (range_part_t){r->to.time, 0};
}

static const font_t *const k_range_font = &font_roboto_unit_28;

static int32_t range_left(const range_part_t parts[RANGE_PARTS])
{
    int32_t left = RIGHT_EDGE;
    for (size_t i = 0u; i < RANGE_PARTS; ++i) {
        left -= gfx_text_ink(k_range_font, parts[i].text).width + parts[i].after;
    }
    return left;
}

static void draw_range(framebuffer_t *fb, const range_part_t parts[RANGE_PARTS])
{
    int32_t x = range_left(parts);
    for (size_t i = 0u; i < RANGE_PARTS; ++i) {
        x = menu_write(fb, MENU_FROM_X, x, RANGE_BASELINE, k_range_font, parts[i].text,
                       INK_SECONDARY);
        if (i == 1u) {
            gfx_fill_rect(fb, x + RANGE_DASH_GAP, RANGE_DASH_Y, RANGE_DASH_W, RANGE_DASH_PX,
                          ink_in(fb, INK_SECONDARY));
        }
        x += parts[i].after;
    }
}

// --- the numbers -----------------------------------------------------------------------

static void draw_unit(framebuffer_t *fb, const char *unit)
{
    static const font_t *const k_fonts[] = {&font_roboto_unit_33, &font_roboto_unit_30,
                                            &font_roboto_unit_28};
    const size_t last = sizeof(k_fonts) / sizeof(k_fonts[0]) - 1u;
    size_t i = 0u;
    while (i < last && gfx_text_ink(k_fonts[i], unit).width > UNIT_ROOM) {
        ++i;
    }
    (void)menu_write(fb, MENU_UP_TO_X, UNIT_RIGHT, NUMBERS_BASELINE, k_fonts[i], unit,
                     INK_SECONDARY);
}

// A gauge with its bar at `bar_y`.
static void draw_sign(framebuffer_t *fb, int32_t x, int32_t bar_y)
{
    gfx_fill_round_rect(fb, x + SIGN_LINE_X, SIGN_Y, SIGN_LINE_W, SIGN_LINE_H, SIGN_LINE_W / 2,
                        ink_in(fb, INK_SECONDARY));
    gfx_fill_round_rect(fb, x + SIGN_BAR_X, SIGN_Y + bar_y, SIGN_BAR_W, SIGN_BAR_H, SIGN_BAR_H / 2,
                        ink_in(fb, INK_PRIMARY));
}

static void draw_numbers(framebuffer_t *fb, const graph_view_t *g)
{
    const struct {
        int32_t bar_y;
        const char *number;
    } numbers[] = {{29, g->low}, {16, g->mean}, {3, g->high}};
    int32_t x = NUMBERS_X;
    for (size_t i = 0u; i < sizeof(numbers) / sizeof(numbers[0]); ++i, x += NUMBERS_STEP) {
        draw_sign(fb, x, numbers[i].bar_y);
        (void)menu_write(fb, MENU_FROM_X, x + NUMBER_X, NUMBERS_BASELINE, &font_roboto_written_56,
                         numbers[i].number, INK_PRIMARY);
    }
}

// --- the graph -------------------------------------------------------------------------

int32_t screen_history_x(float at)
{
    return SCREEN_HISTORY_GRAPH_X + (int32_t)lroundf(at * (float)(SCREEN_HISTORY_COLUMNS - 1u));
}

int32_t screen_history_y(const graph_view_t *g, float height)
{
    const float span = fminf(SPAN_MAX, SPAN_TO_LOW / fmaxf(0.001f, 1.0f - g->low_at));
    const float up = (float)(SCREEN_HISTORY_AXIS_Y - SCREEN_HISTORY_GRAPH_Y);
    return SCREEN_HISTORY_AXIS_Y - (int32_t)lroundf(up - span * (1.0f - height));
}

static int32_t y_of(const graph_view_t *g, float in_series)
{
    return screen_history_y(g, graph_view_height(g, in_series));
}

static void draw_levels(framebuffer_t *fb, const graph_view_t *g)
{
    for (size_t i = 0u; i < g->level_count; ++i) {
        const graph_mark_t *mark = &g->levels[i];
        const int32_t y = screen_history_y(g, mark->at);
        gfx_hline(fb, SCREEN_HISTORY_GRAPH_X, y, SCREEN_HISTORY_COLUMNS, ink_in(fb, INK_HOME_RULE));
        (void)menu_write(fb, MENU_UP_TO_X, SCREEN_HISTORY_GRAPH_X - LEVEL_TEXT_GAP,
                         y + LEVEL_TEXT_DOWN, &font_roboto_unit_28, mark->text, INK_PRIMARY);
    }
}

static void draw_line_down(framebuffer_t *fb, int32_t x)
{
    gfx_vline(fb, x, SCREEN_HISTORY_GRAPH_Y, SCREEN_HISTORY_GRAPH_H, ink_in(fb, INK_HOME_RULE));
}

// What is written under a line stands about it, or nowhere: a time that would run out into the
// margin or into the one before it is left out, and its line says where it is.
static void draw_times(framebuffer_t *fb, const graph_view_t *g)
{
    const font_t *font = &font_roboto_unit_28;
    int32_t free_from = MENU_MARGIN;
    draw_line_down(fb, SCREEN_HISTORY_GRAPH_X);
    draw_line_down(fb, GRAPH_RIGHT);
    for (size_t i = 0u; i < g->time_count; ++i) {
        const graph_mark_t *mark = &g->times[i];
        const int32_t middle = screen_history_x(mark->at);
        draw_line_down(fb, middle);
        const int32_t width = gfx_text_ink(font, mark->text).width;
        const int32_t x = middle - width / 2;
        if (x < free_from || x + width > RIGHT_EDGE) {
            continue;
        }
        const int32_t end =
            menu_write(fb, MENU_FROM_X, x, TIMES_BASELINE, font, mark->text, INK_PRIMARY);
        free_from = end + TIMES_GAP;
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
            draw_between(fb, last_x, last_y, x, y_of(g, c->first));
        }
        draw_stroke(fb, x, y_of(g, c->high), y_of(g, c->low));
        last_x = x;
        last_y = y_of(g, c->last);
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
    const int32_t y = y_of(g, value);
    draw_disc(fb, x, y, RING_R + RING_FREE, INK_BACKGROUND);
    draw_disc(fb, x, y, RING_R, INK_PRIMARY);
    draw_disc(fb, x, y, RING_R - RING_LINE, INK_BACKGROUND);
}

static void draw_axis(framebuffer_t *fb)
{
    gfx_fill_rect(fb, SCREEN_HISTORY_GRAPH_X, SCREEN_HISTORY_AXIS_Y, SCREEN_HISTORY_COLUMNS,
                  AXIS_PX, ink_in(fb, INK_SECONDARY));
}

static void draw_graph(framebuffer_t *fb, const graph_view_t *g, const history_series_t *s)
{
    draw_levels(fb, g);
    draw_times(fb, g);
    draw_axis(fb);
    draw_mean(fb, y_of(g, history_series_mean(s)));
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
    for (int32_t i = 0; i < GRAPH_PERIOD_COUNT; ++i) {
        const rect_t place = screen_history_period_place((graph_period_t)i);
        const button_inks_t inks =
            button_draw(fb, &place, (i == (int32_t)chosen) ? BUTTON_CHOSEN : BUTTON_AVAILABLE);
        const char *name = language->words[k_words[i]];
        const bool wide = gfx_text_ink(&font_roboto_text_32, name).width > PERIOD_TEXT_W;
        (void)menu_write(fb, MENU_ABOUT_X, place.x + place.w / 2, place.y + PERIOD_BASELINE,
                         wide ? &font_roboto_value_30 : &font_roboto_text_32, name, inks.ink);
    }
}

void screen_history_render(framebuffer_t *fb, const look_t *look, quantity_t quantity,
                           const graph_stretch_t *stretch, const history_series_t *series,
                           const time_zone_t *zone)
{
    const language_t *language = language_of(look);
    const vm_quantity_t of = view_model_describe(quantity, look);
    graph_range_t range;
    graph_view_range(&range, stretch, zone, language);
    range_part_t parts[RANGE_PARTS];
    part_range(parts, &range);
    menu_header_t header = header_of(look, &of);
    header.title_end = range_left(parts) - RANGE_TITLE_GAP;
    menu_draw_page(fb, &header);
    draw_range(fb, parts);

    graph_view_t g;
    graph_view_build(&g, series, quantity, stretch->period, zone, look);
    draw_unit(fb, of.unit);
    draw_numbers(fb, &g);
    if (g.any) {
        draw_graph(fb, &g, series);
    } else {
        draw_no_data(fb, language);
    }
    const menu_arrows_state_t arrows = arrows_of(stretch);
    menu_draw_arrows(fb, k_arrows, &arrows);
    draw_periods(fb, stretch->period, language);
}
