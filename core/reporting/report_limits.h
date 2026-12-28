// SPDX-License-Identifier: Apache-2.0
//
// The reporter's and the publish policy's numbers, together
// (docs/adr/0030-telemetry-ports-and-the-reporter.md). Each says whether it
// is a choice or an estimate, and what would replace an estimate.

#ifndef HAC_CORE_REPORTING_REPORT_LIMITS_H
#define HAC_CORE_REPORTING_REPORT_LIMITS_H

#include "sensing/sensor_manager.h"

// --- what is published, and when (publish_policy.h) --------------------------

// CHOICE: the heartbeat, the longest the device goes without a state message
// while it has a session: requirements 11.2 asks for a publish every 30-60 s
// on USB power. Home Assistant's expire_after is three of these
// (HA_DISCOVERY_EXPIRE_HEARTBEATS), and so is the bound on how long HA shows
// a reading the device no longer has.
#define REPORT_HEARTBEAT_MS 60000u

// CHOICE: at most one state message per sensor cycle -- the two sensors are
// read at different moments of each, and a cycle in which both move costs
// one message, not two, as it costs one redraw (update_policy.h).
#define REPORT_MIN_INTERVAL_MS SENSOR_MANAGER_DEFAULT_INTERVAL_MS

// ESTIMATES: a value that has moved by strictly more than its delta since the
// last state message goes out before the heartbeat, within a sensor cycle.
// The display's deltas (update_policy.h), so that whatever the glass redraws
// for reaches Home Assistant as soon. Every message, the heartbeat's too,
// moves the baseline, so a drift slower than a delta a minute never fires
// one: only fast moves do. Sized by replaying the owner's recorded days of
// 2026-10-18 and 19 through the simulator (ADR 0030, "The thresholds"): 1,554
// and 1,597 messages a day, 8 % and 11 % over the heartbeat's 1,440, nearly
// all for IAQ; Home Assistant's IAQ more than 10 from the air 0.02 % of the
// time, against 1 % with the heartbeat alone. Half these deltas cost three
// times the extra messages and gain little. The board, 44 whole days with its
// broker: 1,405 to 1,794 messages a day, 1,566 on average. To replace: how
// Home Assistant's database grows with them.
#define REPORT_CO2_DELTA_PPM 50.0f
#define REPORT_TEMPERATURE_DELTA_C 0.2f
#define REPORT_HUMIDITY_DELTA_RH 1.0f
#define REPORT_PRESSURE_DELTA_HPA 1.0f
#define REPORT_IAQ_DELTA 5.0f
// Gas resistance has none: it is a diagnostic in Home Assistant, it drifts
// all day, and it rides along with the others and the heartbeat.

// --- the session (reporter.h) ------------------------------------------------

// CHOICE: the session's keepalive. A broker drops a session it has heard
// nothing from for one and a half keepalives, 90 s, counted from the last
// packet (MQTT 3.1.1, 3.1.2.10); the heartbeat or a ping goes out at least
// every minute, so a device that vanishes without a word is reported offline
// by its last will 30 to 90 s later -- 34 s seen on a real broker (ADR 0030's
// amendment), inside expire_after's three heartbeats -- and keeping alive
// costs nothing more.
#define REPORT_KEEPALIVE_S 60u

// CHOICE: how long a connection attempt may take before it is given up. A TCP
// handshake and the broker's answer took 0.2 s on the board; a name lookup or
// a slow broker may take seconds. It is waited out whole after an attempt that
// failed at once, since port_telemetry cannot say that one did: 10 of the 15 s
// a broker's restart costs (docs/adr/0033-mqtt-on-the-board.md, which weighs
// that change).
#define REPORT_CONNECT_TIMEOUT_MS 10000u

