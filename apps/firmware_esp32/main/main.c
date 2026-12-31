// SPDX-License-Identifier: Apache-2.0
//
// Composition root for the ESP32-S3 firmware (docs/architecture.md 6.2): the
// adapters, the drivers and the core wired together, and nothing decided here
// that the core or a module could decide. What each part does is written where
// it is made; this file is their order, which the hardware sets:
//
//   1. the log's tee into a ring for the card, first, so that the boot's own
//      lines reach the file; the log, the clock, the boot's report and the
//      watchdog (start_log());
//   2. the display, whose init powers the switched rail, and only then the I2C
//      bus, the RTC and the touch controller (start_display_and_bus());
//   3. a bench image's program, if this is one, instead of all that follows
//      (run_bench_program());
//   4. what is kept in the flash, the network's settings among it; Wi-Fi with its
//      radio still off, time from the network, the sensors, MQTT and the reporter,
//      the battery (open_storage() to start_battery());
//   5. the core over all of it, and the task that steps it (start_loop());
//   6. firmware over the network and the card, after the loop so that an update found at the
//      boot's mount can show its progress, and the console last (start_console() says why).
//
// The radio starts once the first redraw is over (first_redraw_over()).
//
// On a battery the board is in deep sleep between its measurements, and each wake is a boot
// through here (docs/adr/0053). One by the timer, 288 a day, is lean (board_t's `lean`): it
// sets up only what a measurement, a redraw and a report need. One by the button or by USB
// sets up everything, over the state the sleep left.
//
// No network, no broker, no card and no touch controller are normal states: the
// rest runs without each. Without a display nothing does.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "sdkconfig.h"  // CONFIG_HAC_*: which display and which BME68x source

#include "driver/usb_serial_jtag.h"
#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_random.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "adp_clock.h"
#include "adp_display.h"
#include "adp_display_null.h"
#include "adp_flash.h"
#include "adp_i2c.h"
#include "adp_input.h"
#include "adp_log.h"
#include "adp_mqtt.h"
#include "adp_net.h"
#include "adp_power.h"
#include "adp_sd.h"
#include "adp_storage.h"
#include "board_battery.h"
#include "board_button.h"
#include "board_config.h"
#include "board_gpio_isr.h"
#include "board_power.h"
#include "board_sleep.h"
#include "net_settings.h"

#include "app/app_core.h"
#include "app/battery_gauge.h"
#include "app/duty_cycle.h"
#include "app/persisted_state.h"
#include "app/power_policy.h"
#include "app/power_status.h"
#include "domain/civil_time.h"
#include "domain/measurement.h"
#include "domain/network.h"
#include "frame/framebuffer.h"
#include "history/history.h"
#include "recording/log_file.h"
#include "recording/recorder.h"
#include "reporting/ha_discovery.h"
#include "reporting/reporter.h"
#include "reporting/topics.h"
#include "sensing/sensor_manager.h"
#include "ui/language.h"
#if CONFIG_HAC_BSEC
#include "bme68x_bsec_source.h"
#else
#include "bme68x_source.h"
#endif
#include "hal_status.h"
#include "port_clock.h"
#include "port_display.h"
#include "port_log.h"
#include "port_net.h"
#include "port_sensor.h"
#include "scd4x_limits.h"
#include "scd4x_source.h"

#include "battery_rest.h"
#include "bench/epd_calibration.h"
#include "bench/epd_test_pattern.h"
#include "bench/power_probe.h"
#include "boot_clock.h"
#include "boot_report.h"
#include "card_writer.h"
#include "console.h"
#include "crash_report.h"
#include "event_loop.h"
#include "fw_fetch.h"
#include "fw_key.h"
#include "fw_update.h"
#include "hang_watch.h"
#include "log_tee.h"
#include "loop_log.h"
#include "measuring_since.h"
#include "net_settings_writer.h"
#include "net_time.h"
#include "screen_facts.h"
#include "setup_names.h"
#include "setup_request.h"
#include "setup_server.h"
#include "setup_session.h"
#include "wall_clock.h"

// The stacks below are choices, and each task logs its own low-water mark at
// every new low: the figures here are the least the board has left unused, from
// its logs to 2026-12-31. Revisit a stack from that line.

// The event loop's: the core's step, with Bosch's and Sensirion's drivers, the
// I2C adapter, the rendering and log lines with floats on it. 3,260 bytes left.
#define EVENT_LOOP_TASK_STACK_BYTES 8192u

// The main task's, which runs app_main() and with it EPDiy's init, the deepest
// thing in the boot: on ESP-IDF's default 3,584 bytes the boot left 72 unused
// (boot_report_main_stack(), on the board 2026-11-08). sdkconfig.defaults sets 6,144;
// an sdkconfig made before that line, which a default never reaches
// (CLAUDE.md), fails here rather than on the board.
#define MAIN_TASK_MIN_STACK_BYTES 6144

#if CONFIG_ESP_MAIN_TASK_STACK_SIZE < MAIN_TASK_MIN_STACK_BYTES
#error "app_main needs ESP_MAIN_TASK_STACK_SIZE >= 6144: regenerate this build's sdkconfig"
#endif

// The wake a battery's 288 boots a day can afford (sdkconfig.defaults, docs/adr/0053).
#if !CONFIG_BOOTLOADER_SKIP_VALIDATE_IN_DEEP_SLEEP || CONFIG_SPIRAM_MEMTEST
#error "a wake from deep sleep would take 0.8 s: regenerate this build's sdkconfig"
#endif

// Whether this image puts the board to sleep on a battery (docs/adr/0053). Not on a board
// whose sensors hang on the switched rail, which is down between redraws and through a
// sleep; not a bench image, which steps the board itself; and not without the panel's
// adapter, which hands the panel's lines over to the sleep and back.
#if BOARD_SENSORS_ON_VDD3V3 && !CONFIG_HAC_DISPLAY_NULL && !CONFIG_HAC_POWER_PROBE && \
    !CONFIG_HAC_EPD_CALIBRATION
#define SLEEPS_ON_A_BATTERY true
#else
#define SLEEPS_ON_A_BATTERY false
#endif

_Static_assert(BATTERY_REST_NO_TIMER == BOARD_SLEEP_NO_TIMER, "one word for no timer");

// CHOICE: how long a deep sleep waits for the radio to be off, which the station's task has
// been asked for long before, as a rule: esp_wifi_stop() takes some tens of milliseconds.
#define RADIO_OFF_WAIT_MS 1000u

// The event loop's signs of life come well inside the watchdog's patience,
// with as long again for a pass's own work.
_Static_assert(2u * EVENT_LOOP_LONGEST_WAIT_MS < HANG_WATCH_TIMEOUT_MS,
               "the watchdog would take a quiet event loop for a hung one");

// Off the protocol core (0), where ESP-IDF runs Wi-Fi.
#define EVENT_LOOP_TASK_PRIORITY 5
#define EVENT_LOOP_TASK_CORE 1

// The card's task (card_writer.c): FATFS and the SD driver under the
// recorder's and the log's formatting, an update from the card, the deepest of
// them -- 1,304 bytes left -- and a crash's report, 1,956. Below the
// event loop, on the other core: whatever the card makes it wait, the screen and
// the sensors do not.
#define CARD_WRITER_TASK_STACK_BYTES 6144u
#define CARD_WRITER_TASK_PRIORITY 3
#define CARD_WRITER_TASK_CORE 0

// The touch task (adp_input.c): the GT911 driver under adp_i2c, its log
// lines -- and, when a transfer fails, ESP-IDF's I2C driver's three error
// lines from inside the call, the deepest thing anything on this task does.
// 4 KB had 1,408 bytes left at its lowest from its own log lines alone
// (2026-10-17), less than such a failure needs: app_main's 3.5 KB overflowed
// on exactly that (2026-10-20, docs/hardware/board_log.md, "The touch panel on
// the board"). Of 6 KB, 2,208 left. Above the event loop and the card, so that a
// finger is read -- and stamped -- when it lands, whatever they are doing; on
// core 0 beside the card. EPDiy's render tasks outrank everything, on both
// cores, while a refresh drives the glass: a finger during a full refresh is
// read between its frames.
#define TOUCH_TASK_STACK_BYTES 6144u
#define TOUCH_TASK_PRIORITY 6
#define TOUCH_TASK_CORE 0

