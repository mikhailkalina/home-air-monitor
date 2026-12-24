// SPDX-License-Identifier: Apache-2.0
//
// The real port_display for this board: EPDiy driving the ED047TC1, chosen in
// docs/adr/0007-epaper-backend.md (which records the reversal of its own
// earlier FastEPD decision and why).
//
// EPDiy arrives as an ordinary ESP-IDF managed component, pinned in
// apps/firmware_esp32/components/hac_platform/idf_component.yml. There is no
// vendor-boundary translation unit here, unlike the FastEPD integration this
// replaced: EPDiy has a normal C API and does not inline its implementation
// into whoever includes its header, so this file includes epdiy.h directly and
// still compiles under the project's full -Wall -Wextra -Werror -Wconversion
// -Wshadow.
//
// The core draws straight into EPDiy's own framebuffer -- this adapter
// allocates none. Two properties of EPDiy's 4 bpp buffer make that possible,
// and both were checked against its source rather than assumed
// (docs/adr/0003-gray4-nibble-order.md):
//
//   * the nibble order is this project's own -- odd x in the high nibble, even
//     x in the low (epdiy.c's epd_draw_pixel());
//   * the stride is width / 2, the same 480 bytes at 960 px that
//     framebuffer_required_size() produces.
//
// So get_framebuffer() hands back EPDiy's highlevel front buffer directly:
// no second allocation, no copy per flush, no nibble swap. Updates go through
// epd_hl_update_area() rather than epd_draw_base(), because only the highlevel
// layer keeps the previous-frame state the panel's waveform selection needs --
// adp_display.c's comment at s_hl explains what fails without it.
//
// The panel geometry and refresh limits reported here are the same BOARD_EPD_*
// constants core/app/update_policy.c has always read through the port; phase
// 2c set the partial-refresh budget from observation
// (docs/adr/0008-panel-timing.md).

#ifndef HAC_PLATFORM_ESP32_T5S3_ADP_DISPLAY_H
#define HAC_PLATFORM_ESP32_T5S3_ADP_DISPLAY_H

#include <stdbool.h>
#include <stdint.h>

#include "frame/framebuffer.h"
#include "hal_status.h"
#include "port_display.h"
#include "port_log.h"

