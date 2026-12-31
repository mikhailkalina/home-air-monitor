// SPDX-License-Identifier: Apache-2.0
//
// The task that owns the card, apps/firmware_esp32/main/card_writer.c,
// compiled from where the firmware compiles it and run on a fake FreeRTOS in
// virtual time (tests/support/fake_rtos/fake_rtos.h). The recorder, the log's
// files and its ring are the real ones. The slot with its card -- in memory --
// the USB disk, the button, the firmware updater and what copies a crash's
// report are made here, as platform/esp32_t5s3/adp_sd.h, usb_disk.h,
// board_button.h, fw_update.h and crash_report.h promise them.

#include "card_writer.h"

#include <stdio.h>
#include <string.h>

#include "board_button.h"
#include "crash_report.h"
#include "domain/civil_time.h"
#include "fake_clock.h"
#include "fake_rtos.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hac_test.h"
#include "log_ring.h"
#include "log_tee.h"
#include "recording/record_limits.h"
#include "usb_disk_limits.h"

#define SECOND_MS 1000u
#define MINUTE_MS 60000u

// 2026-12-22T12:00:00Z, 14:00 in Vilnius.
#define NOON_UTC 1797940800000ull

#define SCD4X_ID 1u
#define SCD4X_CAPS ((sensor_caps_t)(SENS_CAP_CO2 | SENS_CAP_TEMPERATURE | SENS_CAP_HUMIDITY))

#define CARD_FILES_MAX 8u
#define CARD_FILE_BYTES 8192u
#define RING_SLOTS 64u
#define SAID_MAX 64u

static fake_clock_t g_clock;
static adp_sd_t g_sd;
static recorder_t g_recorder;
static log_file_t g_log_file;
static time_zone_t g_zone;
static card_writer_status_t g_status;

// --- the card ----------------------------------------------------------------

typedef struct {
    char path[PORT_FILES_PATH_MAX];
    char data[CARD_FILE_BYTES + 1u];
    size_t len;
} card_file_t;

static struct {
    bool in_slot;
    uint32_t count_free_ms;  // how long its free space takes to count
    uint32_t mount_ms;       // ... and a mount
    uint32_t counts;         // of its free space
    bool room_unknown;       // FATFS does not say
    bool full;
    bool flush_fails;    // the next one, the card still there
    bool unmount_fails;  // ... and so
    adp_sd_card_info_t info;
    card_file_t files[CARD_FILES_MAX];
    size_t file_count;
    uint32_t loud_mounts;
} g_card;

static hal_status_t card_answers(void)
{
    if (g_sd.state != ADP_SD_MOUNTED) {
        return HAL_ERR_NOT_READY;
    }
    if (!g_card.in_slot) {
        adp_sd_unmount(&g_sd, ADP_SD_LOST);
        return HAL_ERR_NOT_READY;
    }
    return HAL_OK;
}

static hal_status_t handle_answers(const port_file_t *f)
{
    const hal_status_t st = card_answers();
    return (st == HAL_OK && f->generation != g_sd.generation) ? HAL_ERR_NOT_READY : st;
}

static card_file_t *card_file(const char *path)
{
    for (size_t i = 0u; i < g_card.file_count; ++i) {
        if (strcmp(g_card.files[i].path, path) == 0) {
            return &g_card.files[i];
        }
    }
    return NULL;
}

static hal_status_t card_open_append(port_files_t *self, const char *path, port_file_t **out)
{
    (void)self;
    const hal_status_t st = card_answers();
    if (st != HAL_OK) {
        return st;
    }
    card_file_t *file = card_file(path);
    if (file == NULL) {
        HAC_CHECK(g_card.file_count < CARD_FILES_MAX);
        file = &g_card.files[g_card.file_count++];
        (void)snprintf(file->path, sizeof(file->path), "%s", path);
    }
    for (size_t i = 0u; i < ADP_SD_MAX_OPEN; ++i) {
        port_file_t *handle = &g_sd.files[i];
        if (!handle->used) {
            handle->used = true;
            handle->fd = (int)(file - g_card.files);
            handle->generation = g_sd.generation;
            *out = handle;
            return HAL_OK;
        }
    }
    return HAL_ERR_BUSY;
}

static hal_status_t card_append(port_files_t *self, port_file_t *f, const void *data, size_t len)
{
    (void)self;
    const hal_status_t st = handle_answers(f);
    if (st != HAL_OK) {
        return st;
    }
    if (g_card.full) {
        return HAL_ERR_NO_MEM;
    }
    card_file_t *file = &g_card.files[f->fd];
    HAC_CHECK(file->len + len <= CARD_FILE_BYTES);
    memcpy(file->data + file->len, data, len);
    file->len += len;
    file->data[file->len] = '\0';
    return HAL_OK;
}

static hal_status_t card_flush(port_files_t *self, port_file_t *f)
{
    (void)self;
    const hal_status_t st = handle_answers(f);
    if (st == HAL_OK && g_card.flush_fails) {
        g_card.flush_fails = false;
        return HAL_ERR_IO;
    }
    return st;
}

static hal_status_t card_close(port_files_t *self, port_file_t *f)
{
    const hal_status_t st = card_flush(self, f);  // which closing does first
    f->used = false;
    return st;
}

static hal_status_t card_list(port_files_t *self, const char *dir, port_files_visit_fn visit,
                              void *ctx)
{
    (void)self;
    const hal_status_t st = card_answers();
    const size_t n = strlen(dir);
    for (size_t i = 0u; st == HAL_OK && i < g_card.file_count; ++i) {
        const card_file_t *file = &g_card.files[i];
        if (strncmp(file->path, dir, n) == 0 && file->path[n] == '/') {
            visit(ctx, file->path + n + 1u, file->len);
        }
    }
    return st;
}

static hal_status_t card_remove(port_files_t *self, const char *path)
{
    (void)self;
    (void)path;
    return HAL_ERR_NOT_FOUND;  // the bound is test_record_files.c's
}

// What is on the card under `path`; "" for no such file.
static const char *on_card(const char *path)
{
    const card_file_t *file = card_file(path);
    return (file != NULL) ? file->data : "";
}

static size_t open_files(void)
{
    size_t n = 0u;
    for (size_t i = 0u; i < ADP_SD_MAX_OPEN; ++i) {
        n += g_sd.files[i].used ? 1u : 0u;
    }
    return n;
}

port_files_t *adp_sd_port(adp_sd_t *sd)
{
    return &sd->port;
}

hal_status_t adp_sd_mount(adp_sd_t *sd, bool quiet)
{
    if (sd->state == ADP_SD_MOUNTED) {
        return HAL_OK;
    }
    sd->mount_attempts++;
    g_card.loud_mounts += quiet ? 0u : 1u;
    if (g_card.mount_ms > 0u) {
        vTaskDelay(pdMS_TO_TICKS(g_card.mount_ms));
    }
    if (!g_card.in_slot) {
        sd->state = ADP_SD_NO_CARD;
        sd->last_mount_err = ESP_FAIL;
        return HAL_ERR_NOT_FOUND;
    }
    sd->state = ADP_SD_MOUNTED;
    sd->last_mount_err = ESP_OK;
    sd->generation++;
    sd->mounts++;
    return HAL_OK;
}

hal_status_t adp_sd_unmount(adp_sd_t *sd, adp_sd_state_t why)
{
    const bool fails = g_card.unmount_fails && sd->state == ADP_SD_MOUNTED;
    sd->state = fails ? ADP_SD_LOST : why;
    return fails ? HAL_ERR_IO : HAL_OK;
}

bool adp_sd_mounted(const adp_sd_t *sd)
{
    return sd->state == ADP_SD_MOUNTED;
}

hal_status_t adp_sd_card_info(adp_sd_t *sd, bool with_free, adp_sd_card_info_t *out)
{
    memset(out, 0, sizeof(*out));
    if (sd->state != ADP_SD_MOUNTED) {
        return HAL_ERR_NOT_READY;
    }
    *out = g_card.info;
    if (!with_free) {
        out->free_bytes = 0u;
        out->total_bytes = 0u;
        return HAL_OK;
    }
    g_card.counts++;
    out->free_known = !g_card.room_unknown;
    vTaskDelay(pdMS_TO_TICKS(g_card.count_free_ms));
    return card_answers();
}

