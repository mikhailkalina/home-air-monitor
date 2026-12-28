// SPDX-License-Identifier: Apache-2.0
//
// The bar of the home screen, the same in every style and layout, and the lines and margins
// that all it draws keeps clear of, by pixels, on the 960x540 panel: with the widest numbers,
// marks and stand-ins, and with the widest "HH:MM" and "DD.MM HH:MM" its font draws. That each
// reading keeps to its place is test_home_layouts.c's, and what the screen looks like the
// golden tests' (tests/golden/).
//
// The bar's icons (docs/adr/0057-the-home-screen-in-icons.md) each have their place: a
// change of one drives its own pixels and nothing else.

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "config/look.h"
#include "domain/civil_time.h"
#include "domain/measurement.h"
#include "frame/framebuffer.h"
#include "hac_test.h"
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/home_icons.h"
#include "ui/home_layout.h"
#include "ui/ink.h"
#include "ui/screen_home.h"
#include "ui/view_model.h"

#define PANEL_W 960
#define PANEL_H 540

#define RENDER_TS_MS 100000000u
#define SOURCE_ID 1u

// Read with RENDER_TS_MS: 2026-10-16T11:07:42Z. Every reading here carries
// it, so the bar shows a time of day unless a case says otherwise.
#define RENDER_WALL_MS 1792148862000u

// What keeps clear of what: a text or a plate of a line above or below it, and of one beside it.
#define RULE_CLEARANCE_DOWN 3
#define RULE_CLEARANCE_ACROSS 13
// ... and in the bar: the title of the arrow, the arrow of the time, the time and the icons
// of the icons after them, and all of them of the bar's end.
#define TITLE_CLEARANCE 14
#define TIME_CLEARANCE 14
#define ICONS_CLEARANCE 14
#define BAR_TOP 10
#define BAR_CONTENT_END 62
#define BOTTOM_MARGIN 10

#define COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))

// The style, the layout and the units that everything below is drawn in: every_look() goes
// through them.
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
    screen_home_render(&g_fb, &vm, &g_look);
}

// Every style and layout, with every unit of pressure, whose numbers differ most in width, and
// with each of temperature; `check` in each.
static void in_every_look(void (*check)(void))
{
    for (unsigned i = 0u; i < STYLE_COUNT * LAYOUT_COUNT * PRESSURE_UNIT_COUNT; ++i) {
        g_look.chosen[LOOK_STYLE] = (uint8_t)(i % STYLE_COUNT);
        g_look.chosen[LOOK_LAYOUT] = (uint8_t)(i / STYLE_COUNT % LAYOUT_COUNT);
        const unsigned unit = i / (STYLE_COUNT * LAYOUT_COUNT);
        g_look.chosen[LOOK_PRESSURE] = (uint8_t)unit;
        g_look.chosen[LOOK_TEMPERATURE] = (uint8_t)(unit % TEMPERATURE_UNIT_COUNT);
        check();
    }
    g_look = look_default();
}

static bool inked(int32_t x, int32_t y)
{
    return framebuffer_get_pixel(&g_fb, x, y) != INK_BACKGROUND;
}

// True when every pixel of the rectangle is `gray`.
static bool all(uint8_t gray, int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    for (int32_t y = y0; y <= y1; ++y) {
        for (int32_t x = x0; x <= x1; ++x) {
            if (framebuffer_get_pixel(&g_fb, x, y) != gray) {
                return false;
            }
        }
    }
    return true;
}

static bool clear(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    return all(INK_BACKGROUND, x0, y0, x1, y1);
}

// --- the bar ------------------------------------------------------------------------

typedef enum {
    SIGN_USB,  // the one that need not be there
    SIGN_TOUCH,
    SIGN_BROKER,
    SIGN_WIFI,
    SIGN_BATTERY,
    SIGN_COUNT
} sign_t;

typedef struct {
    int32_t x;
    int32_t end;
} span_t;

static span_t place_of(sign_t sign)
{
    const home_icons_t *icon = &home_icons;
    switch (sign) {
        case SIGN_USB:
            return (span_t){SCREEN_HOME_USB_X,
                            SCREEN_HOME_USB_X + icon->usb[USB_LINK_SERIAL].width};
        case SIGN_TOUCH:
            return (span_t){SCREEN_HOME_TOUCH_X, SCREEN_HOME_TOUCH_X + icon->touch[0].width};
        case SIGN_BROKER:
            return (span_t){SCREEN_HOME_BROKER_X, SCREEN_HOME_BROKER_X + icon->broker[0].width};
        case SIGN_WIFI:
            return (span_t){SCREEN_HOME_WIFI_X, SCREEN_HOME_WIFI_X + icon->wifi[0].width};
        case SIGN_BATTERY:
        case SIGN_COUNT:
        default:
            return (span_t){SCREEN_HOME_BATTERY_X, SCREEN_HOME_BATTERY_X + icon->battery.width};
    }
}

