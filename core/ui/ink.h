// SPDX-License-Identifier: Apache-2.0
//
// The greys the screens draw with, 0 = black to 15 = white, and what one becomes in a
// buffer that has none. The home screen takes its greys from a theme (ui/theme.h); the
// others, black on white in every theme, name these.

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

// `gray` as a pixel of `fb`: itself in PIXFMT_GRAY4; in PIXFMT_MONO1, which has ink or
// none, everything but INK_BACKGROUND is ink.
uint8_t ink_in(const framebuffer_t *fb, uint8_t gray);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_INK_H
