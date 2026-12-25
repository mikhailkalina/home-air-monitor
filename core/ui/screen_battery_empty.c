// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_battery_empty.h"

#include <stddef.h>

#include "text/text_append.h"
#include "ui/fonts/font_dejavu_sans.h"
#include "ui/gfx.h"
#include "ui/view_model.h"

// Layout in pixels, centred in the same landscape frame as the other screens.
#define EMPTY_CELL_Y 90
#define EMPTY_CELL_W 260
#define EMPTY_CELL_H 120
#define EMPTY_CELL_LINE 8
#define EMPTY_CELL_TIP_W 14
#define EMPTY_CELL_TIP_H 48
// The sliver at the empty end, clear of the outline by its gap.
#define EMPTY_CELL_GAP 8
#define EMPTY_CELL_LEFT_W 12
#define EMPTY_TITLE_Y 300
#define EMPTY_ADVICE_Y 370
#define EMPTY_SINCE_Y 460
#define EMPTY_TEXT_BYTES 64u

// A cell lying on its side, its tip to the right, next to nothing left in it.
static void draw_cell(framebuffer_t *fb, uint8_t ink, uint8_t background)
{
    const int32_t x = ((int32_t)fb->width - EMPTY_CELL_W - EMPTY_CELL_TIP_W) / 2;
    const int32_t y = EMPTY_CELL_Y;
    gfx_fill_rect(fb, x, y, EMPTY_CELL_W, EMPTY_CELL_H, ink);
    gfx_fill_rect(fb, x + EMPTY_CELL_LINE, y + EMPTY_CELL_LINE, EMPTY_CELL_W - 2 * EMPTY_CELL_LINE,
                  EMPTY_CELL_H - 2 * EMPTY_CELL_LINE, background);
    gfx_fill_rect(fb, x + EMPTY_CELL_W, y + (EMPTY_CELL_H - EMPTY_CELL_TIP_H) / 2, EMPTY_CELL_TIP_W,
                  EMPTY_CELL_TIP_H, ink);
    const int32_t inset = EMPTY_CELL_LINE + EMPTY_CELL_GAP;
    gfx_fill_rect(fb, x + inset, y + inset, EMPTY_CELL_LEFT_W, EMPTY_CELL_H - 2 * inset, ink);
}

void screen_battery_empty_render(framebuffer_t *fb, uint64_t since_wall_ms, const time_zone_t *zone)
{
    const uint8_t background = fb->format == PIXFMT_MONO1 ? 0u : VM_INK_BACKGROUND;
    const uint8_t primary = fb->format == PIXFMT_MONO1 ? 1u : VM_INK_PRIMARY;
    framebuffer_clear(fb, background);
    draw_cell(fb, primary, background);
    gfx_draw_text_centred(fb, EMPTY_TITLE_Y, &font_dejavu_sans_48, "Battery empty", primary);
    gfx_draw_text_centred(fb, EMPTY_ADVICE_Y, &font_dejavu_sans_32, "Connect USB to charge",
                          primary);
    if (since_wall_ms == 0u) {
        return;
    }
    char at[VM_UPDATED_TEXT_MAX];
    view_model_local_date_time_text(at, sizeof(at), since_wall_ms, zone);
    char text[EMPTY_TEXT_BYTES];
    const size_t len = text_append_str(text, sizeof(text), 0u, "No measurements since ");
    (void)text_append_str(text, sizeof(text), len, at);
    gfx_draw_text_centred(fb, EMPTY_SINCE_Y, &font_dejavu_sans_32, text, primary);
}