static void check_bar(const char *what)
{
    const int32_t bottom = BAR_CONTENT_END;
    hac_test_check(
        clear(SCREEN_HOME_UPDATED_X - TITLE_CLEARANCE, 0, SCREEN_HOME_UPDATED_X - 1, bottom),
        "the title stays clear of the arrow", what, __LINE__);
    hac_test_check(clear(SCREEN_HOME_TIME_X - TIME_CLEARANCE, 0, SCREEN_HOME_TIME_X - 1, bottom),
                   "the arrow stays clear of the time", what, __LINE__);
    for (unsigned i = 0u; i < (unsigned)SIGN_COUNT; ++i) {
        const span_t at = place_of((sign_t)i);
        hac_test_check(i == SIGN_USB || !clear(at.x, 0, at.end - 1, bottom), "every icon is there",
                       what, __LINE__);
        hac_test_check(clear(at.x - ICONS_CLEARANCE, 0, at.x - 1, bottom), "the icons stay apart",
                       what, __LINE__);
    }
    hac_test_check(place_of(SIGN_BATTERY).end == PANEL_W - SCREEN_HOME_MARGIN,
                   "the battery ends at the margin", what, __LINE__);
    const int32_t m = SCREEN_HOME_MARGIN;
    hac_test_check(clear(0, 0, m - 1, SCREEN_HOME_BAR_H - 1) &&
                       clear(PANEL_W - m, 0, PANEL_W - 1, SCREEN_HOME_BAR_H - 1) &&
                       clear(0, 0, PANEL_W - 1, BAR_TOP - 1) &&
                       clear(0, bottom, PANEL_W - 1, SCREEN_HOME_BAR_H - 1),
                   "the bar keeps its margins", what, __LINE__);
}

// --- under it ------------------------------------------------------------------------

// The grey between the bar, the cards and the frame's edges is nothing but grey.
static void check_ground(const char *what, const home_layout_t *layout)
{
    const uint8_t ground = INK_HOME_GROUND;
    const rect_t *first = &layout->widgets[0].place;
    const int32_t left = first->x;
    hac_test_check(all(ground, 0, SCREEN_HOME_BAR_H, PANEL_W - 1, first->y - 1) &&
                       all(ground, 0, SCREEN_HOME_BAR_H, left - 1, PANEL_H - 1) &&
                       all(ground, PANEL_W - left, SCREEN_HOME_BAR_H, PANEL_W - 1, PANEL_H - 1) &&
                       all(ground, 0, PANEL_H - left, PANEL_W - 1, PANEL_H - 1),
                   "the ground around the cards", what, __LINE__);
}

// A line is whole, and what stands beside it keeps off.
static void check_rule(const char *what, const rect_t *r)
{
    const int32_t right = r->x + r->w - 1;
    const int32_t bottom = r->y + r->h - 1;
    const bool level = r->w > r->h;
    const int32_t across = level ? 0 : RULE_CLEARANCE_ACROSS;
    const int32_t down = level ? RULE_CLEARANCE_DOWN : 0;
    hac_test_check(all(INK_HOME_RULE, r->x, r->y, right, bottom), "a line is whole", what,
                   __LINE__);
    hac_test_check(
        clear(r->x - across, r->y - down, level ? right : r->x - 1, level ? r->y - 1 : bottom) &&
            clear(level ? r->x : right + 1, level ? bottom + 1 : r->y, right + across,
                  bottom + down),
        "and all else keeps off it", what, __LINE__);
}

static void check_lines(const char *what, const home_layout_t *layout)
{
    const int32_t m = SCREEN_HOME_MARGIN;
    hac_test_check(clear(0, 0, m - 1, PANEL_H - 1) &&
                       clear(PANEL_W - m, 0, PANEL_W - 1, PANEL_H - 1),
                   "nothing in the left or right margin", what, __LINE__);
    hac_test_check(clear(0, PANEL_H - BOTTOM_MARGIN, PANEL_W - 1, PANEL_H - 1),
                   "nothing in the bottom margin", what, __LINE__);
    const rect_t under_the_bar = {SCREEN_HOME_MARGIN, SCREEN_HOME_BAR_H,
                                  PANEL_W - 2 * SCREEN_HOME_MARGIN, SCREEN_HOME_RULE_PX};
    check_rule(what, &under_the_bar);
    for (size_t i = 0u; i < layout->rule_count; ++i) {
        check_rule(what, &layout->rules[i]);
    }
}

