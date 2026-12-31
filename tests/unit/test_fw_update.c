// SPDX-License-Identifier: Apache-2.0
//
// A firmware into the other slot, apps/firmware_esp32/main/fw_update.c, on a
// task of a fake FreeRTOS: from the card, which is a directory here
// (docs/adr/0037-firmware-from-the-card.md), and from a source that says what
// the image must come to, as the network's does
// (docs/adr/0067-firmware-over-the-network.md). ESP-IDF's OTA slots are in
// memory (tests/support/fake_rtos/esp_ota_ops.h). What each outcome leaves
// behind -- the file, the other slot, the boot slot -- is what is checked: a
// mistake there costs a board that installs the same image at every boot, or
// none.

// mkdir(), rmdir() and the like, which strict C11 hides.
#define _POSIX_C_SOURCE 200809L

#include "fw_update.h"

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "esp_ota_ops.h"
#include "fake_clock.h"
#include "fake_rtos.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "fw_image.h"
#include "hac_test.h"
#include "mbedtls/sha256.h"
#include "sdkconfig.h"

#define CARD "test_fw_update_card"
#define IMAGE_PATH CARD "/" FW_UPDATE_FILE_NAME
#define REJECTED_PATH IMAGE_PATH FW_UPDATE_REJECTED_SUFFIX

#define PROJECT "home_air_monitor"
#define SLOT_BYTES (256u * 1024u)
#define IMAGE_BYTES (150u * 1024u + 7u)  // no multiple of a flash sector
#define SEEN_MAX 32u
#define SAID_MAX 8u

// --- ESP-IDF's slots -----------------------------------------------------------

static struct {
    esp_partition_t running;
    esp_partition_t other;
    esp_app_desc_t app;
    esp_ota_img_states_t running_state;
    bool rolled_back;  // the other slot holds an update that never confirmed itself

    esp_err_t begin_err;
    esp_err_t write_err;  // from the third write on
    esp_err_t end_err;
    esp_err_t boot_err;

    uint8_t slot[SLOT_BYTES];
    size_t written;
    uint32_t begun;
    uint32_t writes;
    uint32_t closed;  // ended or aborted
    bool aborted;
    const esp_partition_t *boot;
    bool file_there_at_boot_switch;
    uint32_t confirmed;
} g_flash;

const esp_partition_t *esp_ota_get_running_partition(void)
{
    return &g_flash.running;
}

const esp_partition_t *esp_ota_get_next_update_partition(const esp_partition_t *start_from)
{
    (void)start_from;
    return &g_flash.other;
}

const esp_partition_t *esp_ota_get_last_invalid_partition(void)
{
    return g_flash.rolled_back ? &g_flash.other : NULL;
}

esp_err_t esp_ota_get_state_partition(const esp_partition_t *partition,
                                      esp_ota_img_states_t *ota_state)
{
    *ota_state = (partition == &g_flash.running) ? g_flash.running_state : ESP_OTA_IMG_ABORTED;
    return ESP_OK;
}

esp_err_t esp_ota_get_partition_description(const esp_partition_t *partition,
                                            esp_app_desc_t *app_desc)
{
    (void)partition;
    *app_desc = g_flash.app;
    return ESP_OK;
}

const esp_app_desc_t *esp_app_get_description(void)
{
    return &g_flash.app;
}

esp_err_t esp_ota_mark_app_valid_cancel_rollback(void)
{
    g_flash.running_state = ESP_OTA_IMG_VALID;
    g_flash.confirmed++;
    return ESP_OK;
}

esp_err_t esp_ota_begin(const esp_partition_t *partition, size_t image_size,
                        esp_ota_handle_t *out_handle)
{
    HAC_CHECK(partition == &g_flash.other);
    HAC_CHECK(image_size == (size_t)OTA_WITH_SEQUENTIAL_WRITES);
    if (g_flash.begin_err != ESP_OK) {
        return g_flash.begin_err;
    }
    g_flash.begun++;
    *out_handle = 1u;
    return ESP_OK;
}

esp_err_t esp_ota_write(esp_ota_handle_t handle, const void *data, size_t size)
{
    HAC_CHECK_EQ_U64(handle, 1u);
    g_flash.writes++;
    if (g_flash.write_err != ESP_OK && g_flash.writes >= 3u) {
        return g_flash.write_err;
    }
    HAC_CHECK(g_flash.written + size <= SLOT_BYTES);
    memcpy(g_flash.slot + g_flash.written, data, size);
    g_flash.written += size;
    return ESP_OK;
}

