// SPDX-License-Identifier: Apache-2.0
//
// The history of one reading (docs/adr/0062-the-history-of-the-readings.md): a line over
// the time, the least of it, the mean and the most in large numbers above, and under it a button
// for each period that it can be of. It ends now, and two buttons in the header go back a period at
// a time and forth again; where there is nothing to go to, a faint angle stands in the button's
// place. Of a time that is past the header says when that was. Its reading's place on the home
// screen opens it, and its page among the sensors (ui/screen_sensor.h), which the way back leads to
// from either.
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
#include "ui/menu_parts.h"

#ifdef __cplusplus
extern "C" {
#endif

// The graph's place, for a 960x540 frame; a pixel across is a column of the series.
#define SCREEN_HISTORY_COLUMNS HISTORY_SERIES_MAX_COLUMNS
#define SCREEN_HISTORY_GRAPH_X 100
#define SCREEN_HISTORY_GRAPH_Y 166
#define SCREEN_HISTORY_GRAPH_H 255
// The buttons under it, one beside the other from MENU_MARGIN on, in a line that begins here.
#define SCREEN_HISTORY_PERIODS_Y 463
#define SCREEN_HISTORY_PERIOD_W 176
#define SCREEN_HISTORY_PERIOD_GAP 10

// The buttons in the header, as high as the others there; each answers half way to the other one,
// and as far past its left end as the corner's does past its right one.
#define SCREEN_HISTORY_EARLIER_X 800
#define SCREEN_HISTORY_LATER_X 875
#define SCREEN_HISTORY_STEP_REACH_X 785

// What a tap at (x, y) of the history of `quantity` over `stretch` asks for: MENU_HOME, MENU_BACK,
// MENU_PERIOD, MENU_EARLIER, MENU_LATER, or nothing.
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