static void check_layout(const char *what)
{
    const home_layout_t *layout = home_layout_of(&g_look);
    check_bar(what);
    if (layout->cards) {
        check_ground(what, layout);
    } else {
        check_lines(what, layout);
    }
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
    check_layout("widest numbers");
    all_with(&r, VAL_OK, ACC_LOW);
    render(&r);
    check_layout("widest numbers, not calibrated");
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
    check_layout("widest numbers, stale");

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
        check_layout("no number anywhere");
    }
}

static void what_stands_for_a_number_fits(void)
{
    in_every_look(check_what_stands_for_a_number);
}

// The widest text the time can be, measured over every string it can
// say: every HH:MM of a day, and every DD.MM HH:MM of a leap year. Digits
// differ in their side bearings even where they share an advance, so the
// ink decides.
static void widest_updated_text(char *out, size_t cap, bool dated)
{
    const font_t *font = &font_roboto_time_40;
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
        check_layout(texts[i]);
        g_updated_text = NULL;
    }
}

static uint8_t g_before[PANEL_W / 2 * PANEL_H];

static bool in_place_of(sign_t sign, int32_t x, int32_t y)
{
    const span_t at = place_of(sign);
    // Whether touch works, the menu's icon says as well.
    const span_t menu = {SCREEN_HOME_MENU_X, SCREEN_HOME_MENU_X + home_icons.menu.width};
    return y < BAR_CONTENT_END &&
           ((x >= at.x && x < at.end) || (sign == SIGN_TOUCH && x >= menu.x && x < menu.end));
}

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
    check_layout(what);

    unsigned inside = 0u;
    unsigned outside = 0u;
    for (int32_t y = 0; y < PANEL_H; ++y) {
        for (int32_t x = 0; x < PANEL_W; ++x) {
            if (framebuffer_get_pixel(&g_fb, x, y) != framebuffer_get_pixel(&before, x, y)) {
                *(in_place_of(sign, x, y) ? &inside : &outside) += 1u;
            }
        }
    }
    hac_test_check(inside > 0u, "the icon changes", what, __LINE__);
    hac_test_check(outside == 0u, "nothing else changes", what, __LINE__);
}

// The middle one of the menu's stripes, on the screen drawn last.
static uint8_t ink_of_the_menu(void)
{
    return framebuffer_get_pixel(&g_fb, SCREEN_HOME_MENU_X + home_icons.menu.width / 2,
                                 SCREEN_HOME_BAR_MIDDLE);
}

