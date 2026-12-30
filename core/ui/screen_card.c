// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_card.h"

#include <stdbool.h>
#include <stddef.h>

#include "ui/bar_signs.h"
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/home_icons.h"
#include "ui/icon.h"
#include "ui/ink.h"
#include "ui/language.h"

#define LEFT_X 32
#define RIGHT_X 928
// What it is about: the bar's sign, 58 px wide, and beside it the words.
#define SIGN_X 21
#define SIGN_MIDDLE 127
#define TITLE_X 95
#define TITLE_BASELINE 141
#define CHECKED_BASELINE 138
// Its room.
#define FREE_BASELINE 211
#define NUMBER_BASELINE 308
#define NUMBER_UNIT_GAP 18
#define USED_BASELINE 242
#define TOTAL_BASELINE 301
#define BAR_RADIUS 10
#define BAR_LINE_PX 3
#define FILL_RADIUS 5
#define PERMILLE 1000
#define ADVICE_BASELINE 420
// What is said where there is none, and that the graphs need no card.
#define INSTEAD_BASELINE 239
#define INSTEAD_ADVICE_BASELINE 304
#define RULE_Y 356
#define RULE_PX 2
#define GRAPHS_MIDDLE 406
#define GRAPHS_X 90
#define GRAPHS_BASELINE 417
// The page that asks.
#define ASKED_SIGN_MIDDLE 153
#define QUESTION_BASELINE 250
#define STOPS_BASELINE 317
#define STAYS_BASELINE 367

// --- its buttons -------------------------------------------------------------------------

static const menu_foot_button_t k_actions[] = {
    [CARD_BUTTON_CHECK] = {WORD_CHECK_AGAIN, {.action = MENU_CARD_ASK, .work = CARD_WORK_MOUNT}},
    [CARD_BUTTON_USE] = {WORD_USE_CARD, {.action = MENU_CARD_ASK, .work = CARD_WORK_MOUNT}},
    [CARD_BUTTON_EJECT] = {WORD_EJECT_CARD, {.action = MENU_CARD_EJECT}},
};

static const menu_foot_button_t k_question[] = {
    {WORD_CANCEL, {.action = MENU_BACK}},
    {WORD_EJECT, {.action = MENU_CARD_ASK, .work = CARD_WORK_EJECT}},
};
#define QUESTION_BUTTONS (sizeof(k_question) / sizeof(k_question[0]))

// --- the page ----------------------------------------------------------------------------

menu_answer_t screen_card_answer(const look_t *look, card_button_t button, uint16_t x, uint16_t y)
{
    if (menu_line_at(y) == MENU_NO_LINE) {
        const menu_header_t header = menu_header_of(language_of(look), WORD_CARD);
        return menu_header_answer(&header, x, y);
    }
    if (button == CARD_BUTTON_NONE) {
        return (menu_answer_t){.action = MENU_NOTHING};
    }
    return menu_foot_answer(&k_actions[button], 1u, x, y);
}

static void draw_room(framebuffer_t *fb, const card_view_t *v, const language_t *language)
{
    (void)menu_write(fb, MENU_FROM_X, LEFT_X, FREE_BASELINE, &font_roboto_value_30,
                     language->words[WORD_FREE], INK_SECONDARY);
    const int32_t end = menu_write(fb, MENU_FROM_X, LEFT_X, NUMBER_BASELINE,
                                   &font_roboto_digits_108, v->free_number, INK_PRIMARY);
    (void)menu_write(fb, MENU_FROM_X, end + NUMBER_UNIT_GAP, NUMBER_BASELINE, &font_roboto_text_48,
                     v->free_unit, INK_PRIMARY);
    (void)menu_write(fb, MENU_UP_TO_X, RIGHT_X, USED_BASELINE, &font_roboto_text_32, v->used,
                     INK_PRIMARY);
    (void)menu_write(fb, MENU_UP_TO_X, RIGHT_X, TOTAL_BASELINE, &font_roboto_text_32, v->total,
                     INK_SECONDARY);

    static const rect_t bar = {SCREEN_CARD_BAR_X, SCREEN_CARD_BAR_Y, SCREEN_CARD_BAR_W,
                               SCREEN_CARD_BAR_H};
    gfx_round_box(fb, &bar, BAR_RADIUS, BAR_LINE_PX, ink_in(fb, INK_PRIMARY),
                  ink_in(fb, INK_BACKGROUND));
    const int32_t whole_w = SCREEN_CARD_BAR_W - 2 * SCREEN_CARD_BAR_PAD;
    gfx_fill_round_rect(fb, bar.x + SCREEN_CARD_BAR_PAD, bar.y + SCREEN_CARD_BAR_PAD,
                        whole_w * v->used_permille / PERMILLE, bar.h - 2 * SCREEN_CARD_BAR_PAD,
                        FILL_RADIUS, ink_in(fb, INK_PRIMARY));
    (void)menu_write(fb, MENU_FROM_X, LEFT_X, ADVICE_BASELINE, &font_roboto_value_30, v->advice,
                     INK_SECONDARY);
}

