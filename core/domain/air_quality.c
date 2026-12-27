// SPDX-License-Identifier: Apache-2.0

#include "domain/air_quality.h"

#include <math.h>
#include <stdbool.h>

static bool can_be_judged(const measurement_f32_t *m)
{
    return measurement_has_value(m) && isfinite(m->value);
}

// roundf() rounds half away from zero, as the screen's formatting does
// (view_model.c, format_fixed()).

air_level_t air_quality_iaq_level(const measurement_f32_t *iaq)
{
    if (!can_be_judged(iaq)) {
        return AIR_LEVEL_UNKNOWN;
    }
    const float shown = roundf(iaq->value);
    if (shown <= (float)AIR_QUALITY_IAQ_EXCELLENT_MAX) {
        return AIR_LEVEL_EXCELLENT;
    }
    if (shown <= (float)AIR_QUALITY_IAQ_GOOD_MAX) {
        return AIR_LEVEL_GOOD;
    }
    if (shown <= (float)AIR_QUALITY_IAQ_FAIR_MAX) {
        return AIR_LEVEL_FAIR;
    }
    if (shown <= (float)AIR_QUALITY_IAQ_POOR_MAX) {
        return AIR_LEVEL_POOR;
    }
    return AIR_LEVEL_VERY_POOR;
}

air_level_t air_quality_co2_level(const measurement_f32_t *co2_ppm)
{
    if (!can_be_judged(co2_ppm)) {
        return AIR_LEVEL_UNKNOWN;
    }
    const float shown = roundf(co2_ppm->value);
    if (shown < (float)AIR_QUALITY_CO2_FAIR_FROM_PPM) {
        return AIR_LEVEL_GOOD;
    }
    if (shown < (float)AIR_QUALITY_CO2_POOR_FROM_PPM) {
        return AIR_LEVEL_FAIR;
    }
    if (shown < (float)AIR_QUALITY_CO2_VERY_POOR_FROM_PPM) {
        return AIR_LEVEL_POOR;
    }
    return AIR_LEVEL_VERY_POOR;
}
