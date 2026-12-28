// SPDX-License-Identifier: Apache-2.0
//
// The home screen sets every text as large as the widest thing it can say
// allows (screen_home.h). This holds the layouts and their bar to that: it renders
// the widest and deepest strings each field can show -- "40000" ppm, "-40.0" C, "1100"
// hPa or "29.92" inHg, an IAQ's words beside the question mark, the widest "HH:MM" and "DD.MM
// HH:MM" this font draws -- and what stands for a number, on the 960x540 panel, and checks by
// pixels that nothing reaches the margins, the word's frame, a separator or a rule, and that
// the bar's icons, its time and its title never meet. A larger font, a longer name or a moved
// baseline that would make two things touch fails here before it reaches the glass. That each
// reading keeps to its place is test_home_layouts.c's.
//
// The bar's icons (docs/adr/0057-the-home-screen-in-icons.md) each have their place: a
// change of one drives its own pixels and nothing else.
//
// The golden tests (tests/golden/) show what the screen looks like; this one
// says it still fits when the numbers are at their widest.

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "config/look.h"
#include "domain/civil_time.h"
#include "domain/measurement.h"
#include "frame/framebuffer.h"
#include "hac_test.h"
#include "ui/gfx.h"
#include "ui/home_layout.h"
#include "ui/ink.h"
#include "ui/screen_home.h"
#include "ui/theme.h"
#include "ui/view_model.h"

#define PANEL_W 960
#define PANEL_H 540

#define RENDER_TS_MS 100000000u
#define SOURCE_ID 1u

// Read with RENDER_TS_MS: 2026-10-16T11:07:42Z. Every reading here carries
// it, so the bar shows a time of day unless a case says otherwise.
#define RENDER_WALL_MS 1792148862000u

// What a text must keep clear of: the frame beside the CO2 reading, a rule
// above or below it, a separator at its left and at its right, another line.
#define HEAD_CLEARANCE 14
#define RULE_CLEARANCE 3
#define CELL_PAD 11
#define CELL_GAP 11
#define LINE_CLEARANCE 4
// ... and in the bar: the title from the arrow, the arrow from the time, the time from the
// icons.
#define TITLE_CLEARANCE 24
#define TIME_CLEARANCE 8
#define ICONS_CLEARANCE 24

#define COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))

static const theme_t *const k_theme = &theme_ordinary;

// The layout and the units that everything below is drawn in: every_look() goes through them.
static look_t g_look;

static uint8_t *g_pixels;
static framebuffer_t g_fb;
static time_zone_t g_zone;  // Vilnius, set in main()

// The time to draw in place of the one the reading gives, or NULL:
// how the widest time strings are put on the screen.
static const char *g_updated_text;

static void build(view_model_t *vm, const air_reading_t *r)
{
    view_model_build(vm, r, RENDER_TS_MS, &g_zone, &g_look);
    if (g_updated_text != NULL) {
        strncpy(vm->updated_text, g_updated_text, sizeof(vm->updated_text) - 1u);
        vm->updated_text[sizeof(vm->updated_text) - 1u] = '\0';
    }
}

static void render(const air_reading_t *r)
{
    view_model_t vm;
    build(&vm, r);
    screen_home_render(&g_fb, &vm, home_layout_of(&g_look), k_theme);
}

// Every layout with every unit of pressure, whose numbers differ most in width, and with each
// of temperature; `check` in each.
static void in_every_look(void (*check)(void))
{
    for (uint8_t layout = 0u; layout < LAYOUT_COUNT; ++layout) {
        for (uint8_t unit = 0u; unit < PRESSURE_UNIT_COUNT; ++unit) {
            g_look.chosen[LOOK_LAYOUT] = layout;
            g_look.chosen[LOOK_PRESSURE] = unit;
            g_look.chosen[LOOK_TEMPERATURE] = unit % TEMPERATURE_UNIT_COUNT;
            check();
        }
    }
    g_look = look_default();
}

static bool inked(int32_t x, int32_t y)
{
    return framebuffer_get_pixel(&g_fb, x, y) != INK_BACKGROUND;
}

