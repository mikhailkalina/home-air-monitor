// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_home.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ui/bar_signs.h"
#include "ui/button.h"
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/home_icons.h"
#include "ui/home_layout.h"
#include "ui/icon.h"
#include "ui/ink.h"

#define CARD_RADIUS 32

// From the end of a name to a word that follows it, with a dot half way; and to one that
// follows a mark, which parts the two as well, or that is a face alone.
#define WORD_AFTER_NAME 56
#define DOT_AFTER_NAME 28  // its middle
#define WORD_AFTER_MARK 13

// A number's, or the icon's in its place, by its status.
static const uint8_t k_number_inks[VAL_STATUS_COUNT] = {
    [VAL_OK] = INK_PRIMARY,       [VAL_STALE] = INK_HOME_STALE,      [VAL_ERROR] = INK_PRIMARY,
    [VAL_WARMUP] = INK_HOME_SOFT, [VAL_UNAVAILABLE] = INK_HOME_UNIT,
};

// --- drawing ------------------------------------------------------------------

static void fill(framebuffer_t *fb, const rect_t *r, uint8_t gray)
{
    gfx_fill_rect(fb, r->x, r->y, r->w, r->h, ink_in(fb, gray));
}

// Draws `text` with its ink from `x` on, and returns where that ends.
static int32_t draw_text(framebuffer_t *fb, int32_t x, int32_t baseline, const font_t *font,
                         const char *text, uint8_t gray)
{
    const gfx_ink_t ink = gfx_text_ink(font, text);
    (void)gfx_draw_text(fb, x - ink.left, baseline, font, text, ink_in(fb, gray));
    return x + ink.width;
}

// Where something `width` wide begins that keeps to `x` by its `side`.
static int32_t from_side(home_side_t side, int32_t x, int32_t width)
{
    switch (side) {
        case HOME_RIGHT:
            return x - width;
        case HOME_LEFT:
        case HOME_AFTER_NAME:
            break;
    }
    return x;
}

// --- the bar -----------------------------------------------------------------

// The time on one line about the icons' middle, and its seconds after it, smaller and in the grey
// of a unit: they are there on USB alone, and nothing else moves as they come and go.
static void draw_updated(framebuffer_t *fb, const view_model_t *vm)
{
    const font_t *font = &font_roboto_time_40;
    const int32_t baseline = BAR_SIGNS_MIDDLE + (int32_t)font->cap_height / 2;
    icon_draw(fb, SCREEN_HOME_UPDATED_X, BAR_SIGNS_MIDDLE, &home_icons.updated, INK_PRIMARY);
    const int32_t end = gfx_draw_text(fb, SCREEN_HOME_TIME_X, baseline, font, vm->updated_text,
                                      ink_in(fb, INK_PRIMARY));
    (void)gfx_draw_text(fb, end, baseline, &font_roboto_seconds_28, vm->updated_seconds,
                        ink_in(fb, INK_HOME_UNIT));
}

static void draw_bar(framebuffer_t *fb, const view_model_t *vm)
{
    const bool answers = vm->signs.touch == TOUCH_WORKS;
    const button_inks_t menu =
        button_draw(fb, &button_corner, answers ? BUTTON_AVAILABLE : BUTTON_OFF);
    button_draw_icon(fb, &button_corner, &home_icons.menu, menu.ink);
    draw_updated(fb, vm);
    bar_signs_draw(fb, &vm->signs);
}

// --- the readings --------------------------------------------------------------

