// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_network.h"

#include <stddef.h>

#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/ink.h"
#include "ui/language.h"
#include "ui/qr_code.h"

#define LEFT_X 32
#define RIGHT_X 928
// What each of the two is, its name, and under that how it goes with it.
#define NAME_X 200
#define WIFI_BASELINE 150
#define BROKER_BASELINE 262
#define STATE_BELOW 42
#define RULE_Y 336
#define RULE_PX 2
#define HINT_BASELINE 384
#define HINT_LINE_H 38
// The steps on a phone, each after its number in a circle.
#define STEP_X 94
#define CIRCLE_SIDE 44
#define CIRCLE_LINE_PX 3
#define CIRCLE_ABOVE 32  // its top, over the line's baseline
#define JOIN_BASELINE 142
#define OWN_NAME_BASELINE 196
#define PASSWORD_BASELINE 238
#define PASSWORD_GAP 12
#define PAGE_BASELINE 314
#define BROWSER_BASELINE 356
#define ADDRESS_BASELINE 408
#define CODE_PX (QR_CODE_MODULES * SCREEN_NETWORK_MODULE_PX)
#define CAMERA_BASELINE (SCREEN_NETWORK_CODE_Y + CODE_PX + 40)
// What is said in their place.
#define SAYS_BASELINE 250
#define MEANS_BASELINE 304

// --- the page ----------------------------------------------------------------------------

static const menu_foot_button_t k_set_up = {WORD_SET_UP_FROM_A_PHONE,
                                            {.action = MENU_NETWORK_SETUP}};

menu_answer_t screen_network_answer(const look_t *look, uint16_t x, uint16_t y)
{
    if (menu_line_at(y) == MENU_NO_LINE) {
        const menu_header_t header = menu_header_of(language_of(look), WORD_NETWORK);
        return menu_header_answer(&header, x, y);
    }
    return menu_foot_answer(&k_set_up, 1u, x, y);
}

static void draw_part(framebuffer_t *fb, int32_t baseline, const char *what,
                      const network_view_part_t *part)
{
    (void)menu_write(fb, MENU_FROM_X, LEFT_X, baseline, &font_roboto_value_30, what, INK_SECONDARY);
    char fits[NETWORK_VIEW_NAME_MAX];
    gfx_fit_text(fits, sizeof(fits), &font_roboto_text_40, part->name, RIGHT_X - NAME_X);
    (void)menu_write(fb, MENU_FROM_X, NAME_X, baseline, &font_roboto_text_40, fits, INK_PRIMARY);
    (void)menu_write(fb, MENU_FROM_X, NAME_X, baseline + STATE_BELOW, &font_roboto_value_30,
                     part->state, INK_SECONDARY);
}

void screen_network_render(framebuffer_t *fb, const look_t *look, const network_view_t *v)
{
    const language_t *language = language_of(look);
    const menu_header_t header = menu_header_of(language, WORD_NETWORK);
    menu_draw_page(fb, &header);
    draw_part(fb, WIFI_BASELINE, "Wi-Fi", &v->wifi);
    draw_part(fb, BROKER_BASELINE, language->words[WORD_BROKER], &v->broker);
    gfx_fill_rect(fb, LEFT_X, RULE_Y, RIGHT_X - LEFT_X, RULE_PX, ink_in(fb, INK_HOME_FAINT));
    (void)menu_write(fb, MENU_FROM_X, LEFT_X, HINT_BASELINE, &font_roboto_value_30,
                     language->words[WORD_SET_FROM_A_PHONE], INK_SECONDARY);
    (void)menu_write(fb, MENU_FROM_X, LEFT_X, HINT_BASELINE + HINT_LINE_H, &font_roboto_value_30,
                     language->words[WORD_MEANWHILE_NO_WIFI], INK_SECONDARY);
    menu_draw_foot(fb, &k_set_up, 1u, language);
}

// --- its setup ---------------------------------------------------------------------------

static const menu_foot_button_t k_cancel = {WORD_CANCEL, {.action = MENU_BACK}};

static menu_header_t header_of_the_setup(const language_t *language)
{
    return (menu_header_t){.back = language->words[WORD_NETWORK],
                           .title = language->words[WORD_SETUP_FROM_A_PHONE]};
}

menu_answer_t screen_network_setup_answer(const look_t *look, network_setup_state_t state,
                                          uint16_t x, uint16_t y)
{
    if (menu_line_at(y) == MENU_NO_LINE) {
        const menu_header_t header = header_of_the_setup(language_of(look));
        return menu_header_answer(&header, x, y);
    }
    return menu_foot_answer(&k_cancel, (state == NETWORK_SETUP_KEPT) ? 0u : 1u, x, y);
}

