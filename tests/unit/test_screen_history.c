// SPDX-License-Identifier: Apache-2.0
//
// The history's screen (core/ui/screen_history.h): the curve is where its values are, a period
// answers where it is drawn, and in every language and unit what is written has room and no
// character of it is missing. What is written is test_graph_view.c's, the header
// test_menu_header.c's, and how it looks the golden frames' (tests/golden/).

#include "ui/screen_history.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

#include "config/look.h"
#include "empty_box.h"
#include "fingers.h"
#include "frame/framebuffer.h"
#include "hac_test.h"
#include "history/history.h"
#include "pixels.h"
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/graph_view.h"
#include "ui/ink.h"
#include "ui/language.h"
#include "ui/menu_parts.h"
#include "ui/screen_sensors.h"
#include "ui/view_model.h"

#define PANEL_W 960
#define PANEL_H 540
#define NOW_S 1798554000u  // 2026-12-29T14:20:00Z
#define GRAPH_X SCREEN_HISTORY_GRAPH_X
#define GRAPH_Y SCREEN_HISTORY_GRAPH_Y
#define GRAPH_RIGHT (GRAPH_X + (int32_t)SCREEN_HISTORY_COLUMNS)
#define AXIS_Y (GRAPH_Y + SCREEN_HISTORY_GRAPH_H - 1)
#define RING_REACH 10  // from the middle of a ring to the end of the white around it
#define NUMBERS_TOP 80
#define NUMBERS_BOTTOM 146
#define NUMBERS_STEP 312
#define NUMBERS_APART 10  // white between two of the three, at the least
#define TIMES_APART 10    // ... and between two times
#define LEVEL_FREE_PX 6   // a line nearer to the axis than this would be a part of it

static uint8_t g_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_fb;
static history_series_t g_series;
static look_t g_look;
static time_zone_t g_zone;

static bool clear(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    return pixels_clear(&g_fb, x0, y0, x1, y1);
}

static bool black(int32_t x, int32_t y)
{
    return framebuffer_get_pixel(&g_fb, x, y) == INK_PRIMARY;
}

static void setup(void)
{
    g_look = look_default();
    g_zone = time_zone_eu(120);
}

static void begin(graph_period_t period)
{
    history_series_begin(&g_series, NOW_S - graph_period_s(period), NOW_S, SCREEN_HISTORY_COLUMNS);
}

static void add(uint32_t before_now_s, int16_t value)
{
    history_series_add(&g_series, NOW_S - before_now_s, value);
}

// One that ends now, with a month of records before it.
static graph_stretch_t up_to_now(graph_period_t period)
{
    return (graph_stretch_t){period, NOW_S, NOW_S, NOW_S - 60u * 24u * 3600u};
}

static void draw(quantity_t quantity, graph_period_t period)
{
    const graph_stretch_t stretch = up_to_now(period);
    screen_history_render(&g_fb, &g_look, quantity, &stretch, &g_series, &g_zone);
}

static menu_answer_t answer_at(uint16_t x, uint16_t y)
{
    const graph_stretch_t stretch = up_to_now(GRAPH_HOUR);
    return screen_history_answer(&g_look, QUANTITY_CO2, &stretch, x, y);
}

// Where the curve has `value` of the quantity it was drawn of.
static int32_t y_of(quantity_t quantity, graph_period_t period, int16_t value)
{
    graph_view_t g;
    graph_view_build(&g, &g_series, quantity, period, &g_zone, &g_look);
    return AXIS_Y -
           (int32_t)lroundf(graph_view_height(&g, value) * (float)(SCREEN_HISTORY_GRAPH_H - 1));
}

static int32_t x_of(uint32_t before_now_s)
{
    return GRAPH_X + (int32_t)history_series_column(&g_series, NOW_S - before_now_s);
}

// --- the curve ---------------------------------------------------------------------------

