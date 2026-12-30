// SPDX-License-Identifier: Apache-2.0
//
// What ESP-IDF's panic handler leaves of a crash (docs/adr/0063-the-report-of-a-crash.md): a
// core dump in the partition `coredump`, written at a panic and at the watchdog's restart. This
// is the access to it, over ESP-IDF; what is done with it, and when, is crash_report.h's.
//
// A dump holds the stack of every task, and with them whatever a task had there: the network's
// password can be in one. Neither a dump nor a file made of one leaves the owner's hands.

#ifndef HAC_APPS_FIRMWARE_ESP32_CRASH_DUMP_H
#define HAC_APPS_FIRMWARE_ESP32_CRASH_DUMP_H

#include <stddef.h>
#include <stdint.h>

#include "hal_status.h"

#ifdef __cplusplus
extern "C" {
#endif

// How many characters of its ELF's SHA-256 an image carries, ESP-IDF's
// CONFIG_APP_RETRIEVE_LEN_ELF_SHA: what it prints at a boot as "ELF file SHA256".
#define CRASH_DUMP_ELF_HASH_LEN 9u

#define CRASH_DUMP_TASK_BYTES 16u
#define CRASH_DUMP_REASON_BYTES 140u  // CHOICE: a line of the log has room for no more
#define CRASH_DUMP_CALLS_MAX 16u      // as many as ESP-IDF follows

// The partition's bytes as they are in the flash.
typedef struct {
    const uint8_t *bytes;
    size_t size;
} crash_dump_area_t;

// What the dump says of the crash. The build is the one that crashed, which need not be the one
// that runs now: an update that did not start has been rolled back.
typedef struct {
    char elf_hash[CRASH_DUMP_ELF_HASH_LEN + 1u];  // lower case; "" if there is none
    char task[CRASH_DUMP_TASK_BYTES];             // on the core that panicked
    char reason[CRASH_DUMP_REASON_BYTES];  // the panic's own words; "" for a processor's exception
    uint32_t cause;                        // of an exception: EXCCAUSE, 28 and 29 a bad address
    uint32_t address;                      // ... and that address. With a reason, neither counts
    uint32_t calls[CRASH_DUMP_CALLS_MAX];  // where it was, the innermost first
    size_t call_count;
} crash_dump_facts_t;

// The partition mapped into the address space, not read: a read stops both cores for as long as
// it takes, and a panel being driven with them (ports/port_flash.h). Until crash_dump_close().
// HAL_ERR_NOT_FOUND on a board whose partition table has none, a normal state.
hal_status_t crash_dump_open(crash_dump_area_t *out);
void crash_dump_close(void);

// Only of a dump that has been found whole, and not while the area is open: ESP-IDF maps the
// partition itself for it. What the dump does not say is left empty.
void crash_dump_facts(crash_dump_facts_t *out);

// After it there is no dump: the first sector erased, which holds its length. Everything stands
// still for some tens of milliseconds, so only on the event loop's task, which drives the panel.
hal_status_t crash_dump_clear(void);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_CRASH_DUMP_H
