// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_battery_empty.h"

#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/ink.h"
#include "ui/view_model.h"

// Layout in pixels, centred in the same landscape frame as the other screens.
// The cell is the bar's (home_icons.battery, 75 x 44) at a height of 120, drawn and not enlarged:
// a picture of one bit has steps for corners then. Nearly nothing is left in it, a sign and no
// measure.
#define EMPTY_CELL_Y 90
#define EMPTY_CELL_W 205  // with its contact
#define EMPTY_CELL_SHELL_W 188
#define EMPTY_CELL_H 120
#define EMPTY_CELL_RADIUS 33
#define EMPTY_CELL_LINE 14
#define EMPTY_CELL_WHITE 6  // between the shell and what is left within it, and the contact
#define EMPTY_CELL_CONTACT_H 50
#define EMPTY_CELL_CONTACT_RADIUS 5
#define EMPTY_CELL_CONTACT_FLAT_W 6  // of it the side to the shell, nearly square
#define EMPTY_CELL_CONTACT_FLAT_RADIUS 3
#define EMPTY_CELL_LEFT_W 12
#define EMPTY_CELL_LEFT_H 66
#define EMPTY_TITLE_Y 300
#define EMPTY_ADVICE_Y 370
#define EMPTY_SINCE_Y 460

// `w` x `h` of ink, its left end at `x`, about the middle of the cell's height.
static void draw_part(framebuffer_t *fb, int32_t x, int32_t w, int32_t h, int32_t radius,
                      uint8_t ink)
{
    gfx_fill_round_rect(fb, x, EMPTY_CELL_Y + (EMPTY_CELL_H - h) / 2, w, h, radius, ink);
}

// A cell lying on its side, its contact to the right.
static void draw_cell(framebuffer_t *fb, uint8_t ink, uint8_t background)
{
    const int32_t x = ((int32_t)fb->width - EMPTY_CELL_W) / 2;
    const rect_t shell = {(uint16_t)x, EMPTY_CELL_Y, EMPTY_CELL_SHELL_W, EMPTY_CELL_H};
    gfx_round_box(fb, &shell, EMPTY_CELL_RADIUS, EMPTY_CELL_LINE, ink, background);
    const int32_t contact_x = x + EMPTY_CELL_SHELL_W + EMPTY_CELL_WHITE;
    draw_part(fb, contact_x, x + EMPTY_CELL_W - contact_x, EMPTY_CELL_CONTACT_H,
              EMPTY_CELL_CONTACT_RADIUS, ink);
    draw_part(fb, contact_x, EMPTY_CELL_CONTACT_FLAT_W, EMPTY_CELL_CONTACT_H,
              EMPTY_CELL_CONTACT_FLAT_RADIUS, ink);
    draw_part(fb, x + EMPTY_CELL_LINE + EMPTY_CELL_WHITE, EMPTY_CELL_LEFT_W, EMPTY_CELL_LEFT_H,
              EMPTY_CELL_LEFT_W / 2, ink);
}

void screen_battery_empty_render(framebuffer_t *fb, uint64_t since_wall_ms, const time_zone_t *zone,
                                 const language_t *language)
{
    const char *const *words = language->words;
    const uint8_t background = ink_in(fb, INK_BACKGROUND);
    const uint8_t primary = ink_in(fb, INK_PRIMARY);
    framebuffer_clear(fb, background);
    draw_cell(fb, primary, background);
    gfx_draw_text_centred(fb, EMPTY_TITLE_Y, &font_roboto_text_40, words[WORD_BATTERY_EMPTY],
                          primary);
    gfx_draw_text_centred(fb, EMPTY_ADVICE_Y, &font_roboto_value_30, words[WORD_CONNECT_USB],
                          primary);
    if (since_wall_ms == 0u) {
        return;
    }
    char at[VM_UPDATED_TEXT_MAX];
    view_model_local_date_time_text(at, sizeof(at), since_wall_ms, zone, language);
    char text[LANGUAGE_TEXT_MAX];
    language_fill(text, sizeof(text), words[WORD_NO_MEASUREMENTS_SINCE], at);
    gfx_draw_text_centred(fb, EMPTY_SINCE_Y, &font_roboto_value_30, text, primary);
}
