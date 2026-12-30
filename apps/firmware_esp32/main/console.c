// SPDX-License-Identifier: Apache-2.0

#include "console.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "driver/usb_serial_jtag.h"
#include "esp_app_desc.h"
#include "esp_console.h"
#include "esp_err.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"

#include "adp_clock.h"
#include "adp_mqtt.h"
#include "adp_mqtt_pure.h"
#include "adp_net.h"
#include "adp_net_pure.h"
#include "board_battery.h"
#include "board_config.h"
#include "card_writer.h"
#include "domain/civil_time.h"
#include "event_loop.h"
#include "fw_update.h"
#include "gt911_touch.h"
#include "hang_watch.h"
#include "i2c_scan.h"
#include "net_settings.h"
#include "net_settings_writer.h"
#include "net_time.h"
#include "pcf8563.h"
#include "port_clock.h"
#include "port_i2c.h"
#include "port_net.h"
#include "secret_line.h"
#include "usb_disk_limits.h"
#include "wall_clock.h"

// No trailing space: esp_console_setup_prompt() appends one itself.
#define CONSOLE_PROMPT "hac>"

// How long `restart` lets its last line drain to USB-Serial-JTAG before the
// reset cuts the port off. A line takes well under a millisecond at USB full
// speed; usleep() sleeps whole 10 ms ticks, so this is five of them.
#define RESTART_DRAIN_US 50000u

// What board_config.h says is on the bus, each entry printed with the name of
// the constant it came from so a surprise in the scan points straight at the
// line to correct. The GT911's second address is a candidate: it latches one
// of the two at power-up, as a rule 0x5D (board_config.h, "touch panel"). So
// is the BME68x's: SDO picks one of two, and this module answers at 0x77
// (board_config.h, "sensors"). A candidate is printed only when it answers.
// The sensors are required, so a board without them wired says MISSING --
// which is the point of the scan.
//
// EXPECT() expands to the fields only; the braces stay at the use site. A
// braced initializer as a macro body is laid out differently by clang-format
// 18 (CI's, Ubuntu 24.04) and 21, with no layout both accept.
#define EXPECT(addr_constant, expect_kind, description) \
    .addr = (addr_constant), .kind = (expect_kind), .what = description " (" #addr_constant ")"

static const i2c_expected_t EXPECTED[] = {
    {EXPECT(BOARD_RTC_I2C_ADDRESS, I2C_EXPECT_REQUIRED, "rtc: PCF8563")},
    {EXPECT(BOARD_TOUCH_I2C_ADDRESS, I2C_EXPECT_REQUIRED, "touch: GT911, INT low at reset")},
    {EXPECT(BOARD_TOUCH_ALT_I2C_ADDRESS, I2C_EXPECT_CANDIDATE,
            "touch: GT911, if INT was high at reset")},
    {EXPECT(BOARD_SCD4X_I2C_ADDRESS, I2C_EXPECT_REQUIRED, "co2: SCD4x, its only address")},
    {EXPECT(BOARD_BME68X_I2C_ADDRESS, I2C_EXPECT_REQUIRED, "env: BME68x, SDO high")},
    {EXPECT(BOARD_BME68X_ALT_I2C_ADDRESS, I2C_EXPECT_CANDIDATE, "env: BME68x, if SDO is low")},
};
#define EXPECTED_COUNT (sizeof EXPECTED / sizeof EXPECTED[0])

// Every expected address plus every address a scan can find. Static rather
// than on the stack: ~1.4 KB is a third of the console task's stack, and the
// boot-time scan and the console never run at the same time.
#define REPORT_ROWS (EXPECTED_COUNT + (I2C_SCAN_LAST_ADDR - I2C_SCAN_FIRST_ADDR + 1u))
static i2c_scan_row_t s_rows[REPORT_ROWS];

// What the commands work with, copied by console_start().
static console_deps_t s_deps;

// "YYYY-MM-DDTHH:MM:SSZ" and its terminator; "YYYY-MM-DD HH:MM:SS UTC+hh:mm".
#define UTC_TEXT_LEN (CIVIL_ISO8601_UTC_LEN + 1u)
#define LOCAL_TEXT_LEN 32u
// A signed 64-bit number of milliseconds as text, or "none".
#define STEP_TEXT_LEN 24u
#define MINUTES_PER_HOUR 60

static const char *level_text(bool high)
{
    return high ? "high" : "LOW";
}

void console_print_i2c_scan(adp_i2c_t *bus)
{
    bool sda_high = false;
    bool scl_high = false;
    adp_i2c_lines(bus, &sda_high, &scl_high);
    printf("I2C_SCAN bus sda_gpio=%d scl_gpio=%d scl_hz=%u, idle lines sda=%s scl=%s\n",
           BOARD_I2C_SDA_GPIO, BOARD_I2C_SCL_GPIO, (unsigned)BOARD_I2C_SCL_HZ, level_text(sda_high),
           level_text(scl_high));

    // Timed because the first boot with the scan showed about a second between
    // "bus up" and the console starting -- ~9 ms per address if it is all the
    // scan, which nothing in the driver's probe path explains (ADR 0011).
    i2c_scan_result_t result;
    const int64_t start_us = esp_timer_get_time();
    i2c_scan(adp_i2c_port(bus), PORT_I2C_TRANSFER_TIMEOUT_MS, &result);
    const int64_t scan_us = esp_timer_get_time() - start_us;
    const size_t n = i2c_scan_report(&result, EXPECTED, EXPECTED_COUNT, s_rows, REPORT_ROWS);

    unsigned missing = 0u;
    unsigned unexpected = 0u;
    for (size_t i = 0; i < n; i++) {
        const i2c_scan_row_t *row = &s_rows[i];
        missing += (row->status == I2C_ROW_MISSING) ? 1u : 0u;
        unexpected += (row->status == I2C_ROW_UNEXPECTED) ? 1u : 0u;
        // A candidate that did not answer says no more than an address the
        // table never names: it is listed only so that, if it ever answers,
        // its row names the device instead of calling it UNEXPECTED. Not
        // printed since 2026-10-16. A required address that did not answer
        // is still printed, as MISSING, and so is anything not scanned.
        if (row->status == I2C_ROW_ABSENT) {
            continue;
        }
        printf("I2C_SCAN 0x%02X %-11s %s\n", row->addr, i2c_scan_row_status_name(row->status),
               row->what != NULL ? row->what : "not in board_config.h");
    }

    if (result.status != HAL_OK) {
        printf("I2C_SCAN stopped at 0x%02X: %s -- addresses from there on were not probed; "
               "try i2c_recover\n",
               result.scanned_end, hal_status_name(result.status));
    }
    printf("I2C_SCAN_RESULT answered=%u missing=%u unexpected=%u scan=%s scan_ms=%lld\n",
           (unsigned)i2c_scan_count(&result), missing, unexpected,
           result.status == HAL_OK ? "complete" : "INCOMPLETE", (long long)(scan_us / 1000));
}

