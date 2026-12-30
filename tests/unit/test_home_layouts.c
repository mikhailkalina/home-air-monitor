// SPDX-License-Identifier: Apache-2.0
//
// What holds for the home screen in every style and every layout
// (docs/adr/0060-styles-and-layouts.md), whichever they are: each table is drawn, and what is
// checked is taken from the table itself.
//
//   - whatever a reading says -- its widest number in every unit, its stand-ins, each mark,
//     each word -- it says within its place, and no two places meet, nor a line and a place;
//   - the name, the number and the word keep apart from each other, so that a number that
//     gains a digit is never drawn over the old place of anything else;
//   - all that holds in every language (ui/language.h);
//   - a word is white on black where it warns, and nowhere else;
//   - every status and every mark can be told from the others, and what has no number has an icon;
//   a state's
//     icons are of one size, so that one gives way to another in its place;
//   - no text has a character that its typeface lacks;
//   - a reading changes nothing outside its place, and a digit nothing beside it.

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config/look.h"
#include "domain/air_quality.h"
#include "domain/civil_time.h"
#include "domain/measurement.h"
#include "frame/framebuffer.h"
#include "hac_test.h"
#include "text/utf8.h"
#include "ui/fonts/font.h"
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/home_icons.h"
#include "ui/home_layout.h"
#include "ui/ink.h"
#include "ui/language.h"
#include "ui/screen_home.h"
#include "ui/view_model.h"

#define PANEL_W 960
#define PANEL_H 540
#define NOW_MS 100000000u
#define DAY_MS 86400000u
#define SOURCE_ID 1u

// From a card's edge, and from the side of the frame.
#define CARD_PAD 12
#define CARDS_MARGIN 16
#define BOTTOM_MARGIN 12
// Between a name, a number and a word: one of the two.
#define PARTS_APART_ACROSS 7
#define PARTS_APART_DOWN 2

#define COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))

// A table, and one of its widgets, to be drawn in some language and units.
typedef struct {
    look_t look;
    const home_layout_t *layout;
    const home_widget_t *widget;
} drawn_t;

static framebuffer_t g_with;
static framebuffer_t g_without;

// "cards climate 3, english", for a failure.
static const char *name_of(const drawn_t *d)
{
    static char text[64];
    snprintf(text, sizeof(text), "%s %s %u, %s",
             look_option_name(LOOK_STYLE, d->look.chosen[LOOK_STYLE]),
             look_option_name(LOOK_LAYOUT, d->look.chosen[LOOK_LAYOUT]),
             (d->widget != NULL) ? (unsigned)d->widget->field : 0u,
             look_option_name(LOOK_LANGUAGE, d->look.chosen[LOOK_LANGUAGE]));
    return text;
}

static void check(bool ok, const char *what, const drawn_t *d, int line)
{
    hac_test_check(ok, what, name_of(d), line);
}

static void in_every_table(void (*check_table)(drawn_t *d))
{
    for (unsigned style = 0u; style < STYLE_COUNT; ++style) {
        for (unsigned layout = 0u; layout < LAYOUT_COUNT; ++layout) {
            drawn_t d = {.look = look_default()};
            d.look.chosen[LOOK_STYLE] = (uint8_t)style;
            d.look.chosen[LOOK_LAYOUT] = (uint8_t)layout;
            d.layout = home_layout_of(&d.look);
            HAC_CHECK(d.layout == &home_layouts[style][layout]);
            check_table(&d);
        }
    }
}

static air_reading_t ordinary(void)
{
    air_reading_t r;
    air_reading_init(&r);
    r.air.co2_ppm = measurement_ok(938.0f, NOW_MS, SOURCE_ID);
    r.air.temperature_c = measurement_ok(23.4f, NOW_MS, SOURCE_ID);
    r.air.humidity_rh = measurement_ok(45.0f, NOW_MS, SOURCE_ID);
    r.air.pressure_hpa = measurement_ok(1013.0f, NOW_MS, SOURCE_ID);
    r.air.iaq = measurement_ok(84.0f, NOW_MS, SOURCE_ID);
    r.link = LINK_ONLINE;
    return r;
}

static void build(view_model_t *vm, const air_reading_t *r, const look_t *look)
{
    const time_zone_t utc = time_zone_fixed(0);
    view_model_build(vm, r, NOW_MS, &utc, look);
}

