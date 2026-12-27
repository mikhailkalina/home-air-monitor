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
_Static_assert((unsigned)HA_ENTITY_COUNT <= 32u, "need_discovery has a bit per entity");
_Static_assert((unsigned)SETTING_COUNT <= 32u, "need_clear has a bit per setting");

#define ALL_DISCOVERY ((uint32_t)((1ull << (unsigned)HA_ENTITY_COUNT) - 1ull))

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
    cfg.reports.retry_first_ms = REPORT_BATTERY_RETRY_FIRST_MS;
    cfg.reports.retry_max_ms = REPORT_BATTERY_RETRY_MAX_MS;
    cfg.reports.discovery_ms = REPORT_BATTERY_DISCOVERY_MS;
    return cfg;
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
    r->discovery.answers_late = r->pace != REPORTER_CONTINUOUS;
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
        !heartbeat_ok(&cfg->policy) || !heartbeat_ok(&cfg->reports.policy)) {
        return HAL_ERR_INVALID_ARG;
    }
    r->telemetry = deps->telemetry;
    r->net = deps->net;
    r->log = deps->log;
    r->topics = deps->topics;
    r->cfg = *cfg;
    r->discovery = deps->discovery;
    r->discovery.topics = deps->topics;
    r->discovery.has_settings = true;  // it may have: their configs are checked too
    publish_policy_init(&r->policy, &cfg->policy);
    r->state = REPORTER_OFFLINE;
    r->outcome = LINK_UNKNOWN;
    r->owed_discovery = ALL_DISCOVERY;
    r->pace = REPORTER_ON_CHANGE;
    take_pace_numbers(r);
    const bool per_report = every_config_builds(r);
    r->pace = REPORTER_CONTINUOUS;
    take_pace_numbers(r);
    if (!per_report || !every_config_builds(r)) {
        memset(r, 0, sizeof(*r));
        return HAL_ERR_INVALID_ARG;
    }
    r->discovery.has_settings = false;
    return HAL_OK;
}

void reporter_offer_settings(reporter_t *r, const settings_t *now,
                             reporter_change_settings_fn change, void *ctx)
{
    r->settings = *now;
    r->change = change;
    r->change_ctx = ctx;
    r->discovery.has_settings = true;
}

void reporter_settings_are(reporter_t *r, const settings_t *now)
{
    if (r->settings.interval_s != now->interval_s || r->settings.dynamic != now->dynamic) {
        r->settings = *now;
        r->answer_due = true;
    }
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
        r->need_discovery = ALL_DISCOVERY;
    }
    const log_field_t fields[] = {log_u64("session", r->sessions)};
    port_log_write(r->log, LOG_LEVEL_INFO, REPORTER_TAG, "home assistant started: discovery again",
                   fields, 1u);
}

// The setting that the message is a command for; SETTING_COUNT for none.
static setting_t commanded(reporter_t *r)
{
    for (unsigned s = 0u; r->change != NULL && s < (unsigned)SETTING_COUNT; ++s) {
        if (mqtt_topics_command(r->topics, setting_name((setting_t)s), r->topic, sizeof(r->topic)) >
                0u &&
            strcmp(r->rx.topic, r->topic) == 0) {
            return (setting_t)s;
        }
    }
    return SETTING_COUNT;
}

static void take_command(reporter_t *r, setting_t setting)
{
    if (r->rx.len == 0u) {
        return;  // a topic cleared, by this device as a rule
    }
    r->need_clear |= 1u << (unsigned)setting;
    r->answer_due = true;
    settings_t asked = r->settings;
    // A message cut short is longer than any value, and refused as one.
    const bool understood = settings_set(&asked, setting, (const char *)r->rx.payload, r->rx.len);
    const log_field_t fields[] = {
        log_str("setting", setting_name(setting)),
        log_bool("understood", understood),
        log_bool("kept", r->rx.retained),
    };
    port_log_write(r->log, understood ? LOG_LEVEL_INFO : LOG_LEVEL_WARN, REPORTER_TAG,
                   "asked for a setting", fields, sizeof(fields) / sizeof(fields[0]));
    if (understood) {
        r->change(r->change_ctx, &asked);
    }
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
            continue;
        }
        const setting_t setting = commanded(r);
        if (setting != SETTING_COUNT) {
            take_command(r, setting);
        }
    }
}

// --- the session -----------------------------------------------------------------

