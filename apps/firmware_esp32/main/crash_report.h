// SPDX-License-Identifier: Apache-2.0
//
// A crash's report, from the flash to the card (docs/adr/0063-the-report-of-a-crash.md): the
// dump that a panic left (crash_dump.h) is copied to a file, said in the log, and only then
// cleared. While there is no card it stays, until a later crash writes over it.
//
//   crash/2026-12-30_elf306ea1093.bin     the day it was copied, and the build that crashed, by
//                                         the start of its ELF's SHA-256
//   crash/2026-12-30_elf306ea1093_2.bin   the same build's next that day
//   crash/undated-0001_elf306ea1093.bin   copied without a wall clock
//
// The file is the dump byte for byte, esp-coredump's "raw", and only the ELF with that hash
// decodes it: CLAUDE.md, "Commands".
//
// Two tasks have a part in it. The card's copies, for only it may wait for the card. The event
// loop's clears, for an erasure stops the whole chip, and only the task that drives the panel
// knows that it is not being driven.

#ifndef HAC_APPS_FIRMWARE_ESP32_CRASH_REPORT_H
#define HAC_APPS_FIRMWARE_ESP32_CRASH_REPORT_H

#include <stdbool.h>

#include "domain/civil_time.h"
#include "port_clock.h"
#include "port_files.h"
#include "port_log.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CRASH_REPORT_DIR "crash"
// .gitignore has it, whatever directory a report is copied to.
#define CRASH_REPORT_EXT ".bin"

// CHOICE: the reports of one build in one day that are copied. A firmware that crashes at every
// boot would else fill the card, 30 KB at a time (MEASURED, 2026-12-30); five say what a hundred
// would.
#define CRASH_REPORT_A_DAY 5u

typedef struct {
    const port_clock_t *clock;
    const port_log_t *log;
    const time_zone_t *zone;  // whose day the file is named by
    void (*clear_due)(void);  // wakes the event loop for crash_report_step(); from the card's task
} crash_report_deps_t;

// Once, before the card's task starts. `deps` is copied, what it points to borrowed.
void crash_report_init(const crash_report_deps_t *deps);

// On the card's task, with a card mounted: a report that waits in the flash, copied to it.
// Nothing without one, and on a board whose partition table has no room for any. One that could
// not be copied whole leaves no file and stays in the flash, for the next mount.
void crash_report_to_card(port_files_t *files);

// On the event loop's task, between two redraws, at any time: clears the flash if a report has
// been copied since.
void crash_report_step(void);

// From any task: whether a deep sleep now would come between a report's copy and its clearing,
// so that the next boot copied it again. Never waits.
bool crash_report_busy(void);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_CRASH_REPORT_H
