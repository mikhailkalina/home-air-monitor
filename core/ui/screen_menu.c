// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_menu.h"

#include <stdbool.h>
#include <stddef.h>

#include "ui/fonts/font_dejavu_sans.h"
#include "ui/gfx.h"
#include "ui/home_layout.h"
#include "ui/ink.h"
#include "ui/screen_home.h"
#include "ui/view_model.h"

#define TITLE_BASELINE 44
#define TITLE_X (SCREEN_HOME_MARGIN + 34)  // after the arrow back
#define LABEL_BASELINE 52                  // from the top of its line
#define OPTION_Y 9                         // ... and an option's frame
#define OPTION_H 61
#define OPTION_BASELINE 42  // from the top of its frame
#define OPTION_FRAME_PX 2

// An arrow back or on: two strokes at 45 degrees.
#define ARROW_H 27
#define ARROW_STROKE_PX 5
#define ARROW_W (ARROW_H / 2 + ARROW_STROKE_PX)
#define ARROW_Y 16       // beside the title
#define ARROW_LINE_Y 26  // from the top of its line

typedef struct {
    const char *label;
    menu_action_t action;  // MENU_CHOICE, or what the whole line is for
    look_item_t item;
} line_t;

static const line_t k_lines[] = {
    {"Layout", MENU_CHOICE, LOOK_LAYOUT},
    {"Temperature", MENU_CHOICE, LOOK_TEMPERATURE},
    {"Pressure", MENU_CHOICE, LOOK_PRESSURE},
    {.label = "Diagnostics", .action = MENU_DIAGNOSTICS},
};
#define LINE_COUNT (sizeof(k_lines) / sizeof(k_lines[0]))

// --- what is under a finger --------------------------------------------------------

static int32_t option_x(uint8_t option)
{
    return SCREEN_MENU_OPTION_X + (int32_t)option * (SCREEN_MENU_OPTION_W + SCREEN_MENU_OPTION_GAP);
}

static menu_answer_t option_at(look_item_t item, int32_t x)
{
    const int32_t reach = SCREEN_MENU_OPTION_GAP / 2;
    for (uint8_t i = 0u; i < look_option_count(item); ++i) {
        if (x >= option_x(i) - reach && x <= option_x(i) + SCREEN_MENU_OPTION_W + reach) {
            return (menu_answer_t){.action = MENU_CHOICE, .item = item, .option = i};
        }
    }
    return (menu_answer_t){.action = MENU_NOTHING};
}

menu_answer_t screen_menu_answer(uint16_t x, uint16_t y)
{
    if (y < SCREEN_MENU_FIRST_LINE_Y) {
        return (menu_answer_t){.action = MENU_CLOSE};
    }
    const size_t line = (size_t)(y - SCREEN_MENU_FIRST_LINE_Y) / SCREEN_MENU_LINE_H;
    if (line >= LINE_COUNT) {
        return (menu_answer_t){.action = MENU_NOTHING};
    }
    if (k_lines[line].action == MENU_CHOICE) {
        return option_at(k_lines[line].item, x);
    }
    return (menu_answer_t){.action = k_lines[line].action};
}

// --- drawing -------------------------------------------------------------------------

typedef enum { ARROW_BACK, ARROW_ON } arrow_t;

static void draw_arrow(framebuffer_t *fb, int32_t x, int32_t y, arrow_t arrow, uint8_t gray)
{
    for (int32_t row = 0; row < ARROW_H; ++row) {
        const int32_t from_middle = (row < ARROW_H / 2) ? ARROW_H / 2 - row : row - ARROW_H / 2;
        const int32_t at = (arrow == ARROW_BACK) ? from_middle : ARROW_H / 2 - from_middle;
        gfx_hline(fb, x + at, y + row, ARROW_STROKE_PX, ink_in(fb, gray));
    }
}

// A layout in little, from its own table: the screen under the bar, the rules, and a bar for
// each number, a headline's the thicker.
#define PICTURE_W 66
#define PICTURE_H 40
#define PICTURE_WALL 3
#define PICTURE_RULE 2
#define PICTURE_HEADLINE_H 8
#define PICTURE_NUMBER_H 4

typedef struct {
    framebuffer_t *fb;
    int32_t x;
    int32_t y;
    uint8_t ink;
} picture_t;

// The first of a layout's rules goes from margin to margin.
static int32_t across(const home_layout_t *layout, int32_t screen_x)
{
    const rect_t *whole = &layout->rules[0];
    return PICTURE_WALL + (screen_x - whole->x) * (PICTURE_W - 2 * PICTURE_WALL) / whole->w;
}

static int32_t down(int32_t screen_y)
{
    const int32_t top = SCREEN_HOME_BAR_RULE_Y + SCREEN_HOME_RULE_PX;
    const int32_t room = PICTURE_H - 2 * PICTURE_WALL;
    return PICTURE_WALL + (screen_y - top) * room / (SCREEN_HOME_BOTTOM - top);
}

static void draw_in_picture(const picture_t *p, int32_t x, int32_t y, int32_t w, int32_t h)
{
    gfx_fill_rect(p->fb, p->x + x, p->y + y, w, h, p->ink);
}

static void draw_number_in_picture(const picture_t *p, const home_layout_t *layout,
                                   const home_widget_t *widget)
{
    const rect_t *place = &widget->place;
    const int32_t h = (widget->kind == HOME_HEADLINE) ? PICTURE_HEADLINE_H : PICTURE_NUMBER_H;
    const int32_t left = across(layout, place->x);
    const int32_t top = down(place->y);
    const int32_t w = across(layout, place->x + place->w) - left;
    const int32_t room = down(place->y + place->h) - top;
    draw_in_picture(p, left + w / 5, top + (room - h) / 2, w * 3 / 5, h);
}