// The name, the unit and the mark on one line, each at a place that never moves: a number
// that gains a digit moves nothing, whose old place a partial refresh would leave on the
// panel (docs/hardware/board_log.md, "Residue that survives full refreshes"). Returns where
// they end.
static int32_t draw_name(framebuffer_t *fb, const vm_field_view_t *f, const home_widget_t *w)
{
    const home_name_type_t *type = w->form->name;
    const char *name = w->form->in_full ? f->full_name : f->name;
    const int32_t baseline = (int32_t)w->place.y + w->form->name_at.y;
    const int32_t middle = baseline - (int32_t)type->font->cap_height / 2;

    const icon_t *symbol = (type->symbol != NULL) ? &type->symbol[f->quantity] : NULL;
    const int32_t before = (symbol != NULL) ? (int32_t)symbol->width + type->gap : 0;
    const int32_t after =
        (f->unit[0] != '\0') ? type->gap + gfx_text_ink(type->unit, f->unit).width : 0;
    const int32_t width = before + gfx_text_ink(type->font, name).width + after;
    int32_t x = from_side(w->form->name_at.side, (int32_t)w->place.x + w->form->name_at.x, width);

    if (symbol != NULL) {
        icon_draw(fb, x, middle, symbol, INK_PRIMARY);
    }
    x = draw_text(fb, x + before, baseline, type->font, name, INK_PRIMARY);
    if (f->unit[0] != '\0') {
        x = draw_text(fb, x + type->gap, baseline, type->unit, f->unit, INK_HOME_UNIT);
    }
    if (f->mark != VM_MARK_NONE) {
        const icon_t *mark = &type->mark[f->mark];
        icon_draw(fb, x + type->gap, middle, mark, INK_PRIMARY);
        x += type->gap + (int32_t)mark->width;
    }
    return x;
}

// How far from the cursor the ink of any digit may begin, and how far before the next cursor's
// place it ends at the latest. By these a number is set and not by its own ink, so that one
// digit instead of another moves none of the rest.
typedef struct {
    int32_t before;
    int32_t after;
} bearings_t;

static bearings_t digit_bearings(const font_t *font)
{
    bearings_t least = {.before = INT8_MAX, .after = INT8_MAX};
    for (uint32_t digit = '0'; digit <= '9'; ++digit) {
        const font_glyph_t *g = font_glyph(font, digit);
        const int32_t after = (int32_t)g->x_advance - g->x_offset - (int32_t)g->width;
        least.before = (g->x_offset < least.before) ? g->x_offset : least.before;
        least.after = (after < least.after) ? after : least.after;
    }
    return least;
}

// The number, or the icon of why there is none.
static void draw_number(framebuffer_t *fb, const vm_field_view_t *f, const home_widget_t *w)
{
    const home_spot_t *at = &w->form->number_at;
    const font_t *font = w->form->number;
    const int32_t x = (int32_t)w->place.x + at->x;
    const int32_t baseline = (int32_t)w->place.y + at->y;
    const uint8_t gray = k_number_inks[f->status];
    if (f->text[0] == '\0') {
        const icon_t *state = &w->form->state[f->status];
        icon_draw(fb, from_side(at->side, x, state->width),
                  baseline - (int32_t)font->cap_height / 2, state, gray);
        return;
    }
    const bearings_t bearings = digit_bearings(font);
    const int32_t width = gfx_measure_text(font, f->text) - bearings.before - bearings.after;
    const int32_t cursor = from_side(at->side, x, width) - bearings.before;
    (void)gfx_draw_text(fb, cursor, baseline, font, f->text, ink_in(fb, gray));
}

// Where a word begins that follows the name, which ends at `name_end`.
static int32_t follow_name(framebuffer_t *fb, const vm_field_view_t *f,
                           const home_word_type_t *type, int32_t name_end, int32_t middle)
{
    if (f->mark != VM_MARK_NONE || type->font == NULL) {
        return name_end + WORD_AFTER_MARK;
    }
    icon_draw(fb, name_end + DOT_AFTER_NAME - (int32_t)home_icons.dot.width / 2, middle,
              &home_icons.dot, INK_HOME_UNIT);
    return name_end + WORD_AFTER_NAME;
}

