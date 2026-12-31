// SPDX-License-Identifier: Apache-2.0
//
// The bar of the home screen, the same in every style and layout, and the lines and margins
// that all it draws keeps clear of, by pixels, on the 960x540 panel: with the widest numbers,
// marks and stand-ins, and with the widest time its fonts draw in every language. That each reading
// keeps to its place is test_home_layouts.c's, and what the screen looks like the golden tests'
// (tests/golden/).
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
#include "pictures.h"
#include "ui/bar_signs.h"
#include "ui/button.h"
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

#define RENDER_TS_MS 100000000u
#define SOURCE_ID 1u

// Read with RENDER_TS_MS: 2026-10-16T11:07:42Z. Every reading here carries
// it, so the bar shows a time of day unless a case says otherwise.
#define RENDER_WALL_MS 1792148862000u

// What keeps clear of what: a text or a plate of a line above or below it, and of one beside it.
#define RULE_CLEARANCE_DOWN 3
#define RULE_CLEARANCE_ACROSS 13
// ... and in the bar: the arrow of the time, each icon of the next, and the time of the first of
// them.
#define TIME_CLEARANCE 12
#define ICONS_CLEARANCE 14
#define USB_CLEARANCE 40
#define BAR_TOP 9
#define BAR_CONTENT_END 64
#define MENU_ICON_X 32  // in its button (core/ui/button.h)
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
static const char *g_updated_seconds;

static void build(view_model_t *vm, const air_reading_t *r)
{
    view_model_build(vm, r, RENDER_TS_MS, &g_zone, &g_look);
    if (g_updated_text != NULL) {
        strncpy(vm->updated_text, g_updated_text, sizeof(vm->updated_text) - 1u);
        vm->updated_text[sizeof(vm->updated_text) - 1u] = '\0';
        memcpy(vm->updated_seconds, g_updated_seconds, sizeof(vm->updated_seconds));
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
    SIGN_CARD,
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
            return (span_t){BAR_SIGNS_USB_X, BAR_SIGNS_USB_X + icon->usb[USB_LINK_SERIAL].width};
        case SIGN_CARD:
            return (span_t){BAR_SIGNS_CARD_X, BAR_SIGNS_CARD_X + icon->card.width};
        case SIGN_TOUCH:
            return (span_t){BAR_SIGNS_TOUCH_X, BAR_SIGNS_TOUCH_X + icon->touch[TOUCH_WORKS].width};
        case SIGN_BROKER:
            return (span_t){BAR_SIGNS_BROKER_X, BAR_SIGNS_BROKER_X + icon->cloud.width};
        case SIGN_WIFI:
            return (span_t){BAR_SIGNS_WIFI_X, BAR_SIGNS_WIFI_X + icon->wifi[VM_WIFI_STRONG].width};
        case SIGN_BATTERY:
        case SIGN_COUNT:
        default:
            return (span_t){BAR_SIGNS_BATTERY_X, BAR_SIGNS_BATTERY_X + icon->battery.width};
    }
}