// Two levels, each half an hour: a line at the height of each, none at the other's, and one that
// joins them.
static void the_curve_is_where_its_values_are(void)
{
    setup();
    begin(GRAPH_HOUR);
    for (uint32_t before = 3600u; before > 1800u; before -= 60u) {
        add(before, 600);
    }
    for (uint32_t before = 1800u; before > 0u; before -= 60u) {
        add(before, 1400);
    }
    add(0u, 1400);
    draw(QUANTITY_CO2, GRAPH_HOUR);
    const int32_t low_y = y_of(QUANTITY_CO2, GRAPH_HOUR, 600);
    const int32_t high_y = y_of(QUANTITY_CO2, GRAPH_HOUR, 1400);
    HAC_CHECK(high_y > GRAPH_Y && high_y < low_y && low_y < AXIS_Y);
    for (int32_t x = x_of(3600u) + 20; x < x_of(1860u) - 5; ++x) {
        HAC_CHECK(black(x, low_y) && !black(x, high_y));
    }
    for (int32_t x = x_of(1800u) + 20; x < GRAPH_RIGHT; ++x) {
        HAC_CHECK(black(x, high_y) && !black(x, low_y));
    }
    unsigned rows = 0u;
    for (int32_t y = high_y + RING_REACH; y <= low_y; ++y) {
        bool any = false;
        for (int32_t x = x_of(1860u); x <= x_of(1800u); ++x) {
            any = any || black(x, y);
        }
        rows += any ? 1u : 0u;
    }
    HAC_CHECK_EQ_INT((int)rows, low_y - high_y - RING_REACH + 1);
}

// A peak of one minute is as high in a week's graph as in an hour's, and has the ring.
static void a_short_peak_is_in_a_weeks_graph(void)
{
    setup();
    begin(GRAPH_WEEK);
    for (uint32_t before = 7u * 86400u; before > 0u; before -= 300u) {
        add(before, (before == 300000u) ? 2400 : 600);
    }
    draw(QUANTITY_CO2, GRAPH_WEEK);
    const int32_t x = x_of(300000u);
    const int32_t top = y_of(QUANTITY_CO2, GRAPH_WEEK, 2400);
    const int32_t foot = y_of(QUANTITY_CO2, GRAPH_WEEK, 600);
    HAC_CHECK(framebuffer_get_pixel(&g_fb, x, top) == INK_BACKGROUND);  // within the ring
    HAC_CHECK(black(x - 6, top) && black(x + 6, top) && black(x, top - 6) && black(x, top + 6));
    unsigned rows = 0u;
    for (int32_t y = top + RING_REACH; y < foot; ++y) {
        rows += black(x, y) ? 1u : 0u;
    }
    HAC_CHECK_EQ_INT((int)rows, foot - top - RING_REACH);
}

// While nothing was measured there is no line, and at the time's either side the curve goes on.
static void a_gap_has_no_curve(void)
{
    setup();
    begin(GRAPH_8_HOURS);
    for (uint32_t before = 8u * 3600u; before > 6u * 3600u; before -= 60u) {
        add(before, 700);
    }
    for (uint32_t before = 2u * 3600u; before > 0u; before -= 60u) {
        add(before, 700);
    }
    draw(QUANTITY_CO2, GRAPH_8_HOURS);
    // The mean's dashes lie on the curve of a level series, two pixels high; the curve has three.
    const int32_t y = y_of(QUANTITY_CO2, GRAPH_8_HOURS, 700) + 1;
    for (int32_t x = x_of(6u * 3600u) + 5; x < x_of(2u * 3600u) - 5; ++x) {
        HAC_CHECK(!black(x, y));
    }
    HAC_CHECK(black(x_of(7u * 3600u), y) && black(x_of(3600u), y));
}

