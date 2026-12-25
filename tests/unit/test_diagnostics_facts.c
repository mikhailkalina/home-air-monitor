// SPDX-License-Identifier: Apache-2.0
//
// The diagnostics screen's facts read out of the modules that know them
// (core/app/diagnostics_facts.h): a sensor manager's slots, a recorder's
// state, a reporter's status. What the screen makes of the facts is
// tests/unit/test_diagnostics_view.c's.

#include <stdint.h>
#include <string.h>

#include "app/diagnostics_facts.h"
#include "hac_test.h"

static sensor_manager_t g_mgr;
static sensor_source_t g_scd = {.name = "scd4x", .id = 1u};
static sensor_source_t g_bme = {.name = "bme68x", .id = 2u};
static diag_facts_t g_f;

static void setup(void)
{
    memset(&g_mgr, 0, sizeof(g_mgr));
    g_mgr.count = 2u;
    g_mgr.slots[0].source = &g_scd;
    g_mgr.slots[1].source = &g_bme;
    for (size_t i = 0u; i < 2u; ++i) {
        g_mgr.slots[i].state = SENSOR_SLOT_IDLE;
        g_mgr.slots[i].ever_ready = true;
        g_mgr.slots[i].inits = 1u;
    }
    // What nothing sets shows: 0xA5 in every field a function forgets.
    memset(&g_f, 0xA5, sizeof(g_f));
}

static void every_source_with_its_id_and_counts(void)
{
    setup();
    g_mgr.slots[1].failing = true;
    g_mgr.slots[1].failures = 7u;
    g_mgr.slots[1].inits = 3u;
    diagnostics_facts_sources(&g_f, &g_mgr);
    HAC_CHECK_EQ_INT(g_f.source_count, 2);
    HAC_CHECK(strcmp(g_f.sources[0].name, "scd4x") == 0);
    HAC_CHECK_EQ_INT(g_f.sources[0].id, 1);
    HAC_CHECK_EQ_INT(g_f.sources[0].state, DIAG_SOURCE_RUNNING);
    HAC_CHECK_EQ_INT(g_f.sources[0].failures, 0);
    HAC_CHECK_EQ_INT(g_f.sources[0].restarts, 0);
    HAC_CHECK(strcmp(g_f.sources[1].name, "bme68x") == 0);
    HAC_CHECK_EQ_INT(g_f.sources[1].id, 2);
    HAC_CHECK_EQ_INT(g_f.sources[1].state, DIAG_SOURCE_FAILING);
    HAC_CHECK_EQ_INT(g_f.sources[1].failures, 7);
    HAC_CHECK_EQ_INT(g_f.sources[1].restarts, 2);  // three inits: the start and two restarts

    g_mgr.slots[0].inits = 0u;  // before the first poll
    diagnostics_facts_sources(&g_f, &g_mgr);
    HAC_CHECK_EQ_INT(g_f.sources[0].restarts, 0);
}

// The merge's word on each number goes over as it is; without a manager there is none.
static void how_each_number_goes_on(void)
{
    setup();
    g_mgr.follows[QUANTITY_TEMPERATURE] =
        (measurement_follow_t){.how = FOLLOW_MOVED, .source_id = 1u};
    diagnostics_facts_sources(&g_f, &g_mgr);
    HAC_CHECK_EQ_INT(g_f.follows[QUANTITY_TEMPERATURE].how, FOLLOW_MOVED);
    HAC_CHECK_EQ_INT(g_f.follows[QUANTITY_TEMPERATURE].source_id, 1);
    HAC_CHECK_EQ_INT(g_f.follows[QUANTITY_CO2].how, FOLLOW_NONE);
    diagnostics_facts_sources(&g_f, NULL);
    HAC_CHECK_EQ_INT(g_f.follows[QUANTITY_TEMPERATURE].how, FOLLOW_NONE);
}

static diag_source_state_t state_of(sensor_slot_state_t state, bool ever_ready, bool failing)
{
    g_mgr.slots[0].state = state;
    g_mgr.slots[0].ever_ready = ever_ready;
    g_mgr.slots[0].failing = failing;
    diagnostics_facts_sources(&g_f, &g_mgr);
    return g_f.sources[0].state;
}

static void the_slot_states_fold_what_changes_every_cycle(void)
{
    setup();
    HAC_CHECK_EQ_INT(state_of(SENSOR_SLOT_UNINIT, false, false), DIAG_SOURCE_STARTING);
    // init() never succeeded yet.
    HAC_CHECK_EQ_INT(state_of(SENSOR_SLOT_IDLE, false, false), DIAG_SOURCE_STARTING);
    // The two phases of every measurement: one state, no redraw.
    HAC_CHECK_EQ_INT(state_of(SENSOR_SLOT_IDLE, true, false), DIAG_SOURCE_RUNNING);
    HAC_CHECK_EQ_INT(state_of(SENSOR_SLOT_MEASURING, true, false), DIAG_SOURCE_RUNNING);
    HAC_CHECK_EQ_INT(state_of(SENSOR_SLOT_IDLE, true, true), DIAG_SOURCE_FAILING);
    HAC_CHECK_EQ_INT(state_of(SENSOR_SLOT_MEASURING, true, true), DIAG_SOURCE_FAILING);
    HAC_CHECK_EQ_INT(state_of(SENSOR_SLOT_BACKOFF, true, true), DIAG_SOURCE_RESTARTING);
    HAC_CHECK_EQ_INT(state_of(SENSOR_SLOT_BACKOFF, false, true), DIAG_SOURCE_RESTARTING);
}

