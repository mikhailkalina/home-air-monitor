// SPDX-License-Identifier: Apache-2.0

#include "sim_power.h"

#include <stdio.h>
#include <string.h>

#include "app/battery_gauge.h"
#include "energy_model.h"
#include "scd4x_source.h"

#define SIM_BATTERY_SOURCE_ID 3u  // the gauge's, as the board's: not a sensor's

// A lithium cell's span, outside which the voltage is no cell
// (core/app/battery_gauge.h), as the board's limits say.
#define SIM_LOWEST_CELL_MV 2500u
#define SIM_HIGHEST_CELL_MV 4400u

#define PROFILE_PREFIX "profile:"
#define SIM_PROFILE_ERROR_MAX 320u

#define MS_PER_S 1000u
#define MC_PER_MAH 3600.0

static bool read_profile(sim_power_t *p, const char *path)
{
    char err[SIM_PROFILE_ERROR_MAX];
    if (!power_profile_load(&p->profile, path, err, sizeof(err))) {
        fprintf(stderr, "--power: %s\n", err);
        return false;
    }
    p->follows_a_file = true;
    return true;
}

static void print_start(const sim_power_t *p, const sim_args_t *args)
{
    printf("[sim] power: %s, the node at %u mV%s\n", power_source_name(p->port.source),
           (unsigned)p->port.battery_mv, p->follows_a_file ? ", and on by the profile" : "");
    if (p->port.source == POWER_SOURCE_BATTERY || p->follows_a_file) {
        printf("[sim] on the battery: CO2 every %u s, looks %s; at that pace the memory of the "
               "SCD41's self-calibration lasts %u %% of the sensor's life\n",
               (unsigned)args->settings.interval_s, args->settings.dynamic ? "on" : "off",
               (unsigned)scd4x_self_calibration_life_percent(args->settings.interval_s * MS_PER_S));
    }
}

bool sim_power_start(sim_power_t *p, const sim_args_t *args, uint8_t co2_id)
{
    const size_t prefix = strlen(PROFILE_PREFIX);
    adp_power_sim_init(&p->port, POWER_SOURCE_UNKNOWN, 0u);
    energy_meter_init(&p->meter, co2_id);
    p->mode_shown = POWER_MODE_USB;
    if (strncmp(args->power, PROFILE_PREFIX, prefix) == 0) {
        if (!read_profile(p, args->power + prefix)) {
            return false;
        }
    } else if (!adp_power_sim_parse(&p->port, args->power)) {
        fprintf(stderr,
                "--power must be usb, battery:<mv>, <mv> 1 to 9999, or profile:<file>, not %s\n",
                args->power);
        return false;
    }
    sim_power_at(p, 0u, 0u);
    print_start(p, args);
    return true;
}

// A straight line from 3,300 mV empty to 4,200 mV full, not the board's ESTIMATE
// (platform/esp32_t5s3/board_battery.c): the simulator shows the plumbing, not a cell.
void sim_power_set_up(sim_power_t *p, power_status_t *status)
{
    static const battery_curve_point_t k_curve[] = {{3300u, 0u}, {4200u, 100u}};
    battery_gauge_config_t cfg = battery_gauge_config_default();
    cfg.curve = k_curve;
    cfg.curve_points = sizeof(k_curve) / sizeof(k_curve[0]);
    cfg.lowest_cell_mv = SIM_LOWEST_CELL_MV;
    cfg.highest_cell_mv = SIM_HIGHEST_CELL_MV;
    cfg.source_id = SIM_BATTERY_SOURCE_ID;
    power_status_init(status, adp_power_sim_port(&p->port), &cfg);
}

void sim_power_at(sim_power_t *p, uint64_t now_ms, uint64_t passed_ms)
{
    energy_meter_time(&p->meter, passed_ms);
    if (p->follows_a_file) {
        adp_power_sim_set(&p->port, power_profile_source(&p->profile, now_ms),
                          power_profile_mv(&p->profile, now_ms));
    }
    energy_meter_supply(&p->meter, p->port.source);
}

uint64_t sim_power_next_usb_ms(const sim_power_t *p, uint64_t now_ms)
{
    return p->follows_a_file ? power_profile_next_usb_ms(&p->profile, now_ms) : POWER_PROFILE_NEVER;
}

void sim_power_show_mode(sim_power_t *p, power_mode_t mode, uint64_t now_ms)
{
    if (mode != p->mode_shown) {
        printf("[power] %s, %u mV now_ms=%llu\n", power_mode_name(mode),
               (unsigned)p->port.battery_mv, (unsigned long long)now_ms);
        p->mode_shown = mode;
    }
}

void sim_power_summary(const sim_power_t *p)
{
    const energy_use_t *u = &p->meter.use;
    if (u->elapsed_ms == 0u) {
        return;
    }
    printf("[battery] summary: %llu s, %u wakes, %u CO2 and %u air measurements, %u looks, "
           "%u reports and %llu s of failed ones, %u partial and %u full refreshes\n",
           (unsigned long long)(u->elapsed_ms / MS_PER_S), u->wakes, u->co2_measurements,
           u->air_measurements, u->looks, u->reports,
           (unsigned long long)(u->failed_radio_ms / MS_PER_S), u->partial_refreshes,
           u->full_refreshes);
    const energy_charge_t c = energy_model_charge(u);
    printf("[battery] charge, mAh: asleep %.2f, sensors %.2f, looks %.2f, reports %.2f, redraws "
           "%.2f, card %.2f, wakes %.2f with today's boot, %.2f with a lean one\n",
           c.asleep_mc / MC_PER_MAH, c.sensors_mc / MC_PER_MAH, c.looks_mc / MC_PER_MAH,
           c.reports_mc / MC_PER_MAH, c.redraws_mc / MC_PER_MAH, c.card_mc / MC_PER_MAH,
           ENERGY_WAKE_TODAY_MC * u->wakes / MC_PER_MAH,
           ENERGY_WAKE_LEAN_MC * u->wakes / MC_PER_MAH);
    const double today_ma = energy_model_average_ma(u, ENERGY_WAKE_TODAY_MC);
    const double lean_ma = energy_model_average_ma(u, ENERGY_WAKE_LEAN_MC);
    printf("[battery] at that pace (an ESTIMATE): %.2f mA, a cell of %.0f mAh lasts %.0f days; "
           "%.2f mA, %.0f days with a lean boot\n",
           today_ma, ENERGY_USABLE_MAH, energy_model_days(today_ma), lean_ma,
           energy_model_days(lean_ma));
}