// The Wi-Fi station's task (adp_net.c): it starts the radio, connects, backs
// off and logs, with ESP-IDF's driver calls under its log lines, and starts the page
// of the network's setup. 2,308 bytes left. On the protocol core, beside ESP-IDF's own Wi-Fi task
// (priority 23) and lwIP's (18, sdkconfig.defaults), below both: it only tells the driver what to
// do. Above the card, below touch.
#define NET_TASK_STACK_BYTES 6144u
#define NET_TASK_PRIORITY 4
#define NET_TASK_CORE 0

// The MQTT client's task (adp_mqtt.c), the only caller of esp-mqtt: it makes,
// starts, stops and destroys a client per session and hands it what the
// reporter published, with its log lines and esp-mqtt's under them. 2,952 bytes
// left. On the protocol core beside esp-mqtt's own task (5, its default,
// adp_mqtt_limits.h), below it and level with the station's: it waits for
// esp-mqtt, never the other way round.
#define MQTT_TASK_STACK_BYTES 6144u
#define MQTT_TASK_PRIORITY 4
#define MQTT_TASK_CORE 0

// The task that fetches a firmware (fw_fetch.c), which there is only meanwhile: ESP-IDF's HTTP
// client, or mbed TLS's arithmetic for the signature, or a flash write, each with log lines.
// MEASURED, 2026-12-31: 2,668 bytes left at the least. Where the card's is, and for the same
// reasons.
#define FETCH_TASK_STACK_BYTES 6144u
#define FETCH_TASK_PRIORITY 3
#define FETCH_TASK_CORE 0

// The reporter hands a session's start over in one step: three subscriptions, "online", a config
// for each entity, the state, and the firmware's.
_Static_assert((unsigned)HA_ENTITY_COUNT + 6u <= ADP_MQTT_OUT_SLOTS,
               "a session's start does not fit the MQTT adapter's slots");

// The sources' ids, which every measurement carries as its source_id and the
// priorities below are written in -- the same two the simulator gives the
// same two sensors (apps/simulator/sim_sensors.h).
#define SCD4X_SOURCE_ID 1u
#define BME68X_SOURCE_ID 2u

// At another pace the SCD41's own periods would no longer hold (its datasheet, 3.11).
_Static_assert(DUTY_CYCLE_BATTERY_MS == SCD4X_CALIBRATION_INTERVAL_MS,
               "the SCD41's self-calibration is made for single shots five minutes apart");

// The tags the two sources' recordings carry in their names
// (core/recording/record_files.h): data/<day>_scd4x.csv,
// data/<day>_bme68x.csv. The simulator's --recording reads a file's source
// from them (apps/simulator/sim_sensors.c), so they and the ids above go together.
#define SCD4X_RECORDING_TAG "scd4x"
#define BME68X_RECORDING_TAG "bme68x"

// The BME68x source this image measures with: the one Bosch's BSEC2 drives,
// in a build with the library (components/hac_drivers/Kconfig), or the
// forced-mode one with a heater profile of its own. Never both: they would
// fight over the sensor. BSEC sets its own pace -- its ultra-low-power period,
// which the sensor manager is told -- where the forced-mode source keeps the
// SCD4x's.
#if CONFIG_HAC_BSEC
typedef bme68x_bsec_source_t bme68x_composed_t;
typedef bme68x_bsec_source_config_t bme68x_composed_config_t;
#define BME68X_INTERVAL_MS HAC_BSEC_PERIOD_MS
#define SENSORS_TEXT "SCD4x and BME68x (BSEC2 IAQ) through the sensor manager"
// BSEC rates its IAQ (docs/adr/0021): the recording keeps the verdict.
#define BME68X_ACCURACY_CAPS SENS_CAP_IAQ
#else
typedef bme68x_source_t bme68x_composed_t;
typedef bme68x_source_config_t bme68x_composed_config_t;
#define BME68X_INTERVAL_MS SENSOR_MANAGER_DEFAULT_INTERVAL_MS
#define SENSORS_TEXT "SCD4x and BME68x through the sensor manager"
#define BME68X_ACCURACY_CAPS 0
#endif

// CHOICE: the local time the status bar and the console show is Vilnius's -- EET,
// UTC+2, with the EU's summer time (core/domain/civil_time.h,
// time_zone_eu()). The simulator shows the same (apps/simulator/main.c).
#define LOCAL_ZONE_NAME "Vilnius"
#define LOCAL_STANDARD_OFFSET_MIN 120

// CHOICES: what Home Assistant calls the board, and what it says about it
// (core/reporting/ha_discovery.h). The project built it, on LILYGO's board;
// the simulator is "Home Air Monitor (simulator)" (apps/simulator/sim_telemetry.c),
// so the two appear side by side. The image's version is its app
// description's, git describe at build time.
#define HA_DEVICE_NAME "Home Air Monitor"
#define HA_MANUFACTURER "home-air-monitor"
#define HA_MODEL "LILYGO T5 4.7\" e-Paper S3"
#define HA_ORIGIN_NAME "home-air-monitor"
#define HA_SUPPORT_URL "https://github.com/mikhailkalina/home-air-monitor"

// The partition that the readings' history is in (partitions.csv).
#define HISTORY_PARTITION "history"

// The source id the battery's numbers carry: not a sensor's.
#define BATTERY_SOURCE_ID 3u

// Everything there is one of, for the life of the firmware. Static, not on
// app_main()'s stack, which EPDiy's init needs the depth of.
typedef struct {
    adp_log_t log_adapter;
    adp_clock_t clock_adapter;
#if CONFIG_HAC_DISPLAY_NULL
    adp_display_null_t display_adapter;
#else
    adp_display_t display_adapter;
#endif
    adp_i2c_t i2c;
    adp_input_t touch;
    adp_net_t net_adapter;
    adp_power_t power_adapter;
    adp_sd_t sd;
    adp_storage_t storage_adapter;
    adp_flash_t history_flash;

    // The adapters above as ports, as each comes up.
    const port_log_t *log;
    const port_clock_t *clock;
    port_display_t *display;  // NULL: it did not start
    port_net_t *net;          // NULL: no network to join
    adp_mqtt_t *mqtt;         // NULL without a broker
    port_storage_t *storage;

    // As this boot found them, and borrowed by the two adapters (docs/adr/0065).
    net_settings_wifi_t wifi;
    net_settings_mqtt_t broker;

    // The network set up from a phone (docs/adr/0066): how far it is, and what its page begins
    // with, written before the access point is asked for and read on the station's task.
    setup_session_t setup;
    setup_settings_t setup_kept;
    const language_t *setup_language;

    scd4x_source_t scd4x;
    bme68x_composed_t bme68x;
    sensor_manager_t sensors;
    power_status_t power;
    reporter_t *reporter;  // NULL without a broker: no telemetry
    history_t *history;    // NULL without its partition or its memory: no graphs
    app_core_t core;

    time_zone_t zone;
    char device_id[MQTT_DEVICE_ID_MAC_LEN + 1u];
    wall_clock_source_t wall_source;
    wall_clock_rtc_health_t rtc_health;  // the boot's verdict, then every write's
    bool net_time;                       // the loop steps net_time
    loop_log_t loop_log;

    board_wake_t wake;  // from deep sleep, by what; or this boot is none
    bool lean;          // by the timer: no touch, no console, no time from the network
    battery_rest_t rest;
    volatile bool boot_over;  // app_main() is through: the event loop may put the board to sleep
    bool unconfirmed;         // an update that has not reached its first frame (docs/adr/0037)
#if CONFIG_HAC_POWER_PROBE
    probe_boot_t probe;
#endif
} board_t;

static board_t s_board;

// battery_rest_deps_t's, in RTC memory: at every boot but a wake loaded false from the image.
static RTC_DATA_ATTR bool s_button_was_held;

static void log_status(const port_log_t *log, const char *what, int64_t status)
{
    const log_field_t fields[] = {log_i64("status", status)};
    port_log_write(log, LOG_LEVEL_ERROR, "main", what, fields, 1u);
}

// --- 1. the log ------------------------------------------------------------------

