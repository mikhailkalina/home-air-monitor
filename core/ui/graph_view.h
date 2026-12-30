// SPDX-License-Identifier: Apache-2.0
//
// What the history's screen says (ui/screen_history.h) of a stretch of one quantity
// (history/history_series.h): the three numbers over the graph, in the units and the language
// chosen, and what stands at its axes (docs/adr/0062-the-history-of-the-readings.md). Where all of
// it is drawn is the screen's.
//
// Up and down the graph has the values that there are and a little more, however few they span:
// but at least so much that what a sensor makes of still air is no mountains. The lines across are
// at round numbers of the unit that is shown, GRAPH_LEVELS_MAX of them at the most; those down at
// whole hours of the local time, or at midnights with their dates, a month's at round ones.
//
// Pure: everything it needs is handed in.

#ifndef HAC_CORE_UI_GRAPH_VIEW_H
#define HAC_CORE_UI_GRAPH_VIEW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "config/look.h"
#include "domain/civil_time.h"
#include "domain/measurement.h"
#include "history/history_series.h"
#include "ui/view_model.h"

#ifdef __cplusplus
extern "C" {
#endif

// How long a graph can be, up to now.
typedef enum {
    GRAPH_HOUR = 0,
    GRAPH_8_HOURS,
    GRAPH_DAY,
    GRAPH_WEEK,
    GRAPH_MONTH,
    GRAPH_PERIOD_COUNT,
} graph_period_t;

#define GRAPH_LEVELS_MAX 5u
#define GRAPH_TIMES_MAX 8u

// A line across or down, and what is written at its end.
typedef struct {
    float at;  // 0 at the bottom or at the left to 1
    char text[VM_TEXT_MAX];
} graph_mark_t;

typedef struct {
    bool any;  // false: there are no values, and so no marks either; a dash for each number
    char low[VM_TEXT_MAX];
    char mean[VM_TEXT_MAX];
    char high[VM_TEXT_MAX];
    graph_mark_t levels[GRAPH_LEVELS_MAX];
    size_t level_count;
    graph_mark_t times[GRAPH_TIMES_MAX];
    size_t time_count;
    // Where a value of the series is, up from the bottom: graph_view_height().
    float per_value;
    float at_nought;
} graph_view_t;

uint32_t graph_period_s(graph_period_t period);

// CHOICE, the owner's: what a graph opens with. MEASURED, over 62 days of recordings: in eight
// hours the air changes by enough to see, 200 ppm or 1 degree, in 65 to 90 of a hundred, and in one
// hour in 7 to 20; the pressure by 5 hPa in a week always, and in a day every other time
// (docs/adr/0062-the-history-of-the-readings.md, amended).
graph_period_t graph_period_first(quantity_t quantity);

// `series` is of `quantity` over `period`, or NULL where there is no history.
void graph_view_build(graph_view_t *g, const history_series_t *series, quantity_t quantity,
                      graph_period_t period, const time_zone_t *zone, const look_t *look);

// How high `in_series`, a value of the series, stands: 0 at the bottom to 1 at the top.
float graph_view_height(const graph_view_t *g, float in_series);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_GRAPH_VIEW_H