// CHOICE: after a failed attempt, the next waits this long, doubling to the
// ceiling while attempts keep failing -- as the sensor manager's re-inits do
// (SENSOR_MANAGER_DEFAULT_BACKOFF_*). A broker that comes back is found
// within two minutes; an absent one costs an attempt every two minutes.
#define REPORT_BACKOFF_FIRST_MS 5000u
#define REPORT_BACKOFF_MAX_MS 120000u

// CHOICE: a session has worked once it has held this long, a keepalive. When
// such a one drops, the next attempt is at once and the backoff starts afresh;
// one that drops sooner counts as a failed attempt. "online" accepted by the
// adapter proves nothing: it says the queue took it. Before this, two clients
// with one id, each taking the other's session over, opened 24 sessions a
// second on a real broker (ADR 0030, "A session that drops young").
#define REPORT_SESSION_WORKED_MS (REPORT_KEEPALIVE_S * 1000u)

// CHOICE: after the adapter's queue refused a message (HAL_ERR_NO_MEM), the
// next try. A second is many acknowledgements on a working link; a link that
// takes nothing for longer ends in a dropped session anyway.
#define REPORT_RETRY_MS 1000u

// --- a session per report, on a battery (docs/adr/0052-the-battery-policy.md) -----

// CHOICE, the owner's of 2026-12-22: the longest a battery goes without a report. A
// join and a session cost 325 mC, 48 s of staying connected. expire_after is three.
#define REPORT_BATTERY_HEARTBEAT_MS 3600000u

// CHOICE: a heartbeat goes out this much early, so that the wake nearest to the hour
// takes it and none is needed for it alone: half of the longest between two wakes.
#define REPORT_BATTERY_EARLY_MS 150000u

// ESTIMATE: the least between two reports: of air on the move one per five-minute
// measurement, each a little sooner or later, and not one a minute. To replace: a
// battery's day on the board.
#define REPORT_BATTERY_MIN_INTERVAL_MS 240000u

// CHOICE, the owner's of 2026-12-24: the deltas of CO2 and IAQ for a battery's reports,
// twice USB's; the others are the same. Each message is a session here, and at USB's most
// of the owner's days' reports were for these two (docs/adr/0052-the-battery-policy.md,
// "Wider deltas for the reports").
#define REPORT_BATTERY_CO2_DELTA_PPM 100.0f
#define REPORT_BATTERY_IAQ_DELTA 10.0f

// CHOICE: a report is given up after this long, whatever it waits for. One takes some
// 7 s on the board; the radio costs 100 mA all that time.
#define REPORT_BATTERY_TIMEOUT_MS 30000u

// CHOICE, the owner's of 2026-12-28: how long the broker has to answer, how many times a
// report asks it over the same network, and how long after an attempt nobody answered. The
// first attempt of 264 sessions on the board took 2.7 s at the most and 0.23 as a rule
// (MEASURED). An attempt outlasts the client's own wait for the network,
// ADP_MQTT_NETWORK_TIMEOUT_MS there, and the pause what it takes to clear the client away.
#define REPORT_BATTERY_CONNECT_TIMEOUT_MS 6000u
#define REPORT_BATTERY_ATTEMPTS 2u
#define REPORT_BATTERY_RECONNECT_PAUSE_MS 1000u

// CHOICE: after a report that failed, the next is this far away, doubling to an hour
// while they keep failing: a night without Wi-Fi costs some twelve attempts.
#define REPORT_BATTERY_RETRY_FIRST_MS 300000u
#define REPORT_BATTERY_RETRY_MAX_MS 3600000u

// CHOICE: the discovery is said again once a day. The broker keeps it, unless it lost
// what it kept.
#define REPORT_BATTERY_DISCOVERY_MS 86400000u

// CHOICE: how often to look whether the broker has taken everything, which no event
// tells.
#define REPORT_SETTLE_POLL_MS 50u

// CHOICE: the goodbye after a report is waited for this long, and then the radio goes
// off all the same.
#define REPORT_GOODBYE_MS 2000u

#endif  // HAC_CORE_REPORTING_REPORT_LIMITS_H
