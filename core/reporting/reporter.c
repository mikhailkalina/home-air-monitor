// SPDX-License-Identifier: Apache-2.0

#include "reporting/reporter.h"

#include <math.h>
#include <string.h>

#include "reporting/report_limits.h"

#define REPORTER_TAG "reporter"

// What a session sends fits what the port carries.
_Static_assert(MQTT_TOPIC_MAX <= PORT_TELEMETRY_TOPIC_MAX, "a topic the port cannot take");
_Static_assert(HA_DISCOVERY_CONFIG_MAX <= PORT_TELEMETRY_PAYLOAD_MAX,
               "a discovery config the port cannot take");
_Static_assert(MQTT_PAYLOAD_STATE_MAX <= HA_DISCOVERY_CONFIG_MAX,
               "the state message must fit the reporter's buffer");
_Static_assert(MQTT_PAYLOAD_FIRMWARE_MAX <= HA_DISCOVERY_CONFIG_MAX,
               "the firmware's message must fit the reporter's buffer");
_Static_assert(FIRMWARE_OFFER_TEXT_MAX <= PORT_TELEMETRY_RX_PAYLOAD_MAX,
               "an offer that the port would cut");
_Static_assert((unsigned)HA_ENTITY_COUNT < 32u, "need_discovery has a bit more than entities");

// need_discovery's: a config for each entity, and the message of the firmware, which is owed and
// kept as they are.
#define ALL_CONFIGS ((uint32_t)((1ull << (unsigned)HA_ENTITY_COUNT) - 1ull))
#define FIRMWARE_MESSAGE ((uint32_t)(1u << (unsigned)HA_ENTITY_COUNT))

#define MS_PER_S 1000u

reporter_config_t reporter_config_default(void)
{
    reporter_config_t cfg;
    cfg.keepalive_s = (uint16_t)REPORT_KEEPALIVE_S;
    cfg.connect_timeout_ms = REPORT_CONNECT_TIMEOUT_MS;
    cfg.backoff_first_ms = REPORT_BACKOFF_FIRST_MS;
    cfg.backoff_max_ms = REPORT_BACKOFF_MAX_MS;
    cfg.session_worked_ms = REPORT_SESSION_WORKED_MS;
    cfg.retry_ms = REPORT_RETRY_MS;
    cfg.policy = publish_policy_config_default();
    cfg.reports.policy = publish_policy_config_default();
    cfg.reports.policy.heartbeat_ms = REPORT_BATTERY_HEARTBEAT_MS;
    cfg.reports.policy.min_interval_ms = REPORT_BATTERY_MIN_INTERVAL_MS;
    cfg.reports.policy.co2_delta_ppm = REPORT_BATTERY_CO2_DELTA_PPM;
    cfg.reports.policy.iaq_delta = REPORT_BATTERY_IAQ_DELTA;
    cfg.reports.early_ms = REPORT_BATTERY_EARLY_MS;
    cfg.reports.timeout_ms = REPORT_BATTERY_TIMEOUT_MS;
    cfg.reports.attempts = REPORT_BATTERY_ATTEMPTS;
    cfg.reports.connect_timeout_ms = REPORT_BATTERY_CONNECT_TIMEOUT_MS;
    cfg.reports.reconnect_pause_ms = REPORT_BATTERY_RECONNECT_PAUSE_MS;
    cfg.reports.retry_first_ms = REPORT_BATTERY_RETRY_FIRST_MS;
    cfg.reports.retry_max_ms = REPORT_BATTERY_RETRY_MAX_MS;
    cfg.reports.discovery_ms = REPORT_BATTERY_DISCOVERY_MS;
    return cfg;
}

static uint32_t all_discovery(const reporter_t *r)
{
    return r->discovery.takes_firmware ? (ALL_CONFIGS | FIRMWARE_MESSAGE) : ALL_CONFIGS;
}

static bool heartbeat_ok(const publish_policy_config_t *p)
{
    return p->heartbeat_ms >= MS_PER_S && p->heartbeat_ms % MS_PER_S == 0u &&
           p->heartbeat_ms / MS_PER_S <= HA_DISCOVERY_HEARTBEAT_MAX_S;
}

// Every config, once: one that cannot be built would otherwise be found in the middle
// of a session, and could never be sent.
static bool every_config_builds(reporter_t *r)
{
    for (unsigned e = 0u; e < (unsigned)HA_ENTITY_COUNT; ++e) {
        size_t len = 0u;
        if (ha_discovery_topic(r->topic, sizeof(r->topic), &r->discovery, (ha_entity_t)e) == 0u ||
            !ha_discovery_config(r->buf, sizeof(r->buf), &r->discovery, (ha_entity_t)e, &len)) {
            return false;
        }
    }
    return true;
}

// The pace's numbers, for what is published and for what discovery says of it.
static void take_pace_numbers(reporter_t *r)
{
    publish_policy_config_t p =
        (r->pace == REPORTER_CONTINUOUS) ? r->cfg.policy : r->cfg.reports.policy;
    r->discovery.heartbeat_s = p.heartbeat_ms / MS_PER_S;
    if (r->pace != REPORTER_CONTINUOUS && p.heartbeat_ms > r->cfg.reports.early_ms) {
        p.heartbeat_ms -= r->cfg.reports.early_ms;
    }
    if (r->pace == REPORTER_SELDOM) {
        p.co2_delta_ppm = INFINITY;
        p.temperature_delta_c = INFINITY;
        p.humidity_delta_rh = INFINITY;
        p.pressure_delta_hpa = INFINITY;
        p.iaq_delta = INFINITY;
    }
    publish_policy_configure(&r->policy, &p);
}

