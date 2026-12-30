// SPDX-License-Identifier: Apache-2.0
//
// core/ui/graph_stretch.c: what a graph opens with, and where a step back or forth from it leads.

#include "ui/graph_stretch.h"

#include "hac_test.h"

#define NOW_S 1798554000u  // 2026-12-29T14:20:00Z
#define HOUR_S 3600u

// Of most quantities eight hours say something, of the pressure a week.
static void each_quantity_has_a_period_to_begin_with(void)
{
    for (int i = 0; i < QUANTITY_COUNT; ++i) {
        HAC_CHECK_EQ_INT(graph_period_first((quantity_t)i),
                         (i == QUANTITY_PRESSURE) ? GRAPH_WEEK : GRAPH_8_HOURS);
    }
}

static void each_period_is_longer_than_the_one_before_it(void)
{
    HAC_CHECK_EQ_U64(graph_period_s(GRAPH_HOUR), HOUR_S);
    for (int i = 1; i < GRAPH_PERIOD_COUNT; ++i) {
        HAC_CHECK(graph_period_s((graph_period_t)i) >=
                  3u * graph_period_s((graph_period_t)(i - 1)));
    }
    HAC_CHECK_EQ_U64(graph_period_s(GRAPH_MONTH), 30u * 24u * HOUR_S);
}

// Five steps back and as many forth, while the clock goes on: each stretch begins where the next
// one back ends, the way forth is the same, and at its end is now.
static void the_way_forth_is_the_way_back(void)
{
    for (int i = 0; i < GRAPH_PERIOD_COUNT; ++i) {
        const graph_period_t period = (graph_period_t)i;
        const uint32_t length_s = graph_period_s(period);
        graph_stretch_t s = {period, NOW_S, NOW_S, NOW_S - 6u * length_s};
        uint32_t ends[6] = {NOW_S};
        for (uint32_t step = 1u; step <= 5u; ++step) {
            HAC_CHECK(graph_stretch_has_earlier(&s));
            s.to_s = graph_stretch_earlier(&s);
            s.now_s += 7u;
            HAC_CHECK(graph_stretch_is_past(&s));
            HAC_CHECK_EQ_U64(s.to_s, NOW_S - step * length_s);
            ends[step] = s.to_s;
        }
        HAC_CHECK(!graph_stretch_has_earlier(&s));  // the first record is its first
        for (uint32_t step = 5u; step-- > 1u;) {
            s.to_s = graph_stretch_later(&s);
            HAC_CHECK_EQ_U64(s.to_s, ends[step]);
        }
        HAC_CHECK_EQ_U64(graph_stretch_later(&s), GRAPH_TO_NOW);
    }
}

// An hour of yesterday, and then the week that ended with it: a step forth from that is now, for
// the week after it is not over yet.
static void a_step_forth_does_not_lead_past_now(void)
{
    const graph_stretch_t week = {GRAPH_WEEK, NOW_S - 20u * HOUR_S, NOW_S, 1u};
    HAC_CHECK_EQ_U64(graph_stretch_later(&week), GRAPH_TO_NOW);
    // One that would end so shortly before now that the next were nearly all to come is now too.
    const graph_stretch_t hour = {GRAPH_HOUR, NOW_S - HOUR_S - 600u, NOW_S, 1u};
    HAC_CHECK_EQ_U64(graph_stretch_later(&hour), GRAPH_TO_NOW);
    const graph_stretch_t two = {GRAPH_HOUR, NOW_S - 2u * HOUR_S, NOW_S, 1u};
    HAC_CHECK_EQ_U64(graph_stretch_later(&two), NOW_S - HOUR_S);
}

static void without_a_clock_or_records_there_is_nowhere_to_go(void)
{
    const graph_stretch_t no_clock = {.period = GRAPH_WEEK};
    HAC_CHECK(!graph_stretch_has_earlier(&no_clock) && !graph_stretch_is_past(&no_clock));
    const graph_stretch_t no_records = {GRAPH_HOUR, NOW_S, NOW_S, 0u};
    HAC_CHECK(!graph_stretch_has_earlier(&no_records) && !graph_stretch_is_past(&no_records));
}

int main(void)
{
    HAC_RUN(each_quantity_has_a_period_to_begin_with);
    HAC_RUN(each_period_is_longer_than_the_one_before_it);
    HAC_RUN(the_way_forth_is_the_way_back);
    HAC_RUN(a_step_forth_does_not_lead_past_now);
    HAC_RUN(without_a_clock_or_records_there_is_nowhere_to_go);
    return hac_test_summary();
}