// --- time ------------------------------------------------------------------------

static void format_utc(char *dst, size_t cap, uint64_t unix_ms)
{
    const civil_time_t t = civil_time_from_unix_ms(unix_ms);
    (void)snprintf(dst, cap, "%04d-%02u-%02uT%02u:%02u:%02uZ", (int)t.year, (unsigned)t.month,
                   (unsigned)t.day, (unsigned)t.hour, (unsigned)t.minute, (unsigned)t.second);
}

static void format_local(char *dst, size_t cap, uint64_t unix_ms)
{
    const civil_time_t t = civil_time_local(unix_ms, s_deps.zone);
    const int32_t offset = time_zone_offset_min(s_deps.zone, unix_ms);
    const int32_t magnitude = (offset < 0) ? -offset : offset;
    (void)snprintf(dst, cap, "%04d-%02u-%02u %02u:%02u:%02u UTC%c%02d:%02d", (int)t.year,
                   (unsigned)t.month, (unsigned)t.day, (unsigned)t.hour, (unsigned)t.minute,
                   (unsigned)t.second, (offset < 0) ? '-' : '+',
                   (int)(magnitude / MINUTES_PER_HOUR), (int)(magnitude % MINUTES_PER_HOUR));
}

// What the network has said (phase 4f, net_time.h): where SNTP stands, its
// last answer, where the RTC's sync is and what it measured, and the RTC's
// INT on IO9 -- its edges so far and its level, high while no alarm is due.
static void print_sntp(void)
{
    net_time_status_t st;
    net_time_status(&st);
    if (!st.started) {
        printf("TIME_SNTP off: %s\n", (s_deps.net == NULL) ? "no network is kept on this board"
                                                           : "net_time did not start");
        return;
    }
    printf("TIME_SNTP rtc sync: %s; INT on IO9 %s, %u edges; next write planned with "
           "first_tick_ms=%u (%s)\n",
           rtc_sync_phase_name(st.phase), st.int_low ? "low" : "high", (unsigned)st.int_edges,
           (unsigned)st.first_tick_ms, st.first_tick_learned ? "measured" : "the datasheet's");
    if (!st.sntp_running) {
        if (st.sntp_err != 0) {
            printf("TIME_SNTP not started: esp_netif_sntp_init() esp_err=%d\n", (int)st.sntp_err);
        } else {
            printf("TIME_SNTP waiting for Wi-Fi's first address; then asks %s\n", st.server);
        }
        return;
    }
    if (st.syncs == 0u) {
        printf("TIME_SNTP asking %s, no answer yet; refused=%u\n", st.server, (unsigned)st.refused);
        return;
    }
    const port_clock_t *clock = adp_clock_port(s_deps.clock);
    const uint64_t now = clock->now_ms(clock);
    char last[UTC_TEXT_LEN];
    format_utc(last, sizeof(last), st.last_sync_utc_ms);
    char step[STEP_TEXT_LEN] = "none";
    if (st.step_known) {
        (void)snprintf(step, sizeof(step), "%lld", (long long)st.system_minus_sntp_ms);
    }
    printf("TIME_SNTP server=%s syncs=%u last=%s (%llu s ago) system_minus_sntp_ms=%s "
           "refused=%u\n",
           st.server, (unsigned)st.syncs, last,
           (unsigned long long)((now - st.last_sync_ms) / 1000u), step, (unsigned)st.refused);
    if (st.offset_known) {
        printf("TIME_SNTP before the last write: rtc_minus_sntp_ms=%lld (+-%u)",
               (long long)st.rtc_minus_sntp_ms, (unsigned)st.offset_uncertainty_ms);
    } else {
        printf("TIME_SNTP before the last write: no tick to compare");
    }
    if (st.drift_known) {
        printf(" drift_ppm=%.2f (+-%.2f)\n", (double)st.drift_ppm,
               (double)st.drift_uncertainty_ppm);
    } else {
        printf(" drift: not known -- it needs this boot's last write ten minutes back\n");
    }
    printf("TIME_SNTP writes=%u failed=%u", (unsigned)st.writes, (unsigned)st.write_failures);
    if (st.landed_known) {
        printf(" landed residual_ms=%lld", (long long)st.residual_ms);
    }
    printf("\n");
}

// The system time and where it came from, or why there is none; what SNTP
// has said; then what the RTC holds now, with its registers, so a VL bit or
// a stopped clock shows as it is on the chip.
static void print_time(void)
{
    wall_clock_rtc_t rtc;
    wall_clock_read_rtc(adp_i2c_port(s_deps.bus), BOARD_RTC_I2C_ADDRESS, ADP_CLOCK_WALL_EARLIEST_MS,
                        &rtc);

    const uint64_t wall_ms = s_deps.clock->port.wall_ms(&s_deps.clock->port);
    if (wall_ms != 0u) {
        char utc[UTC_TEXT_LEN];
        char local[LOCAL_TEXT_LEN];
        format_utc(utc, sizeof(utc), wall_ms);
        format_local(local, sizeof(local), wall_ms);
        printf("TIME utc=%s %s=\"%s\" source=\"%s\"\n", utc, s_deps.zone_name, local,
               wall_clock_source_name(*s_deps.wall_source));
    } else {
        printf("TIME none: %s -- set it with time_set YYYY-MM-DDTHH:MM:SSZ (UTC)%s\n",
               wall_clock_rtc_reason(&rtc),
               (s_deps.net != NULL) ? ", or wait for the network's" : "");
    }
    print_sntp();

    if (rtc.chip.verdict == PCF8563_TIME_NOT_ANSWERING) {
        printf("TIME_RTC %s (bus: %s)\n", wall_clock_rtc_reason(&rtc),
               hal_status_name(rtc.chip.bus));
        return;
    }
    char held[UTC_TEXT_LEN] = "?";
    if (rtc.decoded) {
        format_utc(held, sizeof(held), rtc.unix_ms);
    }
    const uint8_t *g = rtc.chip.regs;
    printf("TIME_RTC holds %s, %s; registers 00-08: %02X %02X %02X %02X %02X %02X %02X %02X %02X\n",
           held, wall_clock_rtc_reason(&rtc), g[0], g[1], g[2], g[3], g[4], g[5], g[6], g[7], g[8]);
}

static int cmd_time(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    print_time();
    return 0;
}