esp_err_t esp_ota_end(esp_ota_handle_t handle)
{
    HAC_CHECK_EQ_U64(handle, 1u);
    g_flash.closed++;
    return g_flash.end_err;
}

esp_err_t esp_ota_abort(esp_ota_handle_t handle)
{
    HAC_CHECK_EQ_U64(handle, 1u);
    g_flash.closed++;
    g_flash.aborted = true;
    return ESP_OK;
}

static bool there(const char *path)
{
    return access(path, F_OK) == 0;
}

esp_err_t esp_ota_set_boot_partition(const esp_partition_t *partition)
{
    g_flash.file_there_at_boot_switch = there(IMAGE_PATH);
    if (g_flash.boot_err == ESP_OK) {
        g_flash.boot = partition;
    }
    return g_flash.boot_err;
}

// --- the card --------------------------------------------------------------------

static struct {
    bool update_running;
    uint32_t reads;
    uint32_t failing_read;  // counted from 1; 0 for none
    bool cannot_delete;
    int free_descriptor;  // the lowest, before the update opened anything
} g_card;

// The lowest file descriptor free: a higher one while a file is open.
static int free_descriptor(void)
{
    const int fd = dup(STDERR_FILENO);
    HAC_CHECK(fd >= 0);
    (void)close(fd);
    return fd;
}

// Named by the linker (--wrap, tests/CMakeLists.txt).
size_t __real_fread(void *to, size_t size, size_t n, FILE *f);
size_t __wrap_fread(void *to, size_t size, size_t n, FILE *f);
int __real_unlink(const char *path);
int __wrap_unlink(const char *path);

// A read the card does not answer: as FATFS's would, it sets the stream's
// error, here by writing to a stream open for reading.
size_t __wrap_fread(void *to, size_t size, size_t n, FILE *f)
{
    if (g_card.update_running && ++g_card.reads == g_card.failing_read) {
        (void)fputc(0, f);
        HAC_CHECK(ferror(f) != 0);
        errno = EIO;
        return 0u;
    }
    return __real_fread(to, size, n, f);
}

// FatFs leaves it to its caller never to remove or rename an open file, at the
// price of the volume (ffconf.h, FF_FS_LOCK, 0 in this firmware).
int __wrap_unlink(const char *path)
{
    if (g_card.update_running) {
        HAC_CHECK_EQ_INT(free_descriptor(), g_card.free_descriptor);
    }
    if (g_card.cannot_delete && strcmp(path, IMAGE_PATH) == 0) {
        errno = EROFS;
        return -1;
    }
    return __real_unlink(path);
}

static uint8_t g_image[IMAGE_BYTES];

static void put_u16(uint8_t *at, uint16_t v)
{
    at[0] = (uint8_t)(v & 0xFFu);
    at[1] = (uint8_t)(v >> 8);
}

static void make_image(const char *project)
{
    for (size_t i = 0u; i < IMAGE_BYTES; ++i) {
        g_image[i] = (uint8_t)(i * 7u + i / 251u);
    }
    memset(g_image, 0, FW_IMAGE_HEAD_BYTES);
    g_image[0] = FW_IMAGE_MAGIC;
    put_u16(g_image + FW_IMAGE_CHIP_ID_OFFSET, CONFIG_IDF_FIRMWARE_CHIP_ID);
    uint8_t *desc = g_image + FW_IMAGE_APP_DESC_OFFSET;
    put_u16(desc, (uint16_t)(FW_APP_DESC_MAGIC & 0xFFFFu));
    put_u16(desc + 2, (uint16_t)(FW_APP_DESC_MAGIC >> 16));
    memcpy(desc + FW_APP_DESC_VERSION_OFFSET, "new", 4u);
    memcpy(desc + FW_APP_DESC_PROJECT_OFFSET, project, strlen(project) + 1u);
}

static void image_on_the_card(const char *path, const char *project, size_t bytes)
{
    make_image(project);
    FILE *f = fopen(path, "wb");
    HAC_CHECK(f != NULL);
    HAC_CHECK_EQ_U64(fwrite(g_image, 1u, bytes, f), bytes);
    HAC_CHECK_EQ_INT(fclose(f), 0);
}