hal_status_t adp_sd_lend(adp_sd_t *sd)
{
    if (!g_card.in_slot) {
        sd->state = ADP_SD_NO_CARD;
        return HAL_ERR_NOT_FOUND;
    }
    sd->state = ADP_SD_LENT;
    return HAL_OK;
}

hal_status_t adp_sd_lent_geometry(const adp_sd_t *sd, uint32_t *sectors, uint32_t *sector_bytes)
{
    (void)sd;
    *sectors = 1000u;
    *sector_bytes = 512u;
    return HAL_OK;
}

void adp_sd_end_lend(adp_sd_t *sd)
{
    sd->state = ADP_SD_NOT_TRIED;
}

const char *adp_sd_state_name(adp_sd_state_t state)
{
    (void)state;
    return "state";
}

// --- the log's ring --------------------------------------------------------------

static uint64_t g_ring_storage[RING_SLOTS * LOG_TEE_SLOT_BYTES / sizeof(uint64_t)];
static log_ring_t g_ring;

log_ring_t *log_tee_ring(void)
{
    return &g_ring;
}

uint32_t log_tee_take_dropped(void)
{
    return log_ring_take_dropped(&g_ring);
}

uint32_t log_tee_take_held(void)
{
    return 0u;
}

// A line logged now, by whatever task.
static void log_line(const char *text)
{
    log_ring_slot_t *slot = log_ring_reserve(&g_ring, g_clock.now_ms);
    if (slot != NULL) {
        memcpy(slot->text, text, strlen(text));
        log_ring_commit(&g_ring, slot, 'I', strlen(text));
    }
}

// --- the USB disk, the button, the updater ---------------------------------------

static struct {
    bool active;
    usb_disk_verdict_t verdict;
    uint64_t started_ms;
    uint32_t sessions;
} g_usb;

static uint32_t g_usb_told;  // times the event loop was told that the disk came or went

static void usb_disk_changed(void)
{
    HAC_CHECK_EQ_INT(card_writer_usb_disk(), g_usb.active);
    g_usb_told++;
}

static bool g_button;
static power_source_t g_source;
static fw_update_result_t g_update;
static bool g_installing;     // over the network
static uint32_t g_update_ms;  // how long the look for one takes

hal_status_t usb_disk_start(adp_sd_t *sd, uint64_t now_ms)
{
    HAC_CHECK_EQ_INT(sd->state, ADP_SD_LENT);
    g_usb.active = true;
    g_usb.verdict = USB_DISK_KEEP;
    g_usb.started_ms = now_ms;
    g_usb.sessions++;
    return HAL_OK;
}

void usb_disk_step(uint32_t timeout_ms, uint64_t now_ms)
{
    (void)now_ms;
    vTaskDelay(pdMS_TO_TICKS(timeout_ms));
}

void usb_disk_press(void)
{
    g_usb.verdict = USB_DISK_BACK_BUTTON;
}

usb_disk_verdict_t usb_disk_verdict(uint64_t now_ms)
{
    (void)now_ms;
    return g_usb.verdict;
}

void usb_disk_stop(uint64_t now_ms)
{
    (void)now_ms;
    g_usb.active = false;
}

bool usb_disk_active(void)
{
    return g_usb.active;
}

void usb_disk_stats(usb_disk_stats_t *out)
{
    memset(out, 0, sizeof(*out));
    out->sessions = g_usb.sessions;
    out->verdict = g_usb.verdict;
}

bool board_button_pressed(void)
{
    return g_button;
}

static power_source_t source(const port_power_t *self)
{
    (void)self;
    return g_source;
}

static const port_power_t g_power = {.source = source};

bool fw_update_claimed(void)
{
    return g_installing;
}

fw_update_result_t fw_update_from_card(const char *mount_point, fw_update_progress_fn progress,
                                       void *progress_ctx)
{
    (void)mount_point;
    (void)progress;
    (void)progress_ctx;
    vTaskDelay(pdMS_TO_TICKS(g_update_ms));
    return g_update;
}

static struct {
    uint32_t looks;     // for a crash's report
    uint64_t first_ms;  // ... the first of them
} g_crash;

void crash_report_to_card(port_files_t *files)
{
    HAC_CHECK(files == &g_sd.port);
    HAC_CHECK(adp_sd_mounted(&g_sd));
    if (g_crash.looks == 0u) {
        g_crash.first_ms = g_clock.now_ms;
    }
    g_crash.looks++;
}

// --- what the task logs ----------------------------------------------------------

static struct {
    port_log_t port;
    const char *lines[SAID_MAX];
    size_t count;
} g_said;

static void said_write(const port_log_t *self, log_level_t level, const char *tag, const char *msg,
                       const log_field_t *fields, size_t field_count)
{
    (void)self;
    (void)level;
    (void)tag;
    (void)fields;
    (void)field_count;
    if (g_said.count < SAID_MAX) {
        g_said.lines[g_said.count++] = msg;
    }
}

static unsigned said(const char *start)
{
    unsigned n = 0u;
    for (size_t i = 0u; i < g_said.count; ++i) {
        n += (strncmp(g_said.lines[i], start, strlen(start)) == 0) ? 1u : 0u;
    }
    return n;
}

// --- the board around it ---------------------------------------------------------

// All a boot begins with: the RAM, and what the firmware sets up in it.
static void begin(void)
{
    memset(&g_sd, 0, sizeof(g_sd));
    memset(&g_usb, 0, sizeof(g_usb));
    memset(&g_crash, 0, sizeof(g_crash));
    memset(&g_said, 0, sizeof(g_said));
    memset(&g_status, 0, sizeof(g_status));
    g_button = false;
    g_source = POWER_SOURCE_USB;
    g_update = FW_UPDATE_RESULT_NONE;
    g_update_ms = 0u;
    g_said.port.write = said_write;
    log_ring_init(&g_ring, g_ring_storage, LOG_TEE_SLOT_BYTES, RING_SLOTS);
    fake_rtos_start(&g_clock);

    g_sd.port.open_append = card_open_append;
    g_sd.port.append = card_append;
    g_sd.port.flush = card_flush;
    g_sd.port.close = card_close;
    g_sd.port.list = card_list;
    g_sd.port.remove = card_remove;

    g_zone = time_zone_eu(120);
    const recorder_config_t cfg = recorder_config_default();
    recorder_init(&g_recorder, &g_sd.port, NULL, &g_zone, &cfg);
    HAC_CHECK_EQ_INT(recorder_add_source(&g_recorder, SCD4X_ID, "scd4x", 0), HAL_OK);
    log_file_init(&g_log_file, &g_sd.port, &g_zone);
}

// The first boot since the power came, the wall clock set or not, a card in the slot or not.
static void boot(bool wall_clock, bool card)
{
    fake_rtos_lose_power();
    memset(&g_card, 0, sizeof(g_card));
    g_card.in_slot = card;
    fake_clock_init(&g_clock);
    if (wall_clock) {
        fake_clock_set_wall(&g_clock, NOON_UTC);
    }
    begin();
}

static bool try_start(bool for_a_wake)
{
    const card_writer_deps_t deps = {
        .clock = fake_clock_port(&g_clock),
        .log = &g_said.port,
        .sd = &g_sd,
        .power = &g_power,
        .recorder = &g_recorder,
        .log_file = &g_log_file,
        .usb_disk_changed = usb_disk_changed,
        .for_a_wake = for_a_wake,
    };
    return card_writer_start(&deps, 6144u, 3, 0);
}

static void start_as(bool for_a_wake)
{
    HAC_CHECK(try_start(for_a_wake));
}

static void start(void)
{
    start_as(false);
}

// A deep sleep: the RAM gone, the clock and the card not, and what was in RTC memory.
static void sleep_and_wake(bool for_a_wake)
{
    fake_rtos_stop();
    g_clock.now_ms += 5u * MINUTE_MS;
    begin();
    start_as(for_a_wake);
}

