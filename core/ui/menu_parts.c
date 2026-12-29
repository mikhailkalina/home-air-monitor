// SPDX-License-Identifier: Apache-2.0

#include "ui/menu_parts.h"

#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/ink.h"
#include "ui/screen_home.h"

#define TITLE_BASELINE 44
#define TITLE_X (MENU_MARGIN + 34)  // after the arrow back
#define RULE_Y 58
#define RULE_PX 3
#define BUTTON_FRAME_PX 2
#define BUTTON_BASELINE 42  // from its top

// An arrow back or on: two strokes at 45 degrees.
#define ARROW_H 27
#define ARROW_STROKE_PX 5
#define ARROW_W (ARROW_H / 2 + ARROW_STROKE_PX)
#define ARROW_Y 16       // beside the title
#define ARROW_LINE_Y 26  // from the top of its line

typedef enum { ARROW_BACK, ARROW_ON } arrow_t;

static void draw_arrow(framebuffer_t *fb, int32_t x, int32_t y, arrow_t arrow, uint8_t gray)
{
    for (int32_t row = 0; row < ARROW_H; ++row) {
        const int32_t from_middle = (row < ARROW_H / 2) ? ARROW_H / 2 - row : row - ARROW_H / 2;
        const int32_t at = (arrow == ARROW_BACK) ? from_middle : ARROW_H / 2 - from_middle;
        gfx_hline(fb, x + at, y + row, ARROW_STROKE_PX, ink_in(fb, gray));
    }
}

void menu_draw_page(framebuffer_t *fb)
{
    const uint8_t quiet = ink_in(fb, INK_SECONDARY);
    framebuffer_clear(fb, ink_in(fb, INK_BACKGROUND));
    draw_arrow(fb, MENU_MARGIN, ARROW_Y, ARROW_BACK, INK_SECONDARY);
    (void)gfx_draw_text(fb, TITLE_X, TITLE_BASELINE, &font_roboto_text_40, SCREEN_HOME_TITLE,
                        quiet);
    gfx_fill_rect(fb, MENU_MARGIN, RULE_Y, (int32_t)fb->width - 2 * MENU_MARGIN, RULE_PX, quiet);
}

menu_inks_t menu_draw_button(framebuffer_t *fb, int32_t x, int32_t line_y, int32_t w, bool chosen)
{
    const menu_inks_t inks = {.ink = ink_in(fb, chosen ? INK_BACKGROUND : INK_PRIMARY),
                              .paper = ink_in(fb, chosen ? INK_PRIMARY : INK_BACKGROUND)};
    const int32_t y = line_y + MENU_BUTTON_Y;
    gfx_fill_rect(fb, x, y, w, MENU_BUTTON_H, ink_in(fb, chosen ? INK_PRIMARY : INK_SECONDARY));
    gfx_fill_rect(fb, x + BUTTON_FRAME_PX, y + BUTTON_FRAME_PX, w - 2 * BUTTON_FRAME_PX,
                  MENU_BUTTON_H - 2 * BUTTON_FRAME_PX, inks.paper);
    return inks;
}

void menu_draw_button_text(framebuffer_t *fb, int32_t middle, int32_t line_y, const char *text,
                           uint8_t ink)
{
    const font_t *font = &font_roboto_text_32;
    (void)gfx_draw_text(fb, middle - gfx_measure_text_ink(font, text) / 2,
                        line_y + MENU_BUTTON_Y + BUTTON_BASELINE, font, text, ink);
}

void menu_draw_arrow_on(framebuffer_t *fb, int32_t line_y)
{
    draw_arrow(fb, (int32_t)fb->width - MENU_MARGIN - ARROW_W, line_y + ARROW_LINE_Y, ARROW_ON,
               INK_PRIMARY);
}
