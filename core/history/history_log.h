// SPDX-License-Identifier: Apache-2.0
//
// Records of the readings, one after another in an area of flash (ports/port_flash.h) that is a
// ring: once it is full, the sector with the oldest gives way to the next ones
// (docs/adr/0062-the-history-of-the-readings.md). A record is written once and never touched
// again, and has a check of its own, so that a loss of power costs the one it met.
//
// A sector begins with a header, whose number is one more than that of the sector filled before
// it: where the ring ends is found by looking at all of them, once a boot, and goes through a deep
// sleep with history_log_kept_t. What some other firmware left there is no header, and is written
// over.
//
// What a record means is history/history.h's.

#ifndef HAC_CORE_HISTORY_HISTORY_LOG_H
#define HAC_CORE_HISTORY_HISTORY_LOG_H

#include <stdbool.h>
#include <stdint.h>

#include "hal_status.h"
#include "port_flash.h"

#ifdef __cplusplus
extern "C" {
#endif

// The quantities of a record (history/history.h).
#define HISTORY_LOG_VALUES 5u

// A value that there was none of.
#define HISTORY_LOG_NONE INT16_MIN

// In the flash, a header and a record alike. A sector of 4 KB has 255 records.
#define HISTORY_LOG_SLOT_BYTES 16u

typedef struct {
    uint32_t utc_s;
    int16_t values[HISTORY_LOG_VALUES];
} history_record_t;

// Where the ring ends: what goes through a deep sleep.
typedef struct {
    bool open;          // that is known
    uint32_t sequence;  // the header's number in the sector being filled; 0: nothing is written yet
    uint32_t sector;
    uint32_t used;  // slots of it, the header's among them
} history_log_kept_t;

typedef struct {
    port_flash_t *flash;
    history_log_kept_t end;
} history_log_t;

void history_log_init(history_log_t *l, port_flash_t *flash);

// After a deep sleep: the end that was kept, so that nobody looks for it again.
void history_log_resume(history_log_t *l, const history_log_kept_t *end);

// Finds the end. HAL_OK too where nothing is written yet, and when it is known already;
// otherwise the flash's answer, and it may be called again.
hal_status_t history_log_open(history_log_t *l);

// `r` after the last one, which opens the log if it is not open. On anything but HAL_OK it may not
// be there, and the next one is written after it.
hal_status_t history_log_append(history_log_t *l, const history_record_t *r);

typedef void (*history_log_visit_fn)(void *ctx, const history_record_t *r);

// The last `newest` records, and as a rule some before them, in the order they were written in;
// those that are not whole are left out. Opens the log if it is not open. On anything but HAL_OK
// some are missing.
hal_status_t history_log_visit(history_log_t *l, uint32_t newest, history_log_visit_fn visit,
                               void *ctx);

// When the oldest record that is still whole was made, 0 if there is none. Opens the log if it is
// not open, and reads as a rule one record.
hal_status_t history_log_oldest(history_log_t *l, uint32_t *utc_s);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_HISTORY_HISTORY_LOG_H
