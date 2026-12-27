// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_home.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "ui/gfx.h"
#include "ui/ink.h"

// --- layout ----------------------------------------------------------------
//
// Vertical positions are baselines, in panel pixels: the bar's from the top of
// the frame, a widget's from the top of its place. Digits are 0.73 of their
// font's size above the baseline, and nothing below it.

#define BAR_BASELINE 44     // 40px: 30 above, 8 below
#define BAR_ICON_MIDDLE 29  // that of the digits beside them
#define UPDATED_Y 14
#define BATTERY_BASELINE 34   // of the percentage, in the battery's icon
#define BATTERY_CONTACT_PX 8  // the icon's right end, no room for digits: a gap, the contact
#define BATTERY_DIGIT_GAP 2   // more than the font has: where its full part may end

#define HEAD_NAME_BASELINE 45     // 40px: 30 above, 8 below
#define HEAD_NUMBER_BASELINE 211  // 200px: 146 above
#define WORD_FRAME_Y 82           // its middle that of the number
#define WORD_FRAME_H 112
#define WORD_FRAME_BASELINE 73  // 48px: 35 above, in the middle of the frame

#define CELL_NAME_BASELINE 47     // 32px: 24 above, 7 below
#define CELL_NUMBER_BASELINE 133  // 88px: 64 above
#define CELL_WORD_BASELINE 177    // 32px
#define WARNING_ABOVE 32          // the solid block behind a cell's word that warns
#define WARNING_BELOW 11
#define WARNING_LEFT 6
#define WARNING_RIGHT 9  // three more, for what a letter keeps free at its own left

#define MARK_GAP 10
#define MARK_BELOW 2  // a mark reaches this far under its name's baseline

// --- drawing in a theme ------------------------------------------------------

// Where everything below draws, and as what.
typedef struct {
    framebuffer_t *fb;
    const theme_t *theme;
} canvas_t;

static int32_t draw_text(const canvas_t *c, int32_t x, int32_t baseline, const font_t *font,
                         const char *text, uint8_t gray)
{
    return gfx_draw_text(c->fb, x, baseline, font, text, ink_in(c->fb, gray));
}

static void fill(const canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h, uint8_t gray)
{
    gfx_fill_rect(c->fb, x, y, w, h, ink_in(c->fb, gray));
}

static void draw_icon(const canvas_t *c, int32_t x, int32_t y, const icon_t *icon, uint8_t gray)
{
    gfx_blit_glyph1bpp(c->fb, x, y, icon->bits, icon->width, icon->height, ink_in(c->fb, gray));
}

// --- the bar -----------------------------------------------------------------

// The percentage, two strokes a pixel apart so that it holds its own beside the bars, or
// what stands in its place; `x` and `y` are the icon's corner.
static void draw_charge(const canvas_t *c, const vm_battery_t *battery, int32_t x, int32_t y,
                        uint8_t gray)
{
    const theme_icons_t *icon = c->theme->icon;
    if (battery->on_usb) {
        draw_icon(c, x, y, &icon->bolt, gray);
        return;
    }
    if (battery->percent[0] == '\0') {
        draw_icon(c, x, y, &icon->no_charge, gray);
        return;
    }
    const font_t *font = c->theme->font.battery;
    const int32_t gaps = ((int32_t)strlen(battery->percent) - 1) * BATTERY_DIGIT_GAP;
    const int32_t room = (int32_t)icon->battery.width - BATTERY_CONTACT_PX;
    int32_t digit_x = x + (room - gfx_measure_text(font, battery->percent) - gaps) / 2;
    for (const char *p = battery->percent; *p != '\0'; ++p) {
        const char digit[] = {*p, '\0'};
        for (int32_t stroke = 0; stroke < 2; ++stroke) {
            (void)draw_text(c, digit_x + stroke, y + BATTERY_BASELINE, font, digit, gray);
        }
        digit_x += gfx_measure_text(font, digit) + BATTERY_DIGIT_GAP;
    }
}