static measurement_f32_t *measured(air_reading_t *r, vm_field_t field)
{
    static const quantity_t k_quantities[VM_FIELD_COUNT] = {
        [VM_FIELD_CO2] = QUANTITY_CO2,           [VM_FIELD_TEMPERATURE] = QUANTITY_TEMPERATURE,
        [VM_FIELD_HUMIDITY] = QUANTITY_HUMIDITY, [VM_FIELD_PRESSURE] = QUANTITY_PRESSURE,
        [VM_FIELD_IAQ] = QUANTITY_IAQ,
    };
    return &r->air.by_quantity[k_quantities[field]];
}

// The numbers that need the most room, or bring each word there is: the ends of what the
// sensors give (SCD4x: 40,000 ppm; BME68x: -40 C, 1100 hPa; BSEC: 500).
#define NUMBERS_MAX 5u
static const struct {
    float values[NUMBERS_MAX];
    size_t count;
} k_numbers[VM_FIELD_COUNT] = {
    [VM_FIELD_CO2] = {{40000.0f, 400.0f, 938.0f, 1500.0f, 8888.0f}, 5u},
    [VM_FIELD_TEMPERATURE] = {{-40.0f, 85.0f}, 2u},
    [VM_FIELD_HUMIDITY] = {{100.0f, 0.0f}, 2u},
    [VM_FIELD_PRESSURE] = {{1100.0f, 300.0f}, 2u},
    [VM_FIELD_IAQ] = {{50.0f, 100.0f, 150.0f, 200.0f, 500.0f}, 5u},
};

// --- a reading in its place -----------------------------------------------------------

static bool within(const rect_t *inner, const rect_t *outer)
{
    return inner->x >= outer->x && inner->y >= outer->y &&
           inner->x + inner->w <= outer->x + outer->w && inner->y + inner->h <= outer->y + outer->h;
}

// At least so far from each other, across or down.
static bool apart(const rect_t *a, const rect_t *b, int32_t across, int32_t down)
{
    return a->x + a->w + across <= b->x || b->x + b->w + across <= a->x ||
           a->y + a->h + down <= b->y || b->y + b->h + down <= a->y;
}

// Where a reading may draw: its place, or a card less its edge. Widened to whole bytes, for a
// difference comes in those, two pixels each.
static rect_t room_of(const drawn_t *d)
{
    rect_t r = d->widget->place;
    if (d->layout->cards) {
        r.x = (uint16_t)(r.x + CARD_PAD);
        r.w = (uint16_t)(r.w - 2 * CARD_PAD);
        r.y = (uint16_t)(r.y + CARD_PAD / 2);
        r.h = (uint16_t)(r.h - CARD_PAD);
    }
    const uint16_t left = r.x & 1u;
    r.x = (uint16_t)(r.x - left);
    r.w = (uint16_t)((r.w + left + 1u) & ~1u);
    return r;
}

static void without_a_name(vm_field_view_t *f)
{
    f->name = "";
    f->full_name = "";
    f->unit = "";
    f->mark = VM_MARK_NONE;
    f->quantity = QUANTITY_VOC_INDEX;  // which no screen shows, so it has no symbol
}

static void without_a_number(vm_field_view_t *f)
{
    f->text[0] = '\0';
    f->status = VAL_OK;  // which has no icon in the number's place
}

static void draw_with(const drawn_t *d, view_model_t *vm, const vm_field_view_t *a)
{
    vm->fields[d->widget->field] = *a;
    screen_home_render(&g_with, vm, &d->look);
}

// What is drawn with `b` in place of the widget's field and not on the screen drawn last by
// draw_with(), or the other way round.
static bool differs_with(const drawn_t *d, view_model_t *vm, const vm_field_view_t *b, rect_t *out)
{
    vm->fields[d->widget->field] = *b;
    screen_home_render(&g_without, vm, &d->look);
    return framebuffer_diff_dirty_rect(&g_with, &g_without, out);
}

static bool difference(const drawn_t *d, view_model_t *vm, const vm_field_view_t *a,
                       const vm_field_view_t *b, rect_t *out)
{
    draw_with(d, vm, a);
    return differs_with(d, vm, b, out);
}

