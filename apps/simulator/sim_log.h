// SPDX-License-Identifier: Apache-2.0
//
// What the simulator prints of what the core does (core/app/app_core.h,
// app_observer_t): a [policy] line for each redraw and how it ended, a [screen]
// line for a tap and for each change of screen, [publish] for what went over
// MQTT, [history] for how its flash answers, [link] for the network the screen shows, [power] for
// what the supply asks, [pace] for a battery's extra measurements and looks. The CLI tests read
// these. What of it costs a battery is counted on the way.

#ifndef HAC_APPS_SIMULATOR_SIM_LOG_H
#define HAC_APPS_SIMULATOR_SIM_LOG_H

#include <stdint.h>

#include "app/app_core.h"
#include "energy_meter.h"
#include "epd_model.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const epd_model_t *panel;  // how long each flush takes on the glass
    uint64_t panel_before_ms;  // its time before the redraw under way
    energy_meter_t *meter;     // or NULL: no power port, nothing to count for
} sim_log_t;

app_observer_t sim_log_observer(sim_log_t *l);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_SIMULATOR_SIM_LOG_H
