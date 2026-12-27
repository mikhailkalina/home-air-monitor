// SPDX-License-Identifier: Apache-2.0
//
// How good the air is by one of its quantities: the band that a number falls in
// (docs/requirements.md 13.1, docs/adr/0021-measurement-accuracy-and-iaq-levels.md). CO2 and
// IAQ have the same five, so that a screen says both with the same words; CO2 has no
// "excellent". The other quantities have none.
//
// Each is judged on the value rounded half away from zero to a whole number -- what the
// screen shows -- so the number and its band never disagree: an IAQ of 50.4 reads "50" and is
// excellent, 50.5 reads "51" and is good.

#ifndef HAC_CORE_DOMAIN_AIR_QUALITY_H
#define HAC_CORE_DOMAIN_AIR_QUALITY_H

#include "domain/measurement.h"

#ifdef __cplusplus
extern "C" {
#endif

// CHOICE, the owner's (2026-10-16): five bands of BSEC's 0-500 index, the
// upper bound of each inclusive. They follow the classification Bosch gives
// for its IAQ -- excellent, good, lightly polluted, moderately polluted, then
// heavily, severely and extremely polluted -- with everything above 200 merged
// into one band. That classification is not in the BSEC 2.6.1.0 archive; what
// the archive does say (bsec_datatypes.h, BSEC_OUTPUT_IAQ) is that background
// calibration scales the index so that 50 is the room's typical good air and
// 200 its typical polluted air, which these bounds agree with.
#define AIR_QUALITY_IAQ_EXCELLENT_MAX 50
#define AIR_QUALITY_IAQ_GOOD_MAX 100
#define AIR_QUALITY_IAQ_FAIR_MAX 150
#define AIR_QUALITY_IAQ_POOR_MAX 200

// CHOICE, of docs/requirements.md 13.1: the lower bound of each band but the first.
#define AIR_QUALITY_CO2_FAIR_FROM_PPM 800
#define AIR_QUALITY_CO2_POOR_FROM_PPM 1200
#define AIR_QUALITY_CO2_VERY_POOR_FROM_PPM 2000

typedef enum {
    AIR_LEVEL_UNKNOWN = 0,  // no number to judge
    AIR_LEVEL_EXCELLENT,    // IAQ alone
    AIR_LEVEL_GOOD,
    AIR_LEVEL_FAIR,
    AIR_LEVEL_POOR,
    AIR_LEVEL_VERY_POOR,
    AIR_LEVEL_COUNT,
} air_level_t;

// The band of a measurement, or AIR_LEVEL_UNKNOWN when it carries no number
// (measurement_has_value()). A negative index, which BSEC does not produce, is excellent.
air_level_t air_quality_iaq_level(const measurement_f32_t *iaq);
air_level_t air_quality_co2_level(const measurement_f32_t *co2_ppm);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_DOMAIN_AIR_QUALITY_H
