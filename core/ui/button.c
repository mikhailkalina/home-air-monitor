// SPDX-License-Identifier: Apache-2.0

#include "ui/button.h"

#include "ui/gfx.h"
#include "ui/ink.h"

#define RADIUS 10
#define LINE_PX 2

button_inks_t button_draw(framebuffer_t *fb, const rect_t *place, bool chosen)
{
    const button_inks_t inks = {.ink = ink_in(fb, chosen ? INK_BACKGROUND : INK_PRIMARY),
                                .paper = ink_in(fb, chosen ? INK_PRIMARY : INK_BACKGROUND)};
    gfx_round_box(fb, place, RADIUS, LINE_PX, ink_in(fb, chosen ? INK_PRIMARY : INK_SECONDARY),
                  inks.paper);
    return inks;
}

void button_draw_corner(framebuffer_t *fb, const icon_t *icon, uint8_t gray)
{
    const rect_t place = {BUTTON_CORNER_X, BUTTON_BAR_Y, BUTTON_CORNER_W, BUTTON_BAR_H};
    (void)button_draw(fb, &place, false);
    icon_draw(fb, place.x + (BUTTON_CORNER_W - icon->width) / 2, place.y + BUTTON_BAR_H / 2, icon,
              gray);
}

bool button_on_corner(uint16_t x, uint16_t y)
{
    return x < BUTTON_CORNER_REACH_W && y < BUTTON_BAR_REACH_H;
}
