// SPDX-License-Identifier: Apache-2.0
//
// The diagnostics screen is one table (core/ui/screen_diagnostics.h): from its first line to its
// last each column begins at one x. This holds it to that by pixels, and then renders the widest
// thing each column can say -- "restarting", "failures 999+", "restarts 999+", "Temperature",
// "unreliable", a source's name as long as a name can be, "drift -99.9 ppm", a network's name of 32
// octets, "-127 dBm", "255.255.255.255", "sent 999k+", "refused 999+", "last 28/12 23:58",
// "clock from --wall-time" -- with every line of the sources' section filled, and checks that
// nothing reaches the margins or a rule, that each column keeps clear of the next, and that every
// line stays a line of its own. The header is test_menu_header.c's.

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "frame/framebuffer.h"
#include "hac_test.h"
#include "ui/diagnostics_view.h"
#include "ui/fonts/font_roboto.h"
#include "ui/gfx.h"
#include "ui/ink.h"
#include "ui/language.h"
#include "ui/menu_parts.h"
#include "ui/screen_diagnostics.h"
#include "ui/view_model.h"

#define PANEL_W 960
#define PANEL_H 540

#define RULE_CLEARANCE 3
#define LINE_CLEARANCE 5     // of letters and digits
#define BRACKET_CLEARANCE 2  // of a name with a bracket, which may be any

// How far right of its pen a text's first glyph may begin: a "1" or a "-" stands in the middle of
// its width.
#define FIRST_GLYPH_MAX 5

// What a line is about, and what is said of it.
static const font_t *const k_name = &font_roboto_value_30;
static const font_t *const k_said = &font_roboto_diag_30;

static uint8_t g_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_fb;
static uint8_t g_alone_pixels[PANEL_W / 2 * PANEL_H];
static framebuffer_t g_alone;  // one text by itself, to know it by
static diag_view_t g_view;     // the view rendered last

static void render(const diag_view_t *v)
{
    screen_diagnostics_render(&g_fb, v, &languages[LANGUAGE_ENGLISH]);
}

static bool inked(int32_t x, int32_t y)
{
    return framebuffer_get_pixel(&g_fb, x, y) != INK_BACKGROUND;
}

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

static void set(char *dst, size_t cap, const char *src)
{
    strncpy(dst, src, cap - 1u);
    dst[cap - 1u] = '\0';
}