// True when no pixel of the rectangle carries ink.
static bool clear(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    for (int32_t y = y0; y <= y1; ++y) {
        for (int32_t x = x0; x <= x1; ++x) {
            if (inked(x, y)) {
                return false;
            }
        }
    }
    return true;
}

// How many bands of inked rows the rectangle holds, apart by at least
// `min_gap` empty rows: lines of text that stay clear of each other count
// separately, lines that touch merge into one.
static int count_bands(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t min_gap)
{
    int bands = 0;
    int32_t empty = min_gap;
    for (int32_t y = y0; y <= y1; ++y) {
        if (clear(x0, y, x1, y)) {
            ++empty;
        } else {
            if (empty >= min_gap) {
                ++bands;
            }
            empty = 0;
        }
    }
    return bands;
}

// --- where things stand ---------------------------------------------------------

typedef enum {
    SIGN_BATTERY,
    SIGN_WIFI,
    SIGN_BROKER,
    SIGN_TOUCH,
    SIGN_USB,  // the one that need not be there
    SIGN_COUNT
} sign_t;

// The left edge of a sign's place, and where the place ends: from the right margin.
static int32_t sign_x(sign_t sign, int32_t *end)
{
    const theme_icons_t *icon = k_theme->icon;
    const int32_t widths[SIGN_COUNT] = {icon->battery.width, icon->wifi[0].width,
                                        icon->broker[0].width, icon->touch[0].width,
                                        icon->usb[USB_LINK_SERIAL].width};
    int32_t right = PANEL_W - SCREEN_HOME_MARGIN;
    for (unsigned i = 0u; i < (unsigned)sign; ++i) {
        right -= widths[i] + SCREEN_HOME_ICON_GAP;
    }
    *end = right;
    return right - widths[sign];
}

static void check_bar(const char *what)
{
    const int32_t bottom = SCREEN_HOME_BAR_RULE_Y - 1;
    hac_test_check(
        clear(SCREEN_HOME_UPDATED_X - TITLE_CLEARANCE, 0, SCREEN_HOME_UPDATED_X - 1, bottom),
        "the title stays clear of the arrow", what, __LINE__);
    hac_test_check(clear(SCREEN_HOME_TIME_X - TIME_CLEARANCE, 0, SCREEN_HOME_TIME_X - 1, bottom),
                   "the arrow stays clear of the time", what, __LINE__);
    int32_t end = 0;
    const int32_t icons = sign_x(SIGN_USB, &end);
    hac_test_check(clear(icons - ICONS_CLEARANCE, 0, icons - 1, bottom),
                   "the time stays clear of the icons", what, __LINE__);
    for (unsigned i = 0u; i < (unsigned)SIGN_COUNT; ++i) {
        const int32_t x = sign_x((sign_t)i, &end);
        hac_test_check(i == SIGN_USB || !clear(x, 0, end - 1, bottom), "every icon is there", what,
                       __LINE__);
        if (i > 0u) {
            hac_test_check(clear(end, 0, end + SCREEN_HOME_ICON_GAP - 1, bottom),
                           "the icons stay apart", what, __LINE__);
        }
    }
}

// Text keeps off the separators, which are every rule but the first.
static void check_separators(const char *what, const home_layout_t *layout)
{
    for (size_t i = 1u; i < layout->rule_count; ++i) {
        const rect_t *sep = &layout->rules[i];
        const int32_t bottom = sep->y + sep->h - 1;
        hac_test_check(clear(sep->x - CELL_GAP, sep->y, sep->x - 1, bottom) &&
                           clear(sep->x + sep->w, sep->y, sep->x + sep->w + CELL_PAD - 1, bottom),
                       "text keeps off the separators", what, __LINE__);
    }
}

