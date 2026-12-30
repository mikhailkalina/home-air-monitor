// SPDX-License-Identifier: Apache-2.0

#include "crash_dump.h"

#include <stdbool.h>
#include <string.h>

#include "sdkconfig.h"

#include "esp_assert.h"
#include "esp_core_dump.h"
#include "esp_err.h"
#include "esp_partition.h"

// A default added to sdkconfig.defaults does not reach an sdkconfig that already exists
// (CLAUDE.md), and without these a crash would leave nothing, in silence.
#if !CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH || !CONFIG_ESP_COREDUMP_DATA_FORMAT_ELF || \
    !CONFIG_ESP_COREDUMP_CHECKSUM_CRC32
#error "crash_dump needs ESP-IDF's core dump in flash: regenerate this build's sdkconfig"
#endif

// With it a crash after the first would be dropped until the whole partition had been erased,
// and crash_dump_clear() erases a sector.
#if CONFIG_ESP_COREDUMP_FLASH_NO_OVERWRITE
#error "crash_dump_clear() does not serve CONFIG_ESP_COREDUMP_FLASH_NO_OVERWRITE"
#endif

ESP_STATIC_ASSERT(CONFIG_APP_RETRIEVE_LEN_ELF_SHA == CRASH_DUMP_ELF_HASH_LEN, "the ELF's hash");

static esp_partition_mmap_handle_t s_mapping;

static const esp_partition_t *partition(void)
{
    return esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP,
                                    NULL);
}

hal_status_t crash_dump_open(crash_dump_area_t *out)
{
    memset(out, 0, sizeof(*out));
    const esp_partition_t *p = partition();
    if (p == NULL) {
        return HAL_ERR_NOT_FOUND;
    }
    const void *bytes = NULL;
    if (esp_partition_mmap(p, 0u, p->size, ESP_PARTITION_MMAP_DATA, &bytes, &s_mapping) != ESP_OK) {
        return HAL_ERR_IO;
    }
    out->bytes = bytes;
    out->size = p->size;
    return HAL_OK;
}

void crash_dump_close(void)
{
    esp_partition_munmap(s_mapping);
}

void crash_dump_facts(crash_dump_facts_t *out)
{
    memset(out, 0, sizeof(*out));
    if (esp_core_dump_get_panic_reason(out->reason, sizeof(out->reason)) != ESP_OK) {
        out->reason[0] = '\0';
    }
    // Zeroed: ESP-IDF fills what it finds.
    esp_core_dump_summary_t s = {0};
    if (esp_core_dump_get_summary(&s) != ESP_OK) {
        return;
    }
    memcpy(out->elf_hash, s.app_elf_sha256, CRASH_DUMP_ELF_HASH_LEN);
    memcpy(out->task, s.exc_task, sizeof(out->task) - 1u);
    out->cause = s.ex_info.exc_cause;
    out->address = s.ex_info.exc_vaddr;
    const size_t depth = s.exc_bt_info.depth;
    out->call_count = (depth < CRASH_DUMP_CALLS_MAX) ? depth : CRASH_DUMP_CALLS_MAX;
    memcpy(out->calls, s.exc_bt_info.bt, out->call_count * sizeof(out->calls[0]));
}

hal_status_t crash_dump_clear(void)
{
    const esp_partition_t *p = partition();
    if (p == NULL) {
        return HAL_ERR_NOT_FOUND;
    }
    // Not esp_core_dump_image_erase(), which erases the whole megabyte.
    return (esp_partition_erase_range(p, 0u, p->erase_size) == ESP_OK) ? HAL_OK : HAL_ERR_IO;
}
