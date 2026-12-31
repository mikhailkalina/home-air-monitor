// SPDX-License-Identifier: Apache-2.0

#include "ui/home_picture.h"

#include <stdbool.h>
#include <stddef.h>

#include "ui/gfx.h"
#include "ui/icon.h"
#include "ui/ink.h"
#include "ui/screen_home.h"
#include "ui/view_model.h"

#define LINE_PX 2
#define PERCENT 100

typedef struct {
    framebuffer_t *fb;
    int32_t x;
    int32_t y;
    uint8_t ink;
    uint8_t paper;
} canvas_t;

// How high what is under the home screen's bar is.
static int32_t screen_h(const canvas_t *c)
{
    return (int32_t)c->fb->height - SCREEN_HOME_BAR_H;
}

static void fill(const canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h)
{
    gfx_fill_rect(c->fb, c->x + x, c->y + y, w, h, ink_in(c->fb, c->ink));
}

static void outline(const canvas_t *c, int32_t x, int32_t y, int32_t w, int32_t h, int32_t radius)
{
    const rect_t box = {(uint16_t)(c->x + x), (uint16_t)(c->y + y), (uint16_t)w, (uint16_t)h};
    gfx_round_box(c->fb, &box, radius, LINE_PX, ink_in(c->fb, c->ink), ink_in(c->fb, c->paper));
}

// --- the large one ---------------------------------------------------------------------

#define CARD_RADIUS 5
#define CARD_INSET 1      // on every side, so that two cards stand apart
#define LARGE_WIDGETS 2u  // a layout's first ones
#define STROKE_W 48       // of the room that a number has, in hundredths
#define STROKE_CAP 45     // ... and of its height
#define SYMBOL_SIDE 24

typedef struct {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
} edges_t;

static int32_t across(const canvas_t *c, int32_t screen_x)
{
    return screen_x * HOME_PICTURE_W / (int32_t)c->fb->width;
}

static int32_t down(const canvas_t *c, int32_t screen_y)
{
    return (screen_y - SCREEN_HOME_BAR_H) * HOME_PICTURE_H / screen_h(c);
}

static edges_t edges_of(const canvas_t *c, const rect_t *r)
{
    return (edges_t){.left = across(c, r->x),
                     .top = down(c, r->y),
                     .right = across(c, r->x + r->w),
                     .bottom = down(c, r->y + r->h)};
}

static void draw_symbol(const canvas_t *c, const home_widget_t *w, const edges_t *e)
{
    const icon_t *symbol = &home_icons.symbol_24[view_model_own_quantity(w->field)];
    const int32_t middle = across(c, w->place.x + w->place.w / 2);
    icon_draw(c->fb, c->x + middle - SYMBOL_SIDE / 2, c->y + (e->top + e->bottom) / 2, symbol,
              c->ink);
}

// A number as a stroke in the middle of its place.
static void draw_stroke(const canvas_t *c, const home_widget_t *w, const edges_t *e)
{
    const int32_t whole_w = e->right - e->left;
    const int32_t stroke_w = whole_w * STROKE_W / PERCENT;
    const int32_t cap = w->form->number->cap_height * HOME_PICTURE_H;
    const int32_t whole = screen_h(c) * PERCENT;
    const int32_t stroke_h = (cap * STROKE_CAP + whole / 2) / whole;
    fill(c, e->left + (whole_w - stroke_w) / 2, e->top + (e->bottom - e->top - stroke_h) / 2,
         stroke_w, stroke_h);
}

void home_picture_draw(framebuffer_t *fb, int32_t x, int32_t y, const home_layout_t *layout,
                       uint8_t ink, uint8_t paper)
{
    const canvas_t c = {fb, x, y, ink, paper};
    if (!layout->cards) {
        outline(&c, 0, 0, HOME_PICTURE_W, HOME_PICTURE_H, 0);
    }
    for (size_t i = 0u; i < layout->rule_count; ++i) {
        const rect_t *r = &layout->rules[i];
        const int32_t w = across(&c, r->w);
        const int32_t h = r->h * HOME_PICTURE_H / screen_h(&c);
        fill(&c, across(&c, r->x), down(&c, r->y), (w < LINE_PX) ? LINE_PX : w,
             (h < LINE_PX) ? LINE_PX : h);
    }
    for (size_t i = 0u; i < layout->widget_count; ++i) {
        const home_widget_t *w = &layout->widgets[i];
        const edges_t e = edges_of(&c, &w->place);
        if (layout->cards) {
            outline(&c, e.left + CARD_INSET, e.top + CARD_INSET, e.right - e.left - 2 * CARD_INSET,
                    e.bottom - e.top - 2 * CARD_INSET, CARD_RADIUS);
        }
        if (i < LARGE_WIDGETS) {
            draw_symbol(&c, w, &e);
        } else if (!layout->cards) {
            draw_stroke(&c, w, &e);
        }
    }
}

// --- the small one ---------------------------------------------------------------------

// A stroke in the middle of the room that each number has, as thick as it is large; in a list it is
// at the right. Cards are outlines alone: with a stroke in each they ran together.
#define SMALL_CARD_RADIUS 5
#define SMALL_CARD_GAP 2  // between two cards
#define SMALL_LIST_PAD 3  // from a list's stroke to the end of its line

