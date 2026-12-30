// SPDX-License-Identifier: Apache-2.0
//
// Files written to a medium that may be missing, full or failing: what the
// recorder (recorder.h) and the debug log (log_file.h) have in common
// (docs/adr/0024-sd-card-recordings-and-debug-log.md).
//
// A record_medium_t is the medium as one of the two knows it: the state its
// last call left it in, when a full or failing one is tried again, which file
// a time belongs to, and when the buffers are flushed next. A record_file_t is
// one file open for appending and the buffer in front of it. The recorder has
// a file per source, the log one.
//
// Neither logs. record_medium_note() says whether the state changed; what that
// is worth is its caller's to decide.

#ifndef HAC_CORE_RECORDING_RECORD_WRITER_H
#define HAC_CORE_RECORDING_RECORD_WRITER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "domain/civil_time.h"
#include "hal_status.h"
#include "port_files.h"
#include "recording/record_files.h"

#ifdef __cplusplus
extern "C" {
#endif

// --- the medium ------------------------------------------------------------------

typedef enum {
    RECORDER_WAITING = 0,  // nothing to record yet
    RECORDER_ON,           // writing
    RECORDER_NO_MEDIUM,    // no medium: rows are dropped until one is there
    RECORDER_FULL,         // the medium is full: rows are dropped, retried
    RECORDER_FAILED,       // the medium refused otherwise: rows are dropped, retried
} recorder_state_t;

// "waiting", "on", "no_medium", "full", "failed"; never NULL.
const char *recorder_state_name(recorder_state_t state);

typedef struct {
    // Set by the owner; the rest starts as zeroes.
    port_files_t *files;
    const time_zone_t *zone;     // whose midnight turns the files
    const char *dir;             // where the owner's files are
    uint32_t flush_interval_ms;  // the longest a row or line waits in RAM
    uint32_t retry_ms;           // how long a full or failing medium is left alone

    recorder_state_t state;
    hal_status_t last_error;  // what put it in its state, HAL_OK while on
    uint64_t retry_at_ms;     // full or failed: no file is opened before this
    uint64_t last_flush_ms;
    bool flush_clock_started;
    uint32_t undated_seq;  // 0 until an undated file is needed
} record_medium_t;

// Another medium, or the same one back: nothing of what the last one did is said of it, and it is
// not left alone for that.
void record_medium_renew(record_medium_t *m);

// False while a full or failing medium is left alone.
bool record_medium_may_open(const record_medium_t *m, uint64_t now_ms);

// A file was opened: the medium is there and takes what it is given.
void record_medium_opened(record_medium_t *m);

// What any other call answered. A failure puts the medium in its state, and the
// answer is true when that is another state than before. HAL_OK changes nothing.
bool record_medium_note(record_medium_t *m, hal_status_t status, uint64_t now_ms);

// The key of the file that takes what was measured or logged at `wall_ms`: its
// local day, or this boot's undated key while there is no wall clock (0). The
// boot's number is asked of the medium the first time it is needed, and what
// that answered is returned when it could not say.
hal_status_t record_medium_key(record_medium_t *m, uint64_t wall_ms, char key[RECORD_KEY_MAX]);

// The interval between flushes counts from the first row or line, then from
// each flush.
void record_medium_start_flush_clock(record_medium_t *m, uint64_t now_ms);
bool record_medium_flush_due(const record_medium_t *m, uint64_t now_ms);
void record_medium_flushed(record_medium_t *m, uint64_t now_ms);

// --- one file --------------------------------------------------------------------

typedef struct {
    port_files_t *files;
    char *buf;  // the owner's, buf_size bytes
    size_t buf_size;
    size_t buf_len;
    uint32_t buf_lines;  // the rows or lines in it

    port_file_t *file;  // NULL while no file is open
    char path[PORT_FILES_PATH_MAX];
    char key[RECORD_KEY_MAX];
    bool is_new;             // it did not exist before it was opened
    uint64_t file_appended;  // bytes, to the open file
    bool unflushed;          // appended since the last flush

    // Since record_file_init().
    uint32_t lines_written;  // appended to a file
    uint32_t lines_dropped;  // lost to a missing, full or failing medium
    uint64_t bytes_written;
} record_file_t;

void record_file_init(record_file_t *f, port_files_t *files, char *buf, size_t buf_size);

// Opens `path`, a file of `key`. `is_new` says the caller knows that no such
// file was there: one that a failing medium leaves empty is then removed
// again, so that a full card is not littered with them.
hal_status_t record_file_open(record_file_t *f, const char *path, const char *key, bool is_new);

// The first appends the buffer to the file; the second also flushes the file,
// the third also closes it. A failure costs the buffer's lines, counted as
// dropped, and closes the file. With no file open the buffer is empty and there
// is nothing to do: HAL_OK.
hal_status_t record_file_append(record_file_t *f);
hal_status_t record_file_flush(record_file_t *f);
hal_status_t record_file_close(record_file_t *f);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_RECORDING_RECORD_WRITER_H