// --- the log and the screen --------------------------------------------------------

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
    HAC_CHECK(g_said.count < SAID_MAX);
    g_said.lines[g_said.count++] = msg;
}

static bool said(const char *start)
{
    for (size_t i = 0u; i < g_said.count; ++i) {
        if (strncmp(g_said.lines[i], start, strlen(start)) == 0) {
            return true;
        }
    }
    return false;
}

static struct {
    firmware_update_progress_t seen[SEEN_MAX];
    size_t count;
} g_screen;

static void show(void *ctx, const firmware_update_progress_t *progress)
{
    HAC_CHECK(ctx == &g_screen);
    HAC_CHECK(g_screen.count < SEEN_MAX);
    g_screen.seen[g_screen.count++] = *progress;
}

static firmware_update_stage_t last_stage(void)
{
    HAC_CHECK(g_screen.count > 0u);
    return g_screen.seen[g_screen.count - 1u].stage;
}

// --- a mount of the card -------------------------------------------------------------

static void fresh_board(void)
{
    fw_update_release();  // a restart does
    memset(&g_flash, 0, sizeof(g_flash));
    g_flash.running.size = SLOT_BYTES;
    g_flash.other.size = SLOT_BYTES;
    memcpy(g_flash.running.label, "ota_0", 6u);
    memcpy(g_flash.other.label, "ota_1", 6u);
    memcpy(g_flash.app.version, "old", 4u);
    memcpy(g_flash.app.project_name, PROJECT, sizeof(PROJECT));
    g_flash.running_state = ESP_OTA_IMG_VALID;

    memset(&g_card, 0, sizeof(g_card));
    (void)mkdir(CARD, 0700);
    (void)__real_unlink(IMAGE_PATH);
    (void)__real_unlink(REJECTED_PATH);
    memset(&g_screen, 0, sizeof(g_screen));
    memset(&g_said, 0, sizeof(g_said));
    g_said.port.write = said_write;
}

static void boot(void)
{
    fw_update_boot(&g_said.port);
}

static fw_update_result_t g_result;

static void card_task(void *arg)
{
    (void)arg;
    g_card.free_descriptor = free_descriptor();
    g_card.update_running = true;
    g_result = fw_update_from_card(CARD, show, &g_screen);
    g_card.update_running = false;
    HAC_CHECK_EQ_INT(free_descriptor(), g_card.free_descriptor);
    for (;;) {
        vTaskDelay(portMAX_DELAY);
    }
}

static fw_update_result_t mount(void)
{
    fake_clock_t clock;
    fake_clock_init(&clock);
    fake_rtos_start(&clock);
    HAC_CHECK(xTaskCreatePinnedToCore(card_task, "card", 6144u, NULL, 3u, NULL, 0) == pdPASS);
    fake_rtos_run_until(60000u);
    fake_rtos_stop();
    HAC_CHECK_EQ_U64(g_flash.begun, g_flash.closed);
    return g_result;
}

static fw_update_attempt_t last_attempt(void)
{
    fw_update_attempt_t a = {0};
    HAC_CHECK(fw_update_last_attempt(&a));
    return a;
}

// --- the tests -------------------------------------------------------------------------

static void a_card_without_an_image_changes_nothing(void)
{
    fresh_board();
    boot();
    HAC_CHECK_EQ_INT(mount(), FW_UPDATE_RESULT_NONE);
    HAC_CHECK_EQ_U64(g_screen.count, 0u);
    fw_update_attempt_t a;
    HAC_CHECK(!fw_update_last_attempt(&a));

    // Nor does a directory of that name.
    HAC_CHECK_EQ_INT(mkdir(IMAGE_PATH, 0700), 0);
    HAC_CHECK_EQ_INT(mount(), FW_UPDATE_RESULT_NONE);
    HAC_CHECK_EQ_INT(rmdir(IMAGE_PATH), 0);
}

