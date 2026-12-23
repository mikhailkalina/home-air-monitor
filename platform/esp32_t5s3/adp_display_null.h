// SPDX-License-Identifier: Apache-2.0
//
// A port_display that drives no hardware, for a board without a panel
// (CONFIG_HAC_DISPLAY_NULL). It reports the real panel's geometry and refresh
// limits (board_config.h) and allocates the real 253 KB GRAY4 framebuffer in
// PSRAM, so that core/app/update_policy.c makes the decisions it makes with
// the panel. flush() does not touch the panel: it logs the resolved rectangle
// and the refresh mode through port_log.

#ifndef HAC_PLATFORM_ESP32_T5S3_ADP_DISPLAY_NULL_H
#define HAC_PLATFORM_ESP32_T5S3_ADP_DISPLAY_NULL_H

#include <stdint.h>

#include "frame/framebuffer.h"
#include "hal_status.h"
#include "port_display.h"
#include "port_log.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    port_display_t port;
    framebuffer_t fb;
    uint8_t *pixels;        // heap_caps_malloc'd from PSRAM; owned by this adapter
    const port_log_t *log;  // borrowed; must outlive this adapter
} adp_display_null_t;

// Allocates the framebuffer from PSRAM (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT).
// `log` may be NULL, in which case flush() is silent -- see
// port_log_write()'s NULL-safety.
//
// Returns HAL_ERR_NO_MEM if PSRAM cannot supply the buffer.
hal_status_t adp_display_null_init(adp_display_null_t *d, uint16_t width, uint16_t height,
                                   const port_log_t *log);

port_display_t *adp_display_null_port(adp_display_null_t *d);

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_ESP32_T5S3_ADP_DISPLAY_NULL_H
