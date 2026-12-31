// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_sensors.h"

#include <stdbool.h>
#include <stddef.h>

#include "ui/button.h"
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/home_icons.h"
#include "ui/icon.h"
#include "ui/ink.h"
#include "ui/language.h"

// --- where it all stands -----------------------------------------------------------------

// Two readings in the first row, and three in the second.
#define FIRST_Y 86
#define FIRST_W 452
#define FIRST_STEP 468
#define SECOND_Y 218
#define SECOND_W 296
#define SECOND_STEP 312
#define TILE_H 119
static const rect_t k_tiles[VM_FIELD_COUNT] = {
    [VM_FIELD_CO2] = {MENU_MARGIN, FIRST_Y, FIRST_W, TILE_H},
    [VM_FIELD_IAQ] = {MENU_MARGIN + FIRST_STEP, FIRST_Y, FIRST_W, TILE_H},
    [VM_FIELD_TEMPERATURE] = {MENU_MARGIN, SECOND_Y, SECOND_W, TILE_H},
    [VM_FIELD_HUMIDITY] = {MENU_MARGIN + SECOND_STEP, SECOND_Y, SECOND_W, TILE_H},
    [VM_FIELD_PRESSURE] = {MENU_MARGIN + 2 * SECOND_STEP, SECOND_Y, SECOND_W, TILE_H},
};
#define TILE_REACH_X 8
#define TILE_REACH_ABOVE 6
#define TILE_REACH_BELOW 7
// Within a tile.
#define SYMBOL_MIDDLE_X 35
#define NAME_X 66
#define NAME_MIDDLE 36
#define VALUE_MIDDLE 82
#define UNIT_GAP 9
#define MARK_GAP 13

#define RULE_Y 353

// Under it a row for each of the units, one of its options after the other.
typedef struct {
    look_item_t item;
    quantity_t quantity;
    uint16_t y;  // of its buttons
} units_t;
static const units_t k_units[] = {
    {LOOK_TEMPERATURE, QUANTITY_TEMPERATURE, 371},
    {LOOK_PRESSURE, QUANTITY_PRESSURE, 454},
};
#define UNIT_ROWS (sizeof(k_units) / sizeof(k_units[0]))
#define OPTION_X 288
#define OPTION_STEP 165
#define OPTION_W 157
#define OPTION_H 65
#define OPTION_REACH_X 4
#define OPTION_REACH_Y 9
#define ROW_SYMBOL_MIDDLE_X 38
#define ROW_NAME_X 70

rect_t screen_sensors_place(vm_field_t field)
{
    return k_tiles[field];
}

static rect_t option_place(const units_t *units, uint8_t option)
{
    return (rect_t){(uint16_t)(OPTION_X + option * OPTION_STEP), units->y, OPTION_W, OPTION_H};
}

rect_t screen_sensors_unit_place(look_item_t item, uint8_t option)
{
    return option_place(&k_units[(item == LOOK_TEMPERATURE) ? 0u : 1u], option);
}

static rect_t tile_reach(vm_field_t field)
{
    const rect_t *tile = &k_tiles[field];
    return (rect_t){(uint16_t)(tile->x - TILE_REACH_X), (uint16_t)(tile->y - TILE_REACH_ABOVE),
                    (uint16_t)(tile->w + 2 * TILE_REACH_X),
                    (uint16_t)(tile->h + TILE_REACH_ABOVE + TILE_REACH_BELOW)};
}

static menu_answer_t unit_at(const units_t *units, uint16_t x, uint16_t y)
{
    for (uint8_t option = 0u; option < look_option_count(units->item); ++option) {
        const rect_t place = option_place(units, option);
        const rect_t reach = {(uint16_t)(place.x - OPTION_REACH_X),
                              (uint16_t)(place.y - OPTION_REACH_Y), OPTION_W + 2 * OPTION_REACH_X,
                              OPTION_H + 2 * OPTION_REACH_Y};
        if (button_reached(&reach, x, y)) {
            return (menu_answer_t){.action = MENU_CHOICE,
                                   .choices = {.of = {{units->item, option}}, .count = 1u}};
        }
    }
    return (menu_answer_t){.action = MENU_NOTHING};
}