// The device's name on the network: MQTT's device id, "hac-" and the station
// MAC's twelve hex digits (core/reporting/topics.h) -- also what DHCP tells
// the router, so the router's client list shows the same name Home Assistant
// will. Read from the eFuses, so it exists whether or not Wi-Fi does.
static void name_device(board_t *b)
{
    char *id = b->device_id;
    uint8_t mac[ADP_NET_MAC_LEN];
    const hal_status_t st = adp_net_station_mac(mac);
    if (st != HAL_OK ||
        mqtt_device_id_from_mac(mac, id, sizeof(b->device_id)) >= sizeof(b->device_id)) {
        id[0] = '\0';
    }
    const log_field_t fields[] = {
        log_str("device_id", (id[0] != '\0') ? id : "-"),
        log_i64("status", (int64_t)st),
    };
    port_log_write(b->log, LOG_LEVEL_INFO, "main", "device", fields,
                   sizeof(fields) / sizeof(fields[0]));
}

// The watchdog over the event loop, only where one follows to give a sign of
// life. app_main() has HANG_WATCH_TIMEOUT_MS to get to it, and takes about a
// second; where it gives up on the way -- no display, no memory for the loop --
// the watchdog tries again with a restart (docs/adr/0045).
static void start_hang_watch(board_t *b)
{
    b->unconfirmed = fw_update_unconfirmed();
#if CONFIG_HAC_EPD_CALIBRATION
    const bool event_loop_follows = false;
#elif CONFIG_HAC_POWER_PROBE
    const bool event_loop_follows = b->probe.mode != PROBE_MODE_PROGRAM;
#else
    const bool event_loop_follows = true;
#endif
    if (event_loop_follows) {
        hang_watch_start(b->log, b->unconfirmed);
    }
}

static void log_banner(const port_log_t *log)
{
    port_log_write(log, LOG_LEVEL_INFO, "main",
#if CONFIG_HAC_DISPLAY_NULL
                   "null display (CONFIG_HAC_DISPLAY_NULL), PWR_EN raised without "
                   "EPDiy, " SENSORS_TEXT ", the RTC, the microSD card, touch, Wi-Fi, SNTP, MQTT",
#elif CONFIG_HAC_EPD_CALIBRATION
                   "panel calibration mode (CONFIG_HAC_EPD_CALIBRATION), no event loop, "
                   "no sensors",
#elif CONFIG_HAC_POWER_PROBE
                   "power probe (CONFIG_HAC_POWER_PROBE): the usual firmware, " SENSORS_TEXT
                   ", and at a power-on a program of states marked for a Power Profiler",
#else
                   "EPDiy driving the panel, " SENSORS_TEXT
                   ", the RTC, the microSD card, touch, Wi-Fi, SNTP, MQTT",
#endif
                   NULL, 0u);
}

// A wake from deep sleep, by whom, and how long it was by the RTC timer, which now_ms() goes
// on from; the line's own time is the wall clock's, set from the RTC chip.
static void log_wake(const board_t *b)
{
    const log_field_t fields[] = {
        log_str("by", board_wake_name(b->wake)),
        log_u64("slept_ms", adp_clock_boot()->slept_ms),
        log_u64("now_ms", b->clock->now_ms(b->clock)),
    };
    port_log_write(b->log, LOG_LEVEL_INFO, "main", "woken from deep sleep", fields,
                   sizeof(fields) / sizeof(fields[0]));
}

// What a boot says of itself and checks, once: a battery's wakes do not repeat it.
static void report_boot(const board_t *b)
{
    log_banner(b->log);
    boot_report_reset(b->log);
#if CONFIG_HAC_POWER_PROBE
    power_probe_log_boot(b->log);
#endif
    fw_update_boot(b->log);  // which slot runs; an update rolled back (docs/adr/0037)
    boot_report_memory(b->log);
    boot_report_contracts(b->clock, b->log);
}

static void start_log(board_t *b)
{
    b->wake = SLEEPS_ON_A_BATTERY ? board_sleep_wake() : BOARD_WAKE_NONE;
    b->lean = b->wake == BOARD_WAKE_TIMER;
    // Before anything logs: every line from here on reaches the card's file.
    const hal_status_t tee =
        log_tee_start((esp_log_level_t)CONFIG_HAC_LOG_FILE_LEVEL, adp_clock_boot()->base_ms);
    adp_log_init(&b->log_adapter);
    b->log = adp_log_port(&b->log_adapter);
    adp_clock_init(&b->clock_adapter, b->log);
    b->clock = adp_clock_port(&b->clock_adapter);
    b->zone = time_zone_eu(LOCAL_STANDARD_OFFSET_MIN);

    start_hang_watch(b);
    if (b->wake != BOARD_WAKE_NONE) {
        log_wake(b);
    }
    if (!b->lean) {
        report_boot(b);
    }
    name_device(b);
    if (tee != HAL_OK) {
        port_log_write(b->log, LOG_LEVEL_ERROR, "main", "no memory for the log's ring: no log file",
                       NULL, 0u);
    }
}

// --- 2. the display, the rail and the bus ------------------------------------------

// The display, and with it the switched 3V3: EPDiy's init raises PWR_EN, and
// without EPDiy board_power.c does the same for the sensors' sake. In a lean wake neither:
// the first redraw starts EPDiy, if one comes.
static hal_status_t start_display(board_t *b)
{
#if CONFIG_HAC_DISPLAY_NULL
    const hal_status_t st =
        adp_display_null_init(&b->display_adapter, BOARD_EPD_WIDTH, BOARD_EPD_HEIGHT, b->log);
    board_power_switched_3v3_on(b->log);
    b->display = (st == HAL_OK) ? adp_display_null_port(&b->display_adapter) : NULL;
#else
    if (b->lean) {
        adp_display_init_late(&b->display_adapter, BOARD_EPD_WIDTH, BOARD_EPD_HEIGHT, b->log);
        b->display = adp_display_port(&b->display_adapter);
        return HAL_OK;
    }
    const hal_status_t st =
        adp_display_init(&b->display_adapter, BOARD_EPD_WIDTH, BOARD_EPD_HEIGHT, b->log);
    b->display = (st == HAL_OK) ? adp_display_port(&b->display_adapter) : NULL;
#endif
    return st;
}

// The bus, and in the boot log what answers on it beside what board_config.h
// expects. A bus that fails to come up is logged and the rest of the firmware
// runs regardless: the sensor manager then finds both sensors failing and keeps
// retrying them at its backoff, and the console's i2c_recover is the way to
// retry the bus.
//
// Called after the switched 3V3 is up, never before: sensors that run from it
// sit on the bus unpowered until it rises and hold both lines low -- the RTC and
// the touch controller lose the bus with them, and the scan stops at its first
// address (2026-10-15, docs/hardware/board_log.md, "A reboot loop when the
// switched 3V3 comes up"). This unit's have run from VDD3V3 since 2026-12-22
// (BOARD_SENSORS_ON_VDD3V3); the order serves both. BOARD_SWITCHED_3V3_SETTLE_MS
// passes first, and each driver's init() waits its own sensor's power-up time
// again before its first transfer.
//
// The port_i2c contract suite is deliberately NOT run here, unlike port_clock
// and port_log above: it hangs and stalls the shared bus on purpose, which
// has no place in an ordinary boot. It runs in the test app (ADR 0011).
//
// In a lean wake the rail stays down, and nobody reads the scan.
static void bring_up_i2c(board_t *b)
{
    if (!b->lean) {
        b->clock->delay_ms(b->clock, BOARD_SWITCHED_3V3_SETTLE_MS);
    }
    const hal_status_t status = adp_i2c_init(&b->i2c, b->log);
    if (status != HAL_OK) {
        log_status(b->log, "adp_i2c_init failed", (int64_t)status);
    }
    if (!b->lean) {
        console_print_i2c_scan(&b->i2c);
    }
}

// The touch task has queued input, or found or lost its controller: the event loop looks
// now.
static void wake_event_loop(void *ctx)
{
    (void)ctx;
    event_loop_post_input();
}