// A single value, as after the first minute, is there; and nothing is not.
static void one_value_is_a_ring_and_none_a_word(void)
{
    setup();
    begin(GRAPH_DAY);
    add(0u, 700);
    draw(QUANTITY_CO2, GRAPH_DAY);
    const int32_t y = y_of(QUANTITY_CO2, GRAPH_DAY, 700);
    HAC_CHECK(black(GRAPH_RIGHT - 1 - 6, y));
    static uint8_t with_one[sizeof(g_pixels)];
    memcpy(with_one, g_pixels, sizeof(with_one));

    begin(GRAPH_DAY);
    draw(QUANTITY_CO2, GRAPH_DAY);
    HAC_CHECK(memcmp(with_one, g_pixels, sizeof(with_one)) != 0);
    const int32_t half = gfx_measure_text_ink(&font_roboto_value_30,
                                              languages[LANGUAGE_ENGLISH].words[WORD_NO_DATA]) /
                         2;
    HAC_CHECK(clear(GRAPH_X, GRAPH_Y, PANEL_W / 2 - half - 2, AXIS_Y - 1));
    HAC_CHECK(!clear(PANEL_W / 2 - half, GRAPH_Y, PANEL_W / 2 + half, AXIS_Y - 1));
    memcpy(with_one, g_pixels, sizeof(with_one));
    const graph_stretch_t day = up_to_now(GRAPH_DAY);
    screen_history_render(&g_fb, &g_look, QUANTITY_CO2, &day, NULL, &g_zone);
    HAC_CHECK(memcmp(with_one, g_pixels, sizeof(with_one)) == 0);
}

// --- the periods ---------------------------------------------------------------------------

static void a_period_answers_where_it_is_drawn(void)
{
    setup();
    begin(GRAPH_HOUR);
    for (int i = 0; i < GRAPH_PERIOD_COUNT; ++i) {
        const graph_period_t period = (graph_period_t)i;
        const finger_at_t middle = on_period(period);
        const uint16_t left = (uint16_t)(middle.x - SCREEN_HISTORY_PERIOD_W / 2);
        const uint16_t xs[] = {left, middle.x, (uint16_t)(left + SCREEN_HISTORY_PERIOD_W - 1)};
        const uint16_t ys[] = {SCREEN_HISTORY_PERIODS_Y, PANEL_H - 1};
        for (size_t at = 0u; at < 6u; ++at) {
            const menu_answer_t a = answer_at(xs[at % 3u], ys[at / 3u]);
            HAC_CHECK_EQ_INT(a.action, MENU_PERIOD);
            HAC_CHECK_EQ_INT(a.period, period);
        }
        draw(QUANTITY_CO2, period);
        for (int other = 0; other < GRAPH_PERIOD_COUNT; ++other) {  // the chosen one is black
            const finger_at_t at = on_period((graph_period_t)other);
            const int32_t x = at.x - SCREEN_HISTORY_PERIOD_W / 2 + 6;
            HAC_CHECK(pixels_all(&g_fb, (other == i) ? INK_PRIMARY : INK_BACKGROUND, x, at.y - 15,
                                 x + 5, at.y + 15));
        }
    }
}

static void beside_the_periods_there_is_nothing(void)
{
    setup();
    const uint16_t y = on_period(GRAPH_WEEK).y;
    const uint16_t xs[] = {0u, PANEL_W - 1};
    for (size_t i = 0u; i < 2u; ++i) {
        HAC_CHECK_EQ_INT(answer_at(xs[i], y).action, MENU_NOTHING);
    }
}

static void the_graph_and_the_numbers_are_nothing_to_tap(void)
{
    setup();
    for (int32_t y = MENU_FIRST_LINE_Y; y < SCREEN_HISTORY_PERIODS_Y; y += 10) {
        for (uint16_t x = 0u; x < PANEL_W; x = (uint16_t)(x + 40u)) {
            HAC_CHECK_EQ_INT(answer_at(x, (uint16_t)y).action, MENU_NOTHING);
        }
    }
}

// --- a step back, and one forth ------------------------------------------------------------