// The name, the number and the word of `r`'s reading, each by what the screen has with it and
// has not without it: within the place, and none near another.
static void check_reading(const drawn_t *d, const air_reading_t *r)
{
    view_model_t vm;
    build(&vm, r, &d->look);
    const vm_field_view_t whole = vm.fields[d->widget->field];
    const rect_t room = room_of(d);
    vm_field_view_t no_word = whole;
    no_word.word = NULL;
    vm_field_view_t no_name = no_word;
    without_a_name(&no_name);
    vm_field_view_t no_number = no_word;
    without_a_number(&no_number);

    rect_t name;
    rect_t number;
    rect_t word;
    draw_with(d, &vm, &no_word);
    check(differs_with(d, &vm, &no_name, &name), "a name", d, __LINE__);
    check(differs_with(d, &vm, &no_number, &number), "a number", d, __LINE__);
    check(within(&name, &room), "the name in its place", d, __LINE__);
    check(within(&number, &room), "the number in its place", d, __LINE__);
    check(apart(&name, &number, PARTS_APART_ACROSS, PARTS_APART_DOWN), "name and number", d,
          __LINE__);
    if (whole.word == NULL) {
        return;
    }
    check(differs_with(d, &vm, &whole, &word), "a word", d, __LINE__);
    check(within(&word, &room), "the word in its place", d, __LINE__);
    check(apart(&word, &name, PARTS_APART_ACROSS, PARTS_APART_DOWN), "word and name", d, __LINE__);
    check(apart(&word, &number, PARTS_APART_ACROSS, PARTS_APART_DOWN), "word and number", d,
          __LINE__);
}

static void check_gas_resistance(const drawn_t *d)
{
    static const float k_ohm[] = {888000.0f, 8800000.0f, 88000000.0f};
    air_reading_t r = ordinary();
    r.air.iaq = measurement_unavailable();
    for (size_t i = 0u; i < COUNT_OF(k_ohm); ++i) {
        r.air.gas_resistance_ohm = measurement_ok(k_ohm[i], NOW_MS, SOURCE_ID);
        r.air.gas_resistance_ohm.status = VAL_STALE;  // its name with a mark after it
        check_reading(d, &r);
    }
}

static void check_widget(const drawn_t *d)
{
    const vm_field_t field = d->widget->field;
    air_reading_t r = ordinary();
    measurement_f32_t *m = measured(&r, field);
    for (size_t i = 0u; i < k_numbers[field].count; ++i) {
        *m = measurement_ok(k_numbers[field].values[i], NOW_MS, SOURCE_ID);
        check_reading(d, &r);
        m->status = VAL_STALE;  // with a mark, and every mark is of one size (below)
        check_reading(d, &r);
    }
    static const value_status_t k_without_a_number[] = {VAL_WARMUP, VAL_ERROR, VAL_UNAVAILABLE};
    for (size_t i = 0u; i < COUNT_OF(k_without_a_number); ++i) {
        *m = measurement_status(k_without_a_number[i], NOW_MS, SOURCE_ID);
        check_reading(d, &r);
    }
    if (field == VM_FIELD_IAQ) {  // or, without BSEC, the gas's resistance there
        check_gas_resistance(d);
    }
}

// In each of the units that its number can be in.
static void check_widget_in_every_unit(drawn_t *d)
{
    const vm_field_t field = d->widget->field;
    if (field != VM_FIELD_TEMPERATURE && field != VM_FIELD_PRESSURE) {
        check_widget(d);
        return;
    }
    const look_item_t item = (field == VM_FIELD_TEMPERATURE) ? LOOK_TEMPERATURE : LOOK_PRESSURE;
    for (uint8_t unit = 0u; unit < look_option_count(item); ++unit) {
        d->look.chosen[item] = unit;
        check_widget(d);
    }
}

static void check_every_widget(drawn_t *d)
{
    for (size_t i = 0u; i < d->layout->widget_count; ++i) {
        d->widget = &d->layout->widgets[i];
        check_widget_in_every_unit(d);
    }
}

static void check_every_widget_in_every_language(drawn_t *d)
{
    for (uint8_t language = 0u; language < LANGUAGE_COUNT; ++language) {
        d->look.chosen[LOOK_LANGUAGE] = language;
        check_every_widget(d);
    }
}

static void every_reading_keeps_to_its_place(void)
{
    in_every_table(check_every_widget_in_every_language);
}

// --- the tables ------------------------------------------------------------------------

// Whichever is chosen, no reading is lost by it, and none has a word that its form cannot say.
static void check_the_readings_it_has(drawn_t *d)
{
    const air_reading_t r = ordinary();
    const uint32_t all = home_layout_quantities(&home_layouts[0][0], &r.air);
    check(d->layout->widget_count == VM_FIELD_COUNT, "every reading once", d, __LINE__);
    check(home_layout_quantities(d->layout, &r.air) == all, "every reading", d, __LINE__);
    view_model_t vm;
    build(&vm, &r, &d->look);
    for (size_t i = 0u; i < d->layout->widget_count; ++i) {
        d->widget = &d->layout->widgets[i];
        const bool has_word = vm.fields[d->widget->field].word != NULL;
        check(!has_word || d->widget->form->word != NULL, "a form for a word", d, __LINE__);
    }
}