// The touch controller, once the bus is up: on VDD3V3, not on PWR_EN, so
// the rail does not matter to it -- but the bus does, and the bus is only
// usable once the rail is up (bring_up_i2c()). Starts the touch task, which
// wakes the controller, finds it, reads its configuration and turns its
// interrupt on -- about 90 ms, logged as `adp_input: touch ready took_ms=` --
// while app_main goes on: the first frame does not wait for it. Without a
// controller, touch is off, looked for every minute, and the rest runs.
static void start_touch(board_t *b)
{
    // The GPIO ISR service, here on app_main before the touch task or the
    // RTC's INT asks for it: installed once, no second call logged as an
    // error (board_gpio_isr.h).
    const esp_err_t isr = board_gpio_isr_service();
    if (isr != ESP_OK) {
        log_status(b->log, "GPIO ISR service not installed", (int64_t)isr);
    }
    const adp_input_config_t cfg = {
        .bus = adp_i2c_port(&b->i2c),
        .clock = b->clock,
        .log = b->log,
        .task_stack_bytes = TOUCH_TASK_STACK_BYTES,
        .task_priority = TOUCH_TASK_PRIORITY,
        .task_core = TOUCH_TASK_CORE,
    };
    const hal_status_t st = adp_input_init(&b->touch, &cfg);
    if (st != HAL_OK) {
        log_status(b->log, "touch not started", (int64_t)st);
    }
    adp_input_set_waker(&b->touch, wake_event_loop, NULL);
}

static void start_display_and_bus(board_t *b)
{
    // Nothing in PSRAM from before the rail rises until it has settled, which
    // bring_up_i2c() waits out first: EPDiy logs a line microseconds after
    // raising PWR_EN, in the rail's inrush (log_tee_hold()).
    log_tee_hold(true);
    const hal_status_t display = start_display(b);
    bring_up_i2c(b);
    log_tee_hold(false);
#if CONFIG_HAC_POWER_PROBE
    power_probe_after_bus(&b->i2c, b->log);  // before anything initialises the SCD41
#endif
    port_i2c_t *bus = adp_i2c_port(&b->i2c);
    b->wall_source = boot_clock_from_rtc(bus, &b->clock_adapter, b->log, &b->rtc_health);
    if (!b->lean) {
        boot_clock_clkout_off(bus, b->log);
        start_touch(b);
    }
    if (display != HAL_OK) {
        log_status(b->log, "the display did not start: nothing runs without one", (int64_t)display);
    }
}

// --- 4. the network, the sensors, MQTT, the battery --------------------------------

// The station's state changed, or the MQTT session's, or a message arrived:
// the event loop looks now, and the reporter with it.
static void wake_event_loop_network(void *ctx)
{
    (void)ctx;
    event_loop_post_network();
}

// What outlives the RAM: the network's settings, the look, what BSEC has learnt, the core's
// state through a deep sleep.
static void open_storage(board_t *b)
{
    adp_storage_init(&b->storage_adapter);
    b->storage = adp_storage_port(&b->storage_adapter);
}

// True if there are settings to go by. None is a normal state, `without` says what it means;
// some that are there and of no use are not.
static bool settings_kept(const board_t *b, hal_status_t loaded, const char *without)
{
    if (loaded != HAL_OK) {
        const bool none = loaded == HAL_ERR_NOT_FOUND;
        const log_field_t fields[] = {
            log_str("kept", none ? "none" : hal_status_name(loaded)),
        };
        port_log_write(b->log, none ? LOG_LEVEL_INFO : LOG_LEVEL_ERROR, "main", without, fields,
                       1u);
    }
    return loaded == HAL_OK;
}

// The Wi-Fi station for the network kept on this board, its driver set up and its radio off:
// the radio's start is first_redraw_over()'s. NULL without one -- the rest runs all the same, and
// the adapter is there for an access point (docs/adr/0066) -- and the port, answering NET_FAILED at
// up(), when the station could not be set up: the console says why.
static port_net_t *start_network(board_t *b)
{
    const bool kept =
        settings_kept(b, net_settings_load_wifi(b->storage, &b->wifi),
                      "Wi-Fi off: no network to join (the menu's Network, or wifi_set at the "
                      "console)");
    if (!kept && b->lean) {
        return NULL;  // nobody opens a menu in it
    }
    const adp_net_config_t cfg = {
        .ssid = b->wifi.ssid,
        .password = b->wifi.password,
        .hostname = (b->device_id[0] != '\0') ? b->device_id : NULL,
        .for_one_report = b->lean,
        .clock = b->clock,
        .log = b->log,
        .task_stack_bytes = NET_TASK_STACK_BYTES,
        .task_priority = NET_TASK_PRIORITY,
        .task_core = NET_TASK_CORE,
    };
    const hal_status_t st = adp_net_init(&b->net_adapter, &cfg);
    if (st != HAL_OK) {
        log_status(b->log, "Wi-Fi not set up: no network", (int64_t)st);
    }
    adp_net_set_waker(&b->net_adapter, wake_event_loop_network, NULL);
    return kept ? adp_net_port(&b->net_adapter) : NULL;
}

// Time from the network, for a board with one: the RTC's alarm taken
// back, its INT interrupting, and the wait for the station's first address,
// when SNTP starts; the rest is the event loop's, through net_time_step().
// Not in a lean wake, whose few seconds of a link are the report's: on a battery the
// RTC keeps the time alone (docs/adr/0053). True when the event loop is to step it.
static bool start_net_time(board_t *b)
{
    if (b->net == NULL || b->lean) {
        return false;
    }
    const net_time_config_t cfg = {
        .bus = adp_i2c_port(&b->i2c),
        .rtc_address = BOARD_RTC_I2C_ADDRESS,
        .clock = b->clock,
        .log = b->log,
        .wall_source = &b->wall_source,
        .rtc_health = &b->rtc_health,
        .server = CONFIG_HAC_SNTP_SERVER,
        .wake = event_loop_post_time,
    };
    return net_time_init(&cfg) == HAL_OK;
}

static void note_periodic_start(void)
{
    measuring_since_note(adp_clock_powered_ms());
}

// The board's two sensors, set up on the bus and handed to the sensor
// manager with the priorities of docs/architecture.md 6.3: temperature and
// humidity from the BME68x, the SCD41 as fallback; CO2 from the SCD41 alone;
// pressure, gas and IAQ from the BME68x alone -- IAQ only where BSEC is
// linked, and never CO2 from it. Nothing touches the bus here: the event
// loop's first poll initialises both, on its own task.
static void compose_sensors(board_t *b)
{
    const scd4x_source_config_t scd4x_cfg = {
        .bus = adp_i2c_port(&b->i2c),
        .clock = b->clock,
        .log = b->log,
        .address = BOARD_SCD4X_I2C_ADDRESS,
        .id = SCD4X_SOURCE_ID,
        // On USB; single shots at a battery's pace, which the core sets (docs/adr/0052).
        .mode = SCD4X_MODE_PERIODIC,
        .measured_for_ms = measuring_since_ms(adp_clock_powered_ms()),
        .periodic_begins = note_periodic_start,
    };
    const bme68x_composed_config_t bme68x_cfg = {
        .bus = adp_i2c_port(&b->i2c),
        .clock = b->clock,
        .log = b->log,
        .address = BOARD_BME68X_I2C_ADDRESS,
        .id = BME68X_SOURCE_ID,
#if CONFIG_HAC_BSEC
        .storage = b->storage,  // for what BSEC has learnt (docs/adr/0050)
#endif
    };
    (void)scd4x_source_setup(&b->scd4x, &scd4x_cfg);
#if CONFIG_HAC_BSEC
    (void)bme68x_bsec_source_setup(&b->bme68x, &bme68x_cfg);
#else
    (void)bme68x_source_setup(&b->bme68x, &bme68x_cfg);
#endif

    const sensor_manager_config_t cfg = sensor_manager_config_default();
    sensor_manager_t *mgr = &b->sensors;
    sensor_manager_init(mgr, b->clock, b->log, &cfg);
    (void)sensor_manager_add(mgr, &b->scd4x.port, SENSOR_MANAGER_DEFAULT_INTERVAL_MS);
    (void)sensor_manager_add(mgr, &b->bme68x.port, BME68X_INTERVAL_MS);

    static const uint8_t prefer_bme68x[] = {BME68X_SOURCE_ID, SCD4X_SOURCE_ID};
    static const uint8_t only_bme68x[] = {BME68X_SOURCE_ID};
    static const uint8_t only_scd4x[] = {SCD4X_SOURCE_ID};
    (void)sensor_manager_set_priority(mgr, QUANTITY_TEMPERATURE, prefer_bme68x, 2u);
    (void)sensor_manager_set_priority(mgr, QUANTITY_HUMIDITY, prefer_bme68x, 2u);
    (void)sensor_manager_set_priority(mgr, QUANTITY_PRESSURE, only_bme68x, 1u);
    (void)sensor_manager_set_priority(mgr, QUANTITY_CO2, only_scd4x, 1u);
    (void)sensor_manager_set_priority(mgr, QUANTITY_GAS_RESISTANCE, only_bme68x, 1u);
    (void)sensor_manager_set_priority(mgr, QUANTITY_IAQ, only_bme68x, 1u);
}

