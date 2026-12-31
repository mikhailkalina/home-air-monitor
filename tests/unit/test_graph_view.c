// SPDX-License-Identifier: Apache-2.0
//
// core/ui/graph_view.c: the numbers over a graph, what stands at its axes, and how high a value is
// (docs/adr/0062-the-history-of-the-readings.md).

#include "ui/graph_view.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "domain/civil_time.h"
#include "hac_test.h"
#include "ui/language.h"

#define COLUMNS 840u

static history_series_t g_series;
static graph_view_t g_view;
static look_t g_look;
static time_zone_t g_zone;
static quantity_t g_quantity;
static graph_period_t g_period;

static uint32_t utc_s(const char *text)
{
    civil_time_t t;
    uint64_t ms = 0u;
    HAC_CHECK(civil_time_parse_iso8601_utc(text, &t) && civil_time_to_unix_ms(&t, &ms));
    return (uint32_t)(ms / 1000u);
}

static void begin_at(const char *now, quantity_t quantity, graph_period_t period)
{
    const uint32_t to_s = utc_s(now);
    g_quantity = quantity;
    g_period = period;
    history_series_begin(&g_series, to_s - graph_period_s(period), to_s, COLUMNS);
}

// A series of values as the history has them, a minute apart, up to now.
static void begin(quantity_t quantity, const int16_t *values, uint32_t count)
{
    begin_at("2026-12-29T14:20:00Z", quantity, GRAPH_HOUR);
    for (uint32_t i = 0u; i < count; ++i) {
        history_series_add(&g_series, g_series.to_s - (count - 1u - i) * 60u, values[i]);
    }
}

static void build(void)
{
    graph_view_build(&g_view, &g_series, g_quantity, g_period, &g_zone, &g_look);
}

static void setup(void)
{
    g_look = look_default();
    g_zone = time_zone_eu(120);
}

static bool numbers_are(const char *low, const char *mean, const char *high)
{
    return strcmp(g_view.low, low) == 0 && strcmp(g_view.mean, mean) == 0 &&
           strcmp(g_view.high, high) == 0;
}

static void the_numbers_are_the_home_screens(void)
{
    setup();
    static const int16_t k_degrees[] = {2314, 2314, 2486, 2486};
    begin(QUANTITY_TEMPERATURE, k_degrees, 4u);
    build();
    HAC_CHECK(g_view.any);
    HAC_CHECK(numbers_are("23.1", "24.0", "24.9"));
    g_look.chosen[LOOK_TEMPERATURE] = TEMPERATURE_FAHRENHEIT;
    g_look.chosen[LOOK_LANGUAGE] = LANGUAGE_GERMAN;
    build();
    HAC_CHECK(numbers_are("73,7", "75,2", "76,7"));

    setup();
    static const int16_t k_tenths[] = {10128, 10128};
    begin(QUANTITY_PRESSURE, k_tenths, 2u);
    build();
    HAC_CHECK(numbers_are("1013", "1013", "1013"));
    g_look.chosen[LOOK_PRESSURE] = PRESSURE_INHG;
    build();
    HAC_CHECK(numbers_are("29.91", "29.91", "29.91"));
}

static void without_values_there_are_dashes_and_no_axes(void)
{
    setup();
    begin(QUANTITY_CO2, NULL, 0u);
    build();
    HAC_CHECK(!g_view.any && numbers_are("–", "–", "–"));
    HAC_CHECK_EQ_U64(g_view.level_count + g_view.time_count, 0u);
    graph_view_build(&g_view, NULL, QUANTITY_CO2, GRAPH_WEEK, &g_zone, &g_look);
    HAC_CHECK(!g_view.any && numbers_are("–", "–", "–"));
}

// --- up and down -----------------------------------------------------------------------

static bool levels_are(const char *const *texts, size_t count)
{
    bool same = g_view.level_count == count;
    for (size_t i = 0u; same && i < count; ++i) {
        same = strcmp(g_view.levels[i].text, texts[i]) == 0;
    }
    return same;
}

