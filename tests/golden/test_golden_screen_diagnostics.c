// SPDX-License-Identifier: Apache-2.0
//
// The diagnostics screen at the panel's real 960x540, byte-compared against
// tests/golden/screen_diagnostics_*.bin (docs/adr/0025-touch-input-gt911.md):
//
//   normal   both sensors running, every reading fresh, BSEC's IAQ rated
//            high, recording on, the MQTT
//            session up over the Wi-Fi; the touch controller at 0x5D, the
//            RTC drifting -20.8 ppm, a cell at 74 %
//   trouble  the BME68x failing and restarted twice, its readings in error
//            or taken over by the SCD41, no wall time, no card, the
//            Wi-Fi being joined again, no session, refusals, the last
//            message from the evening before; the touch controller missing
//            after three failed reads, the RTC with no time, the gauge
//            silent; and the menu in Russian, which only the title is here
//   no_telemetry  the normal device without telemetry, as a board without
//            a network in its image is: both network lines "off", the clock
//            set from the RTC, whose drift was never measured, USB with no
//            cell -- no percentage, the supply's millivolts; minutes after a
//            power-on, temperature and humidity waiting for the SCD41
//   usb      the normal device on USB, a cell charging behind it: "USB" and
//            the charger's millivolts; temperature and humidity the BME680's
//            moved by the SCD41
//            (docs/adr/0043-usb-sensed-and-the-rail-down-when-idle.md)
//
// (docs/adr/0031-the-network-on-the-screen.md for the network's lines,
// docs/adr/0041-touch-rtc-and-battery-on-the-diagnostics-screen.md for the
// devices and the battery.)
//
// Run with UPDATE_GOLDEN=1 to adopt an intentional rendering change:
//   UPDATE_GOLDEN=1 ./build/host-debug/tests/golden/test_golden_screen_diagnostics

#ifndef HAC_GOLDEN_DIR
#error "HAC_GOLDEN_DIR must be defined by the build (see tests/golden/CMakeLists.txt)"
#endif
#ifndef HAC_DUMP_DIR
#error "HAC_DUMP_DIR must be defined by the build (see tests/golden/CMakeLists.txt)"
#endif

#include <stdint.h>
#include <string.h>

#include "frame/framebuffer.h"
#include "golden_check.h"
#include "hac_test.h"
#include "ui/card_view.h"
#include "ui/diagnostics_view.h"
#include "ui/language.h"
#include "ui/screen_diagnostics.h"
#include "ui/view_model.h"

#define PANEL_WIDTH 960
#define PANEL_HEIGHT 540
#define PANEL_STRIDE (PANEL_WIDTH / 2)

#define TS_MS 60000u
#define WALL_MS 1792148862000u  // 2026-10-16T11:07:42Z, read at NOW_MS
#define NOW_MS 90000000u

static const time_zone_t k_vilnius_summer = {180, 0, {0u, 0u, 0u, 0}, {0u, 0u, 0u, 0}};

static uint8_t g_pixels[PANEL_STRIDE * PANEL_HEIGHT];
static const diag_source_t k_scd4x = {.name = "scd4x", .id = 1u, .state = DIAG_SOURCE_RUNNING};
static const diag_source_t k_bme68x = {
    .name = "bme68x_bsec", .id = 2u, .state = DIAG_SOURCE_RUNNING};

static const card_facts_t k_card = {.medium = CARD_MEDIUM_THERE,
                                    .type = "SDHC",
                                    .capacity_mb = 14772u,
                                    .space = CARD_SPACE_KNOWN,
                                    .total_bytes = 14772ull * CARD_VIEW_BYTES_PER_MB,
                                    .free_bytes = 14543ull * CARD_VIEW_BYTES_PER_MB};

static void render_and_check(const diag_facts_t *facts, language_id_t language, const char *name)
{
    framebuffer_t fb;
    framebuffer_init(&fb, g_pixels, sizeof(g_pixels), PANEL_WIDTH, PANEL_HEIGHT, PIXFMT_GRAY4);
    diag_view_t v;
    diag_view_build(&v, facts);
    screen_diagnostics_render(&fb, &v, &languages[language]);
    HAC_CHECK(golden_check_framebuffer(&fb, HAC_GOLDEN_DIR, HAC_DUMP_DIR, name));
}