static int cmd_time_set(int argc, char **argv)
{
    if (argc != 2) {
        printf("TIME_SET usage: time_set YYYY-MM-DDTHH:MM:SSZ -- UTC, e.g. "
               "time_set 2026-10-16T12:00:00Z\n");
        return 1;
    }
    civil_time_t t;
    uint64_t unix_ms = 0u;
    if (!civil_time_parse_iso8601_utc(argv[1], &t) || !civil_time_to_unix_ms(&t, &unix_ms)) {
        printf("TIME_SET refused: \"%s\" is not YYYY-MM-DDTHH:MM:SSZ (UTC, a real date)\n",
               argv[1]);
        return 1;
    }
    if (unix_ms < ADP_CLOCK_WALL_EARLIEST_MS) {
        printf("TIME_SET refused: %s is before 2026, earlier than any clock this firmware sets\n",
               argv[1]);
        return 1;
    }

    const hal_status_t rtc =
        wall_clock_write_rtc(adp_i2c_port(s_deps.bus), BOARD_RTC_I2C_ADDRESS, unix_ms);
    wall_clock_health_written(s_deps.rtc_health, rtc);
    // Written to the second, not to its start: no drift from the last mark.
    net_time_forget_rtc_mark();
    const hal_status_t system = adp_clock_set_wall_ms(s_deps.clock, unix_ms);
    if (system == HAL_OK) {
        *s_deps.wall_source = WALL_CLOCK_SOURCE_CONSOLE;
    }
    printf("TIME_SET %s rtc=%s system=%s\n", argv[1], hal_status_name(rtc),
           hal_status_name(system));
    if (rtc != HAL_OK) {
        printf("TIME_SET the RTC was not written: this time will not survive a reset\n");
    }

    const log_field_t fields[] = {
        log_str("utc", argv[1]),
        log_str("rtc", hal_status_name(rtc)),
        log_str("system", hal_status_name(system)),
    };
    port_log_write(s_deps.log,
                   (rtc == HAL_OK && system == HAL_OK) ? LOG_LEVEL_INFO : LOG_LEVEL_ERROR,
                   "console", "time_set", fields, sizeof(fields) / sizeof(fields[0]));

    if (s_deps.net != NULL) {
        printf("TIME_SET until the network's next answer, which sets both again\n");
    }
    print_time();
    return (rtc == HAL_OK && system == HAL_OK) ? 0 : 1;
}

// The RTC with no time for a boot to find: its STOP bit set, as a clock
// that stopped would read ("rtc: stopped"). For the check that a boot with
// nothing in the RTC still shows the right time once the network answers
// (docs/hardware/board_log.md, "Time from the network on the board"). The
// system time is left as it is; time_set, or SNTP's next answer, starts
// the RTC again.
static int cmd_rtc_stop(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    const hal_status_t st = pcf8563_stop(adp_i2c_port(s_deps.bus), BOARD_RTC_I2C_ADDRESS);
    wall_clock_health_stopped(s_deps.rtc_health, st);
    net_time_forget_rtc_mark();
    printf("TIME_RTC_STOP %s: the RTC stands still -- a boot now finds no time in it; "
           "time_set or the network's next answer starts it again\n",
           hal_status_name(st));
    const log_field_t fields[] = {log_str("status", hal_status_name(st))};
    port_log_write(s_deps.log, (st == HAL_OK) ? LOG_LEVEL_INFO : LOG_LEVEL_ERROR, "console",
                   "rtc_stop", fields, 1u);
    print_time();
    return (st == HAL_OK) ? 0 : 1;
}

// --- the card ------------------------------------------------------------------------

// How long a console command waits for the card's task: the slowest thing it
// does is `sd`'s first count of the free space after a mount, a scan of the
// whole FAT on a card whose FSINFO does not hold it -- about 5 s on a 16 GB
// card (adp_sd_card_info()).
#define CARD_REQUEST_TIMEOUT_MS 30000u

#define BYTES_PER_KB 1024u
#define BYTES_PER_MB (1024u * 1024u)

// Static: the card's task fills it after the request returns, should it time
// out (card_writer_request()).
static card_writer_status_t s_card;

static bool ask_card(card_writer_cmd_t cmd, const char *prefix)
{
    const hal_status_t status = card_writer_request(cmd, &s_card, CARD_REQUEST_TIMEOUT_MS);
    if (status != HAL_OK) {
        printf("%s the card's task did not answer: %s\n", prefix, hal_status_name(status));
        return false;
    }
    return true;
}

static void print_card(void)
{
    if (!s_card.have_card) {
        printf("SD %s, last mount esp_err=0x%x, %lu attempts, %lu mounts since boot\n",
               adp_sd_state_name(s_card.sd_state), (unsigned)s_card.last_mount_err,
               (unsigned long)s_card.mount_attempts, (unsigned long)s_card.mounts);
        return;
    }
    printf("SD mounted card=%s %s %llu MB, spi %lu kHz\n", s_card.card.name, s_card.card_type,
           (unsigned long long)(s_card.card.capacity_bytes / BYTES_PER_MB),
           (unsigned long)s_card.card.freq_khz);
    if (s_card.card.free_known) {
        printf("SD %llu MB free\n", (unsigned long long)(s_card.card.free_bytes / BYTES_PER_MB));
    }
    for (size_t i = 0u; i < CARD_WRITER_DIRS; ++i) {
        printf("SD %s/ %lu files, %llu KB\n", s_card.dirs[i].dir,
               (unsigned long)s_card.dirs[i].files,
               (unsigned long long)(s_card.dirs[i].bytes / BYTES_PER_KB));
    }
}

// The last USB disk session (docs/adr/0036), if there was one since boot.
static void print_usb_disk(void)
{
    const usb_disk_stats_t *u = &s_card.usb;
    if (u->sessions == 0u) {
        printf("USB_DISK none since boot\n");
        return;
    }
    printf("USB_DISK last of %lu: ended %s after %llu s, %lu configurations, read %llu KB, "
           "written %llu KB, %lu I/O errors, %lu refused, slowest read %lu us, write %lu us\n",
           (unsigned long)u->sessions, usb_disk_verdict_name(u->verdict),
           (unsigned long long)(u->lasted_ms / 1000u), (unsigned long)u->configurations,
           (unsigned long long)(u->bytes_read / BYTES_PER_KB),
           (unsigned long long)(u->bytes_written / BYTES_PER_KB), (unsigned long)u->io_errors,
           (unsigned long)u->refused, (unsigned long)u->slowest_read_us,
           (unsigned long)u->slowest_write_us);
}

static int cmd_sd(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (!ask_card(CARD_WRITER_SPACE, "SD")) {
        return 1;
    }
    print_card();
    print_usb_disk();
    return 0;
}

static int cmd_sd_mount(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (!ask_card(CARD_WRITER_MOUNT, "SD_MOUNT")) {
        return 1;
    }
    printf("SD_MOUNT %s\n", hal_status_name(s_card.result));
    print_card();
    return (s_card.result == HAL_OK) ? 0 : 1;
}

static int cmd_sd_eject(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (!ask_card(CARD_WRITER_EJECT, "SD_EJECT")) {
        return 1;
    }
    if (s_card.result != HAL_OK) {
        printf("SD_EJECT %s: not safe to remove\n", hal_status_name(s_card.result));
        return 1;
    }
    printf("SD_EJECT done: every file flushed and closed, the card unmounted -- safe to remove. "
           "sd_mount to use it again\n");
    return 0;
}