static void an_image_is_installed_deleted_and_made_the_one_to_boot(void)
{
    fresh_board();
    boot();
    image_on_the_card(IMAGE_PATH, PROJECT, IMAGE_BYTES);
    HAC_CHECK_EQ_INT(mount(), FW_UPDATE_RESULT_INSTALLED);

    HAC_CHECK_EQ_U64(g_flash.written, IMAGE_BYTES);
    HAC_CHECK(memcmp(g_flash.slot, g_image, IMAGE_BYTES) == 0);
    HAC_CHECK(!g_flash.aborted);
    HAC_CHECK(g_flash.boot == &g_flash.other);
    // Deleted first: a power cut between the two must not install it for ever.
    HAC_CHECK(!g_flash.file_there_at_boot_switch);
    HAC_CHECK(!there(IMAGE_PATH));
    HAC_CHECK(!there(REJECTED_PATH));

    // The stages in their order, the writing in steps that only grow.
    HAC_CHECK_EQ_INT(g_screen.seen[0].stage, FIRMWARE_UPDATE_CHECKING);
    HAC_CHECK_EQ_INT(last_stage(), FIRMWARE_UPDATE_RESTARTING);
    HAC_CHECK(g_screen.count >= 10u && g_screen.count <= 16u);
    for (size_t i = 1u; i < g_screen.count; ++i) {
        HAC_CHECK(g_screen.seen[i].stage >= g_screen.seen[i - 1u].stage);
        HAC_CHECK(g_screen.seen[i].written_bytes >= g_screen.seen[i - 1u].written_bytes);
        HAC_CHECK_EQ_U64(g_screen.seen[i].total_bytes, IMAGE_BYTES);
    }
    HAC_CHECK(said("firmware installed"));
    const fw_update_attempt_t a = last_attempt();
    HAC_CHECK(strcmp(a.image.version, "new") == 0);
    HAC_CHECK(strcmp(a.slot, "ota_1") == 0);
    HAC_CHECK(strcmp(a.source, "card") == 0);
}

static void a_file_that_is_not_for_this_board_is_renamed_and_tried_once(void)
{
    fresh_board();
    boot();
    image_on_the_card(REJECTED_PATH, PROJECT, 10u);  // an earlier one, to be replaced
    image_on_the_card(IMAGE_PATH, "hac_slideshow", IMAGE_BYTES);
    HAC_CHECK_EQ_INT(mount(), FW_UPDATE_RESULT_REFUSED);
    HAC_CHECK_EQ_INT(last_attempt().verdict, FW_UPDATE_REFUSE_PROJECT);
    HAC_CHECK_EQ_INT(last_stage(), FIRMWARE_UPDATE_REFUSED);
    HAC_CHECK_EQ_U64(g_flash.begun, 0u);
    HAC_CHECK(!there(IMAGE_PATH));
    struct stat st = {0};
    HAC_CHECK_EQ_INT(stat(REJECTED_PATH, &st), 0);
    HAC_CHECK_EQ_U64((uint64_t)st.st_size, IMAGE_BYTES);
    HAC_CHECK_EQ_INT(mount(), FW_UPDATE_RESULT_NONE);

    image_on_the_card(IMAGE_PATH, PROJECT, 0u);
    HAC_CHECK_EQ_INT(mount(), FW_UPDATE_RESULT_REFUSED);
    HAC_CHECK_EQ_INT(last_attempt().verdict, FW_UPDATE_REFUSE_EMPTY);
    HAC_CHECK(there(REJECTED_PATH));
}

// A copy cut short looks right at its start; ESP-IDF finds out at the end.
static void an_image_that_fails_verification_is_not_booted(void)
{
    fresh_board();
    boot();
    image_on_the_card(IMAGE_PATH, PROJECT, IMAGE_BYTES / 2u);
    g_flash.end_err = ESP_ERR_OTA_VALIDATE_FAILED;
    HAC_CHECK_EQ_INT(mount(), FW_UPDATE_RESULT_REFUSED);
    const fw_update_attempt_t a = last_attempt();
    HAC_CHECK_EQ_INT(a.verdict, FW_UPDATE_REFUSE_INVALID);
    HAC_CHECK(strcmp(a.step, "end") == 0);
    HAC_CHECK(g_flash.boot == NULL);
    HAC_CHECK(!there(IMAGE_PATH));
    HAC_CHECK(there(REJECTED_PATH));
}

