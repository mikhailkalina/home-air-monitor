// SPDX-License-Identifier: Apache-2.0
//
// What the owner sets, and where it is kept: two settings, both for a battery
// (docs/phase-5-plan.md, "The interval and the dynamic mode"). On USB the device
// measures all the time and neither applies.

#ifndef HAC_CORE_CONFIG_SETTINGS_H
#define HAC_CORE_CONFIG_SETTINGS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hal_status.h"
#include "port_storage.h"

#ifdef __cplusplus
extern "C" {
#endif

// CHOICE, the owner's of 2026-12-22: from how live the readings are to how long the
// cell lasts. Five minutes is the interval both sensors' makers design for.
#define SETTINGS_INTERVAL_MIN_S 60u
#define SETTINGS_INTERVAL_MAX_S 600u
#define SETTINGS_INTERVAL_DEFAULT_S 300u

typedef struct {
    // From one full measurement to the next.
    uint32_t interval_s;
    // Between two of them, quick looks at temperature and humidity, and a full
    // measurement as soon as either has moved (core/app/duty_cycle.h). On by default:
    // they triple the wakes, and a wake with a look costs 7 mC, measured, against a
    // measurement's 93 (docs/adr/0053-deep-sleep-on-the-board.md).
    bool dynamic;
} settings_t;

typedef enum {
    SETTING_INTERVAL = 0,
    SETTING_DYNAMIC,
    SETTING_COUNT,
} setting_t;

// A setting's name wherever one is named: at the console, in the MQTT topic of its command
// and in the state message (core/reporting/).
#define SETTING_INTERVAL_NAME "interval"
#define SETTING_DYNAMIC_NAME "dynamic"

// NULL out of range.
const char *setting_name(setting_t setting);

// "on" or "off", as `dynamic` is written and read.
const char *settings_on_off(bool on);

// `len` characters of `text` as what `setting` is to be, into `s`: whole seconds in digits
// alone, or "on" or "off". False for anything else, and for an interval out of its limits:
// `s` is then as it was.
bool settings_set(settings_t *s, setting_t setting, const char *text, size_t len);

settings_t settings_default(void);

bool settings_valid(const settings_t *s);

// The settings kept in `storage`; the defaults while none are, or while what is kept
// is no longer valid.
settings_t settings_load(port_storage_t *storage);

// HAL_ERR_INVALID_ARG for settings that are not valid; otherwise the storage's
// answer, the old ones staying if it is not HAL_OK.
hal_status_t settings_save(port_storage_t *storage, const settings_t *s);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_CONFIG_SETTINGS_H
