// SPDX-License-Identifier: Apache-2.0
//
// The page "Sensors", which a line of the menu opens (ui/screen_menu.h): a line for each reading
// of the home screen, in the order that its first layout has them, with a button that leads to the
// reading's own page (ui/screen_sensor.h) and says what is found there. By what a person reads, and
// not by the part that measures it (docs/adr/0062-the-history-of-the-readings.md).

#ifndef HAC_CORE_UI_SCREEN_SENSORS_H
#define HAC_CORE_UI_SCREEN_SENSORS_H

#include <stdint.h>

#include "config/look.h"
#include "domain/measurement.h"
#include "frame/framebuffer.h"
#include "ui/menu_parts.h"

#ifdef __cplusplus
extern "C" {
#endif

// The lines, from the top. Public for the tests; nothing else should need them.
#define SCREEN_SENSORS_LINE_COUNT 5
extern const quantity_t screen_sensors_lines[SCREEN_SENSORS_LINE_COUNT];

// What a tap at (x, y) asks for: MENU_HOME, MENU_BACK, MENU_SENSOR, or nothing.
menu_answer_t screen_sensors_answer(const look_t *look, uint16_t x, uint16_t y);

// Repaints the whole of `fb`, clipping as screen_home_render() does.
void screen_sensors_render(framebuffer_t *fb, const look_t *look);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_SCREEN_SENSORS_H
