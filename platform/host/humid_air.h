// SPDX-License-Identifier: Apache-2.0
//
// The humidity of the same air at another temperature: what a sensor warmer or colder than
// the room sees of it. A second statement of what drivers/bme68x/bme68x_limits.h holds, kept
// apart as the device models keep theirs: the air is not the driver's to describe.

#ifndef HAC_PLATFORM_HOST_HUMID_AIR_H
#define HAC_PLATFORM_HOST_HUMID_AIR_H

#include <math.h>

// PHYSICS: the Magnus formula for the saturation vapour pressure over water,
// e_s(t) = 6.112 hPa * exp(17.62 t / (243.12 + t)), with the coefficients of
// the WMO Guide to Instruments and Methods of Observation (WMO-No. 8). Only
// the ratio at two temperatures is used, so the 6.112 hPa cancels.
#define HUMID_AIR_MAGNUS_B 17.62f
#define HUMID_AIR_MAGNUS_C_C 243.12f

#define HUMID_AIR_MAX_RH 100.0f

static inline float humid_air_saturation_ratio(float t_c)
{
    return expf(HUMID_AIR_MAGNUS_B * t_c / (HUMID_AIR_MAGNUS_C_C + t_c));
}

// The relative humidity, at `to_c`, of air that has `rh` at `from_c`.
static inline float humid_air_rh_at(float rh, float from_c, float to_c)
{
    const float moved = rh * humid_air_saturation_ratio(from_c) / humid_air_saturation_ratio(to_c);
    return (moved < HUMID_AIR_MAX_RH) ? moved : HUMID_AIR_MAX_RH;
}

#endif  // HAC_PLATFORM_HOST_HUMID_AIR_H
