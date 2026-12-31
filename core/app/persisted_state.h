// SPDX-License-Identifier: Apache-2.0
//
// Everything the core goes on with after a deep sleep, in one block for
// port_storage's retained memory (docs/architecture.md 4.2,
// docs/adr/0051-what-survives-a-deep-sleep.md). A deep sleep ends in a cold boot:
// what is not here is as after a power-on.
//
// Each module says itself what it keeps (its *_kept_t); this is the envelope that
// says whether the block may be believed. Not in domain/, whose other headers know
// nothing of the modules above them.

#ifndef HAC_CORE_APP_PERSISTED_STATE_H
#define HAC_CORE_APP_PERSISTED_STATE_H

#include <stdbool.h>
#include <stdint.h>

#include "app/duty_cycle.h"
#include "app/power_status.h"
#include "app/update_policy.h"
#include "config/look.h"
#include "domain/measurement.h"
#include "history/history.h"
#include "port_storage.h"
#include "recording/recorder.h"
#include "reporting/reporter.h"
#include "sensing/sensor_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

// Raised by a change of what any field means that leaves the size as it is; a change
// of size is seen without it (port_storage_t's retained_get()).
#define PERSISTED_STATE_VERSION 16u

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint64_t saved_ms;  // the clock's, which goes on through the sleep
    uint32_t sleeps;    // deep sleeps since the last cold start, this one among them

    sensor_manager_kept_t sensors;
    look_t look;  // which the frame on the glass was drawn in
    update_policy_kept_t policy;
    uint64_t rendered_ms;  // when the frame on the glass was drawn (screen_inputs_t::now_ms)
    uint32_t failures;     // redraws failed in a row
    uint64_t redraw_not_before_ms;
    bool frame_shown;
    bool redraw_over;
    power_status_kept_t power;
    duty_cycle_kept_t duty;
    reporter_kept_t reporter;
    link_status_t link_shown;
    recorder_watch_t watch;
    history_kept_t history;

    uint32_t crc32;  // of every byte before it; the last field
} persisted_state_t;

_Static_assert(sizeof(persisted_state_t) <= PORT_STORAGE_RETAINED_MAX_BYTES,
               "the state must fit the memory that stays powered in deep sleep");

// Marks a filled block as whole, saved at `now_ms`.
void persisted_state_seal(persisted_state_t *s, uint64_t now_ms);

// Whether a block may be gone on with at `now_ms`: this firmware's, whole, and saved
// on this clock. One from the clock's future was saved before a restart that the
// clock did not live through, and every time in it is meaningless.
bool persisted_state_valid(const persisted_state_t *s, uint64_t now_ms);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_APP_PERSISTED_STATE_H
