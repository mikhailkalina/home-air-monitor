// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_home.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "text/text_append.h"
#include "ui/gfx.h"
#include "ui/ink.h"

// --- layout ----------------------------------------------------------------
//
// Vertical positions are baselines, in panel pixels: the bar's and the
// footer's from the top of the frame, a widget's from the top of its place.
// Each sits where the tallest and deepest glyphs of the strings that line can
// show (view_model.h) clear the line above and below by at least 7px; the
// comments give the extents, measured off theme_ordinary's fonts.

#define BAR_BASELINE 44  // 40px: 30 above, 8 below ("Battery")

#define HEAD_NAME_BASELINE 43     // 40px "CO2 ppm": 30 above, 8 below
#define HEAD_NUMBER_BASELINE 183  // 160px: 119 above, 14 below ("n/a")
#define HEAD_GAP 14

#define WORD_FRAME_Y 71
#define WORD_FRAME_H 112
#define WORD_CAP 35  // 48px "Very poor": 35 above the baseline

#define CELL_NAME_BASELINE 37     // 32px: 24 above, 7 below
#define CELL_NUMBER_BASELINE 119  // 72px: 53 above, 7 below ("n/a")
#define CELL_NOTE_BASELINE 165    // the 32px line under the number, and the mark beside it

#define FOOT_BASELINE 506  // 40px: 30 above, 8 below
#define FOOT_BOX_ABOVE 40  // the error box around the footer's status text
#define FOOT_BOX_BELOW 16

#define MARK_GAP 12
// The marks are small bitmaps, expanded to sit beside text of 32 and 40px.
#define MARK_SCALE 2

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

// A horizontal rule across the width inside the margins.
static void draw_rule(const canvas_t *c, int32_t y)
{
    fill(c, SCREEN_HOME_MARGIN, y, (int32_t)c->fb->width - 2 * SCREEN_HOME_MARGIN,
         SCREEN_HOME_RULE_PX, c->theme->ink.quiet);
}

// gfx_blit_glyph1bpp() draws at the bitmap's own size, so a mark that has to
// hold its own beside large text is expanded here, one source pixel to a
// block of MARK_SCALE.
static void blit_mark(const canvas_t *c, int32_t x, int32_t y, const icon_t *mark, uint8_t gray)
{
    const int32_t row_bytes = ((int32_t)mark->width + 7) / 8;
    for (int32_t row = 0; row < (int32_t)mark->height; ++row) {
        for (int32_t col = 0; col < (int32_t)mark->width; ++col) {
            const uint8_t byte = mark->bits[row * row_bytes + (col >> 3)];
            if ((byte & (uint8_t)(0x80u >> (col & 7))) != 0u) {
                fill(c, x + col * MARK_SCALE, y + row * MARK_SCALE, MARK_SCALE, MARK_SCALE, gray);
            }
        }
    }
}

// The side of the place that a mark takes: a theme's are all of one size.
static int32_t mark_px(const theme_t *theme)
{
    return (int32_t)theme->mark[VM_MARK_STALE].width * MARK_SCALE;
}

// The mark of `f`, standing on `baseline`; nothing for VM_MARK_NONE.
static void draw_mark(const canvas_t *c, int32_t x, int32_t baseline, const vm_field_view_t *f)
{
    if (f->mark == VM_MARK_NONE) {
        return;
    }
    const icon_t *mark = &c->theme->mark[f->mark];
    const int32_t side = mark_px(c->theme);
    const int32_t y = baseline - side;
    if (f->mark == VM_MARK_ERROR) {
        // Inverted: a solid block with the cross knocked out of it, so an
        // error is the loudest thing on an otherwise light screen.
        fill(c, x, y, side, side, c->theme->ink.text);
        blit_mark(c, x, y, mark, c->theme->ink.paper);
        return;
    }
    blit_mark(c, x, y, mark, c->theme->ink.number[f->status]);
}

// --- the bar -----------------------------------------------------------------

// "Battery 87 %", "Battery ERR" when the gauge has no number to show, or
// "USB" on USB (view_model.h).
static void battery_text(char *dst, size_t cap, const view_model_t *vm)
{
    if (vm->on_usb) {
        (void)text_append_str(dst, cap, 0u, "USB");
        return;
    }
    size_t len = text_append_str(dst, cap, 0u, "Battery ");
    len = text_append_str(dst, cap, len, vm->battery.text);
    if (vm->battery.has_value) {
        (void)text_append_str(dst, cap, len, " %");
    }
}