// MQTT, for a board with a network and a broker: the topics from the
// image's prefix and the device id, the client and its task, and the
// reporter, which connects once the station's link is up -- the radio starts
// after the first redraw (first_redraw_over()), so the first session comes some
// seconds after it. After the sensors, whose capabilities say which entities
// discovery announces.
// NULL without telemetry; the core then runs without a reporter, and
// the status bar shows no broker, and a Wi-Fi of which nothing is known.
static reporter_t *start_telemetry(board_t *b)
{
    static adp_mqtt_t s_mqtt;
    static mqtt_topics_t s_topics;
    static reporter_t s_reporter;
    if (b->net == NULL) {
        return NULL;  // start_network() has said so
    }
    if (!settings_kept(b, net_settings_load_mqtt(b->storage, &b->broker),
                       "MQTT off: no broker to report to (mqtt_set at the console)")) {
        return NULL;
    }
    if (mqtt_topics_init(&s_topics, CONFIG_HAC_MQTT_TOPIC_PREFIX, b->device_id,
                         MQTT_DISCOVERY_PREFIX_DEFAULT) != HAL_OK) {
        const log_field_t fields[] = {
            log_str("prefix", CONFIG_HAC_MQTT_TOPIC_PREFIX),
            log_str("device_id", (b->device_id[0] != '\0') ? b->device_id : "-"),
        };
        port_log_write(b->log, LOG_LEVEL_ERROR, "main",
                       "MQTT off: the topic prefix or the device id is not valid "
                       "(core/reporting/topics.h)",
                       fields, sizeof(fields) / sizeof(fields[0]));
        return NULL;
    }
    const adp_mqtt_config_t cfg = {
        .broker_uri = b->broker.uri,
        .username = b->broker.username,
        .password = b->broker.password,
        .net = b->net,
        .clock = b->clock,
        .log = b->log,
        .task_stack_bytes = MQTT_TASK_STACK_BYTES,
        .task_priority = MQTT_TASK_PRIORITY,
        .task_core = MQTT_TASK_CORE,
    };
    if (adp_mqtt_init(&s_mqtt, &cfg) != HAL_OK) {
        return NULL;  // logged by the adapter
    }
    adp_mqtt_set_waker(&s_mqtt, wake_event_loop_network, NULL);

    const esp_app_desc_t *app = esp_app_get_description();
    reporter_deps_t deps = {
        .telemetry = adp_mqtt_port(&s_mqtt),
        .net = b->net,
        .log = b->log,
        .topics = &s_topics,
    };
    deps.discovery.device.name = HA_DEVICE_NAME;
    deps.discovery.device.manufacturer = HA_MANUFACTURER;
    deps.discovery.device.model = HA_MODEL;
    deps.discovery.device.hw_version = BOARD_SILKSCREEN_REVISION;
    deps.discovery.device.sw_version = app->version;
    deps.discovery.origin.name = HA_ORIGIN_NAME;
    deps.discovery.origin.sw_version = app->version;
    deps.discovery.origin.support_url = HA_SUPPORT_URL;
    deps.discovery.caps = (sensor_caps_t)(b->scd4x.port.caps | b->bme68x.port.caps);
    deps.discovery.has_rssi = true;
    deps.discovery.has_battery = true;
    deps.discovery.has_power_source = BOARD_USB_SENSE_FITTED != 0;
    deps.discovery.takes_firmware = true;
    const reporter_config_t rcfg = reporter_config_default();
    if (reporter_init(&s_reporter, &deps, &rcfg) != HAL_OK) {
        port_log_write(b->log, LOG_LEVEL_ERROR, "main",
                       "MQTT off: the reporter would not start (a discovery config too long?)",
                       NULL, 0u);
        return NULL;
    }
    const log_field_t fields[] = {
        log_str("topics", s_topics.base),
        log_str("discovery", s_topics.discovery_prefix),
        log_str("sw_version", app->version),
    };
    port_log_write(b->log, LOG_LEVEL_INFO, "main", "MQTT: the reporter waits for the link", fields,
                   sizeof(fields) / sizeof(fields[0]));
    b->mqtt = &s_mqtt;
    return &s_reporter;
}

// The power source and the battery's gauge over it (docs/adr/0040, 0043).
static void start_battery(board_t *b)
{
    // Without the ADC the gauge finds no good burst, and the bar has no percentage;
    // without the calibration, the same. adp_power logs it.
    (void)adp_power_init(&b->power_adapter, b->log);
    battery_gauge_config_t cfg = battery_gauge_config_default();
    cfg.curve = board_battery_curve;
    cfg.curve_points = board_battery_curve_points;
    cfg.lowest_cell_mv = BOARD_BATTERY_LOWEST_CELL_MV;
    cfg.highest_cell_mv = BOARD_BATTERY_HIGHEST_CELL_MV;
    cfg.charging_mv = board_battery_charging_mv;
    cfg.source_id = BATTERY_SOURCE_ID;
    power_status_init(&b->power, adp_power_port(&b->power_adapter), &cfg);
}

// --- 3. a bench image's program, instead of the rest ---------------------------

#if CONFIG_HAC_EPD_CALIBRATION
// The panel measured (docs/adr/0008-panel-timing.md): no sensors, and the panel
// keeps its last image.
static void run_calibration(board_t *b)
{
    const epd_calibration_config_t calibration = {
        .iterations = (uint32_t)CONFIG_HAC_EPD_CALIBRATION_ITERATIONS,
#if CONFIG_HAC_EPD_CALIBRATION_GHOST_SHIFT
        .ghost_pattern = EPD_CAL_GHOST_SHIFT,
#else
        .ghost_pattern = EPD_CAL_GHOST_SAWTOOTH,
#endif
        .ghost_partials = (uint32_t)CONFIG_HAC_EPD_CALIBRATION_GHOST_PARTIALS,
        .ghost_pause_ms = (uint32_t)CONFIG_HAC_EPD_CALIBRATION_GHOST_PAUSE_MS,
        .residue_normal_fulls = (uint32_t)CONFIG_HAC_EPD_CALIBRATION_RESIDUE_NORMAL_FULLS,
        .residue_deep_events = (uint32_t)CONFIG_HAC_EPD_CALIBRATION_RESIDUE_DEEP_EVENTS,
        .residue_extra_clears = (uint32_t)CONFIG_HAC_EPD_CALIBRATION_RESIDUE_EXTRA_CLEARS,
    };
    epd_calibration_run(b->display, b->clock, b->log, &calibration);
}
#endif

#if CONFIG_HAC_POWER_PROBE
// The power probe's program (docs/adr/0042-the-power-probe.md): the network,
// the sensors and the reporter composed as for the usual firmware -- nothing
// started, the radio off -- and handed to power_probe.c, which steps each where
// its program asks. No card's task and no console.
static void run_power_probe(board_t *b)
{
    open_storage(b);
    b->net = start_network(b);
    compose_sensors(b);
    b->reporter = start_telemetry(b);
    const power_probe_deps_t deps = {
        .log = b->log,
        .clock = b->clock,
        .display = b->display,
        .i2c = &b->i2c,
        .touch = &b->touch,
        .zone = &b->zone,
        .sensors = &b->sensors,
        .net = b->net,
        .net_adapter = &b->net_adapter,
        .reporter = b->reporter,
    };
    if (!power_probe_run(&deps)) {
        port_log_write(b->log, LOG_LEVEL_ERROR, "main", "power probe: no task for the program",
                       NULL, 0u);
    }
    boot_report_main_stack(b->log);
}
#endif

// True: the program has the board, and nothing of the usual firmware follows.
static bool run_bench_program(board_t *b)
{
#if CONFIG_HAC_EPD_TEST_PATTERN
    epd_test_pattern_run(b->display, b->clock, b->log);
#endif
#if CONFIG_HAC_EPD_CALIBRATION
    run_calibration(b);
    return true;
#elif CONFIG_HAC_POWER_PROBE
    if (b->probe.mode == PROBE_MODE_PROGRAM) {
        run_power_probe(b);
        return true;
    }
#endif
    (void)b;
    return false;
}