// A finger beside a reading is on it all the same: the nearest one, all over what is under the
// bar.
static void check_whose_a_finger_is(drawn_t *d)
{
    for (int32_t y = SCREEN_HOME_BAR_H; y < PANEL_H; y += 9) {
        for (int32_t x = 0; x < PANEL_W; x += 16) {
            const vm_field_t field = home_layout_field_at(d->layout, (uint16_t)x, (uint16_t)y);
            const rect_t spot = {.x = (uint16_t)x, .y = (uint16_t)y, .w = 1u, .h = 1u};
            const rect_t *its = NULL;
            bool on_another = false;
            for (size_t i = 0u; i < d->layout->widget_count; ++i) {
                const home_widget_t *w = &d->layout->widgets[i];
                its = (w->field == field) ? &w->place : its;
                on_another = on_another || (w->field != field && within(&spot, &w->place));
            }
            check(its != NULL && !on_another, "a finger on a reading", d, __LINE__);
            // None is farther than the space between two of them, or their margin.
            const rect_t about = {.x = (uint16_t)((x > 60) ? x - 60 : 0),
                                  .y = (uint16_t)((y > 60) ? y - 60 : 0),
                                  .w = 121u,
                                  .h = 121u};
            check(its == NULL || !apart(&about, its, 0, 0), "a finger near a reading", d, __LINE__);
        }
    }
}

static void a_finger_is_on_the_nearest_reading(void)
{
    in_every_table(check_whose_a_finger_is);
}

static void the_nearest_is_so_by_the_straight_line(void)
{
    static const home_widget_t k_widgets[] = {
        {.field = VM_FIELD_CO2, .place = {.x = 100u, .y = 140u, .w = 1u, .h = 1u}},
        {.field = VM_FIELD_PRESSURE, .place = {.x = 200u, .y = 200u, .w = 1u, .h = 1u}},
    };
    const home_layout_t two = {.widgets = k_widgets, .widget_count = 2u};
    // 70 from the first; 30 and 60 from the second, which add up to more and are 67.
    HAC_CHECK_EQ_INT(home_layout_field_at(&two, 170u, 140u), VM_FIELD_PRESSURE);
}

static void every_table_has_every_reading(void)
{
    in_every_table(check_the_readings_it_has);
}

static void check_the_places(drawn_t *d)
{
    const home_layout_t *layout = d->layout;
    const int32_t margin = layout->cards ? CARDS_MARGIN : SCREEN_HOME_MARGIN;
    const int32_t gap = layout->cards ? HOME_CARD_GAP : 1;
    const rect_t under_the_bar = {.x = (uint16_t)margin,
                                  .y = SCREEN_HOME_BAR_H,
                                  .w = (uint16_t)(PANEL_W - 2 * margin),
                                  .h = PANEL_H - BOTTOM_MARGIN - SCREEN_HOME_BAR_H};
    for (size_t i = 0u; i < layout->widget_count; ++i) {
        const rect_t *place = &layout->widgets[i].place;
        check(within(place, &under_the_bar), "a place under the bar", d, __LINE__);
        for (size_t j = i + 1u; j < layout->widget_count; ++j) {
            check(apart(place, &layout->widgets[j].place, gap, gap), "two places", d, __LINE__);
        }
        for (size_t j = 0u; j < layout->rule_count; ++j) {
            check(apart(place, &layout->rules[j], 1, 1), "a place and a line", d, __LINE__);
        }
    }
}

static void no_two_places_meet(void)
{
    in_every_table(check_the_places);
}

// How far the next card is from `r`'s right end, or from its lower one; the frame's end where
// there is none.
static int32_t to_the_next_card(const home_layout_t *layout, const rect_t *r, bool down)
{
    const int32_t end = down ? r->y + r->h : r->x + r->w;
    int32_t next = down ? PANEL_H : PANEL_W;
    for (size_t i = 0u; i < layout->widget_count; ++i) {
        const rect_t *o = &layout->widgets[i].place;
        const bool abreast = down ? (o->x < r->x + r->w && r->x < o->x + o->w)
                                  : (o->y < r->y + r->h && r->y < o->y + o->h);
        const int32_t begins = down ? o->y : o->x;
        next = (abreast && begins >= end && begins < next) ? begins : next;
    }
    return next - end;
}