#ifdef __cplusplus
extern "C" {
#endif

// CHOICE: the rail's rises are logged at the first and every this many after:
// a day's count in the card's log, not a line a redraw.
#define ADP_DISPLAY_RAIL_LOG_EVERY 100u

typedef struct {
    port_display_t port;
    framebuffer_t fb;
    uint8_t *pixels;        // EPDiy's highlevel front buffer; NOT owned here
    const port_log_t *log;  // borrowed; must outlive this adapter

    // What every update hands EPDiy for its waveform's temperature range:
    // the measured temperature, or BOARD_EPD_ASSUMED_TEMPERATURE_C without
    // one (adp_display_set_temperature()).
    int temperature_c;
    bool temperature_measured;

    bool start_due;  // EPDiy is yet to start (adp_display_init_late())

    // The switched rail between flushes (adp_display_rail_idle_off()).
    bool rail_idle_off;
    bool rail_down;
    bool rail_settling;     // up, the panel's lines still held low until the flush
    int64_t rail_risen_us;  // esp_timer's, at the last rise
    uint32_t rail_rises;
    uint32_t rail_saved_out_sel[11];  // the panel's lines' routing, kept while they are held low
    uint32_t rail_saved_enable[2];    // GPIO_ENABLE_REG and GPIO_ENABLE1_REG for those lines
    void (*rail_hook)(void *ctx, bool rising);
    void *rail_hook_ctx;
} adp_display_t;

// Initializes EPDiy against this board's definition
// (epd_board_lilygo_t5_47_s3) and panel (ED047TC1), then wraps its highlevel
// front buffer as the framebuffer the core draws into. Logs which heap that
// buffer came from and how much PSRAM EPDiy's own buffers then left -- see
// docs/hardware/board_notes.md's memory budget for why both are observed
// rather than assumed. `log` may be NULL.
//
// Returns HAL_ERR_UNSUPPORTED if EPDiy reports a panel geometry other than
// the `width` x `height` asked for here, or a framebuffer too small for it --
// either would mean board_config.h and EPDiy's board definition disagree
// about the hardware, which is a decision rather than something to paper over
// at runtime. EPDiy asserts rather than returning on its own allocation
// failures, so there is no HAL_ERR_NO_MEM path left to report.
hal_status_t adp_display_init(adp_display_t *d, uint16_t width, uint16_t height,
                              const port_log_t *log);

// The same for a wake from deep sleep, most of which draw nothing: the port at once, with
// the panel's size and limits, and EPDiy, its 142 KB of internal RAM and the rail only when
// the first redraw comes, from adp_display_rail_prepare(). Until then get_framebuffer() is
// NULL, and so it stays, the redraw failing, while the internal RAM has no room for EPDiy
// beside a radio that is on. adp_display_rail_idle_off() must follow.
void adp_display_init_late(adp_display_t *d, uint16_t width, uint16_t height,
                           const port_log_t *log);

port_display_t *adp_display_port(adp_display_t *d);

// The room temperature for the panel's waveform selection, as the
// composition measured it -- not through port_display, which knows nothing
// of temperature and does not need to: this is this panel's business, and
// the composition is what holds both the reading and the adapter. `known`
// false (no fresh reading) falls back to BOARD_EPD_ASSUMED_TEMPERATURE_C.
// Rounded to whole degrees, as EPDiy takes them; logged when it switches
// between measured and assumed.
//
// The ED047TC1 waveform EPDiy ships declares a single temperature range, so
// today any value draws the same way (board_config.h); this matters from the
// first waveform with several.
void adp_display_set_temperature(adp_display_t *d, bool known, float temperature_c);

// From now on the switched rail is down between flushes
// (docs/adr/0043-usb-sensed-and-the-rail-down-when-idle.md): after each drive
// the panel's data bus and its CKV, STH and CKH are taken from EPDiy's
// peripherals and driven low -- with them high the rail's domain back-feeds
// through them, 32.5 mA, the power probe's second run -- and PWR_EN is
// cleared; before the next drive PWR_EN is raised, BOARD_SWITCHED_3V3_SETTLE_MS
// waited from the rise -- the boost's outputs charged, some 10 ms -- and the
// lines given back to EPDiy's routing exactly as they were, with no new init.
// The first drop comes after the next flush. The rise can come early, from
// adp_display_rail_prepare(), so that the settling passes while the frame is
// rendered.
//
// Only for a board whose sensors no longer hang on the rail and whose VDD3V3
// rides out the rise (BOARD_SENSORS_ON_VDD3V3): without that, the rise resets
// the chip 11 times in 12 (the probe's second run). `hook`, which may be NULL,
// is called before the rise with true and with false once
// BOARD_SWITCHED_3V3_INRUSH_MS has passed -- the composition holds the log off
// PSRAM through it (log_tee_hold()). Not to be undone: nothing needs the rail
// kept up again.
void adp_display_rail_idle_off(adp_display_t *d, void (*hook)(void *ctx, bool rising),
                               void *hook_ctx);

// A flush is coming: the rail raised now, if it is down, and
// BOARD_SWITCHED_3V3_INRUSH_MS waited -- after which the framebuffer may be
// written -- but not the settling, which the flush waits out only for what is
// left of it. The pump calls this as a redraw is decided, so that the
// settling passes while the frame is rendered, not on the pump's task after
// it (docs/adr/0043, amendment: 140 ms from a decision to the flush against
// 80 without the rail). After adp_display_init_late() the first call starts EPDiy.
// Nothing without adp_display_rail_idle_off().
void adp_display_rail_prepare(adp_display_t *d);

// The rail down, whatever raised it: a redraw that found nothing to send, EPDiy's own
// start. Nothing after a flush, which lowers it itself, and without
// adp_display_rail_idle_off().
void adp_display_rail_release(adp_display_t *d);

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_ESP32_T5S3_ADP_DISPLAY_H