// Every line of the sources' section, every column at its widest: as many
// sources as leave room for both devices, then the devices.
static diag_view_t widest(const char *clock_source)
{
    diag_view_t v;
    memset(&v, 0, sizeof(v));
    v.slot_count = SCREEN_DIAG_SOURCE_LINES - DIAG_DEVICE_COUNT;
    for (size_t i = 0u; i < DIAG_MAX_SLOTS; ++i) {
        set(v.slots[i].name, sizeof(v.slots[i].name), "WWWWWWWWWWWWWWWWWWWWWWW");
        v.slots[i].state = "restarting";
        v.slots[i].trouble = true;
        set(v.slots[i].failures, sizeof(v.slots[i].failures), "999+");
        set(v.slots[i].restarts, sizeof(v.slots[i].restarts), "999+");
    }
    // The widest of the devices' words, and of their details: digits share
    // one width in this font, and "-" is wider than any digit's absence.
    static const char *const names[DIAG_DEVICE_COUNT] = {"touch", "rtc"};
    static const char *const details[DIAG_DEVICE_COUNT] = {"at 0xDD", "drift -99.9 ppm"};
    v.device_count = DIAG_DEVICE_COUNT;
    for (size_t i = 0u; i < DIAG_DEVICE_COUNT; ++i) {
        v.devices[i].name = names[i];
        v.devices[i].state = "starting";
        v.devices[i].trouble = true;
        set(v.devices[i].failures, sizeof(v.devices[i].failures), "999+");
        set(v.devices[i].detail, sizeof(v.devices[i].detail), details[i]);
    }
    v.power = "battery";
    set(v.battery, sizeof(v.battery), "100 %");
    set(v.battery_mv, sizeof(v.battery_mv), "6600 mV");  // the ADC's whole range, divided by 2
    static const char *const labels[VM_FIELD_COUNT] = {"CO2", "Temperature", "Humidity", "Pressure",
                                                       "IAQ"};
    for (size_t i = 0u; i < VM_FIELD_COUNT; ++i) {
        v.fields[i].label = labels[i];
        v.fields[i].status = "warm";
        set(v.fields[i].note, sizeof(v.fields[i].note), "follows WWWWWWWWWWWWWWWWWWWWWWW");
        set(v.fields[i].source, sizeof(v.fields[i].source), "WWWWWWWWWWWWWWWWWWWWWWW");
        v.fields[i].trouble = true;
    }
    v.fields[VM_FIELD_CO2].label = "Temperature";  // the widest label on every line
    v.clock_set = true;
    v.clock_source = clock_source;
    v.card_state = "recording";
    v.card_trouble = true;
    set(v.card_size, sizeof(v.card_size), "SDXC 1023 MB");
    set(v.card_free, sizeof(v.card_free), "1023 MB free");

    // The network at its widest. Digits share one width in this font, so one
    // address and one dated time stand for all.
    v.network_present = true;
    v.wifi_state = "joining";
    v.wifi_trouble = true;
    memset(v.ssid, 'W', PORT_NET_SSID_MAX);
    v.ssid[PORT_NET_SSID_MAX] = '\0';
    set(v.rssi, sizeof(v.rssi), "-127 dBm");
    set(v.address, sizeof(v.address), "255.255.255.255");
    v.broker_state = "offline";
    v.broker_trouble = true;
    set(v.sent, sizeof(v.sent), "sent 999k+");
    set(v.refused, sizeof(v.refused), "refused 999+");
    v.refused_trouble = true;
    set(v.last, sizeof(v.last), "last 28/12 23:58");
    return v;
}

// The rows a line of text at baseline `y` inks, brackets and all.
#define LINE_TOP(y) ((y) - 25)
#define LINE_BOTTOM(y) ((y) + 6)

// How far left of its pen position a glyph may ink: a column's own text starting with "j" or "J"
// reaches back into the gap before it by that much, which says nothing about the column before.
static int32_t widest_left_bearing(void)
{
    int32_t widest = 0;
    for (uint32_t ascii = ' '; ascii <= '~'; ++ascii) {
        const int32_t of_a_name = -(int32_t)font_glyph(k_name, ascii)->x_offset;
        const int32_t back = -(int32_t)font_glyph(k_said, ascii)->x_offset;
        widest = (of_a_name > widest) ? of_a_name : widest;
        widest = (back > widest) ? back : widest;
    }
    return widest;
}

static int32_t at_least(int32_t a, int32_t b)
{
    return (a > b) ? a : b;
}

// The column boundaries of one section's lines: the strip before each
// column's left end stays clear -- but for what the column's own first glyph
// may reach back into it.
static void check_columns(const int32_t *xs, size_t n, int32_t y0, int32_t y1, const char *what)
{
    const int32_t bearing = widest_left_bearing();
    for (size_t i = 1u; i < n; ++i) {
        const bool ok = clear(xs[i] - SCREEN_DIAG_COLUMN_GAP, y0, xs[i] - 1 - bearing, y1);
        hac_test_check(ok, "a column keeps clear of the next", what, __LINE__);
    }
}

