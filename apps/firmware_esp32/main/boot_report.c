// SPDX-License-Identifier: Apache-2.0

#include "boot_report.h"

#include <stddef.h>
#include <stdint.h>

#include "sdkconfig.h"

#include "esp_heap_caps.h"
#include "esp_rom_sys.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"  // uxTaskGetStackHighWaterMark(): app_main's own stack

#include "port_clock_contract.h"
#include "port_log_contract.h"

static const char *reset_reason_name(esp_reset_reason_t reason)
{
    switch (reason) {
        case ESP_RST_POWERON:
            return "power_on";
        case ESP_RST_EXT:
            return "external_pin";
        case ESP_RST_SW:
            return "software";
        case ESP_RST_PANIC:
            return "panic";
        case ESP_RST_INT_WDT:
            return "interrupt_watchdog";
        case ESP_RST_TASK_WDT:
            return "task_watchdog";
        case ESP_RST_WDT:
            return "other_watchdog";
        case ESP_RST_DEEPSLEEP:
            return "deep_sleep";
        case ESP_RST_BROWNOUT:
            return "BROWNOUT";
        case ESP_RST_SDIO:
            return "sdio";
        case ESP_RST_USB:
            return "usb";
        case ESP_RST_JTAG:
            return "jtag";
        case ESP_RST_EFUSE:
            return "efuse";
        case ESP_RST_PWR_GLITCH:
            return "POWER_GLITCH";
        case ESP_RST_CPU_LOCKUP:
            return "cpu_lockup";
        default:
            return "unknown";
    }
}

// The ROM prints the same as its first line ("rst:0x.. (...)"), but over
// USB-Serial-JTAG that line is usually lost: a chip reset drops the USB device,
// and the terminal is not listening again until the ROM is long done -- every
// boot of the phase-3a reboot loop (2026-10-15) arrived without it. `rom_code`
// is the ROM's own number, as in that line: 1 power-on, 12 esp_restart(), 15
// brownout, 21 a reset from the USB host (DTR/RTS), 23 power glitch.
void boot_report_reset(const port_log_t *log)
{
    const esp_reset_reason_t reason = esp_reset_reason();
    const log_field_t fields[] = {
        log_str("reason", reset_reason_name(reason)),
        log_i64("rom_code", (int64_t)esp_rom_get_reset_reason(0)),
    };
    port_log_write(log, LOG_LEVEL_INFO, "main", "previous reset", fields,
                   sizeof(fields) / sizeof(fields[0]));
}

void boot_report_memory(const port_log_t *log)
{
    const size_t free_heap = heap_caps_get_free_size(MALLOC_CAP_DEFAULT);
    const size_t free_internal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    const size_t free_psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    const size_t largest_psram_block = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);

    const log_field_t fields[] = {
        log_u64("free_heap_bytes", free_heap),
        log_u64("free_internal_bytes", free_internal),
        log_u64("free_psram_bytes", free_psram),
        log_u64("largest_free_psram_block_bytes", largest_psram_block),
    };
    port_log_write(log, LOG_LEVEL_INFO, "main", "memory budget at startup", fields,
                   sizeof(fields) / sizeof(fields[0]));
}

typedef struct {
    const port_log_t *log;
    const char *tag;
} contract_ctx_t;

static void contract_report(void *ctx_v, const char *check, bool ok)
{
    const contract_ctx_t *ctx = (const contract_ctx_t *)ctx_v;
    const log_field_t fields[] = {log_bool("ok", ok)};
    port_log_write(ctx->log, ok ? LOG_LEVEL_DEBUG : LOG_LEVEL_ERROR, ctx->tag, check, fields, 1u);
}

void boot_report_contracts(const port_clock_t *clock, const port_log_t *log)
{
    contract_ctx_t clock_ctx = {.log = log, .tag = "contract.port_clock"};
    const unsigned clock_failures = port_clock_contract_run(clock, contract_report, &clock_ctx);

    contract_ctx_t log_ctx = {.log = log, .tag = "contract.port_log"};
    const unsigned log_failures = port_log_contract_run(log, contract_report, &log_ctx);

    const log_field_t tally_fields[] = {
        log_u64("port_clock_failures", clock_failures),
        log_u64("port_log_failures", log_failures),
    };
    const log_level_t level =
        (clock_failures == 0u && log_failures == 0u) ? LOG_LEVEL_INFO : LOG_LEVEL_ERROR;
    port_log_write(log, level, "contract", "contract suites complete", tally_fields,
                   sizeof(tally_fields) / sizeof(tally_fields[0]));
}

// Its own frame is above app_main()'s at the end of the boot, so it reads the
// deepest point of everything before. uxTaskGetStackHighWaterMark() counts
// bytes on ESP-IDF's Xtensa port (event_loop.c, log_stack_low()).
void boot_report_main_stack(const port_log_t *log)
{
    const log_field_t fields[] = {
        log_u64("stack_free_min_bytes", (uint64_t)uxTaskGetStackHighWaterMark(NULL)),
        log_u64("stack_bytes", (uint64_t)CONFIG_ESP_MAIN_TASK_STACK_SIZE),
    };
    port_log_write(log, LOG_LEVEL_INFO, "main", "app_main: stack low-water mark", fields, 2u);
}