// The file stays for the next mount, and the old firmware the one to boot.
static void check_failed(const char *step, int32_t err)
{
    boot();
    image_on_the_card(IMAGE_PATH, PROJECT, IMAGE_BYTES);
    HAC_CHECK_EQ_INT(mount(), FW_UPDATE_RESULT_FAILED);
    const fw_update_attempt_t a = last_attempt();
    HAC_CHECK(strcmp(a.step, step) == 0);
    HAC_CHECK_EQ_INT(a.err, err);
    HAC_CHECK_EQ_INT(last_stage(), FIRMWARE_UPDATE_FAILED);
    HAC_CHECK(there(IMAGE_PATH));
    HAC_CHECK(!there(REJECTED_PATH));
    HAC_CHECK(g_flash.boot == NULL);
    HAC_CHECK(said("firmware not installed"));
}

static void a_step_that_fails_leaves_the_file_and_the_old_firmware(void)
{
    // The running image has not confirmed itself yet.
    fresh_board();
    g_flash.begin_err = ESP_ERR_OTA_ROLLBACK_INVALID_STATE;
    check_failed("begin", ESP_ERR_OTA_ROLLBACK_INVALID_STATE);

    fresh_board();
    g_flash.write_err = ESP_FAIL;
    check_failed("write", ESP_FAIL);
    HAC_CHECK(g_flash.aborted);

    fresh_board();
    g_card.failing_read = 20u;
    check_failed("read", EIO);
    HAC_CHECK(g_flash.aborted);

    // The very first read, too: nothing to judge, so nothing to refuse.
    fresh_board();
    g_card.failing_read = 1u;
    check_failed("read", EIO);
    HAC_CHECK_EQ_U64(g_flash.begun, 0u);

    // Not deletable: installed, it would install again at every boot.
    fresh_board();
    g_card.cannot_delete = true;
    check_failed("spent", EROFS);
}

// --- from anywhere else ---------------------------------------------------------------

// A source that gives its image in pieces of whatever size, as a network does.
static struct {
    fw_source_t source;
    uint8_t sha256[32];
    fw_update_verdict_t verdict;  // what allowed() says
    esp_err_t open_err;
    size_t at;
    size_t breaks_at;  // a read there fails; 0 for none
    uint32_t opened;
    uint32_t closed;
} g_source;

static fw_update_verdict_t source_allowed(void *ctx)
{
    HAC_CHECK(ctx == &g_source);
    HAC_CHECK_EQ_U64(g_source.opened, 0u);
    return g_source.verdict;
}

static esp_err_t source_open(void *ctx)
{
    HAC_CHECK(ctx == &g_source);
    g_source.opened++;
    return g_source.open_err;
}

static int source_read(void *ctx, uint8_t *dst, size_t cap, esp_err_t *err)
{
    HAC_CHECK(ctx == &g_source);
    HAC_CHECK(g_source.opened == 1u && g_source.closed == 0u);
    if (g_source.breaks_at > 0u && g_source.at >= g_source.breaks_at) {
        *err = ESP_ERR_TIMEOUT;
        return -1;
    }
    const size_t left = IMAGE_BYTES - g_source.at;
    size_t n = 1u + g_source.at % 1459u;
    n = (n < cap) ? n : cap;
    n = (n < left) ? n : left;
    memcpy(dst, g_image + g_source.at, n);
    g_source.at += n;
    return (int)n;
}

static void source_close(void *ctx)
{
    HAC_CHECK(ctx == &g_source);
    g_source.closed++;
}

static void source_task(void *arg)
{
    (void)arg;
    HAC_CHECK(fw_update_claim());
    g_result = fw_update_install(&g_source.source, show, &g_screen);
    fw_update_release();
    for (;;) {
        vTaskDelay(portMAX_DELAY);
    }
}

static void fresh_source(void)
{
    fresh_board();
    boot();
    make_image(PROJECT);
    memset(&g_source, 0, sizeof(g_source));
    mbedtls_sha256_context hash;
    mbedtls_sha256_init(&hash);
    HAC_CHECK_EQ_INT(mbedtls_sha256_starts(&hash, 0), 0);
    HAC_CHECK_EQ_INT(mbedtls_sha256_update(&hash, g_image, IMAGE_BYTES), 0);
    HAC_CHECK_EQ_INT(mbedtls_sha256_finish(&hash, g_source.sha256), 0);
    g_source.source = (fw_source_t){
        .name = "test",
        .first_stage = FIRMWARE_UPDATE_FETCHING,
        .bytes = IMAGE_BYTES,
        .sha256 = g_source.sha256,
        .ctx = &g_source,
        .allowed = source_allowed,
        .open = source_open,
        .read = source_read,
        .close = source_close,
    };
}

