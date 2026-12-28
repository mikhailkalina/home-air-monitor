// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_home.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "text/utf8.h"
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/home_icons.h"
#include "ui/home_layout.h"
#include "ui/ink.h"

#define CARD_RADIUS 32

// In the battery's icon, whose contact at the right end has no room for digits.
#define BATTERY_SHELL_W 69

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

static void draw_icon(framebuffer_t *fb, int32_t x, int32_t middle, const icon_t *icon,
                      uint8_t gray)
{
    gfx_blit_glyph1bpp(fb, x, middle - (int32_t)icon->height / 2, icon->bits, icon->width,
                       icon->height, ink_in(fb, gray));
}

// How far right of the cursor a text's ink begins, and how wide it is.
typedef struct {
    int32_t left;
    int32_t width;
} ink_span_t;

static ink_span_t ink_of(const font_t *font, const char *text)
{
    const char *p = text;
    const font_glyph_t *first = font_glyph(font, utf8_next(&p));
    const int32_t left = (first != NULL) ? first->x_offset : 0;
    return (ink_span_t){.left = left, .width = gfx_measure_text_ink(font, text) - left};
}

// Draws `text` with its ink from `x` on, and returns where that ends.
static int32_t draw_text(framebuffer_t *fb, int32_t x, int32_t baseline, const font_t *font,
                         const char *text, uint8_t gray)
{
    const ink_span_t ink = ink_of(font, text);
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

// A text of the bar, its digits and capitals about the icons' middle.
static void draw_bar_text(framebuffer_t *fb, int32_t x, const font_t *font, const char *text)
{
    const int32_t baseline = SCREEN_HOME_BAR_MIDDLE + (int32_t)font->cap_height / 2;
    (void)gfx_draw_text(fb, x, baseline, font, text, ink_in(fb, INK_PRIMARY));
}

// The percentage, or what stands in its place.
static void draw_charge(framebuffer_t *fb, const vm_battery_t *battery)
{
    const int32_t x = SCREEN_HOME_BATTERY_X;
    if (battery->on_usb) {
        draw_icon(fb, x, SCREEN_HOME_BAR_MIDDLE, &home_icons.bolt, INK_PRIMARY);
        return;
    }
    if (battery->percent[0] == '\0') {
        draw_icon(fb, x, SCREEN_HOME_BAR_MIDDLE, &home_icons.no_charge, INK_PRIMARY);
        return;
    }
    const font_t *font = &font_roboto_percent_28;
    const int32_t room = BATTERY_SHELL_W - gfx_measure_text(font, battery->percent);
    draw_bar_text(fb, x + (room + 1) / 2, font, battery->percent);
}

// What is said over the bars is black where the battery is empty and white where it is full.
static void draw_battery(framebuffer_t *fb, const vm_battery_t *battery)
{
    const int32_t x = SCREEN_HOME_BATTERY_X;
    const icon_t *full = &home_icons.charge[battery->bars];
    draw_icon(fb, x, SCREEN_HOME_BAR_MIDDLE, &home_icons.battery, INK_PRIMARY);
    draw_charge(fb, battery);
    gfx_swap_1bpp(fb, x, SCREEN_HOME_BAR_MIDDLE - (int32_t)full->height / 2, full->bits,
                  full->width, full->height, ink_in(fb, INK_PRIMARY), ink_in(fb, INK_BACKGROUND));
}

// All of an icon as if it were off, and over it what of it there is, or a line that crosses it out.
static void draw_sign(framebuffer_t *fb, int32_t x, const icon_t *whole, const icon_t *now)
{
    draw_icon(fb, x, SCREEN_HOME_BAR_MIDDLE, whole, INK_HOME_FAINT);
    draw_icon(fb, x, SCREEN_HOME_BAR_MIDDLE, now, INK_PRIMARY);
}

// Each icon has its place, whatever it says and the others say, so that a change drives its
// own pixels and nothing else.
static void draw_bar(framebuffer_t *fb, const view_model_t *vm)
{
    const int32_t middle = SCREEN_HOME_BAR_MIDDLE;
    const home_icons_t *icon = &home_icons;
    const uint8_t menu_ink = (vm->touch == TOUCH_WORKS) ? INK_PRIMARY : INK_HOME_FAINT;

    draw_icon(fb, SCREEN_HOME_MENU_X, middle, &icon->menu, menu_ink);
    draw_bar_text(fb, SCREEN_HOME_TITLE_X, &font_roboto_text_40, SCREEN_HOME_TITLE);
    draw_icon(fb, SCREEN_HOME_UPDATED_X, middle, &icon->updated, INK_PRIMARY);
    draw_bar_text(fb, SCREEN_HOME_TIME_X, &font_roboto_time_40, vm->updated_text);
    draw_icon(fb, SCREEN_HOME_USB_X, middle, &icon->usb[vm->usb], INK_PRIMARY);
    draw_sign(fb, SCREEN_HOME_TOUCH_X, &icon->touch[TOUCH_WORKS], &icon->touch[vm->touch]);
    draw_sign(fb, SCREEN_HOME_BROKER_X, &icon->cloud, &icon->broker[vm->broker]);
    draw_sign(fb, SCREEN_HOME_WIFI_X, &icon->wifi[VM_WIFI_STRONG], &icon->wifi[vm->wifi]);
    draw_battery(fb, &vm->battery);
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
    const int32_t after = (f->unit[0] != '\0') ? type->gap + ink_of(type->unit, f->unit).width : 0;
    const int32_t width = before + ink_of(type->font, name).width + after;
    int32_t x = from_side(w->form->name_at.side, (int32_t)w->place.x + w->form->name_at.x, width);

    if (symbol != NULL) {
        draw_icon(fb, x, middle, symbol, INK_PRIMARY);
    }
    x = draw_text(fb, x + before, baseline, type->font, name, INK_PRIMARY);
    if (f->unit[0] != '\0') {
        x = draw_text(fb, x + type->gap, baseline, type->unit, f->unit, INK_HOME_UNIT);
    }
    if (f->mark != VM_MARK_NONE) {
        const icon_t *mark = &type->mark[f->mark];
        draw_icon(fb, x + type->gap, middle, mark, INK_PRIMARY);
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
        draw_icon(fb, from_side(at->side, x, state->width),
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
    draw_icon(fb, name_end + DOT_AFTER_NAME - (int32_t)home_icons.dot.width / 2, middle,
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
    const int32_t letters = (type->font != NULL) ? ink_of(type->font, f->word).width : 0;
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
        draw_icon(fb, x + pad, middle, face, gray);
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

bool screen_home_on_title(uint16_t x, uint16_t y)
{
    return x < SCREEN_HOME_TITLE_TARGET_W && y < SCREEN_HOME_BAR_H;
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
