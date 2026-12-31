// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_languages.h"

#include <stdbool.h>

#include "ui/button.h"
#include "ui/fonts/font_roboto.h"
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

// A button in each row, and between two of them a gap of which either has the nearer half.
#define ROW_H 77
#define BUTTON_W 456
#define BUTTON_H 59
#define COLUMN_GAP 8
#define COLUMN_STEP (BUTTON_W + COLUMN_GAP)
#define NAME_BASELINE 41  // from a button's top

static rect_t button_at(int32_t column, int32_t row)
{
    return (rect_t){.x = (uint16_t)(MENU_MARGIN + column * COLUMN_STEP),
                    .y = (uint16_t)(MENU_HEADER_H + row * ROW_H + (ROW_H - BUTTON_H) / 2),
                    .w = BUTTON_W,
                    .h = BUTTON_H};
}

rect_t screen_languages_place(language_id_t language)
{
    for (int32_t i = 0; i < LANGUAGE_COUNT; ++i) {
        if (k_page[i / SCREEN_LANGUAGES_ROWS][i % SCREEN_LANGUAGES_ROWS] == language) {
            return button_at(i / SCREEN_LANGUAGES_ROWS, i % SCREEN_LANGUAGES_ROWS);
        }
    }
    return (rect_t){0};
}

menu_answer_t screen_languages_answer(const look_t *look, uint16_t x, uint16_t y)
{
    if (menu_on_header(y)) {
        const menu_header_t header = menu_header_of(language_of(look), WORD_LANGUAGE);
        return menu_header_answer(&header, x, y);
    }
    const int32_t row = (y - MENU_HEADER_H) / ROW_H;
    const int32_t from_left = x - MENU_MARGIN + COLUMN_GAP / 2;
    if (row >= SCREEN_LANGUAGES_ROWS || from_left < 0 ||
        from_left >= SCREEN_LANGUAGES_COLUMNS * COLUMN_STEP) {
        return (menu_answer_t){.action = MENU_NOTHING};
    }
    const language_id_t language = k_page[from_left / COLUMN_STEP][row];
    return (menu_answer_t){.action = MENU_CHOICE,
                           .choices = {.of = {{LOOK_LANGUAGE, (uint8_t)language}}, .count = 1u}};
}

void screen_languages_render(framebuffer_t *fb, const look_t *look)
{
    const menu_header_t header = menu_header_of(language_of(look), WORD_LANGUAGE);
    menu_draw_page(fb, &header);
    for (int32_t i = 0; i < LANGUAGE_COUNT; ++i) {
        const bool chosen = look->chosen[LOOK_LANGUAGE] == (uint8_t)i;
        const rect_t place = screen_languages_place((language_id_t)i);
        const button_inks_t inks =
            button_draw(fb, &place, chosen ? BUTTON_CHOSEN : BUTTON_AVAILABLE);
        (void)menu_write(fb, MENU_ABOUT_X, place.x + place.w / 2, place.y + NAME_BASELINE,
                         &font_roboto_text_32, languages[i].name, inks.ink);
    }
}
