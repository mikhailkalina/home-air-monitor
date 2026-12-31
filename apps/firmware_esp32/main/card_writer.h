// SPDX-License-Identifier: Apache-2.0
//
// The task that owns the microSD card (docs/adr/0024-sd-card-recordings-and-
// debug-log.md). Everything that waits on the card happens here and nowhere
// else: mounting it, the sensor recordings (core/recording/recorder.h), the
// debug log drained from log_tee's ring (core/recording/log_file.h), keeping
// both within their bounds. The event loop only posts what the recorder's
// watch found (card_writer_post(): a copy into a queue, never a wait), the
// console asks for a mount, an eject or a status through
// card_writer_request(), which this task answers between its own work, and
// whoever stands at the card's page through card_writer_ask(). What there is to say of the
// card is in card_writer_facts(), for the screens (docs/adr/0064-the-card-on-the-screen.md).
//
// No card is a normal state: an automatic mount is tried at start and every
// CARD_WRITER_MOUNT_RETRY_MS, quietly, and a change of state -- no card,
// mounted, lost, ejected -- is logged once. While no card is mounted the log
// stays in the ring, its oldest lines kept, for a card inserted later. One that was ejected is
// not mounted by itself, after a deep sleep neither: it is somebody's to give back.
//
// The card can also be lent to a PC as a USB disk (docs/adr/0036-the-card-
// as-a-usb-disk.md): CARD_WRITER_LEND, or the board's button held for
// USB_DISK_BUTTON_HOLD_MS, but not while USB is out. The files are closed and the filesystem
// unmounted, the USB PHY leaves USB-Serial-JTAG -- the console and the log go
// with it -- and this task runs TinyUSB in place of its own wait, the host's
// reads and writes with it, until the host ejects the disk or is gone, or the
// button is pressed (usb_disk_pure.h). Then the PHY goes back to
// USB-Serial-JTAG and the card is mounted again. Meanwhile the recorder's
// rows are dropped and counted, as with no card, and the log stays in the
// ring.
//
// At every mount but a wake's it looks for firmware (fw_update.h) and for what a crash left
// (crash_report.h).
//
// Before a battery's deep sleep the task puts the card away
// (card_writer_put_away(), docs/adr/0053): everything that waits for it written, the
// files closed so that the next boot's rows go on in them, the card unmounted. The wake
// that follows (deps.for_a_wake) leaves the card alone until then: a sample or two and
// some lines of the log are written at once, in one mount, not beside the sensors.

#ifndef HAC_APPS_FIRMWARE_ESP32_CARD_WRITER_H
#define HAC_APPS_FIRMWARE_ESP32_CARD_WRITER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#include "adp_sd.h"
#include "domain/card.h"
#include "domain/civil_time.h"
#include "fw_update.h"
#include "hal_status.h"
#include "port_clock.h"
#include "port_log.h"
#include "port_power.h"
#include "recording/log_file.h"
#include "recording/recorder.h"
#include "usb_disk.h"

