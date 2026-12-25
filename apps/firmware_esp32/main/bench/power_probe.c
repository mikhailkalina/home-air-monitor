// SPDX-License-Identifier: Apache-2.0
//
// The power probe's program (power_probe.h; docs/adr/0042-the-power-probe.md).
// Each step: a full refresh puts its number and title on the panel, the
// settling time passes, then its measured windows, each opened by the step's
// number in pulses on D1 and held on D0 for its length, each logged at both
// ends. Between steps nothing is measured, so what a step needs -- the rail
// raised, the radio stopped, the logs written to the card -- happens there.
//
// The card is written only between windows: mounted, the log's ring drained
// into the day's file, unmounted. A deep sleep loses the ring in PSRAM, so
// the card is written before each one, and the run's own lines survive it.

#include "power_probe.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "sdkconfig.h"

#include "driver/gpio.h"
#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_rtc_time.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"
#if CONFIG_PM_ENABLE
#include "esp_pm.h"
#endif

#include "adp_sd.h"
#include "bme68x_source.h"
#include "board_button.h"
#include "board_config.h"
#include "board_markers.h"
#include "board_power.h"
#include "card_writer.h"
#include "frame/framebuffer.h"
#include "fw_update.h"
#include "log_ring.h"
#include "log_tee.h"
#include "pcf8563.h"
#include "recording/log_file.h"
#include "scd4x_source.h"
#include "ui/fonts/font_dejavu_sans.h"
#include "ui/gfx.h"
#include "ui/view_model.h"

#define TAG "probe"

// Kconfig's in a probe build; its defaults otherwise, so that every build
// compiles this file (main/CMakeLists.txt) and the linker drops it unused.
#if CONFIG_HAC_POWER_PROBE
#define PROBE_PROGRAM ((probe_program_t)CONFIG_HAC_POWER_PROBE_PROGRAM)
#define PROBE_BASELINE_S CONFIG_HAC_POWER_PROBE_BASELINE_S
#define PROBE_STATE_S CONFIG_HAC_POWER_PROBE_STATE_S
#define PROBE_REPEATS CONFIG_HAC_POWER_PROBE_REPEATS
#else
#define PROBE_PROGRAM PROBE_PROGRAM_FLOORS
#define PROBE_BASELINE_S 300
#define PROBE_STATE_S 60
#define PROBE_REPEATS 5
#endif

// The program's task: drawing, the drivers, the reporter's step and log lines
// with fields -- the event loop's load, whose 8 KB it gets. Below the touch
// task, level with the event loop it stands in for, on its core.
#define PROBE_TASK_STACK_BYTES 8192u
#define PROBE_TASK_PRIORITY 5
#define PROBE_TASK_CORE 1

// The baseline's switch into the program: a wait and a card request.
#define SWITCH_TASK_STACK_BYTES 4096u
#define SWITCH_TASK_PRIORITY 2

// CHOICES, the program's pacing (the durations themselves are Kconfig's).
#define SETTLE_MS 5000u          // after a step's title, before its first window
#define PULSE_GAP_MS 100u        // after the step's pulses, before the window opens
#define ACTION_GAP_MS 3000u      // between one action's repetitions
#define RAIL_OFF_MS 2000u        // the rail down, in each of step 9's cycles
#define RAIL_ON_WINDOW_MS 1000u  // step 9's window after each rise
#define RAIL_CYCLES 10u
#define JOIN_TIMEOUT_MS 60000u     // the station's link, or the step is skipped
#define SESSION_TIMEOUT_MS 60000u  // the reporter's session and its state message
#define STOP_TIMEOUT_MS 15000u     // the radio stopped
#define POLL_MS 100u               // while waiting on another task's state
#define CARD_OUT_WAIT_MS 120000u   // step 15: the button, or the step is skipped
#define EJECT_TIMEOUT_MS 5000u     // the baseline's card request
#define MIN_FREQ_MHZ 80            // automatic light sleep's floor: the APB's own clock
#define PINS_WINDOW_MS 30000u      // the floors' step 1: each of its four windows
#define READ_RETRY_MS 20u          // a sensor not ready yet: asked again after this
#define READ_GIVE_UP_MS 1000u      // ... until this long past the time it gave
#define MEASURE_WAKES 3u           // the floors' battery-wake measurements
#define MEASURE_GAP_MS 3000u       // the rail down between them
#define RISE_DOWN_MS 30000u        // the rises': the rail down, its domain emptied, before each
#define RISE_UP_MS 2000u           // ... and up after it, the boost settled, before the next
#define SENSE_SETTLE_MS 1000u      // the rail down this long before the bus says who powers it
#define WAKE_SLEEP_MS 3000u        // the wakes': each deep sleep of a series

// The rises' pre-charge before PWR_EN, by variant: none, then the panel's CKV,
// STH and CKH driven high for this long -- the back-feed the floors measured,
// 32.5 mA, as a current-limited pre-charge of the rail's domain. 20 ms fills
// its ~32 uF; 300 ms also the boost's outputs. CHOICES, to be measured.
static const uint32_t k_rise_precharge_ms[PROBE_RISE_VARIANTS] = {0u, 20u, 300u};

// The SCD41's sleep, from Sensirion's driver (drivers/scd4x/vendor/scd4x_i2c.c:
// scd4x_power_down(), scd4x_wake_up() and their waits); the sensor does not
// acknowledge the wake-up.
#define SCD41_POWER_DOWN_HI 0x36u
#define SCD41_POWER_DOWN_LO 0xE0u
#define SCD41_WAKE_UP_HI 0x36u
#define SCD41_WAKE_UP_LO 0xF6u
#define SCD41_POWER_DOWN_MS 1u
#define SCD41_WAKE_UP_MS 30u
#define SCD41_COMMAND_TIMEOUT_MS 50u

// The SCD41's measurement of temperature and humidity alone (its datasheet v1.7,
// 3.11.2, and read_measurement, 3.6.2): the battery mode's look (docs/adr/0052).
#define SCD41_LOOK_HI 0x21u
#define SCD41_LOOK_LO 0x96u
#define SCD41_LOOK_MS 50u
#define SCD41_READ_HI 0xECu
#define SCD41_READ_LO 0x05u
#define SCD41_READ_BYTES 9u

// NVS: which image's run is done, by its ELF's SHA-256; the run under way,
// mirrored from RTC memory for a power-on reset mid-run; the rises' count; and
// whether the SCD41 was left asleep.
#define NVS_NAMESPACE "power_probe"
#define NVS_KEY_DONE "done"
#define NVS_KEY_RUN "run"
#define NVS_KEY_RISES "rises"
#define NVS_KEY_SCD41_DOWN "scd41_down"
#define SHA_TEXT_LEN 65u
#define RUN_SHA_LEN 16u  // the run's image: the first hex digits of its ELF's SHA-256

#define US_PER_MS 1000u
#define US_PER_S 1000000ull
#define MS_PER_S 1000u

// The rail line of a framebuffer's text, from the top: baselines.
#define TEXT_X 40
#define TITLE_Y 80
#define STEP_Y 150
#define NAME_Y 230
#define NOTE_Y 300
#define FOOT_Y 500
#define COUNTER_X 640
#define COUNTER_Y 300
#define COUNTER_W 280
#define COUNTER_H 130

// What survives a deep sleep and a software reset; a power-on finds garbage,
// which the record's magic and check reject.
static RTC_NOINIT_ATTR probe_record_t s_record;
static RTC_NOINIT_ATTR probe_wakes_t s_wakes;

static probe_boot_t s_boot;
static esp_reset_reason_t s_reason;
static bool s_done;
static bool s_button;
static bool s_usb;  // G1: VBUS on IO10 at boot

// The panel's lines from the S3 (board_config.h): the data bus, and the
// gate clock, start pulse and pixel clock. With the rail down, one of these
// driving high is the likeliest feed of the 37 mA the survey found flowing
// (board_log.md, "The power probe on the board", first run).
static const int k_panel_data_pins[] = {BOARD_EPD_DATA_GPIOS};
static const int k_panel_control_pins[] = {BOARD_EPD_CLOCK_GPIOS};

typedef struct {
    power_probe_deps_t d;
    adp_sd_t sd;
    log_file_t *log_file;  // PSRAM
    bool card_ready;
    bool rail_on;
    bool bus_up;  // adp_i2c's controller, which the rail's switch takes down with it
    bool touch_asleep;
    scd4x_source_t scd4x;           // single shot: idle between shots
    scd4x_source_t scd4x_periodic;  // the floors' step 2: the same sensor, periodic
    bme68x_source_t bme68x;         // forced mode: asleep between measurements
    air_reading_t reading;          // the air of step 2's last, for the reports
    uint32_t frame;
} probe_t;

static probe_t s_p;

// --- small things --------------------------------------------------------------------

static uint64_t now_ms(const probe_t *p)
{
    return p->d.clock->now_ms(p->d.clock);
}

static void wait_ms(uint32_t ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms));
}

static uint32_t state_ms(void)
{
    return (uint32_t)PROBE_STATE_S * MS_PER_S;
}

static void log_line(const probe_t *p, log_level_t level, const char *message,
                     const log_field_t *fields, size_t n)
{
    port_log_write(p->d.log, level, TAG, message, fields, n);
}