// What is said over the bars is black where the battery is empty and white where it is full.
static void draw_battery(const canvas_t *c, const vm_battery_t *battery, int32_t x, int32_t y)
{
    const theme_icons_t *icon = c->theme->icon;
    const icon_t *full = &icon->charge[battery->bars];
    draw_icon(c, x, y, &icon->battery, c->theme->ink.text);
    draw_charge(c, battery, x, y, c->theme->ink.text);
    gfx_swap_1bpp(c->fb, x, y, full->bits, full->width, full->height,
                  ink_in(c->fb, c->theme->ink.text), ink_in(c->fb, c->theme->ink.paper));
}

// Where an icon stands that ends at `*right`, which moves on to the next one's end.
static int32_t place_icon(const icon_t *icon, int32_t *right)
{
    const int32_t x = *right - (int32_t)icon->width;
    *right = x - SCREEN_HOME_ICON_GAP;
    return x;
}

static int32_t icon_y(const icon_t *icon)
{
    return BAR_ICON_MIDDLE - (int32_t)icon->height / 2;
}

// Each icon has its place, whatever it says and the others say, so that a change drives its
// own pixels and nothing else.
static void draw_bar(const canvas_t *c, const view_model_t *vm)
{
    const theme_inks_t *ink = &c->theme->ink;
    const theme_icons_t *icon = c->theme->icon;
    const font_t *font = c->theme->font.bar;

    draw_text(c, SCREEN_HOME_MARGIN, BAR_BASELINE, font, SCREEN_HOME_TITLE, ink->quiet);
    draw_icon(c, SCREEN_HOME_UPDATED_X, UPDATED_Y, &icon->updated, ink->quiet);
    draw_text(c, SCREEN_HOME_TIME_X, BAR_BASELINE, font, vm->updated_text, ink->text);

    int32_t right = (int32_t)c->fb->width - SCREEN_HOME_MARGIN;
    const icon_t *battery = &icon->battery;
    draw_battery(c, &vm->battery, place_icon(battery, &right), icon_y(battery));
    const icon_t *const signs[] = {&icon->wifi[vm->wifi], &icon->broker[vm->broker],
                                   &icon->touch[vm->touch], &icon->usb[vm->usb]};
    for (size_t i = 0u; i < sizeof(signs) / sizeof(signs[0]); ++i) {
        draw_icon(c, place_icon(signs[i], &right), icon_y(signs[i]), signs[i], ink->text);
    }

    fill(c, SCREEN_HOME_MARGIN, SCREEN_HOME_BAR_RULE_Y,
         (int32_t)c->fb->width - 2 * SCREEN_HOME_MARGIN, SCREEN_HOME_RULE_PX, ink->quiet);
}

// --- the readings --------------------------------------------------------------

// The name, the unit and the mark on one line, each at a place that never moves: a number
// that gains a digit moves nothing, whose old place a partial refresh would leave on the
// panel (docs/hardware/board_log.md, "Residue that survives full refreshes").
static void draw_name(const canvas_t *c, const vm_field_view_t *f, int32_t x, int32_t baseline,
                      const font_t *font, const icon_t marks[VM_MARK_COUNT])
{
    const theme_inks_t *ink = &c->theme->ink;
    x = draw_text(c, x, baseline, font, f->name, ink->quiet);
    if (f->unit[0] != '\0') {
        x = draw_text(c, x, baseline, font, " ", ink->quiet);
        x = draw_text(c, x, baseline, font, f->unit, ink->quiet);
    }
    if (f->mark != VM_MARK_NONE) {
        const icon_t *mark = &marks[f->mark];
        draw_icon(c, x + MARK_GAP, baseline + MARK_BELOW - (int32_t)mark->height, mark, ink->text);
    }
}

// The number, or the icon of why there is none.
static void draw_number(const canvas_t *c, const vm_field_view_t *f, int32_t x, int32_t baseline,
                        const font_t *font, const icon_t states[VAL_STATUS_COUNT])
{
    const uint8_t gray = c->theme->ink.number[f->status];
    if (f->text[0] != '\0') {
        (void)draw_text(c, x, baseline, font, f->text, gray);
        return;
    }
    const icon_t *state = &states[f->status];
    draw_icon(c, x, baseline - (int32_t)state->height, state, gray);
}

// The ink of a word that is no warning: its number's, for an old number says little of the
// air now.
static uint8_t word_ink(const canvas_t *c, const vm_field_view_t *f)
{
    return c->theme->ink.number[f->status];
}