static void the_lines_across_are_at_round_numbers_of_the_unit(void)
{
    setup();
    static const int16_t k_ppm[] = {612, 1390};
    begin(QUANTITY_CO2, k_ppm, 2u);
    build();
    HAC_CHECK(levels_are((const char *const[]){"600", "800", "1000", "1200", "1400"}, 5u));

    static const int16_t k_degrees[] = {2314, 2486};
    begin(QUANTITY_TEMPERATURE, k_degrees, 2u);
    build();
    HAC_CHECK(levels_are((const char *const[]){"23.0", "23.5", "24.0", "24.5", "25.0"}, 5u));
    g_look.chosen[LOOK_LANGUAGE] = LANGUAGE_FRENCH;
    build();
    HAC_CHECK(levels_are((const char *const[]){"23,0", "23,5", "24,0", "24,5", "25,0"}, 5u));
    g_look.chosen[LOOK_TEMPERATURE] = TEMPERATURE_FAHRENHEIT;
    build();
    HAC_CHECK(levels_are((const char *const[]){"74", "75", "76", "77"}, 4u));
}

// Where a line across is, the curve has the value that is written there.
static void a_line_across_stands_where_its_value_would(void)
{
    setup();
    static const int16_t k_ppm[] = {612, 1390};
    begin(QUANTITY_CO2, k_ppm, 2u);
    build();
    HAC_CHECK_EQ_F32(graph_view_height(&g_view, 800.0f), g_view.levels[1].at, 0.0001f);
    static const int16_t k_degrees[] = {2314, 2486};
    begin(QUANTITY_TEMPERATURE, k_degrees, 2u);
    g_look.chosen[LOOK_TEMPERATURE] = TEMPERATURE_FAHRENHEIT;
    build();
    HAC_CHECK_EQ_F32(graph_view_height(&g_view, (75.0f - 32.0f) / 1.8f * 100.0f),
                     g_view.levels[1].at, 0.0001f);
}

// Whatever the values are, all of them are within the graph, with two lines across at the least and
// no two of them alike.
static void check_the_scale(int16_t low, int16_t high)
{
    const int16_t values[] = {low, high};
    begin(g_quantity, values, 2u);
    build();
    HAC_CHECK(graph_view_height(&g_view, low) >= 0.0f);
    HAC_CHECK(graph_view_height(&g_view, high) <= 1.0f);
    HAC_CHECK(graph_view_height(&g_view, low) < graph_view_height(&g_view, high) || low == high);
    HAC_CHECK(g_view.level_count >= 2u && g_view.level_count <= GRAPH_LEVELS_MAX);
    for (size_t i = 0u; i < g_view.level_count; ++i) {
        HAC_CHECK(g_view.levels[i].at >= 0.0f && g_view.levels[i].at <= 1.0f);
        if (i > 0u) {
            HAC_CHECK(g_view.levels[i].at > g_view.levels[i - 1u].at);
            HAC_CHECK(strcmp(g_view.levels[i].text, g_view.levels[i - 1u].text) != 0);
        }
    }
}

static void in_every_unit(quantity_t quantity, look_item_t item, int32_t least, int32_t most)
{
    for (uint8_t option = 0u; option < look_option_count(item); ++option) {
        g_look.chosen[item] = option;
        for (int32_t low = least; low < most; low += (most - least) / 97) {
            for (int32_t span = 0; low + span <= most; span = span * 5 / 4 + 1) {
                g_quantity = quantity;
                check_the_scale((int16_t)low, (int16_t)(low + span));
            }
        }
    }
}

static void every_value_is_within_the_graph(void)
{
    setup();
    in_every_unit(QUANTITY_TEMPERATURE, LOOK_TEMPERATURE, -2000, 6000);
    in_every_unit(QUANTITY_PRESSURE, LOOK_PRESSURE, 8700, 10900);
    in_every_unit(QUANTITY_HUMIDITY, LOOK_STYLE, 0, 10000);
    in_every_unit(QUANTITY_CO2, LOOK_STYLE, 0, INT16_MAX);
    in_every_unit(QUANTITY_IAQ, LOOK_STYLE, 0, 5000);
}

// What a sensor makes of still air is a line that is nearly level.
static void still_air_is_no_mountains(void)
{
    setup();
    static const int16_t k_degrees[] = {2310, 2320};
    begin(QUANTITY_TEMPERATURE, k_degrees, 2u);
    build();
    const float rise = graph_view_height(&g_view, 2320.0f) - graph_view_height(&g_view, 2310.0f);
    HAC_CHECK(rise > 0.0f && rise < 0.1f);
    HAC_CHECK_EQ_F32(graph_view_height(&g_view, 2315.0f), 0.5f, 0.001f);
}