// A reading's name, its number and its word are bands of their own: three where the word
// stands under the number, or the word's frame clear of the two others.
static void check_reading(const char *what, const home_widget_t *w, bool words)
{
    const bool has_word = words && (w->field == VM_FIELD_CO2 || w->field == VM_FIELD_IAQ);
    const int32_t bottom = w->place.y + w->place.h - 1;
    int32_t right = w->place.x + w->place.w;
    int bands = 2;
    if (has_word && w->kind == HOME_HEADLINE) {
        right -= SCREEN_HOME_WORD_W;
        hac_test_check(clear(right - HEAD_CLEARANCE, w->place.y, right - 1, bottom),
                       "a headline clears its word's frame", what, __LINE__);
    } else if (has_word) {
        bands = 3;
    }
    hac_test_check(count_bands(w->place.x, w->place.y, right - 1, bottom, LINE_CLEARANCE) == bands,
                   "a reading's name, number and word stay apart", what, __LINE__);
}

typedef enum { NO_WORDS, WITH_WORDS } words_t;  // with a number, CO2 and IAQ have one

static void check_layout(const char *what, words_t words)
{
    const home_layout_t *layout = home_layout_of(&g_look);
    const int32_t m = SCREEN_HOME_MARGIN;
    const int32_t rule = SCREEN_HOME_RULE_PX;

    // The margins, all round.
    bool ok = clear(0, 0, m - 1, PANEL_H - 1) && clear(PANEL_W - m, 0, PANEL_W - 1, PANEL_H - 1);
    hac_test_check(ok, "nothing in the left or right margin", what, __LINE__);
    hac_test_check(clear(0, 0, PANEL_W - 1, 5), "nothing in the top margin", what, __LINE__);
    hac_test_check(clear(0, SCREEN_HOME_BOTTOM, PANEL_W - 1, PANEL_H - 1),
                   "nothing in the bottom margin", what, __LINE__);

    // Text clears every rule above and below.
    const int32_t rules[] = {SCREEN_HOME_BAR_RULE_Y, layout->rules[0].y};
    for (size_t i = 0u; i < COUNT_OF(rules); ++i) {
        ok = clear(m, rules[i] - RULE_CLEARANCE, PANEL_W - m - 1, rules[i] - 1) &&
             clear(m, rules[i] + rule, PANEL_W - m - 1, rules[i] + rule + RULE_CLEARANCE - 1);
        hac_test_check(ok, "text clears the rules", what, __LINE__);
    }

    check_separators(what, layout);
    for (size_t i = 0u; i < layout->widget_count; ++i) {
        check_reading(what, &layout->widgets[i], words == WITH_WORDS);
    }
    check_bar(what);
}

// --- the widest of everything ------------------------------------------------------

// The widest number each field can show.
static air_reading_t widest_numbers(void)
{
    air_reading_t r;
    air_reading_init(&r);
    r.air.co2_ppm = measurement_ok(40000.0f, RENDER_TS_MS, SOURCE_ID);      // the SCD4x's range
    r.air.temperature_c = measurement_ok(-40.0f, RENDER_TS_MS, SOURCE_ID);  // the BME68x's range
    r.air.humidity_rh = measurement_ok(100.0f, RENDER_TS_MS, SOURCE_ID);
    r.air.pressure_hpa = measurement_ok(1100.0f, RENDER_TS_MS, SOURCE_ID);  // the BME68x's range
    r.air.iaq = measurement_ok(500.0f, RENDER_TS_MS, SOURCE_ID);            // BSEC's
    r.battery_percent = measurement_ok(100.0f, RENDER_TS_MS, SOURCE_ID);
    r.battery_bars = BATTERY_BARS;
    r.link = LINK_ONLINE;
    r.usb = USB_LINK_DISK;
    r.wall_time_ms = RENDER_WALL_MS;
    return r;
}

static void all_with(air_reading_t *r, value_status_t status, value_accuracy_t accuracy)
{
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        r->air.by_quantity[q].status = status;
        r->air.by_quantity[q].accuracy = accuracy;
    }
}

static void check_the_widest_numbers(void)
{
    air_reading_t r = widest_numbers();
    render(&r);
    check_layout("widest numbers", WITH_WORDS);
    all_with(&r, VAL_OK, ACC_LOW);
    render(&r);
    check_layout("widest numbers, not calibrated", WITH_WORDS);
}

static void the_widest_numbers_fit(void)
{
    in_every_look(check_the_widest_numbers);
}

