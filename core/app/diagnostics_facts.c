// SPDX-License-Identifier: Apache-2.0

#include "app/diagnostics_facts.h"

#include <string.h>

_Static_assert(DIAG_MAX_SLOTS == SENSOR_MANAGER_MAX_SOURCES,
               "the diagnostics screen has a line for every source the manager can drive");

static diag_source_state_t source_state(const sensor_manager_slot_t *slot)
{
    switch (slot->state) {
        case SENSOR_SLOT_UNINIT:
            return DIAG_SOURCE_STARTING;
        case SENSOR_SLOT_BACKOFF:
            return DIAG_SOURCE_RESTARTING;
        case SENSOR_SLOT_IDLE:
        case SENSOR_SLOT_MEASURING:
            break;  // the phases of every measurement, not the source's health
    }
    if (slot->failing) {
        return DIAG_SOURCE_FAILING;
    }
    return slot->ever_ready ? DIAG_SOURCE_RUNNING : DIAG_SOURCE_STARTING;
}

void diagnostics_facts_sources(diag_facts_t *facts, const sensor_manager_t *m)
{
    facts->source_count = 0u;
    memset(facts->follows, 0, sizeof(facts->follows));
    if (m == NULL) {
        return;
    }
    memcpy(facts->follows, m->follows, sizeof(facts->follows));
    for (size_t i = 0u; i < m->count; ++i) {
        const sensor_manager_slot_t *slot = &m->slots[i];
        diag_source_t *out = &facts->sources[facts->source_count++];
        out->name = slot->source->name;
        out->id = slot->source->id;
        out->state = source_state(slot);
        out->failures = slot->failures;
        // The first init() is the start; every one after it is a restart.
        out->restarts = (slot->inits > 0u) ? slot->inits - 1u : 0u;
    }
}

diag_recorder_state_t diagnostics_facts_recorder(recorder_state_t state)
{
    switch (state) {
        case RECORDER_WAITING:
            return DIAG_RECORDER_WAITING;
        case RECORDER_ON:
            return DIAG_RECORDER_ON;
        case RECORDER_NO_MEDIUM:
            return DIAG_RECORDER_NO_MEDIUM;
        case RECORDER_FULL:
            return DIAG_RECORDER_FULL;
        case RECORDER_FAILED:
            break;
    }
    return DIAG_RECORDER_FAILED;
}

void diagnostics_facts_network(diag_facts_t *facts, const reporter_status_t *status)
{
    diag_network_t *n = &facts->network;
    memset(n, 0, sizeof(*n));
    if (status == NULL || status->link == LINK_OFF) {
        return;
    }
    n->present = true;
    n->has_net = status->has_net;
    n->net = status->net;
    n->rssi_dbm = status->rssi_dbm;
    n->net_info = status->net_info;
    n->session = status->state == REPORTER_ONLINE;
    n->state_messages = status->state_messages;
    n->refusals = status->refusals;
    n->published = status->published;
    n->last_published_ms = status->last_published_ms;
}
