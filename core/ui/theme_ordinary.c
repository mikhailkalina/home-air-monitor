// SPDX-License-Identifier: Apache-2.0

#include "ui/theme.h"

#include "ui/fonts/font_dejavu_sans.h"
#include "ui/icons/icons_ordinary.h"
#include "ui/ink.h"

// CHOICE: a grey lighter by the claim, dark enough to be read. It is of the nominal
// scale; the panel's own is to be measured again (docs/hardware/board_notes.md, open items).
#define INK_STALE 6u

// A cell with its number in `digits`; all else is the same in each.
#define CELL(digits)                  \
    {                                 \
        .name = &font_dejavu_sans_32, \
        .number = &(digits),          \
        .word = &font_dejavu_sans_32, \
        .mark = icons_ordinary.mark,  \
    }

const theme_t theme_ordinary = {
    .ink =
        {
            .paper = INK_BACKGROUND,
            .text = INK_PRIMARY,
            .quiet = INK_SECONDARY,
            .number =
                {
                    [VAL_OK] = INK_PRIMARY,
                    [VAL_STALE] = INK_STALE,
                    [VAL_ERROR] = INK_PRIMARY,
                    [VAL_WARMUP] = INK_PRIMARY,
                    [VAL_UNAVAILABLE] = INK_SECONDARY,
                },
        },
    .font =
        {
            .bar = &font_dejavu_sans_40,
            .battery = &font_dejavu_sans_32,
        },
    .reading =
        {
            [HOME_HEADLINE] = {.name = &font_dejavu_sans_40,
                               .number = &font_dejavu_sans_digits_200,
                               .word = &font_dejavu_sans_48,
                               .mark = icons_ordinary.large_mark},
            [HOME_CELL_SMALL] = CELL(font_dejavu_sans_digits_88),
            [HOME_CELL_MEDIUM] = CELL(font_dejavu_sans_digits_108),
            [HOME_CELL_LARGE] = CELL(font_dejavu_sans_digits_116),
        },
    .icon = &icons_ordinary,
};
