// SPDX-License-Identifier: Apache-2.0
//
// The sensors' pace on each supply (docs/adr/0052-the-battery-policy.md): carries
// core/app/power_policy.h out on the sensor manager, and says when a sleeping device
// is to wake.
//
//   * On USB every source is measured at the interval the composition gave it.
//   * On a battery none is measured more often than every DUTY_CYCLE_BATTERY_MS; the
//     CO2 source's extra measurements and looks come in between.
//   * A wake is a whole boot, so what is due a few seconds apart is
//     done in one, and the CO2 source's times are moved, a little at a time, until
//     they fall on the slowest source's, which has its own.
//
// Which source is the CO2 one is the sensor manager's to say: the one CO2 is taken
// from. Pure: no clock, no I/O but through the sensor manager.

#ifndef HAC_CORE_APP_DUTY_CYCLE_H
#define HAC_CORE_APP_DUTY_CYCLE_H

#include <stdbool.h>
#include <stdint.h>

#include "app/power_policy.h"
#include "domain/measurement.h"
#include "sensing/sensor_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

// CHOICE, the owner's of 2026-12-28 (docs/adr/0059-one-pace-on-a-battery.md): from one
// measurement to the next on a battery. It is what the makers of both sensors design for:
// BSEC asks for it itself (its ULP mode), and the SCD41's self-calibration counts single
// shots so far apart.
#define DUTY_CYCLE_BATTERY_MS 300000u

// CHOICE: what is due this soon after a wake is waited for instead of slept to: two
// measurements' lengths, and what the grids of two sources wander apart in a day.
#define DUTY_CYCLE_GATHER_MS 10000u

// CHOICE: the most the CO2 source's next measurement is moved by at a time, as a share
// of its interval: a tenth keeps every interval near the one set.
#define DUTY_CYCLE_ALIGN_SHARE 10u

// CHOICE: a CO2 reading this old is still the wake's own, to be reported without another.
// By then a wake has gathered its measurements, DUTY_CYCLE_GATHER_MS, and redrawn the whole
// panel, some 2 s.
#define DUTY_CYCLE_CO2_FRESH_MS 15000u

// CHOICE, the owner's of 2026-12-28: a report waits this long for a CO2 measurement and no
// longer, which is from one to the next.
#define DUTY_CYCLE_CO2_WAIT_MS DUTY_CYCLE_BATTERY_MS

#define DUTY_CYCLE_NO_DEADLINE UINT64_MAX

// What duty_cycle_extras() did, for the log.
typedef struct {
    power_extra_t extra;  // POWER_EXTRA_NONE: nothing
    bool moved;           // a look that found the room changed: a measurement follows
    air_sample_t seen;    // what the look saw
    hal_status_t status;  // the look's
} duty_cycle_note_t;

typedef struct {
    sensor_manager_t *sensors;
    power_policy_t policy;
    uint8_t co2_id;                                    // 0: no source measures CO2
    uint32_t composed_ms[SENSOR_MANAGER_MAX_SOURCES];  // the composition's intervals
    uint32_t reads_seen;                               // of the CO2 source
} duty_cycle_t;

typedef struct {
    power_policy_kept_t policy;
    uint32_t reads_seen;
} duty_cycle_kept_t;

// `sensors` set up, every source and priority added, and not yet taken up after a
// sleep: its intervals are the composition's now.
void duty_cycle_init(duty_cycle_t *d, sensor_manager_t *sensors);

// Before the poll: the supply as it is now, and each source's interval by the mode that
// follows, which it returns.
power_mode_t duty_cycle_supply(duty_cycle_t *d, power_source_t source,
                               const measurement_f32_t *battery_mv, uint64_t now_ms);

// Then, still before the poll: a look taken, if one is due, and an extra measurement
// asked for, which the poll starts.
void duty_cycle_extras(duty_cycle_t *d, uint64_t now_ms, duty_cycle_note_t *note);

// After the poll: what the CO2 source has measured is taken in. Returns when the next
// extra is due, DUTY_CYCLE_NO_DEADLINE for none.
uint64_t duty_cycle_next_ms(duty_cycle_t *d, uint64_t now_ms);

// After duty_cycle_next_ms(): until when a report is to wait for a CO2 measurement, so that it
// carries what the room has now (docs/adr/0052-the-battery-policy.md). 0 for no longer: one
// has just been taken, or none is to come within DUTY_CYCLE_CO2_WAIT_MS, its source failing
// or not there at all.
uint64_t duty_cycle_co2_awaited_ms(const duty_cycle_t *d, uint64_t now_ms);

// When a sleeping device is to wake for its sensors: when the first is due, or as much
// later as the others need to be due with it. DUTY_CYCLE_NO_DEADLINE when none is, and
// when the cell is not to be drained any further.
uint64_t duty_cycle_wake_ms(const duty_cycle_t *d, uint64_t now_ms);

void duty_cycle_keep(const duty_cycle_t *d, duty_cycle_kept_t *out);
void duty_cycle_resume(duty_cycle_t *d, const duty_cycle_kept_t *kept);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_APP_DUTY_CYCLE_H
