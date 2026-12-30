// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_sensor.h"

#include "ui/gfx.h"
#include "ui/home_icons.h"
#include "ui/ink.h"
#include "ui/language.h"
#include "ui/view_model.h"

static menu_header_t header_of(const look_t *look, const vm_quantity_t *of)
{
    return (menu_header_t){.back = language_of(look)->words[WORD_SENSORS], .title = of->name};
}

menu_answer_t screen_sensor_answer(const look_t *look, quantity_t quantity, uint16_t x, uint16_t y)
{
    const vm_quantity_t of = view_model_describe(quantity, look);
    const int32_t line = menu_line_at(y);
    if (line == MENU_NO_LINE) {
        const menu_header_t header = header_of(look, &of);
        return menu_header_answer(&header, x, y);
    }
    if (line == SCREEN_SENSOR_HISTORY && x >= MENU_WAY_ON_X) {
        return (menu_answer_t){.action = MENU_HISTORY, .quantity = quantity};
    }
    if (line == SCREEN_SENSOR_UNITS) {
        return menu_option_at(of.chosen_by, x);  // of no choice there is no option
    }
    return (menu_answer_t){.action = MENU_NOTHING};
}

static void draw_units(framebuffer_t *fb, const look_t *look, quantity_t quantity, look_item_t item)
{
    const int32_t line_y = menu_line_y(SCREEN_SENSOR_UNITS);
    gfx_hline(fb, MENU_MARGIN, line_y - 1, (int32_t)fb->width - 2 * MENU_MARGIN,
              ink_in(fb, INK_SECONDARY));
    menu_draw_line(fb, SCREEN_SENSOR_UNITS, &home_icons.symbol_34[quantity],
                   language_of(look)->words[WORD_UNITS]);
    for (uint8_t option = 0u; option < look_option_count(item); ++option) {
        look_t with_it = *look;
        with_it.chosen[item] = option;
        button_inks_t inks;
        const int32_t x = menu_draw_option(fb, line_y, option, look->chosen[item] == option, &inks);
        menu_draw_button_text(fb, x + MENU_OPTION_W / 2, line_y,
                              view_model_describe(quantity, &with_it).unit, inks.ink);
    }
}

void screen_sensor_render(framebuffer_t *fb, const look_t *look, quantity_t quantity)
{
    const language_t *language = language_of(look);
    const vm_quantity_t of = view_model_describe(quantity, look);
    const menu_header_t header = header_of(look, &of);
    const menu_line_t history = {.icon = &home_icons.history,
                                 .name = language->words[WORD_HISTORY],
                                 .value = language->words[WORD_HISTORY_HOLDS],
                                 .leads_on = true};
    menu_draw_page(fb, &header);
    menu_draw_lines(fb, &history, 1, MENU_LINE_H,
                    MENU_VALUE_X);  // in line with the options under it
    if (of.chosen_by != LOOK_ITEM_COUNT) {
        draw_units(fb, look, quantity, of.chosen_by);
    }
}
