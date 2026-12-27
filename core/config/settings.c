// SPDX-License-Identifier: Apache-2.0

#include "config/settings.h"

#include <string.h>

#define SETTINGS_KEY "settings"

// No more digits than any interval has.
#define INTERVAL_DIGITS_MAX 4u

// What is stored: of fixed widths, with no padding to hold rubbish.
typedef struct {
    uint32_t interval_s;
    uint32_t dynamic;
} settings_record_t;

const char *setting_name(setting_t setting)
{
    switch (setting) {
        case SETTING_INTERVAL:
            return SETTING_INTERVAL_NAME;
        case SETTING_DYNAMIC:
            return SETTING_DYNAMIC_NAME;
        case SETTING_COUNT:
        default:
            return NULL;
    }
}

const char *settings_on_off(bool on)
{
    return on ? "on" : "off";
}

static bool parse_seconds(const char *text, size_t len, uint32_t *out)
{
    if (len == 0u || len > INTERVAL_DIGITS_MAX) {
        return false;
    }
    uint32_t value = 0u;
    for (size_t i = 0u; i < len; ++i) {
        if (text[i] < '0' || text[i] > '9') {
            return false;
        }
        value = value * 10u + (uint32_t)(text[i] - '0');
    }
    *out = value;
    return true;
}

static bool is_word(const char *text, size_t len, const char *word)
{
    return len == strlen(word) && memcmp(text, word, len) == 0;
}

static bool parse_on_off(const char *text, size_t len, bool *out)
{
    *out = is_word(text, len, settings_on_off(true));
    return *out || is_word(text, len, settings_on_off(false));
}

bool settings_set(settings_t *s, setting_t setting, const char *text, size_t len)
{
    settings_t asked = *s;
    const bool read =
        (setting == SETTING_INTERVAL && parse_seconds(text, len, &asked.interval_s)) ||
        (setting == SETTING_DYNAMIC && parse_on_off(text, len, &asked.dynamic));
    if (!read || !settings_valid(&asked)) {
        return false;
    }
    *s = asked;
    return true;
}

settings_t settings_default(void)
{
    const settings_t s = {.interval_s = SETTINGS_INTERVAL_DEFAULT_S, .dynamic = true};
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