static void check_bar(const char *what)
{
    const int32_t bottom = BAR_CONTENT_END;
    const int32_t button_end = BUTTON_CORNER_X + BUTTON_CORNER_W;
    hac_test_check(!clear(button_end - 1, 0, button_end - 1, bottom) &&
                       clear(button_end, 0, SCREEN_HOME_UPDATED_X - 1, bottom),
                   "nothing between the menu's button and the arrow", what, __LINE__);
    hac_test_check(clear(SCREEN_HOME_TIME_X - TIME_CLEARANCE, 0, SCREEN_HOME_TIME_X - 1, bottom),
                   "the arrow stays clear of the time", what, __LINE__);
    for (unsigned i = 0u; i < (unsigned)SIGN_COUNT; ++i) {
        const span_t at = place_of((sign_t)i);
        hac_test_check(i == SIGN_USB || !clear(at.x, 0, at.end - 1, bottom), "every icon is there",
                       what, __LINE__);
        const int32_t apart = (i == SIGN_USB) ? USB_CLEARANCE : ICONS_CLEARANCE;
        hac_test_check(clear(at.x - apart, 0, at.x - 1, bottom), "the icons stay apart", what,
                       __LINE__);
    }
    hac_test_check(place_of(SIGN_BATTERY).end == PANEL_W - SCREEN_HOME_MARGIN,
                   "the battery ends at the margin", what, __LINE__);
    hac_test_check(clear(0, 0, BUTTON_CORNER_X - 1, SCREEN_HOME_BAR_H - 1) &&
                       clear(PANEL_W - SCREEN_HOME_MARGIN, 0, PANEL_W - 1, SCREEN_HOME_BAR_H - 1) &&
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
    hac_test_check(clear(0, SCREEN_HOME_BAR_H, m - 1, PANEL_H - 1) &&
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

// Since the evening before: the clock marks beside the names.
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

// The widest text the time can be, measured over every string it can say: every minute of a
// day, and before the widest of them every date of a leap year as the language in force writes
// it, and every second after it. Digits differ in their side bearings even where they share an
// advance, so the ink decides, and what stands before a time takes the same room before each.
#define SECOND_MS 1000u
#define MINUTE_MS 60000u
#define DAY_MS 86400000u
#define YEAR_2028_MS 1830297600000u  // 2028-01-01T00:00:00Z
#define TIME_CHARS 5u                // "HH:MM"

typedef struct {
    char text[VM_UPDATED_TEXT_MAX];
    char seconds[VM_SECONDS_TEXT_MAX];
} updated_t;

// What the bar says of a value measured at `at_ms`, UTC.
static updated_t updated_at(uint64_t at_ms)
{
    const time_zone_t utc = time_zone_fixed(0);
    air_reading_t r = widest_numbers();
    r.power_source = POWER_SOURCE_USB;
    r.wall_time_ms = at_ms;
    view_model_t vm;
    view_model_build(&vm, &r, RENDER_TS_MS, &utc, &g_look);
    updated_t updated;
    memcpy(updated.text, vm.updated_text, sizeof(updated.text));
    memcpy(updated.seconds, vm.updated_seconds, sizeof(updated.seconds));
    return updated;
}

static void keep_the_wider(char *widest, const char *text, const font_t *font)
{
    if (gfx_measure_text_ink(font, text) > gfx_measure_text_ink(font, widest)) {
        memcpy(widest, text, strlen(text) + 1u);
    }
}

static updated_t the_widest_update(void)
{
    char time[VM_UPDATED_TEXT_MAX] = "";
    for (uint64_t at = YEAR_2028_MS; at < YEAR_2028_MS + DAY_MS; at += MINUTE_MS) {
        const updated_t updated = updated_at(at);
        keep_the_wider(time, updated.text + strlen(updated.text) - TIME_CHARS,
                       &font_roboto_time_40);
    }
    updated_t widest = {.text = "", .seconds = ""};
    for (uint64_t day = 0u; day < 366u; ++day) {
        updated_t updated = updated_at(YEAR_2028_MS + day * DAY_MS);
        memcpy(updated.text + strlen(updated.text) - TIME_CHARS, time, TIME_CHARS);
        keep_the_wider(widest.text, updated.text, &font_roboto_time_40);
    }
    for (uint64_t second = 0u; second < 60u; ++second) {
        keep_the_wider(widest.seconds, updated_at(YEAR_2028_MS + second * SECOND_MS).seconds,
                       &font_roboto_seconds_28);
    }
    return widest;
}

static void the_widest_times_fit_in_every_language(void)
{
    const air_reading_t r = widest_numbers();
    for (uint8_t language = 0u; language < LANGUAGE_COUNT; ++language) {
        g_look.chosen[LOOK_LANGUAGE] = language;
        const updated_t widest = the_widest_update();
        g_updated_text = widest.text;
        g_updated_seconds = widest.seconds;
        render(&r);
        check_layout(widest.text);
        g_updated_text = NULL;
    }
    g_look = look_default();
}

// The rows of the bar between which there is ink from `x0` to `x1`.
static span_t rows_of(int32_t x0, int32_t x1)
{
    span_t rows = {SCREEN_HOME_BAR_H, 0};
    for (int32_t y = 0; y < SCREEN_HOME_BAR_H; ++y) {
        if (!clear(x0, y, x1 - 1, y)) {
            rows.x = (y < rows.x) ? y : rows.x;
            rows.end = y + 1;
        }
    }
    return rows;
}

// They are one: the arrow says of the time what it is the time of.
static void the_arrow_is_as_high_as_the_time(void)
{
    const air_reading_t r = widest_numbers();
    render(&r);
    const int32_t end = SCREEN_HOME_UPDATED_X + home_icons.updated.width;
    const span_t arrow = rows_of(SCREEN_HOME_UPDATED_X, end);
    const span_t time = rows_of(end, BAR_SIGNS_USB_X);
    HAC_CHECK_EQ_INT(arrow.x, time.x);
    HAC_CHECK_EQ_INT(arrow.end, time.end);
}

static uint8_t g_before[PANEL_W / 2 * PANEL_H];

// Where else a sign's change is seen: whether touch works, on the menu's button as well; whether it
// is on USB, in the seconds after the time.
static span_t also_place_of(sign_t sign)
{
    const int32_t minutes =
        gfx_measure_text(&font_roboto_time_40, "16.10 14:07") + SCREEN_HOME_TIME_X;
    switch (sign) {
        case SIGN_TOUCH:
            return (span_t){BUTTON_CORNER_X, BUTTON_CORNER_X + BUTTON_CORNER_W};
        case SIGN_BATTERY:
            return (span_t){minutes, minutes + gfx_measure_text(&font_roboto_seconds_28, ":42")};
        case SIGN_USB:
        case SIGN_CARD:
        case SIGN_BROKER:
        case SIGN_WIFI:
        case SIGN_COUNT:
        default:
            return (span_t){0, 0};
    }
}

static bool in_place_of(sign_t sign, int32_t x, int32_t y)
{
    const span_t at = place_of(sign);
    const span_t also = also_place_of(sign);
    return y < BAR_CONTENT_END && ((x >= at.x && x < at.end) || (x >= also.x && x < also.end));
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
    return framebuffer_get_pixel(&g_fb, MENU_ICON_X + home_icons.menu.width / 2, BAR_SIGNS_MIDDLE);
}

// Whoever looks for a way to the menu sees there whether a finger will find it.
static void the_way_to_the_menu_is_black_while_touch_works(void)
{
    air_reading_t r = widest_numbers();
    r.touch = TOUCH_WORKS;
    render(&r);
    HAC_CHECK_EQ_INT(ink_of_the_menu(), INK_PRIMARY);
    static const touch_status_t k_no_way[] = {TOUCH_OFF, TOUCH_FAILED};
    for (size_t i = 0u; i < COUNT_OF(k_no_way); ++i) {
        r.touch = k_no_way[i];
        render(&r);
        HAC_CHECK_EQ_INT(ink_of_the_menu(), INK_HOME_FAINT);
    }
}

static void each_icon_changes_its_own_place_alone(void)
{
    air_reading_t from = widest_numbers();
    from.wifi_rssi_dbm = -50;
    air_reading_t to = from;
    to.touch = TOUCH_WORKS;
    check_only_the_sign(&from, &to, SIGN_TOUCH, "touch");
    to.touch = TOUCH_FAILED;
    check_only_the_sign(&from, &to, SIGN_TOUCH, "touch failed");

    to = from;
    to.usb = USB_LINK_SERIAL;
    check_only_the_sign(&from, &to, SIGN_USB, "a serial port for a disk");
    to.usb = USB_LINK_NONE;
    check_only_the_sign(&from, &to, SIGN_USB, "no PC");

    to.usb = USB_LINK_SERIAL;
    air_reading_t charger = to;
    charger.power_source = to.power_source = POWER_SOURCE_USB;
    charger.usb = USB_LINK_NONE;
    check_only_the_sign(&charger, &to, SIGN_USB, "a PC for a charger");

    for (unsigned card = CARD_SEARCHING + 1u; card < CARD_STATUS_COUNT; ++card) {
        to = from;
        to.card = (card_status_t)card;
        check_only_the_sign(&from, &to, SIGN_CARD, "the card");
    }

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
#define BATTERY_LINE_PX 7
#define BATTERY_END_PX 13
#define BATTERY_MIDDLE BAR_SIGNS_MIDDLE

static bool ink_in_row(const icon_t *icon, int32_t y)
{
    for (int32_t x = 0; x < icon->width; ++x) {
        if (picture_has(icon, x, y)) {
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

// The memory stick is that much shorter at either end: it is wide and heavy.
#define DISK_SHORTER_PX 2

static void check_the_disk_is_in_the_middle(const icon_t *disk, int32_t height)
{
    HAC_CHECK_EQ_INT(disk->height, height);
    for (int32_t y = 0; y < height; ++y) {
        const bool within = y >= DISK_SHORTER_PX && y < height - DISK_SHORTER_PX;
        HAC_CHECK(ink_in_row(disk, y) == within);
    }
}

// Every icon begins and ends where the others do, in each of its states, but for the memory stick,
// and the bar has as much above them as below. The arrow goes with the time.
static void the_bars_icons_stand_in_one_line(void)
{
    const home_icons_t *icon = &home_icons;
    const int32_t height = icon->battery.height;
    check_stands_in_line(&icon->usb[USB_LINK_SERIAL], height, "USB");
    check_the_disk_is_in_the_middle(&icon->usb[USB_LINK_DISK], height);
    check_stands_in_line(&icon->card, height, "the card");
    check_stands_in_line(&icon->card_now[CARD_FAILED], height, "a card's failure");
    check_stands_in_line(&icon->touch[TOUCH_WORKS], height, "touch");
    check_stands_in_line(&icon->cloud, height, "the cloud");
    for (size_t i = VM_BROKER_UNKNOWN + 1u; i < COUNT_OF(icon->broker); ++i) {
        check_stands_in_line(&icon->broker[i], height, "the broker");
    }
    check_stands_in_line(&icon->wifi[VM_WIFI_STRONG], height, "Wi-Fi");  // under every level too
    check_stands_in_line(&icon->wifi[VM_WIFI_LOST], height, "no Wi-Fi");
    check_stands_in_line(&icon->battery, height, "the battery");
    const int32_t above = BAR_SIGNS_MIDDLE - height / 2;
    HAC_CHECK_EQ_INT(above, SCREEN_HOME_BAR_H - (above + height));
}

// So a line from corner to corner has one slant in all that are crossed out.
static void the_bars_signs_are_of_one_width_and_evenly_apart(void)
{
    const span_t first = place_of(SIGN_USB);
    const int32_t step = place_of(SIGN_CARD).x - first.x;
    for (unsigned i = SIGN_USB; i < SIGN_BATTERY; ++i) {
        const span_t at = place_of((sign_t)i);
        HAC_CHECK_EQ_INT(at.end - at.x, first.end - first.x);
        HAC_CHECK_EQ_INT(place_of((sign_t)(i + 1u)).x - at.x, step);
    }
}

// How many rows of ink an icon has at its foot, in the column of its middle.
static int32_t foot_of(const icon_t *icon)
{
    int32_t rows = 0;
    while (rows < icon->height && picture_has(icon, icon->width / 2, icon->height - 1 - rows)) {
        ++rows;
    }
    return rows;
}

// The hand and the cloud stand side by side, both in outline: one line is as heavy as the other.
static void touch_is_drawn_as_heavy_as_the_cloud(void)
{
    HAC_CHECK_EQ_INT(foot_of(&home_icons.touch[TOUCH_WORKS]),
                     foot_of(&home_icons.broker[VM_BROKER_SENT]));
}

// All of the hand is of the menu's colour, and there is nothing else in its place.
static void check_the_hand(touch_status_t status)
{
    const icon_t *touch = &home_icons.touch[TOUCH_WORKS];
    const int32_t top = BAR_SIGNS_MIDDLE - touch->height / 2;
    air_reading_t r = widest_numbers();
    r.touch = status;
    render(&r);
    const uint8_t menu = ink_of_the_menu();
    int32_t otherwise = 0;
    for (int32_t y = 0; y < touch->height; ++y) {
        for (int32_t x = 0; x < touch->width; ++x) {
            const uint8_t drawn = framebuffer_get_pixel(&g_fb, BAR_SIGNS_TOUCH_X + x, top + y);
            otherwise += drawn != (picture_has(touch, x, y) ? menu : INK_BACKGROUND);
        }
    }
    HAC_CHECK_EQ_INT(otherwise, 0);
}

static void the_hand_is_as_dark_as_the_menu(void)
{
    check_the_hand(TOUCH_WORKS);
    check_the_hand(TOUCH_OFF);
}

// How far it is from `y` down to where ink begins or ends, in the column of the icon's middle.
static int32_t run_at(const icon_t *icon, int32_t y)
{
    const bool ink = picture_has(icon, icon->width / 2, y);
    int32_t rows = 0;
    while (y + rows < icon->height && picture_has(icon, icon->width / 2, y + rows) == ink) {
        ++rows;
    }
    return rows;
}

// Three stripes of one weight, with as much white after the first as after the second.
static void the_menus_stripes_are_alike(void)
{
    const icon_t *menu = &home_icons.menu;
    const int32_t above = run_at(menu, 0);
    const int32_t line = run_at(menu, above);
    const int32_t white = run_at(menu, above + line);
    int32_t y = above;
    for (int stripe = 0; stripe < 3; ++stripe) {
        HAC_CHECK_EQ_INT(run_at(menu, y), line);
        y += line;
        HAC_CHECK_EQ_INT(run_at(menu, y), (stripe < 2) ? white : above);
        y += white;
    }
    HAC_CHECK_EQ_INT(line, foot_of(&home_icons.touch[TOUCH_WORKS]));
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

// How many pixels of a sign's place are `gray`.
static int32_t pixels_in(sign_t sign, uint8_t gray)
{
    const span_t at = place_of(sign);
    int32_t pixels = 0;
    for (int32_t y = 0; y < SCREEN_HOME_BAR_H; ++y) {
        for (int32_t x = at.x; x < at.end; ++x) {
            pixels += (framebuffer_get_pixel(&g_fb, x, y) == gray) ? 1 : 0;
        }
    }
    return pixels;
}

// A better signal is more of it in black and the rest in a grey: the whole icon stands there
// whatever the signal, and all of it is grey while none is known.
static void wifi_fills_with_its_signal(void)
{
    static const int8_t k_signals[] = {VM_WIFI_FAIR_FROM_DBM - 1, VM_WIFI_FAIR_FROM_DBM,
                                       VM_WIFI_GOOD_FROM_DBM, VM_WIFI_STRONG_FROM_DBM};
    air_reading_t r = widest_numbers();
    r.wifi_rssi_dbm = 0;
    render(&r);
    const int32_t whole = pixels_in(SIGN_WIFI, INK_HOME_FAINT);
    int32_t reached = pixels_in(SIGN_WIFI, INK_PRIMARY);
    HAC_CHECK(whole > 0 && reached == 0);
    for (size_t i = 0u; i < COUNT_OF(k_signals); ++i) {
        r.wifi_rssi_dbm = k_signals[i];
        render(&r);
        HAC_CHECK(pixels_in(SIGN_WIFI, INK_PRIMARY) > reached);
        reached = pixels_in(SIGN_WIFI, INK_PRIMARY);
        HAC_CHECK_EQ_INT(reached + pixels_in(SIGN_WIFI, INK_HOME_FAINT), whole);
    }
    HAC_CHECK_EQ_INT(reached, whole);
}

// `r` has `sign` in grey for the most part, with a black line across.
static void check_crossed_out(const air_reading_t *r, sign_t sign, const char *what)
{
    render(r);
    const int32_t black = pixels_in(sign, INK_PRIMARY);
    hac_test_check(black > 0, "a black line", what, __LINE__);
    hac_test_check(pixels_in(sign, INK_HOME_FAINT) > black, "over a grey icon", what, __LINE__);
}

// Black is what is there: of what is off, the line that says so and no more.
static void what_is_off_is_crossed_out_in_grey(void)
{
    air_reading_t r = widest_numbers();
    r.link = LINK_NO_BROKER;
    check_crossed_out(&r, SIGN_BROKER, "the broker");
    r.link = LINK_NO_WIFI;
    check_crossed_out(&r, SIGN_WIFI, "Wi-Fi");
    r.touch = TOUCH_FAILED;
    check_crossed_out(&r, SIGN_TOUCH, "touch");
    r.link = LINK_UNKNOWN;
    render(&r);
    HAC_CHECK(pixels_in(SIGN_BROKER, INK_PRIMARY) == 0);
    HAC_CHECK(pixels_in(SIGN_BROKER, INK_HOME_FAINT) > 0);
}

// Whatever is drawn in the battery leaves its own line whole, and white between.
static bool the_line_is_whole(const icon_t *icon, int32_t left, int32_t top)
{
    for (int32_t y = 0; y < icon->height; ++y) {
        for (int32_t x = 0; x < icon->width; ++x) {
            const bool line = y < BATTERY_LINE_PX || y >= icon->height - BATTERY_LINE_PX ||
                              x < BATTERY_LINE_PX || x >= icon->width - BATTERY_END_PX;
            if (line && picture_has(icon, x, y) != inked(left + x, top + y)) {
                return false;
            }
        }
    }
    return true;
}

// The columns of an icon that have ink: from `x` to before `end`.
static span_t inked_columns(const icon_t *icon)
{
    span_t of = {.x = icon->width, .end = 0};
    for (int32_t x = 0; x < icon->width; ++x) {
        for (int32_t y = 0; y < icon->height; ++y) {
            if (picture_has(icon, x, y)) {
                of.x = (x < of.x) ? x : of.x;
                of.end = x + 1;
            }
        }
    }
    return of;
}

// It stands in the middle of what a full battery fills, and turned about there is the same bolt:
// an edge between two pixels came out ragged on one side alone.
static void the_bolt_is_even_and_in_the_middle(void)
{
    const icon_t *bolt = &home_icons.bolt;
    const span_t full = inked_columns(&home_icons.charge[BATTERY_BARS]);
    int32_t uneven = 0;
    for (int32_t y = 0; y < bolt->height; ++y) {
        for (int32_t x = full.x; x < full.end; ++x) {
            const int32_t turned_x = full.x + full.end - 1 - x;
            uneven += picture_has(bolt, x, y) != picture_has(bolt, turned_x, bolt->height - 1 - y);
        }
    }
    HAC_CHECK_EQ_INT(uneven, 0);
}

// The charge of two bars ends within the bolt, where the one cannot be knocked out of the other
// and be seen as a bolt: it is whole there, all black, and the charge stops short of it.
static void the_bolt_is_whole_where_the_charge_ends_within_it(void)
{
    const icon_t *both = &home_icons.charge_with_bolt;
    const icon_t *charge = &home_icons.charge[2];
    shape_t alone[PICTURE_SHAPES_MAX];
    shape_t within[PICTURE_SHAPES_MAX];
    HAC_CHECK_EQ_INT(picture_shapes(&home_icons.bolt, alone), 1);
    HAC_CHECK_EQ_INT(picture_shapes(both, within), 2);  // the charge in one piece, and the bolt
    HAC_CHECK(memcmp(&within[1], &alone[0], sizeof(shape_t)) == 0);
    for (int32_t y = 0; y < both->height; ++y) {
        for (int32_t x = 0; x < both->width; ++x) {
            const bool bolt = picture_has(&home_icons.bolt, x, y);
            HAC_CHECK(picture_has(both, x, y) ? bolt || picture_has(charge, x, y) : !bolt);
        }
    }
    // And that is what is drawn.
    const int32_t top = BATTERY_MIDDLE - both->height / 2;
    air_reading_t r = widest_numbers();
    r.power_source = POWER_SOURCE_USB;
    r.battery_bars = 2u;
    render(&r);
    for (int32_t y = 0; y < both->height; ++y) {
        for (int32_t x = 0; x < both->width; ++x) {
            HAC_CHECK(inked(BAR_SIGNS_BATTERY_X + x, top + y) ==
                      (picture_has(both, x, y) || picture_has(&home_icons.battery, x, y)));
        }
    }
}

static void nothing_breaks_the_battery(void)
{
    const int32_t left = BAR_SIGNS_BATTERY_X;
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

// Round at all four corners, however little it is, and ends between two of the percentage's digits
// or all the way.
static void the_charge_is_round_at_both_ends(void)
{
    static const int32_t k_ends[] = {17, 35, 53, 62};  // from the battery's left edge
    _Static_assert(COUNT_OF(k_ends) == BATTERY_BARS, "one for each of the bars");
    const int32_t height = home_icons.battery.height;
    for (size_t bars = 1u; bars <= BATTERY_BARS; ++bars) {
        const icon_t *charge = &home_icons.charge[bars];
        const span_t within = inked_columns(charge);
        HAC_CHECK_EQ_INT(within.x, BATTERY_LINE_PX);
        HAC_CHECK_EQ_INT(within.end, k_ends[bars - 1u]);
        HAC_CHECK(!picture_has(charge, within.end - 1, BATTERY_LINE_PX));
        HAC_CHECK(picture_has(charge, within.end - 1, BATTERY_LINE_PX + 5));  // its corner's radius
        int32_t uneven = 0;
        for (int32_t y = 0; y < height; ++y) {
            for (int32_t x = within.x; x < within.end; ++x) {
                const bool has = picture_has(charge, x, y);
                uneven += has != picture_has(charge, within.x + within.end - 1 - x, y);
                uneven += has != picture_has(charge, x, height - 1 - y);
            }
        }
        HAC_CHECK_EQ_INT(uneven, 0);
    }
}

// Where the full part of a battery ends in its row `y`, from its left edge.
static int32_t end_in_row(const icon_t *charge, int32_t y)
{
    int32_t end = charge->width;
    while (end > 0 && !picture_has(charge, end - 1, y)) {
        --end;
    }
    return end;
}

// The full part's edge passes two pixels clear of a percentage's digits, beside or between them: a
// digit half black and half white is taken for another, a "68" for a "63".
static void no_digit_is_cut_by_the_charge(void)
{
    const int32_t left = BAR_SIGNS_BATTERY_X;
    const int32_t height = home_icons.battery.height;
    const int32_t top = BATTERY_MIDDLE - height / 2;
    air_reading_t r = widest_numbers();
    for (unsigned percent = 0u; percent <= 100u; ++percent) {
        r.battery_percent = measurement_ok((float)percent, RENDER_TS_MS, SOURCE_ID);
        r.battery_bars = (uint8_t)((percent * BATTERY_BARS + 50u) / 100u);
        render(&r);
        if (r.battery_bars == 0u || r.battery_bars == BATTERY_BARS) {
            continue;  // it has no edge
        }
        const icon_t *charge = &home_icons.charge[r.battery_bars];
        for (int32_t row = BATTERY_LINE_PX; row < height - BATTERY_LINE_PX; ++row) {
            const int32_t edge = left + end_in_row(charge, row);  // which its corners bring in
            HAC_CHECK(inked(edge - 2, top + row) && inked(edge - 1, top + row));
            HAC_CHECK(!inked(edge, top + row) && !inked(edge + 1, top + row));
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
    HAC_RUN(the_widest_times_fit_in_every_language);
    HAC_RUN(the_arrow_is_as_high_as_the_time);
    HAC_RUN(each_icon_changes_its_own_place_alone);
    HAC_RUN(the_way_to_the_menu_is_black_while_touch_works);
    HAC_RUN(the_bars_icons_stand_in_one_line);
    HAC_RUN(the_bars_signs_are_of_one_width_and_evenly_apart);
    HAC_RUN(touch_is_drawn_as_heavy_as_the_cloud);
    HAC_RUN(the_hand_is_as_dark_as_the_menu);
    HAC_RUN(the_menus_stripes_are_alike);
    HAC_RUN(wifis_parts_stand_evenly);
    HAC_RUN(wifi_fills_with_its_signal);
    HAC_RUN(what_is_off_is_crossed_out_in_grey);
    HAC_RUN(the_bolt_is_even_and_in_the_middle);
    HAC_RUN(the_bolt_is_whole_where_the_charge_ends_within_it);
    HAC_RUN(nothing_breaks_the_battery);
    HAC_RUN(the_charge_is_round_at_both_ends);
    HAC_RUN(no_digit_is_cut_by_the_charge);

    free(g_pixels);
    return hac_test_summary();
}
