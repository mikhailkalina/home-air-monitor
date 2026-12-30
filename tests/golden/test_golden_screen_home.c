// SPDX-License-Identifier: Apache-2.0
//
// The home screen at the panel's real 960x540, byte-compared against
// tests/golden/screen_home_*.bin.
//
// A settled room in every style and layout (docs/adr/0060-styles-and-layouts.md), as
// screen_home_<style>_<layout>; and of the rest, what a change of the drawing is most likely
// to break. In each style, in one of its layouts:
//
//   ..._bad_air  the warnings, requirements 9.2: CO2 with four digits and "Poor!", IAQ with
//                three and "Poor", each on its black plate; and in one more, by a face alone
//   ..._trouble  a number that is old, one on a scale not calibrated yet, a sensor that warms
//                up and one that has failed, requirements 9.2, 13.1 and 15.1; and numbers
//                newer than the last report's, the cloud's dots
//
// The bar and what is not a style's, in the look a new device has
// (docs/adr/0057-the-home-screen-in-icons.md has what each icon says):
//
//   warmup   a cold start: no garbage numbers before the SCD41 and the BME68x have settled,
//            and nothing known yet of the clock, the battery, the card and the link
//   no_bsec  no BSEC linked, requirements 17.2: raw gas resistance in IAQ's place, under its
//            own name
//   updated_yesterday  every quantity stale since late the evening before, "15.10 23:58"
//            (docs/adr/0023-wall-clock-and-the-time-of-the-last-update.md)
//   no_broker  the Wi-Fi up and no MQTT session for a minute
//            (docs/adr/0031-the-network-on-the-screen.md)
//   no_wifi  ... and with no Wi-Fi either
//   usb      on a PC's USB: a bolt in the battery, no percentage the charger's voltage would
//            fake (docs/adr/0043-usb-sensed-and-the-rail-down-when-idle.md), a serial port to
//            the PC, touch answered, and the seconds after the time
//   usb_disk ... the card lent to it as a disk (docs/adr/0036-the-card-as-a-usb-disk.md),
//            and paused for it: the bar at its fullest
//   touch    on a battery after a press of the button: a touch is answered
//            (docs/adr/0025-touch-input-gt911.md), and the last report is with the broker,
//            its session over (docs/adr/0052-the-battery-policy.md)
//   behind   on a battery: the numbers are newer than the last report's
//   fahrenheit_inhg  the units that take the most room
//
// What the card is at (docs/adr/0064-the-card-on-the-screen.md) is in the same frames: searched for
// in warmup, absent in no_broker, a failure in no_wifi, lent in usb_disk, ejected in touch, with
// little room in behind, full in ..._trouble, and recorded to in the rest.
//
// And in some of the languages (docs/adr/0061-ten-languages.md), each in another style:
//
//   belarusian  bad air, "мм", and gas resistance in "кОм": Cyrillic in every font
//   german      Climate, whose names are in full, since the evening before: "15.10. 23:58"
//   lithuanian  a list, whose third word is the widest of any
//
// Run with UPDATE_GOLDEN=1 to adopt an intentional rendering change:
//   UPDATE_GOLDEN=1 ./build/host-debug/tests/golden/test_golden_screen_home

#ifndef HAC_GOLDEN_DIR
#error "HAC_GOLDEN_DIR must be defined by the build (see tests/golden/CMakeLists.txt)"
#endif
#ifndef HAC_DUMP_DIR
#error "HAC_DUMP_DIR must be defined by the build (see tests/golden/CMakeLists.txt)"
#endif

#include <stddef.h>
#include <stdint.h>

#include "config/look.h"
#include "domain/civil_time.h"
#include "frame/framebuffer.h"
#include "golden_check.h"
#include "hac_test.h"
#include "ui/screen_home.h"
#include "ui/view_model.h"

// The ED047TC1 as the core sees it (docs/hardware/board_notes.md).
#define PANEL_WIDTH 960
#define PANEL_HEIGHT 540
#define PANEL_STRIDE (PANEL_WIDTH / 2)  // GRAY4, two pixels per byte

#define SAMPLE_TS_MS 60000u
#define RENDER_TS_MS 72000u  // 12 s after the sample: fresh

