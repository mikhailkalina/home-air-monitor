// SPDX-License-Identifier: Apache-2.0
//
// What the diagnostics screen draws from (core/ui/diagnostics_view.h's
// diag_facts_t), read out of the modules that know it: the sensor manager's
// slots, the recorder's state, the reporter's status. The screen knows none
// of them, and they know nothing of the screen
// (docs/adr/0046-one-direction-between-the-cores-directories.md).
//
// Pure: no allocation, no I/O.

#ifndef HAC_CORE_APP_DIAGNOSTICS_FACTS_H
#define HAC_CORE_APP_DIAGNOSTICS_FACTS_H

#include "recording/recorder.h"
#include "reporting/reporter.h"
#include "sensing/sensor_manager.h"
#include "ui/diagnostics_view.h"

#ifdef __cplusplus
extern "C" {
#endif

// The sources `m` drives, in the order they were added, into facts->sources
// and facts->source_count, and how the numbers it merged go on, into
// facts->follows. NULL: none.
void diagnostics_facts_sources(diag_facts_t *facts, const sensor_manager_t *m);

// The state of a recorder that is there; DIAG_RECORDER_NONE is for a
// composition without one.
diag_recorder_state_t diagnostics_facts_recorder(recorder_state_t state);

// The reporter and its network, into facts->network. NULL, or a reporter that
// is off: no telemetry.
void diagnostics_facts_network(diag_facts_t *facts, const reporter_status_t *status);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_APP_DIAGNOSTICS_FACTS_H