static void after(uint64_t ms)
{
    fake_rtos_run_until(g_clock.now_ms + ms);
}

static void post_reading(float co2)
{
    recorder_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.source_id = SCD4X_ID;
    ev.caps = SCD4X_CAPS;
    ev.now_ms = g_clock.now_ms;
    ev.wall_ms = g_clock.port.wall_ms(&g_clock.port);
    ev.sample.co2_ppm = measurement_ok(co2, ev.now_ms, SCD4X_ID);
    ev.sample.temperature_c = measurement_ok(22.5f, ev.now_ms, SCD4X_ID);
    ev.sample.humidity_rh = measurement_ok(45.0f, ev.now_ms, SCD4X_ID);
    card_writer_post(&ev, 1u);
}

static card_writer_facts_t facts_now(void)
{
    card_writer_facts_t f;
    card_writer_facts(&f);
    return f;
}

static hal_status_t ask(card_writer_cmd_t cmd)
{
    return card_writer_request(cmd, &g_status, 30u * SECOND_MS);
}

// --- recording ---------------------------------------------------------------------

static void readings_and_the_log_reach_the_card(void)
{
    boot(true, true);
    log_line("I (0) main: hello\n");
    start();
    after(SECOND_MS);
    post_reading(701.0f);
    after(5u * SECOND_MS);
    post_reading(702.0f);
    after(RECORD_FLUSH_INTERVAL_MS);

    const char *rows = on_card("data/2026-12-22_scd4x.csv");
    HAC_CHECK(strstr(rows, "0.000,2026-12-22T12:00:01Z") != NULL);
    HAC_CHECK(strstr(rows, ",701,") != NULL && strstr(rows, ",702,") != NULL);
    HAC_CHECK(
        strcmp(on_card("log/2026-12-22.log"), "2026-12-22T12:00:00.000Z I (0) main: hello\n") == 0);

    HAC_CHECK_EQ_INT(facts_now().recorder, RECORDER_ON);
    HAC_CHECK_EQ_INT(ask(CARD_WRITER_STATUS), HAL_OK);
    HAC_CHECK(g_status.have_card && g_status.sd_state == ADP_SD_MOUNTED);
    HAC_CHECK_EQ_U64(g_status.events_posted, 2u);
    HAC_CHECK_EQ_U64(g_status.sources[0].rows_written, 2u);
    HAC_CHECK_EQ_U64(g_status.dirs[0].files, 1u);
    fake_rtos_stop();
}

static void a_reading_that_finds_the_queue_full_is_dropped_not_waited_for(void)
{
    boot(true, true);
    start();
    after(SECOND_MS);
    const uint64_t before = g_clock.now_ms;
    for (unsigned i = 0u; i < CARD_WRITER_QUEUE_DEPTH + 4u; ++i) {
        post_reading(700.0f + (float)i);
    }
    HAC_CHECK_EQ_U64(g_clock.now_ms, before);
    HAC_CHECK_EQ_INT(ask(CARD_WRITER_STATUS), HAL_OK);
    HAC_CHECK_EQ_U64(g_status.events_posted, CARD_WRITER_QUEUE_DEPTH);
    HAC_CHECK_EQ_U64(g_status.events_dropped, 4u);
    fake_rtos_stop();
}

// The boot's lines wait for the clock and get the time they were logged at.
static void lines_from_before_the_clock_was_set_carry_their_time(void)
{
    boot(false, true);
    log_line("I (0) boot: first\n");
    start();
    after(2u * SECOND_MS);
    HAC_CHECK_EQ_U64(g_card.file_count, 0u);
    fake_clock_set_wall(&g_clock, NOON_UTC);
    after(RECORD_LOG_FLUSH_INTERVAL_MS + SECOND_MS);
    HAC_CHECK(
        strcmp(on_card("log/2026-12-22.log"), "2026-12-22T11:59:58.000Z I (0) boot: first\n") == 0);
    fake_rtos_stop();
}

// --- what card it is ------------------------------------------------------------------

#define MB (1024ull * 1024ull)

static card_facts_t the_card(void)
{
    return facts_now().card;
}

static void put_in_a_card_of(uint64_t total_mb, uint64_t free_mb)
{
    g_card.info = (adp_sd_card_info_t){.sdhc = true,
                                       .capacity_bytes = (total_mb + 32u) * MB,
                                       .total_bytes = total_mb * MB,
                                       .free_bytes = free_mb * MB};
}

// Its room is counted once the boot's own work on the card is over, and then every minute.
static void the_card_and_what_is_free_of_it(void)
{
    boot(true, true);
    put_in_a_card_of(14740u, 14543u);
    g_card.count_free_ms = 5u * SECOND_MS;  // a card that does not hold the number
    start();
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_UNKNOWN);  // the task has not run yet
    after(SECOND_MS);
    card_facts_t c = the_card();
    HAC_CHECK_EQ_INT(c.medium, CARD_MEDIUM_THERE);
    HAC_CHECK_EQ_INT(facts_now().recorder, RECORDER_WAITING);
    HAC_CHECK(strcmp(c.type, "SDHC") == 0);
    HAC_CHECK_EQ_U64(c.capacity_mb, 14772u);
    HAC_CHECK_EQ_INT(c.space, CARD_SPACE_COUNTING);
    HAC_CHECK(c.checked && c.checked_ms < SECOND_MS);
    after(CARD_WRITER_COUNT_FREE_AFTER_MS - 2u * SECOND_MS);
    HAC_CHECK_EQ_U64(g_card.counts, 0u);
    after(8u * SECOND_MS);
    c = the_card();
    HAC_CHECK_EQ_INT(c.space, CARD_SPACE_KNOWN);
    HAC_CHECK_EQ_U64(c.free_bytes, 14543u * MB);
    HAC_CHECK_EQ_U64(c.total_bytes, 14740u * MB);
    HAC_CHECK(c.checked_ms >= CARD_WRITER_COUNT_FREE_AFTER_MS);
    HAC_CHECK_EQ_INT((int)said("the card's free space"), 1);

    g_card.count_free_ms = 0u;
    g_card.info.free_bytes = 14500u * MB;
    after(CARD_WRITER_COUNT_FREE_INTERVAL_MS + SECOND_MS);
    HAC_CHECK_EQ_U64(the_card().free_bytes, 14500u * MB);
    HAC_CHECK_EQ_U64(g_card.counts, 2u);
    HAC_CHECK_EQ_INT((int)said("the card's free space"), 1);
    HAC_CHECK_EQ_INT(ask(CARD_WRITER_STATUS), HAL_OK);
    HAC_CHECK(strcmp(g_status.card_type, "SDHC") == 0);

    // Given up, it says no more than that; back again, it is counted anew.
    HAC_CHECK_EQ_INT(ask(CARD_WRITER_EJECT), HAL_OK);
    after(SECOND_MS);
    c = the_card();
    HAC_CHECK_EQ_INT(c.medium, CARD_MEDIUM_EJECTED);
    HAC_CHECK(c.type == NULL && c.space == CARD_SPACE_COUNTING && c.free_bytes == 0u);
    HAC_CHECK_EQ_INT(ask(CARD_WRITER_MOUNT), HAL_OK);
    after(SECOND_MS);
    HAC_CHECK(the_card().type != NULL && the_card().space == CARD_SPACE_COUNTING);
    HAC_CHECK_EQ_U64(the_card().mounts, c.mounts + 1u);
    after(CARD_WRITER_COUNT_FREE_AFTER_MS);
    HAC_CHECK_EQ_INT(the_card().space, CARD_SPACE_KNOWN);
    fake_rtos_stop();
}

// It is asked again a minute later all the same.
static void a_room_that_is_not_to_be_had_is_not_counted_for_ever(void)
{
    boot(true, true);
    put_in_a_card_of(14740u, 14543u);
    g_card.room_unknown = true;
    start();
    after(CARD_WRITER_COUNT_FREE_AFTER_MS + SECOND_MS);
    HAC_CHECK_EQ_INT(the_card().space, CARD_SPACE_UNKNOWN);
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_THERE);
    g_card.room_unknown = false;
    after(CARD_WRITER_COUNT_FREE_INTERVAL_MS);
    HAC_CHECK_EQ_INT(the_card().space, CARD_SPACE_KNOWN);
    fake_rtos_stop();
}