static int cmd_usb_disk(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (!ask_card(CARD_WRITER_LEND, "USB_DISK")) {
        return 1;
    }
    if (s_card.result != HAL_OK) {
        printf("USB_DISK refused: %s -- %s\n", hal_status_name(s_card.result),
               (s_card.result == HAL_ERR_BUSY) ? "lent already" : "no card answers");
        return 1;
    }
    printf("USB_DISK lent: in %lu ms this port goes and a disk comes. Eject the disk on the PC "
           "(or press the board's button) to have the card and this port back; the files are "
           "closed, recording resumes in new ones. A disk no PC configures within %lu s comes "
           "back by itself.\n",
           (unsigned long)USB_DISK_SWITCH_DELAY_MS, (unsigned long)(USB_DISK_HOST_WAIT_MS / 1000u));
    (void)fflush(stdout);
    return 0;
}

static int cmd_rec(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (!ask_card(CARD_WRITER_STATUS, "REC")) {
        return 1;
    }
    printf("REC %s (%s), card %s, %lu old files removed by the bound\n",
           (s_card.rec_state == RECORDER_ON) ? "on" : "off", recorder_state_name(s_card.rec_state),
           adp_sd_state_name(s_card.sd_state), (unsigned long)s_card.rec_files_removed);
    for (size_t i = 0u; i < s_card.source_count; ++i) {
        printf("REC source %u %s: %s, %lu rows, %llu bytes, %lu dropped since boot\n",
               (unsigned)s_card.sources[i].id, s_card.sources[i].tag,
               (s_card.sources[i].path[0] != '\0') ? s_card.sources[i].path : "no file open",
               (unsigned long)s_card.sources[i].rows_written,
               (unsigned long long)s_card.sources[i].bytes_written,
               (unsigned long)s_card.sources[i].rows_dropped);
    }
    printf("REC log %s: %s, %lu lines, %llu bytes, %lu dropped since boot; ring %lu in use, "
           "%lu at most, %lu overflowed\n",
           recorder_state_name(s_card.log_state),
           (s_card.log_path[0] != '\0') ? s_card.log_path : "no file open",
           (unsigned long)s_card.log_lines_written, (unsigned long long)s_card.log_bytes_written,
           (unsigned long)s_card.log_lines_dropped, (unsigned long)s_card.ring_used,
           (unsigned long)s_card.ring_high_water, (unsigned long)s_card.ring_dropped_total);
    printf("REC event loop: %lu events posted, %lu dropped, the longest post %lu us; the card: "
           "slowest write %lu us, slowest flush %lu us; writer stack %lu bytes free at least\n",
           (unsigned long)s_card.events_posted, (unsigned long)s_card.events_dropped,
           (unsigned long)s_card.post_max_us, (unsigned long)s_card.slowest_write_us,
           (unsigned long)s_card.slowest_flush_us, (unsigned long)s_card.stack_free_min_bytes);
    return 0;
}

// --- touch ------------------------------------------------------------------------

// Static: about 0.5 KB, and only the console's task uses it.
static adp_input_status_t s_touch;

static int cmd_touch(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    adp_input_status(s_deps.touch, &s_touch);
    const gt911_info_t *i = &s_touch.info;
    if (!s_touch.init_done) {
        printf("TOUCH the touch task is still looking for the controller\n");
        return 1;
    }
    if (!s_touch.found) {
        printf("TOUCH not found: %s -- looked for again every minute, touch_wake now; %lu looks, "
               "%lu losses\n",
               hal_status_name(s_touch.init_status), (unsigned long)s_touch.stats.init_attempts,
               (unsigned long)s_touch.stats.losses);
        return 1;
    }
    printf("TOUCH %s at 0x%02X, product \"%s\", firmware 0x%04X, vendor 0x%02X%s\n",
           s_touch.asleep ? "ASLEEP" : "awake", i->address, i->product_id,
           (unsigned)i->firmware_version, (unsigned)i->vendor_id,
           (s_touch.init_status == HAL_OK) ? "" : " -- interrupt NOT on");
    printf("TOUCH config version 0x%02X: x_max %u y_max %u (in use %ux%u), touch number %u, "
           "module_switch1 0x%02X, trigger %s, checksum %s (0x%02X) -- read, never written\n",
           (unsigned)i->config_version, (unsigned)i->x_max, (unsigned)i->y_max,
           (unsigned)i->x_resolution, (unsigned)i->y_resolution, (unsigned)i->touch_number,
           (unsigned)i->module_switch1, gt911_trigger_name(i->trigger),
           i->config_checksum_ok ? "ok" : "BAD", (unsigned)i->config_checksum);
    printf("TOUCH map swap_xy=%d mirror_x=%d mirror_y=%d onto %ux%u (board_config.h)\n",
           BOARD_TOUCH_SWAP_XY, BOARD_TOUCH_MIRROR_X, BOARD_TOUCH_MIRROR_Y,
           (unsigned)BOARD_EPD_WIDTH, (unsigned)BOARD_EPD_HEIGHT);
    const gt911_input_stats_t *st = &s_touch.stats;
    printf("TOUCH since boot: %lu interrupts, %lu reads, %lu reports, %lu empty, %lu failed "
           "(last %s), %lu events, %lu dropped, %lu lifts timed out; task stack %lu bytes free "
           "at least\n",
           (unsigned long)s_touch.interrupts, (unsigned long)st->reads, (unsigned long)st->reports,
           (unsigned long)st->empty_reads, (unsigned long)st->read_errors,
           hal_status_name(st->last_error), (unsigned long)st->events,
           (unsigned long)(st->dropped + s_touch.queue_dropped), (unsigned long)st->timed_out_lifts,
           (unsigned long)s_touch.stack_free_min_bytes);
    printf("TOUCH lost %lu times, found again %lu, %lu looks in all\n", (unsigned long)st->losses,
           (unsigned long)st->refound, (unsigned long)st->init_attempts);
    for (size_t k = 0u; k < s_touch.history_count; ++k) {
        const gt911_input_record_t *r = &s_touch.history[k];
        printf("TOUCH event %-4s id %u raw %4u,%4u -> panel %3u,%3u at %llu ms\n",
               gt911_touch_kind_name(r->kind), (unsigned)r->id, (unsigned)r->raw_x,
               (unsigned)r->raw_y, (unsigned)r->x, (unsigned)r->y, (unsigned long long)r->ts_ms);
    }
    return 0;
}

static int cmd_touch_sleep(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    const hal_status_t st = adp_input_sleep(s_deps.touch);
    printf("TOUCH_SLEEP %s%s\n", hal_status_name(st),
           (st == HAL_OK) ? ": INT held low, nothing reported until touch_wake or a reset" : "");
    return (st == HAL_OK) ? 0 : 1;
}

