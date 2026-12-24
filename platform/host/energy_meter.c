// SPDX-License-Identifier: Apache-2.0

#include "energy_meter.h"

#include <string.h>

void energy_meter_init(energy_meter_t *m, uint8_t co2_id)
{
    memset(m, 0, sizeof(*m));
    m->co2_id = co2_id;
}

void energy_meter_supply(energy_meter_t *m, power_source_t source)
{
    m->on_battery = source == POWER_SOURCE_BATTERY;
}

void energy_meter_time(energy_meter_t *m, uint64_t ms)
{
    m->use.elapsed_ms += m->on_battery ? ms : 0u;
}

void energy_meter_woke(energy_meter_t *m)
{
    m->use.wakes += m->on_battery ? 1u : 0u;
    m->written = false;
}

void energy_meter_samples(energy_meter_t *m, const recorder_event_t *events, size_t count)
{
    for (size_t i = 0u; i < count; ++i) {
        if (events[i].failed || !m->on_battery) {
            continue;
        }
        const bool co2 = events[i].source_id == m->co2_id;
        m->use.co2_measurements += co2 ? 1u : 0u;
        m->use.air_measurements += co2 ? 0u : 1u;
        m->use.card_writes += m->written ? 0u : 1u;
        m->written = true;
    }
}

void energy_meter_paced(energy_meter_t *m, const duty_cycle_note_t *note)
{
    m->use.looks += (note->extra == POWER_EXTRA_LOOK) ? 1u : 0u;
}

void energy_meter_reported(energy_meter_t *m, const reporter_note_t *note, uint64_t now_ms)
{
    if (note->report_began) {
        m->report_began_ms = now_ms;
    }
    if (note->report_ended && note->outcome == LINK_ONLINE) {
        m->use.reports++;
    } else if (note->report_ended) {
        m->use.failed_radio_ms += now_ms - m->report_began_ms;
    }
}

void energy_meter_redrawn(energy_meter_t *m, const app_redraw_t *r)
{
    if (!m->on_battery || r->result == APP_REDRAW_ALREADY_SHOWN) {
        return;
    }
    const bool full = r->decision->action == UPDATE_FULL;
    m->use.full_refreshes += full ? 1u : 0u;
    m->use.partial_refreshes += full ? 0u : 1u;
}
