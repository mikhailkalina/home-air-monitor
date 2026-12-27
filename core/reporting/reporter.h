// SPDX-License-Identifier: Apache-2.0
//
// The reporter: the state machine between the network (ports/port_net.h),
// an MQTT session (ports/port_telemetry.h) and the readings
// (docs/adr/0030-telemetry-ports-and-the-reporter.md). It decides everything
// the ports do not:
//
//   * when to connect: whenever the network is up and no session is -- at
//     once when the network is back, or when a session that had worked, held
//     for session_worked_ms, drops; after a backoff that doubles while
//     attempts fail or sessions drop sooner than that. An attempt that has
//     not connected within connect_timeout_ms is given up. The session's last
//     will is "offline", retained, on the status topic
//     (core/reporting/topics.h).
//   * what every session starts with: the subscriptions, to the commands for
//     the device's settings and to Home Assistant's status, then "online", then
//     every discovery config (ha_discovery.h) --
//     the empty ones too, which remove what this build does not provide --
//     then the state, at once.
//   * Home Assistant restarting: its birth message ("online" on
//     <discovery prefix>/status, sent live, not from the broker's store)
//     makes every discovery config due again.
//   * when the state goes out: core/reporting/publish_policy.h.
//   * what waits: nothing published while there is no session is queued for
//     the next one -- the card keeps the history (ADR 0024), and a session
//     starts with the newest state. Within a session a refused message
//     (HAL_ERR_NO_MEM: the adapter's queue full) is tried again after
//     retry_ms, and the state then carries the newest reading, not the one
//     refused.
//
// The owner's settings, on a device that has them, may be changed from Home Assistant
// (docs/adr/0055-settings-from-home-assistant.md): a command is read from its topic, handed
// to the core, answered with a state message at once, which says what the device has now,
// and cleared from the broker, which would hand it over again at the next session. It is
// answered and cleared whatever came of it. Of two changes the one that reaches the device
// last counts, wherever it was made.
//
// On a battery a session is kept for a report alone (reporter_set_pace(),
// docs/adr/0052-the-battery-policy.md): when one is due, the network is asked for, a
// session begun, "online", whatever discovery is owed and the state sent, the broker's
// acknowledgements waited for, what it kept for the settings carried out and answered, and
// the session and the network ended; all within
// reports.timeout_ms, or the report has failed and the next is later each time. The
// will is not published by a session that ends so, and Home Assistant's expire_after
// follows the heartbeat. Nobody listens between two reports, so Home Assistant's birth
// is not subscribed to: the broker keeps the discovery for it.
//
// The state message carries the air the screen shows and the supply, and what the
// reporter adds of the device: the network's signal strength, from port_net, and the
// uptime (mqtt_payload.h's mqtt_state_t). The supply rides along: a battery's level
// brings no message about by itself. What the screen says about the link
// is its own: reporter_link() is the link as it is now, which the
// composition holds (core/app/link_hold.h) before the screen shows it, and
// reporter_status() is what the diagnostics screen shows
// (docs/adr/0031-the-network-on-the-screen.md).
//
// The core's loop (core/app/app_core.h) calls reporter_step() after each poll,
// as it calls the recorder's watch, and counts the deadline it returns among
// the others'.
//
// Pure, like the sensor manager: no allocation, no stdio, every time from the
// caller. It logs what changes -- a session up or lost, attempts failing, a
// refusal, Home Assistant's birth -- once per change. Each state message is
// in the step's note (reporter_note_t), which the compositions log as they
// log update_policy's decisions.

#ifndef HAC_CORE_REPORTING_REPORTER_H
#define HAC_CORE_REPORTING_REPORTER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "config/settings.h"
#include "domain/measurement.h"
#include "hal_status.h"
#include "port_log.h"
#include "port_net.h"
#include "port_telemetry.h"
#include "reporting/ha_discovery.h"
#include "reporting/mqtt_payload.h"
#include "reporting/publish_policy.h"
#include "reporting/topics.h"

