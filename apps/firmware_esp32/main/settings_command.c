// SPDX-License-Identifier: Apache-2.0

#include "settings_command.h"

#include <string.h>

settings_command_t settings_command(int argc, char *const *argv, settings_t *s, setting_t *which)
{
    if (argc == 1) {
        return SETTINGS_COMMAND_SHOW;
    }
    if (argc != 3) {
        return SETTINGS_COMMAND_REFUSED;
    }
    for (unsigned i = 0u; i < (unsigned)SETTING_COUNT; ++i) {
        if (strcmp(argv[1], setting_name((setting_t)i)) == 0 &&
            settings_set(s, (setting_t)i, argv[2], strlen(argv[2]))) {
            *which = (setting_t)i;
            return SETTINGS_COMMAND_CHANGED;
        }
    }
    return SETTINGS_COMMAND_REFUSED;
}