// --- 5. the core and its task -------------------------------------------------------
//
// The core's hooks (core/app/app_core.h), `ctx` the board.

// Each new sample or failure to the card's task, which records it -- a copy
// into its queue, never a wait on the card; the measured temperature to the
// display adapter for EPDiy's waveform selection -- through the adapter's own
// function, not port_display (adp_display.h); and the minute's lines.
static void on_reading(void *ctx, const air_reading_t *reading, const recorder_event_t *events,
                       size_t event_count, uint64_t now_ms)
{
    board_t *b = ctx;
    card_writer_post(events, event_count);
#if !CONFIG_HAC_DISPLAY_NULL
    const measurement_f32_t *t = &reading->air.temperature_c;
    adp_display_set_temperature(&b->display_adapter, t->status == VAL_OK, t->value);
#endif
    loop_log_reading(&b->loop_log, reading, now_ms);
}

// The network and the broker as this boot found them, and how it goes with both.
static network_facts_t given_facts(board_t *b)
{
    adp_net_status_t net;
    adp_net_status(&b->net_adapter, &net);
    return (network_facts_t){
        .ssid = (b->wifi.ssid[0] != '\0') ? b->wifi.ssid : NULL,
        .wifi = screen_facts_wifi(&net),
        .rssi_dbm = net.rssi_dbm,
        .broker = (b->broker.uri[0] != '\0') ? net_settings_broker_address(&b->broker) : NULL,
        .setup = setup_session_facts(&b->setup),
    };
}

// Read on the loop's task, at every step; the card's task and the console write these, a word
// each, net_time_step() on this task, and the touch task the controller's, read
// without waiting for its lock.
static void facts(void *ctx, screen_inputs_t *in)
{
    board_t *b = ctx;
    card_writer_facts_t recording;
    card_writer_facts(&recording);
    in->recorder.present = recording.card.medium != CARD_MEDIUM_NO_OWNER;
    in->recorder.state = recording.recorder;
    in->card = recording.card;
    in->clock_source = screen_facts_clock_word(b->wall_source);
    adp_input_health_t touch = {.asleep = b->lean};  // not set up in a lean wake
    if (!b->lean) {
        adp_input_health(&b->touch, &touch);
    }
    in->touch = screen_facts_touch(&touch);
    in->usb = screen_facts_usb(card_writer_usb_disk(), usb_serial_jtag_is_connected());
    net_time_status_t net_time;
    const bool measured = b->net_time;
    if (measured) {
        net_time_status(&net_time);
    }
    in->rtc = screen_facts_rtc(&b->rtc_health, measured ? &net_time : NULL);
    in->given = given_facts(b);
    in->firmware.version = esp_app_get_description()->version;
}

// What somebody at the card's page asks for goes to the card's task, which says how far it is.
static void ask_of_the_card(void *ctx, card_work_t work)
{
    (void)ctx;
    (void)card_writer_ask(work);
}

// Not while the card is lent to a PC, whose disk the restart would pull out, or while the card's
// task looks for an update of its own.
static bool install_from_the_network(void *ctx, const firmware_offer_t *offer)
{
    (void)ctx;
    return !card_writer_busy() && fw_fetch_begin(offer);
}

// The page begins with what is kept now, which the console may have changed since the boot.
static void set_the_network_up(void *ctx, bool open)
{
    board_t *b = ctx;
    if (open) {
        (void)net_settings_load_wifi(b->storage, &b->setup_kept.wifi);
        (void)net_settings_load_mqtt(b->storage, &b->setup_kept.mqtt);
        b->setup_language = language_of(&b->core.look);
    }
    setup_session_ask(&b->setup, open);
}

#if !CONFIG_HAC_DISPLAY_NULL
// The rail up as a redraw is decided, so that its settling passes while the
// frame renders (docs/adr/0043, amendment), and down again if the redraw
// flushed nothing. Nothing on a board that keeps the rail up.
static void around_redraw(void *ctx, bool begins)
{
    board_t *b = ctx;
    if (begins) {
        adp_display_rail_prepare(&b->display_adapter);
    } else {
        adp_display_rail_release(&b->display_adapter);
    }
}

// adp_display_rail_idle_off()'s hook: nothing in PSRAM while the rail rises
// (log_tee_hold(): before the rework the chip reset itself at the rise until the
// log was held off it, and nothing has tested without since).
static void rail_rising(void *ctx, bool rising)
{
    (void)ctx;
    log_tee_hold(rising);
}
#endif

// What is due on this task beside the core: a crash's report cleared from the flash, now that it
// is on the card, the network's settings written there, their setup's end and the RTC's time.
static uint64_t loop_work(void *ctx, uint64_t now_ms)
{
    board_t *b = ctx;
    crash_report_step();
    net_settings_writer_step();
    const uint64_t setup = setup_session_step(&b->setup, now_ms);
    const uint64_t time = b->net_time ? net_time_step(ctx, now_ms) : APP_CORE_NO_DEADLINE;
    return (setup < time) ? setup : time;
}

// An image that got this far after an update is confirmed, so the bootloader
// keeps it (docs/adr/0037-firmware-from-the-card.md) -- the boot, the rail, the
// sensors' bring-up and a frame on the glass behind it. One whose frames never
// get there stays unconfirmed, and the next reset brings the image before it back.
static void first_frame_shown(void *ctx)
{
    board_t *b = ctx;
    fw_update_confirm_running();
    b->unconfirmed = fw_update_unconfirmed();
}

// The radio on, now that the switched rail has long settled and the panel has
// stopped being driven -- whether or not the frame reached the glass, since a
// dark screen is no reason to be off the network. up() only asks; the station's
// task starts the radio -- its RF calibration the current this waits for -- and
// joins. The next panel drive is a sensor cycle away at least (update_policy's
// min_redraw_interval_ms), or a second when this one failed, unless someone
// taps -- or the first frame was the diagnostics screen, a tap during the boot:
// its content redraws at once since ADR 0038's amendment, so a partial refresh
// for what changed during the first frame's flush may start within milliseconds
// of this, beside the RF calibration. A rare path, not guarded.
//
// Not on a battery, where the reporter brings the network up, a report at a time, and keeps
// it up once USB is in.
static void first_redraw_over(void *ctx, bool shown)
{
    board_t *b = ctx;
    loop_log_first_frame(&b->loop_log, shown, b->clock->now_ms(b->clock));
    if (b->net != NULL && b->core.duty.policy.kept.mode == POWER_MODE_USB) {
        (void)b->net->up(b->net);
    }
}

// event_loop.h's alive hook.
static void loop_alive(void *ctx)
{
    (void)ctx;
    hang_watch_hang_if_asked();
    hang_watch_feed();
}

// --- the network set up from a phone (docs/adr/0066), `ctx` the board ----------------

static void settings_came(void *ctx)
{
    board_t *b = ctx;
    setup_session_kept(&b->setup);
    event_loop_post_settings();
}

// adp_net_point_config_t's: the page and the names behind the access point, on the station's task.
// Without the names the page is found by its address.
static bool serve_setup(void *ctx, const uint8_t *address)
{
    board_t *b = ctx;
    if (address == NULL) {
        setup_names_stop();
        setup_server_stop();
        return true;
    }
    const setup_server_config_t cfg = {
        .log = b->log,
        .language = b->setup_language,
        .device = b->setup.name,
        .address = address,
        .kept = &b->setup_kept,
        .on_kept = settings_came,
        .ctx = b,
    };
    const hal_status_t page = setup_server_start(&cfg);
    if (page != HAL_OK) {
        log_status(b->log, "no page for the network's setup", (int64_t)page);
        return false;
    }
    const hal_status_t names = setup_names_start(address);
    if (names != HAL_OK) {
        log_status(b->log, "the setup's page does not open by itself", (int64_t)names);
    }
    return true;
}

static hal_status_t open_point(void *ctx, const char *name, const char *password)
{
    board_t *b = ctx;
    const adp_net_point_config_t cfg = {
        .name = name,
        .password = password,
        .serve = serve_setup,
        .ctx = b,
    };
    return adp_net_point_open(&b->net_adapter, &cfg);
}

static void close_point(void *ctx)
{
    board_t *b = ctx;
    adp_net_point_close(&b->net_adapter);
}