hal_status_t reporter_init(reporter_t *r, const reporter_deps_t *deps, const reporter_config_t *cfg)
{
    memset(r, 0, sizeof(*r));
    if (deps == NULL || cfg == NULL || deps->telemetry == NULL || deps->topics == NULL ||
        !heartbeat_ok(&cfg->policy) || !heartbeat_ok(&cfg->reports.policy) ||
        (deps->discovery.takes_firmware && deps->discovery.device.sw_version == NULL)) {
        return HAL_ERR_INVALID_ARG;
    }
    r->telemetry = deps->telemetry;
    r->net = deps->net;
    r->log = deps->log;
    r->topics = deps->topics;
    r->cfg = *cfg;
    r->discovery = deps->discovery;
    r->discovery.topics = deps->topics;
    publish_policy_init(&r->policy, &cfg->policy);
    firmware_offers_init(&r->offers, deps->discovery.device.sw_version);
    r->state = REPORTER_OFFLINE;
    r->outcome = LINK_UNKNOWN;
    r->owed_discovery = all_discovery(r);
    r->pace = REPORTER_ON_CHANGE;
    take_pace_numbers(r);
    const bool per_report = every_config_builds(r);
    r->pace = REPORTER_CONTINUOUS;
    take_pace_numbers(r);
    if (!per_report || !every_config_builds(r)) {
        memset(r, 0, sizeof(*r));
        return HAL_ERR_INVALID_ARG;
    }
    return HAL_OK;
}

static bool network_up(const reporter_t *r)
{
    return r->net == NULL || r->net->state(r->net) == NET_UP;
}

static void log_status(const reporter_t *r, log_level_t level, const char *msg, hal_status_t st)
{
    const log_field_t fields[] = {
        log_i64("status", (int64_t)st),
        log_u64("session", r->sessions),
    };
    port_log_write(r->log, level, REPORTER_TAG, msg, fields, sizeof(fields) / sizeof(fields[0]));
}

// --- what arrives ------------------------------------------------------------

static bool payload_is(const telemetry_message_t *m, const char *word)
{
    const size_t n = strlen(word);
    return !m->truncated && m->len == n && memcmp(m->payload, word, n) == 0;
}

// Home Assistant's status. Only its birth means anything: sent live, not from the
// broker's store -- a retained "online" says HA was up before this session, which the
// session's own discovery already covers.
static void take_ha_status(reporter_t *r, reporter_note_t *note)
{
    if (r->rx.retained || !payload_is(&r->rx, MQTT_STATUS_ONLINE)) {
        return;
    }
    r->births++;
    note->birth = true;
    if (r->state == REPORTER_ONLINE) {
        r->need_discovery = all_discovery(r);
    }
    const log_field_t fields[] = {log_u64("session", r->sessions)};
    port_log_write(r->log, LOG_LEVEL_INFO, REPORTER_TAG, "home assistant started: discovery again",
                   fields, 1u);
}

// Home Assistant is to be told anew what runs and what is offered, in this session or the next.
static void owe_firmware_message(reporter_t *r)
{
    r->owed_discovery |= FIRMWARE_MESSAGE;
    if (r->state == REPORTER_ONLINE) {
        r->need_discovery |= FIRMWARE_MESSAGE;
    }
}

static void log_offers(const reporter_t *r)
{
    const firmware_offer_t *offer = firmware_offers_standing(&r->offers);
    const log_field_t fields[] = {
        log_str("version", (offer != NULL) ? offer->version : "-"),
        log_u64("bytes", (offer != NULL) ? offer->bytes : 0u),
        log_str("running", r->offers.running),
    };
    port_log_write(r->log, LOG_LEVEL_INFO, REPORTER_TAG,
                   (offer != NULL) ? "a newer firmware is offered" : "no newer firmware is offered",
                   fields, sizeof(fields) / sizeof(fields[0]));
}

static void take_offer(reporter_t *r)
{
    // One that was cut is longer than any offer, and no offer as it stands.
    const firmware_heard_t heard =
        firmware_offers_hear(&r->offers, (const char *)r->rx.payload, r->rx.len);
    if (heard == FIRMWARE_HEARD_SAME) {
        return;
    }
    owe_firmware_message(r);
    if (heard == FIRMWARE_HEARD_NONSENSE) {
        const log_field_t fields[] = {log_u64("bytes", r->rx.len)};
        port_log_write(r->log, LOG_LEVEL_WARN, REPORTER_TAG, "an offer of firmware that is none",
                       fields, 1u);
        return;
    }
    log_offers(r);
}

static void take_command(reporter_t *r)
{
    if (r->rx.len == 0u) {
        return;  // cleared, by this device as a rule
    }
    r->need_clear = true;
    r->install_asked = payload_is(&r->rx, MQTT_FIRMWARE_INSTALL_WORD);
    const log_field_t fields[] = {
        log_bool("understood", r->install_asked),
        log_bool("kept", r->rx.retained),
    };
    port_log_write(r->log, r->install_asked ? LOG_LEVEL_INFO : LOG_LEVEL_WARN, REPORTER_TAG,
                   "asked to install the firmware", fields, sizeof(fields) / sizeof(fields[0]));
}

static bool is_from(reporter_t *r, const char *member)
{
    return mqtt_topics_member(r->topics, member, r->topic, sizeof(r->topic)) > 0u &&
           strcmp(r->rx.topic, r->topic) == 0;
}