static void the_cards_type_is_by_its_size(void)
{
    static const struct {
        bool sdhc;
        uint64_t mb;
        const char *type;
    } k_cards[] = {
        {false, 968u, "SDSC"},  {true, 3780u, "SDHC"},   {true, 32768u, "SDHC"},
        {true, 32769u, "SDXC"}, {true, 121942u, "SDXC"},
    };
    for (size_t i = 0u; i < sizeof(k_cards) / sizeof(k_cards[0]); ++i) {
        boot(true, true);
        g_card.info =
            (adp_sd_card_info_t){.sdhc = k_cards[i].sdhc, .capacity_bytes = k_cards[i].mb * MB};
        start();
        after(SECOND_MS);
        HAC_CHECK(strcmp(the_card().type, k_cards[i].type) == 0);
        fake_rtos_stop();
    }
}

// --- the card coming and going -------------------------------------------------------

static void a_card_put_in_later_is_found_within_a_minute(void)
{
    boot(true, false);
    log_line("I (0) main: kept in the ring\n");
    start();
    after(10u * MINUTE_MS);
    post_reading(700.0f);
    after(SECOND_MS);
    HAC_CHECK_EQ_INT((int)said("no card"), 1);
    HAC_CHECK_EQ_U64(g_sd.mount_attempts, 11u);
    HAC_CHECK_EQ_U64(g_card.loud_mounts, 0u);
    HAC_CHECK_EQ_INT(facts_now().recorder, RECORDER_NO_MEDIUM);
    HAC_CHECK_EQ_INT(facts_now().card.medium, CARD_MEDIUM_NONE);

    g_card.in_slot = true;
    after(MINUTE_MS);
    post_reading(800.0f);
    after(RECORD_FLUSH_INTERVAL_MS + SECOND_MS);
    HAC_CHECK_EQ_INT((int)said("card mounted"), 1);
    HAC_CHECK(strstr(on_card("log/2026-12-22.log"), "kept in the ring") != NULL);
    HAC_CHECK(strstr(on_card("data/2026-12-22_scd4x.csv"), ",800,") != NULL);
    fake_rtos_stop();
}

static void a_card_pulled_out_is_noticed_and_used_again(void)
{
    boot(true, true);
    start();
    after(SECOND_MS);
    post_reading(700.0f);
    after(RECORD_FLUSH_INTERVAL_MS + SECOND_MS);
    HAC_CHECK_EQ_U64(open_files(), 1u);

    g_card.in_slot = false;
    post_reading(701.0f);
    after(RECORD_FLUSH_INTERVAL_MS + SECOND_MS);
    HAC_CHECK_EQ_INT((int)said("the card stopped answering"), 1);
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_LOST);
    HAC_CHECK_EQ_U64(open_files(), 0u);

    g_card.in_slot = true;
    after(MINUTE_MS);
    post_reading(702.0f);
    after(RECORD_FLUSH_INTERVAL_MS + SECOND_MS);
    HAC_CHECK_EQ_INT((int)said("card mounted"), 2);
    HAC_CHECK(strstr(on_card("data/2026-12-22_scd4x_2.csv"), ",702,") != NULL);
    fake_rtos_stop();
}

static void an_ejected_card_stays_out_until_asked_for(void)
{
    boot(true, true);
    start();
    after(SECOND_MS);
    post_reading(700.0f);
    after(SECOND_MS);
    HAC_CHECK_EQ_INT(ask(CARD_WRITER_EJECT), HAL_OK);
    HAC_CHECK_EQ_INT(g_status.result, HAL_OK);
    HAC_CHECK(strstr(on_card("data/2026-12-22_scd4x.csv"), ",700,") != NULL);
    HAC_CHECK_EQ_U64(open_files(), 0u);
    after(10u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_sd.state, ADP_SD_EJECTED);

    HAC_CHECK_EQ_INT(ask(CARD_WRITER_MOUNT), HAL_OK);
    HAC_CHECK_EQ_INT(g_status.result, HAL_OK);
    HAC_CHECK_EQ_INT(g_status.sd_state, ADP_SD_MOUNTED);
    HAC_CHECK_EQ_U64(g_card.loud_mounts, 1u);

    // Asked for with an empty slot: no card, and looked for again on its own.
    HAC_CHECK_EQ_INT(ask(CARD_WRITER_EJECT), HAL_OK);
    g_card.in_slot = false;
    HAC_CHECK_EQ_INT(ask(CARD_WRITER_MOUNT), HAL_OK);
    HAC_CHECK_EQ_INT(g_status.result, HAL_ERR_NOT_FOUND);
    g_card.in_slot = true;
    after(MINUTE_MS + SECOND_MS);
    HAC_CHECK_EQ_INT(g_sd.state, ADP_SD_MOUNTED);
    fake_rtos_stop();
}

// With nothing to write, the minute's count is what finds out.
static void a_card_pulled_out_of_a_quiet_device_is_noticed_too(void)
{
    boot(true, true);
    start();
    after(CARD_WRITER_COUNT_FREE_AFTER_MS + SECOND_MS);
    g_card.in_slot = false;
    after(CARD_WRITER_COUNT_FREE_INTERVAL_MS + SECOND_MS);
    HAC_CHECK_EQ_INT((int)said("the card stopped answering"), 1);
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_LOST);
    HAC_CHECK(the_card().type == NULL);
    fake_rtos_stop();
}

// The device's own looks do not make a loss less of one; somebody's says what it found.
static void a_lost_card_is_lost_until_somebody_looks(void)
{
    boot(true, true);
    start();
    after(5u * MINUTE_MS);
    post_reading(700.0f);
    after(SECOND_MS);
    g_card.in_slot = false;
    after(5u * MINUTE_MS);
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_LOST);
    HAC_CHECK_EQ_INT((int)said("the card stopped answering"), 1);
    HAC_CHECK_EQ_U64(open_files(), 0u);  // long since the last mount, and closed all the same
    HAC_CHECK(g_sd.mount_attempts >= 5u);
    HAC_CHECK(card_writer_ask(CARD_WORK_MOUNT));
    after(SECOND_MS);
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_NONE);
    after(5u * MINUTE_MS);
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_NONE);
    g_card.in_slot = true;
    after(MINUTE_MS + SECOND_MS);
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_THERE);
    fake_rtos_stop();
}

// A full card's state is not the next one's, and the new one is not left alone for it.
static void what_a_full_card_did_is_not_said_of_the_next(void)
{
    boot(true, true);
    start();
    after(SECOND_MS);
    g_card.full = true;
    post_reading(700.0f);
    after(RECORD_FLUSH_INTERVAL_MS + SECOND_MS);
    HAC_CHECK_EQ_INT(facts_now().recorder, RECORDER_FULL);

    HAC_CHECK_EQ_INT(ask(CARD_WRITER_EJECT), HAL_OK);
    HAC_CHECK_EQ_INT(g_status.result, HAL_OK);
    g_card.full = false;
    HAC_CHECK_EQ_INT(ask(CARD_WRITER_MOUNT), HAL_OK);
    HAC_CHECK_EQ_INT(facts_now().recorder, RECORDER_WAITING);
    post_reading(701.0f);
    after(SECOND_MS);
    HAC_CHECK_EQ_INT(facts_now().recorder, RECORDER_ON);
    fake_rtos_stop();
}

// --- what somebody asks at the screen (docs/adr/0064) -----------------------------------