// The place the bar keeps for the link's word: as wide as the widest word
// (view_model_link_text()), so that one word giving way to another moves
// nothing beside it -- moving text leaves its old place's pixels driven, and
// the panel keeps them (docs/adr/0021-measurement-accuracy-and-iaq-levels.md).
// None without telemetry, which no runtime change brings.
static int32_t link_slot_px(const font_t *font, const view_model_t *vm)
{
    if (!vm->link_slot) {
        return 0;
    }
    static const link_status_t k_worded[] = {LINK_ONLINE, LINK_NO_BROKER, LINK_NO_WIFI};
    int32_t widest = 0;
    for (size_t i = 0u; i < sizeof(k_worded) / sizeof(k_worded[0]); ++i) {
        const int32_t w = gfx_measure_text_ink(font, view_model_link_text(k_worded[i]));
        widest = (w > widest) ? w : widest;
    }
    return widest + MARK_GAP;
}

static void draw_status_bar(const canvas_t *c, const view_model_t *vm)
{
    const theme_inks_t *ink = &c->theme->ink;
    const font_t *font = c->theme->font.bar;
    const int32_t right = (int32_t)c->fb->width - SCREEN_HOME_MARGIN;

    draw_text(c, SCREEN_HOME_MARGIN, BAR_BASELINE, font, SCREEN_HOME_TITLE, ink->quiet);

    char battery[VM_TEXT_MAX + 16];
    battery_text(battery, sizeof(battery), vm);

    // Laid out right to left -- the link's place, battery mark, battery text
    // -- so that a battery value appearing or disappearing does not shift the
    // link's word, and the word changing does not shift the battery: either
    // would dirty a region that did not actually change. The word sits at the
    // right end of its place. The mark's place is kept without one.
    const int32_t link_x = right - gfx_measure_text_ink(font, vm->link_text);
    const int32_t mark_x = right - link_slot_px(font, vm) - mark_px(c->theme);
    const int32_t battery_x = mark_x - MARK_GAP - gfx_measure_text(font, battery);

    (void)draw_text(c, battery_x, BAR_BASELINE, font, battery, ink->number[vm->battery.status]);
    draw_mark(c, mark_x, BAR_BASELINE, &vm->battery);
    // Online is the claim made in full ink; the two ways of being offline are
    // a weaker one.
    (void)draw_text(c, link_x, BAR_BASELINE, font, vm->link_text,
                    (vm->link == LINK_ONLINE) ? ink->text : ink->faint);

    draw_rule(c, SCREEN_HOME_BAR_RULE_Y);
}

// Alone in its place, so that its coming and going drives its own pixels and nothing else.
static void draw_touch_sign(const canvas_t *c, const view_model_t *vm)
{
    if (vm->touch) {
        const icon_t *sign = &c->theme->touch;
        gfx_blit_glyph1bpp(c->fb, SCREEN_HOME_TOUCH_X, SCREEN_HOME_TOUCH_Y, sign->bits, sign->width,
                           sign->height, ink_in(c->fb, c->theme->ink.text));
    }
}

// --- the readings --------------------------------------------------------------

// The word for how good the air is, in a frame at the right end of `place`.
// A warning inverts it: the high-CO2 warning of docs/requirements.md 9.2 has
// to be legible across a room.
static void draw_framed_word(const canvas_t *c, const vm_field_view_t *f, const rect_t *place)
{
    const theme_inks_t *ink = &c->theme->ink;
    const font_t *font = c->theme->font.large_word;
    const int32_t x = (int32_t)place->x + (int32_t)place->w - SCREEN_HOME_WORD_W;
    const int32_t y = (int32_t)place->y + WORD_FRAME_Y;

    if (f->band_warns) {
        fill(c, x, y, SCREEN_HOME_WORD_W, WORD_FRAME_H, ink->text);
    } else {
        for (int32_t i = 0; i < SCREEN_HOME_RULE_PX; ++i) {
            gfx_rect(c->fb, x + i, y + i, SCREEN_HOME_WORD_W - 2 * i, WORD_FRAME_H - 2 * i,
                     ink_in(c->fb, ink->quiet));
        }
    }
    const int32_t text_w = gfx_measure_text(font, f->band);
    (void)draw_text(c, x + (SCREEN_HOME_WORD_W - text_w) / 2, y + (WORD_FRAME_H + WORD_CAP) / 2,
                    font, f->band, f->band_warns ? ink->paper : ink->text);
}

