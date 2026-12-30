// SPDX-License-Identifier: Apache-2.0
//
// One quantity over a stretch of time, as a graph of so many columns needs it, and what it came to
// over it: the least, the mean and the most (docs/adr/0062-the-history-of-the-readings.md).
//
// Values are given one by one, with the time of each, in the order they were recorded in, and none
// is kept: a column has the first and the last of its time and the least and the most, so that
// a peak of a minute is still there in a week. The mean is of the time, not of the values: on USB
// there are five times as many of them as on a battery.
//
// Two values further apart than HISTORY_SERIES_GAP_S have nothing between them: the device was
// off, or the sensor failed.
//
// Pure: values as history/history_log.h has them, whatever they mean.

#ifndef HAC_CORE_HISTORY_HISTORY_SERIES_H
#define HAC_CORE_HISTORY_HISTORY_SERIES_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// CHOICE: the widest graph there is (ui/screen_history.h).
#define HISTORY_SERIES_MAX_COLUMNS 840u

// CHOICE: two of a battery's measurements missed, which come five minutes apart
// (app/duty_cycle.h), and some more.
#define HISTORY_SERIES_GAP_S 720u

// CHOICE: how much time a value stands for that has none before it: the pace on USB
// (history/history.h).
#define HISTORY_SERIES_ALONE_S 60u

typedef struct {
    int16_t first;
    int16_t last;
    int16_t low;
    int16_t high;
    bool any;     // the four hold something
    bool joined;  // `first` goes on from the `last` of the nearest column before it
} history_column_t;

typedef struct {
    // The stretch, both ends in it, and its columns.
    uint32_t from_s;
    uint32_t to_s;
    uint32_t columns;
    history_column_t column[HISTORY_SERIES_MAX_COLUMNS];

    // Of all of its values: how many, the least and the most and when each was first there.
    uint32_t count;
    int16_t low;
    int16_t high;
    uint32_t low_s;
    uint32_t high_s;

    // For the mean, and for the next value.
    int64_t sum;  // of each times the seconds that it stands for
    int64_t seconds;
    bool have_last;
    int16_t last;
    uint32_t last_s;
} history_series_t;

// An empty one, of 1 to HISTORY_SERIES_MAX_COLUMNS columns; `from_s` before `to_s`.
void history_series_begin(history_series_t *s, uint32_t from_s, uint32_t to_s, uint32_t columns);

// A value recorded at `utc_s`. One before the stretch is not counted, and yet the last of them
// says where the graph comes in from, if there is no gap after it; one after it is nothing.
void history_series_add(history_series_t *s, uint32_t utc_s, int16_t value);

// The mean of all of the time that has values; 0 without any.
float history_series_mean(const history_series_t *s);

// The column of a time within the stretch.
uint32_t history_series_column(const history_series_t *s, uint32_t utc_s);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_HISTORY_HISTORY_SERIES_H
