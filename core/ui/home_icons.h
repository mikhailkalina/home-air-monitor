// SPDX-License-Identifier: Apache-2.0
//
// The home screen's icons, by their role: in every style the same ones
// (docs/adr/0057-the-home-screen-in-icons.md). Drawn by apps/tools/icon_gen/generate_icons.py;
// their sizes go with those of the texts beside them (ui/home_layouts.c).

#ifndef HAC_CORE_UI_HOME_ICONS_H
#define HAC_CORE_UI_HOME_ICONS_H

#include "domain/air_quality.h"
#include "domain/measurement.h"
#include "ui/icon.h"
#include "ui/view_model.h"

#ifdef __cplusplus
extern "C" {
#endif

// A number in a name is the pictures' side in pixels.
typedef struct {
    // In a home screen that stands in little on the page of its looks: none but for the four that a
    // layout has large.
    icon_t symbol_24[QUANTITY_COUNT];
    // Before a name: what is measured. None for QUANTITY_VOC_INDEX, which no screen shows.
    icon_t symbol_34[QUANTITY_COUNT];
    icon_t symbol_40[QUANTITY_COUNT];
    // After it; none for VM_MARK_NONE.
    icon_t mark_28[VM_MARK_COUNT];
    icon_t mark_34[VM_MARK_COUNT];
    // In a number's place; none for VAL_OK and VAL_STALE. The smallest on the sensors' page.
    icon_t state_34[VAL_STATUS_COUNT];
    icon_t state_60[VAL_STATUS_COUNT];
    icon_t state_72[VAL_STATUS_COUNT];
    icon_t state_110[VAL_STATUS_COUNT];
    icon_t state_130[VAL_STATUS_COUNT];
    // Before a word, or in its place, saying the same; none for AIR_LEVEL_UNKNOWN.
    icon_t face_32[AIR_LEVEL_COUNT];
    icon_t dot;  // between a name and its word
    // Before the names on the menu's tiles.
    icon_t screen;
    icon_t language;
    icon_t firmware;
    icon_t diagnostics;
    icon_t sensors;
    icon_t card_line;
    icon_t network;
    icon_t history;  // on the card's page: the graphs, which need no card
    icon_t back;     // on the arrows that turn over pages and times
    icon_t on;
    // In the bar's corner: three stripes that open the menu, and there the way home.
    icon_t menu;
    icon_t house;
    // The bar's.
    icon_t updated;              // before the time: of the last reading, not of now
    icon_t usb[USB_LINK_COUNT];  // none for USB_LINK_NONE
    // Of the card, touch, the broker and Wi-Fi, what is drawn over all of it in a grey: a line
    // across it where it does not work, and nothing where that is not known, there is no card, or
    // touch is only asleep.
    icon_t card;  // all of it, with nothing on it
    icon_t card_now[CARD_STATUS_COUNT];
    icon_t touch[TOUCH_STATUS_COUNT];  // all of it for TOUCH_WORKS
    icon_t cloud;                      // all of the broker's
    icon_t broker[VM_BROKER_COUNT];
    icon_t wifi[VM_WIFI_COUNT];  // all of it for VM_WIFI_STRONG
    icon_t battery;              // an empty one
    // All of its size, and over it: how much of it is full, none for an empty one, and what
    // stands in the percentage's place. Where it is full, that is knocked out.
    icon_t charge[BATTERY_BARS + 1u];
    icon_t bolt;       // on USB
    icon_t no_charge;  // the percentage is not known
    // With two bars on USB the charge would end within the bolt: both in one picture, instead of
    // them.
    icon_t charge_with_bolt;
} home_icons_t;

extern const home_icons_t home_icons;

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_HOME_ICONS_H