static air_reading_t fresh(void)
{
    air_reading_t r;
    air_reading_init(&r);
    r.air.co2_ppm = measurement_ok(938.0f, TS_MS, 1u);
    r.air.temperature_c = measurement_ok(23.4f, TS_MS, 2u);
    r.air.humidity_rh = measurement_ok(45.2f, TS_MS, 2u);
    r.air.pressure_hpa = measurement_ok(1012.8f, TS_MS, 2u);
    r.air.iaq = measurement_ok(84.0f, TS_MS, 2u);
    r.air.iaq.accuracy = ACC_HIGH;
    r.air.gas_resistance_ohm = measurement_ok(153000.0f, TS_MS, 2u);
    r.wall_time_ms = WALL_MS;
    r.touch = TOUCH_WORKS;
    return r;
}

// The session up: the simulator's network, a minute's messages since boot.
static diag_network_t online(void)
{
    diag_network_t n;
    memset(&n, 0, sizeof(n));
    n.present = true;
    n.has_net = true;
    n.net = NET_UP;
    n.rssi_dbm = -61;
    strcpy(n.net_info.ssid, "sim-ap");
    n.net_info.ipv4[0] = 192u;
    n.net_info.ipv4[1] = 0u;
    n.net_info.ipv4[2] = 2u;
    n.net_info.ipv4[3] = 10u;
    n.session = true;
    n.state_messages = 1537u;
    n.published = true;
    n.last_published_ms = NOW_MS - 20000u;  // 14:07:22 in Vilnius
    return n;
}

#define BATTERY_SOURCE_ID 3u

static void normal(void)
{
    air_reading_t r = fresh();
    r.link = LINK_ONLINE;
    r.wifi_rssi_dbm = -61;
    r.power_source = POWER_SOURCE_BATTERY;
    r.battery_percent = measurement_ok(74.0f, TS_MS, BATTERY_SOURCE_ID);
    r.battery_bars = 3u;
    r.battery_mv = measurement_ok(3976.0f, TS_MS, BATTERY_SOURCE_ID);
    const diag_network_t n = online();
    const diag_facts_t f = {
        .reading = &r,
        .sources = {k_scd4x, k_bme68x},
        .source_count = 2u,
        .recorder = DIAG_RECORDER_ON,
        .card = k_card,
        .clock_source = "sntp",
        .network = n,
        .now_ms = NOW_MS,
        .zone = &k_vilnius_summer,
        .touch = {.state = DIAG_DEVICE_RUNNING, .failures = 0u, .address = 0x5Du},
        .rtc = {.state = DIAG_DEVICE_RUNNING, .drift_known = true, .drift_ppm = -20.8f},
    };
    render_and_check(&f, LANGUAGE_ENGLISH, "screen_diagnostics_normal");
}

static void on_usb(void)
{
    air_reading_t r = fresh();
    r.link = LINK_ONLINE;
    r.wifi_rssi_dbm = -61;
    r.usb = USB_LINK_SERIAL;
    r.battery_bars = 2u;
    r.power_source = POWER_SOURCE_USB;
    r.battery_percent = measurement_ok(100.0f, TS_MS, BATTERY_SOURCE_ID);
    r.battery_mv = measurement_ok(4224.0f, TS_MS, BATTERY_SOURCE_ID);
    const diag_network_t n = online();
    const diag_facts_t f = {
        .reading = &r,
        .sources = {k_scd4x, k_bme68x},
        .source_count = 2u,
        .recorder = DIAG_RECORDER_ON,
        .card = k_card,
        .clock_source = "sntp",
        .follows =
            {[QUANTITY_TEMPERATURE] = {FOLLOW_MOVED, 1u}, [QUANTITY_HUMIDITY] = {FOLLOW_MOVED, 1u}},
        .network = n,
        .now_ms = NOW_MS,
        .zone = &k_vilnius_summer,
        .touch = {.state = DIAG_DEVICE_RUNNING, .failures = 0u, .address = 0x5Du},
        .rtc = {.state = DIAG_DEVICE_RUNNING, .drift_known = true, .drift_ppm = -20.8f},
    };
    render_and_check(&f, LANGUAGE_ENGLISH, "screen_diagnostics_usb");
}

