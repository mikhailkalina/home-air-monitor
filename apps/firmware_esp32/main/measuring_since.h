// SPDX-License-Identifier: Apache-2.0
//
// How long the SCD41 has been at its periodic measurement when a reset of the chip finds it
// so. The sensor keeps its supply and goes on (docs/adr/0015-scd4x-driver.md); what it still
// owes of its warm-up counts from the start of the measurement, which only the firmware that
// started it saw. So the moment goes into RTC memory, by the RTC timer: both go on through
// every reset and deep sleep, and end with the supply, as the sensor's measuring does.

#ifndef HAC_FIRMWARE_MEASURING_SINCE_H
#define HAC_FIRMWARE_MEASURING_SINCE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The measurement begins, `powered_ms` after the chip had its supply (adp_clock_powered_ms()).
void measuring_since_note(uint64_t powered_ms);

// How long ago that was at `powered_ms`, a boot's now. When no firmware noted it since the
// power came: 0, and it counts from this moment on. A measurement that this boot finds going on
// began no later, and one that is yet to begin is noted then.
uint64_t measuring_since_ms(uint64_t powered_ms);

#ifdef __cplusplus
}
#endif

#endif  // HAC_FIRMWARE_MEASURING_SINCE_H
