// SPDX-License-Identifier: Apache-2.0
//
// What the history's screen says (ui/screen_history.h) of a stretch of one quantity
// (history/history_series.h): from when to when it is, the three numbers over the graph, in the
// units and the language chosen, and what stands at its axes
// (docs/adr/0062-the-history-of-the-readings.md). Where all of it is drawn is the screen's.
//
// Up and down the graph has the values that there are and a little more, however few they span:
// but at least so much that what a sensor makes of still air is no mountains. The lines across are
// at round numbers of the unit that is shown, GRAPH_LEVELS_MAX of them at the most. Those down are
// at round times of the local day in a graph of a day and shorter; a week and a month are cut in
// equal parts from where they begin, a day long or five, and each cut has its date.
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
#include "ui/graph_stretch.h"
#include "ui/view_model.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GRAPH_LEVELS_MAX 5u
#define GRAPH_TIMES_MAX 8u  // a week's cuts, both of its ends among them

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
    // Where a value of the series is, up from the bottom: graph_view_height(); and its least.
    float per_value;
    float at_nought;
    float low_at;
} graph_view_t;

// `series` is of `quantity` over `period`, or NULL where there is no history.
void graph_view_build(graph_view_t *g, const history_series_t *series, quantity_t quantity,
                      graph_period_t period, const time_zone_t *zone, const look_t *look);

// Either end of a stretch, to the minute, in the local time of that moment.
typedef struct {
    char date[VM_TEXT_MAX];  // as the language writes it, "31.12"
    char time[VM_TEXT_MAX];  // "06:00"
} graph_moment_t;

typedef struct {
    graph_moment_t from;
    graph_moment_t to;
} graph_range_t;

// From when to when it is, both ends in full whatever they have in common; dashes in the places of
// the digits without a wall clock.
void graph_view_range(graph_range_t *range, const graph_stretch_t *stretch, const time_zone_t *zone,
                      const language_t *language);

// How high `in_series`, a value of the series, stands: 0 at the bottom to 1 at the top.
float graph_view_height(const graph_view_t *g, float in_series);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_GRAPH_VIEW_H