// Nothing but the temperature goes under nought.
static void a_graph_ends_at_nought(void)
{
    setup();
    static const int16_t k_iaq[] = {0, 20};
    begin(QUANTITY_IAQ, k_iaq, 2u);
    build();
    HAC_CHECK_EQ_F32(graph_view_height(&g_view, 0.0f), 0.0f, 0.0001f);
    HAC_CHECK(strcmp(g_view.levels[0].text, "0") == 0);
    static const int16_t k_frost[] = {-300, 100};
    begin(QUANTITY_TEMPERATURE, k_frost, 2u);
    build();
    HAC_CHECK(graph_view_height(&g_view, -300.0f) > 0.0f);
    HAC_CHECK(levels_are((const char *const[]){"-3", "-2", "-1", "0", "1"}, 5u));
}

// --- from left to right ------------------------------------------------------------------

static bool times_are(const char *const *texts, size_t count)
{
    bool same = g_view.time_count == count;
    for (size_t i = 0u; same && i < count; ++i) {
        same = strcmp(g_view.times[i].text, texts[i]) == 0;
    }
    return same;
}

static void look_at(const char *now, graph_period_t period)
{
    begin_at(now, QUANTITY_CO2, period);
    history_series_add(&g_series, g_series.to_s, 700);
    build();
}

// In the local time: Vilnius is two hours before UTC in winter.
static void the_lines_down_are_at_round_times_of_the_day(void)
{
    setup();
    look_at("2026-12-29T14:20:00Z", GRAPH_HOUR);
    HAC_CHECK(times_are((const char *const[]){"15:30", "15:45", "16:00", "16:15"}, 4u));
    HAC_CHECK_EQ_F32(g_view.times[0].at, 10.0f / 60.0f, 0.0001f);
    look_at("2026-12-29T14:20:00Z", GRAPH_8_HOURS);
    HAC_CHECK(times_are((const char *const[]){"10:00", "12:00", "14:00", "16:00"}, 4u));
    look_at("2026-12-29T14:20:00Z", GRAPH_DAY);
    HAC_CHECK(
        times_are((const char *const[]){"20:00", "00:00", "04:00", "08:00", "12:00", "16:00"}, 6u));
    // Both ends are in it.
    look_at("2026-12-29T14:00:00Z", GRAPH_HOUR);
    HAC_CHECK(times_are((const char *const[]){"15:00", "15:15", "15:30", "15:45", "16:00"}, 5u));
    HAC_CHECK_EQ_F32(g_view.times[0].at, 0.0f, 0.0f);
    HAC_CHECK_EQ_F32(g_view.times[4].at, 1.0f, 0.0f);
}

// A week and a month are cut in equal parts from where they begin, whatever the hour: a day long,
// or five. Each cut has the date that it is on.
static void a_week_and_a_month_are_cut_in_equal_parts(void)
{
    setup();
    look_at("2026-12-29T14:20:00Z", GRAPH_WEEK);
    HAC_CHECK(times_are((const char *const[]){"22.12", "23.12", "24.12", "25.12", "26.12", "27.12",
                                              "28.12", "29.12"},
                        8u));
    for (size_t i = 0u; i < 8u; ++i) {
        HAC_CHECK_EQ_F32(g_view.times[i].at, (float)i / 7.0f, 0.0001f);
    }
    g_look.chosen[LOOK_LANGUAGE] = LANGUAGE_GERMAN;
    build();
    HAC_CHECK(strcmp(g_view.times[0].text, "22.12.") == 0);

    setup();
    look_at("2026-12-29T14:20:00Z", GRAPH_MONTH);
    HAC_CHECK(times_are(
        (const char *const[]){"29.11", "04.12", "09.12", "14.12", "19.12", "24.12", "29.12"}, 7u));
    for (size_t i = 0u; i < 7u; ++i) {
        HAC_CHECK_EQ_F32(g_view.times[i].at, (float)i / 6.0f, 0.0001f);
    }
    look_at("2027-03-05T10:00:00Z", GRAPH_MONTH);  // a short month in it
    HAC_CHECK(times_are(
        (const char *const[]){"03.02", "08.02", "13.02", "18.02", "23.02", "28.02", "05.03"}, 7u));
}

static bool range_is(const char *end, graph_period_t period, const char *from_date,
                     const char *from_time, const char *to_date, const char *to_time)
{
    const uint32_t to_s = utc_s(end);
    const graph_stretch_t stretch = {.period = period, .to_s = to_s, .now_s = to_s};
    graph_range_t r;
    graph_view_range(&r, &stretch, &g_zone, language_of(&g_look));
    return strcmp(r.from.date, from_date) == 0 && strcmp(r.from.time, from_time) == 0 &&
           strcmp(r.to.date, to_date) == 0 && strcmp(r.to.time, to_time) == 0;
}

