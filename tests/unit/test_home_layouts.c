// SPDX-License-Identifier: Apache-2.0
//
// What holds for the home screen in every layout and every theme
// (docs/adr/0056-themes-and-layouts-are-tables.md), whichever they are: each is drawn, and
// what is checked is taken from its own tables.
//
//   - whatever a reading says -- its widest number, its stand-ins, each mark, each word --
//     it says within its place, and no two places meet, nor a rule and a place;
//   - every status can be told from the paper and from a fresh number, and what has no
//     number has an icon; a state's icons are of one size, so that one gives way to another
//     in its place;
//   - no text has a character that its typeface lacks;
//   - a reading changes nothing outside its place, so the word for how good the air is
//     stands with its own quantity whatever the headline is.

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "domain/civil_time.h"
#include "domain/measurement.h"
#include "frame/framebuffer.h"
#include "hac_test.h"
#include "text/utf8.h"
#include "ui/fonts/font.h"
#include "ui/home_layout.h"
#include "ui/screen_home.h"
#include "ui/theme.h"
#include "ui/view_model.h"

#define PANEL_W 960
#define PANEL_H 540
#define NOW_MS 100000000u
#define SOURCE_ID 1u

#define COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))

// Temperature as the headline and CO2 in a cell: what no layout of the product has yet, and
// what the word beside the headline once did not notice.
static const home_widget_t k_temperature_large_widgets[] = {
    {VM_FIELD_TEMPERATURE, HOME_HEADLINE, {.x = 20, .y = 61, .w = 920, .h = 232}},
    {VM_FIELD_IAQ, HOME_CELL, {.x = 264, .y = 312, .w = 204, .h = 210}},
    {VM_FIELD_CO2, HOME_CELL, {.x = 494, .y = 312, .w = 446, .h = 210}},
};
static const home_layout_t k_temperature_large = {
    .widgets = k_temperature_large_widgets,
    .widget_count = COUNT_OF(k_temperature_large_widgets),
};

typedef struct {
    const char *name;
    const home_layout_t *layout;
} named_layout_t;

static const named_layout_t k_layouts[] = {
    {"co2_large", &home_layout_co2_large},
    {"temperature_large, this test's", &k_temperature_large},
};

static const theme_t *const k_themes[] = {&theme_ordinary};

static framebuffer_t g_with;     // the reading as it is under test
static framebuffer_t g_without;  // the same screen, with nothing in the reading's place