static int cmd_touch_wake(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    const int64_t start = esp_timer_get_time();
    const hal_status_t st = adp_input_wake(s_deps.touch);
    printf("TOUCH_WAKE %s in %lld ms\n", hal_status_name(st),
           (long long)((esp_timer_get_time() - start) / 1000));
    return (st == HAL_OK) ? 0 : 1;
}

// --- wifi -------------------------------------------------------------------------

#define MS_PER_S 1000u
#define S_PER_MIN 60u
#define MIN_PER_H 60u

// The status, static: about 0.2 KB, and only the console's task uses it.
static adp_net_status_t s_net;

static const char *net_state_word(net_state_t state)
{
    switch (state) {
        case NET_UP:
            return "UP";
        case NET_CONNECTING:
            return "JOINING";
        case NET_FAILED:
            return "FAILED";
        case NET_DOWN:
            break;
    }
    return "DOWN";
}

// "1 h 02 min", "3 min 07 s", "12 s".
static void print_duration(uint64_t ms)
{
    const uint64_t s = ms / MS_PER_S;
    const uint64_t min = s / S_PER_MIN;
    if (min >= MIN_PER_H) {
        printf("%llu h %02llu min", (unsigned long long)(min / MIN_PER_H),
               (unsigned long long)(min % MIN_PER_H));
    } else if (min > 0u) {
        printf("%llu min %02llu s", (unsigned long long)min, (unsigned long long)(s % S_PER_MIN));
    } else {
        printf("%llu s", (unsigned long long)s);
    }
}

static int cmd_wifi(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    const char *device =
        (s_deps.device_id != NULL && s_deps.device_id[0] != '\0') ? s_deps.device_id : "-";
    if (s_deps.net == NULL) {
        printf("WIFI off: this board started without a network -- wifi_set <network>, then "
               "restart; device id %s\n",
               device);
        return 1;
    }
    adp_net_status(s_deps.net, &s_net);
    const port_clock_t *clock = adp_clock_port(s_deps.clock);
    const uint64_t now = clock->now_ms(clock);
    const adp_net_machine_stats_t *st = &s_net.stats;

    if (s_net.init_status != HAL_OK) {
        printf("WIFI FAILED: the station was not set up (%s) -- see the boot log's adp_net "
               "lines\n",
               hal_status_name(s_net.init_status));
    } else if (s_net.state == NET_UP) {
        printf("WIFI UP \"%s\" %d dBm, address %u.%u.%u.%u, gateway %u.%u.%u.%u, channel %u, "
               "AP %02x:%02x:%02x:%02x:%02x:%02x, up for ",
               s_net.ssid, (int)s_net.rssi_dbm, (unsigned)s_net.ipv4[0], (unsigned)s_net.ipv4[1],
               (unsigned)s_net.ipv4[2], (unsigned)s_net.ipv4[3], (unsigned)s_net.gateway[0],
               (unsigned)s_net.gateway[1], (unsigned)s_net.gateway[2], (unsigned)s_net.gateway[3],
               (unsigned)s_net.channel, (unsigned)s_net.bssid[0], (unsigned)s_net.bssid[1],
               (unsigned)s_net.bssid[2], (unsigned)s_net.bssid[3], (unsigned)s_net.bssid[4],
               (unsigned)s_net.bssid[5]);
        print_duration(now - st->up_since_ms);
        printf("\n");
    } else {
        printf("WIFI %s \"%s\" (%s)", net_state_word(s_net.state), s_net.ssid,
               adp_net_phase_name(s_net.phase));
        if (s_net.state == NET_CONNECTING) {
            printf(", sought for ");
            print_duration(now - st->sought_since_ms);
            printf(", %lu attempts failed in a row", (unsigned long)st->failures_in_a_row);
            if (s_net.next_attempt_ms != ADP_NET_NO_DEADLINE) {
                printf(", the next in ");
                print_duration((s_net.next_attempt_ms > now) ? s_net.next_attempt_ms - now : 0u);
            }
        }
        printf("\n");
        if (st->refusals_in_a_row >= 2u) {
            printf("WIFI refused %lu times in a row: is the password right? wifi_set asks for it "
                   "again\n",
                   (unsigned long)st->refusals_in_a_row);
        }
    }
    printf("WIFI since boot: %lu connections, %lu lost, %lu attempts, %lu failed (%lu timed out); "
           "the last reason: %s (%u)\n",
           (unsigned long)st->connections, (unsigned long)st->losses, (unsigned long)st->attempts,
           (unsigned long)st->attempts_failed, (unsigned long)st->timeouts,
           adp_net_reason_name(st->last_reason), (unsigned)st->last_reason);
    printf("WIFI station %02x:%02x:%02x:%02x:%02x:%02x, device id %s; task stack %lu bytes free "
           "at least; %lu events dropped\n",
           (unsigned)s_net.mac[0], (unsigned)s_net.mac[1], (unsigned)s_net.mac[2],
           (unsigned)s_net.mac[3], (unsigned)s_net.mac[4], (unsigned)s_net.mac[5], device,
           (unsigned long)s_net.stack_free_min_bytes, (unsigned long)s_net.events_dropped);
    return (s_net.state == NET_UP) ? 0 : 1;
}

// --- mqtt -------------------------------------------------------------------------

// The status, static: about 0.2 KB, and only the console's task uses it.
static adp_mqtt_status_t s_mqtt;

