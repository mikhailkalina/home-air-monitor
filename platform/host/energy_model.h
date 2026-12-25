// SPDX-License-Identifier: Apache-2.0
//
// What the device's day on a battery costs its cell: the charge of each thing that it
// did, by the recordings of docs/hardware/board_log.md, "The power probe on the board",
// and the days that a cell lasts at that rate. For the simulator's summary and the
// scenario tests; what the finished firmware draws, only a recording of it tells
// (docs/phase-5-plan.md, 5e).

#ifndef HAC_PLATFORM_HOST_ENERGY_MODEL_H
#define HAC_PLATFORM_HOST_ENERGY_MODEL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Charges at the cell, in millicoulombs, and currents in milliamperes. MEASURED on this
// board with a PPK2, but where it says ESTIMATE.

// Deep sleep, the switched rail down, CLKOUT off and the SCD41 idle on its supply
// (2026-12-24, between the looks; 0.39 before the first). The recording of 2026-12-22 had
// 0.81, 0.33 of it likely the RTC's INT held low, which this firmware lets go. After the
// cut-off the SCD41 is asleep as well, 0.13 less (docs/adr/0054), which is not counted.
#define ENERGY_ASLEEP_MA 0.42

// A single shot of the SCD41 with the chip waiting for it in light sleep, 5.7 s, some 57
// of it the sensor's own (2026-12-22). The recording had a plain BME680 measurement in
// it as well.
#define ENERGY_CO2_MEASUREMENT_MC 93.0

// ESTIMATE, from Bosch's figure for BSEC's ULP mode, under 0.1 mA in all: a measurement
// every 300 s with the heater on for some two seconds. To replace: the battery
// firmware's recording.
#define ENERGY_AIR_MEASUREMENT_MC 30.0

// Temperature and humidity alone, 50 ms of the sensor, with the bus and the RTC's time
// before it, over a bare wake (2026-12-24: 7.06 with it).
#define ENERGY_LOOK_MC 2.4

// A report from cold: the radio up, a join, an MQTT session, a state, the radio off, some
// 7 s (2026-12-21).
#define ENERGY_REPORT_MC 325.0

// ESTIMATE: a report that finds no network or no broker costs by its length: the radio
// looking for them. To replace: a recording without the access point.
#define ENERGY_RADIO_SEEKING_MA 100.0

// A refresh and the rail's rise before it (2026-12-21): the upper figure for a full one.
#define ENERGY_PARTIAL_REFRESH_MC 17.0
#define ENERGY_FULL_REFRESH_MC 75.0

// The card's rows written from cold (2026-12-21).
#define ENERGY_CARD_WRITE_MC 11.0

// The wake itself, 0.11 s before the firmware does anything (2026-12-24: 4.68, all
// within 3 %). What the firmware does in each, whatever it wakes for, is not in it: setting up
// the core and the drivers. That is the battery firmware's recording to say.
#define ENERGY_WAKE_MC 4.7

// ESTIMATE: 85 % of the owner's 2,500 mAh cell, less two months' self-discharge. To
// replace: the cell run down with the finished firmware (docs/phase-5-plan.md, 5g).
#define ENERGY_USABLE_MAH 2060.0

// What the device did on its battery.
typedef struct {
    uint64_t elapsed_ms;
    uint32_t wakes;
    uint32_t co2_measurements;
    uint32_t air_measurements;  // the BME680's
    uint32_t looks;
    uint32_t reports;          // those that got through
    uint64_t failed_radio_ms;  // how long the others took, together
    uint32_t partial_refreshes;
    uint32_t full_refreshes;
    uint32_t card_writes;  // wakes that measured
} energy_use_t;

// What it cost, by what.
typedef struct {
    double asleep_mc;
    double sensors_mc;
    double looks_mc;
    double reports_mc;
    double redraws_mc;
    double card_mc;
    double wakes_mc;
} energy_charge_t;

energy_charge_t energy_model_charge(const energy_use_t *use);

// The average current over the time used; 0 for no time.
double energy_model_average_ma(const energy_use_t *use);

// How long ENERGY_USABLE_MAH lasts at that average.
double energy_model_days(double average_ma);

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_HOST_ENERGY_MODEL_H
