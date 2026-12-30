// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_sensors.h"

#include "ui/home_icons.h"
#include "ui/language.h"
#include "ui/view_model.h"

const quantity_t screen_sensors_lines[SCREEN_SENSORS_LINE_COUNT] = {
    QUANTITY_CO2, QUANTITY_IAQ, QUANTITY_TEMPERATURE, QUANTITY_HUMIDITY, QUANTITY_PRESSURE,
};

menu_answer_t screen_sensors_answer(const look_t *look, uint16_t x, uint16_t y)
{
    const int32_t line = menu_line_at(y);
    if (line == MENU_NO_LINE) {
        const menu_header_t header = menu_header_of(language_of(look), WORD_SENSORS);
        return menu_header_answer(&header, x, y);
    }
    if (line >= SCREEN_SENSORS_LINE_COUNT || x < MENU_WAY_ON_X) {
        return (menu_answer_t){.action = MENU_NOTHING};
    }
    return (menu_answer_t){.action = MENU_SENSOR, .quantity = screen_sensors_lines[line]};
}

void screen_sensors_render(framebuffer_t *fb, const look_t *look)
{
    const language_t *language = language_of(look);
    const menu_header_t header = menu_header_of(language, WORD_SENSORS);
    menu_line_t lines[SCREEN_SENSORS_LINE_COUNT];
    for (int32_t i = 0; i < SCREEN_SENSORS_LINE_COUNT; ++i) {
        const quantity_t quantity = screen_sensors_lines[i];
        const vm_quantity_t of = view_model_describe(quantity, look);
        const bool units = of.chosen_by != LOOK_ITEM_COUNT;
        lines[i] = (menu_line_t){.icon = &home_icons.symbol_34[quantity],
                                 .name = of.name,
                                 .value = language->words[units ? WORD_SENSORS_HOLD : WORD_HISTORY],
                                 .leads_on = true};
    }
    menu_draw_page(fb, &header);
    menu_draw_lines(fb, lines, SCREEN_SENSORS_LINE_COUNT, MENU_LINE_H, MENU_WAY_ON_X);
}
