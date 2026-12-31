// SPDX-License-Identifier: Apache-2.0

#include "fw_update.h"

#include <errno.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "sdkconfig.h"

#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_assert.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/sha256.h"

#include "domain/firmware.h"

// The bootloader rolls back an image that never confirms itself only when it
// was built with rollback; and a new default in sdkconfig.defaults does not
// reach an sdkconfig made before it (CLAUDE.md). Without it an update that
// does not start would leave the board on it.
#if !CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
#error "fw_update needs CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE (sdkconfig.defaults) -- delete \
this build's sdkconfig, or run idf.py reconfigure, so the default reaches it; then flash the \
new bootloader too"
#endif

// fw_image.h reads the image by these offsets; they are ESP-IDF's.
ESP_STATIC_ASSERT(sizeof(esp_image_header_t) == FW_IMAGE_HEADER_BYTES, "image header");
ESP_STATIC_ASSERT(offsetof(esp_image_header_t, chip_id) == FW_IMAGE_CHIP_ID_OFFSET, "chip id");
ESP_STATIC_ASSERT(sizeof(esp_image_segment_header_t) == FW_IMAGE_SEGMENT_HEADER_BYTES, "segment");
ESP_STATIC_ASSERT(ESP_IMAGE_HEADER_MAGIC == FW_IMAGE_MAGIC, "image magic");
ESP_STATIC_ASSERT(ESP_APP_DESC_MAGIC_WORD == FW_APP_DESC_MAGIC, "app description magic");
ESP_STATIC_ASSERT(sizeof(esp_app_desc_t) == FW_APP_DESC_BYTES, "app description");
ESP_STATIC_ASSERT(offsetof(esp_app_desc_t, version) == FW_APP_DESC_VERSION_OFFSET, "version");
ESP_STATIC_ASSERT(offsetof(esp_app_desc_t, project_name) == FW_APP_DESC_PROJECT_OFFSET, "name");
ESP_STATIC_ASSERT(offsetof(esp_app_desc_t, time) == FW_APP_DESC_TIME_OFFSET, "time");
ESP_STATIC_ASSERT(offsetof(esp_app_desc_t, date) == FW_APP_DESC_DATE_OFFSET, "date");
ESP_STATIC_ASSERT(offsetof(esp_app_desc_t, idf_ver) == FW_APP_DESC_IDF_VER_OFFSET, "idf_ver");

#define TAG "fw_update"

// CHOICE: how much of the image is read and written at a time: a flash
// sector, in internal RAM for the duration of the update only.
#define CHUNK_BYTES 4096u

// CHOICE: the task yields a tick after this much, so the idle tasks
// -- and the task watchdog that watches them -- run during an update of
// seconds; the SD driver and the flash writes block in between anyway.
#define YIELD_EVERY_BYTES (64u * 1024u)

// CHOICE: at most ten write-progress redraws, plus the actual stage changes.
#define PROGRESS_STEP_PERCENT 10u

#define PATH_MAX_BYTES 64u

static const port_log_t *s_log;
static atomic_bool s_claimed;
static fw_update_attempt_t s_last;
static bool s_attempted;
static fw_update_progress_fn s_progress;
static void *s_progress_ctx;
static firmware_update_progress_t s_ui;

static void show_progress(firmware_update_stage_t stage)
{
    s_ui.stage = stage;
    if (s_progress != NULL) {
        s_progress(s_progress_ctx, &s_ui);
    }
}

const char *fw_update_result_name(fw_update_result_t result)
{
    switch (result) {
        case FW_UPDATE_RESULT_NONE:
            return "none";
        case FW_UPDATE_RESULT_INSTALLED:
            return "installed";
        case FW_UPDATE_RESULT_REFUSED:
            return "refused";
        case FW_UPDATE_RESULT_FAILED:
            return "failed";
        default:
            return "?";
    }
}

const char *fw_update_slot_state_name(const esp_partition_t *slot)
{
    esp_ota_img_states_t state;
    if (slot == NULL || esp_ota_get_state_partition(slot, &state) != ESP_OK) {
        // No otadata entry readable for it. Not what esptool's flash leaves:
        // with rollback on and no factory slot, the bootloader writes an
        // entry for ota_0 at its first boot of an empty otadata, `valid`
        // (seen 2026-10-23).
        return "flashed";
    }
    switch (state) {
        case ESP_OTA_IMG_NEW:
            return "new";
        case ESP_OTA_IMG_PENDING_VERIFY:
            return "pending_verify";
        case ESP_OTA_IMG_VALID:
            return "valid";
        case ESP_OTA_IMG_INVALID:
            return "invalid";
        case ESP_OTA_IMG_ABORTED:
            return "aborted";
        case ESP_OTA_IMG_UNDEFINED:
        default:
            return "undefined";
    }
}