static void no_telemetry(void)
{
    air_reading_t r = fresh();
    r.battery_percent = measurement_status(VAL_UNAVAILABLE, TS_MS, BATTERY_SOURCE_ID);
    r.battery_mv = measurement_ok(4612.0f, TS_MS, BATTERY_SOURCE_ID);
    const diag_facts_t f = {
        .reading = &r,
        .sources = {k_scd4x, k_bme68x},
        .source_count = 2u,
        .recorder = DIAG_RECORDER_ON,
        .card = k_card,
        .clock_source = "rtc",
        .follows =
            {[QUANTITY_TEMPERATURE] = {FOLLOW_WAITS, 1u}, [QUANTITY_HUMIDITY] = {FOLLOW_WAITS, 1u}},
        .now_ms = NOW_MS,
        .zone = &k_vilnius_summer,
        .touch = {.state = DIAG_DEVICE_RUNNING, .failures = 0u, .address = 0x5Du},
        .rtc = {.state = DIAG_DEVICE_RUNNING},
    };
    render_and_check(&f, LANGUAGE_ENGLISH, "screen_diagnostics_no_telemetry");
}

static void trouble(void)
{
    diag_source_t bme68x = k_bme68x;
    bme68x.state = DIAG_SOURCE_RESTARTING;
    bme68x.failures = 9u;
    bme68x.restarts = 2u;
    air_reading_t r = fresh();
    r.air.temperature_c = measurement_ok(23.9f, TS_MS, 1u);  // the SCD41 as fallback
    r.air.humidity_rh = measurement_ok(44.1f, TS_MS, 1u);
    r.air.pressure_hpa = measurement_status(VAL_ERROR, TS_MS, 2u);
    r.air.iaq = measurement_status(VAL_ERROR, TS_MS, 2u);
    r.air.gas_resistance_ohm = measurement_status(VAL_ERROR, TS_MS, 2u);
    // The Wi-Fi lost a minute ago and being joined again, no session; the
    // queue refused three messages before that. The clock is not set, so
    // the last message has no local time.
    r.wall_time_ms = 0u;
    r.link = LINK_NO_WIFI;
    r.touch = TOUCH_FAILED;
    diag_network_t n = online();
    n.net = NET_CONNECTING;
    n.rssi_dbm = PORT_NET_RSSI_NONE;
    memset(n.net_info.ipv4, 0, sizeof(n.net_info.ipv4));
    n.session = false;
    n.refusals = 3u;
    n.last_published_ms = NOW_MS - 75000u;
    r.power_source = POWER_SOURCE_BATTERY;
    r.battery_percent = measurement_status(VAL_ERROR, TS_MS, BATTERY_SOURCE_ID);
    r.battery_mv = measurement_status(VAL_ERROR, TS_MS, BATTERY_SOURCE_ID);
    const diag_facts_t f = {
        .reading = &r,
        .sources = {k_scd4x, bme68x},
        .source_count = 2u,
        .recorder = DIAG_RECORDER_NO_MEDIUM,
        .network = n,
        .now_ms = NOW_MS,
        .zone = &k_vilnius_summer,
        .touch = {.state = DIAG_DEVICE_MISSING, .failures = 3u, .address = 0u},
        .rtc = {.state = DIAG_DEVICE_NO_TIME},
    };
    render_and_check(&f, LANGUAGE_RUSSIAN, "screen_diagnostics_trouble");
}

int main(void)
{
    HAC_RUN(normal);
    HAC_RUN(trouble);
    HAC_RUN(no_telemetry);
    HAC_RUN(on_usb);
    return hac_test_summary();
}
