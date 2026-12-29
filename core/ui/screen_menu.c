// SPDX-License-Identifier: Apache-2.0

#include "ui/screen_menu.h"

#include <stdbool.h>
#include <stddef.h>

#include "ui/bar_signs.h"
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/home_icons.h"
#include "ui/home_layout.h"
#include "ui/ink.h"
#include "ui/language.h"
#include "ui/screen_home.h"
#include "ui/view_model.h"

#define ICON_SIDE 35  // the widest of the lines' pictures: the others are about its middle
// In a style's button: the middle of its letter, and its picture.
#define STYLE_LETTER_X 35
#define STYLE_PICTURE_X 63

typedef struct {
    const icon_t *icon;
    word_t label;
    menu_action_t action;  // MENU_CHOICE, or what the whole line is for
    look_item_t item;
} line_t;

static const line_t k_lines[] = {
    {&home_icons.layout, WORD_LAYOUT, MENU_CHOICE, LOOK_LAYOUT},
    {&home_icons.style, WORD_STYLE, MENU_CHOICE, LOOK_STYLE},
    {&home_icons.symbol_34[QUANTITY_TEMPERATURE], WORD_TEMPERATURE, MENU_CHOICE, LOOK_TEMPERATURE},
    {&home_icons.symbol_34[QUANTITY_PRESSURE], WORD_PRESSURE, MENU_CHOICE, LOOK_PRESSURE},
    {.icon = &home_icons.language, .label = WORD_LANGUAGE, .action = MENU_LANGUAGES},
    {.icon = &home_icons.diagnostics, .label = WORD_DIAGNOSTICS, .action = MENU_DIAGNOSTICS},
};
#define LINE_COUNT (sizeof(k_lines) / sizeof(k_lines[0]))

// --- what is under a finger --------------------------------------------------------

static int32_t option_x(uint8_t option)
{
    return SCREEN_MENU_OPTION_X + option * (SCREEN_MENU_OPTION_W + SCREEN_MENU_OPTION_GAP);
}

static menu_answer_t option_at(look_item_t item, int32_t x)
{
    const int32_t reach = SCREEN_MENU_OPTION_GAP / 2;
    for (uint8_t i = 0u; i < look_option_count(item); ++i) {
        const int32_t left = option_x(i);
        if (x >= left - reach && x <= left + SCREEN_MENU_OPTION_W + reach) {
            return (menu_answer_t){.action = MENU_CHOICE, .item = item, .option = i};
        }
    }
    return (menu_answer_t){.action = MENU_NOTHING};
}

menu_answer_t screen_menu_answer(uint16_t x, uint16_t y)
{
    if (menu_on_header(y)) {
        return (menu_answer_t){.action = MENU_BACK};
    }
    const size_t line = (size_t)(y - MENU_FIRST_LINE_Y) / MENU_LINE_H;
    if (line >= LINE_COUNT) {
        return (menu_answer_t){.action = MENU_NOTHING};
    }
    if (k_lines[line].action == MENU_CHOICE) {
        return option_at(k_lines[line].item, x);
    }
    return (menu_answer_t){.action = k_lines[line].action};
}

// --- drawing -------------------------------------------------------------------------

// A home screen in little, from its own table: what is under the bar, its lines or its cards,
// and a stroke in the middle of the room that each number has, as thick as it is large. In a
// list the number is at the right and a stroke for its name at the left.
#define PICTURE_W 66
#define PICTURE_H 40
#define PICTURE_LINE_PX 2
#define PICTURE_CARD_RADIUS 5
#define PICTURE_LIST_PAD 3  // from a list's strokes to the ends of its line
#define PICTURE_NAME_W 5
#define PICTURE_NAME_H 2

typedef struct {
    framebuffer_t *fb;
    int32_t x;
    int32_t y;
    int32_t wall;  // of the frame around it, 0 without one
    int32_t gap;   // on the screen, between two places; what is left of it here is a pixel
    uint8_t ink;
    uint8_t paper;
} picture_t;

static int32_t across(const picture_t *p, int32_t screen_x)
{
    const int32_t room = PICTURE_W - 2 * p->wall;
    return p->x + p->wall + (screen_x * room + p->fb->width / 2) / p->fb->width;
}

static int32_t down(const picture_t *p, int32_t screen_y)
{
    const int32_t room = PICTURE_H - 2 * p->wall;
    const int32_t screen_h = (int32_t)p->fb->height - SCREEN_HOME_BAR_H;
    return p->y + p->wall + ((screen_y - SCREEN_HOME_BAR_H) * room + screen_h / 2) / screen_h;
}