// Since the evening before: the clock marks beside the names, and a date before the time.
static void check_the_widest_numbers_gone_stale(void)
{
    air_reading_t r = widest_numbers();
    all_with(&r, VAL_STALE, ACC_NOT_REPORTED);
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        r.air.by_quantity[q].ts_ms = RENDER_TS_MS - 15u * 3600000u;  // 23:07:42 the day before
    }
    render(&r);
    check_layout("widest numbers, stale", WITH_WORDS);

    view_model_t vm;
    build(&vm, &r);
    HAC_CHECK(strcmp(vm.updated_text, "15.10 23:07") == 0);
}

static void the_widest_numbers_gone_stale_fit(void)
{
    in_every_look(check_the_widest_numbers_gone_stale);
}

static void check_what_stands_for_a_number(void)
{
    static const value_status_t k_without[] = {VAL_WARMUP, VAL_ERROR, VAL_UNAVAILABLE};
    for (size_t i = 0u; i < COUNT_OF(k_without); ++i) {
        air_reading_t r = widest_numbers();
        all_with(&r, k_without[i], ACC_NOT_REPORTED);
        render(&r);
        check_layout("no number anywhere", NO_WORDS);
    }
}

static void what_stands_for_a_number_fits(void)
{
    in_every_look(check_what_stands_for_a_number);
}

// Every word there is: IAQ's, the widest beside the question mark, and CO2's.
static void check_every_word(void)
{
    static const float k_iaq[] = {50.0f, 100.0f, 150.0f, 200.0f, 500.0f};
    static const float k_ppm[] = {600.0f, 1000.0f, 1500.0f, 8888.0f, 40000.0f};
    for (size_t i = 0u; i < COUNT_OF(k_iaq); ++i) {
        air_reading_t r = widest_numbers();
        r.air.co2_ppm = measurement_ok(k_ppm[i], RENDER_TS_MS, SOURCE_ID);
        r.air.iaq = measurement_ok(k_iaq[i], RENDER_TS_MS, SOURCE_ID);
        r.air.iaq.accuracy = ACC_LOW;
        render(&r);
        check_layout("the words", WITH_WORDS);
    }
}

static void every_word_fits(void)
{
    in_every_look(check_every_word);
}

// --- the bar ---------------------------------------------------------------------

// The widest text the time can be, measured over every string it can
// say: every HH:MM of a day, and every DD.MM HH:MM of a leap year. Digits
// differ in their side bearings even where they share an advance, so the
// ink decides.
static void widest_updated_text(char *out, size_t cap, bool dated)
{
    const font_t *font = k_theme->font.bar;
    int32_t widest = -1;
    char text[VM_UPDATED_TEXT_MAX];
    for (uint8_t month = dated ? 1u : 12u; month <= 12u; ++month) {
        const uint8_t last_day = dated ? civil_days_in_month(2028, month) : 1u;
        for (uint8_t day = 1u; day <= last_day; ++day) {
            for (uint8_t hour = 0u; hour < 24u; ++hour) {
                for (uint8_t minute = 0u; minute < 60u; ++minute) {
                    char *p = text;
                    if (dated) {
                        *p++ = (char)('0' + day / 10u);
                        *p++ = (char)('0' + day % 10u);
                        *p++ = '.';
                        *p++ = (char)('0' + month / 10u);
                        *p++ = (char)('0' + month % 10u);
                        *p++ = ' ';
                    }
                    *p++ = (char)('0' + hour / 10u);
                    *p++ = (char)('0' + hour % 10u);
                    *p++ = ':';
                    *p++ = (char)('0' + minute / 10u);
                    *p++ = (char)('0' + minute % 10u);
                    *p = '\0';
                    const int32_t w = gfx_measure_text_ink(font, text);
                    if (w > widest) {
                        widest = w;
                        strncpy(out, text, cap - 1u);
                        out[cap - 1u] = '\0';
                    }
                }
            }
        }
    }
}

