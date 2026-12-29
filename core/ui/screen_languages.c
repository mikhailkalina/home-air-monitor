// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_languages.h"

#include "ui/bar_signs.h"
#include "ui/language.h"

// English first, which a new device speaks, and the others by the alphabet of their own names,
// Latin before Cyrillic: where a reader of one looks for it, and none above another by
// anybody's judgement. Down the first column, then down the second.
static const language_id_t k_page[SCREEN_LANGUAGES_COLUMNS][SCREEN_LANGUAGES_ROWS] = {
    {LANGUAGE_ENGLISH, LANGUAGE_GERMAN, LANGUAGE_SPANISH, LANGUAGE_FRENCH, LANGUAGE_ITALIAN},
    {LANGUAGE_LITHUANIAN, LANGUAGE_POLISH, LANGUAGE_BELARUSIAN, LANGUAGE_RUSSIAN,
     LANGUAGE_UKRAINIAN},
};
_Static_assert(SCREEN_LANGUAGES_COLUMNS *SCREEN_LANGUAGES_ROWS == LANGUAGE_COUNT,
               "a place for each language");

#define COLUMN_STEP (SCREEN_LANGUAGES_BUTTON_W + SCREEN_LANGUAGES_BUTTON_GAP)

menu_answer_t screen_languages_answer(uint16_t x, uint16_t y)
{
    if (menu_on_header(y)) {
        return (menu_answer_t){.action = MENU_BACK};
    }
    const int32_t row = (y - MENU_FIRST_LINE_Y) / MENU_LINE_H;
    const int32_t from_left = x - MENU_MARGIN + SCREEN_LANGUAGES_BUTTON_GAP / 2;
    if (row >= SCREEN_LANGUAGES_ROWS || from_left < 0 ||
        from_left >= SCREEN_LANGUAGES_COLUMNS * COLUMN_STEP) {
        return (menu_answer_t){.action = MENU_NOTHING};
    }
    return (menu_answer_t){.action = MENU_CHOICE,
                           .item = LOOK_LANGUAGE,
                           .option = (uint8_t)k_page[from_left / COLUMN_STEP][row]};
}

void screen_languages_render(framebuffer_t *fb, const look_t *look, const vm_signs_t *signs)
{
    menu_draw_page(fb, language_of(look)->words[WORD_LANGUAGE]);
    bar_signs_draw(fb, signs);
    for (int32_t column = 0; column < SCREEN_LANGUAGES_COLUMNS; ++column) {
        for (int32_t row = 0; row < SCREEN_LANGUAGES_ROWS; ++row) {
            const language_id_t language = k_page[column][row];
            const int32_t x = MENU_MARGIN + column * COLUMN_STEP;
            const int32_t line_y = MENU_FIRST_LINE_Y + row * MENU_LINE_H;
            const menu_inks_t inks =
                menu_draw_button(fb, x, line_y, SCREEN_LANGUAGES_BUTTON_W,
                                 look->chosen[LOOK_LANGUAGE] == (uint8_t)language);
            menu_draw_button_text(fb, x + SCREEN_LANGUAGES_BUTTON_W / 2, line_y,
                                  languages[language].name, inks.ink);
        }
    }
}
