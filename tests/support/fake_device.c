// SPDX-License-Identifier: Apache-2.0

#include "fake_device.h"

#include <string.h>

#include "domain/measurement.h"
#include "hac_test.h"
#include "hal_status.h"

#define WHITE_BYTE 0xFFu

// How long a tap holds the finger down.
#define TAP_MS 80u

// --- the panel -------------------------------------------------------------------

framebuffer_t fake_panel_view(uint8_t *pixels)
{
    framebuffer_t fb;
    framebuffer_init(&fb, pixels, FAKE_PANEL_BYTES, FAKE_PANEL_W, FAKE_PANEL_H, PIXFMT_GRAY4);
    return fb;
}

static void copy_area(uint8_t *to, const uint8_t *from, const rect_t *area)
{
    for (size_t y = area->y; y < (size_t)area->y + area->h; ++y) {
        const size_t at = y * (FAKE_PANEL_W / 2u) + area->x / 2u;
        memcpy(to + at, from + at, area->w / 2u);
    }
}

// What the drive changes: the bytes of the frame that differ from the driver's model
// of the glass. Where the model is wrong, old ink stays.
static void drive_what_differs(fake_panel_t *p, const rect_t *area)
{
    for (size_t y = area->y; y < (size_t)area->y + area->h; ++y) {
        const size_t row = y * (FAKE_PANEL_W / 2u);
        for (size_t i = row + area->x / 2u; i < row + (area->x + area->w) / 2u; ++i) {
            if (p->frame[i] != p->model[i]) {
                p->glass[i] = p->frame[i];
            }
        }
    }
}

static framebuffer_t *get_framebuffer(port_display_t *self)
{
    fake_panel_t *p = self->impl;
    p->frames++;
    return p->no_framebuffer ? NULL : &p->fb;
}

static hal_status_t flush(port_display_t *self, const rect_t *area, refresh_mode_t mode)
{
    fake_panel_t *p = self->impl;
    HAC_CHECK(p->powered);
    if (p->flushes < FAKE_PANEL_FLUSHES_KEPT) {
        p->flush_ms[p->flushes] = p->clock->now_ms;
    }
    p->flushes++;
    if (p->in_flush != NULL) {
        void (*const once)(void) = p->in_flush;
        p->in_flush = NULL;
        once();
    }

    rect_t driven = {0u, 0u, FAKE_PANEL_W, FAKE_PANEL_H};
    if (mode == REFRESH_FULL) {
        p->fulls++;
        memset(p->model, WHITE_BYTE, FAKE_PANEL_BYTES);
        memset(p->glass, WHITE_BYTE, FAKE_PANEL_BYTES);
        fake_clock_advance(p->clock, FAKE_PANEL_FULL_MS);
    } else {
        p->partials++;
        p->last_partial = *area;
        const framebuffer_t model = fake_panel_view(p->model);
        rect_t differs;
        if (!framebuffer_diff_dirty_rect(&p->fb, &model, &differs)) {
            return HAL_OK;
        }
        driven = *area;
        fake_clock_advance(p->clock, FAKE_PANEL_PARTIAL_MS);
    }
    p->idle_since_ms = p->clock->now_ms;

    const bool fails = p->failures_left > 0u;
    if (fails) {
        p->failures_left -= (p->failures_left == FAKE_PANEL_FAILS_FOR_EVER) ? 0u : 1u;
    } else {
        drive_what_differs(p, &driven);
    }
    copy_area(p->model, p->frame, &driven);
    return fails ? HAL_ERR_IO : HAL_OK;
}

static void assume_shown(port_display_t *self)
{
    fake_panel_t *p = self->impl;
    p->assumed++;
    memcpy(p->model, p->frame, FAKE_PANEL_BYTES);
}

void fake_panel_restart(fake_panel_t *p)
{
    memset(p->frame, 0, FAKE_PANEL_BYTES);
    memset(p->model, WHITE_BYTE, FAKE_PANEL_BYTES);
}

void fake_panel_init(fake_panel_t *p, fake_clock_t *clock)
{
    memset(p, 0, sizeof(*p));
    p->clock = clock;
    p->fb = fake_panel_view(p->frame);
    p->port.width = FAKE_PANEL_W;
    p->port.height = FAKE_PANEL_H;
    p->port.format = PIXFMT_GRAY4;
    p->port.min_full_refresh_interval_ms = FAKE_PANEL_MIN_FULL_INTERVAL_MS;
    p->port.max_partial_refreshes_before_full = FAKE_PANEL_MAX_PARTIALS;
    p->port.get_framebuffer = get_framebuffer;
    p->port.flush = flush;
    p->port.assume_shown = assume_shown;
    p->port.impl = p;
}