// The wall time read with RENDER_TS_MS: 2026-10-16T11:07:42Z, 14:07:42 in
// Vilnius -- so the sample was taken at 14:07:30.
#define RENDER_WALL_MS 1792148862000u

// How old a reading is that was measured at 23:58:10 the evening before: 14 h 9 min 32 s
// before the wall time read with it.
#define EVENING_BEFORE_MS ((14u * 3600u + 9u * 60u + 32u) * 1000u)

// The device's zone (apps/firmware_esp32/main/main.c).
#define VILNIUS_STANDARD_MIN 120

static uint8_t g_pixels[PANEL_STRIDE * PANEL_HEIGHT];

// `render_ts_ms` is the monotonic time the reading's wall time was read at.
static void render_look_and_check(const air_reading_t *reading, uint64_t render_ts_ms,
                                  const look_t *look, const char *name)
{
    framebuffer_t fb;
    framebuffer_init(&fb, g_pixels, sizeof(g_pixels), PANEL_WIDTH, PANEL_HEIGHT, PIXFMT_GRAY4);

    const time_zone_t vilnius = time_zone_eu(VILNIUS_STANDARD_MIN);
    view_model_t vm;
    view_model_build(&vm, reading, render_ts_ms, &vilnius, look);
    screen_home_render(&fb, &vm, look);

    HAC_CHECK(golden_check_framebuffer(&fb, HAC_GOLDEN_DIR, HAC_DUMP_DIR, name));
}

static void render_at_and_check(const air_reading_t *reading, uint64_t render_ts_ms,
                                const char *name)
{
    const look_t look = look_default();
    render_look_and_check(reading, render_ts_ms, &look, name);
}

static void render_and_check(const air_reading_t *reading, const char *name)
{
    render_at_and_check(reading, RENDER_TS_MS, name);
}

// A settled room, a device with nothing to complain of.
static air_reading_t base_reading(void)
{
    air_reading_t r;

    air_reading_init(&r);
    r.air.co2_ppm = measurement_ok(938.0f, SAMPLE_TS_MS, 1u);
    r.air.temperature_c = measurement_ok(23.4f, SAMPLE_TS_MS, 2u);
    r.air.humidity_rh = measurement_ok(45.2f, SAMPLE_TS_MS, 2u);
    r.air.pressure_hpa = measurement_ok(1012.8f, SAMPLE_TS_MS, 2u);
    r.air.iaq = measurement_ok(84.0f, SAMPLE_TS_MS, 2u);
    r.battery_percent = measurement_ok(87.0f, SAMPLE_TS_MS, 3u);
    r.battery_bars = 3u;
    r.card = CARD_RECORDING;
    r.link = LINK_ONLINE;
    r.wifi_rssi_dbm = -61;
    r.wall_time_ms = RENDER_WALL_MS;
    return r;
}

static look_t look_of(style_id_t style, layout_id_t layout)
{
    look_t look = look_default();
    look.chosen[LOOK_STYLE] = (uint8_t)style;
    look.chosen[LOOK_LAYOUT] = (uint8_t)layout;
    return look;
}

static void render_in(style_id_t style, layout_id_t layout, const air_reading_t *reading,
                      const char *name)
{
    const look_t look = look_of(style, layout);
    render_look_and_check(reading, RENDER_TS_MS, &look, name);
}

static void a_settled_room_in_every_look(void)
{
    static const char *const k_names[STYLE_COUNT][LAYOUT_COUNT] = {
        [STYLE_LINES] = {[LAYOUT_AIR] = "screen_home_lines_air",
                         [LAYOUT_CLIMATE] = "screen_home_lines_climate"},
        [STYLE_CARDS] = {[LAYOUT_AIR] = "screen_home_cards_air",
                         [LAYOUT_CLIMATE] = "screen_home_cards_climate"},
        [STYLE_LIST] =
            {[LAYOUT_AIR] = "screen_home_list_air", [LAYOUT_CLIMATE] = "screen_home_list_climate"},
    };
    const air_reading_t r = base_reading();
    for (unsigned style = 0u; style < STYLE_COUNT; ++style) {
        for (unsigned layout = 0u; layout < LAYOUT_COUNT; ++layout) {
            render_in((style_id_t)style, (layout_id_t)layout, &r, k_names[style][layout]);
        }
    }
}