static void check_layout(const char *what)
{
    const int32_t m = SCREEN_DIAG_MARGIN;
    const int32_t rule = SCREEN_DIAG_RULE_PX;

    bool ok = clear(0, 0, m - 1, PANEL_H - 1) && clear(PANEL_W - m, 0, PANEL_W - 1, PANEL_H - 1);
    hac_test_check(ok, "nothing in the left or right margin", what, __LINE__);
    hac_test_check(clear(0, 0, PANEL_W - 1, 5), "nothing in the top margin", what, __LINE__);
    hac_test_check(clear(0, PANEL_H - 10, PANEL_W - 1, PANEL_H - 1), "nothing in the bottom margin",
                   what, __LINE__);

    const int32_t rules[] = {MENU_HEADER_H - rule, SCREEN_DIAG_SLOTS_RULE_Y,
                             SCREEN_DIAG_FIELDS_RULE_Y};
    for (size_t i = 0u; i < sizeof(rules) / sizeof(rules[0]); ++i) {
        ok = clear(m, rules[i] - RULE_CLEARANCE, PANEL_W - m - 1, rules[i] - 1) &&
             clear(m, rules[i] + rule, PANEL_W - m - 1, rules[i] + rule + RULE_CLEARANCE - 1);
        hac_test_check(ok, "text clears the rules", what, __LINE__);
    }

    const int32_t slots_top = MENU_HEADER_H;
    const int32_t slots_bottom = SCREEN_DIAG_SLOTS_RULE_Y - 1;
    const int32_t fields_top = SCREEN_DIAG_SLOTS_RULE_Y + rule;
    const int32_t fields_bottom = SCREEN_DIAG_FIELDS_RULE_Y - 1;

    hac_test_check(count_bands(m, slots_top, PANEL_W - m - 1, slots_bottom, LINE_CLEARANCE) ==
                       (int)SCREEN_DIAG_SOURCE_LINES,
                   "every source's and device's line stays a line of its own", what, __LINE__);
    hac_test_check(count_bands(m, fields_top, PANEL_W - m - 1, fields_bottom, LINE_CLEARANCE) ==
                       (int)VM_FIELD_COUNT,
                   "every reading's line stays a line of its own", what, __LINE__);

    const int32_t cols[] = {SCREEN_DIAG_NAME_X, SCREEN_DIAG_STATE_X, SCREEN_DIAG_DETAIL_X,
                            SCREEN_DIAG_LAST_X};
    check_columns(cols, 4u, slots_top, slots_bottom, what);
    check_columns(cols, 4u, fields_top, fields_bottom, what);

    // The network's two lines, the card's and the power's below the last rule.
    const int32_t bottom_top = SCREEN_DIAG_FIELDS_RULE_Y + rule;
    hac_test_check(count_bands(m, bottom_top, PANEL_W - m - 1, PANEL_H - 1, LINE_CLEARANCE) == 4,
                   "the network's lines, the card's and the power's stay lines of their own", what,
                   __LINE__);
    const diag_view_t *v = &g_view;
    check_columns(cols, 4u, LINE_TOP(SCREEN_DIAG_WIFI_BASELINE),
                  LINE_BOTTOM(SCREEN_DIAG_WIFI_BASELINE), what);
    check_columns(cols, 4u, LINE_TOP(SCREEN_DIAG_CARD_BASELINE),
                  LINE_BOTTOM(SCREEN_DIAG_CARD_BASELINE), what);

    // The two texts that may run over their column.
    const int32_t refused_end = SCREEN_DIAG_DETAIL_X + gfx_measure_text(k_said, v->sent) +
                                SCREEN_DIAG_COLUMN_GAP + gfx_measure_text(k_said, v->refused);
    const int32_t mqtt_cols[] = {
        SCREEN_DIAG_NAME_X, SCREEN_DIAG_STATE_X, SCREEN_DIAG_DETAIL_X,
        at_least(SCREEN_DIAG_LAST_X, refused_end + SCREEN_DIAG_COLUMN_GAP)};
    check_columns(mqtt_cols, 4u, LINE_TOP(SCREEN_DIAG_MQTT_BASELINE),
                  LINE_BOTTOM(SCREEN_DIAG_MQTT_BASELINE), what);
    char clock[40] = "clock not set";
    if (v->clock_set) {
        (void)snprintf(clock, sizeof(clock), "clock from %s", v->clock_source);
    }
    const int32_t clock_x = PANEL_W - m - gfx_measure_text_ink(k_said, clock);
    const int32_t power_cols[] = {SCREEN_DIAG_NAME_X, SCREEN_DIAG_STATE_X, SCREEN_DIAG_DETAIL_X,
                                  -at_least(-SCREEN_DIAG_LAST_X, -clock_x)};
    check_columns(power_cols, 4u, LINE_TOP(SCREEN_DIAG_POWER_BASELINE),
                  LINE_BOTTOM(SCREEN_DIAG_POWER_BASELINE), what);
}