static void as_many_sources_as_the_manager_takes(void)
{
    setup();
    g_mgr.count = SENSOR_MANAGER_MAX_SOURCES;
    for (size_t i = 0u; i < SENSOR_MANAGER_MAX_SOURCES; ++i) {
        g_mgr.slots[i].source = &g_scd;
    }
    diagnostics_facts_sources(&g_f, &g_mgr);
    HAC_CHECK_EQ_INT(g_f.source_count, SENSOR_MANAGER_MAX_SOURCES);
    diagnostics_facts_sources(&g_f, NULL);
    HAC_CHECK_EQ_INT(g_f.source_count, 0);
}

static void every_recorder_state(void)
{
    static const struct {
        recorder_state_t state;
        diag_recorder_state_t shown;
    } k_states[] = {
        {RECORDER_WAITING, DIAG_RECORDER_WAITING},     {RECORDER_ON, DIAG_RECORDER_ON},
        {RECORDER_NO_MEDIUM, DIAG_RECORDER_NO_MEDIUM}, {RECORDER_FULL, DIAG_RECORDER_FULL},
        {RECORDER_FAILED, DIAG_RECORDER_FAILED},
    };
    for (size_t i = 0u; i < sizeof(k_states) / sizeof(k_states[0]); ++i) {
        HAC_CHECK_EQ_INT(diagnostics_facts_recorder(k_states[i].state), k_states[i].shown);
    }
}

static reporter_status_t online(void)
{
    reporter_status_t s;
    memset(&s, 0, sizeof(s));
    s.link = LINK_ONLINE;
    s.has_net = true;
    s.net = NET_UP;
    s.rssi_dbm = -61;
    strcpy(s.net_info.ssid, "sim-ap");
    s.net_info.ipv4[0] = 192u;
    s.net_info.ipv4[3] = 10u;
    s.state = REPORTER_ONLINE;
    s.state_messages = 412u;
    s.refusals = 3u;
    s.published = true;
    s.last_published_ms = 70000u;
    return s;
}

static void a_working_session_and_its_network(void)
{
    setup();
    const reporter_status_t s = online();
    diagnostics_facts_network(&g_f, &s);
    const diag_network_t *n = &g_f.network;
    HAC_CHECK(n->present);
    HAC_CHECK(n->has_net);
    HAC_CHECK_EQ_INT(n->net, NET_UP);
    HAC_CHECK_EQ_INT(n->rssi_dbm, -61);
    HAC_CHECK(strcmp(n->net_info.ssid, "sim-ap") == 0);
    HAC_CHECK_EQ_INT(n->net_info.ipv4[0], 192);
    HAC_CHECK_EQ_INT(n->net_info.ipv4[3], 10);
    HAC_CHECK(n->session);
    HAC_CHECK_EQ_INT(n->state_messages, 412);
    HAC_CHECK_EQ_INT(n->refusals, 3);
    HAC_CHECK(n->published);
    HAC_CHECK_EQ_U64(n->last_published_ms, 70000u);
}

// An attempt and the backoff after it are one thing to the screen: no session.
static void between_attempts_there_is_no_session(void)
{
    setup();
    reporter_status_t s = online();
    s.state = REPORTER_CONNECTING;
    diagnostics_facts_network(&g_f, &s);
    HAC_CHECK(g_f.network.present && !g_f.network.session);
    s.state = REPORTER_OFFLINE;
    diagnostics_facts_network(&g_f, &s);
    HAC_CHECK(g_f.network.present && !g_f.network.session);
}

static void without_telemetry_there_is_no_network(void)
{
    setup();
    diagnostics_facts_network(&g_f, NULL);
    HAC_CHECK(!g_f.network.present);
    HAC_CHECK_EQ_INT(g_f.network.state_messages, 0);
    // A reporter that is off.
    setup();
    reporter_status_t s = online();
    s.link = LINK_OFF;
    diagnostics_facts_network(&g_f, &s);
    HAC_CHECK(!g_f.network.present);
    HAC_CHECK(!g_f.network.published);
}

int main(void)
{
    HAC_RUN(every_source_with_its_id_and_counts);
    HAC_RUN(how_each_number_goes_on);
    HAC_RUN(the_slot_states_fold_what_changes_every_cycle);
    HAC_RUN(as_many_sources_as_the_manager_takes);
    HAC_RUN(every_recorder_state);
    HAC_RUN(a_working_session_and_its_network);
    HAC_RUN(between_attempts_there_is_no_session);
    HAC_RUN(without_telemetry_there_is_no_network);
    return hac_test_summary();
}