static int cmd_mqtt(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (s_deps.mqtt == NULL) {
        printf("MQTT off: this board started without a broker, or without a network -- mqtt_set "
               "mqtt://<host>[:<port>] [<user>], then restart; the boot log's main and adp_mqtt "
               "lines say which\n");
        return 1;
    }
    adp_mqtt_status(s_deps.mqtt, &s_mqtt);
    const adp_mqtt_stats_t *st = &s_mqtt.stats;
    if (s_mqtt.init_status != HAL_OK) {
        printf("MQTT FAILED: the client was not set up (%s) -- see the boot log's adp_mqtt "
               "lines\n",
               hal_status_name(s_mqtt.init_status));
        return 1;
    }
    printf("MQTT %s, attempt %lu (%lu sessions), broker %s:%u, %s%s%s\n",
           (s_mqtt.state == ADP_MQTT_STATE_CONNECTED)    ? "CONNECTED"
           : (s_mqtt.state == ADP_MQTT_STATE_CONNECTING) ? "CONNECTING"
           : (s_mqtt.state == ADP_MQTT_STATE_OVER)       ? "OVER"
                                                         : "IDLE",
           (unsigned long)s_mqtt.attempt, (unsigned long)st->sessions, s_mqtt.broker.host,
           (unsigned)s_mqtt.broker.port, (s_mqtt.username[0] != '\0') ? "user " : "no user",
           (s_mqtt.username[0] != '\0') ? s_mqtt.username : "",
           (s_mqtt.username[0] != '\0') ? " (the password never shown)" : "");
    if (s_mqtt.end != ADP_MQTT_END_NONE) {
        printf("MQTT the last session ended: %s", adp_mqtt_end_name(s_mqtt.end));
        if (s_mqtt.end == ADP_MQTT_END_REFUSED) {
            printf(", %s (%d)", adp_mqtt_connack_name(s_mqtt.last_connack), s_mqtt.last_connack);
        }
        if (s_mqtt.last_errno != 0) {
            printf(", the socket's errno %d", s_mqtt.last_errno);
        }
        printf("\n");
    }
    printf("MQTT published %lu, subscribed %lu, refused %lu (the queue full), forwarded %lu, "
           "acknowledged %lu, discarded %lu; received %lu, dropped %lu\n",
           (unsigned long)st->published, (unsigned long)st->subscribed,
           (unsigned long)st->refused_calls, (unsigned long)st->forwarded,
           (unsigned long)st->acknowledged, (unsigned long)st->discarded,
           (unsigned long)st->received, (unsigned long)st->inbox_dropped);
    printf("MQTT queued %lu messages, %lu bytes; esp-mqtt's outbox %lu bytes, full %lu times; "
           "%lu received waiting\n",
           (unsigned long)s_mqtt.queued_messages, (unsigned long)s_mqtt.queued_bytes,
           (unsigned long)s_mqtt.outbox_bytes, (unsigned long)st->outbox_full,
           (unsigned long)s_mqtt.inbox_waiting);
    printf("MQTT since boot: %lu attempts, %lu sessions; %lu refused, %lu without a connection, "
           "%lu lost, %lu by the network, %lu not started\n",
           (unsigned long)st->attempts, (unsigned long)st->sessions, (unsigned long)st->refused,
           (unsigned long)st->no_connection, (unsigned long)st->lost, (unsigned long)st->network,
           (unsigned long)st->not_started);
    printf("MQTT the event loop's longest call %lu us (%s); the client's task stack %lu bytes free "
           "at least, esp-mqtt's %lu\n",
           (unsigned long)s_mqtt.post_max_us, s_mqtt.post_max_call,
           (unsigned long)((s_mqtt.task_stack_free_min_bytes == UINT32_MAX)
                               ? 0u
                               : s_mqtt.task_stack_free_min_bytes),
           (unsigned long)((s_mqtt.mqtt_stack_free_min_bytes == UINT32_MAX)
                               ? 0u
                               : s_mqtt.mqtt_stack_free_min_bytes));
    return (s_mqtt.state == ADP_MQTT_STATE_CONNECTED) ? 0 : 1;
}

// --- the network's settings (docs/adr/0065-the-networks-settings-on-the-device.md) ---------

// CHOICE: how long the event loop is waited for: as long as an update's milestone is, which
// waits for the same two full refreshes (event_loop.c).
#define SETTINGS_TIMEOUT_MS 15000u

// CHOICE: how long a password may take to type, a long one from a slip of paper.
#define PASSWORD_TIMEOUT_MS 60000u

#define US_PER_MS 1000

// What is asked for and typed. Not on the task's stack, which a crash's dump would hold, and
// all "" again after each command: what the two that forget have kept.
static struct {
    net_settings_wifi_t wifi;
    net_settings_mqtt_t mqtt;
    char password[NET_SETTINGS_BROKER_PASSWORD_MAX + 1u];
} s_typed;

_Static_assert(NET_SETTINGS_BROKER_PASSWORD_MAX >= ADP_NET_PASSWORD_MAX,
               "one line has room for either password");

static secret_line_result_t read_password(void)
{
    secret_line_t line;
    secret_line_begin(&line, s_typed.password, sizeof(s_typed.password));
    const int64_t until_us = esp_timer_get_time() + (int64_t)PASSWORD_TIMEOUT_MS * US_PER_MS;
    secret_line_result_t result = SECRET_LINE_MORE;
    while (result == SECRET_LINE_MORE) {
        const int64_t left_ms = (until_us - esp_timer_get_time()) / US_PER_MS;
        char c;
        if (left_ms <= 0 || usb_serial_jtag_read_bytes(&c, 1u, pdMS_TO_TICKS(left_ms)) != 1) {
            break;
        }
        result = secret_line_take(&line, c);
    }
    return result;
}

// Asks for a password past the console's line editor, which would echo it and keep it in its
// history. False, and said why, without one.
static bool ask_password(const char *command, const char *whose)
{
    // On a line of its own, for a script that waits for whole lines.
    printf("%s the password of \"%s\", not shown as it is typed; Enter alone gives up:\n", command,
           whose);
    fflush(stdout);
    const secret_line_result_t result = read_password();
    switch (result) {
        case SECRET_LINE_DONE:
            return true;
        case SECRET_LINE_GIVEN_UP:
            printf("%s no password: nothing is changed\n", command);
            break;
        case SECRET_LINE_TOO_LONG:
            printf("%s refused: longer than %u characters\n", command,
                   (unsigned)NET_SETTINGS_BROKER_PASSWORD_MAX);
            break;
        case SECRET_LINE_NOT_TEXT:
            printf("%s refused: there was a key in it that types no character\n", command);
            break;
        case SECRET_LINE_MORE:
            printf("%s no password within %u s: nothing is changed\n", command,
                   (unsigned)(PASSWORD_TIMEOUT_MS / MS_PER_S));
            break;
    }
    return false;
}

// What became of it, and 0 for the console if it is kept.
static int say_kept(const char *command, hal_status_t status, const char *what)
{
    switch (status) {
        case HAL_OK:
            printf("%s kept: %s, from the next start on -- restart\n", command, what);
            return 0;
        case HAL_ERR_TIMEOUT:
            printf("%s the event loop has not answered: whether it is kept, the next start says\n",
                   command);
            return 1;
        default:
            printf("%s not kept, what was there stays: %s\n", command, hal_status_name(status));
            return 1;
    }
}

static int keep_wifi(const char *ssid, const char *password)
{
    const char *why = net_settings_make_wifi(&s_typed.wifi, ssid, password);
    if (why != NULL) {
        printf("WIFI_SET refused: %s\n", why);
        return 1;
    }
    return say_kept("WIFI_SET", net_settings_writer_wifi(&s_typed.wifi, SETTINGS_TIMEOUT_MS),
                    s_typed.wifi.ssid);
}

static int cmd_wifi_set(int argc, char **argv)
{
    const bool open = argc == 3 && strcmp(argv[2], "open") == 0;
    if (argc != 2 && !open) {
        printf("WIFI_SET usage: wifi_set <network>, which asks for the password; wifi_set "
               "<network> open, for one without; \"quotes\" around a name with spaces\n");
        return 1;
    }
    int result = 1;
    if (open || ask_password("WIFI_SET", argv[1])) {
        result = keep_wifi(argv[1], s_typed.password);
    }
    memset(&s_typed, 0, sizeof(s_typed));
    return result;
}

static int cmd_wifi_forget(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    return say_kept("WIFI_FORGET", net_settings_writer_wifi(&s_typed.wifi, SETTINGS_TIMEOUT_MS),
                    "no network");
}