// Everything the adapter holds.
static void drain(reporter_t *r, reporter_note_t *note)
{
    // Bounded: an adapter that never runs dry must not hold the loop.
    for (unsigned i = 0u; i < 4u * PORT_TELEMETRY_MIN_INBOX; ++i) {
        if (!r->telemetry->poll(r->telemetry, &r->rx)) {
            return;
        }
        if (strcmp(r->rx.topic, r->topics->ha_status) == 0) {
            take_ha_status(r, note);
        } else if (is_from(r, MQTT_TOPIC_FIRMWARE_OFFER)) {
            take_offer(r);
        } else if (is_from(r, MQTT_TOPIC_FIRMWARE_INSTALL)) {
            take_command(r);
        }
    }
}

// --- the session -----------------------------------------------------------------

// What a session starts with: all there is to say, or what a report still owes.
static void owe_the_start(reporter_t *r)
{
    const bool kept = r->pace == REPORTER_CONTINUOUS;
    r->need_ha_status = kept;
    r->need_offers = r->discovery.takes_firmware;
    r->need_online = true;
    r->need_discovery = kept ? all_discovery(r) : r->owed_discovery;
    r->need_clear = false;
    r->install_asked = false;
    r->heard_out = !r->discovery.takes_firmware;
    firmware_offers_begin(&r->offers);
    r->retry_publish_at_ms = 0u;
    r->refusal_logged = false;
    if (kept) {
        publish_policy_reset(&r->policy);
    }
}

static void begin_session(reporter_t *r, uint64_t now_ms, reporter_note_t *note)
{
    r->state = REPORTER_ONLINE;
    r->session_since_ms = now_ms;
    r->sessions++;
    owe_the_start(r);
    note->session_started = true;
    note->session = r->sessions;
    const log_field_t fields[] = {
        log_u64("session", r->sessions),
        log_u64("attempts", r->attempts),
        log_u64("now_ms", now_ms),
    };
    port_log_write(r->log, LOG_LEVEL_INFO, REPORTER_TAG, "session up", fields,
                   sizeof(fields) / sizeof(fields[0]));
}

static void attempt_failed(reporter_t *r, hal_status_t st, uint64_t now_ms);

// The session is gone -- the adapter noticed a drop, or the network went. If
// it had held for session_worked_ms, the next attempt is at once and the next
// failure starts the backoff afresh. One that dropped sooner with the network
// still up counts as a failed attempt, so a broker that takes every session
// and ends it, or an adapter that refuses everything in them, is tried less
// and less often, not in a loop.
static void end_session(reporter_t *r, bool network_lost, uint64_t now_ms, reporter_note_t *note)
{
    (void)r->telemetry->disconnect(r->telemetry);
    r->state = REPORTER_OFFLINE;
    r->sessions_lost++;
    r->retry_at_ms = now_ms;
    if (now_ms - r->session_since_ms >= r->cfg.session_worked_ms) {
        r->backoff_ms = 0u;
        r->attempt_failure_logged = false;
    } else if (!network_lost) {
        attempt_failed(r, HAL_ERR_NOT_READY, now_ms);
    }
    note->session_ended = true;
    note->network_lost = network_lost;
    const log_field_t fields[] = {
        log_u64("session", r->sessions),
        log_str("why", network_lost ? "network" : "dropped"),
        log_u64("now_ms", now_ms),
    };
    port_log_write(r->log, LOG_LEVEL_INFO, REPORTER_TAG, "session lost", fields,
                   sizeof(fields) / sizeof(fields[0]));
}

static void attempt_failed(reporter_t *r, hal_status_t st, uint64_t now_ms)
{
    r->attempts_failed++;
    r->state = REPORTER_OFFLINE;
    if (r->backoff_ms == 0u) {
        r->backoff_ms = r->cfg.backoff_first_ms;
    } else if (r->backoff_ms < r->cfg.backoff_max_ms) {
        r->backoff_ms = (r->backoff_ms > r->cfg.backoff_max_ms / 2u) ? r->cfg.backoff_max_ms
                                                                     : r->backoff_ms * 2u;
    }
    r->retry_at_ms = now_ms + r->backoff_ms;
    if (!r->attempt_failure_logged) {
        // Once per episode: an absent broker would otherwise fill the log.
        const log_field_t fields[] = {
            log_i64("status", (int64_t)st),
            log_u64("attempts", r->attempts),
            log_u64("retry_in_ms", r->backoff_ms),
        };
        port_log_write(r->log, LOG_LEVEL_WARN, REPORTER_TAG,
                       "no session: trying again, less often each time", fields,
                       sizeof(fields) / sizeof(fields[0]));
        r->attempt_failure_logged = true;
    }
}

// Asks the adapter for a session; what it answered.
static hal_status_t ask_for_a_session(reporter_t *r, reporter_note_t *note)
{
    const uint8_t offline[] = MQTT_STATUS_OFFLINE;
    const telemetry_session_t session = {
        .client_id = r->topics->device_id,
        .keepalive_s = r->cfg.keepalive_s,
        .will_topic = r->topics->status,
        .will_payload = offline,
        .will_len = sizeof(offline) - 1u,
        .will_qos = (uint8_t)MQTT_STATUS_QOS,
        .will_retain = MQTT_STATUS_RETAIN,
    };
    r->attempts++;
    const hal_status_t st = r->telemetry->connect(r->telemetry, &session);
    note->attempted = true;
    note->attempt_status = st;
    return st;
}

static void attempt(reporter_t *r, uint64_t now_ms, reporter_note_t *note)
{
    const hal_status_t st = ask_for_a_session(r, note);
    if (st != HAL_OK) {
        attempt_failed(r, st, now_ms);
        return;
    }
    r->state = REPORTER_CONNECTING;
    r->attempt_deadline_ms = now_ms + r->cfg.connect_timeout_ms;
}

