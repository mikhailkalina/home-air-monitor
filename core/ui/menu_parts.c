// SPDX-License-Identifier: Apache-2.0

#include "ui/menu_parts.h"

#include <stddef.h>

#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/home_icons.h"
#include "ui/ink.h"

// In the button that leads back, from its left end: its angle and its word, and as much after that
// as before the angle.
#define BACK_PAD 20
#define BACK_WORD_X 52    // where its ink begins
#define BACK_REACH_X 110  // CHOICE, the owner's: 10 px before it, and 15 after
#define BACK_REACH_PAST 15
#define BACK_BASELINE 47
#define ICON_SIDE 35  // the widest of the lines' pictures: the others are about its middle
#define RULE_PX 3
#define TITLE_GAP 24  // at the least, from the way back to the title
// A button that leads on is a little larger than the others in their lines, for it stands alone;
// what is written on it and the angle at its end keep the same from its ends.
#define WAY_ON_NAME_GAP 10  // at the least, from a name to the button beside it
#define WAY_ON_Y 8
#define WAY_ON_H 61
#define WAY_ON_PAD 16
#define WAY_ON_BASELINE 49

menu_header_t menu_header_of(const language_t *language, word_t page)
{
    return (menu_header_t){.back = (page == WORD_MENU) ? NULL : language->words[WORD_MENU],
                           .title = language->words[page]};
}

// As wide as what it says.
static rect_t back_button(const char *back)
{
    const gfx_ink_t word = gfx_text_ink(&font_roboto_text_32, back);
    return (rect_t){MENU_BACK_X, BUTTON_BAR_Y, (uint16_t)(BACK_WORD_X + word.width + BACK_PAD),
                    BUTTON_BAR_H};
}

static bool leads_back(const char *back, uint16_t x, uint16_t y)
{
    const rect_t button = back_button(back);
    return y < BUTTON_BAR_REACH_H && x >= BACK_REACH_X && x < button.x + button.w + BACK_REACH_PAST;
}

menu_answer_t menu_header_answer(const menu_header_t *header, uint16_t x, uint16_t y)
{
    if (button_on_corner(x, y)) {
        return (menu_answer_t){.action = MENU_HOME};
    }
    const bool back = header->back != NULL && leads_back(header->back, x, y);
    return (menu_answer_t){.action = back ? MENU_BACK : MENU_NOTHING};
}

int32_t menu_line_at(uint16_t y)
{
    return (y < MENU_FIRST_LINE_Y) ? MENU_NO_LINE : (y - MENU_FIRST_LINE_Y) / MENU_LINE_H;
}

int32_t menu_line_y(int32_t index)
{
    return MENU_FIRST_LINE_Y + index * MENU_LINE_H;
}

// `text` with its ink from `x` on.
static void draw_text(framebuffer_t *fb, int32_t x, int32_t baseline, const font_t *font,
                      const char *text)
{
    (void)gfx_draw_text(fb, x - gfx_text_ink(font, text).left, baseline, font, text,
                        ink_in(fb, INK_PRIMARY));
}

// Returns where it ends.
static int32_t draw_back(framebuffer_t *fb, const char *back)
{
    const rect_t button = back_button(back);
    (void)button_draw(fb, &button, false);
    icon_draw(fb, button.x + BACK_PAD, button.y + button.h / 2, &home_icons.back, INK_PRIMARY);
    draw_text(fb, button.x + BACK_WORD_X, BACK_BASELINE, &font_roboto_text_32, back);
    return button.x + button.w;
}

void menu_draw_page(framebuffer_t *fb, const menu_header_t *header)
{
    framebuffer_clear(fb, ink_in(fb, INK_BACKGROUND));
    button_draw_corner(fb, &home_icons.house, INK_SECONDARY);
    const int32_t free_from =
        (header->back != NULL) ? draw_back(fb, header->back) + TITLE_GAP : MENU_BACK_X;
    const font_t *font = (header->title_font != NULL) ? header->title_font : &font_roboto_text_40;
    const int32_t title_w = gfx_text_ink(font, header->title).width;
    const int32_t middle_x = ((int32_t)fb->width - title_w) / 2;
    draw_text(fb, (middle_x < free_from) ? free_from : middle_x, MENU_TITLE_BASELINE, font,
              header->title);
    gfx_fill_rect(fb, MENU_MARGIN, MENU_HEADER_H - RULE_PX, (int32_t)fb->width - 2 * MENU_MARGIN,
                  RULE_PX, ink_in(fb, INK_SECONDARY));
}