// What the board says on an ordinary day.
static diag_view_t ordinary(void)
{
    static const char *const labels[VM_FIELD_COUNT] = {"CO2", "Temperature", "Humidity", "Pressure",
                                                       "IAQ"};
    static const char *const names[] = {"scd4x", "bme68x_bsec"};
    diag_view_t v;
    memset(&v, 0, sizeof(v));
    v.slot_count = 2u;
    for (size_t i = 0u; i < 2u; ++i) {
        set(v.slots[i].name, sizeof(v.slots[i].name), names[i]);
        v.slots[i].state = "running";
        set(v.slots[i].failures, sizeof(v.slots[i].failures), "0");
        set(v.slots[i].restarts, sizeof(v.slots[i].restarts), "0");
    }
    v.device_count = DIAG_DEVICE_COUNT;
    v.devices[0] = (diag_device_view_t){
        .name = "touch", .state = "running", .failures = "0", .detail = "at 0x5D"};
    v.devices[1] = (diag_device_view_t){
        .name = "rtc", .state = "running", .failures = "0", .detail = "drift -20.8 ppm"};
    for (size_t i = 0u; i < VM_FIELD_COUNT; ++i) {
        v.fields[i].label = labels[i];
        v.fields[i].status = "ok";
        set(v.fields[i].note, sizeof(v.fields[i].note), "waits for scd4x");
        set(v.fields[i].source, sizeof(v.fields[i].source), "bme68x_bsec");
    }
    v.network_present = true;
    v.wifi_state = "up";
    set(v.ssid, sizeof(v.ssid), "Router-24_5G");
    set(v.rssi, sizeof(v.rssi), "-61 dBm");
    set(v.address, sizeof(v.address), "192.168.0.10");
    v.broker_state = "online";
    set(v.sent, sizeof(v.sent), "sent 1537");
    set(v.refused, sizeof(v.refused), "refused 0");
    set(v.last, sizeof(v.last), "last 14:07");
    v.clock_set = true;
    v.clock_source = "sntp";
    v.power = "battery";
    set(v.battery, sizeof(v.battery), "74 %");
    set(v.battery_mv, sizeof(v.battery_mv), "3976 mV");
    v.card_state = "recording";
    set(v.card_size, sizeof(v.card_size), "SDHC 14.4 GB");
    set(v.card_free, sizeof(v.card_free), "14.2 GB free");
    return v;
}

// The text that begins in the column at `x` of the line at `y`: how far right of it, or -1 for a
// column with nothing in it.
static int32_t begins_after(int32_t x, int32_t y)
{
    for (int32_t dx = 0; dx <= 2 * SCREEN_DIAG_COLUMN_GAP; ++dx) {
        if (!clear(x + dx, LINE_TOP(y), x + dx, LINE_BOTTOM(y))) {
            return dx;
        }
    }
    return -1;
}

static void check_beginnings(const char *what)
{
    static const int32_t k_lines[] = {
        SCREEN_DIAG_SLOTS_BASELINE,
        SCREEN_DIAG_SLOTS_BASELINE + SCREEN_DIAG_PITCH,
        SCREEN_DIAG_SLOTS_BASELINE + 2 * SCREEN_DIAG_PITCH,
        SCREEN_DIAG_SLOTS_BASELINE + 3 * SCREEN_DIAG_PITCH,
        SCREEN_DIAG_FIELDS_BASELINE,
        SCREEN_DIAG_FIELDS_BASELINE + SCREEN_DIAG_PITCH,
        SCREEN_DIAG_FIELDS_BASELINE + 2 * SCREEN_DIAG_PITCH,
        SCREEN_DIAG_FIELDS_BASELINE + 3 * SCREEN_DIAG_PITCH,
        SCREEN_DIAG_FIELDS_BASELINE + 4 * SCREEN_DIAG_PITCH,
        SCREEN_DIAG_WIFI_BASELINE,
        SCREEN_DIAG_MQTT_BASELINE,
        SCREEN_DIAG_CARD_BASELINE,
        SCREEN_DIAG_POWER_BASELINE,
    };
    static const int32_t k_columns[] = {SCREEN_DIAG_NAME_X, SCREEN_DIAG_STATE_X,
                                        SCREEN_DIAG_DETAIL_X, SCREEN_DIAG_LAST_X};
    for (size_t line = 0u; line < sizeof(k_lines) / sizeof(k_lines[0]); ++line) {
        for (size_t c = 0u; c < 4u; ++c) {
            const int32_t dx = begins_after(k_columns[c], k_lines[line]);
            hac_test_check(dx >= 0 && dx <= FIRST_GLYPH_MAX, "a text begins at its column's x",
                           what, (int)k_lines[line]);
        }
    }
}

