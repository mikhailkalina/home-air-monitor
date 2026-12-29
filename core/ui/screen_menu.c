// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_menu.h"

#include <stddef.h>

#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/home_icons.h"
#include "ui/ink.h"
#include "ui/language.h"

#define NAME_GAP 20  // CHOICE: at the least, from a name to what stands beside it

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
    if (menu_leads_back(language_of(look)->words[WORD_MENU], x, y)) {
        return (menu_answer_t){.action = MENU_BACK};
    }
    const int32_t line = menu_line_at(y);
    if (line == MENU_NO_LINE || line >= SCREEN_MENU_LINE_COUNT || x < SCREEN_MENU_TARGET_X) {
        return (menu_answer_t){.action = MENU_NOTHING};
    }
    return (menu_answer_t){.action = k_lines[line].opens};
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

// Where all of them begin: as the options of the pages do, but further right in a language with a
// name that would touch them.
static int32_t values_x(const language_t *language)
{
    int32_t x = MENU_VALUE_X;
    for (int32_t i = 0; i < SCREEN_MENU_LINE_COUNT; ++i) {
        const char *name = language->words[k_lines[i].name];
        const int32_t next =
            MENU_NAME_X + gfx_measure_text_ink(&font_roboto_text_32, name) + NAME_GAP;
        x = (next > x) ? next : x;
    }
    return x;
}

static void draw_value(framebuffer_t *fb, int32_t x, int32_t line_y, const char *value)
{
    const font_t *font = &font_roboto_text_32;
    char fits[LANGUAGE_TEXT_MAX];
    gfx_fit_text(fits, sizeof(fits), font, value, MENU_VALUE_X + SCREEN_MENU_VALUE_W - x);
    (void)gfx_draw_text(fb, x, line_y + MENU_BASELINE, font, fits, ink_in(fb, INK_PRIMARY));
}

void screen_menu_render(framebuffer_t *fb, const look_t *look, const vm_signs_t *signs,
                        const char *version)
{
    const language_t *language = language_of(look);
    const int32_t x = values_x(language);
    menu_draw_page(fb, language->words[WORD_MENU], signs);
    for (int32_t i = 0; i < SCREEN_MENU_LINE_COUNT; ++i) {
        menu_draw_line(fb, i, k_lines[i].icon, language->words[k_lines[i].name]);
        draw_value(fb, x, menu_line_y(i), value_of((screen_menu_line_t)i, language, version));
        if (k_lines[i].opens != MENU_NOTHING) {
            menu_draw_angle_on(fb, menu_line_y(i));
        }
    }
}