static int keep_mqtt(const char *uri, const char *username, const char *password)
{
    const char *why = net_settings_make_mqtt(&s_typed.mqtt, uri, username, password);
    if (why != NULL) {
        printf("MQTT_SET refused: %s\n", why);
        return 1;
    }
    return say_kept("MQTT_SET", net_settings_writer_mqtt(&s_typed.mqtt, SETTINGS_TIMEOUT_MS),
                    s_typed.mqtt.uri);
}

static int cmd_mqtt_set(int argc, char **argv)
{
    if (argc != 2 && argc != 3) {
        printf("MQTT_SET usage: mqtt_set mqtt://<host>[:<port>] [<user>]; with a user it asks for "
               "the password\n");
        return 1;
    }
    const char *user = (argc == 3) ? argv[2] : "";
    int result = 1;
    if (user[0] == '\0' || ask_password("MQTT_SET", user)) {
        result = keep_mqtt(argv[1], user, s_typed.password);
    }
    memset(&s_typed, 0, sizeof(s_typed));
    return result;
}

static int cmd_mqtt_forget(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    return say_kept("MQTT_FORGET", net_settings_writer_mqtt(&s_typed.mqtt, SETTINGS_TIMEOUT_MS),
                    "no broker");
}

// --- vbat -------------------------------------------------------------------------
//
// The battery's divider on GPIO14, an ADC2 input, which ESP-IDF documents as
// shared with Wi-Fi: adc_oneshot_read() arbitrates, and refuses a read it
// cannot make with ESP_ERR_TIMEOUT. This board has not had one refused
// (docs/hardware/board_notes.md, "Pin assignments"); the command counts them all
// the same, and prints what the node reads, to hold against a meter. The status
// bar's percentage comes from the same reader (board_battery.h), in shorter
// bursts.

// CHOICES: reads per command, and the wait between two, so a burst of Wi-Fi
// traffic and its quiet both fall inside one command.
#define VBAT_READS 32u
#define VBAT_READ_GAP_US 20000u

static int cmd_vbat(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (!board_battery_ready()) {
        printf("VBAT the ADC on GPIO%d did not start\n", BOARD_BATTERY_ADC_GPIO);
        return 1;
    }
    board_battery_burst_t b;
    const bool have_mv = board_battery_burst(VBAT_READS, VBAT_READ_GAP_US, &b);

    const net_state_t wifi =
        (s_deps.net != NULL) ? s_deps.net->port.state(&s_deps.net->port) : NET_DOWN;
    printf("VBAT GPIO%d, Wi-Fi %s: %lu reads, %lu ok, %lu refused (Wi-Fi held ADC2)\n",
           BOARD_BATTERY_ADC_GPIO, (s_deps.net != NULL) ? net_state_word(wifi) : "off",
           (unsigned long)b.reads, (unsigned long)b.ok, (unsigned long)b.refused);
    if (b.ok == 0u) {
        return 1;
    }
    if (!have_mv) {
        printf("VBAT raw %d..%d of 4095, no calibration to millivolts\n", b.raw_min, b.raw_max);
        return 0;
    }
    printf("VBAT raw %d..%d; the pin %d..%d mV, mean %d; the battery x%u: %lu mV\n", b.raw_min,
           b.raw_max, b.pin_mv_min, b.pin_mv_max, b.pin_mv_mean,
           (unsigned)BOARD_BATTERY_DIVIDER_RATIO, (unsigned long)b.battery_mv);
    return 0;
}

// --- i2c ----------------------------------------------------------------------------

static int cmd_i2c_scan(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    console_print_i2c_scan(s_deps.bus);
    return 0;
}

static int cmd_i2c_recover(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    adp_i2c_t *bus = s_deps.bus;
    port_i2c_t *port = adp_i2c_port(bus);

    const hal_status_t status = port->recover(port);
    bool sda_high = false;
    bool scl_high = false;
    adp_i2c_lines(bus, &sda_high, &scl_high);
    printf("I2C_RECOVER status=%s pulses=%u lines sda=%s scl=%s\n", hal_status_name(status),
           bus->last_recover_pulses, level_text(sda_high), level_text(scl_high));
    return status == HAL_OK ? 0 : 1;
}

// --- firmware (docs/adr/0037) ----------------------------------------------------------

static void print_slot(const char *role, const esp_partition_t *part)
{
    if (part == NULL) {
        printf("FW %s none\n", role);
        return;
    }
    esp_app_desc_t desc;
    if (esp_ota_get_partition_description(part, &desc) != ESP_OK) {
        printf("FW %s %s at 0x%lx: no image, %s\n", role, part->label, (unsigned long)part->address,
               fw_update_slot_state_name(part));
        return;
    }
    printf("FW %s %s at 0x%lx: %s %s, built %s %s, ESP-IDF %s, %s\n", role, part->label,
           (unsigned long)part->address, desc.project_name, desc.version, desc.date, desc.time,
           desc.idf_ver, fw_update_slot_state_name(part));
}

static int cmd_fw(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *boot = esp_ota_get_boot_partition();
    print_slot("running", running);
    print_slot("other", esp_ota_get_next_update_partition(NULL));
    if (boot != running) {
        printf("FW next boot from %s\n", boot != NULL ? boot->label : "?");
    }
    const esp_partition_t *invalid = esp_ota_get_last_invalid_partition();
    if (invalid != NULL) {
        printf("FW %s holds an update that did not start: rolled back\n", invalid->label);
    }
    fw_update_attempt_t a;
    if (!fw_update_last_attempt(&a)) {
        printf("FW no update from the card since boot; put %s in the card's root\n",
               FW_UPDATE_FILE_NAME);
        return 0;
    }
    printf("FW last from the card: %s (%s) at step \"%s\" err=%ld, %s %s, %llu bytes into %s, "
           "%lu ms\n",
           fw_update_result_name(a.result), fw_update_verdict_name(a.verdict), a.step, (long)a.err,
           a.image.project, a.image.version, (unsigned long long)a.file_bytes, a.slot,
           (unsigned long)a.took_ms);
    return 0;
}

// A software reset on demand: what a panic or the watchdog would do, minus
// the fault. The switched 3V3 stays up through it, unlike RST's (seen by its
// blue LED, 2026-10-16), and the sensors keep their power either way since
// they moved to VDD3V3 (docs/hardware/board_notes.md, "Identification"): after
// it the SCD41 is found still measuring.
static int cmd_restart(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    printf("RESTART esp_restart() now -- watch the blue LED: dark for a moment = the sensors' "
           "3V3 drops as with RST; lit throughout = it stays up\n");
    fflush(stdout);
    usleep(RESTART_DRAIN_US);
    esp_restart();
    return 0;  // not reached
}