static void draw_layout_picture(const picture_t *p, const home_layout_t *layout)
{
    for (int32_t i = 0; i < PICTURE_WALL; ++i) {
        gfx_rect(p->fb, p->x + i, p->y + i, PICTURE_W - 2 * i, PICTURE_H - 2 * i, p->ink);
    }
    for (size_t i = 0u; i < layout->rule_count; ++i) {
        const rect_t *r = &layout->rules[i];
        if (r->w > r->h) {
            draw_in_picture(p, 0, down(r->y), PICTURE_W, PICTURE_RULE);
        } else {
            // From rule to rule: between them the screen leaves room, the picture has none.
            const bool upper = r->y < layout->rules[0].y;
            const int32_t top = upper ? 0 : down(layout->rules[0].y);
            const int32_t bottom = upper ? down(layout->rules[0].y) : PICTURE_H;
            draw_in_picture(p, across(layout, r->x), top, PICTURE_RULE, bottom - top);
        }
    }
    for (size_t i = 0u; i < layout->widget_count; ++i) {
        draw_number_in_picture(p, layout, &layout->widgets[i]);
    }
}

// What an option says of a unit; NULL for a layout, which has a picture.
static const char *option_text(look_item_t item, uint8_t option)
{
    switch (item) {
        case LOOK_TEMPERATURE:
            return view_model_temperature_unit((temperature_unit_t)option);
        case LOOK_PRESSURE:
            return view_model_pressure_unit((pressure_unit_t)option);
        case LOOK_LAYOUT:
        case LOOK_ITEM_COUNT:
        default:
            return NULL;
    }
}

// Black where it is chosen, else a frame.
static void draw_option(framebuffer_t *fb, int32_t line_y, look_item_t item, uint8_t option,
                        bool chosen)
{
    const int32_t x = option_x(option);
    const int32_t y = line_y + OPTION_Y;
    const uint8_t ink = ink_in(fb, chosen ? INK_BACKGROUND : INK_PRIMARY);
    gfx_fill_rect(fb, x, y, SCREEN_MENU_OPTION_W, OPTION_H,
                  ink_in(fb, chosen ? INK_PRIMARY : INK_SECONDARY));
    if (!chosen) {
        gfx_fill_rect(fb, x + OPTION_FRAME_PX, y + OPTION_FRAME_PX,
                      SCREEN_MENU_OPTION_W - 2 * OPTION_FRAME_PX, OPTION_H - 2 * OPTION_FRAME_PX,
                      ink_in(fb, INK_BACKGROUND));
    }
    const char *text = option_text(item, option);
    if (text != NULL) {
        const font_t *font = &font_dejavu_sans_32;
        const int32_t text_x = x + (SCREEN_MENU_OPTION_W - gfx_measure_text_ink(font, text)) / 2;
        (void)gfx_draw_text(fb, text_x, y + OPTION_BASELINE, font, text, ink);
        return;
    }
    const picture_t p = {.fb = fb,
                         .x = x + (SCREEN_MENU_OPTION_W - PICTURE_W) / 2,
                         .y = y + (OPTION_H - PICTURE_H) / 2,
                         .ink = ink};
    draw_layout_picture(&p, &home_layouts[option]);
}

static void draw_line(framebuffer_t *fb, const line_t *line, int32_t y, const look_t *look)
{
    (void)gfx_draw_text(fb, SCREEN_HOME_MARGIN, y + LABEL_BASELINE, &font_dejavu_sans_32,
                        line->label, ink_in(fb, INK_PRIMARY));
    if (line->action != MENU_CHOICE) {
        draw_arrow(fb, (int32_t)fb->width - SCREEN_HOME_MARGIN - ARROW_W, y + ARROW_LINE_Y,
                   ARROW_ON, INK_PRIMARY);
        return;
    }
    for (uint8_t i = 0u; i < look_option_count(line->item); ++i) {
        draw_option(fb, y, line->item, i, look->chosen[line->item] == i);
    }
}

void screen_menu_render(framebuffer_t *fb, const look_t *look)
{
    const int32_t rule_w = (int32_t)fb->width - 2 * SCREEN_HOME_MARGIN;
    const uint8_t quiet = ink_in(fb, INK_SECONDARY);
    framebuffer_clear(fb, ink_in(fb, INK_BACKGROUND));

    draw_arrow(fb, SCREEN_HOME_MARGIN, ARROW_Y, ARROW_BACK, INK_SECONDARY);
    (void)gfx_draw_text(fb, TITLE_X, TITLE_BASELINE, &font_dejavu_sans_40, SCREEN_HOME_TITLE,
                        quiet);
    gfx_fill_rect(fb, SCREEN_HOME_MARGIN, SCREEN_HOME_BAR_RULE_Y, rule_w, SCREEN_HOME_RULE_PX,
                  quiet);
    for (size_t i = 0u; i < LINE_COUNT; ++i) {
        const int32_t y = SCREEN_MENU_FIRST_LINE_Y + (int32_t)i * SCREEN_MENU_LINE_H;
        if (i > 0u) {
            gfx_hline(fb, SCREEN_HOME_MARGIN, y - 1, rule_w, quiet);
        }
        draw_line(fb, &k_lines[i], y, look);
    }
}
