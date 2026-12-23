// SPDX-License-Identifier: Apache-2.0

#include "epd_test_pattern.h"

#include <stddef.h>
#include <stdint.h>

#include "board_config.h"
#include "frame/framebuffer.h"
#include "hal_status.h"

void epd_test_pattern_run(port_display_t *display, const port_clock_t *clock, const port_log_t *log)
{
    framebuffer_t *fb = display->get_framebuffer(display);
    if (fb == NULL) {
        port_log_write(log, LOG_LEVEL_ERROR, "main", "test_pattern: get_framebuffer returned NULL",
                       NULL, 0u);
        return;
    }

    framebuffer_clear(fb, 0x00u);  // VM_INK_PRIMARY -- black
    const hal_status_t status = display->flush(display, NULL, REFRESH_FULL);
    const log_field_t fields[] = {log_i64("status", (int64_t)status)};
    port_log_write(log, LOG_LEVEL_INFO, "main",
                   "test_pattern: solid black flushed (REFRESH_FULL, whole panel)", fields, 1u);

    // update_policy_init() starts with have_full_refresh = false, so the
    // policy's first frame is due immediately and it cannot space itself
    // from a refresh it never saw. Waiting here is what keeps that first
    // frame outside the interval this diagnostic just consumed. The delay is
    // the declared constant, not a shorter convenience value: the point is
    // to honour the limit, not to approximate it.
    const log_field_t wait_fields[] = {
        log_u64("wait_ms", BOARD_EPD_MIN_FULL_REFRESH_INTERVAL_MS),
    };
    port_log_write(log, LOG_LEVEL_INFO, "main",
                   "test_pattern: waiting out the panel's minimum full-refresh interval before "
                   "the first rendered frame",
                   wait_fields, sizeof(wait_fields) / sizeof(wait_fields[0]));
    clock->delay_ms(clock, BOARD_EPD_MIN_FULL_REFRESH_INTERVAL_MS);
}