static adp_net_point_t point(void *ctx, uint8_t address[PORT_NET_IPV4_LEN])
{
    board_t *b = ctx;
    adp_net_status_t net;
    adp_net_status(&b->net_adapter, &net);
    memcpy(address, net.point_ipv4, PORT_NET_IPV4_LEN);
    return net.point;
}

// The card's files closed first, the lines about all this among them, unless a PC has it.
static void restart(void *ctx)
{
    (void)ctx;
    if (!card_writer_busy()) {
        (void)card_writer_put_away();
    }
    esp_restart();
}

static void set_up_setup(board_t *b)
{
    const setup_session_deps_t deps = {
        .log = b->log,
        .device_id = b->device_id,
        .ctx = b,
        .open_point = open_point,
        .close_point = close_point,
        .point = point,
        .random = esp_random,
        .restart = restart,
    };
    setup_session_init(&b->setup, &deps);
}

// --- the battery's sleeps (battery_rest.h), `ctx` the board --------------------------

static app_sleep_t prepare_core(void *ctx, uint64_t *wake_ms)
{
    board_t *b = ctx;
    return app_core_prepare_sleep(&b->core, wake_ms);
}

// An image that has not confirmed itself is to run on to its first frame, or to be rolled
// back by a reset, which a wake from deep sleep is not. But not for a panel that shows nothing,
// awake until the cell is empty and beyond: the tries go on between sleeps, and so does the
// wait for a reset. Nor is the RTC left in the middle of being set (net_time_busy()), or a crash's
// report on the card and still in the flash, or an update on its way from the network.
static bool kept_awake(void *ctx)
{
    const board_t *b = ctx;
    const bool first_frame_due = b->unconfirmed && !app_core_panel_given_up(&b->core);
    const bool rtc_busy = b->net_time && net_time_busy();
    return !b->boot_over || first_frame_due || rtc_busy || card_writer_busy() ||
           crash_report_busy() || setup_session_busy(&b->setup) || fw_update_claimed();
}

static void wait_for_the_radio(board_t *b)
{
    const uint64_t until_ms = b->clock->now_ms(b->clock) + RADIO_OFF_WAIT_MS;
    while (!adp_net_radio_off(&b->net_adapter) && b->clock->now_ms(b->clock) < until_ms) {
        vTaskDelay(1);
    }
}

// The card the last: what the others say on their way is still on it.
static void lay_down(void *ctx)
{
    board_t *b = ctx;
    if (b->net != NULL) {
        (void)b->net->down(b->net);
    }
    wait_for_the_radio(b);
    if (!b->lean) {
        (void)adp_input_sleep(&b->touch);
    }
#if !CONFIG_HAC_DISPLAY_NULL
    adp_display_rail_release(&b->display_adapter);
#endif
    (void)card_writer_put_away();
}

static bool button_held(void *ctx)
{
    (void)ctx;
    return board_button_pressed();
}

static void deep_sleep(void *ctx, uint64_t ms, bool button_wakes)
{
    const board_t *b = ctx;
    board_sleep_for(ms, button_wakes, b->log);
}

// Every task stands still in it, so only with nothing on but the sensors.
static bool light_sleep(void *ctx, uint32_t ms)
{
    board_t *b = ctx;
    return b->boot_over && !fw_update_claimed() && adp_net_radio_off(&b->net_adapter) &&
           board_sleep_lightly(ms) == HAL_OK;
}

// A lean wake cannot become the board that USB wants, so it starts again as one, and the
// sensors warm up anew. A plug that comes during the sleep, as nearly all do, wakes the board
// with everything and its state.
static void usb_came(void *ctx)
{
    board_t *b = ctx;
    port_log_write(b->log, LOG_LEVEL_INFO, "main", "USB is in: restarting with everything", NULL,
                   0u);
    lay_down(b);
    esp_restart();
}

static void set_up_rest(board_t *b)
{
    const uint64_t now_ms = b->clock->now_ms(b->clock);
    const battery_rest_deps_t deps = {
        .clock = b->clock,
        .log = b->log,
        .ctx = b,
        .prepare_core = prepare_core,
        .kept_awake = kept_awake,
        .lay_down = lay_down,
        .button_held = button_held,
        .deep_sleep = deep_sleep,
        .light_sleep = light_sleep,
        .usb_came = usb_came,
        .lean = b->lean,
        .button_was_held = &s_button_was_held,
        .awake_until_ms = battery_rest_awake_until(b->wake == BOARD_WAKE_BUTTON,
                                                   b->core.duty.policy.kept.mode, now_ms),
    };
    battery_rest_init(&b->rest, &deps);
}

// app_main() is through; the loop, if it wanted to sleep meanwhile, looks again.
static void end_boot(board_t *b)
{
    b->boot_over = true;
    event_loop_post_input();
}

static void log_panel(const board_t *b)
{
    const port_display_t *d = b->display;
    const log_field_t fields[] = {
        log_u64("width", d->width),
        log_u64("height", d->height),
        log_u64("min_full_refresh_interval_ms", d->min_full_refresh_interval_ms),
        log_u64("max_partial_refreshes_before_full", d->max_partial_refreshes_before_full),
    };
    port_log_write(b->log, LOG_LEVEL_INFO, "main", "panel and policy limits", fields,
                   sizeof(fields) / sizeof(fields[0]));
}

