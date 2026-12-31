// SPDX-License-Identifier: Apache-2.0
//
// The history's screen (core/ui/screen_history.h): the curve is where its values are, the periods
// and the arrows beside them answer where they are drawn, and in every language and unit what is
// written has room and no character of it is missing. What is written is test_graph_view.c's, the
// header test_menu_header.c's, and how it looks the golden frames' (tests/golden/). Where things
// stand is written here by numbers of this file's own.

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
#include "ui/view_model.h"

#define PANEL_W 960
#define PANEL_H 540
#define NOW_S 1798554000u  // 2026-12-29T14:20:00Z
#define HEADER_H 73
#define MARGIN 20
#define RIGHT_EDGE 940
#define GRAPH_X 100
#define GRAPH_Y 162
#define GRAPH_RIGHT 940  // the first column after it
#define AXIS_Y 418
#define RING_R 7
#define RING_REACH 10  // from the middle of a ring to the end of the white around it
// The three numbers: the first one's sign begins at the one, the next one's so much further.
#define NUMBERS_X 156
#define NUMBERS_STEP 280
#define NUMBERS_TOP 92
#define NUMBERS_BOTTOM 146
#define NUMBERS_APART 10  // white between two of the three, at the least
#define UNIT_X 10         // "mmHg", and five digits of CO2
#define UNIT_END 90
// What is written at the graph's side ends there too; the times are between these rows, and as far
// from one another as that.
#define TIMES_TOP 434
#define TIMES_BOTTOM 462
#define TIMES_APART 12
// The row at the foot.
#define FOOT_Y 472
#define FOOT_END 531
#define FOOT_REACH_Y 463
#define PERIODS_REACH_X 90
#define PERIOD_STEP 156
#define PERIOD_W 146
#define ARROW_W 65
#define BACK_X 20
#define ON_X 875
#define ON_REACH_X 870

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