// A box with rounded corners, or square ones, in outline.
static void draw_box(const picture_t *p, const rect_t *box, int32_t radius)
{
    gfx_fill_round_rect(p->fb, box->x, box->y, box->w, box->h, radius, p->ink);
    const int32_t inner = (radius > PICTURE_LINE_PX) ? radius - PICTURE_LINE_PX : 0;
    gfx_fill_round_rect(p->fb, box->x + PICTURE_LINE_PX, box->y + PICTURE_LINE_PX,
                        box->w - 2 * PICTURE_LINE_PX, box->h - 2 * PICTURE_LINE_PX, inner,
                        p->paper);
}

static rect_t in_picture(const picture_t *p, const rect_t *r)
{
    const int32_t left = across(p, r->x);
    const int32_t top = down(p, r->y);
    return (rect_t){.x = (uint16_t)left,
                    .y = (uint16_t)top,
                    .w = (uint16_t)(across(p, r->x + r->w) - left),
                    .h = (uint16_t)(down(p, r->y + r->h) - top)};
}

static rect_t place_in_picture(const picture_t *p, const home_widget_t *w)
{
    if (p->gap == 0) {
        return in_picture(p, &w->place);
    }
    rect_t to_the_next = w->place;
    to_the_next.w = (uint16_t)(to_the_next.w + p->gap);
    to_the_next.h = (uint16_t)(to_the_next.h + p->gap);
    rect_t r = in_picture(p, &to_the_next);
    r.w = (uint16_t)(r.w - 1u);
    r.h = (uint16_t)(r.h - 1u);
    return r;
}

// Two thirds of what a number of `font` is high: at its whole height it would fill its card.
static int32_t stroke_of(const picture_t *p, const font_t *font)
{
    const int32_t screen_h = 3 * ((int32_t)p->fb->height - SCREEN_HOME_BAR_H);
    return (2 * font->cap_height * PICTURE_H + screen_h / 2) / screen_h;
}

static void draw_stroke(const picture_t *p, int32_t x, int32_t middle, int32_t w, int32_t h)
{
    gfx_fill_rect(p->fb, x, middle - h / 2, w, h, p->ink);
}

static void draw_strokes(const picture_t *p, const home_widget_t *w)
{
    const home_form_t *form = w->form;
    const rect_t place = place_in_picture(p, w);
    const int32_t h = stroke_of(p, form->number);
    const int32_t middle = place.y + place.h / 2;
    if (form->number_at.side == HOME_RIGHT) {
        const int32_t long_as = place.w * 2 / 5;
        draw_stroke(p, place.x + PICTURE_LIST_PAD, middle, PICTURE_NAME_W, PICTURE_NAME_H);
        draw_stroke(p, place.x + place.w - PICTURE_LIST_PAD - long_as, middle, long_as, h);
        return;
    }
    const int32_t long_as = place.w * 3 / 5;
    draw_stroke(p, place.x + (place.w - long_as) / 2, middle, long_as, h);
}