static probe_reset_t reset_kind(esp_reset_reason_t r)
{
    switch (r) {
        case ESP_RST_POWERON:
        case ESP_RST_EXT:
            return PROBE_RESET_POWER_ON;
        case ESP_RST_SW:
            return PROBE_RESET_SOFTWARE;
        case ESP_RST_DEEPSLEEP:
            return PROBE_RESET_DEEP_SLEEP;
        case ESP_RST_PANIC:
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT:
        case ESP_RST_BROWNOUT:
        case ESP_RST_PWR_GLITCH:
        case ESP_RST_CPU_LOCKUP:
            return PROBE_RESET_FAULT;
        default:
            return PROBE_RESET_OTHER;
    }
}

static const char *mode_name(probe_mode_t mode)
{
    switch (mode) {
        case PROBE_MODE_BASELINE:
            return "baseline";
        case PROBE_MODE_PROGRAM:
            return "program";
        case PROBE_MODE_NORMAL:
            break;
    }
    return "normal";
}

// --- NVS: is this image's run done? --------------------------------------------------

static void image_sha(char out[SHA_TEXT_LEN])
{
    memset(out, 0, SHA_TEXT_LEN);
    (void)esp_app_get_elf_sha256(out, SHA_TEXT_LEN);
}

static bool run_done(void)
{
    if (nvs_flash_init() != ESP_OK) {
        return false;  // never erased here: the PHY's calibration lives there too
    }
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    char stored[SHA_TEXT_LEN] = {0};
    size_t len = sizeof(stored);
    const esp_err_t err = nvs_get_str(h, NVS_KEY_DONE, stored, &len);
    nvs_close(h);
    char mine[SHA_TEXT_LEN];
    image_sha(mine);
    return err == ESP_OK && strcmp(stored, mine) == 0;
}

static esp_err_t mark_done(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    char mine[SHA_TEXT_LEN];
    image_sha(mine);
    err = nvs_set_str(h, NVS_KEY_DONE, mine);
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

// The run under way: RTC memory's record, and the same in NVS with the image's
// SHA, so that a power-on reset mid-run carries it on (probe_plan_boot()).
typedef struct {
    probe_record_t record;
    char sha[RUN_SHA_LEN];
} stored_run_t;

static bool stored_run_get(probe_record_t *out)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    stored_run_t run;
    size_t len = sizeof(run);
    const esp_err_t err = nvs_get_blob(h, NVS_KEY_RUN, &run, &len);
    nvs_close(h);
    char mine[SHA_TEXT_LEN];
    image_sha(mine);
    if (err != ESP_OK || len != sizeof(run) || memcmp(run.sha, mine, RUN_SHA_LEN) != 0) {
        return false;
    }
    *out = run.record;
    return true;
}

static esp_err_t nvs_put(const char *key, const void *data, size_t len)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = (data != NULL) ? nvs_set_blob(h, key, data, len) : nvs_erase_key(h, key);
    if (err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

// RTC memory's record and NVS's together: every change of step, before
// anything that may reset the chip.
static void set_record(probe_record_t r)
{
    s_record = r;
    stored_run_t run;
    memset(&run, 0, sizeof(run));
    run.record = r;
    char mine[SHA_TEXT_LEN];
    image_sha(mine);
    memcpy(run.sha, mine, RUN_SHA_LEN);
    (void)nvs_put(NVS_KEY_RUN, &run, sizeof(run));
}

static bool rises_get(probe_rises_t *out)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    size_t len = sizeof(*out);
    const esp_err_t err = nvs_get_blob(h, NVS_KEY_RISES, out, &len);
    nvs_close(h);
    return err == ESP_OK && len == sizeof(*out) && probe_rises_valid(out);
}

static bool flag_get(const char *key)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    uint8_t v = 0u;
    size_t len = sizeof(v);
    const esp_err_t err = nvs_get_blob(h, key, &v, &len);
    nvs_close(h);
    return err == ESP_OK && v != 0u;
}

// --- the boot -------------------------------------------------------------------------

// A two-byte command to the SCD41 at its address.
static hal_status_t scd41_command(adp_i2c_t *i2c, uint8_t hi, uint8_t lo)
{
    port_i2c_t *bus = adp_i2c_port(i2c);
    const uint8_t cmd[2] = {hi, lo};
    return bus->write(bus, BOARD_SCD4X_I2C_ADDRESS, cmd, sizeof(cmd), SCD41_COMMAND_TIMEOUT_MS);
}

// --- a series of wakes (program 4) --------------------------------------------------------

// Until the series' next wake. What the sleep before held is held still.
static void sleep_in_series(void)
{
    probe_wakes_sleep(&s_wakes, esp_rtc_get_time_us() + (uint64_t)WAKE_SLEEP_MS * US_PER_MS);
    gpio_deep_sleep_hold_en();
    (void)esp_sleep_enable_timer_wakeup((uint64_t)WAKE_SLEEP_MS * US_PER_MS);
    esp_deep_sleep_start();
}

// What a battery's wake for a look does at the least: the bus, the RTC's time, the
// SCD41's temperature and humidity. No log: there is none yet.
static void look(void)
{
    static adp_i2c_t s_i2c;
    if (adp_i2c_init(&s_i2c, NULL) != HAL_OK) {
        return;
    }
    port_i2c_t *bus = adp_i2c_port(&s_i2c);
    pcf8563_reading_t rtc;
    pcf8563_read(bus, BOARD_RTC_I2C_ADDRESS, &rtc);
    if (scd41_command(&s_i2c, SCD41_LOOK_HI, SCD41_LOOK_LO) != HAL_OK) {
        return;
    }
    wait_ms(SCD41_LOOK_MS + READ_RETRY_MS);  // a tick may be most of 10 ms short
    uint8_t words[SCD41_READ_BYTES];
    if (scd41_command(&s_i2c, SCD41_READ_HI, SCD41_READ_LO) == HAL_OK &&
        bus->read(bus, BOARD_SCD4X_I2C_ADDRESS, words, sizeof(words), SCD41_COMMAND_TIMEOUT_MS) ==
            HAL_OK) {
        probe_wakes_looked(&s_wakes);
    }
    adp_i2c_deinit(&s_i2c);  // the last wake's boot goes on, and starts the bus itself
}

// A wake of a series: back to sleep before anything else runs. Returns after the last
// one, and at every other boot.
static void go_on_with_a_series(void)
{
    if (esp_reset_reason() != ESP_RST_DEEPSLEEP || !probe_wakes_under_way(&s_wakes)) {
        return;
    }
    const uint64_t app_us = (uint64_t)esp_timer_get_time();
    const bool more = probe_wakes_woke(&s_wakes, esp_rtc_get_time_us(), app_us);
    if (s_wakes.step == (uint8_t)PROBE_STEP_WAKES_LOOK) {
        look();
    }
    if (more) {
        sleep_in_series();
    }
}

// What the series this boot comes from has measured.
static void log_series(const port_log_t *log)
{
    if (s_reason != ESP_RST_DEEPSLEEP || !probe_wakes_valid(&s_wakes) || s_wakes.count == 0u ||
        s_wakes.step != (uint8_t)s_boot.sleeping) {
        return;
    }
    const log_field_t fields[] = {
        log_str("step", probe_plan_step(s_boot.sleeping)->name),
        log_u64("wakes", s_wakes.count),
        log_u64("boot_us", s_wakes.boot_sum_us / s_wakes.count),
        log_u64("boot_min_us", s_wakes.boot_min_us),
        log_u64("boot_max_us", s_wakes.boot_max_us),
        log_u64("of_it_app_us", s_wakes.app_sum_us / s_wakes.count),
        log_u64("looks_ok", s_wakes.looks_ok),
    };
    port_log_write(log, LOG_LEVEL_INFO, TAG, "power probe: wakes", fields,
                   sizeof(fields) / sizeof(fields[0]));
}