static void check_even_gaps(const drawn_t *d, bool down)
{
    const rect_t *r = &d->widget->place;
    const int32_t gap = to_the_next_card(d->layout, r, down);
    const bool last = (down ? r->y + r->h : r->x + r->w) + gap == (down ? PANEL_H : PANEL_W);
    check(gap == (last ? CARDS_MARGIN : HOME_CARD_GAP), "an even gap", d, __LINE__);
}

// As far from the bar as from the frame's other three sides, one gap between any two, and what
// a card says as far from its top as from its bottom, at one distance from its left.
#define CARD_INSET_X 24
#define CARD_INSET_Y 28
static void check_the_cards_stand_evenly(drawn_t *d)
{
    int32_t left = PANEL_W;
    int32_t top = PANEL_H;
    for (size_t i = 0u; d->layout->cards && i < d->layout->widget_count; ++i) {
        d->widget = &d->layout->widgets[i];
        const rect_t *r = &d->widget->place;
        const home_form_t *form = d->widget->form;
        left = (r->x < left) ? r->x : left;
        top = (r->y < top) ? r->y : top;
        check_even_gaps(d, false);
        check_even_gaps(d, true);
        check(form->name_at.x == CARD_INSET_X && form->number_at.x == CARD_INSET_X, "from its left",
              d, __LINE__);
        check(form->name_at.y - form->name->font->cap_height == CARD_INSET_Y, "from its top", d,
              __LINE__);
        check(r->h - form->number_at.y == CARD_INSET_Y, "from its bottom", d, __LINE__);
        if (form->word_at.side == HOME_RIGHT) {
            check(r->w - form->word_at.x == CARD_INSET_X, "from its right", d, __LINE__);
        }
    }
    if (d->layout->cards) {
        check(left == CARDS_MARGIN && top == SCREEN_HOME_BAR_H + CARDS_MARGIN, "from the frame", d,
              __LINE__);
    }
}

static void the_cards_stand_evenly(void)
{
    in_every_table(check_the_cards_stand_evenly);
}

// --- icons and characters ------------------------------------------------------------------

// `icons` are there, of one size, and no two of them alike.
static void check_a_set(const icon_t *icons, size_t count, const char *what)
{
    for (size_t i = 0u; i < count; ++i) {
        hac_test_check(icons[i].bits != NULL, "it is there", what, __LINE__);
        hac_test_check(icons[i].width == icons[0].width && icons[i].height == icons[0].height,
                       "of one size", what, __LINE__);
        const size_t bytes = (((size_t)icons[i].width + 7u) / 8u) * icons[i].height;
        for (size_t j = 0u; j < i; ++j) {
            hac_test_check(memcmp(icons[i].bits, icons[j].bits, bytes) != 0, "unlike the others",
                           what, __LINE__);
        }
    }
}

// Those a form draws with, whichever they are.
static void check_the_icons_of(const home_form_t *form)
{
    const icon_t states[] = {form->state[VAL_UNAVAILABLE], form->state[VAL_WARMUP],
                             form->state[VAL_ERROR]};
    check_a_set(states, COUNT_OF(states), "what stands for a number");
    check_a_set(&form->name->mark[VM_MARK_NONE + 1u], VM_MARK_COUNT - 1u, "marks");
    if (form->name->symbol != NULL) {
        const icon_t *symbol = form->name->symbol;
        const icon_t symbols[] = {symbol[QUANTITY_CO2],      symbol[QUANTITY_TEMPERATURE],
                                  symbol[QUANTITY_HUMIDITY], symbol[QUANTITY_PRESSURE],
                                  symbol[QUANTITY_IAQ],      symbol[QUANTITY_GAS_RESISTANCE]};
        check_a_set(symbols, COUNT_OF(symbols), "symbols");
    }
    if (form->word != NULL && form->word->face != NULL) {
        check_a_set(&form->word->face[AIR_LEVEL_UNKNOWN + 1], AIR_LEVEL_COUNT - 1u, "faces");
    }
}

static void check_the_icons(drawn_t *d)
{
    for (size_t i = 0u; i < d->layout->widget_count; ++i) {
        check_the_icons_of(d->layout->widgets[i].form);
    }
}