// The watchdog tried for real (docs/adr/0045-a-hung-firmware-restarts.md).
static int cmd_hang(int argc, char **argv)
{
    const bool update = argc == 2 && strcmp(argv[1], "update") == 0;
    if (argc != 1 && !update) {
        printf("HANG usage: hang, or hang update\n");
        return 1;
    }
    hang_watch_hang(update);
    if (update) {
        printf("HANG the next update from the card stops before its first frame: install this "
               "same image again, and it is rolled back\n");
    } else {
        printf("HANG the event loop stops at its next pass; the watchdog restarts the board "
               "within a minute\n");
    }
    return 0;
}

// A crash for real, on this task: what the panic leaves in flash, for the next boot to put on the
// card (docs/adr/0063-the-report-of-a-crash.md).
static int cmd_crash(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    printf("CRASH writing to address 0 now -- the report is in the card's crash/ after the "
           "restart\n");
    fflush(stdout);
    usleep(RESTART_DRAIN_US);
    int *volatile nowhere = NULL;  // volatile: the compiler is not to see it coming
    *nowhere = 1;
    return 0;  // not reached
}

// --- the commands --------------------------------------------------------------------

// In the order `help` lists them, and the boot's line names them.
static const esp_console_cmd_t COMMANDS[] = {
    {
        .command = "i2c_scan",
        .help = "Probe every I2C address and compare with board_config.h",
        .func = cmd_i2c_scan,
    },
    {
        .command = "i2c_recover",
        .help = "Clock a stuck I2C slave free (up to nine SCL pulses, then STOP)",
        .func = cmd_i2c_recover,
    },
    {
        .command = "restart",
        .help = "Software reset (esp_restart): does the sensors' 3V3 drop, as with RST?",
        .func = cmd_restart,
    },
    {
        .command = "time",
        .help = "The system time (UTC and local), where it came from, and what the RTC holds",
        .func = cmd_time,
    },
    {
        .command = "time_set",
        .help = "Set the RTC and the system time to a UTC time: time_set YYYY-MM-DDTHH:MM:SSZ",
        .hint = "<YYYY-MM-DDTHH:MM:SSZ>",
        .func = cmd_time_set,
    },
    {
        .command = "rtc_stop",
        .help = "Stop the RTC, so that a boot finds no time in it (time_set or SNTP restarts it)",
        .func = cmd_rtc_stop,
    },
    {
        .command = "sd",
        .help = "The microSD card: mounted or not and why, its size and free space, the files",
        .func = cmd_sd,
    },
    {
        .command = "sd_mount",
        .help = "Mount the card now, showing ESP-IDF's SD lines if it fails",
        .func = cmd_sd_mount,
    },
    {
        .command = "sd_eject",
        .help = "Flush and close every file and unmount the card: safe to remove",
        .func = cmd_sd_eject,
    },
    {
        .command = "usb_disk",
        .help = "Lend the card to the PC as a USB disk: this port goes until the disk is ejected",
        .func = cmd_usb_disk,
    },
    {
        .command = "fw",
        .help = "The firmware in each OTA slot, which runs, and the last update from the card",
        .func = cmd_fw,
    },
    {
        .command = "rec",
        .help = "Recording: on or off, the files, rows and bytes since boot, the log file",
        .func = cmd_rec,
    },
    {
        .command = "touch",
        .help = "The touch controller: product ID, firmware, its configuration, the last events",
        .func = cmd_touch,
    },
    {
        .command = "touch_sleep",
        .help = "Put the touch controller to sleep (INT held low) until touch_wake or a reset",
        .func = cmd_touch_sleep,
    },
    {
        .command = "touch_wake",
        .help = "Wake the touch controller (INT pulsed high), or look for it again",
        .func = cmd_touch_wake,
    },
    {
        .command = "wifi",
        .help = "Wi-Fi: state, network, signal, address, reconnections, the last failure",
        .func = cmd_wifi,
    },
    {
        .command = "wifi_set",
        .help = "Keep a Wi-Fi network on the board, for the next start; asks for its password",
        .hint = "<network> [open]",
        .func = cmd_wifi_set,
    },
    {
        .command = "wifi_forget",
        .help = "Keep no Wi-Fi network: none from the next start on",
        .func = cmd_wifi_forget,
    },
    {
        .command = "vbat",
        .help = "Read the battery's divider on GPIO14 (ADC2, shared with Wi-Fi) 32 times",
        .func = cmd_vbat,
    },
    {
        .command = "mqtt",
        .help = "MQTT: session, broker, published, refused, queued, the event loop's longest call",
        .func = cmd_mqtt,
    },
    {
        .command = "mqtt_set",
        .help =
            "Keep an MQTT broker on the board, for the next start; asks for the user's password",
        .hint = "mqtt://<host>[:<port>] [<user>]",
        .func = cmd_mqtt_set,
    },
    {
        .command = "mqtt_forget",
        .help = "Keep no MQTT broker: none from the next start on",
        .func = cmd_mqtt_forget,
    },
    {
        .command = "hang",
        .help = "Stop the event loop, for the watchdog to restart the board; hang update: stop "
                "the next update from the card before its first frame",
        .func = cmd_hang,
    },
    {
        .command = "crash",
        .help = "Crash this task, for the report that the next boot puts on the card",
        .func = cmd_crash,
    },
};
#define COMMAND_COUNT (sizeof(COMMANDS) / sizeof(COMMANDS[0]))

static esp_err_t register_commands(void)
{
    esp_err_t err = esp_console_register_help_command();
    for (size_t i = 0u; err == ESP_OK && i < COMMAND_COUNT; ++i) {
        err = esp_console_cmd_register(&COMMANDS[i]);
    }
    return err;
}

hal_status_t console_start(const console_deps_t *deps)
{
    s_deps = *deps;

    esp_console_repl_t *repl = NULL;
    esp_console_repl_config_t repl_config = ESP_CONSOLE_REPL_CONFIG_DEFAULT();
    repl_config.prompt = CONSOLE_PROMPT;
    const esp_console_dev_usb_serial_jtag_config_t dev_config =
        ESP_CONSOLE_DEV_USB_SERIAL_JTAG_CONFIG_DEFAULT();

    esp_err_t err = esp_console_new_repl_usb_serial_jtag(&dev_config, &repl_config, &repl);
    if (err == ESP_OK) {
        err = register_commands();
    }
    if (err == ESP_OK) {
        err = esp_console_start_repl(repl);
    }

    const log_field_t fields[] = {
        log_str("prompt", CONSOLE_PROMPT),
        log_u64("commands", COMMAND_COUNT),  // `help` names them
        log_i64("esp_err", (int64_t)err),
    };
    port_log_write(s_deps.log, err == ESP_OK ? LOG_LEVEL_INFO : LOG_LEVEL_ERROR, "console",
                   err == ESP_OK ? "console ready on USB-Serial-JTAG" : "console failed to start",
                   fields, sizeof(fields) / sizeof(fields[0]));

    return err == ESP_OK ? HAL_OK : HAL_ERR_IO;
}
