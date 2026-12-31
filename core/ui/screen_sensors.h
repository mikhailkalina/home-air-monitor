// SPDX-License-Identifier: Apache-2.0
//
// The page "Sensors", which a tile of the menu opens (ui/screen_menu.h): the readings of the home
// screen, in the order that its first layout has them, as they are now, each a button that opens
// its history (ui/screen_history.h); and under them the units, which are chosen here, for what is
// read in more than one. By what a person reads, and not by the part that measures it
// (docs/adr/0062-the-history-of-the-readings.md).
//
// What a reading says is ui/view_model.h's, its states too: an icon in the place of a number that
// there is not, and a mark after one that is not to be taken as it stands.

#ifndef HAC_CORE_UI_SCREEN_SENSORS_H
#define HAC_CORE_UI_SCREEN_SENSORS_H

#include <stdint.h>

#include "config/look.h"
#include "frame/framebuffer.h"
#include "ui/menu_parts.h"
#include "ui/view_model.h"

#ifdef __cplusplus
extern "C" {
#endif

// The button of `field`, and that of `option` of `item`, one of the two choices of a unit. Each
// answers a little past its outline. Public for the tests; nothing else should need them.
rect_t screen_sensors_place(vm_field_t field);
rect_t screen_sensors_unit_place(look_item_t item, uint8_t option);

// What a tap at (x, y) asks for: MENU_HISTORY of a reading, MENU_CHOICE of a unit, what the header
// does, or nothing.
menu_answer_t screen_sensors_answer(const look_t *look, uint16_t x, uint16_t y);

// Repaints the whole of `fb`, clipping as screen_home_render() does. `vm` was built with `look`.
void screen_sensors_render(framebuffer_t *fb, const look_t *look, const view_model_t *vm);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_SCREEN_SENSORS_H