static void bad_air(void)
{
    air_reading_t r = base_reading();
    r.air.co2_ppm = measurement_ok(2050.0f, SAMPLE_TS_MS, 1u);
    r.air.iaq = measurement_ok(178.0f, SAMPLE_TS_MS, 2u);
    r.wifi_rssi_dbm = -71;
    render_in(STYLE_LINES, LAYOUT_AIR, &r, "screen_home_lines_bad_air");
    render_in(STYLE_LINES, LAYOUT_CLIMATE, &r, "screen_home_lines_climate_bad_air");
    render_in(STYLE_CARDS, LAYOUT_AIR, &r, "screen_home_cards_bad_air");
    render_in(STYLE_LIST, LAYOUT_CLIMATE, &r, "screen_home_list_bad_air");
}

static void trouble(void)
{
    air_reading_t r = base_reading();
    r.air.co2_ppm.status = VAL_STALE;
    r.air.temperature_c = measurement_status(VAL_WARMUP, SAMPLE_TS_MS, 2u);
    r.air.humidity_rh = measurement_status(VAL_ERROR, SAMPLE_TS_MS, 2u);
    r.air.iaq = measurement_ok(128.0f, SAMPLE_TS_MS, 2u);
    r.air.iaq.accuracy = ACC_LOW;
    r.link = LINK_SENT;
    r.unreported = true;
    r.wifi_rssi_dbm = -80;
    r.card = CARD_FULL;
    render_in(STYLE_LINES, LAYOUT_AIR, &r, "screen_home_lines_trouble");
    render_in(STYLE_CARDS, LAYOUT_CLIMATE, &r, "screen_home_cards_trouble");
    render_in(STYLE_LIST, LAYOUT_AIR, &r, "screen_home_list_trouble");
}

static void without_bsec(void)
{
    air_reading_t r = base_reading();

    // Nothing provides an IAQ, and the BME68x's raw gas resistance takes its place.
    r.air.iaq = measurement_unavailable();
    r.air.gas_resistance_ohm = measurement_ok(182000.0f, SAMPLE_TS_MS, 2u);
    render_and_check(&r, "screen_home_no_bsec");
}

static void updated_yesterday(void)
{
    air_reading_t r = base_reading();

    measurement_f32_t *fields[] = {&r.air.co2_ppm, &r.air.temperature_c, &r.air.humidity_rh,
                                   &r.air.pressure_hpa, &r.air.iaq};
    for (size_t i = 0u; i < sizeof(fields) / sizeof(fields[0]); ++i) {
        fields[i]->status = VAL_STALE;
    }
    render_at_and_check(&r, SAMPLE_TS_MS + EVENING_BEFORE_MS, "screen_home_updated_yesterday");
}

static void no_broker(void)
{
    air_reading_t r = base_reading();
    r.link = LINK_NO_BROKER;  // held a minute: the broker gone, the Wi-Fi still there
    r.wifi_rssi_dbm = -85;
    r.card = CARD_ABSENT;
    render_and_check(&r, "screen_home_no_broker");
}

static void no_wifi(void)
{
    air_reading_t r = base_reading();
    r.link = LINK_NO_WIFI;
    r.card = CARD_FAILED;
    render_and_check(&r, "screen_home_no_wifi");
}

static air_reading_t usb_reading(void)
{
    air_reading_t r = base_reading();
    r.power_source = POWER_SOURCE_USB;  // G1 sees VBUS; the gauge reads 100 % of a charger
    r.battery_percent = measurement_ok(100.0f, SAMPLE_TS_MS, 3u);
    r.battery_bars = 2u;  // ... which says about how full the cell is
    r.usb = USB_LINK_SERIAL;
    r.touch = TOUCH_WORKS;
    return r;
}

static void on_usb(void)
{
    const air_reading_t r = usb_reading();
    render_and_check(&r, "screen_home_usb");
}

