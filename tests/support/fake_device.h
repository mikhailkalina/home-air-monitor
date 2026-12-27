// SPDX-License-Identifier: Apache-2.0
//
// The device around the core, made of memory: a panel, a room measured by one
// sensor, and a finger. For the tests of the core's loop (unit/test_app_core.c)
// and of the board's around it (unit/test_event_loop.c), which run the real
// sensor manager, update policy and screens over them on a fake clock.

#ifndef HAC_TESTS_FAKE_DEVICE_H
#define HAC_TESTS_FAKE_DEVICE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fake_clock.h"
#include "fingers.h"
#include "frame/framebuffer.h"
#include "port_display.h"
#include "port_input.h"
#include "port_sensor.h"

#define FAKE_PANEL_W 960u
#define FAKE_PANEL_H 540u
#define FAKE_PANEL_BYTES (FAKE_PANEL_W / 2u * FAKE_PANEL_H)

// The board's limits (board_config.h), and about how long a flush holds its
// caller there (docs/adr/0035-the-vendors-full-refresh.md).
#define FAKE_PANEL_MIN_FULL_INTERVAL_MS 60000u
#define FAKE_PANEL_MAX_PARTIALS 10u
#define FAKE_PANEL_FULL_MS 1800u
#define FAKE_PANEL_PARTIAL_MS 300u

#define FAKE_PANEL_FLUSHES_KEPT 32u
#define FAKE_PANEL_FAILS_FOR_EVER UINT32_MAX

// A panel behind a driver like EPDiy's (its highlevel.c): it drives what
// differs between the new frame and its own model of the glass, calls it a
// success when nothing does, and takes the new frame into the model even when
// the drive failed. A full refresh clears the glass, and the model with it.
typedef struct {
    port_display_t port;
    fake_clock_t *clock;
    framebuffer_t fb;
    uint8_t frame[FAKE_PANEL_BYTES];  // the core draws here
    uint8_t model[FAKE_PANEL_BYTES];
    uint8_t glass[FAKE_PANEL_BYTES];

    bool powered;            // a flush without it is a failed check
    uint32_t failures_left;  // how many of the next flushes fail
    bool no_framebuffer;     // get_framebuffer() returns NULL
    void (*in_flush)(void);  // run once, inside the next flush; may be NULL

    uint32_t frames;  // redraws begun: the core asked for the framebuffer
    uint32_t fulls;   // flushes by mode, failed ones too
    uint32_t partials;
    uint32_t flushes;
    uint64_t flush_ms[FAKE_PANEL_FLUSHES_KEPT];  // when each of the first ones began
    uint64_t idle_since_ms;
    rect_t last_partial;
    uint32_t assumed;  // assume_shown() calls
} fake_panel_t;

void fake_panel_init(fake_panel_t *p, fake_clock_t *clock);

// The chip has just booted, from a deep sleep: its memory is as at any boot, and the
// driver takes the glass for white. The glass itself is as it was.
void fake_panel_restart(fake_panel_t *p);

// app_hooks_t's around_redraw, `ctx` the panel: its supply up, then down again,
// whatever came of the redraw between.
void fake_panel_supply(void *ctx, bool begins);

bool fake_panel_shows_the_last_frame(const fake_panel_t *p);

// A panel's worth of pixels as a framebuffer.
framebuffer_t fake_panel_view(uint8_t *pixels);

// The room, and one sensor: it answers at once unless told otherwise.
typedef struct {
    sensor_source_t port;
    fake_clock_t *clock;
    float co2_ppm;
    float temperature_c;
    float humidity_rh;
    float pressure_hpa;
    bool failing;
    uint32_t ready_in_ms;    // how long a measurement takes
    uint32_t read_takes_ms;  // the clock moves on while it is read
    bool measuring;
    bool periodic;  // suspend() ends its measuring, and leaves nothing to go on with
    bool asleep;    // since power_down(): only init() brings it back
    uint32_t inits;
    uint32_t reads;  // goes on through a deep sleep: it is what the source keeps
    uint64_t last_read_ms;
} fake_room_t;

void fake_room_init(fake_room_t *r, fake_clock_t *clock);

typedef struct {
    port_input_t port;
    input_event_t events[4];
    size_t count;
    size_t taken;
} fake_finger_t;

void fake_finger_init(fake_finger_t *f);

// Down and up again at one place (fingers.h), lifted at `now_ms`; in the port until it is
// polled.
void fake_finger_tap(fake_finger_t *f, finger_at_t at, uint64_t now_ms);

#endif  // HAC_TESTS_FAKE_DEVICE_H