// Where the session is, after this step's news.
static void advance_session(reporter_t *r, uint64_t now_ms, reporter_note_t *note)
{
    const bool link = network_up(r);

    if (r->state == REPORTER_ONLINE && (!link || !r->telemetry->is_connected(r->telemetry))) {
        end_session(r, !link, now_ms, note);
    }
    if (r->state == REPORTER_CONNECTING) {
        if (!link) {
            (void)r->telemetry->disconnect(r->telemetry);
            r->state = REPORTER_OFFLINE;
        } else if (r->telemetry->is_connected(r->telemetry)) {
            begin_session(r, now_ms, note);
        } else if (now_ms >= r->attempt_deadline_ms) {
            (void)r->telemetry->disconnect(r->telemetry);
            note->attempt_given_up = true;
            attempt_failed(r, HAL_ERR_TIMEOUT, now_ms);
        }
    }
    if (r->state == REPORTER_OFFLINE && !link) {
        // The backoff is the broker's: once the network is back, at once. The
        // adapter often sees the session drop a moment before the link does.
        r->retry_at_ms = now_ms;
    }
    if (r->state == REPORTER_OFFLINE && link && now_ms >= r->retry_at_ms) {
        attempt(r, now_ms, note);
        // An adapter that connects at once is online in this same step.
        if (r->state == REPORTER_CONNECTING && r->telemetry->is_connected(r->telemetry)) {
            begin_session(r, now_ms, note);
        }
    }
}

// --- a report --------------------------------------------------------------------

static void begin_report(reporter_t *r, publish_reason_t why, uint64_t now_ms,
                         reporter_note_t *note)
{
    r->reporting = true;
    r->why = why;
    r->report_until_ms = now_ms + r->cfg.reports.timeout_ms;
    r->state_sent = false;
    r->saying_goodbye = false;
    if (now_ms - r->discovery_at_ms >= r->cfg.reports.discovery_ms) {
        r->owed_discovery = all_discovery(r);
    }
    r->report_attempts = 0u;
    if (r->state == REPORTER_ONLINE) {  // the session that was kept until now
        r->need_discovery = r->owed_discovery;
    } else if (r->state == REPORTER_CONNECTING) {  // ... or was to be
        r->report_attempts = 1u;
        r->attempt_deadline_ms = now_ms + r->cfg.reports.connect_timeout_ms;
    }
    note->report_began = true;
    if (r->net != NULL) {
        (void)r->net->up(r->net);  // whether it can come up, its state tells
    }
}

static uint32_t doubled(uint32_t wait_ms, uint32_t first_ms, uint32_t max_ms)
{
    if (wait_ms == 0u) {
        return first_ms;
    }
    return (wait_ms > max_ms / 2u) ? max_ms : wait_ms * 2u;
}

static void log_failed_report(const reporter_t *r)
{
    const log_field_t fields[] = {
        log_str("got_to", link_status_name(r->outcome)),
        log_u64("next_in_ms", r->report_retry_ms),
    };
    port_log_write(r->log, LOG_LEVEL_WARN, REPORTER_TAG, "a report failed", fields,
                   sizeof(fields) / sizeof(fields[0]));
}

// How far the report under way has got: what it is called if it ends here.
static link_status_t got_to(const reporter_t *r)
{
    if (!network_up(r)) {
        return LINK_NO_WIFI;
    }
    return (r->state == REPORTER_ONLINE) ? LINK_FAILED : LINK_NO_BROKER;
}

// The report is over, and the network with it: everything reached the broker, LINK_SENT,
// or it got only as far as `outcome` and is owed whole.
static void end_report(reporter_t *r, link_status_t outcome, uint64_t now_ms, reporter_note_t *note)
{
    (void)r->telemetry->disconnect(r->telemetry);
    if (r->net != NULL) {
        (void)r->net->down(r->net);
    }
    r->state = REPORTER_OFFLINE;
    r->reporting = false;
    r->outcome = outcome;
    if (outcome == LINK_SENT) {
        r->report_retry_ms = 0u;
        r->not_before_ms = 0u;
    } else {
        publish_policy_reset(&r->policy);
        r->report_retry_ms =
            doubled(r->report_retry_ms, r->cfg.reports.retry_first_ms, r->cfg.reports.retry_max_ms);
        r->not_before_ms = now_ms + r->report_retry_ms;
        log_failed_report(r);
    }
    note->report_ended = true;
    note->outcome = outcome;
}

// All of it has reached the broker: only the goodbye is left.
static void say_goodbye(reporter_t *r, uint64_t now_ms)
{
    if ((r->owed_discovery & ALL_CONFIGS) != 0u) {
        r->discovery_at_ms = now_ms;
    }
    r->owed_discovery = 0u;
    (void)r->telemetry->disconnect(r->telemetry);
    r->state = REPORTER_OFFLINE;
    r->saying_goodbye = true;
    r->report_until_ms = now_ms + REPORT_GOODBYE_MS;
}

// --- what is owed -------------------------------------------------------------------

// A refused call: the session gone (the adapter noticed before is_connected()
// told), or the adapter not taking anything now.
static void refused(reporter_t *r, hal_status_t st, uint64_t now_ms, reporter_note_t *note)
{
    note->refused = st;
    if (st == HAL_ERR_NOT_READY) {
        if (r->reporting) {
            end_report(r, got_to(r), now_ms, note);
        } else {
            end_session(r, !network_up(r), now_ms, note);
        }
        return;
    }
    r->refusals++;
    r->retry_publish_at_ms = now_ms + r->cfg.retry_ms;
    if (!r->refusal_logged) {
        log_status(r, LOG_LEVEL_WARN, "a message refused: trying again", st);
        r->refusal_logged = true;
    }
}