static void the_card_is_a_usb_disk(void)
{
    air_reading_t r = usb_reading();
    r.usb = USB_LINK_DISK;
    r.card = CARD_LENT;
    r.battery_bars = BATTERY_BARS;
    render_at_and_check(&r, SAMPLE_TS_MS + EVENING_BEFORE_MS, "screen_home_usb_disk");
}

static void touch_works(void)
{
    air_reading_t r = base_reading();
    r.touch = TOUCH_WORKS;
    r.link = LINK_SENT;
    r.card = CARD_EJECTED;
    render_and_check(&r, "screen_home_touch");
}

static void behind_the_numbers(void)
{
    air_reading_t r = base_reading();
    r.link = LINK_SENT;
    r.unreported = true;
    r.card = CARD_LOW;
    render_and_check(&r, "screen_home_behind");
}

static void everything_warming_up(void)
{
    air_reading_t r;

    // A cold start: both sensors are powered but neither has settled, and the
    // battery gauge has not been read at all -- so this frame also covers
    // VAL_UNAVAILABLE.
    air_reading_init(&r);
    r.air.co2_ppm = measurement_status(VAL_WARMUP, SAMPLE_TS_MS, 1u);
    r.air.temperature_c = measurement_status(VAL_WARMUP, SAMPLE_TS_MS, 2u);
    r.air.humidity_rh = measurement_status(VAL_WARMUP, SAMPLE_TS_MS, 2u);
    r.air.pressure_hpa = measurement_status(VAL_WARMUP, SAMPLE_TS_MS, 2u);
    r.air.iaq = measurement_status(VAL_WARMUP, SAMPLE_TS_MS, 2u);
    r.link = LINK_UNKNOWN;
    render_and_check(&r, "screen_home_warmup");
}

static void in_fahrenheit_and_inches(void)
{
    const air_reading_t r = base_reading();
    look_t look = look_default();
    look.chosen[LOOK_TEMPERATURE] = TEMPERATURE_FAHRENHEIT;
    look.chosen[LOOK_PRESSURE] = PRESSURE_INHG;
    render_look_and_check(&r, RENDER_TS_MS, &look, "screen_home_fahrenheit_inhg");
}

static look_t look_in(language_id_t language, style_id_t style, layout_id_t layout)
{
    look_t look = look_of(style, layout);
    look.chosen[LOOK_LANGUAGE] = (uint8_t)language;
    return look;
}

static void in_some_of_the_languages(void)
{
    air_reading_t r = base_reading();
    r.air.co2_ppm = measurement_ok(2050.0f, SAMPLE_TS_MS, 1u);
    r.air.iaq = measurement_unavailable();
    r.air.gas_resistance_ohm = measurement_ok(182000.0f, SAMPLE_TS_MS, 2u);
    look_t look = look_in(LANGUAGE_BELARUSIAN, STYLE_CARDS, LAYOUT_AIR);
    look.chosen[LOOK_PRESSURE] = PRESSURE_MMHG;
    render_look_and_check(&r, RENDER_TS_MS, &look, "screen_home_belarusian");

    r = base_reading();
    look = look_in(LANGUAGE_GERMAN, STYLE_LINES, LAYOUT_CLIMATE);
    render_look_and_check(&r, SAMPLE_TS_MS + EVENING_BEFORE_MS, &look, "screen_home_german");

    look = look_in(LANGUAGE_LITHUANIAN, STYLE_LIST, LAYOUT_AIR);
    render_look_and_check(&r, RENDER_TS_MS, &look, "screen_home_lithuanian");
}

int main(void)
{
    HAC_RUN(a_settled_room_in_every_look);
    HAC_RUN(bad_air);
    HAC_RUN(trouble);
    HAC_RUN(everything_warming_up);
    HAC_RUN(without_bsec);
    HAC_RUN(updated_yesterday);
    HAC_RUN(no_broker);
    HAC_RUN(no_wifi);
    HAC_RUN(on_usb);
    HAC_RUN(the_card_is_a_usb_disk);
    HAC_RUN(touch_works);
    HAC_RUN(behind_the_numbers);
    HAC_RUN(in_fahrenheit_and_inches);
    HAC_RUN(in_some_of_the_languages);
    return hac_test_summary();
}
