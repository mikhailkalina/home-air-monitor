// SPDX-License-Identifier: Apache-2.0
//
// The history of the readings: what the device knew, a record of it a minute at the most, kept in
// flash of its own (ports/port_flash.h) through every restart, sleep and loss of power, without a
// card; and one quantity of it over a stretch of time, for a graph
// (docs/adr/0062-the-history-of-the-readings.md).
//
// A record has what the home screen has numbers of -- the merged reading, so that a graph is of
// the numbers that a person saw -- and of them those that are VAL_OK: not one that has gone stale,
// nor what a sensor says while it warms up. It has the wall clock's time: without one there are no
// records, for nobody could say later when they were.

#ifndef HAC_CORE_HISTORY_HISTORY_H
#define HAC_CORE_HISTORY_HISTORY_H

#include <stdbool.h>
#include <stdint.h>

#include "domain/measurement.h"
#include "hal_status.h"
#include "history/history_log.h"
#include "history/history_series.h"
#include "port_flash.h"

#ifdef __cplusplus
extern "C" {
#endif

// CHOICE: the least time between two records. A column of the shortest graph, an hour, is four
// seconds wide, and one of the day's nearly two minutes; a month of records is 170 sectors of 256.
#define HISTORY_PACE_MS 60000u

// What came of a step.
typedef enum {
    HISTORY_NOT_DUE = 0,  // too soon, nothing new, or no wall clock
    HISTORY_RECORDED,
    HISTORY_FAILED,  // to be tried again in HISTORY_PACE_MS
} history_outcome_t;

// What goes through a deep sleep.
typedef struct {
    history_log_kept_t end;
    bool tried;
    uint64_t tried_ms;
    uint64_t newest_ms;
} history_kept_t;

typedef struct {
    history_log_t log;
    bool tried;               // since the device started
    uint64_t tried_ms;        // ... when, last, on the clock's now_ms()
    uint64_t newest_ms;       // when the newest value of the last record was measured
    uint32_t records;         // made since it was set up: another number, another graph
    hal_status_t status;      // of the last try, or of the last read
    history_series_t series;  // what history_read() read
} history_t;

// Over `flash`, which must outlive it. Reads nothing yet: the first step or read does. Some nine
// kilobytes: the composition knows which memory has them.
void history_init(history_t *h, port_flash_t *flash);

void history_keep(const history_t *h, history_kept_t *kept);
void history_resume(history_t *h, const history_kept_t *kept);

// A record of `air`, if one is due: HISTORY_PACE_MS after the last, and something of it measured
// since. `now_ms` is the monotonic time, `wall_ms` UTC, 0 for none. Some tens of milliseconds
// when a sector is to be erased, every few hours.
history_outcome_t history_step(history_t *h, const air_sample_t *air, uint64_t now_ms,
                               uint64_t wall_ms);

// Whether records have `quantity`.
bool history_has(quantity_t quantity);

// When the oldest record is from, in seconds of UTC; 0 if there is none, or the flash fails.
uint32_t history_oldest_s(history_t *h);

// The end of the stretch that history_read() reads, and now, both in seconds of UTC; 0 for either
// is no wall clock.
typedef struct {
    uint32_t to_s;
    uint32_t now_s;  // whatever is recorded between the two is read too, and left out
} history_until_t;

// `quantity` over the `period_s` seconds up to `until`, in `columns` columns, with what
// came before it as history_series_add() has it. In history_t, until the next call. Without a wall
// clock, and where the flash fails, what could be read, or nothing: h->status says.
const history_series_t *history_read(history_t *h, quantity_t quantity, history_until_t until,
                                     uint32_t period_s, uint32_t columns);

// A value of a series in the quantity's own unit (domain/measurement.h).
float history_value(quantity_t quantity, float in_series);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_HISTORY_HISTORY_H