probe_boot_t power_probe_early(void)
{
    go_on_with_a_series();
    // A deep sleep's holds first: a held pad ignores everything after.
    gpio_deep_sleep_hold_dis();
    board_power_hold(false);
    (void)gpio_hold_dis((gpio_num_t)BOARD_TOUCH_IRQ_GPIO);
    for (size_t i = 0u; i < sizeof(k_panel_data_pins) / sizeof(k_panel_data_pins[0]); ++i) {
        (void)gpio_hold_dis((gpio_num_t)k_panel_data_pins[i]);
    }
    for (size_t i = 0u; i < sizeof(k_panel_control_pins) / sizeof(k_panel_control_pins[0]); ++i) {
        (void)gpio_hold_dis((gpio_num_t)k_panel_control_pins[i]);
    }
    (void)board_markers_init();

    // G1's divider: 0.545 of VBUS with USB, 0 without. Floating without it.
    const gpio_config_t sense = {
        .pin_bit_mask = 1ull << BOARD_USB_SENSE_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    s_usb = gpio_config(&sense) == ESP_OK && gpio_get_level((gpio_num_t)BOARD_USB_SENSE_GPIO) != 0;

    s_reason = esp_reset_reason();
    const probe_reset_t reset = reset_kind(s_reason);
    if (reset == PROBE_RESET_DEEP_SLEEP) {
        // The wake, as early as the application can mark it: the trace's
        // current rose at the timer, the ROM and the bootloader between.
        board_marker_pulses(BOARD_MARKER_STEP, 1u);
    }
    s_button = board_button_init() == ESP_OK && board_button_pressed();
    s_done = run_done();  // initialises NVS
    probe_record_t stored;
    const bool have_stored = stored_run_get(&stored);
    s_boot = probe_plan_boot(PROBE_PROGRAM, reset, &s_record, have_stored ? &stored : NULL, s_done,
                             s_button, s_usb);
    const bool fresh = reset == PROBE_RESET_POWER_ON && s_boot.mode != PROBE_MODE_NORMAL &&
                       s_boot.step == probe_plan_first(PROBE_PROGRAM) && s_boot.faults == 0u &&
                       !s_boot.resumed;
    if (fresh || (s_boot.mode == PROBE_MODE_NORMAL && have_stored)) {
        // A new run, or the end of one: nothing an earlier run counted is
        // carried into it.
        (void)nvs_put(NVS_KEY_RISES, NULL, 0u);
    }
    if (s_boot.mode == PROBE_MODE_NORMAL) {
        // No run, or the end of one: a USB boot, too many faults.
        memset(&s_record, 0, sizeof(s_record));
        if (have_stored) {
            (void)nvs_put(NVS_KEY_RUN, NULL, 0u);
        }
    } else if (s_boot.mode == PROBE_MODE_BASELINE) {
        // The run's own record from its first boot: a fault in step 0 then
        // goes on to step 1, never to a step an earlier run left behind.
        set_record(probe_record_make(PROBE_STEP_BASELINE, PROBE_STEP_COUNT, 0u));
    } else {
        // Left at once, before EPDiy's init raises the rail: a reset there
        // finds this boot's decision, its counts included.
        set_record(probe_record_of_boot(&s_boot));
    }
    return s_boot;
}

void power_probe_log_boot(const port_log_t *log)
{
    const log_field_t fields[] = {
        log_u64("program", (uint64_t)PROBE_PROGRAM),
        log_str("mode", mode_name(s_boot.mode)),
        log_str("step", probe_plan_step(s_boot.step)->name),
        log_str("woke_from", (s_boot.sleeping < PROBE_STEP_COUNT)
                                 ? probe_plan_step(s_boot.sleeping)->name
                                 : "-"),
        log_i64("reset", (int64_t)s_reason),
        log_u64("faults", s_boot.faults),
        log_bool("resumed", s_boot.resumed),
        log_u64("retries", s_boot.retries),
        log_bool("done", s_done),
        log_bool("button", s_button),
        log_bool("usb", s_usb),
    };
    port_log_write(log, LOG_LEVEL_INFO, TAG, "power probe: boot", fields,
                   sizeof(fields) / sizeof(fields[0]));
    log_series(log);
}

// --- step 0: the usual firmware -------------------------------------------------------

static void switch_task(void *arg)
{
    const port_log_t *log = (const port_log_t *)arg;
    wait_ms((uint32_t)PROBE_BASELINE_S * MS_PER_S);
    board_marker(BOARD_MARKER_WINDOW, BOARD_MARKER_BY_PROBE, false);
    const log_field_t fields[] = {log_str("step", probe_plan_step(PROBE_STEP_BASELINE)->name)};
    port_log_write(log, LOG_LEVEL_INFO, TAG, "window done: restarting into the program", fields,
                   1u);
    // The log onto the card before the restart loses the ring.
    static card_writer_status_t s_status;
    (void)card_writer_request(CARD_WRITER_EJECT, &s_status, EJECT_TIMEOUT_MS);
    set_record(probe_record_make(probe_plan_next(PROBE_PROGRAM, PROBE_STEP_BASELINE),
                                 PROBE_STEP_COUNT, s_boot.faults));
    esp_restart();
}

void power_probe_baseline(const port_log_t *log)
{
    board_marker_pulses(BOARD_MARKER_STEP, probe_plan_pulses(PROBE_PROGRAM, PROBE_STEP_BASELINE));
    board_marker(BOARD_MARKER_WINDOW, BOARD_MARKER_BY_PROBE, true);
    const log_field_t fields[] = {
        log_str("step", probe_plan_step(PROBE_STEP_BASELINE)->name),
        log_u64("seconds", (uint64_t)PROBE_BASELINE_S),
    };
    port_log_write(log, LOG_LEVEL_INFO, TAG, "window", fields, sizeof(fields) / sizeof(fields[0]));
    if (xTaskCreate(switch_task, "probe_switch", SWITCH_TASK_STACK_BYTES, (void *)log,
                    SWITCH_TASK_PRIORITY, NULL) != pdPASS) {
        port_log_write(log, LOG_LEVEL_ERROR, TAG,
                       "no task for the switch: the program never starts", NULL, 0u);
    }
}

// --- the card --------------------------------------------------------------------------

static void card_open(probe_t *p)
{
    (void)adp_sd_init(&p->sd, p->d.log);
    p->log_file = heap_caps_calloc(1u, sizeof(log_file_t), MALLOC_CAP_SPIRAM);
    if (p->log_file != NULL) {
        log_file_init(p->log_file, adp_sd_port(&p->sd), p->d.zone);
        p->card_ready = true;
    }
}

// The log's ring onto the card: mounted, drained into the day's file -- each
// line at the wall time it was logged, worked back from now -- closed,
// unmounted. card_writer.c's drain, without its task.
static hal_status_t card_sync(probe_t *p)
{
    if (!p->card_ready) {
        return HAL_ERR_NOT_READY;
    }
    const hal_status_t mounted = adp_sd_mount(&p->sd, true);
    if (mounted != HAL_OK) {
        return mounted;
    }
    log_ring_t *ring = log_tee_ring();
    const uint64_t now = now_ms(p);
    const uint64_t wall = p->d.clock->wall_ms(p->d.clock);
    if (ring != NULL) {
        for (;;) {
            const log_ring_slot_t *slot = log_ring_peek(ring, now);
            if (slot == NULL) {
                break;
            }
            const uint64_t age = (now > slot->mono_ms) ? now - slot->mono_ms : 0u;
            const uint64_t line_wall = (wall > age) ? wall - age : 0u;
            log_file_write(p->log_file, now, line_wall, slot->text, slot->len);
            log_ring_release(ring);
        }
    }
    log_file_note_lost(p->log_file, now, wall, log_tee_take_dropped(),
                       "the log's buffer in RAM was full");
    log_file_note_lost(p->log_file, now, wall, log_tee_take_held(),
                       "held off PSRAM while the panel's rail came up");
    log_file_close(p->log_file, now);
    adp_sd_unmount(&p->sd, ADP_SD_EJECTED);
    return HAL_OK;
}

// --- the rail, the bus, the sensors, the touch controller ------------------------------

// The bus's two pins let go: no driver, no pull. The board's own pull-ups
// (N6/N7, to VDD3V3) stay; nothing of the S3's pulls into sensors without
// power.
static void release_bus_pins(void)
{
    const gpio_config_t released = {
        .pin_bit_mask = (1ull << BOARD_I2C_SDA_GPIO) | (1ull << BOARD_I2C_SCL_GPIO),
        .mode = GPIO_MODE_DISABLE,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    (void)gpio_config(&released);
}

// Nothing drives the bus while the rail is down (board_log.md, "A reboot
// loop when the switched 3V3 comes up"), and nothing touches PSRAM while it
// comes up (log_tee_hold()).
static void rail(probe_t *p, bool on)
{
    if (on == p->rail_on) {
        return;
    }
    if (!on) {
        if (p->bus_up) {
            adp_i2c_deinit(p->d.i2c);
            release_bus_pins();
            p->bus_up = false;
        }
        board_power_switched_3v3(false);
        p->rail_on = false;
        return;
    }
    log_tee_hold(true);
    board_power_switched_3v3(true);
    wait_ms(BOARD_SWITCHED_3V3_SETTLE_MS);
    if (!p->bus_up) {
        (void)adp_i2c_init(p->d.i2c, p->d.log);
        p->bus_up = true;
    }
    log_tee_hold(false);
    p->rail_on = true;
}

// The bus up with the rail down: only for sensors moved to VDD3V3, which
// sensors_powered() says.
static void bus_on(probe_t *p)
{
    if (!p->bus_up) {
        (void)adp_i2c_init(p->d.i2c, p->d.log);
        p->bus_up = true;
    }
}

// With the rail down a second and the bus let go, the two lines as the pins
// read them, nothing driving them: sensors on the switched rail, unpowered,
// clamp both low (board_log.md, "A reboot loop when the switched 3V3 comes
// up"); on VDD3V3 the board's pull-ups hold them high.
static bool sensors_powered(probe_t *p)
{
    rail(p, false);
    wait_ms(SENSE_SETTLE_MS);
    const gpio_config_t in = {
        .pin_bit_mask = (1ull << BOARD_I2C_SDA_GPIO) | (1ull << BOARD_I2C_SCL_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    (void)gpio_config(&in);
    const bool sda = gpio_get_level((gpio_num_t)BOARD_I2C_SDA_GPIO) != 0;
    const bool scl = gpio_get_level((gpio_num_t)BOARD_I2C_SCL_GPIO) != 0;
    release_bus_pins();
    const log_field_t fields[] = {log_bool("sda_high", sda), log_bool("scl_high", scl),
                                  log_bool("on_vdd3v3", sda && scl)};
    log_line(p, LOG_LEVEL_INFO, "sensors' supply, by the bus with the rail down", fields, 3u);
    return sda && scl;
}

// The SCD41 asleep (idle first: sensors_idle()). Recorded in NVS before the
// command, so that whatever boot comes next wakes it: on VDD3V3 nothing else
// would, short of taking every supply away.
static void scd41_power_down(probe_t *p)
{
    const uint8_t on = 1u;
    (void)nvs_put(NVS_KEY_SCD41_DOWN, &on, sizeof(on));
    const hal_status_t st = scd41_command(p->d.i2c, SCD41_POWER_DOWN_HI, SCD41_POWER_DOWN_LO);
    wait_ms(SCD41_POWER_DOWN_MS);
    const log_field_t fields[] = {log_i64("status", (int64_t)st)};
    log_line(p, LOG_LEVEL_INFO, "scd41 powered down", fields, 1u);
}

void power_probe_after_bus(adp_i2c_t *i2c, const port_log_t *log)
{
    if (!flag_get(NVS_KEY_SCD41_DOWN)) {
        return;
    }
    // Not acknowledged: the status says nothing; the driver's init finds it.
    (void)scd41_command(i2c, SCD41_WAKE_UP_HI, SCD41_WAKE_UP_LO);
    vTaskDelay(pdMS_TO_TICKS(SCD41_WAKE_UP_MS));
    const esp_err_t err = nvs_put(NVS_KEY_SCD41_DOWN, NULL, 0u);
    const log_field_t fields[] = {log_i64("nvs", (int64_t)err)};
    port_log_write(log, LOG_LEVEL_INFO, TAG, "scd41 woken: the probe had powered it down", fields,
                   1u);
}

// Both sensors idle: the SCD41's periodic measurement stopped, the BME68x
// soft-reset into sleep. Needs the rail.
static void sensors_idle(probe_t *p)
{
    (void)p->scd4x.port.init(&p->scd4x.port);
    (void)p->bme68x.port.init(&p->bme68x.port);
}

static void touch_awake(probe_t *p, bool awake)
{
    if (awake && p->touch_asleep) {
        p->touch_asleep = adp_input_wake(p->d.touch) != HAL_OK;
    } else if (!awake && !p->touch_asleep) {
        p->touch_asleep = adp_input_sleep(p->d.touch) == HAL_OK;
    }
}

static void clkout(probe_t *p, bool on)
{
    const hal_status_t st = pcf8563_clkout(adp_i2c_port(p->d.i2c), BOARD_RTC_I2C_ADDRESS, on);
    const log_field_t fields[] = {log_bool("on", on), log_i64("status", (int64_t)st)};
    log_line(p, LOG_LEVEL_INFO, "rtc clkout", fields, 2u);
}

// --- power management and the radio ------------------------------------------------------

static void auto_light_sleep(probe_t *p, bool on)
{
#if CONFIG_PM_ENABLE
    const esp_pm_config_t cfg = {
        .max_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
        .min_freq_mhz = on ? MIN_FREQ_MHZ : CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
        .light_sleep_enable = on,
    };
    const esp_err_t err = esp_pm_configure(&cfg);
#else
    const esp_err_t err = ESP_ERR_NOT_SUPPORTED;
#endif
    // The register's lines kept still through every light sleep: no edge on
    // its clock may move PWR_EN or the panel's lines.
    board_power_hold(on);
    const log_field_t fields[] = {log_bool("on", on), log_i64("esp_err", (int64_t)err)};
    log_line(p, LOG_LEVEL_INFO, "automatic light sleep", fields, 2u);
}

static void report_step(probe_t *p)
{
    if (p->d.reporter != NULL) {
        reporter_note_t note;
        (void)reporter_step(p->d.reporter, &p->reading, now_ms(p), &note);
    }
}

// The link, without the reporter: a session starts only where a step steps
// the reporter (session_with_state()).
static bool radio_up(probe_t *p)
{
    if (p->d.net == NULL) {
        return false;
    }
    (void)p->d.net->up(p->d.net);
    const uint64_t until = now_ms(p) + JOIN_TIMEOUT_MS;
    while (now_ms(p) < until) {
        if (p->d.net->state(p->d.net) == NET_UP) {
            return true;
        }
        wait_ms(POLL_MS);
    }
    return false;
}

// The radio stopped. `session`: a session may be up, which the reporter is
// stepped to let go; otherwise it is not stepped, lest it start one while the
// link is still up.
static void radio_off(probe_t *p, bool session)
{
    if (p->d.net == NULL) {
        return;
    }
    (void)p->d.net->down(p->d.net);
    const uint64_t until = now_ms(p) + STOP_TIMEOUT_MS;
    while (now_ms(p) < until) {
        if (session) {
            report_step(p);
        }
        adp_net_status_t st;
        adp_net_status(p->d.net_adapter, &st);
        if (st.phase == ADP_NET_PHASE_IDLE || st.phase == ADP_NET_PHASE_FAILED) {
            return;
        }
        wait_ms(POLL_MS);
    }
}

// A session, and a state message sent in it -- more than `messages_before`.
static bool session_with_state(probe_t *p, uint32_t messages_before)
{
    if (p->d.reporter == NULL) {
        return false;
    }
    const uint64_t until = now_ms(p) + SESSION_TIMEOUT_MS;
    while (now_ms(p) < until) {
        report_step(p);
        reporter_status_t st;
        reporter_status(p->d.reporter, &st);
        if (st.state == REPORTER_ONLINE && st.state_messages > messages_before) {
            return true;
        }
        wait_ms(POLL_MS);
    }
    return false;
}

static uint32_t state_messages(const probe_t *p)
{
    if (p->d.reporter == NULL) {
        return 0u;
    }
    reporter_status_t st;
    reporter_status(p->d.reporter, &st);
    return st.state_messages;
}

// --- the panel -----------------------------------------------------------------------

static framebuffer_t *fb_of(const probe_t *p)
{
    return p->d.display->get_framebuffer(p->d.display);
}

static void draw_number(framebuffer_t *fb, int32_t x, int32_t y, const font_t *font, uint64_t n)
{
    char text[24];
    size_t len = 0u;
    char rev[24];
    do {
        rev[len++] = (char)('0' + (char)(n % 10u));
        n /= 10u;
    } while (n > 0u && len < sizeof(rev));
    for (size_t i = 0u; i < len; ++i) {
        text[i] = rev[len - 1u - i];
    }
    text[len] = '\0';
    (void)gfx_draw_text(fb, x, y, font, text, VM_INK_PRIMARY);
}

// The number the panel shows: the survey's step numbers, which its plan and
// the first run's notes use; the floors' from 1.
static unsigned step_number(probe_step_t step)
{
    const unsigned place = probe_plan_pulses(PROBE_PROGRAM, step) - 1u;
    return (PROBE_PROGRAM == PROBE_PROGRAM_SURVEY) ? place : place + 1u;
}

// The step's number and title, and a note, as a full refresh -- the rail up
// first, since EPDiy would raise it in its own drive otherwise.
static void show(probe_t *p, probe_step_t step, const char *note)
{
    rail(p, true);
    framebuffer_t *fb = fb_of(p);
    if (fb == NULL) {
        return;
    }
    framebuffer_clear(fb, VM_INK_BACKGROUND);
    (void)gfx_draw_text(fb, TEXT_X, TITLE_Y, &font_dejavu_sans_40, "Power probe", VM_INK_PRIMARY);
    const int32_t x =
        gfx_draw_text(fb, TEXT_X, STEP_Y, &font_dejavu_sans_32, "Step ", VM_INK_SECONDARY);
    draw_number(fb, x, STEP_Y, &font_dejavu_sans_32, (uint64_t)step_number(step));
    (void)gfx_draw_text(fb, TEXT_X, NAME_Y, &font_dejavu_sans_48, probe_plan_step(step)->title,
                        VM_INK_PRIMARY);
    if (note != NULL) {
        (void)gfx_draw_text(fb, TEXT_X, NOTE_Y, &font_dejavu_sans_32, note, VM_INK_PRIMARY);
    }
    (void)gfx_draw_text(fb, TEXT_X, FOOT_Y, &font_dejavu_sans_32, "USB out: the PPK2 is the supply",
                        VM_INK_SECONDARY);
    (void)p->d.display->flush(p->d.display, NULL, REFRESH_FULL);
}

// --- windows ---------------------------------------------------------------------------

// A window opened: the step's pulses on D1 and D0 raised -- or, `mark`
// false, neither. While the rail is down the markers read wrong (the survey's
// steps 6, 10, 12-14: D0 low, D1 high) and may themselves feed the rail's
// domain; such a window is found by its log line's uptime_us instead.
static void window_begin(const probe_t *p, probe_step_t step, const char *what, uint32_t rep,
                         bool mark)
{
    if (mark) {
        board_marker_pulses(BOARD_MARKER_STEP, probe_plan_pulses(PROBE_PROGRAM, step));
        wait_ms(PULSE_GAP_MS);
    }
    const log_field_t fields[] = {
        log_str("step", probe_plan_step(step)->name),
        log_str("what", what),
        log_u64("rep", rep),
        log_u64("uptime_us", (uint64_t)esp_timer_get_time()),
        log_bool("marked", mark),
    };
    log_line(p, LOG_LEVEL_INFO, "window", fields, sizeof(fields) / sizeof(fields[0]));
    if (mark) {
        board_marker(BOARD_MARKER_WINDOW, BOARD_MARKER_BY_PROBE, true);
    }
}

static void window_open(const probe_t *p, probe_step_t step, const char *what, uint32_t rep)
{
    window_begin(p, step, what, rep, true);
}

static void window_close(const probe_t *p, probe_step_t step, const char *what, int64_t opened_us,
                         hal_status_t status)
{
    board_marker(BOARD_MARKER_WINDOW, BOARD_MARKER_BY_PROBE, false);
    const log_field_t fields[] = {
        log_str("step", probe_plan_step(step)->name),
        log_str("what", what),
        log_u64("took_us", (uint64_t)(esp_timer_get_time() - opened_us)),
        log_i64("status", (int64_t)status),
    };
    log_line(p, LOG_LEVEL_INFO, "window done", fields, sizeof(fields) / sizeof(fields[0]));
}

// A state held for `ms`, nothing done in it.
static void hold_for(probe_t *p, probe_step_t step, const char *what, uint32_t ms, bool mark)
{
    window_begin(p, step, what, 0u, mark);
    const int64_t t0 = esp_timer_get_time();
    wait_ms(ms);
    window_close(p, step, what, t0, HAL_OK);
}

// A state held for state_ms(), nothing done in it.
static void hold_state(probe_t *p, probe_step_t step, const char *what)
{
    hold_for(p, step, what, state_ms(), true);
}

// The panel's lines from the S3 as GPIOs driven low, taken from EPDiy, and
// held through a sleep if `hold`. Only EPDiy's init gives them back: a step
// that lets them go ends in a restart or a deep sleep.
static void pins_low(const int *pins, size_t n, bool hold)
{
    for (size_t i = 0u; i < n; ++i) {
        const gpio_num_t pin = (gpio_num_t)pins[i];
        const gpio_config_t cfg = {
            .pin_bit_mask = 1ull << pins[i],
            .mode = GPIO_MODE_OUTPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        (void)gpio_set_level(pin, 0);
        (void)gpio_config(&cfg);
        (void)gpio_set_level(pin, 0);
        if (hold) {
            (void)gpio_hold_en(pin);
        }
    }
}

static void panel_pins_low(const probe_t *p, bool data, bool control, bool hold)
{
    if (data) {
        pins_low(k_panel_data_pins, sizeof(k_panel_data_pins) / sizeof(k_panel_data_pins[0]), hold);
    }
    if (control) {
        pins_low(k_panel_control_pins,
                 sizeof(k_panel_control_pins) / sizeof(k_panel_control_pins[0]), hold);
    }
    const log_field_t fields[] = {log_bool("data", data), log_bool("control", control),
                                  log_bool("hold", hold)};
    log_line(p, LOG_LEVEL_INFO, "panel pins low", fields, 3u);
}

// The panel's gate clock, start pulse and pixel clock driven high, the rail
// down: the back-feed the floors found, used to pre-charge the rail's domain
// through the panel's input diodes before PWR_EN joins it to VDD3V3. Outside
// the panel's own ratings -- inputs above its supply -- for at most the
// pre-charge's time; the survey left them so for minutes.
static void panel_control_high(void)
{
    for (size_t i = 0u; i < sizeof(k_panel_control_pins) / sizeof(k_panel_control_pins[0]); ++i) {
        (void)gpio_set_level((gpio_num_t)k_panel_control_pins[i], 1);
    }
}

// The step over: the next one runs after a software reset, which gives the
// panel's lines back to EPDiy's init.
static void restart_into(probe_t *p, probe_step_t step)
{
    set_record(
        probe_record_make(probe_plan_next(PROBE_PROGRAM, step), PROBE_STEP_COUNT, s_boot.faults));
    const log_field_t fields[] = {log_str("step", probe_plan_step(step)->name)};
    log_line(p, LOG_LEVEL_INFO, "restarting: the panel's pins back to EPDiy", fields, 1u);
    (void)card_sync(p);
    esp_restart();
}

static void skipped(const probe_t *p, probe_step_t step, const char *why)
{
    const log_field_t fields[] = {
        log_str("step", probe_plan_step(step)->name),
        log_str("why", why),
    };
    log_line(p, LOG_LEVEL_WARN, "step skipped", fields, 2u);
}

// --- the steps -------------------------------------------------------------------------

static void step_awake(probe_t *p, probe_step_t step)
{
    show(p, step, "60 s, nothing running");
    sensors_idle(p);
    touch_awake(p, true);
    wait_ms(SETTLE_MS);
    hold_state(p, step, "idle");
}

static void step_sensors(probe_t *p, probe_step_t step)
{
    show(p, step, "as the usual firmware measures");
    wait_ms(SETTLE_MS);
    window_open(p, step, "measuring", 0u);
    const int64_t t0 = esp_timer_get_time();
    const uint64_t until = now_ms(p) + state_ms();
    while (now_ms(p) < until) {
        const uint64_t due = sensor_manager_poll(p->d.sensors, &p->reading.air);
        const uint64_t now = now_ms(p);
        const uint64_t wake = (due < until) ? due : until;
        wait_ms((wake > now) ? (uint32_t)(wake - now) : 1u);
    }
    window_close(p, step, "measuring", t0, HAL_OK);
    sensors_idle(p);  // the SCD41's periodic measurement stopped again
}

static void step_auto_light_sleep(probe_t *p, probe_step_t step)
{
    show(p, step, "idle, the chip sleeping between ticks");
    sensors_idle(p);
    wait_ms(SETTLE_MS);
    auto_light_sleep(p, true);
    hold_state(p, step, "auto_light_sleep");
    auto_light_sleep(p, false);
}

static void step_wifi_idle(probe_t *p, probe_step_t step)
{
    show(p, step, "joining, then idle");
    if (!radio_up(p)) {
        skipped(p, step, (p->d.net == NULL) ? "no network in this image" : "no link");
        radio_off(p, false);
        return;
    }
    wait_ms(SETTLE_MS);
    hold_state(p, step, "modem_sleep");

    const esp_err_t ps = esp_wifi_set_ps(WIFI_PS_MAX_MODEM);
    const log_field_t fields[] = {log_i64("esp_err", (int64_t)ps)};
    log_line(p, LOG_LEVEL_INFO, "wifi: max modem sleep", fields, 1u);
    auto_light_sleep(p, true);
    hold_state(p, step, "max_modem_light_sleep");
    auto_light_sleep(p, false);
    (void)esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
}

static void step_mqtt_idle(probe_t *p, probe_step_t step)
{
    show(p, step, "a session, a state a minute");
    if (p->d.reporter == NULL || !radio_up(p)) {
        skipped(p, step, (p->d.reporter == NULL) ? "no broker in this image" : "no link");
        radio_off(p, false);
        return;
    }
    if (!session_with_state(p, state_messages(p))) {
        skipped(p, step, "no session");
        radio_off(p, false);
        return;
    }
    wait_ms(SETTLE_MS);
    window_open(p, step, "session", 0u);
    const int64_t t0 = esp_timer_get_time();
    const uint64_t until = now_ms(p) + state_ms();
    while (now_ms(p) < until) {
        report_step(p);
        wait_ms(POLL_MS * 5u);
    }
    window_close(p, step, "session", t0, HAL_OK);
    radio_off(p, true);
}

static void step_rail_off(probe_t *p, probe_step_t step)
{
    show(p, step, "sensors and the panel's supply off");
    radio_off(p, false);
    sensors_idle(p);
    wait_ms(SETTLE_MS);
    rail(p, false);
    hold_state(p, step, "rail_off");
}

static void action_window(probe_t *p, probe_step_t step, const char *what, uint32_t rep,
                          hal_status_t (*act)(probe_t *))
{
    window_open(p, step, what, rep);
    const int64_t t0 = esp_timer_get_time();
    const hal_status_t st = act(p);
    window_close(p, step, what, t0, st);
    wait_ms(ACTION_GAP_MS);
}

static hal_status_t act_full_refresh(probe_t *p)
{
    framebuffer_t *fb = fb_of(p);
    if (fb == NULL) {
        return HAL_ERR_NOT_READY;
    }
    // Black and white in turn: every pixel changes, as a change of screen.
    framebuffer_clear(fb, ((p->frame++ & 1u) == 0u) ? VM_INK_PRIMARY : VM_INK_BACKGROUND);
    return p->d.display->flush(p->d.display, NULL, REFRESH_FULL);
}

static hal_status_t act_partial_refresh(probe_t *p)
{
    framebuffer_t *fb = fb_of(p);
    if (fb == NULL) {
        return HAL_ERR_NOT_READY;
    }
    // A number in a box, as a reading's redraw.
    gfx_fill_rect(fb, COUNTER_X, COUNTER_Y - COUNTER_H + 20, COUNTER_W, COUNTER_H,
                  VM_INK_BACKGROUND);
    draw_number(fb, COUNTER_X, COUNTER_Y, &font_dejavu_sans_72, (uint64_t)(++p->frame) * 137u);
    const rect_t area = {(uint16_t)COUNTER_X, (uint16_t)(COUNTER_Y - COUNTER_H + 20),
                         (uint16_t)COUNTER_W, (uint16_t)COUNTER_H};
    return p->d.display->flush(p->d.display, &area, REFRESH_PARTIAL);
}

// A started measurement read: waited for, then asked again every
// READ_RETRY_MS until it is ready or READ_GIVE_UP_MS past the time the source
// gave. The survey read once, about 10 ms early -- the tick's rounding of the
// wait -- and took "not ready" for its answer.
static hal_status_t collect(probe_t *p, sensor_source_t *src)
{
    wait_ms(src->ready_in_ms(src));
    const uint64_t give_up = now_ms(p) + READ_GIVE_UP_MS;
    for (;;) {
        sensor_sample_t sample;
        const hal_status_t st = src->read(src, &sample);
        if (st != HAL_ERR_NOT_READY || now_ms(p) >= give_up) {
            return st;
        }
        wait_ms(READ_RETRY_MS);
    }
}

// One measurement from a source: started, waited for, read.
static hal_status_t measure(probe_t *p, sensor_source_t *src)
{
    const hal_status_t st = src->start(src);
    if (st != HAL_OK) {
        return st;
    }
    return collect(p, src);
}

static hal_status_t act_scd4x(probe_t *p)
{
    return measure(p, &p->scd4x.port);
}

static hal_status_t act_bme68x(probe_t *p)
{
    return measure(p, &p->bme68x.port);
}

static hal_status_t act_card(probe_t *p)
{
    return card_sync(p);
}

static void step_actions(probe_t *p, probe_step_t step)
{
    show(p, step, "refreshes, measurements, a card write");
    sensors_idle(p);
    wait_ms(SETTLE_MS);
    for (uint32_t i = 1u; i <= (uint32_t)PROBE_REPEATS; ++i) {
        action_window(p, step, "full_refresh", i, act_full_refresh);
    }
    // The partials over a white panel, as the home screen's.
    framebuffer_t *fb = fb_of(p);
    if (fb != NULL) {
        framebuffer_clear(fb, VM_INK_BACKGROUND);
        (void)p->d.display->flush(p->d.display, NULL, REFRESH_FULL);
        wait_ms(ACTION_GAP_MS);
    }
    for (uint32_t i = 1u; i <= (uint32_t)PROBE_REPEATS; ++i) {
        action_window(p, step, "partial_refresh", i, act_partial_refresh);
    }
    for (uint32_t i = 1u; i <= (uint32_t)PROBE_REPEATS; ++i) {
        action_window(p, step, "scd4x_single_shot", i, act_scd4x);
    }
    for (uint32_t i = 1u; i <= (uint32_t)PROBE_REPEATS; ++i) {
        action_window(p, step, "bme68x_forced", i, act_bme68x);
    }
    for (uint32_t i = 1u; i <= (uint32_t)PROBE_REPEATS; ++i) {
        action_window(p, step, "card_write", i, act_card);
    }
}

static void step_report(probe_t *p, probe_step_t step)
{
    show(p, step, "radio on, a session, radio off");
    if (p->d.net == NULL || p->d.reporter == NULL) {
        skipped(p, step, "no network or no broker in this image");
        return;
    }
    radio_off(p, false);
    wait_ms(SETTLE_MS);
    for (uint32_t i = 1u; i <= (uint32_t)PROBE_REPEATS; ++i) {
        window_open(p, step, "report", i);
        const int64_t t0 = esp_timer_get_time();
        const uint32_t before = state_messages(p);
        const bool ok = radio_up(p) && session_with_state(p, before);
        radio_off(p, true);
        window_close(p, step, "report", t0, ok ? HAL_OK : HAL_ERR_TIMEOUT);
        wait_ms(ACTION_GAP_MS);
    }
}

static void step_rail_cycles(probe_t *p, probe_step_t step)
{
    show(p, step, "ten rises of the switched rail");
    sensors_idle(p);
    wait_ms(SETTLE_MS);
    for (uint32_t i = 1u; i <= RAIL_CYCLES; ++i) {
        rail(p, false);
        wait_ms(RAIL_OFF_MS);
        window_open(p, step, "rail_rise", i);
        const int64_t t0 = esp_timer_get_time();
        rail(p, true);
        wait_ms(RAIL_ON_WINDOW_MS);
        window_close(p, step, "rail_rise", t0, HAL_OK);
    }
}

static void light_sleep_window(probe_t *p, probe_step_t step, const char *what, bool mark)
{
    window_begin(p, step, what, 0u, mark);
    const int64_t t0 = esp_timer_get_time();
    board_power_hold(true);
    board_markers_hold(true);
    if (p->touch_asleep) {
        (void)gpio_hold_en((gpio_num_t)BOARD_TOUCH_IRQ_GPIO);  // INT kept low: asleep
    }
    (void)esp_sleep_enable_timer_wakeup((uint64_t)PROBE_STATE_S * US_PER_S);
    const esp_err_t err = esp_light_sleep_start();
    (void)gpio_hold_dis((gpio_num_t)BOARD_TOUCH_IRQ_GPIO);
    board_markers_hold(false);
    board_power_hold(false);
    window_close(p, step, what, t0, (err == ESP_OK) ? HAL_OK : HAL_ERR_IO);
}

static void step_light_sleep(probe_t *p, probe_step_t step)
{
    show(p, step, "rail on, then off; touch asleep");
    radio_off(p, false);
    sensors_idle(p);
    touch_awake(p, false);
    wait_ms(SETTLE_MS);
    light_sleep_window(p, step, "rail_on", true);
    rail(p, false);
    light_sleep_window(p, step, "rail_off", true);
    rail(p, true);
    touch_awake(p, true);
}

typedef struct {
    bool rail_on;
    bool touch_awake;
    bool clkout_on;
    bool pins_low;    // the panel's lines driven low and held: the floors'
    bool quiet;       // D0 not raised through the sleep: the floors'
    bool scd41_down;  // the SCD41 powered down by command: the rises'
    bool series;      // PROBE_WAKES sleeps of WAKE_SLEEP_MS instead of one: the wakes'
} deep_t;

// Never returns: the wake is the next boot, which carries on from the step
// after this one.
static void deep_sleep(probe_t *p, probe_step_t step, const deep_t *how)
{
    radio_off(p, false);
    rail(p, true);
    sensors_idle(p);
    if (how->scd41_down) {
        scd41_power_down(p);
    }
    clkout(p, how->clkout_on);
    touch_awake(p, how->touch_awake);
    const log_field_t fields[] = {
        log_str("step", probe_plan_step(step)->name),
        log_bool("rail_on", how->rail_on),
        log_bool("touch_awake", how->touch_awake),
        log_bool("clkout_on", how->clkout_on),
        log_bool("pins_low", how->pins_low),
        log_bool("quiet", how->quiet),
        log_bool("scd41_down", how->scd41_down),
        log_u64("uptime_us", (uint64_t)esp_timer_get_time()),
        log_u64("seconds", (uint64_t)PROBE_STATE_S),
    };
    log_line(p, LOG_LEVEL_INFO, "deep sleep", fields, sizeof(fields) / sizeof(fields[0]));
    (void)card_sync(p);  // the ring is lost with the sleep
    wait_ms(SETTLE_MS);
    rail(p, how->rail_on);
    if (how->pins_low) {
        panel_pins_low(p, true, true, true);
    }
    set_record(probe_record_make(probe_plan_next(PROBE_PROGRAM, step), step, s_boot.faults));

    board_marker_pulses(BOARD_MARKER_STEP, probe_plan_pulses(PROBE_PROGRAM, step));
    wait_ms(PULSE_GAP_MS);
    if (!how->quiet) {
        board_marker(BOARD_MARKER_WINDOW, BOARD_MARKER_BY_PROBE, true);
    }
    board_power_hold(true);
    board_markers_hold(true);
    if (p->touch_asleep) {
        (void)gpio_hold_en((gpio_num_t)BOARD_TOUCH_IRQ_GPIO);  // INT kept low: asleep
    }
    if (how->series) {
        probe_wakes_init(&s_wakes, step);
        sleep_in_series();
    }
    gpio_deep_sleep_hold_en();
    (void)esp_sleep_enable_timer_wakeup((uint64_t)PROBE_STATE_S * US_PER_S);
    esp_deep_sleep_start();
}

// --- the floors' steps (program 2) ---------------------------------------------------

// Step 1: who feeds the switched rail's domain while the rail is down -- the
// survey's 37 mA. Four windows, each letting one more thing go: as the
// survey left it (D0 raised, the panel's lines as EPDiy leaves them); the
// data bus driven low; the gate clock, start pulse and pixel clock low too;
// and the markers left low, the window unmarked. Only EPDiy's init gives the
// panel's lines back: a restart ends the step.
static void step_pins_rail_off(probe_t *p, probe_step_t step)
{
    show(p, step, "rail off; the panel's pins low; then the markers");
    radio_off(p, false);
    sensors_idle(p);
    touch_awake(p, true);  // as the survey's step 6
    wait_ms(SETTLE_MS);
    rail(p, false);
    hold_for(p, step, "as_left", PINS_WINDOW_MS, true);
    panel_pins_low(p, true, false, false);
    hold_for(p, step, "data_low", PINS_WINDOW_MS, true);
    panel_pins_low(p, false, true, false);
    hold_for(p, step, "all_low", PINS_WINDOW_MS, true);
    hold_for(p, step, "markers_low", PINS_WINDOW_MS, false);
    restart_into(p, step);
}

// Step 2: the SCD41's periodic measurement, which the survey's step 2 lost to
// the probe's own source holding the sensor. Idle first, then the sensor
// measuring every 5 s alone: BSEC not run, the touch controller asleep.
static void step_scd41_periodic(probe_t *p, probe_step_t step)
{
    show(p, step, "idle, then the SCD41 alone, every 5 s");
    radio_off(p, false);
    sensors_idle(p);
    touch_awake(p, false);
    wait_ms(SETTLE_MS);
    hold_for(p, step, "idle", PINS_WINDOW_MS, true);

    sensor_source_t *single = &p->scd4x.port;
    sensor_source_t *periodic = &p->scd4x_periodic.port;
    single->deinit(single);  // gives the sensor up for the periodic source
    hal_status_t st = periodic->init(periodic);
    if (st == HAL_OK) {
        st = periodic->start(periodic);
    }
    window_open(p, step, "periodic", 0u);
    const int64_t t0 = esp_timer_get_time();
    uint32_t reads = 0u;
    const uint64_t until = now_ms(p) + state_ms();
    while (st == HAL_OK && now_ms(p) < until) {
        if (periodic->ready_in_ms(periodic) == 0u) {
            sensor_sample_t sample;
            if (periodic->read(periodic, &sample) == HAL_OK) {
                ++reads;
            }
        }
        wait_ms(POLL_MS);
    }
    window_close(p, step, "periodic", t0, st);
    const log_field_t fields[] = {log_u64("reads", reads)};
    log_line(p, LOG_LEVEL_INFO, "scd41 periodic", fields, 1u);
    size_t kept = 0u;
    (void)periodic->suspend(periodic, NULL, &kept);  // stops the periodic measurement
    periodic->deinit(periodic);
    (void)single->init(single);  // the probe's own again, the sensor idle
}

// Step 3: a battery wake's measurement with the sensors on the switched rail,
// as they are: the rail raised and the bus up, both sensors initialised from
// power-on, an SCD41 single shot and a BME68x forced measurement started and
// read, the rail down -- automatic light sleep throughout. Three times, the
// rail down between; each window holds the whole of one.
static void step_measure_wake(probe_t *p, probe_step_t step)
{
    show(p, step, "rail up, both sensors, rail down; three times");
    radio_off(p, false);
    sensors_idle(p);
    touch_awake(p, false);
    wait_ms(SETTLE_MS);
    for (uint32_t i = 1u; i <= MEASURE_WAKES; ++i) {
        rail(p, false);
        wait_ms(MEASURE_GAP_MS);
        window_open(p, step, "measure", i);
        const int64_t t0 = esp_timer_get_time();
        rail(p, true);
        auto_light_sleep(p, true);
        hal_status_t st = p->scd4x.port.init(&p->scd4x.port);
        if (st == HAL_OK) {
            st = p->bme68x.port.init(&p->bme68x.port);
        }
        if (st == HAL_OK) {
            st = p->scd4x.port.start(&p->scd4x.port);  // 5 s; the BME68x meanwhile
        }
        if (st == HAL_OK) {
            st = measure(p, &p->bme68x.port);
        }
        if (st == HAL_OK) {
            st = collect(p, &p->scd4x.port);
        }
        auto_light_sleep(p, false);
        rail(p, false);
        window_close(p, step, "measure", t0, st);
    }
    rail(p, true);
}

// Step 4: light sleep's floor with the rail down, the panel's lines low and
// the markers low: CLKOUT on, then off -- written over the bus, so the rail
// comes up between the two. A restart gives the panel's lines back.
static void step_light_floor(probe_t *p, probe_step_t step)
{
    show(p, step, "rail off, panel pins low: CLKOUT on, then off");
    radio_off(p, false);
    sensors_idle(p);
    touch_awake(p, false);
    clkout(p, true);
    (void)card_sync(p);
    wait_ms(SETTLE_MS);
    rail(p, false);
    panel_pins_low(p, true, true, false);
    light_sleep_window(p, step, "clkout_on", false);
    rail(p, true);
    clkout(p, false);
    rail(p, false);
    light_sleep_window(p, step, "clkout_off", false);
    restart_into(p, step);
}

static void step_card_out(probe_t *p, probe_step_t step, const deep_t *how)
{
    show(p, step, "take the card out, then press the button");
    (void)card_sync(p);  // what the run logged, before the card goes
    const uint64_t until = now_ms(p) + CARD_OUT_WAIT_MS;
    while (now_ms(p) < until) {
        if (board_button_pressed()) {
            deep_sleep(p, step, how);
        }
        wait_ms(POLL_MS / 2u);
    }
    skipped(p, step, "the button was not pressed");
}

// --- the rises' steps (program 3) ----------------------------------------------------

static probe_rise_outcome_t rise_outcome(esp_reset_reason_t r)
{
    switch (r) {
        case ESP_RST_BROWNOUT:
            return PROBE_RISE_BROWNOUT;
        case ESP_RST_POWERON:
        case ESP_RST_EXT:
            return PROBE_RISE_POWER_ON;
        default:
            return PROBE_RISE_OTHER;
    }
}

static void rises_put(const probe_rises_t *r)
{
    (void)nvs_put(NVS_KEY_RISES, r, sizeof(*r));
}

static void rises_summary(const probe_t *p, const probe_rises_t *r)
{
    for (unsigned v = 0u; v < PROBE_RISE_VARIANTS; ++v) {
        const log_field_t fields[] = {
            log_u64("variant", v),
            log_u64("precharge_ms", k_rise_precharge_ms[v]),
            log_u64("ok", r->counts[v][PROBE_RISE_OK]),
            log_u64("brownout", r->counts[v][PROBE_RISE_BROWNOUT]),
            log_u64("power_on", r->counts[v][PROBE_RISE_POWER_ON]),
            log_u64("other", r->counts[v][PROBE_RISE_OTHER]),
        };
        log_line(p, LOG_LEVEL_INFO, "rises", fields, sizeof(fields) / sizeof(fields[0]));
    }
    const log_field_t fields[] = {log_u64("rises", r->next), log_u64("resets_between", r->others)};
    log_line(p, LOG_LEVEL_INFO, "rises over", fields, 2u);
}

// Step 1: how often the rail's rise resets the chip once its domain has really
// been down -- the panel's lines low, RISE_DOWN_MS -- plain, and pre-charged
// through CKV, STH and CKH for each of k_rise_precharge_ms. The variants
// interleave, PROBE_RISE_REPS each. Each rise is in NVS before it happens; a
// reset that follows is its outcome, counted by the boot that resumes the step
// (probe_plan_boot()), by its reason: brownout, or a power-on reset. The card
// takes the log before each rise, which a reset would lose. Only EPDiy's init
// gives the panel's lines back: a restart ends the step.
static void step_rises(probe_t *p, probe_step_t step)
{
    probe_rises_t r;
    const bool resumed = s_boot.resumed && s_boot.step == step;
    if (!resumed || !rises_get(&r)) {
        probe_rises_init(&r);
    } else {
        const bool during = r.pending != 0u;
        const unsigned n = r.next;
        const unsigned v = probe_rises_variant(&r);
        probe_rises_after_reset(&r, rise_outcome(s_reason));
        const log_field_t fields[] = {
            log_u64("rise", n),
            log_u64("variant", v),
            log_u64("precharge_ms", k_rise_precharge_ms[v]),
            log_i64("reset", (int64_t)s_reason),
            log_u64("resets_between", r.others),
        };
        log_line(p, during ? LOG_LEVEL_INFO : LOG_LEVEL_WARN,
                 during ? "rise reset the chip" : "reset between rises", fields,
                 sizeof(fields) / sizeof(fields[0]));
    }
    rises_put(&r);
    set_record(probe_record_running(step, s_boot.faults, 0u));  // the step moved on
    show(p, step, "30 rises of the rail, about 17 minutes");
    radio_off(p, false);
    sensors_idle(p);
    touch_awake(p, false);
    wait_ms(SETTLE_MS);
    bool sensed = false;
    while (!probe_rises_over(&r)) {
        const unsigned n = r.next;
        const unsigned v = probe_rises_variant(&r);
        const uint32_t pre = k_rise_precharge_ms[v];
        const log_field_t fields[] = {
            log_u64("rise", n),
            log_u64("variant", v),
            log_u64("precharge_ms", pre),
            log_u64("down_ms", RISE_DOWN_MS),
            log_u64("uptime_us", (uint64_t)esp_timer_get_time()),
        };
        log_line(p, LOG_LEVEL_INFO, "rise next", fields, sizeof(fields) / sizeof(fields[0]));
        (void)card_sync(p);  // a reset loses the ring
        uint32_t down = RISE_DOWN_MS;
        if (!sensed) {
            (void)sensors_powered(p);  // the rail down for SENSE_SETTLE_MS of the wait
            down -= SENSE_SETTLE_MS;
            sensed = true;
        }
        rail(p, false);
        panel_pins_low(p, true, true, false);
        wait_ms(down);
        if (pre > 0u) {
            panel_control_high();
            wait_ms(pre);
        }
        probe_rises_begin(&r);
        rises_put(&r);
        const int64_t t0 = esp_timer_get_time();
        rail(p, true);
        wait_ms(RISE_UP_MS);
        probe_rises_end(&r, PROBE_RISE_OK);
        rises_put(&r);
        const log_field_t done[] = {log_u64("rise", n), log_u64("variant", v),
                                    log_u64("took_us", (uint64_t)(esp_timer_get_time() - t0))};
        log_line(p, LOG_LEVEL_INFO, "rise ok", done, 3u);
    }
    rises_summary(p, &r);
    restart_into(p, step);
}

// Step 2: a battery wake's measurement with the sensors on VDD3V3 and the
// rail down throughout -- the panel's lines low, the bus up without it, both
// sensors initialised, an SCD41 single shot and a BME68x forced measurement
// started and read, automatic light sleep -- three times. Against the
// floors' step 3, what moving the sensors off the rail saves. Skipped while
// they are still on it. A restart gives the panel's lines back.
static void step_measure_no_rail(probe_t *p, probe_step_t step)
{
    show(p, step, "the rail off, both sensors; three times");
    radio_off(p, false);
    sensors_idle(p);
    touch_awake(p, false);
    wait_ms(SETTLE_MS);
    if (!sensors_powered(p)) {
        skipped(p, step, "the sensors are on the switched rail");
        return;
    }
    panel_pins_low(p, true, true, false);
    bus_on(p);
    for (uint32_t i = 1u; i <= MEASURE_WAKES; ++i) {
        wait_ms(MEASURE_GAP_MS);
        window_begin(p, step, "measure", i, false);  // the rail down: unmarked
        const int64_t t0 = esp_timer_get_time();
        auto_light_sleep(p, true);
        hal_status_t st = p->scd4x.port.init(&p->scd4x.port);
        if (st == HAL_OK) {
            st = p->bme68x.port.init(&p->bme68x.port);
        }
        if (st == HAL_OK) {
            st = p->scd4x.port.start(&p->scd4x.port);  // 5 s; the BME68x meanwhile
        }
        if (st == HAL_OK) {
            st = measure(p, &p->bme68x.port);
        }
        if (st == HAL_OK) {
            st = collect(p, &p->scd4x.port);
        }
        auto_light_sleep(p, false);
        window_close(p, step, "measure", t0, st);
    }
    restart_into(p, step);
}

static void run_step(probe_t *p, probe_step_t step)
{
    switch (step) {
        case PROBE_STEP_AWAKE:
            step_awake(p, step);
            break;
        case PROBE_STEP_SENSORS:
            step_sensors(p, step);
            break;
        case PROBE_STEP_AUTO_LIGHT_SLEEP:
            step_auto_light_sleep(p, step);
            break;
        case PROBE_STEP_WIFI_IDLE:
            step_wifi_idle(p, step);
            break;
        case PROBE_STEP_MQTT_IDLE:
            step_mqtt_idle(p, step);
            break;
        case PROBE_STEP_RAIL_OFF:
            step_rail_off(p, step);
            break;
        case PROBE_STEP_ACTIONS:
            step_actions(p, step);
            break;
        case PROBE_STEP_REPORT:
            step_report(p, step);
            break;
        case PROBE_STEP_RAIL_CYCLES:
            step_rail_cycles(p, step);
            break;
        case PROBE_STEP_LIGHT_SLEEP:
            step_light_sleep(p, step);
            break;
        case PROBE_STEP_DEEP_RAIL_ON: {
            show(p, step, "60 s, rail on, touch asleep");
            const deep_t how = {.rail_on = true, .touch_awake = false, .clkout_on = true};
            deep_sleep(p, step, &how);
            break;
        }
        case PROBE_STEP_DEEP_FLOOR: {
            show(p, step, "60 s, rail off, touch asleep");
            const deep_t how = {.rail_on = false, .touch_awake = false, .clkout_on = true};
            deep_sleep(p, step, &how);
            break;
        }
        case PROBE_STEP_DEEP_CLKOUT_OFF: {
            show(p, step, "60 s, as the last, the RTC's CLKOUT off");
            const deep_t how = {.rail_on = false, .touch_awake = false, .clkout_on = false};
            deep_sleep(p, step, &how);
            break;
        }
        case PROBE_STEP_DEEP_TOUCH_AWAKE: {
            show(p, step, "60 s, as the last, the touch awake");
            const deep_t how = {.rail_on = false, .touch_awake = true, .clkout_on = false};
            deep_sleep(p, step, &how);
            break;
        }
        case PROBE_STEP_CARD_OUT: {
            const deep_t how = {.rail_on = false, .touch_awake = false, .clkout_on = false};
            step_card_out(p, step, &how);
            break;
        }
        case PROBE_STEP_PINS_RAIL_OFF:
            step_pins_rail_off(p, step);
            break;
        case PROBE_STEP_SCD41_PERIODIC:
            step_scd41_periodic(p, step);
            break;
        case PROBE_STEP_MEASURE_WAKE:
            step_measure_wake(p, step);
            break;
        case PROBE_STEP_LIGHT_FLOOR:
            step_light_floor(p, step);
            break;
        case PROBE_STEP_DEEP_PINS_LOW: {
            show(p, step, "60 s, rail off, panel pins low, CLKOUT on");
            const deep_t how = {.clkout_on = true, .pins_low = true, .quiet = true};
            deep_sleep(p, step, &how);
            break;
        }
        case PROBE_STEP_DEEP_PINS_CLKOUT_OFF: {
            show(p, step, "60 s, as the last, CLKOUT off");
            const deep_t how = {.clkout_on = false, .pins_low = true, .quiet = true};
            deep_sleep(p, step, &how);
            break;
        }
        case PROBE_STEP_DEEP_PINS_NO_CARD: {
            const deep_t how = {.clkout_on = false, .pins_low = true, .quiet = true};
            step_card_out(p, step, &how);
            break;
        }
        case PROBE_STEP_RISES:
            step_rises(p, step);
            break;
        case PROBE_STEP_MEASURE_NO_RAIL:
            step_measure_no_rail(p, step);
            break;
        case PROBE_STEP_DEEP_SCD41_IDLE: {
            show(p, step, "60 s, rail off, panel pins low, CLKOUT off");
            (void)sensors_powered(p);  // for the log
            const deep_t how = {.clkout_on = false, .pins_low = true, .quiet = true};
            deep_sleep(p, step, &how);
            break;
        }
        case PROBE_STEP_DEEP_SCD41_DOWN: {
            show(p, step, "60 s, as the last, the SCD41 asleep");
            if (!sensors_powered(p)) {
                skipped(p, step, "the sensors are on the switched rail");
                break;
            }
            const deep_t how = {
                .clkout_on = false, .pins_low = true, .quiet = true, .scd41_down = true};
            deep_sleep(p, step, &how);
            break;
        }
        case PROBE_STEP_WAKES_BARE:
        case PROBE_STEP_WAKES_LOOK: {
            show(p, step, "20 wakes, 3 s apart, rail off, CLKOUT off");
            const deep_t how = {
                .clkout_on = false, .pins_low = true, .quiet = true, .series = true};
            deep_sleep(p, step, &how);
            break;
        }
        case PROBE_STEP_BASELINE:
        case PROBE_STEP_DONE:
        case PROBE_STEP_COUNT:
            break;
    }
}

// The run's end: recorded in NVS, so the next power-on boots the usual
// firmware; CLKOUT back to its power-on state, which the usual firmware turns
// off at its next boot (docs/adr/0043); the log onto the card if it is in; and
// the panel says so.
static void finish(probe_t *p)
{
    rail(p, true);
    touch_awake(p, true);
    clkout(p, true);
    const esp_err_t nvs = mark_done();
    (void)nvs_put(NVS_KEY_RUN, NULL, 0u);
    (void)nvs_put(NVS_KEY_RISES, NULL, 0u);
    memset(&s_record, 0, sizeof(s_record));
    const log_field_t fields[] = {log_i64("nvs", (int64_t)nvs), log_u64("faults", s_boot.faults)};
    log_line(p, LOG_LEVEL_INFO, "power probe: done", fields, 2u);
    (void)card_sync(p);
    show(p, PROBE_STEP_DONE, "stop the recording; put the card back");
}

static void program_task(void *arg)
{
    probe_t *p = (probe_t *)arg;
    fw_update_confirm_running();  // the image runs: the bootloader keeps it
    card_open(p);
    for (probe_step_t step = s_boot.step; step != PROBE_STEP_DONE;
         step = probe_plan_next(PROBE_PROGRAM, step)) {
        // A resumed step keeps its retries until it moves on (step_rises());
        // any other starts with none.
        const uint8_t retries = (s_boot.resumed && step == s_boot.step) ? s_boot.retries : 0u;
        set_record(probe_record_running(step, s_boot.faults, retries));
        run_step(p, step);
    }
    finish(p);
    vTaskDelete(NULL);
}

bool power_probe_run(const power_probe_deps_t *deps)
{
    probe_t *p = &s_p;
    p->d = *deps;
    p->rail_on = true;  // app_main raised it: EPDiy's init, then the bus
    p->bus_up = true;
    p->touch_asleep = false;
    const scd4x_source_config_t scd = {
        .bus = adp_i2c_port(deps->i2c),
        .clock = deps->clock,
        .log = deps->log,
        .address = BOARD_SCD4X_I2C_ADDRESS,
        .id = 1u,
        .mode = SCD4X_MODE_SINGLE_SHOT,
    };
    const bme68x_source_config_t bme = {
        .bus = adp_i2c_port(deps->i2c),
        .clock = deps->clock,
        .log = deps->log,
        .address = BOARD_BME68X_I2C_ADDRESS,
        .id = 2u,
    };
    (void)scd4x_source_setup(&p->scd4x, &scd);
    scd4x_source_config_t scd_periodic = scd;
    scd_periodic.mode = SCD4X_MODE_PERIODIC;
    (void)scd4x_source_setup(&p->scd4x_periodic, &scd_periodic);
    (void)bme68x_source_setup(&p->bme68x, &bme);
    return xTaskCreatePinnedToCore(program_task, "probe", PROBE_TASK_STACK_BYTES, p,
                                   PROBE_TASK_PRIORITY, NULL, PROBE_TASK_CORE) == pdPASS;
}
