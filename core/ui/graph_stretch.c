// SPDX-License-Identifier: Apache-2.0

#include "ui/graph_stretch.h"

#define HOUR_S 3600u
#define DAY_S (24u * HOUR_S)

uint32_t graph_period_s(graph_period_t period)
{
    static const uint32_t k_lengths_s[GRAPH_PERIOD_COUNT] = {
        [GRAPH_HOUR] = HOUR_S,     [GRAPH_8_HOURS] = 8u * HOUR_S, [GRAPH_DAY] = DAY_S,
        [GRAPH_WEEK] = 7u * DAY_S, [GRAPH_MONTH] = 30u * DAY_S,
    };
    return k_lengths_s[period];
}

graph_period_t graph_period_first(quantity_t quantity)
{
    return (quantity == QUANTITY_PRESSURE) ? GRAPH_WEEK : GRAPH_8_HOURS;
}

bool graph_stretch_is_past(const graph_stretch_t *s)
{
    return s->to_s < s->now_s;
}

bool graph_stretch_has_earlier(const graph_stretch_t *s)
{
    return s->oldest_s != 0u && (uint64_t)s->oldest_s + graph_period_s(s->period) < s->to_s;
}

uint32_t graph_stretch_earlier(const graph_stretch_t *s)
{
    return s->to_s - graph_period_s(s->period);
}

uint32_t graph_stretch_later(const graph_stretch_t *s)
{
    const uint64_t period_s = graph_period_s(s->period);
    const uint64_t next_s = s->to_s + period_s;
    return (next_s + period_s > s->now_s) ? GRAPH_TO_NOW : (uint32_t)next_s;
}