// The word for how good the air is, in a frame at the right end of `place`.
// A warning inverts it: the high-CO2 warning of docs/requirements.md 9.2 has
// to be legible across a room.
static void draw_framed_word(const canvas_t *c, const vm_field_view_t *f, const rect_t *place)
{
    const theme_inks_t *ink = &c->theme->ink;
    const font_t *font = c->theme->font.large_word;
    const int32_t x = (int32_t)place->x + (int32_t)place->w - SCREEN_HOME_WORD_W;
    const int32_t y = (int32_t)place->y + WORD_FRAME_Y;

    fill(c, x, y, SCREEN_HOME_WORD_W, WORD_FRAME_H, f->warns ? ink->text : ink->quiet);
    if (!f->warns) {
        fill(c, x + SCREEN_HOME_RULE_PX, y + SCREEN_HOME_RULE_PX,
             SCREEN_HOME_WORD_W - 2 * SCREEN_HOME_RULE_PX, WORD_FRAME_H - 2 * SCREEN_HOME_RULE_PX,
             ink->paper);
    }
    const int32_t text_x = x + (SCREEN_HOME_WORD_W - gfx_measure_text_ink(font, f->word)) / 2;
    (void)draw_text(c, text_x, y + WORD_FRAME_BASELINE, font, f->word,
                    f->warns ? ink->paper : word_ink(c, f));
}

static void draw_headline(const canvas_t *c, const vm_field_view_t *f, const rect_t *place)
{
    const theme_fonts_t *font = &c->theme->font;
    const theme_icons_t *icon = c->theme->icon;
    draw_name(c, f, place->x, (int32_t)place->y + HEAD_NAME_BASELINE, font->large_name,
              icon->large_mark);
    draw_number(c, f, place->x, (int32_t)place->y + HEAD_NUMBER_BASELINE, font->large_number,
                icon->large_state);
    if (f->word != NULL) {
        draw_framed_word(c, f, place);
    }
}

// The word under a cell's number. A warning is knocked out of a solid block.
static void draw_word(const canvas_t *c, const vm_field_view_t *f, int32_t x, int32_t baseline)
{
    const theme_inks_t *ink = &c->theme->ink;
    const font_t *font = c->theme->font.word;
    if (!f->warns) {
        (void)draw_text(c, x, baseline, font, f->word, word_ink(c, f));
        return;
    }
    fill(c, x, baseline - WARNING_ABOVE,
         WARNING_LEFT + gfx_measure_text_ink(font, f->word) + WARNING_RIGHT,
         WARNING_ABOVE + WARNING_BELOW, ink->text);
    (void)draw_text(c, x + WARNING_LEFT, baseline, font, f->word, ink->paper);
}

static void draw_cell(const canvas_t *c, const vm_field_view_t *f, const rect_t *place)
{
    const theme_fonts_t *font = &c->theme->font;
    const theme_icons_t *icon = c->theme->icon;
    draw_name(c, f, place->x, (int32_t)place->y + CELL_NAME_BASELINE, font->name, icon->mark);
    draw_number(c, f, place->x, (int32_t)place->y + CELL_NUMBER_BASELINE, font->number,
                icon->state);
    if (f->word != NULL) {
        draw_word(c, f, place->x, (int32_t)place->y + CELL_WORD_BASELINE);
    }
}

static void draw_readings(const canvas_t *c, const view_model_t *vm, const home_layout_t *layout)
{
    for (size_t i = 0u; i < layout->rule_count; ++i) {
        const rect_t *r = &layout->rules[i];
        fill(c, r->x, r->y, r->w, r->h, c->theme->ink.quiet);
    }
    for (size_t i = 0u; i < layout->widget_count; ++i) {
        const home_widget_t *w = &layout->widgets[i];
        const vm_field_view_t *f = &vm->fields[w->field];
        if (w->kind == HOME_HEADLINE) {
            draw_headline(c, f, &w->place);
        } else {
            draw_cell(c, f, &w->place);
        }
    }
}

void screen_home_render(framebuffer_t *fb, const view_model_t *vm, const home_layout_t *layout,
                        const theme_t *theme)
{
    const canvas_t c = {fb, theme};
    framebuffer_clear(fb, ink_in(fb, theme->ink.paper));

    draw_bar(&c, vm);
    draw_readings(&c, vm, layout);
}