// The `x` of a step's button, and what it asks for.
static void check_a_step(const graph_stretch_t *s, int32_t x, bool leads, menu_action_t action)
{
    // In the same frame as the house, or none; the angle black, or grey.
    HAC_CHECK(pixels_all(&g_fb, leads ? INK_SECONDARY : INK_BACKGROUND, x, 20, x + 2, 53));
    HAC_CHECK(pixels_all(&g_fb, leads ? INK_SECONDARY : INK_BACKGROUND, x + 63, 20, x + 65, 53));
    unsigned angle = 0u;
    for (int32_t at = x + 10; at < x + 55; ++at) {
        for (int32_t y = 12; y < 62; ++y) {
            const uint8_t ink = framebuffer_get_pixel(&g_fb, at, y);
            HAC_CHECK(ink == INK_BACKGROUND || ink == (leads ? INK_PRIMARY : INK_HOME_FAINT));
            angle += (ink != INK_BACKGROUND) ? 1u : 0u;
        }
    }
    HAC_CHECK(angle > 100u);
    const int32_t from = (x == SCREEN_HISTORY_EARLIER_X) ? SCREEN_HISTORY_STEP_REACH_X : x - 5;
    const int32_t until = (x == SCREEN_HISTORY_EARLIER_X) ? x + 70 : PANEL_W;
    for (int32_t at = from; at < until; ++at) {
        for (int32_t y = 0; y < 80; y += 71) {
            HAC_CHECK_EQ_INT(
                screen_history_answer(&g_look, QUANTITY_CO2, s, (uint16_t)at, (uint16_t)y).action,
                leads ? action : MENU_NOTHING);
        }
    }
    HAC_CHECK_EQ_INT(
        screen_history_answer(&g_look, QUANTITY_CO2, s, (uint16_t)(x + 30), 72u).action,
        MENU_NOTHING);
}

static void a_step_leads_only_to_where_something_is(void)
{
    setup();
    const uint32_t hour_s = 3600u;
    const graph_stretch_t k_cases[] = {
        {GRAPH_HOUR, 0u, 0u, 0u},                                  // no clock
        {GRAPH_HOUR, NOW_S, NOW_S, 0u},                            // no records
        {GRAPH_HOUR, NOW_S, NOW_S, NOW_S - hour_s},                // all of them in it
        {GRAPH_HOUR, NOW_S, NOW_S, NOW_S - hour_s - 1u},           // one before it
        {GRAPH_HOUR, NOW_S - hour_s, NOW_S, NOW_S - 3u * hour_s},  // on either side
        {GRAPH_HOUR, NOW_S - hour_s, NOW_S, NOW_S - 2u * hour_s},  // the first of them
    };
    static const bool k_earlier[] = {false, false, false, true, true, false};
    static const bool k_later[] = {false, false, false, false, true, true};
    begin(GRAPH_HOUR);
    for (size_t i = 0u; i < sizeof(k_cases) / sizeof(k_cases[0]); ++i) {
        screen_history_render(&g_fb, &g_look, QUANTITY_CO2, &k_cases[i], &g_series, &g_zone);
        check_a_step(&k_cases[i], SCREEN_HISTORY_EARLIER_X, k_earlier[i], MENU_EARLIER);
        check_a_step(&k_cases[i], SCREEN_HISTORY_LATER_X, k_later[i], MENU_LATER);
    }
}

// Beside the longest name that leads back, and before the steps: when it was, in every language.
static void when_it_was_has_room_in_the_header(void)
{
    setup();
    begin(GRAPH_HOUR);
    for (int i = 0; i < LANGUAGE_COUNT * GRAPH_PERIOD_COUNT * SCREEN_SENSORS_LINE_COUNT; ++i) {
        const quantity_t quantity = screen_sensors_lines[i % SCREEN_SENSORS_LINE_COUNT];
        const int rest = i / SCREEN_SENSORS_LINE_COUNT;
        const graph_period_t period = (graph_period_t)(rest % GRAPH_PERIOD_COUNT);
        g_look.chosen[LOOK_LANGUAGE] = (uint8_t)(rest / GRAPH_PERIOD_COUNT);
        const graph_stretch_t past = {period, NOW_S - 1u, NOW_S, 1u};
        screen_history_render(&g_fb, &g_look, quantity, &past, &g_series, &g_zone);
        const char *back = view_model_describe(quantity, &g_look).name;
        const int32_t back_end =
            MENU_BACK_X + 52 + gfx_text_ink(&font_roboto_text_32, back).width + 20;
        HAC_CHECK(clear(back_end, 0, back_end + 24, 70));
        char when[LANGUAGE_TEXT_MAX];
        graph_view_when(when, sizeof(when), &past, &g_zone, language_of(&g_look));
        const int32_t wide = gfx_text_ink(&font_roboto_text_32, when).width;
        HAC_CHECK(back_end + 24 + wide <= SCREEN_HISTORY_STEP_REACH_X);
        HAC_CHECK(!clear(back_end + 24, 0, back_end + 24 + wide, 70));
        HAC_CHECK(clear(SCREEN_HISTORY_STEP_REACH_X, 0, SCREEN_HISTORY_EARLIER_X, 70));
        HAC_CHECK(!has_an_empty_box(&g_fb, &font_roboto_text_32, INK_PRIMARY, INK_BACKGROUND));
    }
}