void fake_panel_supply(void *ctx, bool begins)
{
    fake_panel_t *p = ctx;
    HAC_CHECK(p->powered != begins);
    p->powered = begins;
}

bool fake_panel_shows_the_last_frame(const fake_panel_t *p)
{
    return memcmp(p->glass, p->frame, FAKE_PANEL_BYTES) == 0;
}

// --- the room --------------------------------------------------------------------

static hal_status_t room_init(sensor_source_t *self)
{
    fake_room_t *r = self->impl;
    r->inits++;
    r->measuring = false;
    r->asleep = false;
    return r->failing ? HAL_ERR_NOT_FOUND : HAL_OK;
}

static hal_status_t room_start(sensor_source_t *self)
{
    fake_room_t *r = self->impl;
    r->measuring = !r->failing && !r->asleep;
    return r->measuring ? HAL_OK : HAL_ERR_NOT_FOUND;
}

static uint32_t room_ready_in_ms(const sensor_source_t *self)
{
    const fake_room_t *r = self->impl;
    return r->ready_in_ms;
}

static hal_status_t room_read(sensor_source_t *self, sensor_sample_t *out)
{
    fake_room_t *r = self->impl;
    if (r->failing) {
        return HAL_ERR_NOT_FOUND;
    }
    if (!r->measuring) {
        return HAL_ERR_NOT_READY;
    }
    r->measuring = false;
    fake_clock_advance(r->clock, r->read_takes_ms);
    const uint64_t now = r->clock->now_ms;
    out->co2_ppm = measurement_ok(r->co2_ppm, now, self->id);
    out->temperature_c = measurement_ok(r->temperature_c, now, self->id);
    out->humidity_rh = measurement_ok(r->humidity_rh, now, self->id);
    out->pressure_hpa = measurement_ok(r->pressure_hpa, now, self->id);
    r->reads++;
    r->last_read_ms = now;
    return HAL_OK;
}

static hal_status_t room_suspend(sensor_source_t *self, void *state, size_t *size)
{
    fake_room_t *r = self->impl;
    if (r->periodic) {
        r->measuring = false;
        *size = 0u;
        return HAL_OK;
    }
    if (r->measuring) {
        return HAL_ERR_BUSY;
    }
    return sensor_state_write(state, size, &r->reads, sizeof(r->reads));
}

static hal_status_t room_resume(sensor_source_t *self, const void *state, size_t size)
{
    fake_room_t *r = self->impl;
    return sensor_state_read(state, size, &r->reads, sizeof(r->reads));
}

static hal_status_t room_power_down(sensor_source_t *self)
{
    fake_room_t *r = self->impl;
    r->asleep = true;
    return HAL_OK;
}

void fake_room_init(fake_room_t *r, fake_clock_t *clock)
{
    memset(r, 0, sizeof(*r));
    r->clock = clock;
    r->port.name = "room";
    r->port.id = 1u;
    r->port.caps = (sensor_caps_t)(SENS_CAP_CO2 | SENS_CAP_TEMPERATURE | SENS_CAP_HUMIDITY |
                                   SENS_CAP_PRESSURE);
    r->port.init = room_init;
    r->port.start = room_start;
    r->port.ready_in_ms = room_ready_in_ms;
    r->port.read = room_read;
    r->port.suspend = room_suspend;
    r->port.resume = room_resume;
    r->port.power_down = room_power_down;
    r->port.impl = r;
    r->co2_ppm = 620.0f;
    r->temperature_c = 22.0f;
    r->humidity_rh = 45.6f;
    r->pressure_hpa = 1013.2f;
}

// --- the finger ------------------------------------------------------------------

static bool finger_poll(port_input_t *self, input_event_t *out)
{
    fake_finger_t *f = self->impl;
    if (f->taken == f->count) {
        return false;
    }
    *out = f->events[f->taken++];
    return true;
}

void fake_finger_init(fake_finger_t *f)
{
    memset(f, 0, sizeof(*f));
    f->port.poll = finger_poll;
    f->port.impl = f;
}

void fake_finger_tap(fake_finger_t *f, finger_at_t at, uint64_t now_ms)
{
    const input_event_t up = {
        .kind = INPUT_TOUCH_UP, .x = at.x, .y = at.y, .id = 0u, .ts_ms = now_ms};
    input_event_t down = up;
    down.kind = INPUT_TOUCH_DOWN;
    down.ts_ms -= TAP_MS;
    f->events[0] = down;
    f->events[1] = up;
    f->count = 2u;
    f->taken = 0u;
}
