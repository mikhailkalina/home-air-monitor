// SPDX-License-Identifier: Apache-2.0
//
// What the device's day on a battery costs its cell: the charge of each thing that it
// did, and the days that a cell lasts at that rate. For the simulator's summary and the
// scenario tests. The charges are of the battery firmware's own recording on the board
// (docs/hardware/board_log.md, "The battery mode on the board"), which has whole wakes; what
// a part of one costs alone is the power probe's ("The power probe on the board"), or what
// is left of the whole.

#ifndef HAC_PLATFORM_HOST_ENERGY_MODEL_H
#define HAC_PLATFORM_HOST_ENERGY_MODEL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Charges at the cell, in millicoulombs, and currents in milliamperes. MEASURED on this
// board with a PPK2 on 2026-12-24, but where it says otherwise.

// Deep sleep, the switched rail down, CLKOUT off and the SCD41 idle on its supply: 0.417 to
// 0.424 between the battery firmware's wakes. After the cut-off the SCD41 is asleep as well,
// 0.13 less (docs/adr/0054), which is not counted, and nor is the 1.3 more that the board
// draws under about 3.3 V.
#define ENERGY_ASLEEP_MA 0.42

// A wake whatever it is for: a look's, 19.6, less the look. 4.7 of it comes before the
// firmware does anything; the rest is the core and the drivers set up, and the board laid
// down again.
#define ENERGY_WAKE_MC 17.2

// Temperature and humidity alone, 50 ms of the sensor, with the bus and the RTC's time
// before it: the probe's, over a bare wake.
#define ENERGY_LOOK_MC 2.4

// The card's rows written from cold: the probe's, 2026-12-21.
#define ENERGY_CARD_WRITE_MC 11.0

// A single shot of the SCD41, the chip in light sleep meanwhile: the wake that measures CO2,
// 116 in 5.6 s, less the wake and the card.
#define ENERGY_CO2_MEASUREMENT_MC 88.0

// What BSEC's measurement of the BME680, its heater on for some two seconds, adds to such a
// wake: 160 with it.
#define ENERGY_AIR_MEASUREMENT_MC 44.0

// A redraw on top of the wake, EPDiy's start, the rail's rise and the frame's rendering in
// it: 114 to 130 for a partial one of the readings, 253 for a full one.
#define ENERGY_PARTIAL_REFRESH_MC 122.0
#define ENERGY_FULL_REFRESH_MC 253.0

// A report on top of the wake: the radio up, a join, an MQTT session, a state, the radio
// off. The middle of 420 to 530, in 5.6 to 6.8 s, 3.2 of them the wait for an address.
#define ENERGY_REPORT_MC 475.0

// ESTIMATE: a report that finds no network or no broker costs by its length: the radio
// looking for them. To replace: a recording without the access point.
#define ENERGY_RADIO_SEEKING_MA 100.0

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