void menu_draw_line(framebuffer_t *fb, int32_t index, const icon_t *icon, const char *name)
{
    const int32_t y = menu_line_y(index);
    icon_draw(fb, MENU_MARGIN + (ICON_SIDE - icon->width) / 2, y + MENU_LINE_H / 2, icon,
              INK_PRIMARY);
    (void)gfx_draw_text(fb, MENU_NAME_X, y + MENU_BASELINE, &font_roboto_text_32, name,
                        ink_in(fb, INK_PRIMARY));
}

button_inks_t menu_draw_button(framebuffer_t *fb, int32_t x, int32_t line_y, int32_t w, bool chosen)
{
    const rect_t place = {(uint16_t)x, (uint16_t)(line_y + MENU_BUTTON_Y), (uint16_t)w,
                          MENU_BUTTON_H};
    return button_draw(fb, &place, chosen);
}

void menu_draw_button_text(framebuffer_t *fb, int32_t middle, int32_t line_y, const char *text,
                           uint8_t ink)
{
    const font_t *font = &font_roboto_text_32;
    const gfx_ink_t inked = gfx_text_ink(font, text);
    (void)gfx_draw_text(fb, middle - inked.left - inked.width / 2, line_y + MENU_BASELINE, font,
                        text, ink);
}

static int32_t option_x(uint8_t option)
{
    return MENU_VALUE_X + option * (MENU_OPTION_W + MENU_OPTION_GAP);
}

menu_answer_t menu_option_at(look_item_t item, uint16_t x)
{
    const int32_t reach = MENU_OPTION_GAP / 2;
    for (uint8_t i = 0u; i < look_option_count(item); ++i) {
        const int32_t left = option_x(i);
        if (x >= left - reach && x < left + MENU_OPTION_W + reach) {
            return (menu_answer_t){.action = MENU_CHOICE, .item = item, .option = i};
        }
    }
    return (menu_answer_t){.action = MENU_NOTHING};
}

int32_t menu_draw_option(framebuffer_t *fb, int32_t line_y, uint8_t option, bool chosen,
                         button_inks_t *inks)
{
    const int32_t x = option_x(option);
    *inks = menu_draw_button(fb, x, line_y, MENU_OPTION_W, chosen);
    return x;
}

// The button from `x` to the margin, with the angle that leads on.
static void draw_way_on(framebuffer_t *fb, int32_t x, int32_t line_y)
{
    const int32_t end = (int32_t)fb->width - MENU_MARGIN;
    const rect_t place = {(uint16_t)x, (uint16_t)(line_y + WAY_ON_Y), (uint16_t)(end - x),
                          WAY_ON_H};
    const icon_t *on = &home_icons.on;
    (void)button_draw(fb, &place, false);
    icon_draw(fb, end - WAY_ON_PAD - on->width, place.y + WAY_ON_H / 2, on, INK_PRIMARY);
}

static void draw_value(framebuffer_t *fb, int32_t x, int32_t line_y, const char *value)
{
    const font_t *font = &font_roboto_value_30;
    char fits[LANGUAGE_TEXT_MAX];
    gfx_fit_text(fits, sizeof(fits), font, value, MENU_WAY_ON_VALUE_END - x);
    (void)gfx_draw_text(fb, x, line_y + WAY_ON_BASELINE, font, fits, ink_in(fb, INK_PRIMARY));
}

void menu_draw_lines(framebuffer_t *fb, const menu_line_t *lines, int32_t count, int32_t x)
{
    for (int32_t i = 0; i < count; ++i) {
        const int32_t name_w = gfx_measure_text_ink(&font_roboto_text_32, lines[i].name);
        const int32_t next = MENU_NAME_X + name_w + WAY_ON_NAME_GAP;
        x = (next > x) ? next : x;
    }
    for (int32_t i = 0; i < count; ++i) {
        const int32_t line_y = menu_line_y(i);
        menu_draw_line(fb, i, lines[i].icon, lines[i].name);
        if (lines[i].leads_on) {
            draw_way_on(fb, x, line_y);
        }
        draw_value(fb, x + WAY_ON_PAD, line_y, lines[i].value);
    }
}