// The readings' history (docs/adr/0062), in PSRAM: nine kilobytes, most of them the graph that
// is on the screen. NULL, and a line that says why, on a board whose partition table is from
// before it: an update from the card brings no table.
static history_t *open_history(board_t *b)
{
    if (adp_flash_init(&b->history_flash, HISTORY_PARTITION) != HAL_OK) {
        port_log_write(b->log, LOG_LEVEL_ERROR, "main",
                       "no history: this board's partition table has no room for it, a flash over "
                       "USB brings one",
                       NULL, 0u);
        return NULL;
    }
    history_t *h = heap_caps_malloc(sizeof(*h), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (h == NULL) {
        port_log_write(b->log, LOG_LEVEL_ERROR, "main", "no history: no memory for it", NULL, 0u);
        return NULL;
    }
    history_init(h, adp_flash_port(&b->history_flash));
    return h;
}

static app_core_deps_t core_deps(board_t *b)
{
    const size_t frame_bytes =
        framebuffer_required_size(b->display->width, b->display->height, b->display->format);
    const app_core_deps_t deps = {
        .clock = b->clock,
        .display = b->display,
        .input = b->lean ? NULL : adp_input_port(&b->touch),
        .zone = &b->zone,
        .sensors = &b->sensors,
        .power = &b->power,
        .reporter = b->reporter,
        .history = b->history,
        // In PSRAM as the display's own framebuffer is: internal RAM has
        // nowhere near the room for a second 253 KB (docs/hardware/board_notes.md,
        // "Memory budget").
        .glass_pixels = heap_caps_malloc(frame_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT),
        .glass_pixels_size = frame_bytes,
        .storage = b->storage,
        // Without it the core never lets the board sleep.
        .sleep_room = SLEEPS_ON_A_BATTERY
                          ? heap_caps_malloc(sizeof(persisted_state_t), MALLOC_CAP_SPIRAM)
                          : NULL,
        .observer = loop_log_observer(&b->loop_log),
        .hooks =
            {
                .ctx = b,
                .on_reading = on_reading,
                .facts = facts,
                .card = ask_of_the_card,
                .network_setup = set_the_network_up,
                .firmware_install = install_from_the_network,
                .work = loop_work,
#if !CONFIG_HAC_DISPLAY_NULL
                .around_redraw = around_redraw,
#endif
                .first_frame_shown = first_frame_shown,
                .first_redraw_over = first_redraw_over,
            },
    };
    return deps;
}

// What the console and the setup's page are given of the network's settings goes into the flash on
// the loop's task. Not in a lean wake, which has neither.
static void start_settings_writer(const board_t *b)
{
    const net_settings_writer_deps_t deps = {
        .storage = b->storage,
        .clock = b->clock,
        .log = b->log,
        .due = event_loop_post_settings,
    };
    (void)net_settings_writer_init(&deps);  // logged by it
}

static bool start_loop(board_t *b)
{
    loop_log_init(&b->loop_log, b->log, &b->sensors, &b->power,
                  adp_power_last_burst(&b->power_adapter), b->clock->now_ms(b->clock));
    b->history = open_history(b);
    set_up_setup(b);  // the core asks for its facts from the first
    const app_core_deps_t deps = core_deps(b);
    const app_core_config_t cfg = app_core_config_default();
    const hal_status_t st = app_core_init(&b->core, &deps, &cfg);
    if (st != HAL_OK) {
        log_status(b->log, "the core did not start: no memory for the glass's frame?", (int64_t)st);
        return false;
    }
    if (b->wake == BOARD_WAKE_USB && b->reporter == NULL && b->net != NULL) {
        // For the clock alone: first_redraw_over() was in a boot before the sleep.
        (void)b->net->up(b->net);
    }
    set_up_rest(b);
    if (!b->lean) {
        start_settings_writer(b);
    }
    const event_loop_deps_t loop = {
        .core = &b->core,
        .clock = b->clock,
        .log = b->log,
        .alive = loop_alive,
        .rest = SLEEPS_ON_A_BATTERY ? battery_rest : NULL,
        .rest_ctx = &b->rest,
    };
    return event_loop_start(&loop, EVENT_LOOP_TASK_STACK_BYTES, EVENT_LOOP_TASK_PRIORITY,
                            EVENT_LOOP_TASK_CORE);
}

// --- 6. firmware over the network, the card and the console --------------------------

// fw_update.h's progress hook, on the task that installs. An update that gets on is a
// sign of life too: it may be the cure for the screen that hung the event loop,
// and must not be cut short by the watchdog.
static void show_update_progress(void *ctx, const firmware_update_progress_t *progress)
{
    (void)ctx;
    hang_watch_feed();
    event_loop_firmware_update(progress);
}

// Nothing runs until the core asks for an offer (docs/adr/0067). Without a network there is none.
static void set_up_fetching(board_t *b)
{
    const fw_fetch_config_t cfg = {
        .clock = b->clock,
        .net = b->net,
        .log = b->log,
        .owner_key = k_fw_key,
        .ctx = b,
        .progress = show_update_progress,
        .restart = restart,
        .task_stack_bytes = FETCH_TASK_STACK_BYTES,
        .task_priority = FETCH_TASK_PRIORITY,
        .task_core = FETCH_TASK_CORE,
    };
    fw_fetch_init(&cfg);
}

static recorder_t *make_recorder(board_t *b)
{
    recorder_t *rec = heap_caps_calloc(1u, sizeof(recorder_t), MALLOC_CAP_SPIRAM);
    if (rec != NULL) {
        const recorder_config_t cfg = recorder_config_default();
        recorder_init(rec, adp_sd_port(&b->sd), b->log, &b->zone, &cfg);
        (void)recorder_add_source(rec, SCD4X_SOURCE_ID, SCD4X_RECORDING_TAG, 0);
        (void)recorder_add_source(rec, BME68X_SOURCE_ID, BME68X_RECORDING_TAG,
                                  BME68X_ACCURACY_CAPS);
    }
    return rec;
}

static log_file_t *make_log_file(board_t *b)
{
    log_file_t *log_file = heap_caps_calloc(1u, sizeof(log_file_t), MALLOC_CAP_SPIRAM);
    if (log_file != NULL) {
        log_file_init(log_file, adp_sd_port(&b->sd), &b->zone);
    }
    return log_file;
}

// The card: its SPI bus, the recorder with the two sources' tags, the log's
// files, and the task that owns them all. The recorder and the log file hold
// their buffers -- some 13 KB -- in PSRAM; only the task's stack is internal.
// Without the memory or the task, recording is off and the rest runs.
//
// Called once the switched 3V3 is up and settled, never before, though the
// card itself runs from the always-on VDD3V3: whatever the card's task does
// touches PSRAM (FATFS's buffers) and the card's current is on VDD3V3, and
// neither belongs in the rail's inrush. Not, as first read, the cause of the
// boot resets of 2026-10-16: an image that started the card here still reset
// at the same point, with nothing of the card running yet -- the log's hook
// writing PSRAM in the inrush is the reading that fits both images, and
// log_tee_hold() is its answer (docs/hardware/board_log.md, "A reboot loop
// when the switched 3V3 comes up"). The log loses only the lines held then,
// and says how many.
static void start_card(board_t *b)
{
    (void)adp_sd_init(&b->sd, b->log);
    // The button the card's task samples for the USB disk mode (ADR 0036).
    const esp_err_t button = board_button_init();
    if (button != ESP_OK) {
        const log_field_t fields[] = {log_i64("esp_err", (int64_t)button)};
        port_log_write(b->log, LOG_LEVEL_WARN, "main",
                       "button not set up: usb_disk at the console only", fields, 1u);
    }

    const crash_report_deps_t crash = {
        .clock = b->clock,
        .log = b->log,
        .zone = &b->zone,
        .clear_due = event_loop_post_crash_report,
    };
    crash_report_init(&crash);
    const card_writer_deps_t deps = {
        .clock = b->clock,
        .log = b->log,
        .sd = &b->sd,
        .power = adp_power_port(&b->power_adapter),
        .recorder = make_recorder(b),
        .log_file = make_log_file(b),
        .update_progress = show_update_progress,
        .usb_disk_changed = event_loop_post_usb,
        .for_a_wake = b->lean,
    };
    (void)card_writer_start(&deps, CARD_WRITER_TASK_STACK_BYTES, CARD_WRITER_TASK_PRIORITY,
                            CARD_WRITER_TASK_CORE);
}

// The console is started last, once the event loop is running. Creating the
// REPL runs linenoise's terminal probe in the CALLER's task
// (esp_console_setup_prompt(), components/console/esp_console_common.c): it
// asks the terminal for a status report and polls for the answer 50 times
// with usleep(10 ms), which at this firmware's 10 ms tick sleeps ~20 ms a
// time. Against a terminal that never answers -- YAT, which this project's
// logs come from -- that is a second of app_main blocked. Measured
// 2026-10-13 when it still ran before the display: the first frame came a
// second late (docs/adr/0011-i2c-bus-adapter.md). Here it blocks nothing
// else; the event loop is already drawing on its own task.
//
// A display that did not start, and the bench images, leave the console off;
// their logs still carry the boot scan.
static void start_console(board_t *b)
{
    const console_deps_t console = {
        .bus = &b->i2c,
        .clock = &b->clock_adapter,
        .zone = &b->zone,
        .zone_name = LOCAL_ZONE_NAME,
        .wall_source = &b->wall_source,
        .rtc_health = &b->rtc_health,
        .touch = &b->touch,
        .net = (b->net != NULL) ? &b->net_adapter : NULL,
        .mqtt = b->mqtt,
        .device_id = b->device_id,
        .log = b->log,
    };
    (void)console_start(&console);
}

// --- the order --------------------------------------------------------------------

void app_main(void)
{
    board_t *b = &s_board;
#if CONFIG_HAC_POWER_PROBE
    // First of all: a deep sleep's held pads let go before anything drives
    // them, and the boot's decision (docs/adr/0042).
    b->probe = power_probe_early();
#endif
    start_log(b);
    start_display_and_bus(b);
    if (b->display == NULL || run_bench_program(b)) {
        return;
    }
#if !CONFIG_HAC_DISPLAY_NULL
    // The usual firmware only: the bench images step the rail themselves
    // (docs/adr/0043).
    if (BOARD_SENSORS_ON_VDD3V3) {
        adp_display_rail_idle_off(&b->display_adapter, rail_rising, NULL);
        if (b->wake != BOARD_WAKE_NONE) {
            // The picture is on the glass already: the next redraw may be hours away.
            adp_display_rail_release(&b->display_adapter);
        }
    }
#endif
    open_storage(b);
    b->net = start_network(b);
    b->net_time = start_net_time(b);
    if (!b->lean) {
        log_panel(b);
    }
    compose_sensors(b);
    b->reporter = start_telemetry(b);
    start_battery(b);
    set_up_fetching(b);
    if (b->lean) {
        start_card(b);  // no update is looked for, and the first sample is 50 ms away
    }
    if (!start_loop(b)) {
        return;
    }
    if (!b->lean) {
        start_card(b);
        start_console(b);
#if CONFIG_HAC_POWER_PROBE
        if (b->probe.mode == PROBE_MODE_BASELINE) {
            power_probe_baseline(b->log);  // step 0: this firmware, then the program
        }
#endif
        boot_report_main_stack(b->log);
    }
    end_boot(b);
}