static void the_widest_times_fit(void)
{
    char hhmm[VM_UPDATED_TEXT_MAX];
    char dated[VM_UPDATED_TEXT_MAX];
    widest_updated_text(hhmm, sizeof(hhmm), false);
    widest_updated_text(dated, sizeof(dated), true);
    const char *texts[] = {hhmm, dated, "--:--"};
    for (size_t i = 0u; i < COUNT_OF(texts); ++i) {
        g_updated_text = texts[i];
        const air_reading_t r = widest_numbers();
        render(&r);
        check_layout(texts[i], WITH_WORDS);
        g_updated_text = NULL;
    }
}

static uint8_t g_before[PANEL_W / 2 * PANEL_H];

// What `to` changes on a screen that shows `from` lies in the place of `sign`, and is
// something.
static void check_only_the_sign(const air_reading_t *from, const air_reading_t *to, sign_t sign,
                                const char *what)
{
    render(from);
    HAC_CHECK(g_fb.pixels_size == sizeof(g_before));
    memcpy(g_before, g_fb.pixels, sizeof(g_before));
    framebuffer_t before;
    framebuffer_init(&before, g_before, sizeof(g_before), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    render(to);
    check_layout(what, WITH_WORDS);

    rect_t changed;
    hac_test_check(framebuffer_diff_dirty_rect(&g_fb, &before, &changed), "the icon changes", what,
                   __LINE__);
    int32_t end = 0;
    const int32_t x = sign_x(sign, &end);
    hac_test_check(changed.x >= x && changed.x + changed.w <= end &&
                       changed.y + changed.h <= SCREEN_HOME_BAR_RULE_Y,
                   "nothing else changes", what, __LINE__);
}

static void each_icon_changes_its_own_place_alone(void)
{
    air_reading_t from = widest_numbers();
    from.wifi_rssi_dbm = -50;
    air_reading_t to = from;
    to.touch_works = true;
    check_only_the_sign(&from, &to, SIGN_TOUCH, "touch");

    to = from;
    to.usb = USB_LINK_SERIAL;
    check_only_the_sign(&from, &to, SIGN_USB, "a serial port for a disk");
    to.usb = USB_LINK_NONE;
    check_only_the_sign(&from, &to, SIGN_USB, "no PC");

    to = from;
    to.wifi_rssi_dbm = -80;
    check_only_the_sign(&from, &to, SIGN_WIFI, "a weaker Wi-Fi");

    static const link_status_t k_links[] = {LINK_UNKNOWN, LINK_NO_BROKER, LINK_FAILED};
    for (size_t i = 0u; i < COUNT_OF(k_links); ++i) {
        to = from;
        to.link = k_links[i];
        check_only_the_sign(&from, &to, SIGN_BROKER, link_status_name(k_links[i]));
    }
    to = from;
    to.unreported = true;
    check_only_the_sign(&from, &to, SIGN_BROKER, "numbers newer than the last report");

    to = from;
    to.battery_bars = 2u;
    check_only_the_sign(&from, &to, SIGN_BATTERY, "fewer bars");
    to = from;
    to.power_source = POWER_SOURCE_USB;
    check_only_the_sign(&from, &to, SIGN_BATTERY, "USB");
    to = from;
    to.battery_percent = measurement_unavailable();
    check_only_the_sign(&from, &to, SIGN_BATTERY, "no percentage");
}

// The battery's own line: this thick, and at its right end the contact and the gap as well.
#define BATTERY_LINE_PX 3
#define BATTERY_END_PX 11
#define BATTERY_MIDDLE 29  // the bar's (screen_home.c)

static bool icon_has(const icon_t *icon, int32_t x, int32_t y)
{
    const uint8_t byte = icon->bits[y * ((icon->width + 7) / 8) + x / 8];
    return ((byte >> (7 - x % 8)) & 1u) != 0u;
}

// Whatever is drawn in the battery leaves its own line whole.
static bool the_line_is_whole(const icon_t *icon, int32_t left, int32_t top)
{
    for (int32_t y = 0; y < icon->height; ++y) {
        for (int32_t x = 0; x < icon->width; ++x) {
            const bool line = y < BATTERY_LINE_PX || y >= icon->height - BATTERY_LINE_PX ||
                              x < BATTERY_LINE_PX || x >= icon->width - BATTERY_END_PX;
            if (line && icon_has(icon, x, y) != inked(left + x, top + y)) {
                return false;
            }
        }
    }
    return true;
}

static void nothing_breaks_the_battery(void)
{
    int32_t end = 0;
    const int32_t left = sign_x(SIGN_BATTERY, &end);
    const icon_t *icon = &k_theme->icon->battery;
    const int32_t top = BATTERY_MIDDLE - icon->height / 2;
    for (unsigned bars = 0u; bars <= BATTERY_BARS; ++bars) {
        air_reading_t r = widest_numbers();
        r.battery_bars = (uint8_t)bars;
        for (unsigned percent = 0u; percent <= 100u; ++percent) {
            r.battery_percent = measurement_ok((float)percent, RENDER_TS_MS, SOURCE_ID);
            render(&r);
            HAC_CHECK(the_line_is_whole(icon, left, top));
        }
        r.battery_percent = measurement_unavailable();
        render(&r);
        HAC_CHECK(the_line_is_whole(icon, left, top));
        r.power_source = POWER_SOURCE_USB;
        render(&r);
        HAC_CHECK(the_line_is_whole(icon, left, top));
    }
}

// Where the full part of a battery ends, from its left edge.
static int32_t full_px(const icon_t *charge)
{
    int32_t end = 0;
    for (int32_t x = 0; x < charge->width; ++x) {
        end = icon_has(charge, x, charge->height / 2) ? x + 1 : end;
    }
    return end;
}

// The full part's edge passes two pixels clear of a percentage's digits, beside or between them: a
// digit half black and half white is taken for another, a "68" for a "63".
static void no_digit_is_cut_by_the_charge(void)
{
    int32_t end = 0;
    const int32_t left = sign_x(SIGN_BATTERY, &end);
    const int32_t top = BATTERY_MIDDLE - k_theme->icon->battery.height / 2 + BATTERY_LINE_PX;
    const int32_t bottom = BATTERY_MIDDLE + k_theme->icon->battery.height / 2 - BATTERY_LINE_PX;
    air_reading_t r = widest_numbers();
    for (unsigned percent = 0u; percent <= 100u; ++percent) {
        r.battery_percent = measurement_ok((float)percent, RENDER_TS_MS, SOURCE_ID);
        r.battery_bars = (uint8_t)((percent * BATTERY_BARS + 50u) / 100u);
        render(&r);
        if (r.battery_bars == 0u || r.battery_bars == BATTERY_BARS) {
            continue;  // it has no edge
        }
        const int32_t edge = left + full_px(&k_theme->icon->charge[r.battery_bars]);
        for (int32_t y = top; y < bottom; ++y) {
            HAC_CHECK(inked(edge - 2, y) && inked(edge - 1, y));
            HAC_CHECK(!inked(edge, y) && !inked(edge + 1, y));
        }
    }
}

// --- the headline -----------------------------------------------------------------

// A headline's unit and mark never share a pixel with any reading, and
// never move. When "ppm" followed the reading, a four-digit reading was drawn
// over the place a three-digit one had left the unit, and the unit was drawn
// somewhere new: a partial refresh drove the letters' pixels each time, and
// the panel kept them (docs/hardware/board_log.md, "Residue that survives full refreshes").
//
// The reading's own ink is what differs between the screen drawn with it and
// without it; everything else in the headline -- name, unit, mark -- is what
// the screen draws without it.

static uint8_t g_full[PANEL_H][PANEL_W];
static uint8_t g_rest[PANEL_H][PANEL_W];  // the headline without its reading, by the first one

static void keep_pixels(uint8_t out[PANEL_H][PANEL_W], const rect_t *place)
{
    for (int32_t y = place->y; y < place->y + place->h; ++y) {
        for (int32_t x = place->x; x < place->x + place->w; ++x) {
            out[y][x] = framebuffer_get_pixel(&g_fb, x, y);
        }
    }
}

// What the screen has now of a headline without its reading: the same as with the one before
// it, and nothing under the ink of this one.
static void check_the_rest(const rect_t *place, const char *what)
{
    bool same = true;
    bool apart = true;
    for (int32_t y = place->y; y < place->y + place->h; ++y) {
        for (int32_t x = place->x; x < place->x + place->w; ++x) {
            const uint8_t rest = framebuffer_get_pixel(&g_fb, x, y);
            same = same && rest == g_rest[y][x];
            apart = apart && (g_full[y][x] == rest || rest == INK_BACKGROUND);
        }
    }
    hac_test_check(same, "a headline's unit and mark never move", what, __LINE__);
    hac_test_check(apart, "... and stay off every reading", what, __LINE__);
}

static void check_headline(const home_widget_t *w, quantity_t quantity, const float *values,
                           size_t count)
{
    static const value_status_t k_without[] = {VAL_ERROR, VAL_WARMUP, VAL_UNAVAILABLE};
    for (size_t i = 0u; i < count + COUNT_OF(k_without); ++i) {
        air_reading_t r = widest_numbers();
        r.air.by_quantity[quantity] =
            (i < count) ? measurement_ok(values[i], RENDER_TS_MS, SOURCE_ID)
                        : measurement_status(k_without[i - count], RENDER_TS_MS, SOURCE_ID);
        view_model_t vm;
        build(&vm, &r);
        vm_field_view_t *f = &vm.fields[w->field];
        f->mark = VM_MARK_STALE;
        f->word = NULL;  // it is the reading's, and in its own frame
        screen_home_render(&g_fb, &vm, home_layout_of(&g_look), k_theme);
        keep_pixels(g_full, &w->place);
        f->text[0] = '\0';
        f->status = VAL_OK;  // which has no icon in the number's place
        screen_home_render(&g_fb, &vm, home_layout_of(&g_look), k_theme);
        if (i == 0u) {
            keep_pixels(g_rest, &w->place);
        }
        check_the_rest(&w->place, f->name);
    }
}

static void a_headlines_unit_and_mark_stay_off_every_reading(void)
{
    static const float k_ppm[] = {938.0f, 400.0f, 1002.0f, 9999.0f, 40000.0f};
    static const float k_celsius[] = {23.4f, 9.9f, -40.0f, 85.0f};
    static const float k_percent[] = {45.0f, 0.0f, 100.0f};
    check_headline(&home_layouts[LAYOUT_CO2_LARGE].widgets[0], QUANTITY_CO2, k_ppm,
                   COUNT_OF(k_ppm));
    g_look.chosen[LOOK_LAYOUT] = LAYOUT_CLIMATE_LARGE;
    const home_widget_t *climate = home_layouts[LAYOUT_CLIMATE_LARGE].widgets;
    for (uint8_t unit = 0u; unit < TEMPERATURE_UNIT_COUNT; ++unit) {
        g_look.chosen[LOOK_TEMPERATURE] = unit;
        check_headline(&climate[0], QUANTITY_TEMPERATURE, k_celsius, COUNT_OF(k_celsius));
    }
    check_headline(&climate[1], QUANTITY_HUMIDITY, k_percent, COUNT_OF(k_percent));
    g_look = look_default();
}

int main(void)
{
    const size_t size = framebuffer_required_size(PANEL_W, PANEL_H, PIXFMT_GRAY4);
    g_pixels = malloc(size);
    if (g_pixels == NULL) {
        return 1;
    }
    framebuffer_init(&g_fb, g_pixels, size, PANEL_W, PANEL_H, PIXFMT_GRAY4);
    g_zone = time_zone_eu(120);  // Vilnius

    g_look = look_default();

    HAC_RUN(the_widest_numbers_fit);
    HAC_RUN(the_widest_numbers_gone_stale_fit);
    HAC_RUN(what_stands_for_a_number_fits);
    HAC_RUN(every_word_fits);
    HAC_RUN(the_widest_times_fit);
    HAC_RUN(each_icon_changes_its_own_place_alone);
    HAC_RUN(nothing_breaks_the_battery);
    HAC_RUN(no_digit_is_cut_by_the_charge);
    HAC_RUN(a_headlines_unit_and_mark_stay_off_every_reading);

    free(g_pixels);
    return hac_test_summary();
}