typedef struct {
    canvas_t c;
    int32_t wall;  // of the frame around it, 0 without one
    int32_t gap;   // on the screen, between two places; here it is SMALL_CARD_GAP
} small_t;

static int32_t small_across(const small_t *s, int32_t screen_x)
{
    const int32_t room = HOME_PICTURE_SMALL_W - 2 * s->wall;
    const int32_t screen_w = s->c.fb->width;
    return s->wall + (screen_x * room + screen_w / 2) / screen_w;
}

static int32_t small_down(const small_t *s, int32_t screen_y)
{
    const int32_t room = HOME_PICTURE_SMALL_H - 2 * s->wall;
    const int32_t whole = screen_h(&s->c);
    return s->wall + ((screen_y - SCREEN_HOME_BAR_H) * room + whole / 2) / whole;
}

static edges_t small_edges_of(const small_t *s, const rect_t *r)
{
    return (edges_t){.left = small_across(s, r->x),
                     .top = small_down(s, r->y),
                     .right = small_across(s, r->x + r->w),
                     .bottom = small_down(s, r->y + r->h)};
}

// Two thirds of what a number of `font` is high: at its whole height it would fill its place.
static int32_t small_stroke_h(const small_t *s, const font_t *font)
{
    const int32_t whole = 3 * screen_h(&s->c);
    return (2 * font->cap_height * HOME_PICTURE_SMALL_H + whole / 2) / whole;
}

static void draw_small_stroke(const small_t *s, const home_widget_t *w)
{
    const edges_t e = small_edges_of(s, &w->place);
    const int32_t whole_w = e.right - e.left;
    const int32_t stroke_h = small_stroke_h(s, w->form->number);
    const int32_t top = e.top + (e.bottom - e.top) / 2 - stroke_h / 2;
    if (w->form->number_at.side == HOME_RIGHT) {
        const int32_t stroke_w = whole_w * 2 / 5;
        fill(&s->c, e.right - SMALL_LIST_PAD - stroke_w, top, stroke_w, stroke_h);
        return;
    }
    const int32_t stroke_w = whole_w * 3 / 5;
    fill(&s->c, e.left + (whole_w - stroke_w) / 2, top, stroke_w, stroke_h);
}

static void draw_small_card(const small_t *s, const home_widget_t *w)
{
    rect_t to_the_next = w->place;
    to_the_next.w = (uint16_t)(to_the_next.w + s->gap);
    to_the_next.h = (uint16_t)(to_the_next.h + s->gap);
    const edges_t e = small_edges_of(s, &to_the_next);
    outline(&s->c, e.left, e.top, e.right - e.left - SMALL_CARD_GAP,
            e.bottom - e.top - SMALL_CARD_GAP, SMALL_CARD_RADIUS);
}

// On the screen a line ends short of the next one; in little it has to meet it, or the frame.
// Lines that cross `r`'s own direction and stand across its way are what it can meet.
static rect_t to_its_neighbours(const small_t *s, const home_layout_t *layout, const rect_t *r)
{
    const framebuffer_t *fb = s->c.fb;
    const bool level = r->w > r->h;
    int32_t from = level ? 0 : SCREEN_HOME_BAR_H;
    int32_t to = level ? fb->width : fb->height;
    const int32_t middle = level ? r->x + r->w / 2 : r->y + r->h / 2;
    for (size_t i = 0u; i < layout->rule_count; ++i) {
        const rect_t *o = &layout->rules[i];
        const bool in_the_way = level ? (o->h > o->w && o->y <= r->y && r->y < o->y + o->h)
                                      : (o->w > o->h && o->x <= r->x && r->x < o->x + o->w);
        const int32_t at = level ? o->x : o->y;
        if (in_the_way && at < middle && at > from) {
            from = at;
        } else if (in_the_way && at > middle && at < to) {
            to = at;
        }
    }
    return level ? (rect_t){(uint16_t)from, r->y, (uint16_t)(to - from), r->h}
                 : (rect_t){r->x, (uint16_t)from, r->w, (uint16_t)(to - from)};
}

static void draw_small_rule(const small_t *s, const home_layout_t *layout, const rect_t *rule)
{
    const rect_t whole = to_its_neighbours(s, layout, rule);
    const edges_t e = small_edges_of(s, &whole);
    fill(&s->c, e.left, e.top, (e.right > e.left) ? e.right - e.left : 1,
         (e.bottom > e.top) ? e.bottom - e.top : 1);
}

void home_picture_draw_small(framebuffer_t *fb, int32_t x, int32_t y, const home_layout_t *layout,
                             uint8_t ink, uint8_t paper)
{
    const small_t s = {.c = {fb, x, y, ink, paper},
                       .wall = layout->cards ? 0 : LINE_PX,
                       .gap = layout->cards ? HOME_CARD_GAP : 0};
    if (!layout->cards) {
        outline(&s.c, 0, 0, HOME_PICTURE_SMALL_W, HOME_PICTURE_SMALL_H, 0);
    }
    for (size_t i = 0u; i < layout->rule_count; ++i) {
        draw_small_rule(&s, layout, &layout->rules[i]);
    }
    for (size_t i = 0u; i < layout->widget_count; ++i) {
        if (layout->cards) {
            draw_small_card(&s, &layout->widgets[i]);
        } else {
            draw_small_stroke(&s, &layout->widgets[i]);
        }
    }
}