static void render(framebuffer_t *fb, const view_model_t *vm, const home_layout_t *layout,
                   const theme_t *theme)
{
    screen_home_render(fb, vm, layout, theme);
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

static void build(view_model_t *vm, const air_reading_t *r)
{
    const time_zone_t utc = time_zone_fixed(0);
    view_model_build(vm, r, NOW_MS, &utc);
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

static bool within(const rect_t *inner, const rect_t *outer)
{
    return inner->x >= outer->x && inner->y >= outer->y &&
           inner->x + inner->w <= outer->x + outer->w && inner->y + inner->h <= outer->y + outer->h;
}

static bool apart(const rect_t *a, const rect_t *b)
{
    return a->x + a->w <= b->x || b->x + b->w <= a->x || a->y + a->h <= b->y || b->y + b->h <= a->y;
}

// The place widened to whole bytes: a difference comes in those, two pixels each.
static rect_t in_whole_bytes(rect_t r)
{
    const uint16_t left = r.x & 1u;
    r.x = (uint16_t)(r.x - left);
    r.w = (uint16_t)((r.w + left + 1u) & ~1u);
    return r;
}

// Draws `r` with `widget`'s reading and with another of the same quantity, and holds the
// difference to its place.
static void check_in_place(const char *what, const home_layout_t *layout, const theme_t *theme,
                           const home_widget_t *widget, const air_reading_t *r)
{
    view_model_t vm;
    build(&vm, r);
    render(&g_with, &vm, layout, theme);

    vm_field_view_t *f = &vm.fields[widget->field];
    f->name = "";
    f->unit = "";
    f->text[0] = '\0';
    f->status = VAL_OK;  // which has no icon in the number's place
    f->mark = VM_MARK_NONE;
    f->word = NULL;
    render(&g_without, &vm, layout, theme);

    rect_t drawn;
    hac_test_check(framebuffer_diff_dirty_rect(&g_with, &g_without, &drawn), "it is drawn", what,
                   __LINE__);
    const rect_t place = in_whole_bytes(widget->place);
    hac_test_check(within(&drawn, &place), "it is drawn within its place", what, __LINE__);
}

static void check_widget(const char *what, const home_layout_t *layout, const theme_t *theme,
                         const home_widget_t *widget)
{
    air_reading_t r = ordinary();
    measurement_f32_t *m = measured(&r, widget->field);
    for (size_t i = 0u; i < k_numbers[widget->field].count; ++i) {
        *m = measurement_ok(k_numbers[widget->field].values[i], NOW_MS, SOURCE_ID);
        check_in_place(what, layout, theme, widget, &r);
        m->accuracy = ACC_LOW;
        check_in_place(what, layout, theme, widget, &r);
        m->status = VAL_STALE;
        check_in_place(what, layout, theme, widget, &r);
    }
    static const value_status_t k_without_a_number[] = {VAL_WARMUP, VAL_ERROR, VAL_UNAVAILABLE};
    for (size_t i = 0u; i < COUNT_OF(k_without_a_number); ++i) {
        *m = measurement_status(k_without_a_number[i], NOW_MS, SOURCE_ID);
        check_in_place(what, layout, theme, widget, &r);
    }
    if (widget->field == VM_FIELD_IAQ) {  // or, without BSEC, the gas's resistance there
        static const float k_ohm[] = {888000.0f, 8800000.0f, 88000000.0f};
        *m = measurement_unavailable();
        for (size_t i = 0u; i < COUNT_OF(k_ohm); ++i) {
            r.air.gas_resistance_ohm = measurement_ok(k_ohm[i], NOW_MS, SOURCE_ID);
            r.air.gas_resistance_ohm.status = VAL_STALE;  // its name with a mark after it
            check_in_place(what, layout, theme, widget, &r);
        }
    }
}

static void every_reading_keeps_to_its_place(void)
{
    for (size_t l = 0u; l < COUNT_OF(k_layouts); ++l) {
        const home_layout_t *layout = k_layouts[l].layout;
        for (size_t t = 0u; t < COUNT_OF(k_themes); ++t) {
            for (size_t i = 0u; i < layout->widget_count; ++i) {
                check_widget(k_layouts[l].name, layout, k_themes[t], &layout->widgets[i]);
            }
        }
    }
}

static void no_two_places_meet(void)
{
    const rect_t under_the_bar = {.x = SCREEN_HOME_MARGIN,
                                  .y = SCREEN_HOME_BAR_RULE_Y + SCREEN_HOME_RULE_PX,
                                  .w = PANEL_W - 2 * SCREEN_HOME_MARGIN,
                                  .h = SCREEN_HOME_BOTTOM - SCREEN_HOME_BAR_RULE_Y -
                                       SCREEN_HOME_RULE_PX};
    for (size_t l = 0u; l < COUNT_OF(k_layouts); ++l) {
        const home_layout_t *layout = k_layouts[l].layout;
        for (size_t i = 0u; i < layout->widget_count; ++i) {
            const rect_t *place = &layout->widgets[i].place;
            hac_test_check(within(place, &under_the_bar), "under the bar", k_layouts[l].name,
                           __LINE__);
            for (size_t j = i + 1u; j < layout->widget_count; ++j) {
                hac_test_check(apart(place, &layout->widgets[j].place), "two places apart",
                               k_layouts[l].name, __LINE__);
            }
            for (size_t j = 0u; j < layout->rule_count; ++j) {
                hac_test_check(apart(place, &layout->rules[j]), "a place and a rule apart",
                               k_layouts[l].name, __LINE__);
            }
        }
    }
}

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

static void every_state_has_its_icon_in_every_theme(void)
{
    for (size_t t = 0u; t < COUNT_OF(k_themes); ++t) {
        const theme_icons_t *icon = k_themes[t]->icon;
        check_a_set(&icon->mark[VM_MARK_NONE + 1u], VM_MARK_COUNT - 1u, "marks");
        check_a_set(&icon->large_mark[VM_MARK_NONE + 1u], VM_MARK_COUNT - 1u, "large marks");
        const icon_t states[] = {icon->state[VAL_UNAVAILABLE], icon->state[VAL_WARMUP],
                                 icon->state[VAL_ERROR]};
        const icon_t large[] = {icon->large_state[VAL_UNAVAILABLE], icon->large_state[VAL_WARMUP],
                                icon->large_state[VAL_ERROR]};
        check_a_set(states, COUNT_OF(states), "what stands for a number");
        check_a_set(large, COUNT_OF(large), "what stands for a large number");
        check_a_set(&icon->usb[USB_LINK_NONE + 1u], USB_LINK_COUNT - 1u, "USB's");
        check_a_set(icon->touch, COUNT_OF(icon->touch), "touch");
        check_a_set(icon->broker, VM_BROKER_COUNT, "the broker's");
        check_a_set(icon->wifi, VM_WIFI_COUNT, "Wi-Fi's");
        check_a_set(&icon->charge[1], BATTERY_BARS, "a battery's charge");
        const icon_t over_the_battery[] = {icon->battery, icon->charge[1], icon->bolt,
                                           icon->no_charge};
        check_a_set(over_the_battery, COUNT_OF(over_the_battery), "over the battery's");
        HAC_CHECK(icon->updated.bits != NULL);
    }
}

static void every_status_is_seen_in_every_theme(void)
{
    for (size_t t = 0u; t < COUNT_OF(k_themes); ++t) {
        const theme_t *theme = k_themes[t];
        HAC_CHECK(theme->ink.text != theme->ink.paper);
        HAC_CHECK(theme->ink.quiet != theme->ink.paper);
        for (unsigned s = 0u; s < VAL_STATUS_COUNT; ++s) {
            HAC_CHECK(theme->ink.number[s] != theme->ink.paper);
        }
        HAC_CHECK(theme->ink.number[VAL_STALE] != theme->ink.number[VAL_OK]);
    }
}

static void check_glyphs(const font_t *font, const char *text)
{
    const char *p = text;
    for (uint32_t c = utf8_next(&p); c != 0u; c = utf8_next(&p)) {
        hac_test_check(font_glyph(font, c) != NULL, text, font->name, __LINE__);
    }
}

// Every text of a view in the typefaces that a theme may draw it with.
static void check_glyphs_of(const view_model_t *vm, const theme_fonts_t *font)
{
    for (size_t i = 0u; i < (size_t)VM_FIELD_COUNT; ++i) {
        const vm_field_view_t *f = &vm->fields[i];
        check_glyphs(font->name, f->name);
        check_glyphs(font->large_name, f->name);
        check_glyphs(font->name, f->unit);
        check_glyphs(font->large_name, f->unit);
        check_glyphs(font->number, f->text);
        check_glyphs(font->large_number, f->text);
        if (f->word != NULL) {
            check_glyphs(font->word, f->word);
            check_glyphs(font->large_word, f->word);
        }
    }
    check_glyphs(font->battery, vm->battery.percent);
    check_glyphs(font->bar, vm->updated_text);
    check_glyphs(font->bar, SCREEN_HOME_TITLE);
}

// The numbers above, a name's every unit, and what a number out of all bounds becomes.
static void no_text_lacks_a_character(void)
{
    for (size_t t = 0u; t < COUNT_OF(k_themes); ++t) {
        const theme_fonts_t *font = &k_themes[t]->font;
        for (size_t i = 0u; i < NUMBERS_MAX; ++i) {
            air_reading_t r = ordinary();
            for (size_t field = 0u; field < (size_t)VM_FIELD_COUNT; ++field) {
                measured(&r, (vm_field_t)field)->value =
                    k_numbers[field].values[i % k_numbers[field].count];
            }
            r.battery_percent = measurement_ok((float)(12345u >> i) / 124.0f, NOW_MS, SOURCE_ID);
            r.wall_time_ms = (i % 2u == 0u) ? 0u : NOW_MS;
            view_model_t vm;
            build(&vm, &r);
            check_glyphs_of(&vm, font);
        }
        static const float k_wild[] = {1e30f, -1e30f, NAN, 5000.0f, 5e6f};
        for (size_t i = 0u; i < COUNT_OF(k_wild); ++i) {
            air_reading_t r = ordinary();
            r.air.temperature_c.value = k_wild[i];
            r.air.iaq = measurement_unavailable();
            r.air.gas_resistance_ohm = measurement_ok(1.0f, NOW_MS, SOURCE_ID);
            r.air.gas_resistance_ohm.value = k_wild[i];
            view_model_t vm;
            build(&vm, &r);
            check_glyphs_of(&vm, font);
        }
        for (unsigned level = 1u; level < (unsigned)AIR_LEVEL_COUNT; ++level) {
            check_glyphs(font->word, view_model_word((air_level_t)level));
            check_glyphs(font->large_word, view_model_word((air_level_t)level));
        }
    }
}

// CO2 from "Good" to "Poor!" with temperature as the headline: only CO2's place changes.
static void the_word_stands_with_its_own_quantity(void)
{
    air_reading_t r = ordinary();
    view_model_t vm;
    r.air.co2_ppm.value = 600.0f;
    build(&vm, &r);
    render(&g_with, &vm, &k_temperature_large, &theme_ordinary);
    r.air.co2_ppm.value = 2400.0f;
    build(&vm, &r);
    render(&g_without, &vm, &k_temperature_large, &theme_ordinary);

    rect_t changed;
    HAC_CHECK(framebuffer_diff_dirty_rect(&g_with, &g_without, &changed));
    const rect_t place = in_whole_bytes(k_temperature_large_widgets[2].place);
    HAC_CHECK(within(&changed, &place));
}

// A buffer smaller than the frame that a layout is made for shows a part of it.
static void a_smaller_buffer_shows_a_part(void)
{
    static uint8_t pixels[100u * 120u];
    memset(pixels, 0xA5, sizeof(pixels));
    framebuffer_t small;
    framebuffer_init(&small, pixels, sizeof(pixels) / 2u, 100, 120, PIXFMT_GRAY4);
    view_model_t vm;
    const air_reading_t r = ordinary();
    build(&vm, &r);
    render(&small, &vm, &home_layout_co2_large, &theme_ordinary);
    HAC_CHECK_EQ_INT(framebuffer_get_pixel(&small, 0, 0), theme_ordinary.ink.paper);
    for (size_t i = sizeof(pixels) / 2u; i < sizeof(pixels); ++i) {
        if (pixels[i] != 0xA5) {
            HAC_CHECK(false);
            return;
        }
    }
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
    HAC_RUN(no_two_places_meet);
    HAC_RUN(every_status_is_seen_in_every_theme);
    HAC_RUN(every_state_has_its_icon_in_every_theme);
    HAC_RUN(no_text_lacks_a_character);
    HAC_RUN(the_word_stands_with_its_own_quantity);
    HAC_RUN(a_smaller_buffer_shows_a_part);
    free(g_with.pixels);
    free(g_without.pixels);
    return hac_test_summary();
}