// From the sensors to the power each column begins at one x, a dash's too.
static void every_line_has_the_same_columns(void)
{
    g_view = ordinary();
    render(&g_view);
    check_layout("an ordinary day");
    check_beginnings("an ordinary day");
    for (size_t i = 0u; i < VM_FIELD_COUNT; ++i) {
        set(g_view.fields[i].note, sizeof(g_view.fields[i].note), "-");
        g_view.fields[i].source[0] = '\0';
    }
    render(&g_view);
    check_beginnings("nothing measured yet");
}

// Where a column has two texts, the second begins a gap after the first.
static void two_texts_of_a_column_stay_apart(void)
{
    g_view = ordinary();
    render(&g_view);
    const struct {
        int32_t y;
        const char *first;
    } k_pairs[] = {
        {SCREEN_DIAG_WIFI_BASELINE, g_view.ssid},
        {SCREEN_DIAG_MQTT_BASELINE, g_view.sent},
        {SCREEN_DIAG_POWER_BASELINE, g_view.battery},
    };
    for (size_t i = 0u; i < sizeof(k_pairs) / sizeof(k_pairs[0]); ++i) {
        const int32_t end = SCREEN_DIAG_DETAIL_X + gfx_measure_text(k_said, k_pairs[i].first);
        const int32_t second = end + SCREEN_DIAG_COLUMN_GAP;
        const int32_t dx = begins_after(second, k_pairs[i].y);
        hac_test_check(clear(end, LINE_TOP(k_pairs[i].y), second - 1, LINE_BOTTOM(k_pairs[i].y)) &&
                           dx >= 0 && dx <= FIRST_GLYPH_MAX,
                       "the second text begins a gap after the first", k_pairs[i].first, __LINE__);
    }
}

// ... and nothing of it is shortened.
static void an_ordinary_day_is_said_whole(void)
{
    const int32_t detail = SCREEN_DIAG_LAST_X - SCREEN_DIAG_COLUMN_GAP - SCREEN_DIAG_DETAIL_X;
    g_view = ordinary();
    render(&g_view);
    HAC_CHECK(gfx_measure_text_ink(k_name, "bme68x_bsec") <=
              SCREEN_DIAG_STATE_X - SCREEN_DIAG_COLUMN_GAP - SCREEN_DIAG_NAME_X);
    HAC_CHECK(gfx_measure_text_ink(k_said, "from bme68x_bsec") <=
              PANEL_W - SCREEN_DIAG_MARGIN - SCREEN_DIAG_LAST_X);
    HAC_CHECK(gfx_measure_text(k_said, g_view.ssid) + SCREEN_DIAG_COLUMN_GAP +
                  gfx_measure_text_ink(k_said, g_view.rssi) <=
              detail);
    HAC_CHECK(gfx_measure_text(k_said, "sent 999k") + SCREEN_DIAG_COLUMN_GAP +
                  gfx_measure_text_ink(k_said, "refused 99") <=
              detail);
}

static void the_widest_texts_fit(void)
{
    // The simulator's, wider than its column, and the board's.
    static const char *const sources[] = {"--wall-time", "console", "sntp", "rtc", "kept"};
    for (size_t i = 0u; i < sizeof(sources) / sizeof(sources[0]); ++i) {
        g_view = widest(sources[i]);
        render(&g_view);
        check_layout(sources[i]);
    }
    g_view.clock_set = false;
    g_view.clock_source = NULL;
    render(&g_view);
    check_layout("the clock not set");
}

