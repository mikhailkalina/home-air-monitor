// SPDX-License-Identifier: Apache-2.0

#include "ui/menu_parts.h"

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

// As wide as the menu's name in the language.
static rect_t back_button(const language_t *language)
{
    const gfx_ink_t word = gfx_text_ink(&font_roboto_text_32, language->words[WORD_MENU]);
    return (rect_t){MENU_BACK_X, BUTTON_BAR_Y, (uint16_t)(BACK_WORD_X + word.width + BACK_PAD),
                    BUTTON_BAR_H};
}

static bool leads_back(const language_t *language, uint16_t x, uint16_t y)
{
    const rect_t button = back_button(language);
    return y < BUTTON_BAR_REACH_H && x >= BACK_REACH_X && x < button.x + button.w + BACK_REACH_PAST;
}

menu_answer_t menu_header_answer(const language_t *language, word_t page, uint16_t x, uint16_t y)
{
    if (button_on_corner(x, y)) {
        return (menu_answer_t){.action = MENU_HOME};
    }
    const bool back = page != WORD_MENU && leads_back(language, x, y);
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

static void draw_back(framebuffer_t *fb, const language_t *language)
{
    const rect_t button = back_button(language);
    (void)button_draw(fb, &button, false);
    icon_draw(fb, button.x + BACK_PAD, button.y + button.h / 2, &home_icons.back, INK_PRIMARY);
    draw_text(fb, button.x + BACK_WORD_X, BACK_BASELINE, &font_roboto_text_32,
              language->words[WORD_MENU]);
}

void menu_draw_page(framebuffer_t *fb, const language_t *language, word_t page)
{
    framebuffer_clear(fb, ink_in(fb, INK_BACKGROUND));
    button_draw_corner(fb, &home_icons.house, INK_SECONDARY);
    if (page != WORD_MENU) {
        draw_back(fb, language);
    }
    const char *title = language->words[page];
    const int32_t title_w = gfx_text_ink(&font_roboto_text_40, title).width;
    draw_text(fb, ((int32_t)fb->width - title_w) / 2, MENU_TITLE_BASELINE, &font_roboto_text_40,
              title);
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