static hal_status_t publish(reporter_t *r, const char *topic, const char *payload, size_t len,
                            uint8_t qos, bool retain)
{
    const hal_status_t st =
        r->telemetry->publish(r->telemetry, topic, (const uint8_t *)payload, len, qos, retain);
    if (st == HAL_OK) {
        r->refusal_logged = false;
    }
    return st;
}

// The lowest entity still owed.
static ha_entity_t next_discovery(uint32_t owed)
{
    unsigned e = 0u;
    while ((owed & (1u << e)) == 0u) {
        ++e;
    }
    return (ha_entity_t)e;
}

static bool subscribe(reporter_t *r, const char *filter, uint8_t qos, uint64_t now_ms,
                      reporter_note_t *note)
{
    const hal_status_t st = r->telemetry->subscribe(r->telemetry, filter, qos);
    if (st != HAL_OK) {
        refused(r, st, now_ms, note);
    }
    return st == HAL_OK;
}

static bool subscribe_to_own(reporter_t *r, const char *member, uint64_t now_ms,
                             reporter_note_t *note)
{
    (void)mqtt_topics_member(r->topics, member, r->topic, sizeof(r->topic));
    return subscribe(r, r->topic, (uint8_t)MQTT_FIRMWARE_QOS, now_ms, note);
}

// The offers before the command, which is of use only beside one.
static bool send_subscriptions(reporter_t *r, uint64_t now_ms, reporter_note_t *note)
{
    if (r->need_ha_status) {
        if (!subscribe(r, r->topics->ha_status, (uint8_t)MQTT_STATUS_QOS, now_ms, note)) {
            return false;
        }
        r->need_ha_status = false;
    }
    if (r->need_offers) {
        if (!subscribe_to_own(r, MQTT_TOPIC_FIRMWARE_OFFER, now_ms, note) ||
            !subscribe_to_own(r, MQTT_TOPIC_FIRMWARE_INSTALL, now_ms, note)) {
            return false;
        }
        r->need_offers = false;
    }
    return true;
}

static bool send_configs(reporter_t *r, uint64_t now_ms, reporter_note_t *note)
{
    while ((r->need_discovery & ALL_CONFIGS) != 0u) {
        const ha_entity_t e = next_discovery(r->need_discovery);
        size_t len = 0u;
        if (ha_discovery_topic(r->topic, sizeof(r->topic), &r->discovery, e) == 0u ||
            !ha_discovery_config(r->buf, sizeof(r->buf), &r->discovery, e, &len)) {
            // reporter_init() built every one: unreachable, and never answered
            // with an empty message, which would remove the entity.
            log_status(r, LOG_LEVEL_ERROR, "a discovery config could not be built", HAL_ERR_NO_MEM);
            r->need_discovery &= ~(1u << (unsigned)e);
            continue;
        }
        const hal_status_t st =
            publish(r, r->topic, r->buf, len, (uint8_t)MQTT_DISCOVERY_QOS, MQTT_DISCOVERY_RETAIN);
        if (st != HAL_OK) {
            refused(r, st, now_ms, note);
            return false;
        }
        r->need_discovery &= ~(1u << (unsigned)e);
        r->discovery_messages++;
        note->discovery_published++;
    }
    return true;
}

// Which firmware runs, which is offered, and the command off the broker, once the broker has been
// heard out: said sooner, Home Assistant would see an offer go and come at every session.
static bool send_firmware(reporter_t *r, uint64_t now_ms, reporter_note_t *note)
{
    if (r->need_clear) {
        (void)mqtt_topics_member(r->topics, MQTT_TOPIC_FIRMWARE_INSTALL, r->topic,
                                 sizeof(r->topic));
        const hal_status_t st =
            publish(r, r->topic, "", 0u, (uint8_t)MQTT_FIRMWARE_QOS, MQTT_FIRMWARE_RETAIN);
        if (st != HAL_OK) {
            refused(r, st, now_ms, note);
            return false;
        }
        r->need_clear = false;
    }
    if (!r->heard_out || (r->need_discovery & FIRMWARE_MESSAGE) == 0u) {
        return true;
    }
    const firmware_offer_t *offer = firmware_offers_standing(&r->offers);
    const size_t len =
        mqtt_payload_firmware(r->buf, sizeof(r->buf), r->offers.running,
                              (offer != NULL) ? offer->version : NULL, r->installing);
    (void)mqtt_topics_member(r->topics, MQTT_TOPIC_FIRMWARE_STATE, r->topic, sizeof(r->topic));
    const hal_status_t st =
        publish(r, r->topic, r->buf, len, (uint8_t)MQTT_FIRMWARE_QOS, MQTT_FIRMWARE_RETAIN);
    if (st != HAL_OK) {
        refused(r, st, now_ms, note);
        return false;
    }
    r->need_discovery &= ~FIRMWARE_MESSAGE;
    return true;
}

// Why the state is to go out now: in a report, once, for what the report began for,
// whether or not the air has moved back since.
static publish_reason_t state_due(const reporter_t *r, uint64_t now_ms)
{
    if (r->reporting) {
        return r->state_sent ? PUBLISH_REASON_NONE : r->why;
    }
    publish_decision_t d;
    publish_policy_evaluate(&r->policy, &r->latest.air, now_ms, &d);
    return d.due ? d.reason : PUBLISH_REASON_NONE;
}

