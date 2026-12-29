// SPDX-License-Identifier: Apache-2.0
//
// The last frame before the cell is left alone (core/app/power_policy.h, critical): the
// device shows it for as long as nobody plugs USB in, weeks perhaps, without power. So
// it has no reading, which would pass for a present one, and says since when there are
// none (docs/adr/0054-the-cut-off.md).
#ifndef HAC_CORE_UI_SCREEN_BATTERY_EMPTY_H
#define HAC_CORE_UI_SCREEN_BATTERY_EMPTY_H

#include <stdint.h>

#include "domain/civil_time.h"
#include "frame/framebuffer.h"
#include "ui/language.h"

#ifdef __cplusplus
extern "C" {
#endif

// `since_wall_ms`: UTC, the moment it is drawn, shown with its date in `zone`; 0 while
// the time is not known, and the line is left out.
void screen_battery_empty_render(framebuffer_t *fb, uint64_t since_wall_ms, const time_zone_t *zone,
                                 const language_t *language);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_SCREEN_BATTERY_EMPTY_H