static void a_card_is_ejected_at_the_screen(void)
{
    boot(true, true);
    start();
    after(SECOND_MS);
    post_reading(700.0f);
    log_line("I (0) main: the last line\n");
    const uint64_t asked_ms = g_clock.now_ms;
    HAC_CHECK(card_writer_ask(CARD_WORK_EJECT));
    HAC_CHECK_EQ_U64(g_clock.now_ms, asked_ms);
    HAC_CHECK_EQ_INT(the_card().work, CARD_WORK_EJECT);
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_THERE);
    HAC_CHECK(card_writer_busy());
    HAC_CHECK(!card_writer_ask(CARD_WORK_EJECT) && !card_writer_ask(CARD_WORK_MOUNT));

    after(SECOND_MS);
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_EJECTED);
    HAC_CHECK_EQ_INT(the_card().work, CARD_WORK_NONE);
    HAC_CHECK(!the_card().eject_failed && !card_writer_busy());
    HAC_CHECK_EQ_U64(open_files(), 0u);
    HAC_CHECK(strstr(on_card("data/2026-12-22_scd4x.csv"), ",700,") != NULL);
    HAC_CHECK(strstr(on_card("log/2026-12-22.log"), "the last line") != NULL);
    HAC_CHECK_EQ_INT((int)said("asked at the screen"), 1);
    after(10u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_sd.state, ADP_SD_EJECTED);

    // The console's answer after it is the console's own.
    HAC_CHECK_EQ_INT(ask(CARD_WRITER_STATUS), HAL_OK);

    HAC_CHECK(card_writer_ask(CARD_WORK_MOUNT));
    HAC_CHECK_EQ_INT(the_card().work, CARD_WORK_MOUNT);
    after(SECOND_MS);
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_THERE);
    HAC_CHECK_EQ_INT(the_card().work, CARD_WORK_NONE);
    HAC_CHECK_EQ_U64(g_card.loud_mounts, 0u);
    HAC_CHECK(!card_writer_ask(CARD_WORK_NONE));
    fake_rtos_stop();
}

// Asked while the card's task is in the middle of something else: it says so until it is done.
static void what_is_asked_during_a_count_is_said_until_it_is_done(void)
{
    boot(true, true);
    g_card.count_free_ms = 5u * SECOND_MS;
    start();
    after(CARD_WRITER_COUNT_FREE_AFTER_MS + 2u * SECOND_MS);
    HAC_CHECK_EQ_U64(g_card.counts, 1u);
    HAC_CHECK_EQ_INT(the_card().space, CARD_SPACE_COUNTING);
    HAC_CHECK(card_writer_ask(CARD_WORK_EJECT));
    unsigned passes = 0u;
    for (; passes < 100u && the_card().medium != CARD_MEDIUM_EJECTED; ++passes) {
        HAC_CHECK_EQ_INT(the_card().work, CARD_WORK_EJECT);
        after(100u);
    }
    HAC_CHECK(passes > 10u && passes < 100u);
    HAC_CHECK_EQ_INT(the_card().work, CARD_WORK_NONE);
    fake_rtos_stop();
}

// Rows that did not reach the card: it is still there, is used on, and may be asked again.
static void an_ejection_that_fails_leaves_the_card_in_use(void)
{
    boot(true, true);
    start();
    after(SECOND_MS);
    post_reading(700.0f);
    after(SECOND_MS);
    g_card.flush_fails = true;
    HAC_CHECK(card_writer_ask(CARD_WORK_EJECT));
    after(SECOND_MS);
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_THERE);
    HAC_CHECK(the_card().eject_failed);
    HAC_CHECK_EQ_INT(the_card().work, CARD_WORK_NONE);
    HAC_CHECK(adp_sd_mounted(&g_sd));

    HAC_CHECK(card_writer_ask(CARD_WORK_EJECT));
    after(SECOND_MS);
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_EJECTED);
    HAC_CHECK(!the_card().eject_failed);
    fake_rtos_stop();
}

// Nothing says that it may be removed, and it is looked for again as one that was lost.
static void a_card_that_cannot_be_unmounted_is_not_said_to_be(void)
{
    boot(true, true);
    start();
    after(SECOND_MS);
    g_card.unmount_fails = true;
    HAC_CHECK_EQ_INT(ask(CARD_WRITER_EJECT), HAL_OK);
    HAC_CHECK_EQ_INT(g_status.result, HAL_ERR_IO);
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_LOST);
    HAC_CHECK(the_card().eject_failed);
    g_card.unmount_fails = false;
    after(MINUTE_MS + SECOND_MS);
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_THERE);
    HAC_CHECK(!the_card().eject_failed);
    fake_rtos_stop();
}

// Its last rows are lost whether it stays or goes.
static void a_card_that_fills_up_at_the_last_row_is_ejected(void)
{
    boot(true, true);
    start();
    after(SECOND_MS);
    post_reading(700.0f);
    after(SECOND_MS);
    g_card.full = true;
    HAC_CHECK(card_writer_ask(CARD_WORK_EJECT));
    after(SECOND_MS);
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_EJECTED);
    fake_rtos_stop();
}

static void a_lent_card_is_nobodys_to_ask_for(void)
{
    boot(true, true);
    start();
    after(SECOND_MS);
    HAC_CHECK_EQ_INT(ask(CARD_WRITER_LEND), HAL_OK);
    after(SECOND_MS);
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_LENT);
    HAC_CHECK(card_writer_ask(CARD_WORK_EJECT));
    after(SECOND_MS);
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_LENT);
    HAC_CHECK_EQ_INT(the_card().work, CARD_WORK_NONE);
    HAC_CHECK(g_usb.active);
    fake_rtos_stop();
}

// --- the console's requests ------------------------------------------------------------

// The free space of a card is counted for longer than the first request waits;
// its answer comes while the second waits for its own.
static void a_late_answer_is_not_taken_for_the_next_requests(void)
{
    boot(true, true);
    g_card.count_free_ms = 3u * SECOND_MS;
    start();
    after(SECOND_MS);

    static card_writer_status_t first;
    static card_writer_status_t second;
    const uint64_t asked = g_clock.now_ms;
    HAC_CHECK_EQ_INT(card_writer_request(CARD_WRITER_SPACE, &first, SECOND_MS), HAL_ERR_TIMEOUT);
    HAC_CHECK(!first.have_card);
    HAC_CHECK_EQ_U64(g_clock.now_ms, asked + SECOND_MS);

    HAC_CHECK_EQ_INT(card_writer_request(CARD_WRITER_SPACE, &second, 10u * SECOND_MS), HAL_OK);
    HAC_CHECK(first.have_card);
    HAC_CHECK(second.have_card && second.card.free_known);
    HAC_CHECK(g_clock.now_ms >= asked + 6u * SECOND_MS);

    // A late answer is not a reason to wait longer than asked, either.
    HAC_CHECK_EQ_INT(card_writer_request(CARD_WRITER_SPACE, &first, SECOND_MS), HAL_ERR_TIMEOUT);
    const uint64_t again = g_clock.now_ms;
    HAC_CHECK_EQ_INT(card_writer_request(CARD_WRITER_SPACE, &second, 4u * SECOND_MS),
                     HAL_ERR_TIMEOUT);
    HAC_CHECK_EQ_U64(g_clock.now_ms, again + 4u * SECOND_MS);
    fake_rtos_stop();
}

// --- the card as a USB disk (docs/adr/0036) ------------------------------------------------

static void a_card_lent_to_usb_comes_back(void)
{
    boot(true, true);
    start();
    after(SECOND_MS);
    post_reading(700.0f);
    after(SECOND_MS);
    HAC_CHECK_EQ_INT(ask(CARD_WRITER_LEND), HAL_OK);
    HAC_CHECK_EQ_INT(g_status.result, HAL_OK);
    HAC_CHECK_EQ_U64(open_files(), 0u);
    HAC_CHECK(!g_usb.active);  // the console's answer goes out first
    const uint64_t lent_ms = g_clock.now_ms;
    after(SECOND_MS);
    HAC_CHECK(g_usb.active);
    HAC_CHECK(g_usb.started_ms >= lent_ms + USB_DISK_SWITCH_DELAY_MS);

    // Nothing else has the card meanwhile.
    const card_writer_cmd_t refused[] = {CARD_WRITER_MOUNT, CARD_WRITER_EJECT, CARD_WRITER_LEND};
    for (size_t i = 0u; i < sizeof(refused) / sizeof(refused[0]); ++i) {
        HAC_CHECK_EQ_INT(ask(refused[i]), HAL_OK);
        HAC_CHECK_EQ_INT(g_status.result, HAL_ERR_BUSY);
    }
    post_reading(701.0f);
    after(5u * MINUTE_MS);
    HAC_CHECK(g_usb.active && g_sd.state == ADP_SD_LENT);

    g_usb.verdict = USB_DISK_BACK_EJECTED;
    after(SECOND_MS);
    HAC_CHECK(!g_usb.active);
    HAC_CHECK_EQ_INT(g_sd.state, ADP_SD_MOUNTED);
    post_reading(702.0f);
    after(RECORD_FLUSH_INTERVAL_MS + SECOND_MS);
    HAC_CHECK(strstr(on_card("data/2026-12-22_scd4x_2.csv"), ",702,") != NULL);
    HAC_CHECK(strstr(on_card("data/2026-12-22_scd4x_2.csv"), ",701,") == NULL);
    fake_rtos_stop();
}

