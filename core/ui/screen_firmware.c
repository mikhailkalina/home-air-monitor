// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_firmware.h"

#include <stddef.h>

#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/ink.h"
#include "ui/language.h"

#define LEFT_X 32
#define RIGHT_X 928
// Each version under what it is.
#define INSTALLED_BASELINE 128
#define NEWER_BASELINE 240
#define VERSION_BELOW 52
#define RULE_Y 336
#define RULE_PX 2
#define HINT_BASELINE 384
#define HINT_LINE_H 38
#define VERSION_TEXT_MAX 96  // a word of any language's, or the 31 characters of a version

static const menu_foot_button_t k_install = {WORD_INSTALL, {.action = MENU_FIRMWARE_INSTALL}};

menu_answer_t screen_firmware_answer(const look_t *look, bool offered, uint16_t x, uint16_t y)
{
    if (menu_line_at(y) == MENU_NO_LINE) {
        const menu_header_t header = menu_header_of(language_of(look), WORD_FIRMWARE);
        return menu_header_answer(&header, x, y);
    }
    return menu_foot_answer(&k_install, offered ? 1u : 0u, x, y);
}

static void draw_version(framebuffer_t *fb, int32_t baseline, const char *what, const char *version)
{
    (void)menu_write(fb, MENU_FROM_X, LEFT_X, baseline, &font_roboto_value_30, what, INK_SECONDARY);
    char fits[VERSION_TEXT_MAX];
    gfx_fit_text(fits, sizeof(fits), &font_roboto_text_40, version, RIGHT_X - LEFT_X);
    (void)menu_write(fb, MENU_FROM_X, LEFT_X, baseline + VERSION_BELOW, &font_roboto_text_40, fits,
                     INK_PRIMARY);
}

void screen_firmware_render(framebuffer_t *fb, const look_t *look, const firmware_view_t *v)
{
    const language_t *language = language_of(look);
    const menu_header_t header = menu_header_of(language, WORD_FIRMWARE);
    menu_draw_page(fb, &header);
    draw_version(fb, INSTALLED_BASELINE, language->words[WORD_INSTALLED_VERSION], v->installed);
    draw_version(fb, NEWER_BASELINE, language->words[WORD_NEW_VERSION], v->newer);
    gfx_fill_rect(fb, LEFT_X, RULE_Y, RIGHT_X - LEFT_X, RULE_PX, ink_in(fb, INK_HOME_FAINT));
    for (int32_t i = 0; i < (int32_t)(sizeof(v->hints) / sizeof(v->hints[0])); ++i) {
        (void)menu_write(fb, MENU_FROM_X, LEFT_X, HINT_BASELINE + i * HINT_LINE_H,
                         &font_roboto_value_30, v->hints[i], INK_SECONDARY);
    }
    if (v->offered) {
        menu_draw_foot(fb, &k_install, 1u, language);
    }
}