static uint32_t elapsed_ms(int64_t since_us)
{
    const int64_t us = esp_timer_get_time() - since_us;
    return (us > 0) ? (uint32_t)(us / 1000) : 0u;
}

void fw_update_boot(const port_log_t *log)
{
    s_log = log;
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_app_desc_t *app = esp_app_get_description();
    const log_field_t fields[] = {
        log_str("partition", running != NULL ? running->label : "?"),
        log_str("state", fw_update_slot_state_name(running)),
        log_str("version", app->version),
        log_str("project", app->project_name),
        log_str("built", app->date),
    };
    port_log_write(log, LOG_LEVEL_INFO, TAG, "running", fields, sizeof(fields) / sizeof(fields[0]));

    // An image the bootloader gave up on -- an update that reset before it
    // confirmed itself -- stays marked in the other slot until the next one.
    const esp_partition_t *invalid = esp_ota_get_last_invalid_partition();
    if (invalid != NULL) {
        esp_app_desc_t desc;
        const bool known = esp_ota_get_partition_description(invalid, &desc) == ESP_OK;
        const log_field_t rb[] = {
            log_str("partition", invalid->label),
            log_str("version", known ? desc.version : "?"),
            log_str("state", fw_update_slot_state_name(invalid)),
        };
        port_log_write(log, LOG_LEVEL_WARN, TAG,
                       "the other slot holds an update that did not start: rolled back", rb,
                       sizeof(rb) / sizeof(rb[0]));
    }
}

bool fw_update_unconfirmed(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    return running != NULL && esp_ota_get_state_partition(running, &state) == ESP_OK &&
           state == ESP_OTA_IMG_PENDING_VERIFY;
}

void fw_update_confirm_running(void)
{
    if (!fw_update_unconfirmed()) {
        return;
    }
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
    const log_field_t fields[] = {
        log_str("partition", running->label),
        log_str("version", esp_app_get_description()->version),
        log_i64("esp_err", (int64_t)err),
    };
    port_log_write(s_log, err == ESP_OK ? LOG_LEVEL_INFO : LOG_LEVEL_ERROR, TAG,
                   err == ESP_OK ? "the update confirmed: it reached its first frame"
                                 : "the update could not be confirmed: a reset will roll it back",
                   fields, sizeof(fields) / sizeof(fields[0]));
}

bool fw_update_last_attempt(fw_update_attempt_t *out)
{
    if (!s_attempted) {
        return false;
    }
    *out = s_last;
    return true;
}

bool fw_update_claim(void)
{
    return !atomic_exchange(&s_claimed, true);
}

void fw_update_release(void)
{
    atomic_store(&s_claimed, false);
}

bool fw_update_claimed(void)
{
    return atomic_load(&s_claimed);
}

static void log_attempt(log_level_t level, const char *msg)
{
    const fw_update_attempt_t *a = &s_last;
    const log_field_t fields[] = {
        log_str("source", a->source),
        log_str("result", fw_update_result_name(a->result)),
        log_str("verdict", fw_update_verdict_name(a->verdict)),
        log_str("step", a->step),
        log_i64("err", (int64_t)a->err),
        log_str("project", a->image.project),
        log_str("version", a->image.version),
        log_str("from_version", esp_app_get_description()->version),
        log_str("built", a->image.date),
        log_u64("bytes", a->bytes),
        log_str("slot", a->slot),
        log_u64("took_ms", a->took_ms),
    };
    port_log_write(s_log, level, TAG, msg, fields, sizeof(fields) / sizeof(fields[0]));
}

// --- an installation, step by step ---------------------------------------------------

// What the steps leave for one another.
typedef struct {
    const fw_source_t *source;
    const esp_partition_t *slot;
    bool opened;
    uint8_t *chunk;      // CHUNK_BYTES of internal RAM
    size_t chunk_len;    // what the last read put there
    esp_err_t read_err;  // why that was the last
    mbedtls_sha256_context hash;
    esp_ota_handle_t ota;
} install_t;

