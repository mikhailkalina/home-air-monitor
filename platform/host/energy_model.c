// SPDX-License-Identifier: Apache-2.0

#include "energy_model.h"

#define MS_PER_S 1000.0
#define HOURS_PER_DAY 24.0

energy_charge_t energy_model_charge(const energy_use_t *use)
{
    const energy_charge_t charge = {
        .asleep_mc = ENERGY_ASLEEP_MA * (double)use->elapsed_ms / MS_PER_S,
        .sensors_mc = ENERGY_CO2_MEASUREMENT_MC * use->co2_measurements +
                      ENERGY_AIR_MEASUREMENT_MC * use->air_measurements,
        .looks_mc = ENERGY_LOOK_MC * use->looks,
        .reports_mc = ENERGY_REPORT_MC * use->reports +
                      ENERGY_RADIO_SEEKING_MA * (double)use->failed_radio_ms / MS_PER_S,
        .redraws_mc = ENERGY_PARTIAL_REFRESH_MC * use->partial_refreshes +
                      ENERGY_FULL_REFRESH_MC * use->full_refreshes,
        .card_mc = ENERGY_CARD_WRITE_MC * use->card_writes,
        .wakes_mc = ENERGY_WAKE_MC * use->wakes,
    };
    return charge;
}

double energy_model_average_ma(const energy_use_t *use)
{
    if (use->elapsed_ms == 0u) {
        return 0.0;
    }
    const energy_charge_t c = energy_model_charge(use);
    const double all_mc = c.asleep_mc + c.sensors_mc + c.looks_mc + c.reports_mc + c.redraws_mc +
                          c.card_mc + c.wakes_mc;
    return all_mc / ((double)use->elapsed_ms / MS_PER_S);
}

double energy_model_days(double average_ma)
{
    return (average_ma > 0.0) ? ENERGY_USABLE_MAH / average_ma / HOURS_PER_DAY : 0.0;
}