// Every word of the card's.
static void every_state_of_the_card_fits(void)
{
    static const char *const words[] = {"recording", "waiting", "off",     "no card", "full",
                                        "failed",    "no FAT",  "ejected", "USB disk"};
    for (size_t i = 0u; i < sizeof(words) / sizeof(words[0]); ++i) {
        g_view = widest("sntp");
        g_view.card_state = words[i];
        render(&g_view);
        check_layout(words[i]);
    }
}

// Every state word in each line, the longest text in the others; and the
// lines without telemetry.
static void every_network_word_fits(void)
{
    static const char *const wifi[] = {"up", "joining", "failed", "off", "-"};
    static const char *const broker[] = {"online", "offline", "off"};
    for (size_t i = 0u; i < sizeof(wifi) / sizeof(wifi[0]); ++i) {
        for (size_t j = 0u; j < sizeof(broker) / sizeof(broker[0]); ++j) {
            g_view = widest("--wall-time");
            g_view.wifi_state = wifi[i];
            g_view.broker_state = broker[j];
            render(&g_view);
            check_layout(wifi[i]);
        }
    }
    g_view = widest("sntp");
    g_view.network_present = false;
    g_view.wifi_state = "off";
    g_view.broker_state = "off";
    g_view.ssid[0] = '\0';
    g_view.rssi[0] = '\0';
    g_view.address[0] = '\0';
    g_view.sent[0] = '\0';
    g_view.refused[0] = '\0';
    g_view.last[0] = '\0';
    render(&g_view);
    check_layout("no telemetry");
}

// The network's name is shortened to what its signal leaves it of the column.
static void a_long_network_name_is_shortened_to_its_column(void)
{
    const int32_t top = LINE_TOP(SCREEN_DIAG_WIFI_BASELINE);
    const int32_t bottom = LINE_BOTTOM(SCREEN_DIAG_WIFI_BASELINE);
    g_view = widest("sntp");
    g_view.address[0] = '\0';  // nothing in the next column: only this one's texts could be there
    render(&g_view);
    HAC_CHECK(clear(SCREEN_DIAG_LAST_X - SCREEN_DIAG_COLUMN_GAP, top, PANEL_W - 1, bottom));
    // The signal is there whole, its end within the width of a "W" of the column's.
    HAC_CHECK(
        !clear(SCREEN_DIAG_LAST_X - 3 * SCREEN_DIAG_COLUMN_GAP, top, SCREEN_DIAG_LAST_X, bottom));
}

// Whether `text`, begun at x, stands there whole with nothing else over it.
static bool stands_at(int32_t x, int32_t baseline, const char *text)
{
    framebuffer_clear(&g_alone, INK_BACKGROUND);
    (void)gfx_draw_text(&g_alone, x, baseline, k_said, text, INK_PRIMARY);
    const gfx_ink_t ink = gfx_text_ink(k_said, text);
    for (int32_t y = LINE_TOP(baseline); y <= LINE_BOTTOM(baseline); ++y) {
        for (int32_t at = x + ink.left; at < x + ink.left + ink.width; ++at) {
            if (inked(at, y) != (framebuffer_get_pixel(&g_alone, at, y) != INK_BACKGROUND)) {
                return false;
            }
        }
    }
    return true;
}