// What a session starts with: all there is to say, or what a report still owes.
static void owe_the_start(reporter_t *r)
{
    const bool kept = r->pace == REPORTER_CONTINUOUS;
    r->need_commands = r->change != NULL;
    r->need_birth = kept;
    r->need_online = true;
    r->need_discovery = kept ? ALL_DISCOVERY : r->owed_discovery;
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
        r->owed_discovery = ALL_DISCOVERY;
    }
    if (r->state == REPORTER_ONLINE) {  // the session that was kept until now
        r->need_discovery = r->owed_discovery;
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
    if (r->owed_discovery != 0u) {
        r->owed_discovery = 0u;
        r->discovery_at_ms = now_ms;
    }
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

static bool send_discovery(reporter_t *r, uint64_t now_ms, reporter_note_t *note)
{
    while (r->need_discovery != 0u) {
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

// The subscriptions owed, the commands' first: what the broker keeps for them then comes
// before its acknowledgement of anything published after (port_telemetry.h, settled()).
static bool send_subscriptions(reporter_t *r, uint64_t now_ms, reporter_note_t *note)
{
    const struct {
        bool *owed;
        const char *filter;
        uint8_t qos;
    } all[] = {
        {&r->need_commands, r->topics->commands, (uint8_t)MQTT_COMMAND_QOS},
        {&r->need_birth, r->topics->ha_status, (uint8_t)MQTT_STATUS_QOS},
    };
    for (size_t i = 0u; i < sizeof(all) / sizeof(all[0]); ++i) {
        if (!*all[i].owed) {
            continue;
        }
        const hal_status_t st = r->telemetry->subscribe(r->telemetry, all[i].filter, all[i].qos);
        if (st != HAL_OK) {
            refused(r, st, now_ms, note);
            return false;
        }
        *all[i].owed = false;
    }
    return true;
}

// The commands read, off the broker. One that came after the clearing was sent stays, and
// comes in this session or the next.
static bool clear_commands(reporter_t *r, uint64_t now_ms, reporter_note_t *note)
{
    for (unsigned s = 0u; s < (unsigned)SETTING_COUNT; ++s) {
        if ((r->need_clear & (1u << s)) == 0u) {
            continue;
        }
        (void)mqtt_topics_command(r->topics, setting_name((setting_t)s), r->topic,
                                  sizeof(r->topic));
        const hal_status_t st =
            publish(r, r->topic, "", 0u, (uint8_t)MQTT_COMMAND_QOS, MQTT_COMMAND_RETAIN);
        if (st != HAL_OK) {
            refused(r, st, now_ms, note);
            return false;
        }
        r->need_clear &= ~(1u << s);
    }
    return true;
}

// Why the state is to go out now: for the settings, at once; in a report, once, for what
// the report began for, whether or not the air has moved back since.
static publish_reason_t state_due(const reporter_t *r, uint64_t now_ms)
{
    if (r->answer_due) {
        return PUBLISH_REASON_SETTINGS;
    }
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
    r->latest.has_settings = r->change != NULL;
    r->latest.settings = r->settings;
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
    r->answer_due = false;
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
    if (!send_discovery(r, now_ms, note) || !clear_commands(r, now_ms, note)) {
        return;
    }
    send_state(r, now_ms, note);
}

// Whether anything is owed that waits for no reading and no time.
static bool owes(const reporter_t *r)
{
    return r->need_commands || r->need_birth || r->need_online || r->need_discovery != 0u ||
           r->need_clear != 0u || r->answer_due;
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
    return d.next_deadline_ms;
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
    const bool lost = r->state != REPORTER_OFFLINE && !link;
    const bool dropped = r->state == REPORTER_ONLINE && !r->telemetry->is_connected(r->telemetry);
    if (late || lost || dropped || (r->net != NULL && r->net->state(r->net) == NET_FAILED)) {
        end_report(r, got_to(r), now_ms, note);
        return;
    }
    if (r->state == REPORTER_OFFLINE && link) {
        if (ask_for_a_session(r, note) != HAL_OK) {
            end_report(r, got_to(r), now_ms, note);
            return;
        }
        r->state = REPORTER_CONNECTING;
        r->attempt_deadline_ms = r->report_until_ms;
    }
    if (r->state == REPORTER_CONNECTING && r->telemetry->is_connected(r->telemetry)) {
        begin_session(r, now_ms, note);
    }
    if (r->state != REPORTER_ONLINE) {
        return;
    }
    work(r, now_ms, note);
    if (!r->reporting || !r->state_sent || !r->telemetry->settled(r->telemetry)) {
        return;
    }
    // Whatever the broker kept for the settings has come before that last acknowledgement.
    drain(r, note);
    if (!owes(r)) {
        say_goodbye(r, now_ms);
    }
}

// Begins a report when one is due and takes the one under way further. Returns when to
// go on, or when the next is due.
static uint64_t step_reports(reporter_t *r, uint64_t now_ms, reporter_note_t *note)
{
    publish_decision_t d;
    publish_policy_evaluate(&r->policy, &r->latest.air, now_ms, &d);
    if (!r->reporting && d.due && now_ms >= r->not_before_ms) {
        begin_report(r, d.reason, now_ms, note);
    }
    if (r->reporting) {
        advance_report(r, now_ms, note);
    }
    if (r->reporting) {
        const bool soon = r->state == REPORTER_ONLINE || r->saying_goodbye;
        return soon ? now_ms + REPORT_SETTLE_POLL_MS : r->report_until_ms;
    }
    publish_policy_evaluate(&r->policy, &r->latest.air, now_ms, &d);
    return (d.next_deadline_ms > r->not_before_ms) ? d.next_deadline_ms : r->not_before_ms;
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
    r->owed_discovery = ALL_DISCOVERY;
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
            work(r, now_ms, note);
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