static void the_button_held_lends_the_card_and_a_press_ends_it(void)
{
    boot(true, true);
    start();
    after(SECOND_MS);
    g_usb_told = 0u;
    g_button = true;
    after(SECOND_MS);
    HAC_CHECK_EQ_INT(g_sd.state, ADP_SD_MOUNTED);  // a press is not a hold
    HAC_CHECK(!card_writer_usb_disk());
    after(USB_DISK_BUTTON_HOLD_MS + SECOND_MS);
    HAC_CHECK(g_usb.active);  // and holding on does not end it
    HAC_CHECK(card_writer_usb_disk());
    HAC_CHECK_EQ_INT(g_usb_told, 1);
    g_button = false;
    after(SECOND_MS);
    HAC_CHECK(g_usb.active);
    g_button = true;
    after(SECOND_MS);
    HAC_CHECK(!g_usb.active);
    HAC_CHECK(!card_writer_usb_disk());
    HAC_CHECK_EQ_INT(g_usb_told, 2);
    HAC_CHECK_EQ_INT(g_sd.state, ADP_SD_MOUNTED);
    HAC_CHECK_EQ_U64(g_usb.sessions, 1u);
    fake_rtos_stop();
}

// The restart at its end would pull the disk out.
static void while_a_firmware_comes_over_the_network_the_card_is_lent_to_nobody(void)
{
    boot(true, true);
    start();
    g_installing = true;
    after(SECOND_MS);
    HAC_CHECK_EQ_INT(ask(CARD_WRITER_LEND), HAL_OK);
    HAC_CHECK_EQ_INT(g_status.result, HAL_ERR_BUSY);
    g_button = true;
    after(USB_DISK_BUTTON_HOLD_MS + SECOND_MS);
    HAC_CHECK_EQ_INT(g_sd.state, ADP_SD_MOUNTED);
    HAC_CHECK(!card_writer_busy());

    // And it goes on recording.
    post_reading(703.0f);
    after(RECORD_FLUSH_INTERVAL_MS + SECOND_MS);
    HAC_CHECK(strstr(on_card("data/2026-12-22_scd4x.csv"), ",703,") != NULL);
    g_installing = false;
    HAC_CHECK_EQ_INT(ask(CARD_WRITER_LEND), HAL_OK);
    HAC_CHECK_EQ_INT(g_status.result, HAL_OK);
    fake_rtos_stop();
}

// Nobody is at the other end of the cable, and the card would be away for the half minute
// that a host is waited for, the board awake with it.
static void on_a_battery_the_button_held_lends_the_card_to_nobody(void)
{
    boot(true, true);
    start();
    g_source = POWER_SOURCE_BATTERY;
    after(SECOND_MS);
    g_button = true;
    after(USB_DISK_BUTTON_HOLD_MS + 5u * SECOND_MS);
    HAC_CHECK_EQ_INT(g_sd.state, ADP_SD_MOUNTED);
    HAC_CHECK(!card_writer_busy());
    HAC_CHECK_EQ_INT(said("USB is out: the button lends the card to nobody"), 1);

    // A board that cannot tell has to believe whoever holds the button.
    g_button = false;
    g_source = POWER_SOURCE_UNKNOWN;
    after(SECOND_MS);
    g_button = true;
    after(USB_DISK_BUTTON_HOLD_MS + SECOND_MS);
    HAC_CHECK(g_usb.active);
    fake_rtos_stop();
}

// --- firmware from the card (docs/adr/0037) --------------------------------------------------

static void an_installed_update_leaves_its_lines_on_the_card_and_restarts(void)
{
    boot(false, true);
    log_line("I (0) fw_update: installed\n");
    g_update = FW_UPDATE_RESULT_INSTALLED;
    start();
    after(SECOND_MS);
    HAC_CHECK(fake_rtos_restarted());
    HAC_CHECK_EQ_INT(g_sd.state, ADP_SD_EJECTED);
    HAC_CHECK_EQ_U64(open_files(), 0u);
    HAC_CHECK(strstr(on_card("log/undated-0001.log"), "fw_update: installed\n") != NULL);
    HAC_CHECK_EQ_INT(g_crash.looks, 0);  // the updated firmware's to copy
    fake_rtos_stop();
}

// --- a crash's report (docs/adr/0063) ----------------------------------------------------

static void a_card_is_looked_at_for_firmware_and_then_for_a_crashs_report(void)
{
    boot(true, false);
    start();
    after(5u * SECOND_MS);
    HAC_CHECK_EQ_INT(g_crash.looks, 0);

    g_card.in_slot = true;
    g_update_ms = 2u * SECOND_MS;
    const uint64_t asked_ms = g_clock.now_ms;
    HAC_CHECK_EQ_INT(ask(CARD_WRITER_MOUNT), HAL_OK);
    HAC_CHECK_EQ_INT(g_crash.looks, 1);
    HAC_CHECK(g_crash.first_ms >= asked_ms + g_update_ms);

    // Every card that comes, and not once more for one that stays.
    after(5u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_crash.looks, 1);
    HAC_CHECK_EQ_INT(ask(CARD_WRITER_EJECT), HAL_OK);
    HAC_CHECK_EQ_INT(ask(CARD_WRITER_MOUNT), HAL_OK);
    HAC_CHECK_EQ_INT(g_crash.looks, 2);
    fake_rtos_stop();
}

// A wake has a second or so, and a crash's own restart is none.
static void a_batterys_wake_leaves_a_crashs_report_where_it_is(void)
{
    boot(true, true);
    start();
    after(SECOND_MS);
    HAC_CHECK_EQ_INT(g_crash.looks, 1);
    HAC_CHECK(card_writer_put_away());
    sleep_and_wake(true);
    post_reading(700.0f);
    HAC_CHECK(card_writer_put_away());
    HAC_CHECK_EQ_INT(g_sd.mount_attempts, 1);
    HAC_CHECK_EQ_INT(g_crash.looks, 0);
    fake_rtos_stop();
}

// --- a battery's deep sleep (docs/adr/0053) ----------------------------------------------

#define TODAYS_ROWS "data/2026-12-22_scd4x.csv"
#define TODAYS_LOG "log/2026-12-22.log"

static unsigned count_of(const char *text, const char *what)
{
    unsigned n = 0u;
    for (const char *at = strstr(text, what); at != NULL; at = strstr(at + 1, what)) {
        n++;
    }
    return n;
}

static void before_a_deep_sleep_the_card_has_everything_and_is_let_go(void)
{
    boot(true, true);
    start();
    after(SECOND_MS);
    HAC_CHECK(!card_writer_busy());
    post_reading(701.0f);
    log_line("I (0) battery_rest: to deep sleep\n");
    HAC_CHECK(card_writer_put_away());
    HAC_CHECK(strstr(on_card(TODAYS_ROWS), ",701,") != NULL);
    HAC_CHECK(strstr(on_card(TODAYS_LOG), "to deep sleep") != NULL);
    HAC_CHECK_EQ_U64(open_files(), 0u);
    HAC_CHECK(!adp_sd_mounted(&g_sd));
    after(5u * MINUTE_MS);  // should the sleep not come, the card stays let go
    HAC_CHECK(!adp_sd_mounted(&g_sd));
    fake_rtos_stop();
}