static void every_state_has_its_icon(void)
{
    in_every_table(check_the_icons);
    const home_icons_t *icon = &home_icons;
    check_a_set(&icon->usb[USB_LINK_NONE + 1u], USB_LINK_COUNT - 1u, "USB's");
    HAC_CHECK(icon->touch[TOUCH_WORKS].bits != NULL && icon->touch[TOUCH_FAILED].bits != NULL);
    HAC_CHECK(icon->cloud.bits != NULL);
    check_a_set(&icon->broker[VM_BROKER_UNKNOWN + 1u], VM_BROKER_COUNT - 1u, "the broker's");
    check_a_set(&icon->wifi[VM_WIFI_UNKNOWN + 1u], VM_WIFI_COUNT - 1u, "Wi-Fi's");
    check_a_set(&icon->charge[1], BATTERY_BARS, "a battery's charge");
    HAC_CHECK(icon->battery.bits != NULL && icon->bolt.bits != NULL);
    HAC_CHECK(icon->no_charge.bits != NULL && icon->updated.bits != NULL);
    HAC_CHECK(icon->menu.bits != NULL && icon->house.bits != NULL && icon->dot.bits != NULL);
}

// By the number's ink, or by what stands for it, alone: the marks are left out.
static void check_every_status_is_seen(drawn_t *d)
{
    for (size_t i = 0u; i < d->layout->widget_count; ++i) {
        d->widget = &d->layout->widgets[i];
        vm_field_view_t views[VAL_STATUS_COUNT];
        view_model_t vm;
        for (unsigned s = 0u; s < VAL_STATUS_COUNT; ++s) {
            air_reading_t r = ordinary();
            measured(&r, d->widget->field)->status = (value_status_t)s;
            build(&vm, &r, &d->look);
            views[s] = vm.fields[d->widget->field];
            views[s].mark = VM_MARK_NONE;
            for (unsigned other = 0u; other < s; ++other) {
                rect_t changed;
                check(difference(d, &vm, &views[s], &views[other], &changed), "a status", d,
                      __LINE__);
            }
        }
    }
}

static void every_status_is_seen(void)
{
    in_every_table(check_every_status_is_seen);
}

// A clock is an old number, a question mark a scale not calibrated yet, and neither is a
// fresh one: with the number and its ink the same.
static void check_every_mark_is_seen(drawn_t *d)
{
    const air_reading_t r = ordinary();
    view_model_t vm;
    build(&vm, &r, &d->look);
    for (size_t i = 0u; i < d->layout->widget_count; ++i) {
        d->widget = &d->layout->widgets[i];
        vm_field_view_t views[VM_MARK_COUNT];
        for (unsigned mark = 0u; mark < VM_MARK_COUNT; ++mark) {
            views[mark] = vm.fields[d->widget->field];
            views[mark].mark = (vm_mark_t)mark;
            for (unsigned other = 0u; other < mark; ++other) {
                rect_t changed;
                check(difference(d, &vm, &views[mark], &views[other], &changed), "a mark", d,
                      __LINE__);
            }
        }
    }
}

static void every_mark_is_seen(void)
{
    in_every_table(check_every_mark_is_seen);
}

// How much of `r` is black, in hundredths, on the screen drawn first.
static uint32_t black_of(const rect_t *r)
{
    uint32_t black = 0u;
    for (int32_t y = r->y; y < r->y + r->h; ++y) {
        for (int32_t x = r->x; x < r->x + r->w; ++x) {
            black += (framebuffer_get_pixel(&g_with, x, y) == INK_PRIMARY) ? 1u : 0u;
        }
    }
    return black * 100u / ((uint32_t)r->w * r->h);
}

// From "Poor" on a word is white on black, and before that black on the paper.
static void check_the_plates(drawn_t *d)
{
    for (size_t i = 0u; i < d->layout->widget_count; ++i) {
        d->widget = &d->layout->widgets[i];
        for (size_t n = 0u; n < k_numbers[d->widget->field].count; ++n) {
            air_reading_t r = ordinary();
            measured(&r, d->widget->field)->value = k_numbers[d->widget->field].values[n];
            view_model_t vm;
            build(&vm, &r, &d->look);
            const vm_field_view_t whole = vm.fields[d->widget->field];
            if (whole.word == NULL) {
                continue;
            }
            vm_field_view_t no_word = whole;
            no_word.word = NULL;
            rect_t word;
            check(difference(d, &vm, &whole, &no_word, &word), "a word", d, __LINE__);
            const uint32_t black = black_of(&word);
            check(whole.level >= AIR_LEVEL_POOR ? black > 50u : (black > 0u && black < 50u),
                  whole.word, d, __LINE__);
        }
    }
}

static void a_warning_alone_is_white_on_black(void)
{
    in_every_table(check_the_plates);
}