// Where the curve has `value` of the quantity it was drawn of.
static int32_t y_of(quantity_t quantity, graph_period_t period, int16_t value)
{
    graph_view_t g;
    graph_view_build(&g, &g_series, quantity, period, &g_zone, &g_look);
    return screen_history_y(&g, graph_view_height(&g, value));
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
    HAC_CHECK(high_y > GRAPH_Y && high_y < low_y && low_y <= AXIS_Y - 2 * RING_REACH);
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

// However low the least of it is, its ring is clear of the axis, and the lowest number at the
// graph's side of the times: for the air that a sensor finds level too, and the shortest of spans.
static void the_least_stays_clear_of_the_axis(void)
{
    setup();
    for (int32_t low = 0; low < 5000; low += 13) {
        for (int32_t span = 0; low + span <= 5000; span = span * 3 / 2 + 1) {
            begin(GRAPH_HOUR);
            add(60u, (int16_t)low);
            add(0u, (int16_t)(low + span));
            graph_view_t g;
            graph_view_build(&g, &g_series, QUANTITY_HUMIDITY, GRAPH_HOUR, &g_zone, &g_look);
            const int32_t y = screen_history_y(&g, graph_view_height(&g, (float)low));
            HAC_CHECK(y + RING_R + 20 <= AXIS_Y && y > GRAPH_Y);
            HAC_CHECK(screen_history_y(&g, graph_view_height(&g, (float)(low + span))) >= GRAPH_Y);
            HAC_CHECK(screen_history_y(&g, g.levels[0].at) + RING_REACH < TIMES_TOP);
        }
    }
}

// --- the row at the foot -------------------------------------------------------------------

// What a tap at (x, y) under the header is to ask for.
static menu_action_t asked_at(int32_t x, int32_t y, bool earlier, bool later)
{
    const int32_t in_periods = x - PERIODS_REACH_X;
    if (y < FOOT_REACH_Y || x < 10 || x >= 950) {
        return MENU_NOTHING;
    }
    if (in_periods < 0) {
        return earlier ? MENU_EARLIER : MENU_NOTHING;
    }
    if (in_periods < GRAPH_PERIOD_COUNT * PERIOD_STEP) {
        return MENU_PERIOD;
    }
    return (later && x >= ON_REACH_X) ? MENU_LATER : MENU_NOTHING;
}

// Every point under the header.
static void check_what_answers(const graph_stretch_t *stretch, bool earlier, bool later)
{
    unsigned wrong = 0u;
    for (int32_t y = HEADER_H; y < PANEL_H; ++y) {
        for (int32_t x = 0; x < PANEL_W; ++x) {
            const menu_answer_t a =
                screen_history_answer(&g_look, QUANTITY_CO2, stretch, (uint16_t)x, (uint16_t)y);
            const menu_action_t asked = asked_at(x, y, earlier, later);
            const bool right =
                a.action == asked &&
                (asked != MENU_PERIOD || (int32_t)a.period == (x - PERIODS_REACH_X) / PERIOD_STEP);
            wrong += right ? 0u : 1u;
        }
    }
    HAC_CHECK_EQ_INT(wrong, 0);
}

// An arrow's button: its frame, and an angle in it, grey where it leads nowhere.
static void check_an_arrow(int32_t x, bool leads)
{
    const uint8_t frame = leads ? INK_SECONDARY : INK_HOME_FAINT;
    HAC_CHECK(pixels_all(&g_fb, frame, x + 10, FOOT_Y, x + ARROW_W - 10, FOOT_Y + 2));
    HAC_CHECK(pixels_all(&g_fb, frame, x, FOOT_Y + 10, x + 2, FOOT_END - 10));
    unsigned angle = 0u;
    for (int32_t at = x + 10; at < x + ARROW_W - 10; ++at) {
        for (int32_t y = FOOT_Y + 5; y < FOOT_END - 5; ++y) {
            const uint8_t ink = framebuffer_get_pixel(&g_fb, at, y);
            HAC_CHECK(ink == INK_BACKGROUND || ink == (leads ? INK_PRIMARY : INK_HOME_FAINT));
            angle += (ink != INK_BACKGROUND) ? 1u : 0u;
        }
    }
    HAC_CHECK(angle > 100u);
}

static void an_arrow_leads_only_to_where_something_is(void)
{
    setup();
    const uint32_t hour_s = 3600u;
    const struct {
        graph_stretch_t stretch;
        bool earlier;
        bool later;
    } k_cases[] = {
        {{GRAPH_HOUR, 0u, 0u, 0u}, false, false},                                 // no clock
        {{GRAPH_HOUR, NOW_S, NOW_S, 0u}, false, false},                           // no records
        {{GRAPH_HOUR, NOW_S, NOW_S, NOW_S - hour_s}, false, false},               // all in it
        {{GRAPH_HOUR, NOW_S, NOW_S, NOW_S - hour_s - 1u}, true, false},           // one before it
        {{GRAPH_HOUR, NOW_S - hour_s, NOW_S, NOW_S - 3u * hour_s}, true, true},   // on either side
        {{GRAPH_HOUR, NOW_S - hour_s, NOW_S, NOW_S - 2u * hour_s}, false, true},  // the first
    };
    begin(GRAPH_HOUR);
    for (size_t i = 0u; i < sizeof(k_cases) / sizeof(k_cases[0]); ++i) {
        const graph_stretch_t *stretch = &k_cases[i].stretch;
        screen_history_render(&g_fb, &g_look, QUANTITY_CO2, stretch, &g_series, &g_zone);
        check_an_arrow(BACK_X, k_cases[i].earlier);
        check_an_arrow(ON_X, k_cases[i].later);
        check_what_answers(stretch, k_cases[i].earlier, k_cases[i].later);
    }
}

static void the_period_that_is_shown_is_black(void)
{
    setup();
    begin(GRAPH_HOUR);
    for (int i = 0; i < GRAPH_PERIOD_COUNT; ++i) {
        draw(QUANTITY_CO2, (graph_period_t)i);
        for (int other = 0; other < GRAPH_PERIOD_COUNT; ++other) {
            const int32_t x = PERIODS_REACH_X + 5 + other * PERIOD_STEP;
            const uint8_t paper = (other == i) ? INK_PRIMARY : INK_BACKGROUND;
            HAC_CHECK(pixels_all(&g_fb, paper, x + 2, FOOT_Y + 10, x + 8, FOOT_END - 10));
            HAC_CHECK(pixels_all(&g_fb, paper, x + PERIOD_W - 8, FOOT_Y + 10, x + PERIOD_W - 2,
                                 FOOT_END - 10));
        }
    }
}

// The tests of the other layers tap where fingers.h says.
static void fingers_find_them(void)
{
    setup();
    const graph_stretch_t past = {GRAPH_HOUR, NOW_S - 3600u, NOW_S, 1u};
    for (int i = 0; i < GRAPH_PERIOD_COUNT; ++i) {
        const finger_at_t at = on_period((graph_period_t)i);
        const menu_answer_t a = screen_history_answer(&g_look, QUANTITY_IAQ, &past, at.x, at.y);
        HAC_CHECK_EQ_INT(a.action, MENU_PERIOD);
        HAC_CHECK_EQ_INT(a.period, i);
    }
    const finger_at_t back = on_the_step_back();
    const finger_at_t forth = on_the_step_forth();
    HAC_CHECK_EQ_INT(screen_history_answer(&g_look, QUANTITY_IAQ, &past, back.x, back.y).action,
                     MENU_EARLIER);
    HAC_CHECK_EQ_INT(screen_history_answer(&g_look, QUANTITY_IAQ, &past, forth.x, forth.y).action,
                     MENU_LATER);
}

// --- what is written over the graph and under it, by the owner's drawings --------------------

#define MARKS_MAX 8

// A stretch at UTC+2, in Russian: where the header's range begins, and each time under the graph
// that is written.
static const struct {
    graph_period_t period;
    uint32_t to_s;
    uint16_t range_x;
    struct {
        uint16_t left;
        uint16_t width;
    } marks[MARKS_MAX];
} k_drawn[] = {
    {GRAPH_HOUR,
     1798718400u,
     612u,
     {{67u, 67u}, {276u, 68u}, {487u, 67u}, {695u, 68u}}},  // 31.12 13:00 – 31.12 14:00
    {GRAPH_8_HOURS,
     1798718400u,
     611u,
     {{66u, 68u}, {276u, 68u}, {487u, 67u}, {696u, 67u}}},  // 31.12 06:00 – 31.12 14:00
    {GRAPH_DAY,
     1798718400u,
     612u,
     {{137u, 67u},
      {276u, 68u},
      {416u, 68u},
      {555u, 68u},
      {695u, 68u},
      {836u, 67u}}},  // 30.12 14:00 – 31.12 14:00
    {GRAPH_WEEK,
     1798718400u,
     612u,
     {{65u, 70u},
      {185u, 70u},
      {305u, 70u},
      {425u, 70u},
      {544u, 70u},
      {664u, 70u},
      {784u, 70u}}},  // 24.12 14:00 – 31.12 14:00
    {GRAPH_MONTH,
     1798718400u,
     612u,
     {{65u, 70u},
      {205u, 70u},
      {346u, 69u},
      {486u, 69u},
      {624u, 70u},
      {764u, 70u}}},  // 01.12 14:00 – 31.12 14:00
    {GRAPH_HOUR,
     1798671600u,
     610u,
     {{66u, 68u}, {276u, 69u}, {486u, 68u}, {695u, 69u}}},  // 31.12 00:00 – 31.12 01:00
    {GRAPH_HOUR,
     1798668000u,
     610u,
     {{66u, 68u}, {276u, 69u}, {486u, 68u}, {695u, 69u}}},  // 30.12 23:00 – 31.12 00:00
    {GRAPH_HOUR,
     1798664400u,
     610u,
     {{66u, 68u}, {276u, 69u}, {486u, 68u}, {695u, 69u}}},  // 30.12 22:00 – 30.12 23:00
    {GRAPH_8_HOURS,
     1798689600u,
     610u,
     {{66u, 68u}, {276u, 68u}, {486u, 68u}, {695u, 68u}}},  // 30.12 22:00 – 31.12 06:00
    {GRAPH_8_HOURS,
     1798660800u,
     611u,
     {{67u, 67u}, {277u, 67u}, {487u, 67u}, {695u, 68u}}},  // 30.12 14:00 – 30.12 22:00
    {GRAPH_HOUR,
     1799101140u,
     620u,
     {{220u, 68u}, {430u, 69u}, {639u, 68u}, {849u, 69u}}},  // 04.01 23:19 – 05.01 00:19
    {GRAPH_8_HOURS,
     1799101140u,
     621u,
     {{244u, 67u}, {452u, 68u}, {662u, 68u}, {872u, 68u}}},  // 04.01 16:19 – 05.01 00:19
    {GRAPH_DAY,
     1799101140u,
     620u,
     {{195u, 68u}, {335u, 68u}, {475u, 67u}, {615u, 67u}, {754u, 68u}}},  // 04.01 00:19 – 05.01
                                                                          // 00:19
    {GRAPH_WEEK,
     1799101140u,
     615u,
     {{65u, 70u},
      {185u, 70u},
      {305u, 70u},
      {428u, 65u},
      {547u, 65u},
      {667u, 65u},
      {787u, 65u}}},  // 29.12 00:19 – 05.01 00:19
    {GRAPH_MONTH,
     1799101140u,
     615u,
     {{65u, 70u},
      {206u, 69u},
      {346u, 69u},
      {485u, 70u},
      {624u, 70u},
      {764u, 70u}}},  // 06.12 00:19 – 05.01 00:19
};

static bool column_is_clear(int32_t x, int32_t top, int32_t bottom)
{
    return clear(x, top, x + 1, bottom);
}

// Whether what is written between these rows from `left` on is `width` wide, with white around it.
static bool written_at(int32_t left, int32_t width, int32_t top, int32_t bottom)
{
    return column_is_clear(left - 1, top, bottom) && !column_is_clear(left, top, bottom) &&
           !column_is_clear(left + width - 1, top, bottom) &&
           column_is_clear(left + width, top, bottom);
}

static void what_is_written_stands_as_it_was_drawn(void)
{
    setup();
    g_zone = time_zone_fixed(120);
    g_look.chosen[LOOK_LANGUAGE] = LANGUAGE_RUSSIAN;
    for (size_t i = 0u; i < sizeof(k_drawn) / sizeof(k_drawn[0]); ++i) {
        const uint32_t to_s = k_drawn[i].to_s;
        const graph_period_t period = k_drawn[i].period;
        history_series_begin(&g_series, to_s - graph_period_s(period), to_s,
                             SCREEN_HISTORY_COLUMNS);
        history_series_add(&g_series, to_s, 700);
        const graph_stretch_t stretch = {period, to_s, to_s, 1u};
        screen_history_render(&g_fb, &g_look, QUANTITY_CO2, &stretch, &g_series, &g_zone);
        HAC_CHECK(clear(k_drawn[i].range_x - 14, 0, k_drawn[i].range_x, HEADER_H - 3));
        HAC_CHECK(!column_is_clear(k_drawn[i].range_x, 20, 50));
        HAC_CHECK(!column_is_clear(RIGHT_EDGE - 1, 20, 50));
        HAC_CHECK(clear(RIGHT_EDGE, 0, PANEL_W, HEADER_H - 3));
        int32_t free_from = 0;
        for (size_t m = 0u; m < MARKS_MAX && k_drawn[i].marks[m].width != 0u; ++m) {
            const int32_t left = k_drawn[i].marks[m].left;
            const int32_t width = k_drawn[i].marks[m].width;
            HAC_CHECK(written_at(left, width, TIMES_TOP, TIMES_BOTTOM));
            HAC_CHECK(clear(free_from, TIMES_TOP, left, TIMES_BOTTOM));
            free_from = left + width;
        }
        HAC_CHECK(clear(free_from, TIMES_TOP, PANEL_W, TIMES_BOTTOM));
    }
}

// --- room, in every language and unit --------------------------------------------------------

// Where the header's range begins, as wide as it is written.
static int32_t range_left(const graph_stretch_t *stretch)
{
    graph_range_t r;
    graph_view_range(&r, stretch, &g_zone, language_of(&g_look));
    const char *const parts[] = {r.from.date, r.from.time, r.to.date, r.to.time};
    int32_t left = RIGHT_EDGE - 10 - 34 - 10;  // what is between the four
    for (size_t i = 0u; i < 4u; ++i) {
        left -= gfx_text_ink(&font_roboto_unit_28, parts[i]).width;
    }
    return left;
}

static void check_the_room(quantity_t quantity, graph_period_t period)
{
    draw(quantity, period);
    // The page's name ends before the range in the header begins.
    const graph_stretch_t stretch = up_to_now(period);
    const int32_t range_x = range_left(&stretch);
    HAC_CHECK(clear(range_x - 14, 0, range_x, HEADER_H - 3) && !column_is_clear(range_x, 20, 50));
    // The unit, and the three numbers, apart.
    HAC_CHECK(clear(MARGIN, NUMBERS_TOP, UNIT_END, NUMBERS_BOTTOM) == (quantity == QUANTITY_IAQ));
    for (int32_t i = 0; i < 3; ++i) {
        const int32_t next = NUMBERS_X + i * NUMBERS_STEP;
        HAC_CHECK(clear(next - NUMBERS_APART, NUMBERS_TOP, next, NUMBERS_BOTTOM));
        HAC_CHECK(!clear(next + 46, NUMBERS_TOP, next + 80, NUMBERS_BOTTOM));
    }
    // Whatever is written at the axes, within the margins and off the graph; the times off the
    // buttons. A ring may stand on the graph's end, now.
    HAC_CHECK(clear(0, HEADER_H, UNIT_X, PANEL_H) && clear(0, TIMES_TOP, MARGIN, PANEL_H));
    HAC_CHECK(clear(RIGHT_EDGE + RING_REACH, HEADER_H, PANEL_W, PANEL_H));
    HAC_CHECK(clear(RIGHT_EDGE, HEADER_H, PANEL_W, GRAPH_Y));
    HAC_CHECK(clear(RIGHT_EDGE, AXIS_Y, PANEL_W, PANEL_H));
    HAC_CHECK(clear(UNIT_END, GRAPH_Y, GRAPH_X - 1, AXIS_Y));
    HAC_CHECK(clear(0, TIMES_BOTTOM, PANEL_W, FOOT_Y));
    HAC_CHECK(clear(0, FOOT_END, PANEL_W, PANEL_H));
}

// A period's name, whichever size it is in, off the ends of its button.
static void check_the_periods(void)
{
    for (int32_t i = 1; i < GRAPH_PERIOD_COUNT; ++i) {
        const int32_t x = PERIODS_REACH_X + 5 + i * PERIOD_STEP;
        HAC_CHECK(clear(x + 2, FOOT_Y + 10, x + 5, FOOT_END - 10));
        HAC_CHECK(clear(x + PERIOD_W - 5, FOOT_Y + 10, x + PERIOD_W - 2, FOOT_END - 10));
        HAC_CHECK(!clear(x + 6, FOOT_Y + 10, x + PERIOD_W - 6, FOOT_END - 10));
    }
}

static void check_the_characters(void)
{
    HAC_CHECK(!has_an_empty_box(&g_fb, &font_roboto_unit_28, INK_PRIMARY, INK_BACKGROUND));
    HAC_CHECK(!has_an_empty_box(&g_fb, &font_roboto_unit_28, INK_SECONDARY, INK_BACKGROUND));
    HAC_CHECK(!has_an_empty_box(&g_fb, &font_roboto_unit_30, INK_SECONDARY, INK_BACKGROUND));
    HAC_CHECK(!has_an_empty_box(&g_fb, &font_roboto_unit_33, INK_SECONDARY, INK_BACKGROUND));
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
    check_the_room(quantity, period);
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
        check_the_room(QUANTITY_CO2, GRAPH_HOUR);
        check_the_periods();
        check_the_characters();
    }
}