static void a_wake_touches_the_card_once_and_goes_on_in_its_files(void)
{
    boot(true, true);
    start();
    after(SECOND_MS);
    post_reading(700.0f);
    HAC_CHECK(card_writer_put_away());
    for (unsigned i = 1u; i <= 3u; ++i) {
        sleep_and_wake(true);
        log_line("I (0) main: awake\n");
        after(SECOND_MS);
        post_reading(700.0f + (float)i);
        after(5u * SECOND_MS);
        HAC_CHECK_EQ_INT(g_sd.state, ADP_SD_NOT_TRIED);
        HAC_CHECK(!card_writer_busy());
        HAC_CHECK(card_writer_put_away());
        HAC_CHECK_EQ_INT(g_sd.mount_attempts, 1);
        HAC_CHECK(!adp_sd_mounted(&g_sd));
    }
    HAC_CHECK_EQ_U64(g_card.file_count, 2u);
    HAC_CHECK(strstr(on_card(TODAYS_ROWS), ",700,") != NULL);
    HAC_CHECK(strstr(on_card(TODAYS_ROWS), ",703,") != NULL);
    HAC_CHECK_EQ_INT(count_of(on_card(TODAYS_ROWS), "t_offset_s"), 1);
    HAC_CHECK_EQ_INT(count_of(on_card(TODAYS_LOG), "awake"), 3);

    // The button's boot, or USB's: the card is there at once, the files the same.
    sleep_and_wake(false);
    after(SECOND_MS);
    HAC_CHECK(adp_sd_mounted(&g_sd));
    post_reading(704.0f);
    after(RECORD_FLUSH_INTERVAL_MS + SECOND_MS);
    HAC_CHECK(strstr(on_card(TODAYS_ROWS), ",704,") != NULL);
    HAC_CHECK_EQ_U64(g_card.file_count, 2u);
    fake_rtos_stop();
}

// A boot that never put the card away leaves nothing to go on with: its last row may be
// cut short.
static void after_a_reset_the_next_file_starts(void)
{
    boot(true, true);
    start();
    after(SECOND_MS);
    post_reading(700.0f);
    after(RECORD_FLUSH_INTERVAL_MS + SECOND_MS);
    sleep_and_wake(false);
    after(SECOND_MS);
    post_reading(701.0f);
    HAC_CHECK(card_writer_put_away());
    HAC_CHECK(strstr(on_card(TODAYS_ROWS), ",701,") == NULL);
    HAC_CHECK(strstr(on_card("data/2026-12-22_scd4x_2.csv"), ",701,") != NULL);
    fake_rtos_stop();
}

// The last look's word stands until the next, through the sleep and before the task has begun: a
// wake has it to draw, and the unmount before a sleep is nobody's ejection.
static void what_is_known_of_the_card_outlives_a_sleep(void)
{
    boot(true, true);
    put_in_a_card_of(14740u, 9830u);
    start();
    after(CARD_WRITER_COUNT_FREE_AFTER_MS + SECOND_MS);
    post_reading(700.0f);
    HAC_CHECK(card_writer_put_away());
    const uint32_t mounts = the_card().mounts;
    for (unsigned i = 1u; i <= 3u; ++i) {
        const uint64_t was_ms = the_card().checked_ms;
        fake_rtos_stop();
        g_clock.now_ms += 5u * MINUTE_MS;
        begin();
        HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_THERE);
        start_as(true);
        after(SECOND_MS);
        HAC_CHECK_EQ_INT(facts_now().recorder, RECORDER_ON);
        HAC_CHECK_EQ_U64(the_card().free_bytes, (9830u - (i - 1u)) * MB);
        HAC_CHECK(strcmp(the_card().type, "SDHC") == 0);
        g_card.info.free_bytes = (9830u - i) * MB;
        post_reading(700.0f + (float)i);
        HAC_CHECK(card_writer_put_away());
        HAC_CHECK_EQ_U64(the_card().free_bytes, (9830u - i) * MB);
        HAC_CHECK(the_card().checked_ms > was_ms);
    }
    // Somebody's boot looks at once, and has no moment without the number.
    sleep_and_wake(false);
    g_card.info.free_bytes = 5000u * MB;
    after(SECOND_MS);
    HAC_CHECK_EQ_U64(the_card().free_bytes, 5000u * MB);
    HAC_CHECK_EQ_U64(the_card().mounts, mounts);
    HAC_CHECK_EQ_INT((int)said("the card's free space"), 0);
    fake_rtos_stop();

    // After any other reset nothing is known.
    fake_rtos_lose_power();
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_UNKNOWN);
}

// The first count of a card may take seconds, which a wake does not have.
static void a_wake_does_not_begin_to_count(void)
{
    boot(true, true);
    g_card.count_free_ms = 5u * SECOND_MS;
    start();
    after(SECOND_MS);
    HAC_CHECK(card_writer_put_away());
    sleep_and_wake(true);
    post_reading(700.0f);
    HAC_CHECK(card_writer_put_away());
    HAC_CHECK_EQ_U64(g_card.counts, 0u);
    HAC_CHECK_EQ_INT(the_card().space, CARD_SPACE_COUNTING);
    fake_rtos_stop();
}

// A sleep is nobody's leave to use it again: not a wake, nor a boot that the button or USB makes.
static void an_ejected_card_stays_out_through_a_sleep(void)
{
    boot(true, true);
    start();
    after(SECOND_MS);
    HAC_CHECK(card_writer_ask(CARD_WORK_EJECT));
    after(SECOND_MS);
    HAC_CHECK(card_writer_put_away());
    for (unsigned i = 0u; i < 30u; ++i) {
        sleep_and_wake(true);
        post_reading(700.0f);
        HAC_CHECK(card_writer_put_away());
        HAC_CHECK_EQ_INT(g_sd.mount_attempts, 0);
        HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_EJECTED);
    }
    sleep_and_wake(false);
    after(5u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_sd.mount_attempts, 0);
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_EJECTED);

    HAC_CHECK(card_writer_ask(CARD_WORK_MOUNT));
    after(SECOND_MS);
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_THERE);
    HAC_CHECK(card_writer_put_away());
    sleep_and_wake(true);
    post_reading(701.0f);
    HAC_CHECK(card_writer_put_away());
    HAC_CHECK(strstr(on_card(TODAYS_ROWS), ",701,") != NULL);
    fake_rtos_stop();
}

// A card that comes, or goes, between two wakes is said to by the one that finds it so.
static void a_wake_finds_a_card_come_or_gone(void)
{
    boot(true, false);
    start();
    after(SECOND_MS);
    HAC_CHECK(card_writer_put_away());
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_NONE);
    g_card.in_slot = true;
    put_in_a_card_of(14740u, 9830u);
    for (unsigned i = 0u; i < 13u; ++i) {
        sleep_and_wake(true);
        post_reading(700.0f);
        HAC_CHECK(card_writer_put_away());
    }
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_THERE);
    HAC_CHECK(strcmp(the_card().type, "SDHC") == 0);
    HAC_CHECK_EQ_INT(facts_now().recorder, RECORDER_ON);

    g_card.in_slot = false;
    sleep_and_wake(true);
    post_reading(701.0f);
    HAC_CHECK(card_writer_put_away());
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_LOST);
    HAC_CHECK(the_card().type == NULL);
    HAC_CHECK_EQ_INT(facts_now().recorder, RECORDER_NO_MEDIUM);
    fake_rtos_stop();
}