static void draw_step(framebuffer_t *fb, int32_t baseline, const char *number, const char *text)
{
    const rect_t circle = {LEFT_X, (uint16_t)(baseline - CIRCLE_ABOVE), CIRCLE_SIDE, CIRCLE_SIDE};
    gfx_round_box(fb, &circle, CIRCLE_SIDE / 2, CIRCLE_LINE_PX, ink_in(fb, INK_PRIMARY),
                  ink_in(fb, INK_BACKGROUND));
    (void)menu_write(fb, MENU_ABOUT_X, LEFT_X + CIRCLE_SIDE / 2, baseline + 1, &font_roboto_text_32,
                     number, INK_PRIMARY);
    (void)menu_write(fb, MENU_FROM_X, STEP_X, baseline, &font_roboto_text_32, text, INK_PRIMARY);
}

static void draw_large(framebuffer_t *fb, int32_t x, int32_t baseline, const char *text)
{
    (void)menu_write(fb, MENU_FROM_X, x, baseline, &font_roboto_text_40, text, INK_PRIMARY);
}

static void draw_code(framebuffer_t *fb, const network_setup_t *setup)
{
    char text[QR_CODE_TEXT_MAX + 2u];  // one more than fits: a text cut short is no text to join by
    network_view_join_text(text, sizeof(text), setup);
    qr_code_t code;
    if (!qr_code_make(&code, text)) {
        return;
    }
    const int32_t px = SCREEN_NETWORK_MODULE_PX;
    for (int32_t y = 0; y < QR_CODE_MODULES; ++y) {
        for (int32_t x = 0; x < QR_CODE_MODULES; ++x) {
            if (qr_code_dark(&code, x, y)) {
                gfx_fill_rect(fb, SCREEN_NETWORK_CODE_X + x * px, SCREEN_NETWORK_CODE_Y + y * px,
                              px, px, ink_in(fb, INK_PRIMARY));
            }
        }
    }
}

static void draw_steps(framebuffer_t *fb, const network_setup_t *setup, const language_t *language)
{
    draw_step(fb, JOIN_BASELINE, "1", language->words[WORD_JOIN_THE_DEVICE]);
    draw_large(fb, STEP_X, OWN_NAME_BASELINE, setup->name);
    const int32_t end =
        menu_write(fb, MENU_FROM_X, STEP_X, PASSWORD_BASELINE, &font_roboto_value_30,
                   language->words[WORD_PASSWORD], INK_SECONDARY);
    draw_large(fb, end + PASSWORD_GAP, PASSWORD_BASELINE, setup->password);

    draw_step(fb, PAGE_BASELINE, "2", language->words[WORD_PAGE_OPENS]);
    (void)menu_write(fb, MENU_FROM_X, STEP_X, BROWSER_BASELINE, &font_roboto_text_32,
                     language->words[WORD_TYPE_IN_BROWSER], INK_PRIMARY);
    draw_large(fb, STEP_X, ADDRESS_BASELINE, setup->address);

    draw_code(fb, setup);
    (void)menu_write(fb, MENU_ABOUT_X, SCREEN_NETWORK_CODE_X + CODE_PX / 2, CAMERA_BASELINE,
                     &font_roboto_unit_28, language->words[WORD_OR_WITH_CAMERA], INK_SECONDARY);
}

static word_t says(network_setup_state_t state)
{
    switch (state) {
        case NETWORK_SETUP_KEPT:
            return WORD_SETTINGS_KEPT;
        case NETWORK_SETUP_FAILED:
            return WORD_SETUP_FAILED;
        case NETWORK_SETUP_CLOSED:  // asked for, and nobody has begun with it yet
        case NETWORK_SETUP_OPENING:
        case NETWORK_SETUP_OPEN:
        default:
            return WORD_SETUP_OPENING;
    }
}

void screen_network_setup_render(framebuffer_t *fb, const look_t *look,
                                 const network_setup_t *setup)
{
    const language_t *language = language_of(look);
    const menu_header_t header = header_of_the_setup(language);
    const int32_t middle = (int32_t)fb->width / 2;
    menu_draw_page(fb, &header);
    if (setup->state == NETWORK_SETUP_OPEN) {
        draw_steps(fb, setup, language);
    } else {
        (void)menu_write(fb, MENU_ABOUT_X, middle, SAYS_BASELINE, &font_roboto_text_40,
                         language->words[says(setup->state)], INK_PRIMARY);
    }
    if (setup->state == NETWORK_SETUP_KEPT) {
        (void)menu_write(fb, MENU_ABOUT_X, middle, MEANS_BASELINE, &font_roboto_value_30,
                         language->words[WORD_RESTARTING], INK_SECONDARY);
        return;
    }
    menu_draw_foot(fb, &k_cancel, 1u, language);
}