// How many texts there are under the graph, each as far as it has to be from the next one.
static size_t texts_under_the_graph(void)
{
    size_t texts = 0u;
    int32_t white = TIMES_APART;
    for (int32_t x = 0; x < PANEL_W; ++x) {
        if (column_is_clear(x, TIMES_TOP, TIMES_BOTTOM)) {
            ++white;
            continue;
        }
        texts += (white >= TIMES_APART) ? 1u : 0u;
        white = 0;
    }
    return texts;
}

// None but one at an end of the graph has no room, whatever the hour is: at any of the week in
// which the clocks are set back, when an hour of the day comes twice.
static void a_time_is_left_out_only_at_an_end(void)
{
    setup();
    const uint32_t from_s = 1792713600u;  // 2026-10-23T00:00:00Z
    for (uint32_t i = 0u; i < 7u * 24u * 4u; i += 3u) {
        const uint32_t now_s = from_s + i * 900u;
        g_look.chosen[LOOK_LANGUAGE] = (uint8_t)(i % LANGUAGE_COUNT);
        for (int p = 0; p < GRAPH_PERIOD_COUNT; ++p) {
            const graph_stretch_t stretch = {(graph_period_t)p, now_s, now_s, 1u};
            history_series_begin(&g_series, now_s - graph_period_s(stretch.period), now_s,
                                 SCREEN_HISTORY_COLUMNS);
            history_series_add(&g_series, now_s, 600);
            screen_history_render(&g_fb, &g_look, QUANTITY_CO2, &stretch, &g_series, &g_zone);
            graph_view_t g;
            graph_view_build(&g, &g_series, QUANTITY_CO2, stretch.period, &g_zone, &g_look);
            size_t with_room = 0u;
            for (size_t m = 0u; m < g.time_count; ++m) {
                with_room += (g.times[m].at <= 0.96f) ? 1u : 0u;
            }
            HAC_CHECK_EQ_U64(texts_under_the_graph(), with_room);
        }
    }
}

int main(void)
{
    framebuffer_init(&g_fb, g_pixels, sizeof(g_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    HAC_RUN(the_curve_is_where_its_values_are);
    HAC_RUN(a_short_peak_is_in_a_weeks_graph);
    HAC_RUN(a_gap_has_no_curve);
    HAC_RUN(one_value_is_a_ring_and_none_a_word);
    HAC_RUN(the_least_stays_clear_of_the_axis);
    HAC_RUN(an_arrow_leads_only_to_where_something_is);
    HAC_RUN(the_period_that_is_shown_is_black);
    HAC_RUN(fingers_find_them);
    HAC_RUN(what_is_written_stands_as_it_was_drawn);
    HAC_RUN(what_is_written_has_room_in_every_language);
    HAC_RUN(a_time_is_left_out_only_at_an_end);
    return hac_test_summary();
}