// --- room, in every language and unit --------------------------------------------------------

static void check_the_room(quantity_t quantity, graph_period_t period, int32_t left_margin)
{
    draw(quantity, period);
    // The three numbers, apart; whatever is written at the axes, within the margins and off the
    // graph; the times off the buttons. A ring may stand on the graph's end, now.
    for (int32_t i = 1; i < 3; ++i) {
        const int32_t next = MENU_MARGIN + i * NUMBERS_STEP;
        HAC_CHECK(clear(next - NUMBERS_APART, NUMBERS_TOP, next, NUMBERS_BOTTOM));
    }
    HAC_CHECK(clear(0, 0, left_margin, PANEL_H));
    HAC_CHECK(clear(PANEL_W - MENU_MARGIN + RING_REACH, 0, PANEL_W, PANEL_H));
    HAC_CHECK(clear(PANEL_W - MENU_MARGIN, 0, PANEL_W, GRAPH_Y));
    HAC_CHECK(clear(PANEL_W - MENU_MARGIN, AXIS_Y, PANEL_W, PANEL_H));
    HAC_CHECK(clear(GRAPH_X - 10, GRAPH_Y, GRAPH_X - 1, AXIS_Y));
    HAC_CHECK(clear(0, SCREEN_HISTORY_PERIODS_Y - 1, PANEL_W, SCREEN_HISTORY_PERIODS_Y + 8));
}

static void check_the_characters(void)
{
    HAC_CHECK(!has_an_empty_box(&g_fb, &font_roboto_unit_28, INK_PRIMARY, INK_BACKGROUND));
    HAC_CHECK(!has_an_empty_box(&g_fb, &font_roboto_value_30, INK_PRIMARY, INK_BACKGROUND));
    HAC_CHECK(!has_an_empty_box(&g_fb, &font_roboto_written_56, INK_PRIMARY, INK_BACKGROUND));
    HAC_CHECK(!has_an_empty_box(&g_fb, &font_roboto_text_32, INK_PRIMARY, INK_BACKGROUND));
    HAC_CHECK(!has_an_empty_box(&g_fb, &font_roboto_text_32, INK_BACKGROUND, INK_PRIMARY));
}

// Over `period`, from `low` to `high`, as the history has them.
static void check_with_values(quantity_t quantity, graph_period_t period, int16_t low, int16_t high)
{
    begin(period);
    add(graph_period_s(period) / 2u, low);
    add(0u, high);
    // Five digits, which CO2 has past any room's, are nearer to the panel's edge.
    check_the_room(quantity, period, (quantity == QUANTITY_CO2 && high > 9999) ? 5 : MENU_MARGIN);
}

// The widest numbers that a room, or the sensor, may come to.
static void check_the_widest(void)
{
    check_with_values(QUANTITY_CO2, GRAPH_HOUR, 380, 1780);
    check_with_values(QUANTITY_CO2, GRAPH_DAY, 20880, INT16_MAX);
    check_with_values(QUANTITY_IAQ, GRAPH_8_HOURS, 250, 5000);
    check_with_values(QUANTITY_HUMIDITY, GRAPH_WEEK, 0, 10000);
    check_the_characters();
    for (uint8_t unit = 0u; unit < TEMPERATURE_UNIT_COUNT; ++unit) {
        g_look.chosen[LOOK_TEMPERATURE] = unit;
        check_with_values(QUANTITY_TEMPERATURE, GRAPH_WEEK, -2880, -1000);
        check_with_values(QUANTITY_TEMPERATURE, GRAPH_HOUR, 2010, 2288);
        check_the_characters();
    }
    for (uint8_t unit = 0u; unit < PRESSURE_UNIT_COUNT; ++unit) {
        g_look.chosen[LOOK_PRESSURE] = unit;
        check_with_values(QUANTITY_PRESSURE, GRAPH_WEEK, 10020, 10480);
        check_with_values(QUANTITY_PRESSURE, GRAPH_DAY, 10088, 10089);
        check_the_characters();
    }
}

