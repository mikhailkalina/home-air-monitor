// SPDX-License-Identifier: Apache-2.0
//
// platform/host/energy_meter.c: what counts, on which supply, and what of it only once.

#include "energy_meter.h"

#include <string.h>

#include "hac_test.h"

#define CO2_ID 1u
#define AIR_ID 2u

static energy_meter_t on_the_battery(void)
{
    energy_meter_t m;
    energy_meter_init(&m, CO2_ID);
    energy_meter_supply(&m, POWER_SOURCE_BATTERY);
    return m;
}

static void one_write_for_all_that_a_wake_measures(void)
{
    energy_meter_t m = on_the_battery();
    recorder_event_t events[3];
    memset(events, 0, sizeof(events));
    events[0].source_id = CO2_ID;
    events[1].source_id = AIR_ID;
    events[2].source_id = AIR_ID;
    events[2].failed = true;
    energy_meter_woke(&m);
    energy_meter_samples(&m, events, 0u);
    HAC_CHECK_EQ_INT(m.use.card_writes, 0);
    energy_meter_samples(&m, events, 1u);
    energy_meter_samples(&m, &events[1], 2u);
    HAC_CHECK_EQ_INT(m.use.co2_measurements, 1);
    HAC_CHECK_EQ_INT(m.use.air_measurements, 1);
    HAC_CHECK_EQ_INT(m.use.card_writes, 1);
    energy_meter_woke(&m);
    energy_meter_samples(&m, events, 1u);
    HAC_CHECK_EQ_INT(m.use.card_writes, 2);
    HAC_CHECK_EQ_INT(m.use.wakes, 2);
}

static void a_report_counts_or_its_time_does(void)
{
    energy_meter_t m = on_the_battery();
    reporter_note_t note;
    memset(&note, 0, sizeof(note));
    energy_meter_reported(&m, &note, 1u);
    note.report_began = true;
    energy_meter_reported(&m, &note, 1000u);
    note.report_began = false;
    note.report_ended = true;
    note.outcome = LINK_NO_WIFI;
    energy_meter_reported(&m, &note, 31000u);
    HAC_CHECK_EQ_INT(m.use.reports, 0);
    HAC_CHECK_EQ_U64(m.use.failed_radio_ms, 30000u);
    note.outcome = LINK_ONLINE;
    energy_meter_reported(&m, &note, 40000u);
    HAC_CHECK_EQ_INT(m.use.reports, 1);
    HAC_CHECK_EQ_U64(m.use.failed_radio_ms, 30000u);
}

static void a_look_and_a_flushed_redraw_count(void)
{
    energy_meter_t m = on_the_battery();
    duty_cycle_note_t extra;
    memset(&extra, 0, sizeof(extra));
    extra.extra = POWER_EXTRA_MEASUREMENT;  // the measurement itself will tell
    energy_meter_paced(&m, &extra);
    HAC_CHECK_EQ_INT(m.use.looks, 0);
    extra.extra = POWER_EXTRA_LOOK;
    energy_meter_paced(&m, &extra);
    HAC_CHECK_EQ_INT(m.use.looks, 1);

    const update_decision_t full = {.action = UPDATE_FULL};
    const update_decision_t partial = {.action = UPDATE_PARTIAL};
    app_redraw_t r;
    memset(&r, 0, sizeof(r));
    r.decision = &partial;
    r.result = APP_REDRAW_ALREADY_SHOWN;
    energy_meter_redrawn(&m, &r);
    HAC_CHECK_EQ_INT(m.use.partial_refreshes, 0);
    r.result = APP_REDRAW_SHOWN;
    energy_meter_redrawn(&m, &r);
    r.decision = &full;
    energy_meter_redrawn(&m, &r);
    HAC_CHECK_EQ_INT(m.use.partial_refreshes, 1);
    HAC_CHECK_EQ_INT(m.use.full_refreshes, 1);
}

static void on_usb_nothing_counts(void)
{
    energy_meter_t m = on_the_battery();
    energy_meter_time(&m, 1000u);
    energy_meter_supply(&m, POWER_SOURCE_USB);
    recorder_event_t event;
    memset(&event, 0, sizeof(event));
    event.source_id = CO2_ID;
    const update_decision_t full = {.action = UPDATE_FULL};
    app_redraw_t r;
    memset(&r, 0, sizeof(r));
    r.decision = &full;
    energy_meter_woke(&m);
    energy_meter_time(&m, 5000u);
    energy_meter_samples(&m, &event, 1u);
    energy_meter_redrawn(&m, &r);
    const energy_use_t only_the_second = {.elapsed_ms = 1000u};
    HAC_CHECK_EQ_INT(memcmp(&m.use, &only_the_second, sizeof(m.use)), 0);
}

int main(void)
{
    HAC_RUN(one_write_for_all_that_a_wake_measures);
    HAC_RUN(a_report_counts_or_its_time_does);
    HAC_RUN(a_look_and_a_flushed_redraw_count);
    HAC_RUN(on_usb_nothing_counts);
    return hac_test_summary();
}
