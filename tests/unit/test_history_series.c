// SPDX-License-Identifier: Apache-2.0
//
// core/history/history_series.c: where a value falls, what a column keeps of many, what joins two
// of them, and the least, the mean and the most (docs/adr/0062-the-history-of-the-readings.md).

#include "history/history_series.h"

#include "hac_test.h"

#define FROM_S 1000000u
#define HOUR_S 3600u

static history_series_t g_series;

// An hour in 360 columns of ten seconds.
static void begin(void)
{
    history_series_begin(&g_series, FROM_S, FROM_S + HOUR_S, 360u);
}

static void add(uint32_t into_s, int16_t value)
{
    history_series_add(&g_series, FROM_S + into_s, value);
}

static bool column_is(uint32_t c, int16_t first, int16_t last, int16_t low, int16_t high)
{
    const history_column_t *k = &g_series.column[c];
    return k->any && k->first == first && k->last == last && k->low == low && k->high == high;
}

static uint32_t columns_used(void)
{
    uint32_t n = 0u;
    for (uint32_t i = 0u; i < HISTORY_SERIES_MAX_COLUMNS; ++i) {
        n += g_series.column[i].any ? 1u : 0u;
    }
    return n;
}

static void nothing_added_is_nothing(void)
{
    begin();
    HAC_CHECK_EQ_U64(g_series.count, 0u);
    HAC_CHECK_EQ_U64(columns_used(), 0u);
    HAC_CHECK_EQ_F32(history_series_mean(&g_series), 0.0f, 0.0f);
}

static void a_value_falls_into_the_column_of_its_time(void)
{
    begin();
    add(0u, 5);
    add(9u, 7);
    add(10u, 6);
    add(HOUR_S, 9);  // the end belongs to the last one
    HAC_CHECK(column_is(0u, 5, 7, 5, 7));
    HAC_CHECK(column_is(1u, 6, 6, 6, 6));
    HAC_CHECK(column_is(359u, 9, 9, 9, 9));
    HAC_CHECK_EQ_U64(columns_used(), 3u);
}

static void a_column_keeps_the_peak_between_its_ends(void)
{
    begin();
    add(20u, 5);
    add(22u, 50);
    add(24u, -3);
    add(26u, 6);
    HAC_CHECK(column_is(2u, 5, 6, -3, 50));
}

static void values_are_joined_up_to_a_gap(void)
{
    begin();
    add(0u, 1);
    add(HISTORY_SERIES_GAP_S, 2);
    add(2u * HISTORY_SERIES_GAP_S + 1u, 3);
    HAC_CHECK(!g_series.column[0].joined);
    HAC_CHECK(g_series.column[72].joined);
    HAC_CHECK(g_series.column[144].any && !g_series.column[144].joined);
}

static void what_was_before_comes_in_at_the_edge(void)
{
    begin();
    history_series_add(&g_series, FROM_S - 100u, 10);
    add(100u, 30);
    HAC_CHECK(column_is(0u, 20, 20, 20, 20));
    HAC_CHECK(!g_series.column[0].joined);
    HAC_CHECK(g_series.column[10].joined);
    // It is of the line, not of what was measured in the hour.
    HAC_CHECK_EQ_U64(g_series.count, 1u);
    HAC_CHECK_EQ_INT(g_series.low, 30);

    // Too long before it: the line begins where the hour's first value is.
    begin();
    history_series_add(&g_series, FROM_S - HISTORY_SERIES_GAP_S, 10);
    add(1u, 30);
    HAC_CHECK(column_is(0u, 30, 30, 30, 30));
    HAC_CHECK_EQ_U64(columns_used(), 1u);
}

static void what_comes_after_the_end_is_nothing(void)
{
    begin();
    add(HOUR_S + 1u, 30);
    HAC_CHECK_EQ_U64(g_series.count, 0u);
    HAC_CHECK_EQ_U64(columns_used(), 0u);
}

static void the_extremes_and_when_they_were(void)
{
    begin();
    add(60u, 20);
    add(120u, 50);
    add(180u, -10);
    add(240u, 50);
    add(300u, -10);
    HAC_CHECK_EQ_INT(g_series.low, -10);
    HAC_CHECK_EQ_INT(g_series.high, 50);
    HAC_CHECK_EQ_U64(g_series.low_s, FROM_S + 180u);  // the first time each
    HAC_CHECK_EQ_U64(g_series.high_s, FROM_S + 120u);
}

// Ten minutes at 100, a value a minute, and ten at 200, one every five: the mean is 150 of the
// time, where that of the values would be 116.
static void the_mean_is_of_the_time(void)
{
    begin();
    for (uint32_t minute = 1u; minute <= 10u; ++minute) {
        add(minute * 60u, 100);
    }
    add(900u, 200);
    add(1200u, 200);
    HAC_CHECK_EQ_F32(history_series_mean(&g_series), 150.0f, 0.001f);
}

// The time of a gap counts for neither of its ends.
static void a_gap_has_no_part_in_the_mean(void)
{
    begin();
    add(60u, 100);
    add(3000u, 200);
    HAC_CHECK_EQ_F32(history_series_mean(&g_series), 150.0f, 0.001f);
}

// A clock found wrong and set back: the values after it are older than those before.
static void a_clock_set_back_joins_nothing_backwards(void)
{
    begin();
    add(1000u, 10);
    add(1060u, 11);
    add(400u, 12);
    add(460u, 13);
    HAC_CHECK(!g_series.column[40].joined);
    HAC_CHECK(g_series.column[46].joined);
    HAC_CHECK_EQ_U64(g_series.count, 4u);
    HAC_CHECK_EQ_F32(history_series_mean(&g_series), 11.5f, 0.001f);
}

static void the_largest_values_overflow_nothing(void)
{
    history_series_begin(&g_series, FROM_S, FROM_S + 7u * 86400u, HISTORY_SERIES_MAX_COLUMNS);
    for (uint32_t minute = 0u; minute <= 7u * 1440u; ++minute) {
        add(minute * 60u, INT16_MAX);
    }
    HAC_CHECK_EQ_U64(columns_used(), HISTORY_SERIES_MAX_COLUMNS);
    HAC_CHECK_EQ_F32(history_series_mean(&g_series), (float)INT16_MAX, 0.0f);

    begin();
    history_series_add(&g_series, FROM_S - 1u, -INT16_MAX);
    add(HISTORY_SERIES_GAP_S - 1u, INT16_MAX);
    HAC_CHECK_EQ_INT(g_series.column[0].first, -INT16_MAX + 91);  // 1 s of 720, over 65534
}

int main(void)
{
    HAC_RUN(nothing_added_is_nothing);
    HAC_RUN(a_value_falls_into_the_column_of_its_time);
    HAC_RUN(a_column_keeps_the_peak_between_its_ends);
    HAC_RUN(values_are_joined_up_to_a_gap);
    HAC_RUN(what_was_before_comes_in_at_the_edge);
    HAC_RUN(what_comes_after_the_end_is_nothing);
    HAC_RUN(the_extremes_and_when_they_were);
    HAC_RUN(the_mean_is_of_the_time);
    HAC_RUN(a_gap_has_no_part_in_the_mean);
    HAC_RUN(a_clock_set_back_joins_nothing_backwards);
    HAC_RUN(the_largest_values_overflow_nothing);
    return hac_test_summary();
}
