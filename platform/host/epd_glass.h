// SPDX-License-Identifier: Apache-2.0
//
// The emulated panel's glass, and what its driver believes is on it: two things,
// because a deep sleep keeps the one and loses the other
// (docs/adr/0051-what-survives-a-deep-sleep.md). A partial refresh drives what
// differs from the belief, as EPDiy does, so a driver that wakes up with a wrong one
// leaves the old picture's ink here as it would on the panel.
//
// Shared by the window and the headless adapter, so that both show the same; how
// long a flush takes is epd_model.h's.

#ifndef HAC_PLATFORM_HOST_EPD_GLASS_H
#define HAC_PLATFORM_HOST_EPD_GLASS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "epd_model.h"
#include "frame/framebuffer.h"

#ifdef __cplusplus
extern "C" {
#endif

// Each plane holds one byte per pixel, row-major. `shown` and `believed` are GRAY4
// levels.
typedef struct {
    uint16_t width;
    uint16_t height;
    uint8_t *shown;
    uint8_t *believed;
    // The partial refreshes since a pixel was last driven, counting only those whose
    // rectangle covered it, saturating. A dark pixel left undriven long enough shows
    // lighter than freshly driven ones: the outline ghosting phase 2c observed
    // (epd_emulation.h).
    uint8_t *undriven;
} epd_glass_t;

// White, as a panel that has never been refreshed is, and known to be. False when
// there is no memory; epd_glass_deinit() is then harmless.
bool epd_glass_init(epd_glass_t *g, uint16_t width, uint16_t height);
void epd_glass_deinit(epd_glass_t *g);

// What the flush `f` of `fb` does to the glass:
//
//   full     every pixel redriven to the framebuffer's value;
//   clear    every pixel driven to white, the framebuffer ignored, as
//            platform/esp32_t5s3/adp_display.c does;
//   partial  of the rectangle, only the pixels that differ from the belief; the
//            others age by one.
void epd_glass_transfer(epd_glass_t *g, const framebuffer_t *fb, const epd_flush_t *f);

// port_display_t's assume_shown().
void epd_glass_assume_shown(epd_glass_t *g, const framebuffer_t *fb);

// The driver starts again, in a chip that has just booted: it takes the glass for
// white, whatever is on it.
void epd_glass_driver_restarts(epd_glass_t *g);

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_HOST_EPD_GLASS_H
