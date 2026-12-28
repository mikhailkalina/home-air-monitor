// SPDX-License-Identifier: Apache-2.0
//
// The home screen at the panel's real 960x540, byte-compared against
// tests/golden/screen_home_*.bin.
//
// Fourteen readings in the first layout, chosen because they are the ones the requirements
// care about and the ones a rendering change is most likely to break
// (docs/adr/0057-the-home-screen-in-icons.md has what each icon says):
//
//   normal   every quantity fresh, on a battery, a session with the broker -- CO2 938,
//            "Fair", IAQ 84, "Good", measured at 14:07 in Vilnius
//   bad_air  the warnings, requirements 9.2: CO2 with four digits and "Poor!", IAQ with
//            three and "Poor", each in its frame
//   sensor_error  one sensor down, requirements 15.1: the fault must be on the glass
//   warmup   a cold start, requirements 13.1: no garbage numbers before the
//            SCD41 and the BME68x have settled, and nothing known yet of the clock, the
//            battery and the link
//   no_bsec  no BSEC linked, requirements 17.2: raw gas resistance in the IAQ
//            cell, under its own name
//   iaq_not_calibrated  BSEC's IAQ at accuracy 1, as every boot has it for
//            hours: the number, its band and the mark beside its name
//            (docs/adr/0021-measurement-accuracy-and-iaq-levels.md)
//   updated_yesterday  every quantity stale since late the evening before:
//            the clock marks, and the time with its date, "15.10 23:58"
//            (docs/adr/0023-wall-clock-and-the-time-of-the-last-update.md)
//   no_wall_time  the normal reading on a device whose clock is not set: "--:--"
//   no_broker  the normal reading with the Wi-Fi up and no MQTT session for a
//            minute (docs/adr/0031-the-network-on-the-screen.md)
//   no_wifi  ... and with no Wi-Fi either
//   usb      the normal reading on a PC's USB: a bolt in the battery, no
//            percentage the charger's voltage would fake
//            (docs/adr/0043-usb-sensed-and-the-rail-down-when-idle.md), a serial port to
//            the PC, touch answered
//   usb_disk ... the card lent to it as a disk (docs/adr/0036-the-card-as-a-usb-disk.md),
//            and the longest time: the bar at its fullest
//   touch    on a battery after a press of the button: a touch is answered
//            (docs/adr/0025-touch-input-gt911.md), and the last report is with the broker,
//            its session over (docs/adr/0052-the-battery-policy.md)
//   behind   on a battery: the numbers are newer than the last report's, the cloud's dots
//
// And the look that the menu can choose (docs/adr/0058-the-menu-and-the-look.md): the first
// layout in Fahrenheit and inches of mercury, and each of the other two with a settled room
// and with a word, a mark, a warning and an icon in a number's place in one frame.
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

#include "domain/civil_time.h"
#include "frame/framebuffer.h"
#include "golden_check.h"
#include "hac_test.h"
#include "ui/home_layout.h"
#include "ui/screen_home.h"
#include "ui/theme.h"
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
    screen_home_render(&fb, &vm, home_layout_of(look), &theme_ordinary);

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
    r.link = LINK_ONLINE;
    r.wifi_rssi_dbm = -61;
    r.wall_time_ms = RENDER_WALL_MS;
    return r;
}

static void normal_reading(void)
{
    const air_reading_t r = base_reading();
    render_and_check(&r, "screen_home_normal");
}

static void bad_air(void)
{
    air_reading_t r = base_reading();
    r.air.co2_ppm = measurement_ok(2050.0f, SAMPLE_TS_MS, 1u);
    r.air.iaq = measurement_ok(178.0f, SAMPLE_TS_MS, 2u);
    r.wifi_rssi_dbm = -71;
    render_and_check(&r, "screen_home_bad_air");
}

static void one_sensor_in_error(void)
{
    air_reading_t r = base_reading();

    // The SCD41 stops answering: the headline has neither number nor word.
    r.air.co2_ppm = measurement_status(VAL_ERROR, SAMPLE_TS_MS, 1u);
    render_and_check(&r, "screen_home_sensor_error");
}

static void without_bsec(void)
{
    air_reading_t r = base_reading();

    // The device as phase 3b builds it: no BSEC, so nothing provides IAQ,
    // and the BME68x's raw gas resistance takes its cell
    // (docs/requirements.md 17.2).
    r.air.iaq = measurement_unavailable();
    r.air.gas_resistance_ohm = measurement_ok(182000.0f, SAMPLE_TS_MS, 2u);
    render_and_check(&r, "screen_home_no_bsec");
}

