// SPDX-License-Identifier: Apache-2.0

#include "reporting/publish_policy.h"

#include <stddef.h>
#include <string.h>

#include "reporting/mqtt_payload.h"
#include "reporting/report_limits.h"

publish_policy_config_t publish_policy_config_default(void)
{
    publish_policy_config_t cfg;
    cfg.co2_delta_ppm = REPORT_CO2_DELTA_PPM;
    cfg.temperature_delta_c = REPORT_TEMPERATURE_DELTA_C;
    cfg.humidity_delta_rh = REPORT_HUMIDITY_DELTA_RH;
    cfg.pressure_delta_hpa = REPORT_PRESSURE_DELTA_HPA;
    cfg.iaq_delta = REPORT_IAQ_DELTA;
    cfg.heartbeat_ms = REPORT_HEARTBEAT_MS;
    cfg.min_interval_ms = REPORT_MIN_INTERVAL_MS;
    return cfg;
}

void publish_policy_init(publish_policy_t *p, const publish_policy_config_t *cfg)
{
    memset(p, 0, sizeof(*p));
    publish_policy_configure(p, cfg);
}

void publish_policy_configure(publish_policy_t *p, const publish_policy_config_t *cfg)
{
    p->cfg = *cfg;
    if (p->cfg.heartbeat_ms == 0u) {
        p->cfg.heartbeat_ms = 1u;
    }
}

void publish_policy_reset(publish_policy_t *p)
{
    p->kept.have_last = false;
}

// The status of every quantity the state message carries, and IAQ's accuracy,
// which it carries as a word of its own -- any step of it, not only the
// screen's question mark (measurement_low_accuracy()).
static bool statuses_differ(const air_sample_t *a, const air_sample_t *b)
{
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        if (mqtt_payload_key((quantity_t)q) != NULL &&
            a->by_quantity[q].status != b->by_quantity[q].status) {
            return true;
        }
    }
    return a->iaq.accuracy != b->iaq.accuracy;
}

// The quantity that has moved by more than its delta since the last message,
// the first of them in this order.
static publish_reason_t moved_reason(const publish_policy_t *p, const air_sample_t *air)
{
    const struct {
        publish_reason_t reason;
        quantity_t quantity;
        float delta;
    } deltas[] = {
        {PUBLISH_REASON_CO2, QUANTITY_CO2, p->cfg.co2_delta_ppm},
        {PUBLISH_REASON_TEMPERATURE, QUANTITY_TEMPERATURE, p->cfg.temperature_delta_c},
        {PUBLISH_REASON_HUMIDITY, QUANTITY_HUMIDITY, p->cfg.humidity_delta_rh},
        {PUBLISH_REASON_PRESSURE, QUANTITY_PRESSURE, p->cfg.pressure_delta_hpa},
        {PUBLISH_REASON_IAQ, QUANTITY_IAQ, p->cfg.iaq_delta},
    };
    for (size_t i = 0u; i < sizeof(deltas) / sizeof(deltas[0]); ++i) {
        const quantity_t q = deltas[i].quantity;
        if (measurement_moved(&air->by_quantity[q], &p->kept.last.by_quantity[q],
                              deltas[i].delta)) {
            return deltas[i].reason;
        }
    }
    return PUBLISH_REASON_NONE;
}

static publish_reason_t due_reason(const publish_policy_t *p, const air_sample_t *air,
                                   uint64_t now_ms)
{
    if (!p->kept.have_last) {
        return PUBLISH_REASON_SESSION;
    }
    if (statuses_differ(air, &p->kept.last)) {
        return PUBLISH_REASON_STATUS;
    }
    const publish_reason_t moved = moved_reason(p, air);
    if (moved != PUBLISH_REASON_NONE) {
        return moved;
    }
    // The clock restarted: the old stamp means nothing, and the heartbeat is due.
    if (now_ms < p->kept.last_ms || now_ms - p->kept.last_ms >= (uint64_t)p->cfg.heartbeat_ms) {
        return PUBLISH_REASON_HEARTBEAT;
    }
    return PUBLISH_REASON_NONE;
}

void publish_policy_evaluate(const publish_policy_t *p, const air_sample_t *air, uint64_t now_ms,
                             publish_decision_t *out)
{
    memset(out, 0, sizeof(*out));
    out->reason = due_reason(p, air, now_ms);

    if (out->reason == PUBLISH_REASON_NONE) {
        out->next_deadline_ms = p->kept.last_ms + (uint64_t)p->cfg.heartbeat_ms;
        return;
    }
    // One message per cycle, the session's first excepted, and not across a
    // clock restart.
    if (out->reason != PUBLISH_REASON_SESSION && now_ms >= p->kept.last_ms) {
        const uint64_t allowed_at = p->kept.last_ms + (uint64_t)p->cfg.min_interval_ms;
        if (now_ms < allowed_at) {
            out->held_for_interval = true;
            out->next_deadline_ms = allowed_at;
            return;
        }
    }
    out->due = true;
    out->next_deadline_ms = now_ms;
}

void publish_policy_commit(publish_policy_t *p, const air_sample_t *published, uint64_t now_ms)
{
    p->kept.last = *published;
    p->kept.have_last = true;
    p->kept.last_ms = now_ms;
}

const char *publish_policy_reason_name(publish_reason_t reason)
{
    switch (reason) {
        case PUBLISH_REASON_NONE:
            return "none";
        case PUBLISH_REASON_SESSION:
            return "session";
        case PUBLISH_REASON_STATUS:
            return "status";
        case PUBLISH_REASON_CO2:
            return "co2";
        case PUBLISH_REASON_TEMPERATURE:
            return "temperature";
        case PUBLISH_REASON_HUMIDITY:
            return "humidity";
        case PUBLISH_REASON_PRESSURE:
            return "pressure";
        case PUBLISH_REASON_IAQ:
            return "iaq";
        case PUBLISH_REASON_HEARTBEAT:
            return "heartbeat";
        case PUBLISH_REASON_SETTINGS:
            return "settings";
        case PUBLISH_REASON_COUNT:
            break;
    }
    return "?";
}