static void check_glyphs(const font_t *font, const char *text)
{
    const char *p = text;
    for (uint32_t c = utf8_next(&p); c != 0u; c = utf8_next(&p)) {
        hac_test_check(font_glyph(font, c) != NULL, text, font->name, __LINE__);
    }
}

static void check_the_glyphs_of(const drawn_t *d, const air_reading_t *r)
{
    view_model_t vm;
    build(&vm, r, &d->look);
    for (size_t i = 0u; i < d->layout->widget_count; ++i) {
        const home_form_t *form = d->layout->widgets[i].form;
        const vm_field_view_t *f = &vm.fields[d->layout->widgets[i].field];
        check_glyphs(form->name->font, form->in_full ? f->full_name : f->name);
        check_glyphs(form->name->unit, f->unit);
        check_glyphs(form->number, f->text);
        const font_t *letters = (form->word != NULL) ? form->word->font : NULL;
        if (letters != NULL && f->word != NULL) {
            check_glyphs(letters, f->word);
        }
    }
    check_glyphs(&font_roboto_percent_28, vm.signs.battery.percent);
    check_glyphs(&font_roboto_time_40, vm.updated_text);
    check_glyphs(&font_roboto_seconds_28, vm.updated_seconds);
}

// In each unit of temperature, and beside it one of pressure.
static void check_the_glyphs_in_every_unit(drawn_t *d, const air_reading_t *r)
{
    for (uint8_t unit = 0u; unit < PRESSURE_UNIT_COUNT; ++unit) {
        d->look.chosen[LOOK_TEMPERATURE] = unit % TEMPERATURE_UNIT_COUNT;
        d->look.chosen[LOOK_PRESSURE] = unit;
        check_the_glyphs_of(d, r);
    }
}

// The numbers above, which bring every word, a name's every unit, a date, and what a number
// out of all bounds becomes.
static void check_the_characters(drawn_t *d)
{
    for (size_t i = 0u; i < NUMBERS_MAX; ++i) {
        air_reading_t r = ordinary();
        for (size_t field = 0u; field < (size_t)VM_FIELD_COUNT; ++field) {
            measured(&r, (vm_field_t)field)->value =
                k_numbers[field].values[i % k_numbers[field].count];
        }
        r.battery_percent = measurement_ok((float)(12345u >> i) / 124.0f, NOW_MS, SOURCE_ID);
        r.wall_time_ms = (i % 2u == 0u) ? 0u : NOW_MS;
        check_the_glyphs_in_every_unit(d, &r);
        for (size_t q = 0u; q < (size_t)QUANTITY_COUNT; ++q) {
            r.air.by_quantity[q].ts_ms = NOW_MS - DAY_MS;
        }
        check_the_glyphs_in_every_unit(d, &r);
    }
    static const float k_wild[] = {1e30f, -1e30f, NAN, 5000.0f, 5e6f};
    for (size_t i = 0u; i < COUNT_OF(k_wild); ++i) {
        air_reading_t r = ordinary();
        r.air.co2_ppm.value = k_wild[i];
        r.air.temperature_c.value = k_wild[i];
        r.air.humidity_rh.value = k_wild[i];
        r.air.pressure_hpa.value = k_wild[i];
        r.air.iaq = measurement_unavailable();
        r.air.gas_resistance_ohm = measurement_ok(1.0f, NOW_MS, SOURCE_ID);
        r.air.gas_resistance_ohm.value = k_wild[i];
        check_the_glyphs_in_every_unit(d, &r);
    }
}

static void check_the_characters_in_every_language(drawn_t *d)
{
    for (uint8_t language = 0u; language < LANGUAGE_COUNT; ++language) {
        d->look.chosen[LOOK_LANGUAGE] = language;
        check_the_characters(d);
    }
}

static void no_text_lacks_a_character(void)
{
    in_every_table(check_the_characters_in_every_language);
}

// --- a change on the glass --------------------------------------------------------------

// CO2 from "Good" to "Poor!", whatever is large: only CO2's place changes.
static void check_the_word_stands_with_its_quantity(drawn_t *d)
{
    air_reading_t r = ordinary();
    view_model_t vm;
    r.air.co2_ppm.value = 600.0f;
    build(&vm, &r, &d->look);
    screen_home_render(&g_with, &vm, &d->look);
    r.air.co2_ppm.value = 2400.0f;
    build(&vm, &r, &d->look);
    screen_home_render(&g_without, &vm, &d->look);

    rect_t changed;
    check(framebuffer_diff_dirty_rect(&g_with, &g_without, &changed), "a word", d, __LINE__);
    for (size_t i = 0u; i < d->layout->widget_count; ++i) {
        d->widget = &d->layout->widgets[i];
        const rect_t room = room_of(d);
        if (d->widget->field == VM_FIELD_CO2) {
            check(within(&changed, &room), "in CO2's place", d, __LINE__);
        }
    }
}

