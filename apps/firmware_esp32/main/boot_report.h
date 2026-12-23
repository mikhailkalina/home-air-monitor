// SPDX-License-Identifier: Apache-2.0
//
// What a boot says about itself in the log: why the chip was reset, the memory
// there is, whether the clock and the log keep their contracts on this board,
// and how close app_main() came to its stack's end.

#ifndef HAC_APPS_FIRMWARE_ESP32_BOOT_REPORT_H
#define HAC_APPS_FIRMWARE_ESP32_BOOT_REPORT_H

#include "port_clock.h"
#include "port_log.h"

#ifdef __cplusplus
extern "C" {
#endif

// Why the chip last reset, in the app's own log.
void boot_report_reset(const port_log_t *log);

// The free heap before anything is brought up.
void boot_report_memory(const port_log_t *log);

// Runs port_clock_contract_run() and port_log_contract_run() against the
// adapters this firmware runs on, once (docs/adr/0005-contract-suites-run-at-boot.md).
// The bodies are the ones tests/contract/ runs on the host.
void boot_report_contracts(const port_clock_t *clock, const port_log_t *log);

// app_main()'s least free stack, as it returns: the margin the boot left on the
// main task's stack, which nothing showed until 128 bytes more of its frame
// overflowed ESP-IDF's default 3,584 inside EPDiy's init (2026-11-08,
// docs/hardware/board_notes.md, "The battery gauge on the board").
void boot_report_main_stack(const port_log_t *log);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_BOOT_REPORT_H
