// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_menu.h"

#include <stdbool.h>
#include <stddef.h>

#include "ui/home_icons.h"
#include "ui/icon.h"
#include "ui/language.h"

typedef struct {
    const icon_t *icon;
    word_t name;
    menu_action_t opens;  // MENU_NOTHING: it only says something
} line_t;

static const line_t k_lines[SCREEN_MENU_LINE_COUNT] = {
    [SCREEN_MENU_LOOK] = {&home_icons.screen, WORD_SCREEN, MENU_LOOK},
    [SCREEN_MENU_SENSORS] = {&home_icons.sensors, WORD_SENSORS, MENU_SENSORS},
    [SCREEN_MENU_LANGUAGES] = {&home_icons.language, WORD_LANGUAGE, MENU_LANGUAGES},
    [SCREEN_MENU_CARD] = {&home_icons.card_line, WORD_CARD, MENU_CARD},
    [SCREEN_MENU_NETWORK] = {&home_icons.network, WORD_NETWORK, MENU_NETWORK},
    [SCREEN_MENU_DIAGNOSTICS] = {&home_icons.diagnostics, WORD_DIAGNOSTICS, MENU_DIAGNOSTICS},
    [SCREEN_MENU_FIRMWARE] = {&home_icons.firmware, WORD_FIRMWARE, MENU_NOTHING},
};
_Static_assert(SCREEN_MENU_FIRMWARE == SCREEN_MENU_LINE_COUNT - 1,
               "the firmware's line is the menu's last one (ADR 0058)");

menu_answer_t screen_menu_answer(const look_t *look, uint16_t x, uint16_t y)
{
    const int32_t line = menu_low_line_at(y, SCREEN_MENU_LINE_H);
    if (line == MENU_NO_LINE) {
        const menu_header_t header = menu_header_of(language_of(look), WORD_MENU);
        return menu_header_answer(&header, x, y);
    }
    const bool on_button = line < SCREEN_MENU_LINE_COUNT && x >= MENU_WAY_ON_X;
    return (menu_answer_t){.action = on_button ? k_lines[line].opens : MENU_NOTHING};
}

// What stands beside the name of `line`.
static const char *value_of(screen_menu_line_t line, const language_t *language, const char *card,
                            const char *network, const char *version)
{
    switch (line) {
        case SCREEN_MENU_LOOK:
            return language->words[WORD_SCREEN_HOLDS];
        case SCREEN_MENU_SENSORS:
            return language->words[WORD_SENSORS_HOLD];
        case SCREEN_MENU_LANGUAGES:  // as its own speakers call it
            return language->name;
        case SCREEN_MENU_CARD:
            return card;
        case SCREEN_MENU_NETWORK:
            return network;
        case SCREEN_MENU_DIAGNOSTICS:
            return language->words[WORD_DIAGNOSTICS_HOLDS];
        case SCREEN_MENU_FIRMWARE:
            return (version != NULL) ? version : "";
        case SCREEN_MENU_LINE_COUNT:
        default:
            return "";
    }
}

void screen_menu_render(framebuffer_t *fb, const look_t *look, const char *card,
                        const char *network, const char *version)
{
    const language_t *language = language_of(look);
    const menu_header_t header = menu_header_of(language, WORD_MENU);
    menu_line_t lines[SCREEN_MENU_LINE_COUNT];
    for (int32_t i = 0; i < SCREEN_MENU_LINE_COUNT; ++i) {
        lines[i] = (menu_line_t){
            .icon = k_lines[i].icon,
            .name = language->words[k_lines[i].name],
            .value = value_of((screen_menu_line_t)i, language, card, network, version),
            .leads_on = k_lines[i].opens != MENU_NOTHING};
    }
    menu_draw_page(fb, &header);
    menu_draw_lines(fb, lines, SCREEN_MENU_LINE_COUNT, SCREEN_MENU_LINE_H, MENU_WAY_ON_X);
}