static void send_state(reporter_t *r, uint64_t now_ms, reporter_note_t *note)
{
    const publish_reason_t reason = state_due(r, now_ms);
    if (reason == PUBLISH_REASON_NONE) {
        return;
    }
    const size_t len = mqtt_payload_state(r->buf, sizeof(r->buf), &r->latest);
    if (len == 0u) {
        // MQTT_PAYLOAD_STATE_MAX holds every message: unreachable.
        log_status(r, LOG_LEVEL_ERROR, "the state message could not be built", HAL_ERR_NO_MEM);
        return;
    }
    const hal_status_t st =
        publish(r, r->topics->state, r->buf, len, (uint8_t)MQTT_STATE_QOS, MQTT_STATE_RETAIN);
    if (st != HAL_OK) {
        refused(r, st, now_ms, note);
        return;
    }
    publish_policy_commit(&r->policy, &r->latest.air, now_ms);
    r->state_messages++;
    r->state_sent = true;
    r->published = true;
    r->last_published_ms = now_ms;
    r->state_by_reason[reason]++;
    note->state_published = true;
    note->reason = reason;
}

// In order, stopping at the first refusal: what follows waits for it.
static void work(reporter_t *r, uint64_t now_ms, reporter_note_t *note)
{
    if (now_ms < r->retry_publish_at_ms) {
        return;
    }
    if (!send_subscriptions(r, now_ms, note)) {
        return;
    }
    if (r->need_online) {
        const hal_status_t st =
            publish(r, r->topics->status, MQTT_STATUS_ONLINE, sizeof(MQTT_STATUS_ONLINE) - 1u,
                    (uint8_t)MQTT_STATUS_QOS, MQTT_STATUS_RETAIN);
        if (st != HAL_OK) {
            refused(r, st, now_ms, note);
            return;
        }
        r->need_online = false;
        note->online_published = true;
    }
    if (!send_configs(r, now_ms, note) || !send_firmware(r, now_ms, note)) {
        return;
    }
    send_state(r, now_ms, note);
}

// Whether anything is owed that waits for no reading, no time and no answer.
static bool owes(const reporter_t *r)
{
    const uint32_t waits = r->heard_out ? 0u : FIRMWARE_MESSAGE;
    return r->need_ha_status || r->need_offers || r->need_online || r->need_clear ||
           (r->need_discovery & ~waits) != 0u;
}

// Whatever the broker had kept for the subscriptions has come once something published after
// them is acknowledged (port_telemetry.h, settled()).
static void hear_the_broker_out(reporter_t *r, reporter_note_t *note)
{
    if (r->heard_out || r->need_offers || r->need_online || !r->telemetry->settled(r->telemetry)) {
        return;
    }
    drain(r, note);
    r->heard_out = true;
    if (firmware_offers_heard_out(&r->offers)) {
        owe_firmware_message(r);
        if (firmware_offers_standing(&r->offers) == NULL) {  // one that stands was logged as heard
            log_offers(r);
        }
    }
}

// The command, once it is off the broker and the offer is known that it is for.
static void pass_the_command_on(reporter_t *r, reporter_note_t *note)
{
    if (!r->install_asked || !r->heard_out || r->need_clear) {
        return;
    }
    r->install_asked = false;
    note->install = firmware_offers_standing(&r->offers) != NULL;
    if (!note->install) {
        port_log_write(r->log, LOG_LEVEL_WARN, REPORTER_TAG,
                       "asked to install the firmware, and none is offered", NULL, 0u);
    }
}

// What a session has to do in one step.
static void step_session(reporter_t *r, uint64_t now_ms, reporter_note_t *note)
{
    hear_the_broker_out(r, note);
    work(r, now_ms, note);
    if (r->state == REPORTER_ONLINE) {
        pass_the_command_on(r, note);
    }
}

static uint64_t next_deadline(const reporter_t *r, uint64_t now_ms)
{
    switch (r->state) {
        case REPORTER_OFFLINE:
            // Without the network, its adapter wakes the loop when it is back.
            return network_up(r) ? r->retry_at_ms : REPORTER_NO_DEADLINE;
        case REPORTER_CONNECTING:
            return r->attempt_deadline_ms;
        case REPORTER_ONLINE:
            break;
    }
    if (owes(r)) {
        return (r->retry_publish_at_ms > now_ms) ? r->retry_publish_at_ms : now_ms;
    }
    publish_decision_t d;
    publish_policy_evaluate(&r->policy, &r->latest.air, now_ms, &d);
    if (d.due && r->retry_publish_at_ms > now_ms) {
        return r->retry_publish_at_ms;
    }
    // No event tells that the broker has taken everything.
    const uint64_t look_ms = r->heard_out ? REPORTER_NO_DEADLINE : now_ms + REPORT_SETTLE_POLL_MS;
    return (d.next_deadline_ms < look_ms) ? d.next_deadline_ms : look_ms;
}

// The broker has not answered: it is asked again over the same network, or that is as far as
// the report gets. The adapter needs the pause to clear away what the attempt leaves.
static void unanswered(reporter_t *r, uint64_t now_ms, reporter_note_t *note)
{
    (void)r->telemetry->disconnect(r->telemetry);
    r->state = REPORTER_OFFLINE;
    r->attempts_failed++;
    if (r->report_attempts >= r->cfg.reports.attempts) {
        end_report(r, got_to(r), now_ms, note);
        return;
    }
    r->retry_at_ms = now_ms + r->cfg.reports.reconnect_pause_ms;
    const log_field_t fields[] = {
        log_u64("attempt", r->report_attempts),
        log_u64("again_in_ms", r->cfg.reports.reconnect_pause_ms),
    };
    port_log_write(r->log, LOG_LEVEL_WARN, REPORTER_TAG, "the broker did not answer", fields,
                   sizeof(fields) / sizeof(fields[0]));
}