static fw_update_attempt_t install_from_source(fw_update_result_t expected)
{
    fake_clock_t clock;
    fake_clock_init(&clock);
    fake_rtos_start(&clock);
    HAC_CHECK(xTaskCreatePinnedToCore(source_task, "source", 6144u, NULL, 3u, NULL, 0) == pdPASS);
    fake_rtos_run_until(60000u);
    fake_rtos_stop();
    HAC_CHECK_EQ_INT(g_result, expected);
    HAC_CHECK_EQ_U64(g_flash.begun, g_flash.closed);
    HAC_CHECK_EQ_U64(g_source.opened, g_source.closed);
    HAC_CHECK((g_flash.boot == NULL) == (expected != FW_UPDATE_RESULT_INSTALLED));
    const fw_update_attempt_t a = last_attempt();
    HAC_CHECK(strcmp(a.source, "test") == 0);
    return a;
}

static void what_comes_in_pieces_is_put_together(void)
{
    fresh_source();
    const fw_update_attempt_t a = install_from_source(FW_UPDATE_RESULT_INSTALLED);
    HAC_CHECK_EQ_U64(g_flash.written, IMAGE_BYTES);
    HAC_CHECK(memcmp(g_flash.slot, g_image, IMAGE_BYTES) == 0);
    HAC_CHECK(strcmp(a.image.version, "new") == 0);
    // Its own first stage, and the writing right after it.
    HAC_CHECK_EQ_INT(g_screen.seen[0].stage, FIRMWARE_UPDATE_FETCHING);
    HAC_CHECK_EQ_U64(g_screen.seen[0].total_bytes, IMAGE_BYTES);
    HAC_CHECK_EQ_INT(g_screen.seen[1].stage, FIRMWARE_UPDATE_WRITING);
    HAC_CHECK_EQ_INT(last_stage(), FIRMWARE_UPDATE_RESTARTING);
}

static void what_nobody_may_offer_is_not_even_opened(void)
{
    fresh_source();
    g_source.verdict = FW_UPDATE_REFUSE_SIGNATURE;
    const fw_update_attempt_t a = install_from_source(FW_UPDATE_RESULT_REFUSED);
    HAC_CHECK_EQ_INT(a.verdict, FW_UPDATE_REFUSE_SIGNATURE);
    HAC_CHECK(strcmp(a.step, "allowed") == 0);
    HAC_CHECK_EQ_U64(g_source.opened, 0u);
    HAC_CHECK_EQ_U64(g_flash.begun, 0u);
    HAC_CHECK_EQ_INT(last_stage(), FIRMWARE_UPDATE_REFUSED);
}

// One byte that is not what was signed, in the middle of an image that is sound to ESP-IDF.
static void an_image_that_is_not_the_signed_one_is_not_booted(void)
{
    fresh_source();
    g_image[IMAGE_BYTES / 2u] ^= 1u;
    const fw_update_attempt_t a = install_from_source(FW_UPDATE_RESULT_REFUSED);
    HAC_CHECK_EQ_INT(a.verdict, FW_UPDATE_REFUSE_HASH);
    HAC_CHECK(strcmp(a.step, "hash") == 0);
    HAC_CHECK(g_flash.aborted);
}

static void a_source_that_breaks_off_is_a_failure(void)
{
    fresh_source();
    g_source.open_err = ESP_ERR_TIMEOUT;
    fw_update_attempt_t a = install_from_source(FW_UPDATE_RESULT_FAILED);
    HAC_CHECK(strcmp(a.step, "open") == 0 && a.err == ESP_ERR_TIMEOUT);
    HAC_CHECK_EQ_U64(g_flash.begun, 0u);

    fresh_source();
    g_source.breaks_at = IMAGE_BYTES / 2u;
    a = install_from_source(FW_UPDATE_RESULT_FAILED);
    HAC_CHECK(strcmp(a.step, "read") == 0 && a.err == ESP_ERR_TIMEOUT);
    HAC_CHECK(g_flash.aborted);
    HAC_CHECK_EQ_INT(last_stage(), FIRMWARE_UPDATE_FAILED);

    // Before there is anything to judge.
    fresh_source();
    g_source.breaks_at = 100u;
    a = install_from_source(FW_UPDATE_RESULT_FAILED);
    HAC_CHECK(strcmp(a.step, "read") == 0);
    HAC_CHECK_EQ_U64(g_flash.begun, 0u);
}