static void draw_headline(const canvas_t *c, const vm_field_view_t *f, const rect_t *place)
{
    const theme_inks_t *ink = &c->theme->ink;
    const theme_fonts_t *font = &c->theme->font;
    const int32_t name_y = (int32_t)place->y + HEAD_NAME_BASELINE;

    // The name, the unit and the mark on one line, each at a place that
    // never moves. The unit used to follow the reading, so every change in
    // its digit count -- 938 to 1002 -- moved it, and a partial refresh
    // drove the letters of each old position: the panel kept them, legible
    // on greys (docs/hardware/board_log.md, "Residue that survives full
    // refreshes"). The mark moved with it. Here nothing but the reading
    // changes when the reading does.
    int32_t x = draw_text(c, place->x, name_y, font->large_name, f->label, ink->quiet);
    x = draw_text(c, x + HEAD_GAP, name_y, font->large_name, f->unit, ink->quiet);
    draw_mark(c, x + MARK_GAP, name_y, f);

    (void)draw_text(c, place->x, (int32_t)place->y + HEAD_NUMBER_BASELINE, font->large_number,
                    f->text, ink->number[f->status]);
    if (f->band != NULL) {
        draw_framed_word(c, f, place);
    }
}

static void draw_cell(const canvas_t *c, const vm_field_view_t *f, const rect_t *place)
{
    const theme_inks_t *ink = &c->theme->ink;
    const theme_fonts_t *font = &c->theme->font;
    const int32_t x = place->x;
    const int32_t note_y = (int32_t)place->y + CELL_NOTE_BASELINE;

    (void)draw_text(c, x, (int32_t)place->y + CELL_NAME_BASELINE, font->name, f->label, ink->quiet);
    (void)draw_text(c, x, (int32_t)place->y + CELL_NUMBER_BASELINE, font->number, f->text,
                    ink->number[f->status]);

    // The unit under the number rather than after it: a quarter of the panel
    // holds the widest reading at 72px, not that and its unit. IAQ, without
    // one, has its word there.
    const char *note = (f->unit[0] == '\0' && f->band != NULL) ? f->band : f->unit;
    const int32_t mark_x =
        (note[0] == '\0') ? x : draw_text(c, x, note_y, font->name, note, ink->quiet) + MARK_GAP;
    draw_mark(c, mark_x, note_y, f);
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

// --- the footer ------------------------------------------------------------------

static void draw_footer(const canvas_t *c, const view_model_t *vm)
{
    const theme_inks_t *ink = &c->theme->ink;
    const font_t *font = c->theme->font.bar;
    const int32_t right = (int32_t)c->fb->width - SCREEN_HOME_MARGIN;

    draw_rule(c, SCREEN_HOME_FOOT_RULE_Y);

    // "updated 14:07": a time that stays true for as long as it is on the
    // glass (view_model.h), so nothing has to redraw it.
    const int32_t x = draw_text(c, SCREEN_HOME_MARGIN, FOOT_BASELINE, font, "updated ", ink->quiet);
    (void)draw_text(c, x, FOOT_BASELINE, font, vm->updated_text,
                    vm->has_updated ? ink->text : ink->number[VAL_UNAVAILABLE]);

    const int32_t status_w = gfx_measure_text_ink(font, vm->status_text);
    const int32_t status_x = right - status_w;

    if (vm->error_count > 0u) {
        // Knocked out, matching the error mark, so "2 sensor errors" cannot be
        // mistaken for the ordinary "all sensors OK" line. The box keeps the
        // margin: the text is inset from it by MARK_GAP.
        fill(c, status_x - 2 * MARK_GAP, FOOT_BASELINE - FOOT_BOX_ABOVE, status_w + 2 * MARK_GAP,
             FOOT_BOX_ABOVE + FOOT_BOX_BELOW, ink->text);
        (void)draw_text(c, status_x - MARK_GAP, FOOT_BASELINE, font, vm->status_text, ink->paper);
    } else {
        (void)draw_text(c, status_x, FOOT_BASELINE, font, vm->status_text, ink->quiet);
    }
}

void screen_home_render(framebuffer_t *fb, const view_model_t *vm, const home_layout_t *layout,
                        const theme_t *theme)
{
    const canvas_t c = {fb, theme};
    framebuffer_clear(fb, ink_in(fb, theme->ink.paper));

    draw_status_bar(&c, vm);
    draw_touch_sign(&c, vm);
    draw_readings(&c, vm, layout);
    draw_footer(&c, vm);
}