static void what_is_written_has_room_in_every_language(void)
{
    setup();
    for (uint8_t language = 0u; language < LANGUAGE_COUNT; ++language) {
        g_look.chosen[LOOK_LANGUAGE] = language;
        check_the_widest();
        begin(GRAPH_HOUR);  // and the word that there is nothing
        check_the_room(QUANTITY_CO2, GRAPH_HOUR, MENU_MARGIN);
        check_the_characters();
    }
}

// Two texts under the graph, about their lines, do not meet: at any quarter of an hour of the week
// in which the clocks are set back, when an hour of the day comes twice.
static void two_times_are_apart_at_any_hour(void)
{
    setup();
    const uint32_t from_s = 1792713600u;  // 2026-10-23T00:00:00Z
    for (uint32_t quarter = 0u; quarter < 7u * 24u * 4u; ++quarter) {
        const uint32_t now_s = from_s + quarter * 900u;
        for (uint8_t language = 0u; language < LANGUAGE_COUNT; ++language) {
            g_look.chosen[LOOK_LANGUAGE] = language;
            for (int p = 0; p < GRAPH_PERIOD_COUNT; ++p) {
                const graph_period_t period = (graph_period_t)p;
                history_series_begin(&g_series, now_s - graph_period_s(period), now_s,
                                     SCREEN_HISTORY_COLUMNS);
                history_series_add(&g_series, now_s, 600);
                graph_view_t g;
                graph_view_build(&g, &g_series, QUANTITY_CO2, period, &g_zone, &g_look);
                float free_from = 0.0f;
                for (size_t i = 0u; i < g.time_count; ++i) {
                    const float half =
                        (float)gfx_text_ink(&font_roboto_unit_28, g.times[i].text).width / 2.0f;
                    const float x =
                        (float)GRAPH_X + g.times[i].at * (float)(SCREEN_HISTORY_COLUMNS - 1u);
                    HAC_CHECK(x - half >= free_from);
                    free_from = x + half + TIMES_APART;
                }
            }
        }
    }
}

// Whose number is written all the same.
static void no_line_is_drawn_at_the_axis(void)
{
    setup();
    unsigned seen = 0u;
    for (int16_t humidity = 3000; humidity < 3500 && seen < 5u; humidity += 7) {
        begin(GRAPH_HOUR);
        add(0u, humidity);
        graph_view_t g;
        graph_view_build(&g, &g_series, QUANTITY_HUMIDITY, GRAPH_HOUR, &g_zone, &g_look);
        const int32_t up = (int32_t)lroundf(g.levels[0].at * (float)(SCREEN_HISTORY_GRAPH_H - 1));
        if (up == 0 || up > LEVEL_FREE_PX) {
            continue;
        }
        ++seen;
        draw(QUANTITY_HUMIDITY, GRAPH_HOUR);
        HAC_CHECK(framebuffer_get_pixel(&g_fb, GRAPH_X + 1, AXIS_Y - up) == INK_BACKGROUND);
        HAC_CHECK(!clear(MENU_MARGIN, AXIS_Y - up - 10, GRAPH_X - 10, AXIS_Y - up + 10));
    }
    HAC_CHECK(seen > 0u);
}

int main(void)
{
    framebuffer_init(&g_fb, g_pixels, sizeof(g_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    HAC_RUN(the_curve_is_where_its_values_are);
    HAC_RUN(a_short_peak_is_in_a_weeks_graph);
    HAC_RUN(a_gap_has_no_curve);
    HAC_RUN(one_value_is_a_ring_and_none_a_word);
    HAC_RUN(a_period_answers_where_it_is_drawn);
    HAC_RUN(beside_the_periods_there_is_nothing);
    HAC_RUN(the_graph_and_the_numbers_are_nothing_to_tap);
    HAC_RUN(a_step_leads_only_to_where_something_is);
    HAC_RUN(when_it_was_has_room_in_the_header);
    HAC_RUN(what_is_written_has_room_in_every_language);
    HAC_RUN(two_times_are_apart_at_any_hour);
    HAC_RUN(no_line_is_drawn_at_the_axis);
    return hac_test_summary();
}
