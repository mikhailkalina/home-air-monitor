// SPDX-License-Identifier: Apache-2.0
//
// Whether a partial redraw waits for a sensor first (docs/adr/0043, second
// amendment). A flush runs on the event loop's task, so a sensor whose
// deadline falls inside it is served only once the panel is done -- and
// BSEC's call tolerates 187 ms. Serving the sensor first costs the redraw a
// fraction of a second nobody sees, and the frame then carries the fresh
// value.
//
// Pure: times in, the verdict out, no ESP-IDF header, so the host build tests
// it (tests/unit/test_redraw_hold.c) as fw_image.c is tested. What may be held
// at all -- a partial redraw, never a full one or a firmware update's
// progress -- is event_loop.c's.

#ifndef HAC_APPS_FIRMWARE_ESP32_REDRAW_HOLD_H
#define HAC_APPS_FIRMWARE_ESP32_REDRAW_HOLD_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Zeroed: nothing held.
typedef struct {
    bool holding;
    uint64_t since_ms;  // when the redraw being held first became due
} redraw_hold_t;

// A redraw is due at `now_ms` and the next sensor at `sensors_due_ms`, after
// the sensors already due were served. True: serve that sensor first, and ask
// again. That is while its deadline falls no later than `max_ms` after the
// redraw first became due, and for `max_ms` in all: a second sensor due
// inside the same window is waited for too, one past it is not, so a redraw
// is never put off further, whatever the sensors do. A deadline already past
// is waited for as well -- the caller serves it on its next pass. `max_ms` 0:
// never.
bool redraw_hold_step(redraw_hold_t *h, uint64_t now_ms, uint64_t sensors_due_ms, uint32_t max_ms);

// The last moment the redraw being held may still wait for; 0 if none is.
uint64_t redraw_hold_until(const redraw_hold_t *h, uint32_t max_ms);

// The redraw goes out, or is not wanted any more: how long it was held, 0 if
// it was not, and nothing is held from here on.
uint32_t redraw_hold_end(redraw_hold_t *h, uint64_t now_ms);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_REDRAW_HOLD_H
