// SPDX-License-Identifier: Apache-2.0

#include "app/power_status.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

void power_status_init(power_status_t *ps, port_power_t *power, const battery_gauge_config_t *cfg)
{
    memset(ps, 0, sizeof(*ps));
    ps->power = power;
    ps->last_status = HAL_ERR_NOT_READY;
    battery_gauge_init(&ps->gauge, cfg);
}

void power_status_step(power_status_t *ps, uint64_t now_ms, air_reading_t *reading)
{
    const power_source_t source = ps->power->source(ps->power);
    if (source != ps->source) {
        // battery_gauge_init() clears the gauge before it copies the
        // configuration, so the configuration is copied out first.
        const battery_gauge_config_t cfg = ps->gauge.cfg;
        battery_gauge_init(&ps->gauge, &cfg);
        ps->source = source;
    }
    reading->power_source = source;
    if (battery_gauge_due(&ps->gauge, now_ms)) {
        uint16_t mv = 0u;
        ps->last_status = ps->power->battery_mv(ps->power, &mv);
        const bool ok = ps->last_status == HAL_OK;
        if (ok) {
            ps->last_mv = mv;
        }
        battery_gauge_sample(&ps->gauge, ok, mv, now_ms);
    }
    battery_gauge_fill(&ps->gauge, now_ms, &reading->battery_percent, &reading->battery_mv);
}

void power_status_keep(const power_status_t *ps, power_status_kept_t *out)
{
    out->gauge = ps->gauge.kept;
    out->source = ps->source;
}

void power_status_resume(power_status_t *ps, const power_status_kept_t *kept)
{
    ps->gauge.kept = kept->gauge;
    ps->source = kept->source;
}
