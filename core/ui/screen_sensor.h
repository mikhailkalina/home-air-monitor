// SPDX-License-Identifier: Apache-2.0
//
// The page of one reading, which the page "Sensors" opens (ui/screen_sensors.h): the way to its
// history (ui/screen_history.h) and, of temperature and pressure, the units that every screen
// shows it in (config/look.h). A unit is chosen as everything on the page "Screen" is
// (ui/screen_look.h): by one tap, which is in force at once.

#ifndef HAC_CORE_UI_SCREEN_SENSOR_H
#define HAC_CORE_UI_SCREEN_SENSOR_H

#include <stdint.h>

#include "config/look.h"
#include "domain/measurement.h"
#include "frame/framebuffer.h"
#include "ui/menu_parts.h"

#ifdef __cplusplus
extern "C" {
#endif

// The lines, by their places. Public for the tests; nothing else should need them.
typedef enum {
    SCREEN_SENSOR_HISTORY = 0,
    SCREEN_SENSOR_UNITS,
} screen_sensor_line_t;

// What a tap at (x, y) of the page of `quantity` asks for: MENU_HOME, MENU_BACK, MENU_HISTORY,
// MENU_CHOICE, or nothing.
menu_answer_t screen_sensor_answer(const look_t *look, quantity_t quantity, uint16_t x, uint16_t y);

// Repaints the whole of `fb`, clipping as screen_home_render() does.
void screen_sensor_render(framebuffer_t *fb, const look_t *look, quantity_t quantity);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_SCREEN_SENSOR_H
