// SPDX-License-Identifier: Apache-2.0
//
// What a test asks of a picture in one ink, an icon (ui/icon.h) or a character of a font: its
// pixels, whether it is even, and the shapes it is made of. What an eye sees as one stroke or one
// hole, and what it finds uneven, is counted here in the bits that reach the panel.

#ifndef HAC_TESTS_PICTURES_H
#define HAC_TESTS_PICTURES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ui/fonts/font.h"
#include "ui/icon.h"

#define PICTURE_SHAPES_MAX 16  // more than any has

// Pixels that hang together: the smallest box around them, and how many they are.
typedef struct {
    int32_t x;
    int32_t y;
    int32_t w;
    int32_t h;
    int32_t pixels;
} shape_t;

// A character's bitmap; an empty picture where the font has none.
icon_t picture_of_character(const font_t *font, uint32_t codepoint);

bool picture_has(const icon_t *picture, int32_t x, int32_t y);

// How many pixels are otherwise than their mirror image, across the picture's middle column or
// down past its middle row.
int32_t picture_uneven_across(const icon_t *picture);
int32_t picture_uneven_down(const icon_t *picture);

// The picture's shapes of ink, pixels that touch at a corner in one; and its holes, paper with ink
// all around, for which a corner is no way through. From the top down, then from the left; the
// places after the last are made empty. How many there are.
int32_t picture_shapes(const icon_t *picture, shape_t shapes[PICTURE_SHAPES_MAX]);
int32_t picture_holes(const icon_t *picture, shape_t holes[PICTURE_SHAPES_MAX]);

// Whether what is within the one box is within the other, pixel for pixel.
bool picture_boxes_alike(const icon_t *picture, const shape_t *one, const shape_t *other);

#endif  // HAC_TESTS_PICTURES_H
