// SPDX-License-Identifier: Apache-2.0
//
// The console's `settings` command read into the owner's two settings
// (core/config/settings.h), without ESP-IDF, so that the host tests it
// (tests/unit/test_settings_command.c). console.c prints and stores.
//
//   settings                      what they are
//   settings interval <seconds>   SETTINGS_INTERVAL_MIN_S to _MAX_S
//   settings dynamic on|off

#ifndef HAC_APPS_FIRMWARE_ESP32_SETTINGS_COMMAND_H
#define HAC_APPS_FIRMWARE_ESP32_SETTINGS_COMMAND_H

#include "config/settings.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SETTINGS_COMMAND_SHOW = 0,  // nothing asked for but to see them
    SETTINGS_COMMAND_CHANGED,   // `s` as asked for: `which` is to be stored
    SETTINGS_COMMAND_REFUSED,   // neither of the forms above, or out of range: `s` as it was
} settings_command_t;

// `argv` as the console gives it, the command's own name first. `s` holds the settings as
// they are. `*which` is the one changed, to argv[2]; left alone by the other answers.
settings_command_t settings_command(int argc, char *const *argv, settings_t *s, setting_t *which);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_SETTINGS_COMMAND_H