static void iaq_not_calibrated(void)
{
    air_reading_t r = base_reading();

    // BSEC running, its scale not yet trimmed to the room: a reading in the
    // "Fair" band, on a scale its source rates ACC_LOW.
    r.air.iaq = measurement_ok(128.0f, SAMPLE_TS_MS, 2u);
    r.air.iaq.accuracy = ACC_LOW;
    r.air.gas_resistance_ohm = measurement_ok(153000.0f, SAMPLE_TS_MS, 2u);
    render_and_check(&r, "screen_home_iaq_not_calibrated");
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

static void no_wall_time(void)
{
    air_reading_t r = base_reading();
    r.wall_time_ms = 0u;  // the RTC held nothing valid and nobody has set it
    render_and_check(&r, "screen_home_no_wall_time");
}

static void no_broker(void)
{
    air_reading_t r = base_reading();
    r.link = LINK_NO_BROKER;  // held a minute: the broker gone, the Wi-Fi still there
    r.wifi_rssi_dbm = -80;
    render_and_check(&r, "screen_home_no_broker");
}

static void no_wifi(void)
{
    air_reading_t r = base_reading();
    r.link = LINK_NO_WIFI;
    render_and_check(&r, "screen_home_no_wifi");
}

static air_reading_t usb_reading(void)
{
    air_reading_t r = base_reading();
    r.power_source = POWER_SOURCE_USB;  // G1 sees VBUS; the gauge reads 100 % of a charger
    r.battery_percent = measurement_ok(100.0f, SAMPLE_TS_MS, 3u);
    r.battery_bars = 2u;  // ... which says about how full the cell is
    r.usb = USB_LINK_SERIAL;
    r.touch_works = true;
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
    r.battery_bars = BATTERY_BARS;
    render_at_and_check(&r, SAMPLE_TS_MS + EVENING_BEFORE_MS, "screen_home_usb_disk");
}

static void touch_works(void)
{
    air_reading_t r = base_reading();
    r.touch_works = true;
    r.link = LINK_SENT;
    render_and_check(&r, "screen_home_touch");
}

static void behind_the_numbers(void)
{
    air_reading_t r = base_reading();
    r.link = LINK_SENT;
    r.unreported = true;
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

static look_t look_of(layout_id_t layout, temperature_unit_t temperature, pressure_unit_t pressure)
{
    look_t look = look_default();
    look.chosen[LOOK_LAYOUT] = (uint8_t)layout;
    look.chosen[LOOK_TEMPERATURE] = (uint8_t)temperature;
    look.chosen[LOOK_PRESSURE] = (uint8_t)pressure;
    return look;
}

static void in_fahrenheit_and_inches(void)
{
    const air_reading_t r = base_reading();
    const look_t look = look_of(LAYOUT_CO2_LARGE, TEMPERATURE_FAHRENHEIT, PRESSURE_INHG);
    render_look_and_check(&r, RENDER_TS_MS, &look, "screen_home_fahrenheit_inhg");
}

// A number that is old, one on a scale not calibrated yet, one that warns, a sensor that
// warms up, and pressure's failure.
static air_reading_t troubled_reading(void)
{
    air_reading_t r = base_reading();
    r.air.co2_ppm = measurement_ok(2050.0f, SAMPLE_TS_MS, 1u);
    r.air.temperature_c.status = VAL_STALE;
    r.air.humidity_rh = measurement_status(VAL_WARMUP, SAMPLE_TS_MS, 2u);
    r.air.pressure_hpa = measurement_status(VAL_ERROR, SAMPLE_TS_MS, 2u);
    r.air.iaq = measurement_ok(128.0f, SAMPLE_TS_MS, 2u);
    r.air.iaq.accuracy = ACC_LOW;
    return r;
}

static void the_other_layouts(void)
{
    const air_reading_t settled = base_reading();
    const air_reading_t troubled = troubled_reading();
    look_t look = look_of(LAYOUT_CLIMATE_LARGE, TEMPERATURE_CELSIUS, PRESSURE_MMHG);
    render_look_and_check(&settled, RENDER_TS_MS, &look, "screen_home_climate");
    render_look_and_check(&troubled, RENDER_TS_MS, &look, "screen_home_climate_trouble");
    look = look_of(LAYOUT_ALL_ALIKE, TEMPERATURE_CELSIUS, PRESSURE_KPA);
    render_look_and_check(&settled, RENDER_TS_MS, &look, "screen_home_alike");
    render_look_and_check(&troubled, RENDER_TS_MS, &look, "screen_home_alike_trouble");
}

int main(void)
{
    HAC_RUN(normal_reading);
    HAC_RUN(bad_air);
    HAC_RUN(one_sensor_in_error);
    HAC_RUN(everything_warming_up);
    HAC_RUN(without_bsec);
    HAC_RUN(iaq_not_calibrated);
    HAC_RUN(updated_yesterday);
    HAC_RUN(no_wall_time);
    HAC_RUN(no_broker);
    HAC_RUN(no_wifi);
    HAC_RUN(on_usb);
    HAC_RUN(the_card_is_a_usb_disk);
    HAC_RUN(touch_works);
    HAC_RUN(behind_the_numbers);
    HAC_RUN(in_fahrenheit_and_inches);
    HAC_RUN(the_other_layouts);
    return hac_test_summary();
}
