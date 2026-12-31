// SPDX-License-Identifier: Apache-2.0
//
// A firmware image from wherever it comes (fw_source_t) into the OTA slot not
// running, which is made the boot one; the caller then restarts into it. The
// new image runs once as ESP-IDF's "pending verify" and confirms itself at its
// first frame (fw_update_confirm_running()); one that resets before that is
// rolled back by the bootloader, which this project's builds have done since
// CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE.
//
// One of the two places is here, the card
// (docs/adr/0037-firmware-from-the-card.md): an image named FW_UPDATE_FILE_NAME
// in its root is installed at every mount, by the card's task, and the file
// deleted. No version is compared (fw_image.h). The other is the network
// (fw_fetch.h, docs/adr/0067-firmware-over-the-network.md). One installs at a
// time: whoever does has claimed it.
//
// A file the update refuses -- another project's, another chip's, too large,
// not an image, or one ESP-IDF's verification rejects -- is renamed to
// FW_UPDATE_FILE_NAME FW_UPDATE_REJECTED_SUFFIX, so a mount does not try it
// again and whoever looks at the card sees what happened; the log says why.
// A file that could not be read or written for another reason stays, for the
// next mount.
//
// fw_update_from_card() runs on the card's task, which owns the card; the
// rest on any task, but fw_update_install() on one whose stack is in internal
// RAM: it writes the flash.

#ifndef HAC_APPS_FIRMWARE_ESP32_FW_UPDATE_H
#define HAC_APPS_FIRMWARE_ESP32_FW_UPDATE_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "esp_partition.h"

#include "fw_image.h"
#include "port_log.h"
#include "ui/screen_firmware_update.h"

#ifdef __cplusplus
extern "C" {
#endif

// The name the build gives the image (build/home_air_monitor.bin), in the
// card's root: the file to copy there is the one esptool would flash at
// 0x20000.
#define FW_UPDATE_FILE_NAME "home_air_monitor.bin"
#define FW_UPDATE_REJECTED_SUFFIX ".rejected"

typedef enum {
    FW_UPDATE_RESULT_NONE = 0,   // nothing to install
    FW_UPDATE_RESULT_INSTALLED,  // written and the boot slot: restart into it
    FW_UPDATE_RESULT_REFUSED,    // not an image for this board, and will not become one
    FW_UPDATE_RESULT_FAILED,     // it did not get there, and may at another try
} fw_update_result_t;

// Where an image comes from. The calls are made in this order, each once but
// for read(), and all from fw_update_install(). Each wait in them ends.
typedef struct {
    const char *name;                     // "card", "network": for the log
    firmware_update_stage_t first_stage;  // what the screen says until the writing
    uint64_t bytes;                       // how long the image is
    const uint8_t *sha256;  // what its bytes must come to, 32 of them; NULL: nobody has said
    void *ctx;

    // Whether whoever offers it may: FW_UPDATE_INSTALL or why not. NULL: anybody may.
    fw_update_verdict_t (*allowed)(void *ctx);
    esp_err_t (*open)(void *ctx);
    // Up to `cap` bytes of it; 0 at its end, less than 0 when it cannot be read, and `err` why.
    int (*read)(void *ctx, uint8_t *dst, size_t cap, esp_err_t *err);
    void (*close)(void *ctx);  // once open() was called, whatever it said
    // The image is in its slot, and is made the one to boot if this is ESP_OK. NULL: nothing to do.
    esp_err_t (*spent)(void *ctx);
} fw_source_t;

typedef struct {
    const char *source;  // fw_source_t's name
    fw_update_result_t result;
    fw_update_verdict_t verdict;
    int32_t err;       // of the step that failed: an esp_err_t, an errno for the card's file
    const char *step;  // "allowed", "open", "memory", "read", "judge", "begin", "write",
                       // "hash", "end", "spent", "boot", or ""
    uint64_t bytes;
    uint32_t took_ms;
    fw_image_info_t image;
    char slot[17];  // the partition it was written to
} fw_update_attempt_t;

// At boot, after the log: which slot runs, its state and version, and
// whether the other slot holds an image the bootloader rolled back.
void fw_update_boot(const port_log_t *log);

// CHOICE: how much further the fetching and the writing each are when the screen says so again: ten
// redraws of each at the most, beside those of the stages.
#define FW_UPDATE_PROGRESS_STEP_PERCENT 10u

// Runs on the task that installs, at every stage and every step of the fetching and the writing;
// the update goes on when it returns. Must not access the card.
typedef void (*fw_update_progress_fn)(void *ctx, const firmware_update_progress_t *progress);

// Taken by whoever is about to install, and given back once that has failed. False: somebody
// else has it.
bool fw_update_claim(void);
void fw_update_release(void);
bool fw_update_claimed(void);

// Claimed: the image of `source` into the slot not running. Takes seconds: read, erased and
// written as it goes.
fw_update_result_t fw_update_install(const fw_source_t *source, fw_update_progress_fn progress,
                                     void *progress_ctx);

// The card's task, after each mount of `mount_point`: install the card's
// image if there is one, and if nobody else is installing -- a file that
// had to wait is for the next mount.
fw_update_result_t fw_update_from_card(const char *mount_point, fw_update_progress_fn progress,
                                       void *progress_ctx);

// The first frame is on the glass: an image running for the first time
// after an update is confirmed, and the bootloader will not roll it back.
// Nothing for one flashed by esptool, or confirmed already.
void fw_update_confirm_running(void);

// Whether the running image is an update that has not confirmed itself: the
// next reset, whatever its reason, brings the one before it back.
bool fw_update_unconfirmed(void);

// The last attempt since boot; false when there was none.
bool fw_update_last_attempt(fw_update_attempt_t *out);

// "none", "installed", "refused", "failed".
const char *fw_update_result_name(fw_update_result_t result);

// What the bootloader holds of the image in a slot: "new", "pending_verify",
// "valid", "invalid", "aborted", "undefined" -- or "flashed", without an entry
// in otadata to read.
const char *fw_update_slot_state_name(const esp_partition_t *slot);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_FW_UPDATE_H
