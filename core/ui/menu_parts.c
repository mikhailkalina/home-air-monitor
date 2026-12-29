// SPDX-License-Identifier: Apache-2.0

#include "ui/menu_parts.h"

#include "ui/bar_signs.h"
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/ink.h"

#define ANGLE_X 32
#define ANGLE_Y 20
#define TITLE_REACH 20  // CHOICE: a finger is wider than a word's end
#define ICON_SIDE 35    // the widest of the lines' pictures: the others are about its middle
#define RULE_PX 3
#define BUTTON_FRAME_PX 2

static void draw_icon(framebuffer_t *fb, int32_t x, int32_t y, const icon_t *icon)
{
    gfx_blit_glyph1bpp(fb, x, y, icon->bits, icon->width, icon->height, ink_in(fb, INK_PRIMARY));
}

bool menu_leads_back(const char *title, uint16_t x, uint16_t y)
{
    const int32_t end = MENU_TITLE_X + gfx_measure_text_ink(&font_roboto_text_40, title);
    return y < MENU_HEADER_H && x < end + TITLE_REACH;
}

int32_t menu_line_at(uint16_t y)
{
    return (y < MENU_FIRST_LINE_Y) ? MENU_NO_LINE : (y - MENU_FIRST_LINE_Y) / MENU_LINE_H;
}

int32_t menu_line_y(int32_t index)
{
    return MENU_FIRST_LINE_Y + index * MENU_LINE_H;
}

void menu_draw_page(framebuffer_t *fb, const char *title, const vm_signs_t *signs)
{
    framebuffer_clear(fb, ink_in(fb, INK_BACKGROUND));
    draw_icon(fb, ANGLE_X, ANGLE_Y, &home_icons.back);
    (void)gfx_draw_text(fb, MENU_TITLE_X, MENU_TITLE_BASELINE, &font_roboto_text_40, title,
                        ink_in(fb, INK_PRIMARY));
    bar_signs_draw(fb, signs);
    gfx_fill_rect(fb, MENU_MARGIN, MENU_HEADER_H - RULE_PX, (int32_t)fb->width - 2 * MENU_MARGIN,
                  RULE_PX, ink_in(fb, INK_SECONDARY));
}

void menu_draw_line(framebuffer_t *fb, int32_t index, const icon_t *icon, const char *name)
{
    const int32_t y = menu_line_y(index);
    if (index > 0) {
        gfx_hline(fb, MENU_MARGIN, y - 1, (int32_t)fb->width - 2 * MENU_MARGIN,
                  ink_in(fb, INK_SECONDARY));
    }
    draw_icon(fb, MENU_MARGIN + (ICON_SIDE - icon->width) / 2, y + (MENU_LINE_H - icon->height) / 2,
              icon);
    (void)gfx_draw_text(fb, MENU_NAME_X, y + MENU_BASELINE, &font_roboto_text_32, name,
                        ink_in(fb, INK_PRIMARY));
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
    (void)gfx_draw_text(fb, middle - gfx_measure_text_ink(font, text) / 2, line_y + MENU_BASELINE,
                        font, text, ink);
}

void menu_draw_angle_on(framebuffer_t *fb, int32_t line_y)
{
    const icon_t *on = &home_icons.on;
    draw_icon(fb, (int32_t)fb->width - MENU_MARGIN - on->width,
              line_y + (MENU_LINE_H - on->height) / 2, on);
}