// The signal follows the name, and never nearer to the address than a gap: spaces at a name's end
// draw nothing, and take the pen on all the same.
static void the_signal_keeps_clear_of_the_address(void)
{
    static const char k_signal[] = "-61 dBm";
    static const struct {
        const char *name;
        bool follows;  // a gap after the name; or else as far right as it may
    } k_cases[] = {
        {"sim-ap", true},
        {"", true},
        {"Pavetra", true},
        {"Pavetra Home", false},  // whole, and as wide as its room
        {"Pavetra Home  ", false},
        {"Pavetra Home    Guest", false},  // shortened to its spaces
        {"                                ", false},
        {"WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW", false},
    };
    const int32_t gap = SCREEN_DIAG_LAST_X - SCREEN_DIAG_COLUMN_GAP;
    const int32_t latest = gap - gfx_measure_text_ink(k_said, k_signal);
    for (size_t i = 0u; i < sizeof(k_cases) / sizeof(k_cases[0]); ++i) {
        const char *name = k_cases[i].name;
        g_view = widest("sntp");
        set(g_view.ssid, sizeof(g_view.ssid), name);
        set(g_view.rssi, sizeof(g_view.rssi), k_signal);
        render(&g_view);
        const int32_t x =
            k_cases[i].follows
                ? SCREEN_DIAG_DETAIL_X + gfx_measure_text(k_said, name) + SCREEN_DIAG_COLUMN_GAP
                : latest;
        hac_test_check(stands_at(x, SCREEN_DIAG_WIFI_BASELINE, k_signal), "the signal, whole", name,
                       __LINE__);
        hac_test_check(clear(gap, LINE_TOP(SCREEN_DIAG_WIFI_BASELINE), SCREEN_DIAG_LAST_X - 1,
                             LINE_BOTTOM(SCREEN_DIAG_WIFI_BASELINE)),
                       "a gap before the address", name, __LINE__);
    }
}

static void a_long_name_is_shortened_to_its_column(void)
{
    diag_view_t v = widest("sntp");
    g_view = v;
    render(&v);
    // The name's column ends a gap before the state's.
    const int32_t top = MENU_HEADER_H;
    HAC_CHECK(clear(SCREEN_DIAG_STATE_X - SCREEN_DIAG_COLUMN_GAP, top, SCREEN_DIAG_STATE_X - 1,
                    SCREEN_DIAG_SLOTS_RULE_Y - 1));
    // And a source's name runs no further than the margin.
    HAC_CHECK(clear(PANEL_W - SCREEN_DIAG_MARGIN, 0, PANEL_W - 1, PANEL_H - 1));
}

// Any character may be in a network's name, and the deepest and the highest keep to their line.
static void a_name_in_brackets_stays_a_line_of_its_own(void)
{
    g_view = widest("sntp");
    set(g_view.ssid, sizeof(g_view.ssid), "($[{|}])");
    render(&g_view);
    HAC_CHECK_EQ_INT(count_bands(SCREEN_DIAG_MARGIN, SCREEN_DIAG_FIELDS_RULE_Y,
                                 PANEL_W - SCREEN_DIAG_MARGIN - 1, PANEL_H - 1, BRACKET_CLEARANCE),
                     1 + 4);  // the rule, and the lines under it
}

// What the board's two sources have it say, whole.
static void every_note_of_the_board_s_fits(void)
{
    static const char *const notes[] = {"unreliable", "waits for scd4x", "as measured",
                                        "follows scd4x"};
    const int32_t room = SCREEN_DIAG_LAST_X - SCREEN_DIAG_COLUMN_GAP - SCREEN_DIAG_DETAIL_X;
    for (size_t i = 0u; i < sizeof(notes) / sizeof(notes[0]); ++i) {
        hac_test_check(gfx_measure_text_ink(k_said, notes[i]) <= room, notes[i], __FILE__,
                       __LINE__);
    }
}

static int source_section_lines(const diag_view_t *v)
{
    render(v);
    const int32_t top = MENU_HEADER_H;
    return count_bands(SCREEN_DIAG_MARGIN, top, PANEL_W - SCREEN_DIAG_MARGIN - 1,
                       SCREEN_DIAG_SLOTS_RULE_Y - 1, LINE_CLEARANCE);
}

// No sources: the line that says so, then the devices.
static void no_sources_says_so(void)
{
    diag_view_t v = widest("sntp");
    v.slot_count = 0u;
    v.device_count = 0u;
    HAC_CHECK_EQ_INT(source_section_lines(&v), 1);
    v.device_count = DIAG_DEVICE_COUNT;
    HAC_CHECK_EQ_INT(source_section_lines(&v), 1 + (int)DIAG_DEVICE_COUNT);
}