// An update being installed is the first mount's; its restart is not to be cut short.
static void the_first_look_at_the_card_and_a_lent_one_keep_the_board_awake(void)
{
    boot(true, true);
    g_card.mount_ms = SECOND_MS;
    start();
    HAC_CHECK(card_writer_busy());
    after(SECOND_MS / 2u);
    HAC_CHECK(card_writer_busy());
    after(SECOND_MS);
    HAC_CHECK(!card_writer_busy());

    // A card put in later may bring one too.
    g_card.mount_ms = 0u;
    HAC_CHECK_EQ_INT(ask(CARD_WRITER_EJECT), HAL_OK);
    g_update_ms = 10u * SECOND_MS;
    HAC_CHECK_EQ_INT(card_writer_request(CARD_WRITER_MOUNT, &g_status, SECOND_MS), HAL_ERR_TIMEOUT);
    HAC_CHECK(card_writer_busy());
    after(10u * SECOND_MS);
    HAC_CHECK(!card_writer_busy());
    g_update_ms = 0u;

    HAC_CHECK_EQ_INT(ask(CARD_WRITER_LEND), HAL_OK);
    HAC_CHECK(card_writer_busy());
    after(MINUTE_MS);
    HAC_CHECK(card_writer_busy());
    g_usb.verdict = USB_DISK_BACK_EJECTED;
    after(SECOND_MS);
    HAC_CHECK(!card_writer_busy());
    g_card.in_slot = false;
    HAC_CHECK_EQ_INT(ask(CARD_WRITER_LEND), HAL_OK);
    HAC_CHECK_EQ_INT(g_status.result, HAL_ERR_NOT_FOUND);
    HAC_CHECK(!card_writer_busy());
    fake_rtos_stop();
}

// The number of the undated files is a boot's, and a deep sleep's boots are one.
static void without_the_clock_a_wake_goes_on_in_the_undated_files(void)
{
    boot(false, true);
    start();
    after(SECOND_MS);
    log_line("I (0) main: awake\n");
    HAC_CHECK(card_writer_put_away());
    for (unsigned i = 0u; i < 2u; ++i) {
        sleep_and_wake(true);
        log_line("I (0) main: awake\n");
        HAC_CHECK(card_writer_put_away());
    }
    HAC_CHECK_EQ_INT(count_of(on_card("log/undated-0001.log"), "awake"), 3);

    // Not after a boot that ended without a word.
    sleep_and_wake(true);
    sleep_and_wake(true);
    log_line("I (0) main: awake\n");
    HAC_CHECK(card_writer_put_away());
    HAC_CHECK_EQ_INT(count_of(on_card("log/undated-0001.log"), "awake"), 3);
    HAC_CHECK_EQ_INT(count_of(on_card("log/undated-0002.log"), "awake"), 1);
    fake_rtos_stop();
}

static void a_card_that_does_not_answer_holds_the_sleep_up_for_so_long(void)
{
    boot(true, true);
    start_as(true);
    after(SECOND_MS);
    post_reading(700.0f);
    g_card.mount_ms = MINUTE_MS;
    const uint64_t asked_ms = g_clock.now_ms;
    HAC_CHECK(!card_writer_put_away());
    HAC_CHECK(g_clock.now_ms - asked_ms <= CARD_WRITER_PUT_AWAY_MS);
    fake_rtos_stop();
}

// Without the card's task, and that must not keep the rest of the board awake or waiting.
static void a_task_that_cannot_be_made_is_in_nobodys_way(void)
{
    boot(true, true);
    fake_rtos_set_memory(false);
    HAC_CHECK(!try_start(false));
    HAC_CHECK(!card_writer_busy());
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_NO_OWNER);
    HAC_CHECK(!card_writer_ask(CARD_WORK_MOUNT));
    const uint64_t asked_ms = g_clock.now_ms;
    post_reading(700.0f);
    HAC_CHECK(!card_writer_put_away());
    HAC_CHECK_EQ_INT(ask(CARD_WRITER_STATUS), HAL_ERR_NOT_READY);
    HAC_CHECK_EQ_U64(g_clock.now_ms, asked_ms);
    fake_rtos_set_memory(true);
    fake_rtos_stop();

    begin();  // ... and the next boot that has the memory looks for a card as any other
    start();
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_UNKNOWN);
    after(SECOND_MS);
    HAC_CHECK_EQ_INT(the_card().medium, CARD_MEDIUM_THERE);
    fake_rtos_stop();
}

static void without_a_card_a_wake_looks_for_one_once_an_hour(void)
{
    // A whole boot looks every minute as it is, and not once more before it sleeps.
    boot(true, false);
    start();
    after(SECOND_MS);
    HAC_CHECK_EQ_INT(g_sd.mount_attempts, 1);
    HAC_CHECK(card_writer_put_away());
    HAC_CHECK_EQ_INT(g_sd.mount_attempts, 1);
    uint32_t attempts = 0u;
    for (unsigned i = 0u; i < 24u; ++i) {
        sleep_and_wake(true);
        post_reading(700.0f);
        HAC_CHECK(card_writer_put_away());
        attempts += g_sd.mount_attempts;
    }
    HAC_CHECK_EQ_INT(attempts, 2);
    g_card.in_slot = true;
    for (unsigned i = 0u; i < 12u; ++i) {
        sleep_and_wake(true);
        post_reading(710.0f + (float)i);
        HAC_CHECK(card_writer_put_away());
    }
    HAC_CHECK(strstr(on_card(TODAYS_ROWS), ",721,") != NULL);
    fake_rtos_stop();
}

int main(void)
{
    HAC_RUN(readings_and_the_log_reach_the_card);
    HAC_RUN(a_reading_that_finds_the_queue_full_is_dropped_not_waited_for);
    HAC_RUN(lines_from_before_the_clock_was_set_carry_their_time);
    HAC_RUN(the_card_and_what_is_free_of_it);
    HAC_RUN(the_cards_type_is_by_its_size);
    HAC_RUN(a_room_that_is_not_to_be_had_is_not_counted_for_ever);
    HAC_RUN(a_card_put_in_later_is_found_within_a_minute);
    HAC_RUN(a_card_pulled_out_is_noticed_and_used_again);
    HAC_RUN(a_card_pulled_out_of_a_quiet_device_is_noticed_too);
    HAC_RUN(a_lost_card_is_lost_until_somebody_looks);
    HAC_RUN(what_a_full_card_did_is_not_said_of_the_next);
    HAC_RUN(a_card_is_ejected_at_the_screen);
    HAC_RUN(what_is_asked_during_a_count_is_said_until_it_is_done);
    HAC_RUN(an_ejection_that_fails_leaves_the_card_in_use);
    HAC_RUN(a_card_that_cannot_be_unmounted_is_not_said_to_be);
    HAC_RUN(a_card_that_fills_up_at_the_last_row_is_ejected);
    HAC_RUN(a_lent_card_is_nobodys_to_ask_for);
    HAC_RUN(an_ejected_card_stays_out_until_asked_for);
    HAC_RUN(a_late_answer_is_not_taken_for_the_next_requests);
    HAC_RUN(a_card_lent_to_usb_comes_back);
    HAC_RUN(the_button_held_lends_the_card_and_a_press_ends_it);
    HAC_RUN(while_a_firmware_comes_over_the_network_the_card_is_lent_to_nobody);
    HAC_RUN(on_a_battery_the_button_held_lends_the_card_to_nobody);
    HAC_RUN(an_installed_update_leaves_its_lines_on_the_card_and_restarts);
    HAC_RUN(a_card_is_looked_at_for_firmware_and_then_for_a_crashs_report);
    HAC_RUN(a_batterys_wake_leaves_a_crashs_report_where_it_is);
    HAC_RUN(before_a_deep_sleep_the_card_has_everything_and_is_let_go);
    HAC_RUN(a_wake_touches_the_card_once_and_goes_on_in_its_files);
    HAC_RUN(what_is_known_of_the_card_outlives_a_sleep);
    HAC_RUN(a_wake_does_not_begin_to_count);
    HAC_RUN(an_ejected_card_stays_out_through_a_sleep);
    HAC_RUN(a_wake_finds_a_card_come_or_gone);
    HAC_RUN(after_a_reset_the_next_file_starts);
    HAC_RUN(the_first_look_at_the_card_and_a_lent_one_keep_the_board_awake);
    HAC_RUN(without_the_clock_a_wake_goes_on_in_the_undated_files);
    HAC_RUN(a_card_that_does_not_answer_holds_the_sleep_up_for_so_long);
    HAC_RUN(a_task_that_cannot_be_made_is_in_nobodys_way);
    HAC_RUN(without_a_card_a_wake_looks_for_one_once_an_hour);
    return hac_test_summary();
}
