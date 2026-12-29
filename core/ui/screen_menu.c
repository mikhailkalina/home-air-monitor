// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_menu.h"

#include <stdbool.h>
#include <stddef.h>

#include "ui/button.h"
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/home_icons.h"
#include "ui/icon.h"
#include "ui/ink.h"
#include "ui/language.h"

#define NAME_GAP 10  // at the least, from a name to the button beside it
// A button in its line, a little larger than the pages' (ui/menu_parts.h), for it stands alone;
// what is written on it and the angle at its end keep the same from its ends.
#define BUTTON_Y 8
#define BUTTON_H 61
#define BUTTON_PAD 16
#define VALUE_BASELINE 49

typedef struct {
    const icon_t *icon;
    word_t name;
    menu_action_t opens;  // MENU_NOTHING: it only says something
} line_t;

static const line_t k_lines[SCREEN_MENU_LINE_COUNT] = {
    [SCREEN_MENU_LOOK] = {&home_icons.screen, WORD_SCREEN, MENU_LOOK},
    [SCREEN_MENU_LANGUAGES] = {&home_icons.language, WORD_LANGUAGE, MENU_LANGUAGES},
    [SCREEN_MENU_DIAGNOSTICS] = {&home_icons.diagnostics, WORD_DIAGNOSTICS, MENU_DIAGNOSTICS},
    [SCREEN_MENU_FIRMWARE] = {&home_icons.firmware, WORD_FIRMWARE, MENU_NOTHING},
};
_Static_assert(SCREEN_MENU_FIRMWARE == SCREEN_MENU_LINE_COUNT - 1,
               "the firmware's line is the menu's last one (ADR 0058)");

menu_answer_t screen_menu_answer(const look_t *look, uint16_t x, uint16_t y)
{
    const int32_t line = menu_line_at(y);
    if (line == MENU_NO_LINE) {
        return menu_header_answer(language_of(look), WORD_MENU, x, y);
    }
    const bool on_button = line < SCREEN_MENU_LINE_COUNT && x >= SCREEN_MENU_BUTTON_X;
    return (menu_answer_t){.action = on_button ? k_lines[line].opens : MENU_NOTHING};
}

// What stands beside the name of `line`.
static const char *value_of(screen_menu_line_t line, const language_t *language,
                            const char *version)
{
    switch (line) {
        case SCREEN_MENU_LOOK:
            return language->words[WORD_SCREEN_HOLDS];
        case SCREEN_MENU_LANGUAGES:  // as its own speakers call it
            return language->name;
        case SCREEN_MENU_DIAGNOSTICS:
            return language->words[WORD_DIAGNOSTICS_HOLDS];
        case SCREEN_MENU_FIRMWARE:
            return (version != NULL) ? version : "";
        case SCREEN_MENU_LINE_COUNT:
        default:
            return "";
    }
}

// Where all of the buttons begin: further right in a language with a name that would touch them.
static int32_t buttons_x(const language_t *language)
{
    int32_t x = SCREEN_MENU_BUTTON_X;
    for (int32_t i = 0; i < SCREEN_MENU_LINE_COUNT; ++i) {
        const char *name = language->words[k_lines[i].name];
        const int32_t next =
            MENU_NAME_X + gfx_measure_text_ink(&font_roboto_text_32, name) + NAME_GAP;
        x = (next > x) ? next : x;
    }
    return x;
}

// The button from `x` to the margin, with the angle that leads on.
static void draw_way_on(framebuffer_t *fb, int32_t x, int32_t line_y)
{
    const int32_t end = (int32_t)fb->width - MENU_MARGIN;
    const rect_t place = {(uint16_t)x, (uint16_t)(line_y + BUTTON_Y), (uint16_t)(end - x),
                          BUTTON_H};
    const icon_t *on = &home_icons.on;
    (void)button_draw(fb, &place, false);
    icon_draw(fb, end - BUTTON_PAD - on->width, place.y + BUTTON_H / 2, on, INK_PRIMARY);
}

static void draw_value(framebuffer_t *fb, int32_t x, int32_t line_y, const char *value)
{
    const font_t *font = &font_roboto_value_30;
    char fits[LANGUAGE_TEXT_MAX];
    gfx_fit_text(fits, sizeof(fits), font, value, SCREEN_MENU_VALUE_END - x);
    (void)gfx_draw_text(fb, x, line_y + VALUE_BASELINE, font, fits, ink_in(fb, INK_PRIMARY));
}

void screen_menu_render(framebuffer_t *fb, const look_t *look, const char *version)
{
    const language_t *language = language_of(look);
    const int32_t x = buttons_x(language);
    menu_draw_page(fb, language, WORD_MENU);
    for (int32_t i = 0; i < SCREEN_MENU_LINE_COUNT; ++i) {
        const int32_t line_y = menu_line_y(i);
        menu_draw_line(fb, i, k_lines[i].icon, language->words[k_lines[i].name]);
        if (k_lines[i].opens != MENU_NOTHING) {
            draw_way_on(fb, x, line_y);
        }
        draw_value(fb, x + BUTTON_PAD, line_y, value_of((screen_menu_line_t)i, language, version));
    }
}