static void attempt_for_a_report(reporter_t *r, uint64_t now_ms, reporter_note_t *note)
{
    r->report_attempts++;
    if (ask_for_a_session(r, note) != HAL_OK) {
        unanswered(r, now_ms, note);
        return;
    }
    r->state = REPORTER_CONNECTING;
    r->attempt_deadline_ms = now_ms + r->cfg.reports.connect_timeout_ms;
}

// The session of the report under way, as far as it gets in this step.
static void advance_report(reporter_t *r, uint64_t now_ms, reporter_note_t *note)
{
    const bool late = now_ms >= r->report_until_ms;
    if (r->saying_goodbye) {
        if (late || r->telemetry->settled(r->telemetry)) {
            end_report(r, LINK_SENT, now_ms, note);
        }
        return;
    }
    const bool link = network_up(r);
    const bool lost = !link && (r->state != REPORTER_OFFLINE || r->report_attempts > 0u);
    const bool dropped = r->state == REPORTER_ONLINE && !r->telemetry->is_connected(r->telemetry);
    if (late || lost || dropped || (r->net != NULL && r->net->state(r->net) == NET_FAILED)) {
        end_report(r, got_to(r), now_ms, note);
        return;
    }
    if (r->state == REPORTER_OFFLINE && link && now_ms >= r->retry_at_ms) {
        attempt_for_a_report(r, now_ms, note);
    }
    if (r->state == REPORTER_CONNECTING) {
        if (r->telemetry->is_connected(r->telemetry)) {
            begin_session(r, now_ms, note);
        } else if (now_ms >= r->attempt_deadline_ms) {
            note->attempt_given_up = true;
            unanswered(r, now_ms, note);
        }
    }
    if (r->state != REPORTER_ONLINE) {
        return;
    }
    step_session(r, now_ms, note);
    // With a command passed on the session waits for the pace that goes with it.
    if (r->reporting && r->state_sent && r->heard_out && !owes(r) && !note->install &&
        r->telemetry->settled(r->telemetry)) {
        say_goodbye(r, now_ms);
    }
}

// When the report under way goes on without anything arriving.
static uint64_t report_goes_on_ms(const reporter_t *r, uint64_t now_ms)
{
    uint64_t at_ms = r->report_until_ms;  // the network, whose adapter wakes the loop
    if (r->state == REPORTER_ONLINE || r->saying_goodbye) {
        at_ms = now_ms + REPORT_SETTLE_POLL_MS;
    } else if (r->state == REPORTER_CONNECTING) {
        at_ms = r->attempt_deadline_ms;
    } else if (r->report_attempts > 0u) {
        at_ms = r->retry_at_ms;
    }
    return (at_ms < r->report_until_ms) ? at_ms : r->report_until_ms;
}

// Before this none begins: the next try after a failure, and a measurement worth waiting for,
// which the first one of all does not.
static uint64_t no_report_before(const reporter_t *r)
{
    const bool first = r->outcome == LINK_UNKNOWN;
    return (first || r->not_before_ms > r->wait_until_ms) ? r->not_before_ms : r->wait_until_ms;
}

// Why a report is to begin with `air`, if one may.
static publish_reason_t report_due(const reporter_t *r, const air_sample_t *air, uint64_t now_ms)
{
    publish_decision_t d;
    publish_policy_evaluate(&r->policy, air, now_ms, &d);
    return (d.due && now_ms >= no_report_before(r)) ? d.reason : PUBLISH_REASON_NONE;
}

// Begins a report when one is due and takes the one under way further. Returns when to
// go on, or when the next is due.
static uint64_t step_reports(reporter_t *r, uint64_t now_ms, reporter_note_t *note)
{
    const publish_reason_t why = report_due(r, &r->latest.air, now_ms);
    if (!r->reporting && why != PUBLISH_REASON_NONE) {
        begin_report(r, why, now_ms, note);
    }
    if (r->reporting) {
        advance_report(r, now_ms, note);
    }
    if (r->reporting) {
        return report_goes_on_ms(r, now_ms);
    }
    publish_decision_t d;
    publish_policy_evaluate(&r->policy, &r->latest.air, now_ms, &d);
    const uint64_t before_ms = no_report_before(r);
    return (d.next_deadline_ms > before_ms) ? d.next_deadline_ms : before_ms;
}

void reporter_set_pace(reporter_t *r, reporter_pace_t pace, uint64_t now_ms)
{
    if (r->telemetry == NULL || pace == r->pace) {
        return;
    }
    const bool from_kept = r->pace == REPORTER_CONTINUOUS;
    r->pace = pace;
    take_pace_numbers(r);
    if (!from_kept && pace != REPORTER_CONTINUOUS) {
        return;
    }
    r->owed_discovery = all_discovery(r);
    r->reporting = false;
    r->saying_goodbye = false;
    r->outcome = LINK_UNKNOWN;
    r->not_before_ms = 0u;
    r->report_retry_ms = 0u;
    r->retry_at_ms = now_ms;
    r->backoff_ms = 0u;
    publish_policy_reset(&r->policy);
    if (pace == REPORTER_CONTINUOUS) {
        owe_the_start(r);  // in the session of a report under way, if there is one
        if (r->net != NULL) {
            (void)r->net->up(r->net);
        }
    }
}

void reporter_wait_until(reporter_t *r, uint64_t at_ms)
{
    r->wait_until_ms = at_ms;
}

bool reporter_sends(const reporter_t *r, const air_sample_t *air, uint64_t now_ms)
{
    if (r == NULL || r->telemetry == NULL || r->pace == REPORTER_CONTINUOUS) {
        return false;
    }
    return r->reporting ? !r->state_sent : report_due(r, air, now_ms) != PUBLISH_REASON_NONE;
}

