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

int32_t menu_low_line_at(uint16_t y, int32_t line_h)
{
    return (y < MENU_FIRST_LINE_Y) ? MENU_NO_LINE : (y - MENU_FIRST_LINE_Y) / line_h;
}

int32_t menu_line_at(uint16_t y)
{
    return menu_low_line_at(y, MENU_LINE_H);
}

int32_t menu_line_y(int32_t index)
{
    return MENU_FIRST_LINE_Y + index * MENU_LINE_H;
}

int32_t menu_write(framebuffer_t *fb, menu_hold_t hold, int32_t x, int32_t baseline,
                   const font_t *font, const char *text, uint8_t gray)
{
    const gfx_ink_t ink = gfx_text_ink(font, text);
    const int32_t before = (hold == MENU_FROM_X)    ? 0
                           : (hold == MENU_UP_TO_X) ? ink.width
                                                    : ink.width / 2;
    (void)gfx_draw_text(fb, x - before - ink.left, baseline, font, text, ink_in(fb, gray));
    return x - before + ink.width;
}

// Returns where it ends.
static int32_t draw_back(framebuffer_t *fb, const char *back)
{
    const rect_t button = back_button(back);
    (void)button_draw(fb, &button, false);
    icon_draw(fb, button.x + BACK_PAD, button.y + button.h / 2, &home_icons.back, INK_PRIMARY);
    (void)menu_write(fb, MENU_FROM_X, button.x + BACK_WORD_X, BACK_BASELINE, &font_roboto_text_32,
                     back, INK_PRIMARY);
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
    (void)menu_write(fb, MENU_FROM_X, (middle_x < free_from) ? free_from : middle_x,
                     MENU_TITLE_BASELINE, font, header->title, INK_PRIMARY);
    gfx_fill_rect(fb, MENU_MARGIN, MENU_HEADER_H - RULE_PX, (int32_t)fb->width - 2 * MENU_MARGIN,
                  RULE_PX, ink_in(fb, INK_SECONDARY));
}

// How much nearer to the top of a line `line_h` high what is in it stands.
static int32_t raised_by(int32_t line_h)
{
    return (MENU_LINE_H - line_h) / 2;
}

static void draw_name(framebuffer_t *fb, int32_t line_y, int32_t line_h, const icon_t *icon,
                      const char *name)
{
    icon_draw(fb, MENU_MARGIN + (ICON_SIDE - icon->width) / 2, line_y + line_h / 2, icon,
              INK_PRIMARY);
    (void)gfx_draw_text(fb, MENU_NAME_X, line_y + MENU_BASELINE - raised_by(line_h),
                        &font_roboto_text_32, name, ink_in(fb, INK_PRIMARY));
}

void menu_draw_line(framebuffer_t *fb, int32_t index, const icon_t *icon, const char *name)
{
    draw_name(fb, menu_line_y(index), MENU_LINE_H, icon, name);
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

// The button from `x` to the margin, with the angle that leads on. Of what a low line lacks it
// takes more than half: the white between two of them would be lost first.
static void draw_way_on(framebuffer_t *fb, int32_t x, int32_t line_y, int32_t line_h)
{
    const int32_t end = (int32_t)fb->width - MENU_MARGIN;
    const int32_t above = WAY_ON_Y - raised_by(line_h) / 2;
    const rect_t place = {(uint16_t)x, (uint16_t)(line_y + above), (uint16_t)(end - x),
                          (uint16_t)(line_h - 2 * above)};
    const icon_t *on = &home_icons.on;
    (void)button_draw(fb, &place, false);
    icon_draw(fb, end - WAY_ON_PAD - on->width, place.y + place.h / 2, on, INK_PRIMARY);
}

static void draw_value(framebuffer_t *fb, int32_t x, int32_t line_y, int32_t line_h,
                       const char *value)
{
    const font_t *font = &font_roboto_value_30;
    char fits[LANGUAGE_TEXT_MAX];
    gfx_fit_text(fits, sizeof(fits), font, value, MENU_WAY_ON_VALUE_END - x);
    (void)gfx_draw_text(fb, x, line_y + WAY_ON_BASELINE - raised_by(line_h), font, fits,
                        ink_in(fb, INK_PRIMARY));
}

void menu_draw_lines(framebuffer_t *fb, const menu_line_t *lines, int32_t count, int32_t line_h,
                     int32_t x)
{
    for (int32_t i = 0; i < count; ++i) {
        const int32_t name_w = gfx_measure_text_ink(&font_roboto_text_32, lines[i].name);
        const int32_t next = MENU_NAME_X + name_w + WAY_ON_NAME_GAP;
        x = (next > x) ? next : x;
    }
    for (int32_t i = 0; i < count; ++i) {
        const int32_t line_y = MENU_FIRST_LINE_Y + i * line_h;
        draw_name(fb, line_y, line_h, lines[i].icon, lines[i].name);
        if (lines[i].leads_on) {
            draw_way_on(fb, x, line_y, line_h);
        }
        draw_value(fb, x + WAY_ON_PAD, line_y, line_h, lines[i].value);
    }
}

// --- the buttons at a page's foot --------------------------------------------------------

#define FOOT_W (960 - 2 * MENU_MARGIN)
#define FOOT_BASELINE 47  // from its top

// The `index`-th of `count`.
static rect_t foot_button(size_t index, size_t count)
{
    const int32_t w = (FOOT_W - ((int32_t)count - 1) * MENU_FOOT_GAP) / (int32_t)count;
    const int32_t x = MENU_MARGIN + (int32_t)index * (w + MENU_FOOT_GAP);
    return (rect_t){(uint16_t)x, MENU_FOOT_Y, (uint16_t)w, MENU_FOOT_H};
}

menu_answer_t menu_foot_answer(const menu_foot_button_t *buttons, size_t count, uint16_t x,
                               uint16_t y)
{
    for (size_t i = 0u; i < count; ++i) {
        const rect_t b = foot_button(i, count);
        if (x + MENU_FOOT_REACH >= b.x && x < b.x + b.w + MENU_FOOT_REACH &&
            y + MENU_FOOT_REACH >= b.y && y < b.y + b.h + MENU_FOOT_REACH) {
            return buttons[i].asks;
        }
    }
    return (menu_answer_t){.action = MENU_NOTHING};
}

void menu_draw_foot(framebuffer_t *fb, const menu_foot_button_t *buttons, size_t count,
                    const language_t *language)
{
    for (size_t i = 0u; i < count; ++i) {
        const rect_t place = foot_button(i, count);
        (void)button_draw(fb, &place, false);
        (void)menu_write(fb, MENU_ABOUT_X, place.x + place.w / 2, place.y + FOOT_BASELINE,
                         &font_roboto_text_32, language->words[buttons[i].name], INK_PRIMARY);
    }
}
