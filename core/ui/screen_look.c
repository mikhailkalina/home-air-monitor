// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_look.h"

#include <stdbool.h>

#include "ui/fonts/font_roboto.h"
#include "ui/home_layout.h"
#include "ui/home_picture.h"
#include "ui/ink.h"
#include "ui/language.h"

// The pictures' buttons, and in the middle of each its picture.
#define FIRST_X 92
#define FIRST_Y 128
#define STEP_X 432
#define STEP_Y 134
#define BUTTON_W 416
#define BUTTON_H 123
#define PICTURE_X ((BUTTON_W - HOME_PICTURE_W) / 2)
#define PICTURE_Y ((BUTTON_H - HOME_PICTURE_H) / 2)
// What stands over a column, about its middle, and beside a row, about the middle of its room.
#define NAME_BASELINE 111
#define LETTER_X 52
#define LETTER_DOWN 75

rect_t screen_look_place(layout_id_t layout, style_id_t style)
{
    return (rect_t){.x = (uint16_t)(FIRST_X + (int32_t)layout * STEP_X),
                    .y = (uint16_t)(FIRST_Y + (int32_t)style * STEP_Y),
                    .w = BUTTON_W,
                    .h = BUTTON_H};
}

static menu_answer_t choose(layout_id_t layout, style_id_t style)
{
    return (menu_answer_t){
        .action = MENU_CHOICE,
        .choices = {.of = {{LOOK_LAYOUT, (uint8_t)layout}, {LOOK_STYLE, (uint8_t)style}},
                    .count = 2u}};
}

menu_answer_t screen_look_answer(const look_t *look, uint16_t x, uint16_t y)
{
    if (menu_on_header(y)) {
        const menu_header_t header = menu_header_of(language_of(look), WORD_SCREEN);
        return menu_header_answer(&header, x, y);
    }
    for (int32_t layout = 0; layout < LAYOUT_COUNT; ++layout) {
        for (int32_t style = 0; style < STYLE_COUNT; ++style) {
            const rect_t place = screen_look_place((layout_id_t)layout, (style_id_t)style);
            if (button_reached(&place, x, y)) {
                return choose((layout_id_t)layout, (style_id_t)style);
            }
        }
    }
    return (menu_answer_t){.action = MENU_NOTHING};
}

// --- drawing -------------------------------------------------------------------------

static void draw_option(framebuffer_t *fb, const look_t *look, layout_id_t layout, style_id_t style)
{
    const rect_t place = screen_look_place(layout, style);
    const bool chosen =
        look->chosen[LOOK_LAYOUT] == (uint8_t)layout && look->chosen[LOOK_STYLE] == (uint8_t)style;
    const button_inks_t inks = button_draw(fb, &place, chosen ? BUTTON_CHOSEN : BUTTON_AVAILABLE);
    home_picture_draw(fb, place.x + PICTURE_X, place.y + PICTURE_Y, &home_layouts[style][layout],
                      inks.ink, inks.paper);
}

void screen_look_render(framebuffer_t *fb, const look_t *look)
{
    static const word_t k_layouts[LAYOUT_COUNT] = {
        [LAYOUT_AIR] = WORD_AIR, [LAYOUT_CLIMATE] = WORD_CLIMATE};
    // Letters in every language: the styles have no names.
    static const char *const k_styles[STYLE_COUNT] = {
        [STYLE_CARDS] = "A", [STYLE_LINES] = "B", [STYLE_LIST] = "C"};
    const language_t *language = language_of(look);
    const menu_header_t header = menu_header_of(language, WORD_SCREEN);
    menu_draw_page(fb, &header);
    for (int32_t style = 0; style < STYLE_COUNT; ++style) {
        (void)menu_write(fb, MENU_ABOUT_X, LETTER_X, FIRST_Y + style * STEP_Y + LETTER_DOWN,
                         &font_roboto_text_40, k_styles[style], INK_PRIMARY);
        for (int32_t layout = 0; layout < LAYOUT_COUNT; ++layout) {
            draw_option(fb, look, (layout_id_t)layout, (style_id_t)style);
        }
    }
    for (int32_t layout = 0; layout < LAYOUT_COUNT; ++layout) {
        (void)menu_write(fb, MENU_ABOUT_X, FIRST_X + layout * STEP_X + BUTTON_W / 2, NAME_BASELINE,
                         &font_roboto_text_32, language->words[k_layouts[layout]], INK_PRIMARY);
    }
}
