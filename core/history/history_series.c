// SPDX-License-Identifier: Apache-2.0

#include "history/history_series.h"

#include <string.h>

void history_series_begin(history_series_t *s, uint32_t from_s, uint32_t to_s, uint32_t columns)
{
    memset(s, 0, sizeof(*s));
    s->from_s = from_s;
    s->to_s = to_s;
    s->columns = (columns < HISTORY_SERIES_MAX_COLUMNS) ? columns : HISTORY_SERIES_MAX_COLUMNS;
}

uint32_t history_series_column(const history_series_t *s, uint32_t utc_s)
{
    const uint64_t into_s = utc_s - s->from_s;
    const uint32_t column = (uint32_t)(into_s * s->columns / (s->to_s - s->from_s));
    return (column < s->columns) ? column : s->columns - 1u;
}

static void put(history_column_t *c, int16_t value, bool joined)
{
    if (!c->any) {
        *c = (history_column_t){value, value, value, value, true, joined};
        return;
    }
    c->last = value;
    c->low = (value < c->low) ? value : c->low;
    c->high = (value > c->high) ? value : c->high;
}

// Where the line from the last value before the stretch to `value` crosses its beginning.
static void come_in(history_series_t *s, uint32_t utc_s, int16_t value)
{
    const int32_t rise = value - s->last;
    const int32_t whole_s = (int32_t)(utc_s - s->last_s);
    const int32_t before_s = (int32_t)(s->from_s - s->last_s);
    put(&s->column[0], (int16_t)(s->last + rise * before_s / whole_s), false);
}

static void count(history_series_t *s, uint32_t utc_s, int16_t value, uint32_t stands_for_s)
{
    if (s->count == 0u || value < s->low) {
        s->low = value;
        s->low_s = utc_s;
    }
    if (s->count == 0u || value > s->high) {
        s->high = value;
        s->high_s = utc_s;
    }
    s->count++;
    s->sum += (int64_t)value * stands_for_s;
    s->seconds += stands_for_s;
}

void history_series_add(history_series_t *s, uint32_t utc_s, int16_t value)
{
    if (utc_s > s->to_s) {
        return;
    }
    // Not from a time after it either: the clock has been set back.
    const bool joined =
        s->have_last && utc_s >= s->last_s && utc_s - s->last_s <= HISTORY_SERIES_GAP_S;
    if (utc_s >= s->from_s) {
        if (joined && s->last_s < s->from_s) {
            come_in(s, utc_s, value);
        }
        put(&s->column[history_series_column(s, utc_s)], value, joined);
        const uint32_t since_s = joined ? utc_s - s->last_s : 0u;
        count(s, utc_s, value, (since_s > 0u) ? since_s : HISTORY_SERIES_ALONE_S);
    }
    s->have_last = true;
    s->last = value;
    s->last_s = utc_s;
}

float history_series_mean(const history_series_t *s)
{
    return (s->seconds > 0) ? (float)((double)s->sum / (double)s->seconds) : 0.0f;
}