#ifdef __cplusplus
extern "C" {
#endif

// CHOICE: how often an absent card is looked for again. Each attempt is the
// SD driver's initialisation timing out against an empty slot -- some
// hundreds of milliseconds of this task and the SPI bus, nothing logged. A
// minute finds a card inserted without sd_mount soon enough.
#define CARD_WRITER_MOUNT_RETRY_MS 60000u

// CHOICE: the same at a battery's wakes, where an attempt costs what a tenth of a
// measurement does and there are 288 a day.
#define CARD_WRITER_MOUNT_RETRY_ON_BATTERY_MS (60u * 60u * 1000u)

// CHOICE: how long card_writer_put_away() waits for the card. A mount and a dozen lines
// take well under a second, and the slowest flush in two months was 0.4 s; past this the
// board sleeps without it, for awake it drains the cell.
#define CARD_WRITER_PUT_AWAY_MS 5000u

// CHOICE: how long the debug log waits for the wall clock before lines
// without one go to an undated file. main.c sets the clock from the RTC
// about a second after boot; waiting lets the boot's lines carry their real
// time, worked back from the clock once it is set.
#define CARD_WRITER_LOG_CLOCK_GRACE_MS 15000u

// CHOICE: how often the task wakes with nothing posted, to drain the log and
// flush. A quarter second keeps the console's requests prompt.
#define CARD_WRITER_TICK_MS 250u

// CHOICE: the recorder events the queue holds -- one per source per poll,
// so this is minutes of sensor cycles if the card stalls.
#define CARD_WRITER_QUEUE_DEPTH 16u

// CHOICE: how often the task logs what it has written, so an unattended
// run's own log says how the card kept up.
#define CARD_WRITER_STATS_INTERVAL_MS (60u * 60u * 1000u)

// CHOICE: from a mount to the first count of the card's free space, and between two of them. On
// a card whose FSINFO sector does not hold the number the first reads the whole FAT, some 5 s of
// this task (MEASURED 2026-10-16, 16 GB): not beside what a boot does on the card. Every later
// one reads a word of FatFs', and after a deep sleep the first does too: at once then, and at each
// wake that writes to the card.
#define CARD_WRITER_COUNT_FREE_AFTER_MS 10000u
#define CARD_WRITER_COUNT_FREE_INTERVAL_MS 60000u

typedef struct {
    const port_clock_t *clock;
    const port_log_t *log;
    adp_sd_t *sd;               // adp_sd_init()-ed
    const port_power_t *power;  // whether USB is in; its source() is called on the card's task
    recorder_t *recorder;       // recorder_init()-ed over adp_sd's port, sources added; NULL ...
    log_file_t *log_file;       // log_file_init()-ed over adp_sd's port; ... for no memory
    fw_update_progress_fn update_progress;
    void *update_progress_ctx;
    void (*usb_disk_changed)(void);  // card_writer_usb_disk() has; may be NULL
    bool for_a_wake;                 // a battery's wake: nothing but card_writer_put_away()
} card_writer_deps_t;

// Starts the task. `deps` is copied; what it points to is borrowed for the
// life of the firmware. False when the queue or the task cannot be made, or without a recorder or a
// log file: every call below then answers at once, as one that has no task.
bool card_writer_start(const card_writer_deps_t *deps, uint32_t stack_bytes, int priority,
                       int core_id);

// From the event loop: hands the recorder's events to the task. Never waits;
// an event that does not fit in the queue is dropped and counted.
void card_writer_post(const recorder_event_t *events, size_t count);

typedef enum {
    CARD_WRITER_STATUS = 0,
    // The status and the card's free space, which the first time after a
    // mount may take FATFS seconds to count (adp_sd_card_info()).
    CARD_WRITER_SPACE,
    CARD_WRITER_MOUNT,  // mount now, with ESP-IDF's SD lines on the console
    // Flush, close, unmount: safe to remove, and no automatic mount until MOUNT, a USB disk's
    // return or a boot that no deep sleep was before. Any failure but a full card's, whose last
    // rows are lost either way, and it is not said to be: what is still there is used on.
    CARD_WRITER_EJECT,
    // Lend the card as a USB disk: answered once the card is ready for it,
    // the PHY switched USB_DISK_SWITCH_DELAY_MS later. HAL_ERR_NOT_FOUND with
    // no card, HAL_ERR_BUSY when lent already. While lent every command but
    // STATUS and SPACE is refused HAL_ERR_BUSY -- not that the console, gone
    // with USB-Serial-JTAG, can ask.
    CARD_WRITER_LEND,
    CARD_WRITER_PUT_AWAY,  // card_writer_put_away()'s; without an answer in `out`
} card_writer_cmd_t;

#define CARD_WRITER_DIRS 2u

typedef struct {
    hal_status_t result;  // of the command

    adp_sd_state_t sd_state;
    esp_err_t last_mount_err;
    uint32_t mount_attempts;
    uint32_t mounts;
    bool have_card;
    adp_sd_card_info_t card;
    const char *card_type;  // card_facts_t's
    struct {
        const char *dir;
        uint32_t files;
        uint64_t bytes;
    } dirs[CARD_WRITER_DIRS];

    recorder_state_t rec_state;
    hal_status_t rec_error;
    size_t source_count;
    struct {
        uint8_t id;
        char tag[RECORD_TAG_MAX];
        char path[PORT_FILES_PATH_MAX];  // "" while no file is open
        uint32_t rows_written;
        uint32_t rows_dropped;
        uint64_t bytes_written;
    } sources[RECORDER_MAX_SOURCES];
    uint32_t rec_files_removed;

    recorder_state_t log_state;
    char log_path[PORT_FILES_PATH_MAX];
    uint32_t log_lines_written;
    uint32_t log_lines_dropped;  // a missing or full card, and the ring overflowing
    uint64_t log_bytes_written;
    uint32_t ring_used;
    uint32_t ring_high_water;
    uint32_t ring_dropped_total;

    uint32_t events_posted;
    uint32_t events_dropped;
    uint32_t post_max_us;  // the longest card_writer_post() took the event loop
    uint32_t slowest_write_us;
    uint32_t slowest_flush_us;
    uint32_t stack_free_min_bytes;

    usb_disk_stats_t usb;  // the last USB disk session, or none (usb.sessions 0)
} card_writer_status_t;

// From another task (the console), one at a time: runs `cmd` on the card's
// task and fills `out`. HAL_ERR_TIMEOUT when no answer comes within
// `timeout_ms`; the command still runs once its turn comes, and `out` is
// filled then, so it must stay valid -- static storage, as the console has.
// HAL_ERR_NOT_READY without a task.
hal_status_t card_writer_request(card_writer_cmd_t cmd, card_writer_status_t *out,
                                 uint32_t timeout_ms);

// From the event loop before a deep sleep, and from whoever is about to restart the board: the
// card put away, the task done for this boot. Waits CARD_WRITER_PUT_AWAY_MS at most, and then the
// boot after it starts new files. False if it was not done by then, or there is no task. Beside a
// request of the console's one of the two may wait in vain, to its end.
bool card_writer_put_away(void);

// From the event loop: what somebody at the screen asks of the card, one thing at a time. Never
// waits: card_writer_facts() says at once that it is under way, then what came of it. False when
// it is not to be: something is under way already, or there is no task that would do it.
bool card_writer_ask(card_work_t work);

// From any task: whether the card's task has something under way that a deep sleep would
// spoil: its first look at the card, an update being installed, the card lent, what
// card_writer_ask() was for. Never waits.
bool card_writer_busy(void);

// From any task: whether the USB cable is the card's now, a disk to whatever PC is there
// (docs/adr/0036-the-card-as-a-usb-disk.md). Never waits.
bool card_writer_usb_disk(void);

typedef struct {
    recorder_state_t recorder;
    // CARD_MEDIUM_NO_OWNER once card_writer_start() has failed. Its free space is what FatFs keeps,
    // some tens of MB too high (docs/hardware/board_log.md, "The free space `sd` prints is too
    // high").
    card_facts_t card;
} card_writer_facts_t;

// From any task: the recordings and their card, as the card's task last saw them -- at most
// CARD_WRITER_TICK_MS ago while it has the card mounted. In a battery's wake, whose task does
// nothing until the last, and before the first look of any boot, what the one before the deep
// sleep left; after any other start nothing is known yet, and then CARD_MEDIUM_UNKNOWN. Never waits
// longer than another task copies as much.
void card_writer_facts(card_writer_facts_t *out);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_CARD_WRITER_H
