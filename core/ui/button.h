// SPDX-License-Identifier: Apache-2.0
//
// What there is to tap, drawn alike on every screen: white in a grey outline with round corners,
// black where it is what is chosen, and where it asks for nothing faint, its outline too
// (docs/adr/0058-the-menu-and-the-look.md). And the one that every screen has in its corner, in the
// same place and as large: on the home screen the stripes that open the menu, on the menu and its
// pages the house that leads home.

#ifndef HAC_CORE_UI_BUTTON_H
#define HAC_CORE_UI_BUTTON_H

#include <stdbool.h>
#include <stdint.h>

#include "frame/framebuffer.h"
#include "ui/icon.h"

#ifdef __cplusplus
extern "C" {
#endif

// For a 960x540 frame, whose bar is as high as a finger's reach there.
#define BUTTON_BAR_Y 9
#define BUTTON_BAR_H 55
#define BUTTON_BAR_REACH_H 72
#define BUTTON_CORNER_X 20
#define BUTTON_CORNER_W 65
#define BUTTON_CORNER_REACH_W 100  // CHOICE, the owner's: 15 px past its end

typedef enum {
    BUTTON_AVAILABLE = 0,
    BUTTON_CHOSEN,
    BUTTON_OFF,  // it asks for nothing
} button_state_t;

// The greys of ui/ink.h to draw on one with.
typedef struct {
    uint8_t ink;
    uint8_t second;  // of what stands under its name
    uint8_t paper;
} button_inks_t;

// Returns what to draw on it with.
button_inks_t button_draw(framebuffer_t *fb, const rect_t *place, button_state_t state);

// `icon` in the middle of the one at `place`, in a grey of ui/ink.h.
void button_draw_icon(framebuffer_t *fb, const rect_t *place, const icon_t *icon, uint8_t gray);

// Whether a finger at (x, y) is within `reach`: its left and its upper edge are in it, the others
// are not.
bool button_reached(const rect_t *reach, uint16_t x, uint16_t y);

// The corner's place.
extern const rect_t button_corner;

// Whether a finger at (x, y) is on the corner's.
bool button_on_corner(uint16_t x, uint16_t y);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_BUTTON_H
