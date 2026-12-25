// SPDX-License-Identifier: Apache-2.0
//
// What the supply asks of the device, and how its pace follows the room on a battery
// (docs/adr/0052-the-battery-policy.md):
//
//   * the mode: USB, a battery, one that is low, one that is not to be drained
//     further;
//   * the extra measurements between two regular ones: after a CO2 that has moved,
//     one a minute until it holds still; and, with the dynamic setting, a look at
//     temperature and humidity every 100 s, and a measurement as soon as either has
//     moved.
//
// It decides and does nothing: core/app/duty_cycle.h carries it out. Pure: no clock,
// no I/O, every time from the caller.

#ifndef HAC_CORE_APP_POWER_POLICY_H
#define HAC_CORE_APP_POWER_POLICY_H

#include <stdbool.h>
#include <stdint.h>

#include "domain/measurement.h"

#ifdef __cplusplus
extern "C" {
#endif

// --- the cell's limits -------------------------------------------------------------

// CHOICE, the owner's of 2026-12-25 (docs/phase-5-plan.md, P7): from here down the device
// sleeps until USB comes. Nothing else on the board protects the owner's bare 18650 cells.
// Their own limit is lower, but under about 3.3 V the board draws six times as much asleep
// (docs/adr/0054-the-cut-off.md): what is left between the two lasts some nine days.
#define POWER_POLICY_CRITICAL_MV 3500u

// CHOICE: for how long it must have read so. A report's current sags a cell for
// seconds, and an old one for longer. The gauge's median of five comes before it: at a
// wake in five minutes an empty cell is left alone some 25 minutes after, 1 mAh later.
#define POWER_POLICY_CRITICAL_HOLD_MS 600000u

// ESTIMATE: where the gauge's table has some 5 % left, about a day before the cut-off. To
// replace: the cell run down with the finished firmware (docs/phase-5-plan.md, 5g).
#define POWER_POLICY_LOW_MV 3600u

// CHOICE: how far above that it must read to be a battery like any other again: a cell
// recovers by some tens of millivolts at rest.
#define POWER_POLICY_LOW_HYSTERESIS_MV 100u

// --- the pace ----------------------------------------------------------------------

// CHOICE, the owner's of 2026-12-24: CO2 that moves by more from one measurement to the
// next is on its way somewhere. Twice the display's delta: beside a person a single shot
// differs from the one before by more than 50 every other time, with nothing going on
// (docs/hardware/board_log.md, "The battery mode on the board").
#define POWER_POLICY_CO2_MOVED_PPM 100.0f

// CHOICE, the owner's of 2026-12-22: the SCD41 alone every minute then, until this many
// readings in a row have held still.
#define POWER_POLICY_PACE_MS 60000u
#define POWER_POLICY_STILL_READINGS 2u

// CHOICE, the owner's of 2026-12-22, from a simulation over the recorded days: two looks
// between measurements five minutes apart, and what they compare. The thresholds are the
// movement of a room that somebody has come into.
#define POWER_POLICY_LOOK_MS 100000u
#define POWER_POLICY_LOOK_TEMPERATURE_C 0.1f
#define POWER_POLICY_LOOK_HUMIDITY_RH 0.5f

#define POWER_POLICY_NO_DEADLINE UINT64_MAX

typedef enum {
    POWER_MODE_USB = 0,   // or a supply that is not known: measure all the time
    POWER_MODE_BATTERY,   // sleep between two measurements
    POWER_MODE_LOW,       // no looks, and a report an hour
    POWER_MODE_CRITICAL,  // sleep, and only USB ends it
} power_mode_t;

typedef enum {
    POWER_EXTRA_NONE = 0,
    POWER_EXTRA_MEASUREMENT,
    POWER_EXTRA_LOOK,
} power_extra_t;

// What it goes on with after a deep sleep.
typedef struct {
    power_mode_t mode;
    bool cell_empty;  // it reads below the critical limit, since:
    uint64_t cell_empty_since_ms;

    air_sample_t measured;  // the CO2 source's last reading
    uint64_t last_ms;       // when it, or the last look, was taken
    bool have_measured;
    bool pacing;     // CO2 is on its way
    uint32_t still;  // readings in a row since that have held still
} power_policy_kept_t;

typedef struct {
    bool dynamic;
    power_policy_kept_t kept;
} power_policy_t;

// `dynamic`: the setting of core/config/settings.h.
void power_policy_init(power_policy_t *p, bool dynamic);

// The supply as it is now, and the mode that follows. A battery whose voltage is not
// known (`battery_mv` not VAL_OK) stays in the mode that it was in; critical is left
// for USB alone.
power_mode_t power_policy_supply(power_policy_t *p, power_source_t source,
                                 const measurement_f32_t *battery_mv, uint64_t now_ms);

// The CO2 source has measured.
void power_policy_measured(power_policy_t *p, const air_sample_t *sample, uint64_t now_ms);

// A look saw `seen`. True: temperature or humidity has moved since the same sensor's
// last measurement, so measure now.
bool power_policy_looked(power_policy_t *p, const air_sample_t *seen, uint64_t now_ms);

// What comes before the regular measurement at `regular_ms`, and when -- a time already
// past means now. None, and POWER_POLICY_NO_DEADLINE, when the regular one is due as
// soon or less than half a period after.
power_extra_t power_policy_extra(const power_policy_t *p, uint64_t regular_ms, uint64_t *at_ms);

// "usb", "battery", "low", "critical"; never NULL.
const char *power_mode_name(power_mode_t mode);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_APP_POWER_POLICY_H
