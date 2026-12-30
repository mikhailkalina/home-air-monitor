// SPDX-License-Identifier: Apache-2.0

#include "history/history.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define MS_PER_S 1000u

// How much more than its stretch a read asks for: what comes before it, a gap's length of it
// (history_series_add()), and records that a restart made sooner than their pace.
#define BEFORE_S (2u * HISTORY_SERIES_GAP_S)

// The values of a record in their order, which the flash has: a new one goes with another MAGIC
// (history_log.c). `per_unit` is how finely each is kept, finer than any screen shows it.
static const struct {
    quantity_t quantity;
    float per_unit;
} k_values[HISTORY_LOG_VALUES] = {
    {QUANTITY_TEMPERATURE, 100.0f},  // to 327 degrees
    {QUANTITY_HUMIDITY, 100.0f},    {QUANTITY_PRESSURE, 10.0f},
    {QUANTITY_CO2, 1.0f},  // to 32767 ppm, of the 40000 that an SCD41 can say
    {QUANTITY_IAQ, 10.0f},
};

// Its place in a record; HISTORY_LOG_VALUES for one that has none.
static size_t place_of(quantity_t quantity)
{
    size_t i = 0u;
    while (i < HISTORY_LOG_VALUES && k_values[i].quantity != quantity) {
        ++i;
    }
    return i;
}

static int16_t packed(const measurement_f32_t *m, float per_unit)
{
    if (m->status != VAL_OK || !isfinite(m->value)) {
        return HISTORY_LOG_NONE;
    }
    const float scaled = m->value * per_unit;
    if (scaled >= (float)INT16_MAX) {
        return INT16_MAX;
    }
    return (scaled <= -(float)INT16_MAX) ? -INT16_MAX : (int16_t)lroundf(scaled);
}

void history_init(history_t *h, port_flash_t *flash)
{
    memset(h, 0, sizeof(*h));
    history_log_init(&h->log, flash);
}

void history_keep(const history_t *h, history_kept_t *kept)
{
    kept->end = h->log.end;
    kept->tried = h->tried;
    kept->tried_ms = h->tried_ms;
    kept->newest_ms = h->newest_ms;
}

void history_resume(history_t *h, const history_kept_t *kept)
{
    history_log_resume(&h->log, &kept->end);
    h->tried = kept->tried;
    h->tried_ms = kept->tried_ms;
    h->newest_ms = kept->newest_ms;
}

// The record of `air`, and when the newest of its values was measured; 0 if it has none.
static uint64_t record_of(const air_sample_t *air, history_record_t *r)
{
    uint64_t newest_ms = 0u;
    for (size_t i = 0u; i < HISTORY_LOG_VALUES; ++i) {
        const measurement_f32_t *m = &air->by_quantity[k_values[i].quantity];
        r->values[i] = packed(m, k_values[i].per_unit);
        if (r->values[i] != HISTORY_LOG_NONE && m->ts_ms > newest_ms) {
            newest_ms = m->ts_ms;
        }
    }
    return newest_ms;
}

history_outcome_t history_step(history_t *h, const air_sample_t *air, uint64_t now_ms,
                               uint64_t wall_ms)
{
    if (wall_ms == 0u || (h->tried && now_ms < h->tried_ms + HISTORY_PACE_MS)) {
        return HISTORY_NOT_DUE;
    }
    history_record_t r = {.utc_s = (uint32_t)(wall_ms / MS_PER_S)};
    const uint64_t newest_ms = record_of(air, &r);
    if (newest_ms <= h->newest_ms) {
        return HISTORY_NOT_DUE;
    }
    h->tried = true;
    h->tried_ms = now_ms;
    h->status = history_log_append(&h->log, &r);
    if (h->status != HAL_OK) {
        return HISTORY_FAILED;
    }
    h->newest_ms = newest_ms;
    h->records++;
    return HISTORY_RECORDED;
}

bool history_has(quantity_t quantity)
{
    return place_of(quantity) < HISTORY_LOG_VALUES;
}

typedef struct {
    history_series_t *series;
    size_t place;
} reading_t;

static void take(void *ctx, const history_record_t *r)
{
    const reading_t *reading = ctx;
    const int16_t value = r->values[reading->place];
    if (value != HISTORY_LOG_NONE) {
        history_series_add(reading->series, r->utc_s, value);
    }
}

uint32_t history_oldest_s(history_t *h)
{
    uint32_t utc_s = 0u;
    h->status = history_log_oldest(&h->log, &utc_s);
    return (h->status == HAL_OK) ? utc_s : 0u;
}

const history_series_t *history_read(history_t *h, quantity_t quantity, history_until_t until,
                                     uint32_t period_s, uint32_t columns)
{
    const uint32_t to_s = until.to_s;
    const uint32_t from_s = (to_s > period_s) ? to_s - period_s : 0u;
    history_series_begin(&h->series, from_s, to_s, columns);
    if (to_s <= from_s || until.now_s < to_s || !history_has(quantity)) {
        return &h->series;
    }
    reading_t reading = {.series = &h->series, .place = place_of(quantity)};
    const uint32_t newest = (until.now_s - from_s + BEFORE_S) / (HISTORY_PACE_MS / MS_PER_S);
    h->status = history_log_visit(&h->log, newest, take, &reading);
    return &h->series;
}

float history_value(quantity_t quantity, float in_series)
{
    const size_t place = place_of(quantity);
    return (place < HISTORY_LOG_VALUES) ? in_series / k_values[place].per_unit : in_series;
}