// The word for how good the air is, by this reading. A warning is white on a black plate: it
// has to be legible across a room (docs/requirements.md 9.2).
static void draw_word(framebuffer_t *fb, const vm_field_view_t *f, const home_widget_t *w,
                      int32_t name_end)
{
    const home_spot_t *at = &w->form->word_at;
    const home_word_type_t *type = w->form->word;
    const int32_t middle = (int32_t)w->place.y + at->y;
    const int32_t pad = f->warns ? type->plate_pad : 0;
    const icon_t *face = (type->face != NULL) ? &type->face[f->level] : NULL;
    const int32_t before = pad + ((face != NULL) ? (int32_t)face->width + type->gap : 0);
    const int32_t letters = (type->font != NULL) ? gfx_text_ink(type->font, f->word).width : 0;
    const int32_t width = before + letters + pad;
    const int32_t x = (at->side == HOME_AFTER_NAME)
                          ? follow_name(fb, f, type, name_end, middle)
                          : from_side(at->side, (int32_t)w->place.x + at->x, width);

    // One that is no warning is as faint as its number: an old one says little of the air now.
    const uint8_t gray = f->warns ? INK_BACKGROUND : k_number_inks[f->status];
    if (f->warns) {
        gfx_fill_round_rect(fb, x, middle - type->plate_h / 2, width, type->plate_h,
                            type->plate_radius, ink_in(fb, INK_PRIMARY));
    }
    if (face != NULL) {
        icon_draw(fb, x + pad, middle, face, gray);
    }
    if (type->font != NULL) {
        (void)draw_text(fb, x + before, middle + (int32_t)type->font->cap_height / 2, type->font,
                        f->word, gray);
    }
}

static void draw_reading(framebuffer_t *fb, const vm_field_view_t *f, const home_widget_t *w)
{
    const int32_t name_end = draw_name(fb, f, w);
    draw_number(fb, f, w);
    if (f->word != NULL && w->form->word != NULL) {
        draw_word(fb, f, w, name_end);
    }
}

// What the readings stand on: cards on a grey ground, or the paper with lines on it.
static void draw_ground(framebuffer_t *fb, const home_layout_t *layout)
{
    if (layout->cards) {
        gfx_fill_rect(fb, 0, SCREEN_HOME_BAR_H, fb->width, (int32_t)fb->height - SCREEN_HOME_BAR_H,
                      ink_in(fb, INK_HOME_GROUND));
        for (size_t i = 0u; i < layout->widget_count; ++i) {
            const rect_t *card = &layout->widgets[i].place;
            gfx_fill_round_rect(fb, card->x, card->y, card->w, card->h, CARD_RADIUS,
                                ink_in(fb, INK_BACKGROUND));
        }
        return;
    }
    gfx_fill_rect(fb, SCREEN_HOME_MARGIN, SCREEN_HOME_BAR_H,
                  (int32_t)fb->width - 2 * SCREEN_HOME_MARGIN, SCREEN_HOME_RULE_PX,
                  ink_in(fb, INK_HOME_RULE));
    for (size_t i = 0u; i < layout->rule_count; ++i) {
        fill(fb, &layout->rules[i], INK_HOME_RULE);
    }
}

menu_answer_t screen_home_answer(const look_t *look, touch_status_t touch, uint16_t x, uint16_t y)
{
    if (touch != TOUCH_WORKS) {
        return (menu_answer_t){.action = MENU_NOTHING};
    }
    if (button_on_corner(x, y)) {
        return (menu_answer_t){.action = MENU_OPEN};
    }
    if (y < SCREEN_HOME_BAR_H) {
        return (menu_answer_t){.action = MENU_NOTHING};
    }
    const vm_field_t field = home_layout_field_at(home_layout_of(look), x, y);
    return (menu_answer_t){.action = MENU_HISTORY, .quantity = view_model_own_quantity(field)};
}

void screen_home_render(framebuffer_t *fb, const view_model_t *vm, const look_t *look)
{
    const home_layout_t *layout = home_layout_of(look);
    framebuffer_clear(fb, ink_in(fb, INK_BACKGROUND));

    draw_ground(fb, layout);
    draw_bar(fb, vm);
    for (size_t i = 0u; i < layout->widget_count; ++i) {
        const home_widget_t *w = &layout->widgets[i];
        draw_reading(fb, &vm->fields[w->field], w);
    }
}