// The section holds SCREEN_DIAG_SOURCE_LINES lines, the sources first: with as
// many sources as it has lines, the devices are not drawn -- over the rule or
// the readings least of all.
static void the_sources_come_first_and_the_devices_while_room_remains(void)
{
    diag_view_t v = widest("sntp");
    v.slot_count = DIAG_MAX_SLOTS;
    g_view = v;
    HAC_CHECK_EQ_INT(source_section_lines(&v), (int)SCREEN_DIAG_SOURCE_LINES);
    check_layout("four sources, two devices");
    v.slot_count = SCREEN_DIAG_SOURCE_LINES - 1u;
    g_view = v;
    HAC_CHECK_EQ_INT(source_section_lines(&v), (int)SCREEN_DIAG_SOURCE_LINES);
    check_layout("three sources, two devices");
    v.slot_count = 1u;
    v.device_count = 1u;
    HAC_CHECK_EQ_INT(source_section_lines(&v), 2);
}

// The battery's every form, beside the widest clock.
static void every_battery_text_fits(void)
{
    static const char *const texts[] = {"100 %", "n/a", "ERR", "stale", "warm", ""};
    for (size_t i = 0u; i < sizeof(texts) / sizeof(texts[0]); ++i) {
        g_view = widest("--wall-time");
        set(g_view.battery, sizeof(g_view.battery), texts[i]);
        render(&g_view);
        check_layout(texts[i]);
        g_view.battery_mv[0] = '\0';
        render(&g_view);
        check_layout(texts[i]);
    }
}

// The held link is in no line of this screen (docs/adr/0034): the MQTT line says
// it, and the header has its sign. Same facts, only the held link differs -- the same lines, and
// diag_view_equal() says so, so no redraw is due for them: one due for
// something the screen does not draw renders the frame, raises the panel's
// rail and finds nothing to flush. The first version of the network's lines
// had such redraws (docs/adr/0031), then tried again every second until the
// screen timed out (docs/adr/0044).
static void the_held_link_is_in_none_of_its_lines(void)
{
    static const link_status_t k_links[] = {LINK_UNKNOWN, LINK_NO_WIFI, LINK_NO_BROKER,
                                            LINK_ONLINE};
    enum { N = sizeof(k_links) / sizeof(k_links[0]) };
    static uint8_t frames[N][PANEL_W / 2 * PANEL_H];
    air_reading_t r;
    air_reading_init(&r);
    const diag_network_t n = {.present = true, .has_net = true, .net = NET_UP, .rssi_dbm = -61};
    static diag_view_t views[N];
    for (size_t i = 0u; i < N; ++i) {
        r.link = k_links[i];
        const diag_facts_t f = {.reading = &r, .network = n};
        diag_view_build(&views[i], &f);
        render(&views[i]);
        memcpy(frames[i], g_pixels, sizeof(g_pixels));
    }
    for (size_t i = 1u; i < N; ++i) {
        hac_test_check(memcmp(frames[0], frames[i], sizeof(g_pixels)) == 0 &&
                           diag_view_equal(&views[0], &views[i]),
                       link_status_name(k_links[i]), link_status_name(k_links[0]), __LINE__);
    }
}

int main(void)
{
    framebuffer_init(&g_fb, g_pixels, sizeof(g_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    framebuffer_init(&g_alone, g_alone_pixels, sizeof(g_alone_pixels), PANEL_W, PANEL_H,
                     PIXFMT_GRAY4);
    HAC_RUN(every_line_has_the_same_columns);
    HAC_RUN(an_ordinary_day_is_said_whole);
    HAC_RUN(two_texts_of_a_column_stay_apart);
    HAC_RUN(the_widest_texts_fit);
    HAC_RUN(every_state_of_the_card_fits);
    HAC_RUN(every_network_word_fits);
    HAC_RUN(a_long_network_name_is_shortened_to_its_column);
    HAC_RUN(the_signal_keeps_clear_of_the_address);
    HAC_RUN(a_name_in_brackets_stays_a_line_of_its_own);
    HAC_RUN(the_held_link_is_in_none_of_its_lines);
    HAC_RUN(a_long_name_is_shortened_to_its_column);
    HAC_RUN(every_note_of_the_board_s_fits);
    HAC_RUN(no_sources_says_so);
    HAC_RUN(the_sources_come_first_and_the_devices_while_room_remains);
    HAC_RUN(every_battery_text_fits);
    return hac_test_summary();
}