const air_sample_t *reporter_last_sent(const reporter_t *r)
{
    return (r != NULL && r->policy.kept.have_last) ? &r->policy.kept.last : NULL;
}

firmware_news_t reporter_firmware_news(const reporter_t *r)
{
    if (r == NULL || r->telemetry == NULL) {
        return FIRMWARE_NEWS_UNKNOWN;
    }
    if (firmware_offers_standing(&r->offers) != NULL) {
        return FIRMWARE_NEWS_OFFER;
    }
    return r->offers.known ? FIRMWARE_NEWS_NONE : FIRMWARE_NEWS_UNKNOWN;
}

const firmware_offer_t *reporter_offer(const reporter_t *r)
{
    return (reporter_firmware_news(r) == FIRMWARE_NEWS_OFFER) ? firmware_offers_standing(&r->offers)
                                                              : NULL;
}

void reporter_set_installing(reporter_t *r, bool installing)
{
    if (r != NULL && r->discovery.takes_firmware && r->installing != installing) {
        r->installing = installing;
        owe_firmware_message(r);
    }
}

bool reporter_busy(const reporter_t *r)
{
    return r != NULL && r->reporting;
}

void reporter_keep(const reporter_t *r, reporter_kept_t *out)
{
    memset(out, 0, sizeof(*out));
    out->pace = r->pace;
    out->policy = r->policy.kept;
    out->owed_discovery = r->owed_discovery;
    out->discovery_at_ms = r->discovery_at_ms;
    out->outcome = r->outcome;
    out->not_before_ms = r->not_before_ms;
    out->report_retry_ms = r->report_retry_ms;
    out->sessions = r->sessions;
    out->state_messages = r->state_messages;
    out->refusals = r->refusals;
    out->published = r->published;
    out->last_published_ms = r->last_published_ms;
    out->last_rssi_dbm = r->last_rssi_dbm;
    out->offers_known = r->offers.known;
    out->offer = r->offers.offer;
}

void reporter_resume(reporter_t *r, const reporter_kept_t *kept)
{
    r->pace = kept->pace;
    take_pace_numbers(r);
    r->policy.kept = kept->policy;
    r->owed_discovery = kept->owed_discovery;
    r->discovery_at_ms = kept->discovery_at_ms;
    r->outcome = kept->outcome;
    r->not_before_ms = kept->not_before_ms;
    r->report_retry_ms = kept->report_retry_ms;
    r->sessions = kept->sessions;
    r->state_messages = kept->state_messages;
    r->refusals = kept->refusals;
    r->published = kept->published;
    r->last_published_ms = kept->last_published_ms;
    r->last_rssi_dbm = kept->last_rssi_dbm;
    r->offers.known = kept->offers_known;
    r->offers.offer = kept->offer;
}

uint64_t reporter_step(reporter_t *r, const air_reading_t *reading, uint64_t now_ms,
                       reporter_note_t *note)
{
    reporter_note_t scratch;
    if (note == NULL) {
        note = &scratch;
    }
    memset(note, 0, sizeof(*note));
    note->refused = HAL_OK;
    note->attempt_status = HAL_OK;
    if (r->telemetry == NULL) {
        return REPORTER_NO_DEADLINE;  // never initialised
    }

    r->latest.air = reading->air;
    r->latest.battery_percent = reading->battery_percent;
    r->latest.battery_mv = reading->battery_mv;
    r->latest.power_source = reading->power_source;
    r->latest.has_rssi = r->net != NULL && r->net->state(r->net) == NET_UP;
    r->latest.rssi_dbm = r->latest.has_rssi ? r->net->rssi_dbm(r->net) : (int8_t)PORT_NET_RSSI_NONE;
    if (r->latest.rssi_dbm != PORT_NET_RSSI_NONE) {
        r->last_rssi_dbm = r->latest.rssi_dbm;
    }
    r->latest.uptime_s = (uint32_t)(now_ms / MS_PER_S);

    drain(r, note);
    uint64_t due = 0u;
    if (r->pace == REPORTER_CONTINUOUS) {
        advance_session(r, now_ms, note);
        if (r->state == REPORTER_ONLINE) {
            step_session(r, now_ms, note);
        }
        due = next_deadline(r, now_ms);
    } else {
        due = step_reports(r, now_ms, note);
    }
    note->session = r->sessions;
    return due;
}

link_status_t reporter_link(const reporter_t *r)
{
    if (r == NULL || r->telemetry == NULL) {
        return LINK_OFF;
    }
    if (r->pace != REPORTER_CONTINUOUS) {
        return r->outcome;
    }
    if (!network_up(r)) {
        return LINK_NO_WIFI;
    }
    return (r->state == REPORTER_ONLINE) ? LINK_ONLINE : LINK_NO_BROKER;
}

void reporter_status(const reporter_t *r, reporter_status_t *out)
{
    memset(out, 0, sizeof(*out));
    out->link = reporter_link(r);
    out->rssi_dbm = (int8_t)PORT_NET_RSSI_NONE;
    if (out->link == LINK_OFF) {
        return;
    }
    if (r->net != NULL) {
        out->has_net = true;
        out->net = r->net->state(r->net);
        out->rssi_dbm = r->net->rssi_dbm(r->net);
        r->net->info(r->net, &out->net_info);
    }
    out->last_rssi_dbm = r->last_rssi_dbm;
    out->state = r->state;
    out->state_messages = r->state_messages;
    out->refusals = r->refusals;
    out->published = r->published;
    out->last_published_ms = r->last_published_ms;
}
