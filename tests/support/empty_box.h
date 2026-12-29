// SPDX-License-Identifier: Apache-2.0
//
// Looks on a screen for the empty box that stands for a character a font lacks (ui/gfx.h):
// each font has the characters of the words that are written with it, and no others
// (apps/tools/font_gen/).

#ifndef HAC_TESTS_EMPTY_BOX_H
#define HAC_TESTS_EMPTY_BOX_H

#include <stdbool.h>
#include <stdint.h>

#include "frame/framebuffer.h"
#include "ui/fonts/font.h"

// Whether `fb` has one of `font`'s, drawn in `ink` on `paper`.
bool has_an_empty_box(const framebuffer_t *fb, const font_t *font, uint8_t ink, uint8_t paper);

#endif  // HAC_TESTS_EMPTY_BOX_H
