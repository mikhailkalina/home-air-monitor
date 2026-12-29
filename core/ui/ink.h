// SPDX-License-Identifier: Apache-2.0
//
// The greys the screens draw with, 0 = black to 15 = white, and what one becomes in a
// buffer that has none.

#ifndef HAC_CORE_UI_INK_H
#define HAC_CORE_UI_INK_H

#include <stdint.h>

#include "frame/framebuffer.h"

#ifdef __cplusplus
extern "C" {
#endif

#define INK_PRIMARY 0u
#define INK_SECONDARY 4u
#define INK_BACKGROUND 15u

// The home screen's alone, in every style. CHOICES by how light each level was MEASURED on the
// panel, in hundredths of the way from its black to its white (docs/adr/0013, amended), and by the
// owner's eye: up to level 6 one can hardly be told from black, and what is thin looks lighter
// than what is solid.
#define INK_HOME_SOFT 8u     // 9: the hourglass
#define INK_HOME_UNIT 8u     // 9: units, and the dash for no sensor
#define INK_HOME_STALE 10u   // 24: an old number, lighter than a fresh one before anything is read
#define INK_HOME_RULE 10u    // 24: the lines
#define INK_HOME_FAINT 11u   // 43: in the bar, what is off, not known or out of reach
#define INK_HOME_GROUND 13u  // 75: under the cards

// The menu's, chosen as those above.
#define INK_MENU_VERSION 11u  // 43: the firmware's version, which is no choice

// `gray` as a pixel of `fb`: itself in PIXFMT_GRAY4; in PIXFMT_MONO1, which has ink or
// none, everything but INK_BACKGROUND is ink.
uint8_t ink_in(const framebuffer_t *fb, uint8_t gray);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_INK_H
