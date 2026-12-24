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
// (2026-12-22).
#define ENERGY_ASLEEP_MA 0.81

// A single shot of the SCD41 with the chip waiting for it in light sleep, 5.7 s, some 57
// of it the sensor's own (2026-12-22). The recording had a plain BME680 measurement in
// it as well.
#define ENERGY_CO2_MEASUREMENT_MC 93.0

// ESTIMATE, from Bosch's figure for BSEC's ULP mode, under 0.1 mA in all: a measurement
// every 300 s with the heater on for some two seconds. To replace: the battery
// firmware's recording.
#define ENERGY_AIR_MEASUREMENT_MC 30.0

// ESTIMATE: temperature and humidity alone, 50 ms of the sensor and the chip awake. To
// replace: the same recording.
#define ENERGY_LOOK_MC 2.0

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

// The wake itself, before the firmware does anything: read from the third recording's
// boots, 44 to 47 (2026-12-22); and what is hoped of it without the image's validation
// and the PSRAM's test, an ESTIMATE. To replace: 5e's recording of bare wakes.
#define ENERGY_WAKE_TODAY_MC 45.0
#define ENERGY_WAKE_LEAN_MC 8.0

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

// What it cost, by what, but for the wakes.
typedef struct {
    double asleep_mc;
    double sensors_mc;
    double looks_mc;
    double reports_mc;
    double redraws_mc;
    double card_mc;
} energy_charge_t;

energy_charge_t energy_model_charge(const energy_use_t *use);

// The average current over the time used, with `wake_mc` for each wake; 0 for no time.
double energy_model_average_ma(const energy_use_t *use, double wake_mc);

// How long ENERGY_USABLE_MAH lasts at that average.
double energy_model_days(double average_ma);

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_HOST_ENERGY_MODEL_H