// Whoever looks for a way to the menu sees there whether a finger will find it.
static void the_way_to_the_menu_is_black_while_touch_works(void)
{
    air_reading_t r = widest_numbers();
    r.touch_works = true;
    render(&r);
    HAC_CHECK_EQ_INT(ink_of_the_menu(), INK_PRIMARY);
    r.touch_works = false;
    render(&r);
    HAC_CHECK_EQ_INT(ink_of_the_menu(), INK_HOME_UNIT);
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

// The battery's own line and the white within it: this thick, and at its right end the contact and
// the gap before it as well.
#define BATTERY_LINE_PX 6
#define BATTERY_END_PX 12
#define BATTERY_MIDDLE SCREEN_HOME_BAR_MIDDLE

static bool icon_has(const icon_t *icon, int32_t x, int32_t y)
{
    const uint8_t byte = icon->bits[y * ((icon->width + 7) / 8) + x / 8];
    return ((byte >> (7 - x % 8)) & 1u) != 0u;
}

static bool ink_in_row(const icon_t *icon, int32_t y)
{
    for (int32_t x = 0; x < icon->width; ++x) {
        if (icon_has(icon, x, y)) {
            return true;
        }
    }
    return false;
}

static void check_stands_in_line(const icon_t *icon, int32_t height, const char *what)
{
    hac_test_check(icon->height == height, "as high as the others", what, __LINE__);
    hac_test_check(ink_in_row(icon, 0) && ink_in_row(icon, icon->height - 1),
                   "from its top to its bottom", what, __LINE__);
}

// Every icon that is always there begins and ends where the others do, in each of its states, and
// the bar has as much above them as below.
static void the_bars_icons_stand_in_one_line(void)
{
    const home_icons_t *icon = &home_icons;
    const int32_t height = icon->updated.height;
    check_stands_in_line(&icon->updated, height, "the arrow");
    for (size_t i = 0u; i < COUNT_OF(icon->touch); ++i) {
        check_stands_in_line(&icon->touch[i], height, "touch");
    }
    for (size_t i = 0u; i < COUNT_OF(icon->broker); ++i) {
        check_stands_in_line(&icon->broker[i], height, "the broker");
    }
    for (size_t i = 0u; i < COUNT_OF(icon->wifi); ++i) {
        check_stands_in_line(&icon->wifi[i], height, "Wi-Fi");
    }
    check_stands_in_line(&icon->battery, height, "the battery");
    const int32_t above = SCREEN_HOME_BAR_MIDDLE - height / 2;
    HAC_CHECK_EQ_INT(above, SCREEN_HOME_BAR_H - (above + height));
}

// How many rows of ink an icon has at its foot, in the column of its middle.
static int32_t foot_of(const icon_t *icon)
{
    int32_t rows = 0;
    while (rows < icon->height && icon_has(icon, icon->width / 2, icon->height - 1 - rows)) {
        ++rows;
    }
    return rows;
}

// The hand and the cloud stand side by side, both in outline: one line is as heavy as the other.
static void touch_is_drawn_as_heavy_as_the_cloud(void)
{
    HAC_CHECK_EQ_INT(foot_of(&home_icons.touch[true]), foot_of(&home_icons.broker[VM_BROKER_SENT]));
}

// How far it is from `y` down to where ink begins or ends, in the column of the icon's middle.
static int32_t run_at(const icon_t *icon, int32_t y)
{
    const bool ink = icon_has(icon, icon->width / 2, y);
    int32_t rows = 0;
    while (y + rows < icon->height && icon_has(icon, icon->width / 2, y + rows) == ink) {
        ++rows;
    }
    return rows;
}

// Three arcs of one weight, and as much white after each, to the next one or to the dot.
static void wifis_parts_stand_evenly(void)
{
    const icon_t *wifi = &home_icons.wifi[VM_WIFI_STRONG];
    const int32_t line = run_at(wifi, 0);
    int32_t y = 0;
    for (int part = 0; part < 6; ++part) {
        HAC_CHECK_EQ_INT(run_at(wifi, y), line);
        y += line;
    }
    HAC_CHECK_EQ_INT(run_at(wifi, y), wifi->height - y);  // the dot, to the foot
}

static int32_t ink_of(const icon_t *icon)
{
    int32_t ink = 0;
    for (int32_t y = 0; y < icon->height; ++y) {
        for (int32_t x = 0; x < icon->width; ++x) {
            ink += icon_has(icon, x, y) ? 1 : 0;
        }
    }
    return ink;
}

// A better signal is more ink, or a level has another's picture.
static void wifi_fills_with_its_signal(void)
{
    static const vm_wifi_t k_levels[] = {VM_WIFI_UNKNOWN, VM_WIFI_WEAK, VM_WIFI_FAIR, VM_WIFI_GOOD,
                                         VM_WIFI_STRONG};
    for (size_t i = 1u; i < COUNT_OF(k_levels); ++i) {
        const icon_t *wifi = home_icons.wifi;
        HAC_CHECK(ink_of(&wifi[k_levels[i]]) > ink_of(&wifi[k_levels[i - 1u]]));
    }
}

// Whatever is drawn in the battery leaves its own line whole, and white between.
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
    const int32_t left = SCREEN_HOME_BATTERY_X;
    const icon_t *icon = &home_icons.battery;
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
    const int32_t left = SCREEN_HOME_BATTERY_X;
    const int32_t top = BATTERY_MIDDLE - home_icons.battery.height / 2 + BATTERY_LINE_PX;
    const int32_t bottom = BATTERY_MIDDLE + home_icons.battery.height / 2 - BATTERY_LINE_PX;
    air_reading_t r = widest_numbers();
    for (unsigned percent = 0u; percent <= 100u; ++percent) {
        r.battery_percent = measurement_ok((float)percent, RENDER_TS_MS, SOURCE_ID);
        r.battery_bars = (uint8_t)((percent * BATTERY_BARS + 50u) / 100u);
        render(&r);
        if (r.battery_bars == 0u || r.battery_bars == BATTERY_BARS) {
            continue;  // it has no edge
        }
        const int32_t edge = left + full_px(&home_icons.charge[r.battery_bars]);
        for (int32_t y = top; y < bottom; ++y) {
            HAC_CHECK(inked(edge - 2, y) && inked(edge - 1, y));
            HAC_CHECK(!inked(edge, y) && !inked(edge + 1, y));
        }
    }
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
    HAC_RUN(the_widest_times_fit);
    HAC_RUN(each_icon_changes_its_own_place_alone);
    HAC_RUN(the_way_to_the_menu_is_black_while_touch_works);
    HAC_RUN(the_bars_icons_stand_in_one_line);
    HAC_RUN(touch_is_drawn_as_heavy_as_the_cloud);
    HAC_RUN(wifis_parts_stand_evenly);
    HAC_RUN(wifi_fills_with_its_signal);
    HAC_RUN(nothing_breaks_the_battery);
    HAC_RUN(no_digit_is_cut_by_the_charge);

    free(g_pixels);
    return hac_test_summary();
}