// Both ends in full, in the local time, whatever the period.
static void a_stretch_says_from_when_to_when_it_is(void)
{
    setup();
    HAC_CHECK(range_is("2026-12-29T14:20:59Z", GRAPH_HOUR, "29.12", "15:20", "29.12", "16:20"));
    HAC_CHECK(range_is("2026-12-29T04:20:00Z", GRAPH_8_HOURS, "28.12", "22:20", "29.12", "06:20"));
    HAC_CHECK(range_is("2026-12-29T14:20:00Z", GRAPH_DAY, "28.12", "16:20", "29.12", "16:20"));
    HAC_CHECK(range_is("2026-12-29T14:20:00Z", GRAPH_WEEK, "22.12", "16:20", "29.12", "16:20"));
    HAC_CHECK(range_is("2027-01-05T14:20:00Z", GRAPH_MONTH, "06.12", "16:20", "05.01", "16:20"));
    // An hour that comes twice, and a day of 24 hours over it.
    HAC_CHECK(range_is("2026-10-25T01:30:00Z", GRAPH_HOUR, "25.10", "03:30", "25.10", "03:30"));
    HAC_CHECK(range_is("2026-10-25T10:00:00Z", GRAPH_DAY, "24.10", "13:00", "25.10", "12:00"));
    g_look.chosen[LOOK_LANGUAGE] = LANGUAGE_GERMAN;
    HAC_CHECK(range_is("2026-12-29T14:20:00Z", GRAPH_HOUR, "29.12.", "15:20", "29.12.", "16:20"));
}

static void without_a_clock_there_are_dashes_for_the_digits(void)
{
    setup();
    const graph_stretch_t stretch = {.period = GRAPH_DAY};
    graph_range_t r;
    graph_view_range(&r, &stretch, &g_zone, language_of(&g_look));
    HAC_CHECK(strcmp(r.from.date, "--.--") == 0 && strcmp(r.from.time, "--:--") == 0);
    HAC_CHECK(strcmp(r.to.date, "--.--") == 0 && strcmp(r.to.time, "--:--") == 0);
}

// The night that has an hour more, and one with an hour less, in either of which a week's cuts stay
// a day apart, though it ends at another hour than it began; and a zone that is off UTC by a
// quarter of an hour.
static void a_change_of_the_clocks_moves_the_lines_with_it(void)
{
    setup();
    look_at("2026-10-25T10:00:00Z", GRAPH_DAY);  // back at 01:00Z: 04:00 is 12 hours before
    HAC_CHECK(
        times_are((const char *const[]){"16:00", "20:00", "00:00", "04:00", "08:00", "12:00"}, 6u));
    HAC_CHECK_EQ_F32(g_view.times[3].at - g_view.times[2].at, 5.0f / 24.0f, 0.0001f);
    look_at("2026-03-29T09:00:00Z", GRAPH_DAY);
    HAC_CHECK(strcmp(g_view.times[4].text, "04:00") == 0);
    HAC_CHECK_EQ_F32(g_view.times[4].at - g_view.times[3].at, 3.0f / 24.0f, 0.0001f);
    look_at("2026-03-31T09:00:00Z", GRAPH_WEEK);
    HAC_CHECK_EQ_U64(g_view.time_count, 8u);
    HAC_CHECK_EQ_F32(g_view.times[6].at, 6.0f / 7.0f, 0.0001f);
    g_zone = time_zone_fixed(345);  // Kathmandu
    look_at("2026-12-29T14:20:00Z", GRAPH_DAY);
    HAC_CHECK(
        times_are((const char *const[]){"00:00", "04:00", "08:00", "12:00", "16:00", "20:00"}, 6u));
}

int main(void)
{
    HAC_RUN(the_numbers_are_the_home_screens);
    HAC_RUN(without_values_there_are_dashes_and_no_axes);
    HAC_RUN(the_lines_across_are_at_round_numbers_of_the_unit);
    HAC_RUN(a_line_across_stands_where_its_value_would);
    HAC_RUN(every_value_is_within_the_graph);
    HAC_RUN(still_air_is_no_mountains);
    HAC_RUN(a_graph_ends_at_nought);
    HAC_RUN(the_lines_down_are_at_round_times_of_the_day);
    HAC_RUN(a_week_and_a_month_are_cut_in_equal_parts);
    HAC_RUN(a_stretch_says_from_when_to_when_it_is);
    HAC_RUN(without_a_clock_there_are_dashes_for_the_digits);
    HAC_RUN(a_change_of_the_clocks_moves_the_lines_with_it);
    return hac_test_summary();
}
