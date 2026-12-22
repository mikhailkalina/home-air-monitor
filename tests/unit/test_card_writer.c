// SPDX-License-Identifier: Apache-2.0
//
// The task that owns the card, apps/firmware_esp32/main/card_writer.c,
// compiled from where the firmware compiles it and run on a fake FreeRTOS in
// virtual time (tests/support/fake_rtos/fake_rtos.h). The recorder, the log's
// files and its ring are the real ones. The slot with its card -- in memory --
// the USB disk, the button and the firmware updater are made here, as
// platform/esp32_t5s3/adp_sd.h, usb_disk.h, board_button.h and fw_update.h
// promise them.

#include "card_writer.h"

#include <stdio.h>
#include <string.h>

#include "board_button.h"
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
    return handle_answers(f);
}

static hal_status_t card_close(port_files_t *self, port_file_t *f)
{
    (void)self;
    const hal_status_t st = handle_answers(f);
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

void adp_sd_unmount(adp_sd_t *sd, adp_sd_state_t why)
{
    sd->state = why;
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
    if (with_free) {
        vTaskDelay(pdMS_TO_TICKS(g_card.count_free_ms));
        out->free_known = true;
    }
    return HAL_OK;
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

static bool g_button;
static fw_update_result_t g_update;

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

fw_update_result_t fw_update_from_card(const char *mount_point, fw_update_progress_fn progress,
                                       void *progress_ctx)
{
    (void)mount_point;
    (void)progress;
    (void)progress_ctx;
    return g_update;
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

// A boot, the wall clock set or not, a card in the slot or not.
static void boot(bool wall_clock, bool card)
{
    memset(&g_sd, 0, sizeof(g_sd));
    memset(&g_card, 0, sizeof(g_card));
    memset(&g_usb, 0, sizeof(g_usb));
    memset(&g_said, 0, sizeof(g_said));
    memset(&g_status, 0, sizeof(g_status));
    g_button = false;
    g_update = FW_UPDATE_RESULT_NONE;
    g_card.in_slot = card;
    g_said.port.write = said_write;
    log_ring_init(&g_ring, g_ring_storage, LOG_TEE_SLOT_BYTES, RING_SLOTS);

    fake_clock_init(&g_clock);
    if (wall_clock) {
        fake_clock_set_wall(&g_clock, NOON_UTC);
    }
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

static void start(void)
{
    const card_writer_deps_t deps = {
        .clock = fake_clock_port(&g_clock),
        .log = &g_said.port,
        .sd = &g_sd,
        .recorder = &g_recorder,
        .log_file = &g_log_file,
    };
    HAC_CHECK(card_writer_start(&deps, 6144u, 3, 0));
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

    recorder_state_t state = RECORDER_WAITING;
    HAC_CHECK(card_writer_recorder_state(&state) && state == RECORDER_ON);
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
    recorder_state_t state = RECORDER_WAITING;
    HAC_CHECK(card_writer_recorder_state(&state) && state == RECORDER_NO_MEDIUM);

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
    g_button = true;
    after(SECOND_MS);
    HAC_CHECK_EQ_INT(g_sd.state, ADP_SD_MOUNTED);  // a press is not a hold
    after(USB_DISK_BUTTON_HOLD_MS + SECOND_MS);
    HAC_CHECK(g_usb.active);  // and holding on does not end it
    g_button = false;
    after(SECOND_MS);
    HAC_CHECK(g_usb.active);
    g_button = true;
    after(SECOND_MS);
    HAC_CHECK(!g_usb.active);
    HAC_CHECK_EQ_INT(g_sd.state, ADP_SD_MOUNTED);
    HAC_CHECK_EQ_U64(g_usb.sessions, 1u);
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
    fake_rtos_stop();
}

int main(void)
{
    HAC_RUN(readings_and_the_log_reach_the_card);
    HAC_RUN(a_reading_that_finds_the_queue_full_is_dropped_not_waited_for);
    HAC_RUN(lines_from_before_the_clock_was_set_carry_their_time);
    HAC_RUN(a_card_put_in_later_is_found_within_a_minute);
    HAC_RUN(a_card_pulled_out_is_noticed_and_used_again);
    HAC_RUN(an_ejected_card_stays_out_until_asked_for);
    HAC_RUN(a_late_answer_is_not_taken_for_the_next_requests);
    HAC_RUN(a_card_lent_to_usb_comes_back);
    HAC_RUN(the_button_held_lends_the_card_and_a_press_ends_it);
    HAC_RUN(an_installed_update_leaves_its_lines_on_the_card_and_restarts);
    return hac_test_summary();
}