menu_answer_t screen_sensors_answer(const look_t *look, uint16_t x, uint16_t y)
{
    if (menu_on_header(y)) {
        const menu_header_t header = menu_header_of(language_of(look), WORD_SENSORS);
        return menu_header_answer(&header, x, y);
    }
    for (int32_t field = 0; field < VM_FIELD_COUNT; ++field) {
        const rect_t reach = tile_reach((vm_field_t)field);
        if (button_reached(&reach, x, y)) {
            return (menu_answer_t){.action = MENU_HISTORY,
                                   .quantity = view_model_own_quantity((vm_field_t)field)};
        }
    }
    for (size_t i = 0u; i < UNIT_ROWS; ++i) {
        const menu_answer_t answer = unit_at(&k_units[i], x, y);
        if (answer.action != MENU_NOTHING) {
            return answer;
        }
    }
    return (menu_answer_t){.action = MENU_NOTHING};
}

// --- drawing -------------------------------------------------------------------------------

static int32_t baseline_about(int32_t middle, const font_t *font)
{
    return middle + (int32_t)font->cap_height / 2;
}

static void draw_symbol(framebuffer_t *fb, int32_t middle_x, int32_t middle, quantity_t quantity,
                        uint8_t gray)
{
    const icon_t *symbol = &home_icons.symbol_34[quantity];
    icon_draw(fb, middle_x - symbol->width / 2, middle, symbol, gray);
}

// The number, its unit and its mark, or why there is no number.
static void draw_value(framebuffer_t *fb, int32_t x, int32_t middle, const vm_field_view_t *f,
                       uint8_t gray)
{
    if (f->text[0] == '\0') {
        icon_draw(fb, x, middle, &home_icons.state_34[f->status], gray);
        return;
    }
    const int32_t baseline = baseline_about(middle, &font_roboto_value_30);
    int32_t end = menu_write(fb, MENU_FROM_X, x, baseline, &font_roboto_value_30, f->text, gray);
    if (f->unit[0] != '\0') {
        end = menu_write(fb, MENU_FROM_X, end + UNIT_GAP, baseline, &font_roboto_unit_30, f->unit,
                         gray);
    }
    if (f->mark != VM_MARK_NONE) {
        icon_draw(fb, end + MARK_GAP, middle, &home_icons.mark_28[f->mark], gray);
    }
}

static void draw_tile(framebuffer_t *fb, const rect_t *place, const vm_field_view_t *f)
{
    const button_inks_t inks = button_draw(fb, place, BUTTON_AVAILABLE);
    const font_t *font = &font_roboto_text_32;
    draw_symbol(fb, place->x + SYMBOL_MIDDLE_X, place->y + NAME_MIDDLE, f->quantity, inks.ink);
    (void)menu_write(fb, MENU_FROM_X, place->x + NAME_X,
                     place->y + baseline_about(NAME_MIDDLE, font), font, f->full_name, inks.ink);
    draw_value(fb, place->x + NAME_X, place->y + VALUE_MIDDLE, f, inks.second);
}

static void draw_units(framebuffer_t *fb, const look_t *look, const units_t *units)
{
    const font_t *font = &font_roboto_text_32;
    const int32_t middle = units->y + OPTION_H / 2;
    const int32_t baseline = baseline_about(middle, font);
    draw_symbol(fb, ROW_SYMBOL_MIDDLE_X, middle, units->quantity, INK_PRIMARY);
    (void)menu_write(fb, MENU_FROM_X, ROW_NAME_X, baseline, font,
                     view_model_describe(units->quantity, look).name, INK_PRIMARY);
    for (uint8_t option = 0u; option < look_option_count(units->item); ++option) {
        look_t with_it = *look;
        with_it.chosen[units->item] = option;
        const bool chosen = look->chosen[units->item] == option;
        const rect_t place = option_place(units, option);
        const button_inks_t inks =
            button_draw(fb, &place, chosen ? BUTTON_CHOSEN : BUTTON_AVAILABLE);
        (void)menu_write(fb, MENU_ABOUT_X, place.x + place.w / 2, baseline, font,
                         view_model_describe(units->quantity, &with_it).unit, inks.ink);
    }
}

void screen_sensors_render(framebuffer_t *fb, const look_t *look, const view_model_t *vm)
{
    const menu_header_t header = menu_header_of(language_of(look), WORD_SENSORS);
    menu_draw_page(fb, &header);
    for (size_t i = 0u; i < VM_FIELD_COUNT; ++i) {
        draw_tile(fb, &k_tiles[i], &vm->fields[i]);
    }
    gfx_hline(fb, MENU_MARGIN, RULE_Y, (int32_t)fb->width - 2 * MENU_MARGIN,
              ink_in(fb, INK_SECONDARY));
    for (size_t i = 0u; i < UNIT_ROWS; ++i) {
        draw_units(fb, look, &k_units[i]);
    }
}