// How a step ended, kept for `fw` and the log. FW_UPDATE_RESULT_NONE: on to the
// next one.
static fw_update_result_t ended(fw_update_result_t result, const char *step, esp_err_t err)
{
    s_last.result = result;
    s_last.step = step;
    s_last.err = (int32_t)err;
    return result;
}

static fw_update_result_t failed(const char *step, esp_err_t err)
{
    return ended(FW_UPDATE_RESULT_FAILED, step, err);
}

static fw_update_result_t refused(fw_update_verdict_t verdict, const char *step, esp_err_t err)
{
    s_last.verdict = verdict;
    return ended(FW_UPDATE_RESULT_REFUSED, step, err);
}

static fw_update_result_t check_who_offers(install_t *in)
{
    const fw_source_t *s = in->source;
    const fw_update_verdict_t verdict =
        (s->allowed != NULL) ? s->allowed(s->ctx) : FW_UPDATE_INSTALL;
    return (verdict == FW_UPDATE_INSTALL) ? FW_UPDATE_RESULT_NONE
                                          : refused(verdict, "allowed", ESP_OK);
}

// A whole chunk, but for the image's last: a source gives what it has. False if it could not be
// read.
static bool read_chunk(install_t *in)
{
    in->chunk_len = 0u;
    while (in->chunk_len < CHUNK_BYTES) {
        const int n = in->source->read(in->source->ctx, in->chunk + in->chunk_len,
                                       CHUNK_BYTES - in->chunk_len, &in->read_err);
        if (n < 0) {
            return false;
        }
        if (n == 0) {
            break;
        }
        in->chunk_len += (size_t)n;
    }
    return true;
}