static void one_installs_at_a_time(void)
{
    fresh_board();
    boot();
    image_on_the_card(IMAGE_PATH, PROJECT, IMAGE_BYTES);
    HAC_CHECK(!fw_update_claimed());
    HAC_CHECK(fw_update_claim());
    HAC_CHECK(fw_update_claimed());
    HAC_CHECK(!fw_update_claim());
    HAC_CHECK_EQ_INT(mount(), FW_UPDATE_RESULT_NONE);
    HAC_CHECK(there(IMAGE_PATH));
    HAC_CHECK_EQ_U64(g_screen.count, 0u);
    HAC_CHECK(fw_update_claimed());
    fw_update_release();

    // At the next mount; and a card's failure holds nobody up.
    g_flash.begin_err = ESP_FAIL;
    HAC_CHECK_EQ_INT(mount(), FW_UPDATE_RESULT_FAILED);
    HAC_CHECK(!fw_update_claimed());
    // Installed, it is the restart's to give back.
    g_flash.begin_err = ESP_OK;
    HAC_CHECK_EQ_INT(mount(), FW_UPDATE_RESULT_INSTALLED);
    HAC_CHECK(fw_update_claimed());
}

// The fake's own: FIPS 180-4's example, and one that ends in a block of its own.
static void the_hash_is_sha256(void)
{
    static const uint8_t k_abc[4] = {0xba, 0x78, 0x16, 0xbf};
    static const uint8_t k_long[4] = {0x24, 0x8d, 0x6a, 0x61};
    static const char k_text[] = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    uint8_t hash[32];
    mbedtls_sha256_context c;
    mbedtls_sha256_init(&c);
    (void)mbedtls_sha256_starts(&c, 0);
    (void)mbedtls_sha256_update(&c, (const uint8_t *)"abc", 3u);
    (void)mbedtls_sha256_finish(&c, hash);
    HAC_CHECK(memcmp(hash, k_abc, sizeof(k_abc)) == 0);
    (void)mbedtls_sha256_starts(&c, 0);
    (void)mbedtls_sha256_update(&c, (const uint8_t *)k_text, sizeof(k_text) - 1u);
    (void)mbedtls_sha256_finish(&c, hash);
    HAC_CHECK(memcmp(hash, k_long, sizeof(k_long)) == 0);
}

static void only_an_update_on_its_first_run_is_confirmed(void)
{
    fresh_board();
    boot();
    HAC_CHECK(!fw_update_unconfirmed());
    fw_update_confirm_running();
    HAC_CHECK_EQ_U64(g_flash.confirmed, 0u);

    g_flash.running_state = ESP_OTA_IMG_PENDING_VERIFY;
    HAC_CHECK(fw_update_unconfirmed());
    fw_update_confirm_running();
    fw_update_confirm_running();
    HAC_CHECK_EQ_U64(g_flash.confirmed, 1u);
    HAC_CHECK(!fw_update_unconfirmed());
}

static void a_boot_says_when_the_last_update_was_rolled_back(void)
{
    const char *line = "the other slot holds an update that did not start: rolled back";
    fresh_board();
    boot();
    HAC_CHECK(!said(line));
    g_flash.rolled_back = true;
    boot();
    HAC_CHECK(said(line));
}

int main(void)
{
    HAC_RUN(a_card_without_an_image_changes_nothing);
    HAC_RUN(an_image_is_installed_deleted_and_made_the_one_to_boot);
    HAC_RUN(a_file_that_is_not_for_this_board_is_renamed_and_tried_once);
    HAC_RUN(an_image_that_fails_verification_is_not_booted);
    HAC_RUN(a_step_that_fails_leaves_the_file_and_the_old_firmware);
    HAC_RUN(what_comes_in_pieces_is_put_together);
    HAC_RUN(what_nobody_may_offer_is_not_even_opened);
    HAC_RUN(an_image_that_is_not_the_signed_one_is_not_booted);
    HAC_RUN(a_source_that_breaks_off_is_a_failure);
    HAC_RUN(one_installs_at_a_time);
    HAC_RUN(the_hash_is_sha256);
    HAC_RUN(only_an_update_on_its_first_run_is_confirmed);
    HAC_RUN(a_boot_says_when_the_last_update_was_rolled_back);
    return hac_test_summary();
}
