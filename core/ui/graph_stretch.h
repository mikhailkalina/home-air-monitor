// SPDX-License-Identifier: Apache-2.0
//
// Which stretch of time a graph is of (docs/adr/0062-the-history-of-the-readings.md, amended): one
// of five lengths, up to now, or up to a moment that has passed, a step of its own length back or
// several. The one that ends now goes on with the clock; one that is past stands still.
//
// Pure: seconds of UTC, whatever a zone makes of them.

#ifndef HAC_CORE_UI_GRAPH_STRETCH_H
#define HAC_CORE_UI_GRAPH_STRETCH_H

#include <stdbool.h>
#include <stdint.h>

#include "domain/measurement.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    GRAPH_HOUR = 0,
    GRAPH_8_HOURS,
    GRAPH_DAY,
    GRAPH_WEEK,
    GRAPH_MONTH,
    GRAPH_PERIOD_COUNT,
} graph_period_t;

uint32_t graph_period_s(graph_period_t period);

// CHOICE, the owner's: what a graph opens with. MEASURED, over 62 days of recordings: in eight
// hours the air changes by enough to see, 200 ppm or 1 degree, in 65 to 90 of a hundred, and in one
// hour in 7 to 20; the pressure by 5 hPa in a week always, and in a day every other time.
graph_period_t graph_period_first(quantity_t quantity);

// An end that is now, whenever that is.
#define GRAPH_TO_NOW 0u

typedef struct {
    graph_period_t period;
    uint32_t to_s;      // its end; `now_s` for one that ends now
    uint32_t now_s;     // when it was drawn; 0 without a wall clock
    uint32_t oldest_s;  // when the first of all records is from; 0 without any
} graph_stretch_t;

// Whether it ends before now, and so whether there is a later one.
bool graph_stretch_is_past(const graph_stretch_t *s);

// Whether anything was recorded before it.
bool graph_stretch_has_earlier(const graph_stretch_t *s);

// Where the one before it ends, and the one after it: GRAPH_TO_NOW where that one would not be over
// yet, or would leave less than its own length up to now.
uint32_t graph_stretch_earlier(const graph_stretch_t *s);
uint32_t graph_stretch_later(const graph_stretch_t *s);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_GRAPH_STRETCH_H
