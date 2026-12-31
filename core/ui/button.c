// SPDX-License-Identifier: Apache-2.0

#include "ui/button.h"

#include "ui/gfx.h"
#include "ui/ink.h"

#define RADIUS 10
#define LINE_PX 2

const rect_t button_corner = {BUTTON_CORNER_X, BUTTON_BAR_Y, BUTTON_CORNER_W, BUTTON_BAR_H};

button_inks_t button_draw(framebuffer_t *fb, const rect_t *place, button_state_t state)
{
    static const struct {
        uint8_t outline;
        button_inks_t inks;
    } k_drawn[] = {
        [BUTTON_AVAILABLE] = {INK_SECONDARY, {INK_PRIMARY, INK_SECONDARY, INK_BACKGROUND}},
        [BUTTON_CHOSEN] = {INK_PRIMARY, {INK_BACKGROUND, INK_BACKGROUND, INK_PRIMARY}},
        [BUTTON_OFF] = {INK_HOME_FAINT, {INK_HOME_FAINT, INK_HOME_FAINT, INK_BACKGROUND}},
    };
    const button_inks_t inks = k_drawn[state].inks;
    gfx_round_box(fb, place, RADIUS, LINE_PX, ink_in(fb, k_drawn[state].outline),
                  ink_in(fb, inks.paper));
    return inks;
}

void button_draw_icon(framebuffer_t *fb, const rect_t *place, const icon_t *icon, uint8_t gray)
{
    icon_draw(fb, place->x + ((int32_t)place->w - icon->width) / 2, place->y + place->h / 2, icon,
              gray);
}

bool button_reached(const rect_t *reach, uint16_t x, uint16_t y)
{
    return x >= reach->x && x < reach->x + reach->w && y >= reach->y && y < reach->y + reach->h;
}

bool button_on_corner(uint16_t x, uint16_t y)
{
    static const rect_t k_reach = {0, 0, BUTTON_CORNER_REACH_W, BUTTON_BAR_REACH_H};
    return button_reached(&k_reach, x, y);
}
