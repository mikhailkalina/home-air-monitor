// SPDX-License-Identifier: Apache-2.0
//
// Counts what the core does while the device is on its battery, as its composition hears
// of it (core/app/app_core.h, app_observer_t and app_hooks_t), into what energy_model.h
// charges for. The simulator's summary and the scenario tests count alike.

#ifndef HAC_PLATFORM_HOST_ENERGY_METER_H
#define HAC_PLATFORM_HOST_ENERGY_METER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app/app_core.h"
#include "app/duty_cycle.h"
#include "energy_model.h"
#include "recording/recorder.h"
#include "reporting/reporter.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    energy_use_t use;
    uint8_t co2_id;   // the SCD41's among the sources; any other is the BME680's
    bool on_battery;  // off it nothing is counted
    bool written;     // this wake's rows are on the card already
    uint64_t report_began_ms;
} energy_meter_t;

void energy_meter_init(energy_meter_t *m, uint8_t co2_id);

void energy_meter_supply(energy_meter_t *m, power_source_t source);

// `ms` more have passed, asleep or awake; and the device has woken from a deep sleep.
void energy_meter_time(energy_meter_t *m, uint64_t ms);
void energy_meter_woke(energy_meter_t *m);

// The hook's and the observer's, as they come.
void energy_meter_samples(energy_meter_t *m, const recorder_event_t *events, size_t count);
void energy_meter_paced(energy_meter_t *m, const duty_cycle_note_t *note);
void energy_meter_reported(energy_meter_t *m, const reporter_note_t *note, uint64_t now_ms);
void energy_meter_redrawn(energy_meter_t *m, const app_redraw_t *r);

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_HOST_ENERGY_METER_H
