// SPDX-License-Identifier: Apache-2.0

#include "config/settings.h"

#include <string.h>

#define SETTINGS_KEY "settings"

// What is stored: of fixed widths, with no padding to hold rubbish.
typedef struct {
    uint32_t interval_s;
    uint32_t dynamic;
} settings_record_t;

settings_t settings_default(void)
{
    const settings_t s = {.interval_s = SETTINGS_INTERVAL_DEFAULT_S, .dynamic = false};
    return s;
}

bool settings_valid(const settings_t *s)
{
    return s->interval_s >= SETTINGS_INTERVAL_MIN_S && s->interval_s <= SETTINGS_INTERVAL_MAX_S;
}

settings_t settings_load(port_storage_t *storage)
{
    settings_record_t record;
    memset(&record, 0, sizeof(record));
    if (storage->kv_get(storage, SETTINGS_KEY, &record, sizeof(record)) != HAL_OK) {
        return settings_default();
    }
    const settings_t s = {.interval_s = record.interval_s, .dynamic = record.dynamic != 0u};
    return settings_valid(&s) ? s : settings_default();
}

hal_status_t settings_save(port_storage_t *storage, const settings_t *s)
{
    if (!settings_valid(s)) {
        return HAL_ERR_INVALID_ARG;
    }
    const settings_record_t record = {.interval_s = s->interval_s, .dynamic = s->dynamic ? 1u : 0u};
    return storage->kv_set(storage, SETTINGS_KEY, &record, sizeof(record));
}