// On the screen a line ends short of the next one; in little it has to meet it, or the frame.
// Lines that cross `r`'s own direction and stand across its way are what it can meet.
static rect_t to_its_neighbours(const picture_t *p, const home_layout_t *layout, const rect_t *r)
{
    const bool level = r->w > r->h;
    int32_t from = level ? 0 : SCREEN_HOME_BAR_H;
    int32_t to = level ? p->fb->width : p->fb->height;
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

static void draw_picture(framebuffer_t *fb, int32_t x, int32_t y, const home_layout_t *layout,
                         uint8_t ink, uint8_t paper)
{
    const picture_t p = {.fb = fb,
                         .x = x,
                         .y = y,
                         .wall = layout->cards ? 0 : PICTURE_LINE_PX,
                         .gap = layout->cards ? HOME_CARD_GAP : 0,
                         .ink = ink,
                         .paper = paper};
    if (!layout->cards) {
        const rect_t frame = {(uint16_t)x, (uint16_t)y, PICTURE_W, PICTURE_H};
        draw_box(&p, &frame, 0);
    }
    for (size_t i = 0u; i < layout->rule_count; ++i) {
        const rect_t whole = to_its_neighbours(&p, layout, &layout->rules[i]);
        const rect_t r = in_picture(&p, &whole);
        gfx_fill_rect(fb, r.x, r.y, (r.w > 0u) ? r.w : 1, (r.h > 0u) ? r.h : 1, ink);
    }
    for (size_t i = 0u; i < layout->widget_count; ++i) {
        if (layout->cards) {
            const rect_t card = place_in_picture(&p, &layout->widgets[i]);
            draw_box(&p, &card, PICTURE_CARD_RADIUS);
        }
        draw_strokes(&p, &layout->widgets[i]);
    }
}

// What an option says. The styles are letters in every language: they have no names.
static const char *option_text(look_item_t item, uint8_t option, const language_t *language)
{
    static const word_t k_layouts[LAYOUT_COUNT] = {
        [LAYOUT_AIR] = WORD_AIR, [LAYOUT_CLIMATE] = WORD_CLIMATE};
    static const char *const k_styles[STYLE_COUNT] = {
        [STYLE_CARDS] = "A", [STYLE_LINES] = "B", [STYLE_LIST] = "C"};
    switch (item) {
        case LOOK_LAYOUT:
            return language->words[k_layouts[option]];
        case LOOK_STYLE:
            return k_styles[option];
        case LOOK_TEMPERATURE:
            return view_model_temperature_unit((temperature_unit_t)option);
        case LOOK_PRESSURE:
            return view_model_pressure_unit((pressure_unit_t)option, language);
        case LOOK_LANGUAGE:  // has a page of its own
        case LOOK_ITEM_COUNT:
        default:
            return "";
    }
}

static void draw_option(framebuffer_t *fb, int32_t line_y, look_item_t item, uint8_t option,
                        const look_t *look)
{
    const int32_t x = option_x(option);
    const menu_inks_t inks =
        menu_draw_button(fb, x, line_y, SCREEN_MENU_OPTION_W, look->chosen[item] == option);
    const int32_t middle = (item == LOOK_STYLE) ? STYLE_LETTER_X : SCREEN_MENU_OPTION_W / 2;
    menu_draw_button_text(fb, x + middle, line_y, option_text(item, option, language_of(look)),
                          inks.ink);
    if (item == LOOK_STYLE) {
        look_t drawn_so = *look;
        drawn_so.chosen[LOOK_STYLE] = option;
        draw_picture(fb, x + STYLE_PICTURE_X,
                     line_y + MENU_BUTTON_Y + (MENU_BUTTON_H - PICTURE_H) / 2,
                     home_layout_of(&drawn_so), inks.ink, inks.paper);
    }
}

static void draw_icon(framebuffer_t *fb, const icon_t *icon, int32_t line_y)
{
    gfx_blit_glyph1bpp(fb, MENU_MARGIN + (ICON_SIDE - icon->width) / 2,
                       line_y + (MENU_LINE_H - icon->height) / 2, icon->bits, icon->width,
                       icon->height, ink_in(fb, INK_PRIMARY));
}

static void draw_text(framebuffer_t *fb, int32_t x, int32_t line_y, const char *text)
{
    (void)gfx_draw_text(fb, x, line_y + MENU_BASELINE, &font_roboto_text_32, text,
                        ink_in(fb, INK_PRIMARY));
}

// What the line of the diagnostics says already, in thinner letters than a name's.
static void draw_version(framebuffer_t *fb, int32_t line_y, const char *caption,
                         const char *version)
{
    const font_t *font = &font_roboto_version_30;
    char whole[LANGUAGE_TEXT_MAX];
    char fits[LANGUAGE_TEXT_MAX];
    language_fill(whole, sizeof(whole), caption, version);
    gfx_fit_text(fits, sizeof(fits), font, whole, SCREEN_MENU_VERSION_W);
    (void)gfx_draw_text(fb, SCREEN_MENU_OPTION_X, line_y + MENU_BASELINE, font, fits,
                        ink_in(fb, INK_PRIMARY));
}

static void draw_line(framebuffer_t *fb, const line_t *line, int32_t y, const look_t *look,
                      const char *version)
{
    const language_t *language = language_of(look);
    draw_icon(fb, line->icon, y);
    draw_text(fb, SCREEN_MENU_NAME_X, y, language->words[line->label]);
    if (line->action == MENU_LANGUAGES) {
        // Where a line's options begin: the one that is chosen, as its own speakers call it.
        draw_text(fb, SCREEN_MENU_OPTION_X, y, language->name);
    }
    if (line->action == MENU_DIAGNOSTICS && version != NULL) {
        draw_version(fb, y, language->words[WORD_FIRMWARE], version);
    }
    if (line->action != MENU_CHOICE) {
        menu_draw_angle_on(fb, y);
        return;
    }
    for (uint8_t i = 0u; i < look_option_count(line->item); ++i) {
        draw_option(fb, y, line->item, i, look);
    }
}

void screen_menu_render(framebuffer_t *fb, const look_t *look, const vm_signs_t *signs,
                        const char *version)
{
    menu_draw_page(fb, language_of(look)->words[WORD_MENU]);
    bar_signs_draw(fb, signs);
    for (size_t i = 0u; i < LINE_COUNT; ++i) {
        const int32_t y = MENU_FIRST_LINE_Y + (int32_t)i * MENU_LINE_H;
        if (i > 0u) {
            gfx_hline(fb, MENU_MARGIN, y - 1, (int32_t)fb->width - 2 * MENU_MARGIN,
                      ink_in(fb, INK_SECONDARY));
        }
        draw_line(fb, &k_lines[i], y, look, version);
    }
}