#ifdef __cplusplus
extern "C" {
#endif

#define REPORTER_NO_DEADLINE UINT64_MAX

typedef enum {
    REPORTER_OFFLINE = 0,  // no session: waiting for the network or the next attempt
    REPORTER_CONNECTING,   // an attempt under way
    REPORTER_ONLINE,       // a session
} reporter_state_t;

typedef enum {
    REPORTER_CONTINUOUS = 0,  // a session, kept for as long as it can be
    REPORTER_ON_CHANGE,       // one per report: for a change, or the heartbeat
    REPORTER_SELDOM,          // ... for the heartbeat, or a value's status
} reporter_pace_t;

// The numbers of a session per report.
typedef struct {
    publish_policy_config_t policy;  // its heartbeat is what discovery announces
    uint32_t early_ms;               // a heartbeat goes out this much sooner than that
    uint32_t timeout_ms;
    uint32_t retry_first_ms;
    uint32_t retry_max_ms;
    uint32_t discovery_ms;  // discovery again after this long
} reporter_reports_config_t;

typedef struct {
    uint16_t keepalive_s;
    uint32_t connect_timeout_ms;
    uint32_t backoff_first_ms;
    uint32_t backoff_max_ms;
    uint32_t session_worked_ms;
    uint32_t retry_ms;
    publish_policy_config_t policy;
    reporter_reports_config_t reports;
} reporter_config_t;

typedef struct {
    port_telemetry_t *telemetry;  // required
    port_net_t *net;              // may be NULL: no network to watch, the link is taken as up
    const port_log_t *log;        // may be NULL
    const mqtt_topics_t *topics;  // required, from mqtt_topics_init()
    // The discovery's device, origin, capabilities and what it has. Its topics
    // and its heartbeat are set by reporter_init() -- the topics above, the
    // policy's heartbeat -- so the configs and the messages agree, and what it says
    // of the settings by reporter_offer_settings() and the pace. The
    // strings it points to must outlive the reporter.
    ha_discovery_t discovery;
} reporter_deps_t;

// What one step did, for the loop's log.
typedef struct {
    bool attempted;               // a connection attempt began
    hal_status_t attempt_status;  // connect()'s answer, when attempted
    bool attempt_given_up;        // an attempt reached connect_timeout_ms
    bool session_started;         // a session began
    bool session_ended;           // one ended: dropped, or the network went
    bool network_lost;            // ... because the network is not up
    uint32_t session;             // the current or last session, from 1; 0 before any
    bool birth;                   // Home Assistant's birth arrived: discovery is due again
    bool online_published;
    unsigned discovery_published;
    bool state_published;
    publish_reason_t reason;  // the state message's
    hal_status_t refused;     // HAL_OK, or what refused the last message tried
    bool report_began;        // a session per report: one is under way from now
    bool report_ended;        // ... and over
    link_status_t outcome;    // ... having got as far as this: LINK_SENT if all of it
} reporter_note_t;

// What the reporter and its network say now, as plain data for the
// diagnostics screen (core/ui/diagnostics_view.h), read after a step.
typedef struct {
    link_status_t link;  // reporter_link(): the link as it is now
    bool has_net;        // a network to ask; without one the next three say nothing
    net_state_t net;
    int8_t rssi_dbm;       // PORT_NET_RSSI_NONE while the network is not up
    int8_t last_rssi_dbm;  // when it was last up; PORT_NET_RSSI_NONE until it has been
    net_info_t net_info;   // its name, and the address while up
    reporter_state_t state;
    uint32_t state_messages;     // since reporter_init(): the readings sent
    uint32_t refusals;           // messages the adapter refused (its queue full)
    bool published;              // a state message has gone out since reporter_init()
    uint64_t last_published_ms;  // and when the last one went, on port_clock
} reporter_status_t;

// What it goes on with after a deep sleep, which it does not enter with a session.
typedef struct {
    reporter_pace_t pace;
    publish_policy_kept_t policy;
    uint32_t owed_discovery;  // a bit per ha_entity_t
    uint64_t discovery_at_ms;
    link_status_t outcome;  // the last report's; LINK_UNKNOWN before any
    uint64_t not_before_ms;
    uint32_t report_retry_ms;
    uint32_t sessions;
    uint32_t state_messages;
    uint32_t refusals;
    bool published;
    uint64_t last_published_ms;
    int8_t last_rssi_dbm;
} reporter_kept_t;

// Makes `asked` the device's settings, if it can: reporter_settings_are() says so then.
typedef void (*reporter_change_settings_fn)(void *ctx, const settings_t *asked);

typedef struct {
    port_telemetry_t *telemetry;
    port_net_t *net;
    const port_log_t *log;
    const mqtt_topics_t *topics;
    ha_discovery_t discovery;
    reporter_config_t cfg;
    publish_policy_t policy;

    reporter_state_t state;
    uint64_t retry_at_ms;          // OFFLINE: the next attempt, no sooner
    uint64_t attempt_deadline_ms;  // CONNECTING: given up at
    uint64_t session_since_ms;     // ONLINE: when it began
    uint32_t backoff_ms;           // the last wait after a failure; 0 before any
    bool attempt_failure_logged;

    // A session per report.
    reporter_pace_t pace;
    bool reporting;            // one is under way ...
    publish_reason_t why;      // ... for this
    uint64_t report_until_ms;  // ... given up at
    bool state_sent;           // ... its state accepted by the adapter
    bool saying_goodbye;       // ... its session ended, the broker being told
    uint32_t owed_discovery;   // not known to have reached the broker
    uint64_t discovery_at_ms;  // when it last did
    link_status_t outcome;     // the last report's
    uint64_t not_before_ms;    // the next report, after one that failed
    uint32_t report_retry_ms;  // the last wait after a failure; 0 before any

    settings_t settings;                 // the device's, while it has any:
    reporter_change_settings_fn change;  // NULL, and it has none
    void *change_ctx;

    // Owed in this session, in this order.
    bool need_commands;  // the subscription to them
    bool need_birth;     // ... and to Home Assistant's status
    bool need_online;
    uint32_t need_discovery;  // a bit per ha_entity_t
    uint32_t need_clear;      // a bit per setting_t: a command read, and the broker's still
    bool answer_due;          // the state, for the settings in it

    uint64_t retry_publish_at_ms;  // after a refusal, nothing is tried before this
    bool refusal_logged;

    mqtt_state_t latest;  // what the next state message carries
    telemetry_message_t rx;
    char topic[MQTT_TOPIC_MAX];
    char buf[HA_DISCOVERY_CONFIG_MAX];

    // Since reporter_init().
    uint32_t attempts;
    uint32_t attempts_failed;
    uint32_t sessions;
    uint32_t sessions_lost;
    uint32_t births;
    uint32_t discovery_messages;
    uint32_t state_messages;
    uint32_t state_by_reason[PUBLISH_REASON_COUNT];
    uint32_t refusals;
    bool published;  // a state message, and when the last one went
    uint64_t last_published_ms;
    int8_t last_rssi_dbm;  // the network's, when it was last up
} reporter_t;

// REPORT_* of report_limits.h.
reporter_config_t reporter_config_default(void);

// HAL_ERR_INVALID_ARG without a telemetry port or topics, with a heartbeat
// discovery cannot announce (1 s to HA_DISCOVERY_HEARTBEAT_MAX_S, whole
// seconds), or with a discovery block any config cannot be built from --
// checked here, once, so that no config ever fails later. Nothing is called
// on the ports until the first reporter_step().
hal_status_t reporter_init(reporter_t *r, const reporter_deps_t *deps,
                           const reporter_config_t *cfg);

// How to report from here on: a no-op for the pace it has. From a session kept to one
// per report, and back, everything Home Assistant was told is said again, since
// expire_after changes; from the first of them the session goes on into the first
// report. The caller asks for the network only until the first call with another pace
// than REPORTER_CONTINUOUS: from then on the reporter does.
void reporter_set_pace(reporter_t *r, reporter_pace_t pace, uint64_t now_ms);

// The device has settings, `now`: Home Assistant is told of them, and what it asks for is
// handed to `change`, which reporter_step() calls. Before the first step; a reporter
// without this has none to offer.
void reporter_offer_settings(reporter_t *r, const settings_t *now,
                             reporter_change_settings_fn change, void *ctx);

// The settings are `now` from here on, whoever changed them. If they are others than
// before, the next step says so.
void reporter_settings_are(reporter_t *r, const settings_t *now);

// Whether a report is under way, which a deep sleep would cut short. Never with
// REPORTER_CONTINUOUS.
bool reporter_busy(const reporter_t *r);

// The two halves of a deep sleep: what to keep, and a reporter just set up going on
// with it.
void reporter_keep(const reporter_t *r, reporter_kept_t *out);
void reporter_resume(reporter_t *r, const reporter_kept_t *kept);

// One step at `now_ms` (port_clock's, after the poll) with the reading as it is:
// what arrived, the session, whatever is owed. Returns when it next
// wants to be called without anything arriving -- an attempt, a give-up, a
// retry, the heartbeat, the end of a hold -- or REPORTER_NO_DEADLINE while
// it waits for the network, whose adapter wakes the loop. `note` may be NULL.
uint64_t reporter_step(reporter_t *r, const air_reading_t *reading, uint64_t now_ms,
                       reporter_note_t *note);

// The link as it is now: LINK_NO_WIFI while the network is not up,
// LINK_NO_BROKER while it is and there is no session, LINK_ONLINE with one.
// Without a network port the network counts as up. With a session per report: how the
// last report ended -- LINK_SENT, the broker has all of it; LINK_FAILED, a session that
// did not get so far; LINK_NO_BROKER or LINK_NO_WIFI --, LINK_UNKNOWN before the first is
// over. LINK_OFF for a NULL or uninitialised reporter -- no telemetry.
link_status_t reporter_link(const reporter_t *r);

// Fills `out` from the reporter and its network port (state(), rssi_dbm(),
// info(): calls that never wait). A NULL or uninitialised reporter gives
// LINK_OFF and nothing else.
void reporter_status(const reporter_t *r, reporter_status_t *out);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_REPORTING_REPORTER_H