static void the_word_stands_with_its_own_quantity(void)
{
    in_every_table(check_the_word_stands_with_its_quantity);
}

// One digit for another, at the number's end where a number set by its own ink would move:
// nothing beside that digit is driven.
static void check_a_digit_moves_nothing(drawn_t *d)
{
    static const float k_ends[VM_FIELD_COUNT] = {
        [VM_FIELD_CO2] = 930.0f,         // from here on by ones
        [VM_FIELD_TEMPERATURE] = 23.0f,  // ... by tenths
        [VM_FIELD_HUMIDITY] = 40.0f,    [VM_FIELD_PRESSURE] = 1010.0f, [VM_FIELD_IAQ] = 80.0f,
    };
    for (size_t i = 0u; i < d->layout->widget_count; ++i) {
        d->widget = &d->layout->widgets[i];
        const vm_field_t field = d->widget->field;
        const float step = (field == VM_FIELD_TEMPERATURE) ? 0.1f : 1.0f;
        const int32_t digit = font_glyph(d->widget->form->number, '0')->x_advance;
        vm_field_view_t views[10];
        view_model_t vm;
        for (unsigned n = 0u; n < COUNT_OF(views); ++n) {
            air_reading_t r = ordinary();
            measured(&r, field)->value = k_ends[field] + (float)n * step;
            build(&vm, &r, &d->look);
            views[n] = vm.fields[field];
        }
        for (unsigned n = 1u; n < COUNT_OF(views); ++n) {
            rect_t changed;
            check(difference(d, &vm, &views[n], &views[n - 1u], &changed), "a digit", d, __LINE__);
            check(changed.w <= digit + 2, "nothing beside the digit", d, __LINE__);
        }
    }
}

static void a_digit_moves_nothing_beside_it(void)
{
    in_every_table(check_a_digit_moves_nothing);
}

// A buffer smaller than the frame that a layout is made for shows a part of it.
static void check_a_part(drawn_t *d)
{
    static uint8_t pixels[100u * 120u];
    memset(pixels, 0xA5, sizeof(pixels));
    framebuffer_t small;
    framebuffer_init(&small, pixels, sizeof(pixels) / 2u, 100, 120, PIXFMT_GRAY4);
    view_model_t vm;
    const air_reading_t r = ordinary();
    build(&vm, &r, &d->look);
    screen_home_render(&small, &vm, &d->look);
    check(framebuffer_get_pixel(&small, 0, 0) == INK_BACKGROUND, "the paper", d, __LINE__);
    bool untouched = true;
    for (size_t i = sizeof(pixels) / 2u; i < sizeof(pixels); ++i) {
        untouched = untouched && pixels[i] == 0xA5;
    }
    check(untouched, "nothing past the buffer", d, __LINE__);
}

static void a_smaller_buffer_shows_a_part(void)
{
    in_every_table(check_a_part);
}

static bool allocate(framebuffer_t *fb)
{
    const size_t size = framebuffer_required_size(PANEL_W, PANEL_H, PIXFMT_GRAY4);
    uint8_t *pixels = malloc(size);
    if (pixels == NULL) {
        return false;
    }
    framebuffer_init(fb, pixels, size, PANEL_W, PANEL_H, PIXFMT_GRAY4);
    return true;
}

int main(void)
{
    if (!allocate(&g_with) || !allocate(&g_without)) {
        return 1;
    }
    HAC_RUN(every_reading_keeps_to_its_place);
    HAC_RUN(every_table_has_every_reading);
    HAC_RUN(a_finger_is_on_the_nearest_reading);
    HAC_RUN(the_nearest_is_so_by_the_straight_line);
    HAC_RUN(no_two_places_meet);
    HAC_RUN(the_cards_stand_evenly);
    HAC_RUN(every_status_is_seen);
    HAC_RUN(every_mark_is_seen);
    HAC_RUN(a_warning_alone_is_white_on_black);
    HAC_RUN(every_state_has_its_icon);
    HAC_RUN(no_text_lacks_a_character);
    HAC_RUN(the_word_stands_with_its_own_quantity);
    HAC_RUN(a_digit_moves_nothing_beside_it);
    HAC_RUN(a_smaller_buffer_shows_a_part);
    free(g_with.pixels);
    free(g_without.pixels);
    return hac_test_summary();
}
