// SPDX-License-Identifier: Apache-2.0
//
// The history of one reading (docs/adr/0062-the-history-of-the-readings.md): a line over
// the time, and above it the least of it, the mean and the most in large numbers, each after a
// little gauge whose bar is at its foot, at its middle or at its top. The header says from when to
// when the graph is, to the minute and whatever it is of. Under the graph are a button for each
// period that it can be of and beside them two arrows: it ends now, and they go back a period at a
// time and forth again. Its reading's place on the home screen opens it, or that on the sensors'
// page (ui/screen_sensors.h), which is one level up from either.
//
// The mean is a dashed line, and a ring stands where the least and the most were. A column of the
// graph goes from the least to the most of its time, so that a peak of a minute is in a week's
// graph too; where nothing was measured there is no line. While there is nothing at all, a word
// says so.
//
// What the numbers are, and where the lines across and down stand, is ui/graph_view.h's.

#ifndef HAC_CORE_UI_SCREEN_HISTORY_H
#define HAC_CORE_UI_SCREEN_HISTORY_H

#include <stdint.h>

#include "config/look.h"
#include "domain/civil_time.h"
#include "domain/measurement.h"
#include "frame/framebuffer.h"
#include "history/history_series.h"
#include "ui/graph_stretch.h"
#include "ui/graph_view.h"
#include "ui/menu_parts.h"

#ifdef __cplusplus
extern "C" {
#endif

// The graph's place, for a 960x540 frame; a pixel across is a column of the series. The axis begins
// in the last of its lines.
#define SCREEN_HISTORY_COLUMNS HISTORY_SERIES_MAX_COLUMNS
#define SCREEN_HISTORY_GRAPH_X 100
#define SCREEN_HISTORY_GRAPH_Y 162
#define SCREEN_HISTORY_GRAPH_H 257
#define SCREEN_HISTORY_AXIS_Y 418

// How far across the frame, and how far down, a moment and a value of the graph are: the least of
// it stays clear of the axis by more than its ring, however low it is, and what is written at the
// lowest of the lines across clear of the times.
int32_t screen_history_x(float at);
int32_t screen_history_y(const graph_view_t *g, float height);

// The button of `period`, and that of the arrow on either side of them. Public for the tests;
// nothing else should need them.
rect_t screen_history_period_place(graph_period_t period);
rect_t screen_history_arrow_place(menu_arrow_side_t side);

// What a tap at (x, y) of the history of `quantity` over `stretch` asks for: MENU_PERIOD,
// MENU_EARLIER, MENU_LATER, what the header does, or nothing.
menu_answer_t screen_history_answer(const look_t *look, quantity_t quantity,
                                    const graph_stretch_t *stretch, uint16_t x, uint16_t y);

// Repaints the whole of `fb`, clipping as screen_home_render() does. `series` is of `quantity` over
// `stretch`, in SCREEN_HISTORY_COLUMNS columns; NULL where there is no history.
void screen_history_render(framebuffer_t *fb, const look_t *look, quantity_t quantity,
                           const graph_stretch_t *stretch, const history_series_t *series,
                           const time_zone_t *zone);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_SCREEN_HISTORY_H