// The slot, the source, the memory to read it into, and its first chunk.
static fw_update_result_t open_image(install_t *in)
{
    in->slot = esp_ota_get_next_update_partition(NULL);
    if (in->slot != NULL) {
        (void)snprintf(s_last.slot, sizeof(s_last.slot), "%s", in->slot->label);
    }
    if (in->slot == NULL) {
        return failed("open", ESP_ERR_NOT_FOUND);
    }
    in->opened = true;
    const esp_err_t err = in->source->open(in->source->ctx);
    if (err != ESP_OK) {
        return failed("open", err);
    }
    // Not before: a source that opens over the network needs internal RAM of its own meanwhile.
    in->chunk = heap_caps_malloc(CHUNK_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (in->chunk == NULL) {
        return failed("memory", ESP_ERR_NO_MEM);
    }
    return read_chunk(in) ? FW_UPDATE_RESULT_NONE : failed("read", in->read_err);
}

static void close_image(install_t *in)
{
    if (in->opened) {
        in->source->close(in->source->ctx);
        in->opened = false;
    }
    heap_caps_free(in->chunk);
    in->chunk = NULL;
}

// Whether the first chunk begins an image this device takes.
static fw_update_result_t judge_image(install_t *in)
{
    const fw_image_status_t parsed = fw_image_parse(in->chunk, in->chunk_len, &s_last.image);
    const fw_update_verdict_t verdict =
        fw_update_judge(parsed, &s_last.image, s_last.bytes, (uint16_t)CONFIG_IDF_FIRMWARE_CHIP_ID,
                        esp_app_get_description()->project_name, in->slot->size);
    if (verdict != FW_UPDATE_INSTALL) {
        return refused(verdict, "judge", ESP_OK);
    }
    const log_field_t fields[] = {
        log_str("source", s_last.source),
        log_str("version", s_last.image.version),
        log_str("from_version", esp_app_get_description()->version),
        log_u64("bytes", s_last.bytes),
        log_str("slot", in->slot->label),
    };
    port_log_write(s_log, LOG_LEVEL_INFO, TAG, "installing a firmware", fields,
                   sizeof(fields) / sizeof(fields[0]));
    return FW_UPDATE_RESULT_NONE;
}

// Everything the source holds into the slot, the chunk already read first.
static fw_update_result_t write_chunks(install_t *in)
{
    size_t since_yield = 0u;
    uint32_t next_percent = PROGRESS_STEP_PERCENT;
    while (in->chunk_len > 0u) {
        (void)mbedtls_sha256_update(&in->hash, in->chunk, in->chunk_len);
        const esp_err_t err = esp_ota_write(in->ota, in->chunk, in->chunk_len);
        if (err != ESP_OK) {
            return failed("write", err);
        }
        s_ui.written_bytes += in->chunk_len;
        const uint32_t percent = firmware_update_percent(&s_ui);
        if (percent >= next_percent) {
            show_progress(FIRMWARE_UPDATE_WRITING);
            next_percent = (percent / PROGRESS_STEP_PERCENT + 1u) * PROGRESS_STEP_PERCENT;
        }
        since_yield += in->chunk_len;
        if (since_yield >= YIELD_EVERY_BYTES) {
            since_yield = 0u;
            vTaskDelay(1);
        }
        if (!read_chunk(in)) {
            return failed("read", in->read_err);
        }
    }
    return FW_UPDATE_RESULT_NONE;
}

// What was written is what whoever offers it has signed.
static fw_update_result_t check_hash(install_t *in)
{
    uint8_t hash[FIRMWARE_SHA256_BYTES];
    (void)mbedtls_sha256_finish(&in->hash, hash);
    const uint8_t *wanted = in->source->sha256;
    return (wanted == NULL || memcmp(hash, wanted, sizeof(hash)) == 0)
               ? FW_UPDATE_RESULT_NONE
               : refused(FW_UPDATE_REFUSE_HASH, "hash", ESP_OK);
}

static fw_update_result_t write_image(install_t *in)
{
    show_progress(FIRMWARE_UPDATE_WRITING);

    // Erased as it is written, a sector ahead, rather than in one stretch
    // of seconds before the first byte.
    const esp_err_t err = esp_ota_begin(in->slot, OTA_WITH_SEQUENTIAL_WRITES, &in->ota);
    if (err != ESP_OK) {
        // ESP_ERR_OTA_ROLLBACK_INVALID_STATE: the running image is itself an
        // update not yet confirmed; another try, after its first frame.
        return failed("begin", err);
    }
    fw_update_result_t result = write_chunks(in);
    if (result == FW_UPDATE_RESULT_NONE) {
        result = check_hash(in);
    }
    if (result != FW_UPDATE_RESULT_NONE) {
        (void)esp_ota_abort(in->ota);
    }
    return result;
}

static fw_update_result_t verify_image(install_t *in)
{
    show_progress(FIRMWARE_UPDATE_VERIFYING);

    // ESP-IDF verifies the whole image here: its checksum and appended hash.
    const esp_err_t err = esp_ota_end(in->ota);
    if (err == ESP_ERR_OTA_VALIDATE_FAILED || err == ESP_ERR_INVALID_SIZE) {
        return refused(FW_UPDATE_REFUSE_INVALID, "end", err);
    }
    return (err == ESP_OK) ? FW_UPDATE_RESULT_NONE : failed("end", err);
}

static fw_update_result_t boot_from_it(install_t *in)
{
    show_progress(FIRMWARE_UPDATE_FINALIZING);

    const fw_source_t *s = in->source;
    esp_err_t err = (s->spent != NULL) ? s->spent(s->ctx) : ESP_OK;
    if (err != ESP_OK) {
        return failed("spent", err);
    }
    err = esp_ota_set_boot_partition(in->slot);
    return (err == ESP_OK) ? ended(FW_UPDATE_RESULT_INSTALLED, "", ESP_OK) : failed("boot", err);
}

static fw_update_result_t take_steps(install_t *in)
{
    fw_update_result_t result = check_who_offers(in);
    if (result == FW_UPDATE_RESULT_NONE) {
        result = open_image(in);
    }
    if (result == FW_UPDATE_RESULT_NONE) {
        result = judge_image(in);
    }
    if (result == FW_UPDATE_RESULT_NONE) {
        result = write_image(in);
    }
    close_image(in);
    if (result == FW_UPDATE_RESULT_NONE) {
        result = verify_image(in);
    }
    if (result == FW_UPDATE_RESULT_NONE) {
        result = boot_from_it(in);
    }
    return result;
}

// The attempt's line in the log and the screen's last stage: even a failure
// before the writing is visible, and unlocks touch.
static void report(fw_update_result_t result)
{
    switch (result) {
        case FW_UPDATE_RESULT_INSTALLED:
            log_attempt(LOG_LEVEL_INFO, "firmware installed: restarting into it");
            show_progress(FIRMWARE_UPDATE_RESTARTING);
            break;
        case FW_UPDATE_RESULT_REFUSED:
            log_attempt(LOG_LEVEL_WARN, "firmware refused");
            show_progress(FIRMWARE_UPDATE_REFUSED);
            break;
        case FW_UPDATE_RESULT_FAILED:
            log_attempt(LOG_LEVEL_ERROR, "firmware not installed");
            show_progress(FIRMWARE_UPDATE_FAILED);
            break;
        case FW_UPDATE_RESULT_NONE:
        default:
            break;
    }
}

static void begin_attempt(const fw_source_t *source, fw_update_progress_fn progress,
                          void *progress_ctx)
{
    s_last = (fw_update_attempt_t){.source = source->name, .step = "", .bytes = source->bytes};
    s_attempted = true;
    s_progress = progress;
    s_progress_ctx = progress_ctx;
    s_ui = (firmware_update_progress_t){.total_bytes = source->bytes};
}

fw_update_result_t fw_update_install(const fw_source_t *source, fw_update_progress_fn progress,
                                     void *progress_ctx)
{
    const int64_t start = esp_timer_get_time();
    begin_attempt(source, progress, progress_ctx);
    // The screen and its touch lock come before any flash erase.
    show_progress(source->first_stage);

    install_t in = {.source = source};
    mbedtls_sha256_init(&in.hash);
    (void)mbedtls_sha256_starts(&in.hash, 0);
    const fw_update_result_t result = take_steps(&in);
    mbedtls_sha256_free(&in.hash);

    s_last.took_ms = elapsed_ms(start);
    report(result);
    return result;
}

// --- the card's file --------------------------------------------------------------------

typedef struct {
    char path[PATH_MAX_BYTES];
    FILE *file;
} card_file_t;

static esp_err_t open_file(void *ctx)
{
    card_file_t *c = ctx;
    c->file = fopen(c->path, "rb");
    return (c->file != NULL) ? ESP_OK : (esp_err_t)errno;
}

static int read_file(void *ctx, uint8_t *dst, size_t cap, esp_err_t *err)
{
    card_file_t *c = ctx;
    const size_t n = fread(dst, 1u, cap, c->file);
    if (n == 0u && ferror(c->file)) {
        *err = (esp_err_t)errno;
        return -1;
    }
    return (int)n;
}

static void close_file(void *ctx)
{
    card_file_t *c = ctx;
    if (c->file != NULL) {
        (void)fclose(c->file);
        c->file = NULL;
    }
}

// Deleted before the switch: a file that stayed would install again at the next boot's mount, and
// again after that.
static esp_err_t delete_file(void *ctx)
{
    const card_file_t *c = ctx;
    return (unlink(c->path) == 0) ? ESP_OK : (esp_err_t)errno;
}

// The file renamed, so the next mount does not try it again.
static void reject(const char *path)
{
    char rejected[PATH_MAX_BYTES + sizeof(FW_UPDATE_REJECTED_SUFFIX)];
    (void)snprintf(rejected, sizeof(rejected), "%s%s", path, FW_UPDATE_REJECTED_SUFFIX);
    (void)unlink(rejected);  // an earlier one, if any
    if (rename(path, rejected) != 0) {
        // Not renamed: deleted, rather than refused again at every mount.
        (void)unlink(path);
    }
}

fw_update_result_t fw_update_from_card(const char *mount_point, fw_update_progress_fn progress,
                                       void *progress_ctx)
{
    card_file_t card = {.file = NULL};
    (void)snprintf(card.path, sizeof(card.path), "%s/%s", mount_point, FW_UPDATE_FILE_NAME);
    struct stat st;
    if (stat(card.path, &st) != 0 || !S_ISREG(st.st_mode) || !fw_update_claim()) {
        return FW_UPDATE_RESULT_NONE;
    }
    const fw_source_t source = {
        .name = "card",
        .first_stage = FIRMWARE_UPDATE_CHECKING,
        .bytes = (uint64_t)st.st_size,
        .ctx = &card,
        .open = open_file,
        .read = read_file,
        .close = close_file,
        .spent = delete_file,
    };
    const fw_update_result_t result = fw_update_install(&source, progress, progress_ctx);
    if (result == FW_UPDATE_RESULT_REFUSED) {
        reject(card.path);
    }
    if (result != FW_UPDATE_RESULT_INSTALLED) {
        fw_update_release();
    }
    return result;
}
