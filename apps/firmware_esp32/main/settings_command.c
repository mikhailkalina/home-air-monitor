// SPDX-License-Identifier: Apache-2.0

#include "settings_command.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

// Digits alone, and no more of them than any interval has.
#define INTERVAL_DIGITS_MAX 4u

static bool parse_seconds(const char *text, uint32_t *out)
{
    const size_t len = strlen(text);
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

static bool parse_on_off(const char *text, bool *out)
{
    *out = strcmp(text, "on") == 0;
    return *out || strcmp(text, "off") == 0;
}

settings_command_t settings_command(int argc, char *const *argv, settings_t *s)
{
    if (argc == 1) {
        return SETTINGS_COMMAND_SHOW;
    }
    settings_t asked = *s;
    const bool read =
        argc == 3 &&
        ((strcmp(argv[1], "interval") == 0 && parse_seconds(argv[2], &asked.interval_s)) ||
         (strcmp(argv[1], "dynamic") == 0 && parse_on_off(argv[2], &asked.dynamic)));
    if (!read || !settings_valid(&asked)) {
        return SETTINGS_COMMAND_REFUSED;
    }
    *s = asked;
    return SETTINGS_COMMAND_CHANGED;
}