static void draw_instead(framebuffer_t *fb, const card_view_t *v, const language_t *language)
{
    (void)menu_write(fb, MENU_FROM_X, LEFT_X, INSTEAD_BASELINE, &font_roboto_text_48, v->instead,
                     INK_PRIMARY);
    (void)menu_write(fb, MENU_FROM_X, LEFT_X, INSTEAD_ADVICE_BASELINE, &font_roboto_value_30,
                     v->advice, INK_SECONDARY);
    gfx_fill_rect(fb, LEFT_X, RULE_Y, RIGHT_X - LEFT_X, RULE_PX, ink_in(fb, INK_HOME_FAINT));
    icon_draw(fb, LEFT_X, GRAPHS_MIDDLE, &home_icons.history, INK_PRIMARY);
    (void)menu_write(fb, MENU_FROM_X, GRAPHS_X, GRAPHS_BASELINE, &font_roboto_value_30,
                     language->words[WORD_GRAPHS_IN_MEMORY], INK_SECONDARY);
}

void screen_card_render(framebuffer_t *fb, const look_t *look, const card_view_t *v)
{
    const language_t *language = language_of(look);
    const menu_header_t header = menu_header_of(language, WORD_CARD);
    menu_draw_page(fb, &header);
    bar_signs_draw_card(fb, SIGN_X, SIGN_MIDDLE, v->status);
    (void)menu_write(fb, MENU_FROM_X, TITLE_X, TITLE_BASELINE, &font_roboto_text_40, v->title,
                     INK_PRIMARY);
    (void)menu_write(fb, MENU_UP_TO_X, RIGHT_X, CHECKED_BASELINE, &font_roboto_unit_28, v->checked,
                     INK_SECONDARY);
    if (v->instead == NULL) {
        draw_room(fb, v, language);
    } else {
        draw_instead(fb, v, language);
    }
    if (v->button != CARD_BUTTON_NONE) {
        menu_draw_foot(fb, &k_actions[v->button], 1u, language);
    }
}

// --- the page that asks ------------------------------------------------------------------

static menu_header_t header_of_the_question(const language_t *language)
{
    return (menu_header_t){.back = language->words[WORD_CARD],
                           .title = language->words[WORD_EJECTION]};
}

menu_answer_t screen_card_eject_answer(const look_t *look, uint16_t x, uint16_t y)
{
    if (menu_line_at(y) == MENU_NO_LINE) {
        const menu_header_t header = header_of_the_question(language_of(look));
        return menu_header_answer(&header, x, y);
    }
    return menu_foot_answer(k_question, QUESTION_BUTTONS, x, y);
}

void screen_card_eject_render(framebuffer_t *fb, const look_t *look)
{
    const language_t *language = language_of(look);
    const menu_header_t header = header_of_the_question(language);
    const int32_t middle = (int32_t)fb->width / 2;
    menu_draw_page(fb, &header);
    icon_draw(fb, middle - home_icons.card.width / 2, ASKED_SIGN_MIDDLE, &home_icons.card,
              INK_PRIMARY);
    const struct {
        word_t word;
        int32_t baseline;
        const font_t *font;
        uint8_t gray;
    } lines[] = {
        {WORD_EJECT_QUESTION, QUESTION_BASELINE, &font_roboto_text_48, INK_PRIMARY},
        {WORD_RECORDING_WILL_STOP, STOPS_BASELINE, &font_roboto_text_32, INK_SECONDARY},
        {WORD_GRAPHS_STAY, STAYS_BASELINE, &font_roboto_text_32, INK_SECONDARY},
    };
    for (size_t i = 0u; i < sizeof(lines) / sizeof(lines[0]); ++i) {
        (void)menu_write(fb, MENU_ABOUT_X, middle, lines[i].baseline, lines[i].font,
                         language->words[lines[i].word], lines[i].gray);
    }
    menu_draw_foot(fb, k_question, QUESTION_BUTTONS, language);
}
