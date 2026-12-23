// SPDX-License-Identifier: Apache-2.0
//
// The firmware's event loop, apps/firmware_esp32/main/event_loop.c, compiled
// from where the firmware compiles it (tests/CMakeLists.txt) and run on a fake
// FreeRTOS in virtual time (tests/support/fake_rtos/fake_rtos.h). The sensor
// manager, the update policy and the screens are the real ones; the panel, the
// sensor and the finger are made here.
//
// Most of it is about how a redraw ends (docs/adr/0044-how-a-redraw-ends.md):
// on the glass, as the picture that was there already, or failed -- and what
// each means for the next redraw and for the composition's first-frame hooks.
// The rest is about a loop that stands still
// (docs/adr/0045-a-hung-firmware-restarts.md): its sign of life, and a firmware
// update that goes on without it.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "app/screen_controller.h"
#include "app/update_policy.h"
#include "domain/civil_time.h"
#include "domain/measurement.h"
#include "event_loop.h"
#include "fake_clock.h"
#include "fake_rtos.h"
#include "frame/framebuffer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hac_test.h"
#include "port_display.h"
#include "port_input.h"
#include "port_sensor.h"
#include "sensing/sensor_manager.h"
#include "ui/screen_firmware_update.h"

#define PANEL_W 960u
#define PANEL_H 540u
#define PANEL_BYTES (PANEL_W / 2u * PANEL_H)
#define WHITE_BYTE 0xFFu

// The board's: its limits (board_config.h), and about how long a flush holds
// the loop there (docs/adr/0035-the-vendors-full-refresh.md).
#define MIN_FULL_INTERVAL_MS 60000u
#define MAX_PARTIALS 10u
#define REDRAW_HOLD_MS 500u
#define FULL_MS 1800u
#define PARTIAL_MS 300u

#define TICK_MS 10u
#define SECOND_MS 1000u
#define MINUTE_MS 60000u
#define HOUR_MS 3600000u
#define CYCLE_MS SENSOR_MANAGER_DEFAULT_INTERVAL_MS

#define FLUSHES_KEPT 32u
#define EVENTS_MAX 4u
#define FOR_EVER UINT32_MAX

static fake_clock_t g_clock;
static update_policy_t g_policy;
static sensor_manager_t g_sensors;
static screen_controller_t g_screens;
static time_zone_t g_zone;

// --- the panel ---------------------------------------------------------------

// A panel behind a driver like EPDiy's (its highlevel.c): it drives what
// differs between the new frame and its own model of the glass, calls it a
// success when nothing does, and takes the new frame into the model even when
// the drive failed. A full refresh clears the glass, and the model with it.
static struct {
    port_display_t port;
    framebuffer_t fb;
    uint8_t frame[PANEL_BYTES];  // the loop draws here
    uint8_t model[PANEL_BYTES];
    uint8_t glass[PANEL_BYTES];

    bool powered;            // between the two calls of around_redraw
    uint32_t failures_left;  // how many of the next flushes fail
    TickType_t stuck_ticks;  // how long the next one stands still, once

    uint32_t frames;  // redraws begun: the loop asked for the framebuffer
    uint32_t fulls;   // flushes by mode, failed ones too
    uint32_t partials;
    uint32_t flushes;
    uint64_t flush_ms[FLUSHES_KEPT];  // when each of the first ones began
    uint64_t idle_since_ms;
    rect_t last_partial;
} g_panel;

static framebuffer_t view_of(uint8_t *pixels)
{
    framebuffer_t fb;
    framebuffer_init(&fb, pixels, PANEL_BYTES, PANEL_W, PANEL_H, PIXFMT_GRAY4);
    return fb;
}

static void copy_area(uint8_t *to, const uint8_t *from, const rect_t *area)
{
    for (size_t y = area->y; y < (size_t)area->y + area->h; ++y) {
        const size_t at = y * (PANEL_W / 2u) + area->x / 2u;
        memcpy(to + at, from + at, area->w / 2u);
    }
}

static framebuffer_t *panel_get_framebuffer(port_display_t *self)
{
    (void)self;
    g_panel.frames++;
    return &g_panel.fb;
}

static hal_status_t panel_flush(port_display_t *self, const rect_t *area, refresh_mode_t mode)
{
    (void)self;
    HAC_CHECK(g_panel.powered);
    if (g_panel.flushes < FLUSHES_KEPT) {
        g_panel.flush_ms[g_panel.flushes] = g_clock.now_ms;
    }
    g_panel.flushes++;
    if (g_panel.stuck_ticks > 0u) {
        const TickType_t ticks = g_panel.stuck_ticks;
        g_panel.stuck_ticks = 0u;
        vTaskDelay(ticks);
    }

    rect_t driven = {0u, 0u, PANEL_W, PANEL_H};
    if (mode == REFRESH_FULL) {
        g_panel.fulls++;
        memset(g_panel.model, WHITE_BYTE, PANEL_BYTES);
        memset(g_panel.glass, WHITE_BYTE, PANEL_BYTES);
        fake_clock_advance(&g_clock, FULL_MS);
    } else {
        g_panel.partials++;
        g_panel.last_partial = *area;
        const framebuffer_t model = view_of(g_panel.model);
        rect_t differs;
        if (!framebuffer_diff_dirty_rect(&g_panel.fb, &model, &differs)) {
            return HAL_OK;
        }
        driven = *area;
        fake_clock_advance(&g_clock, PARTIAL_MS);
    }
    g_panel.idle_since_ms = g_clock.now_ms;

    copy_area(g_panel.model, g_panel.frame, &driven);
    if (g_panel.failures_left > 0u) {
        g_panel.failures_left -= (g_panel.failures_left == FOR_EVER) ? 0u : 1u;
        return HAL_ERR_IO;
    }
    copy_area(g_panel.glass, g_panel.frame, &driven);
    return HAL_OK;
}

static hal_status_t panel_power(port_display_t *self, bool on)
{
    (void)self;
    (void)on;
    return HAL_OK;
}

// The composition's hook around a redraw: the supply up, then down again,
// whatever came of the redraw between.
static void panel_supply(void *ctx, bool starting)
{
    (void)ctx;
    HAC_CHECK(g_panel.powered != starting);
    g_panel.powered = starting;
}

static bool glass_shows_the_last_frame(void)
{
    return memcmp(g_panel.glass, g_panel.frame, PANEL_BYTES) == 0;
}

static void panel_init(void)
{
    memset(&g_panel, 0, sizeof(g_panel));
    g_panel.fb = view_of(g_panel.frame);
    g_panel.port.width = PANEL_W;
    g_panel.port.height = PANEL_H;
    g_panel.port.format = PIXFMT_GRAY4;
    g_panel.port.min_full_refresh_interval_ms = MIN_FULL_INTERVAL_MS;
    g_panel.port.max_partial_refreshes_before_full = MAX_PARTIALS;
    g_panel.port.get_framebuffer = panel_get_framebuffer;
    g_panel.port.flush = panel_flush;
    g_panel.port.power = panel_power;
}

// --- the room, measured by one sensor that answers at once -------------------

static struct {
    sensor_source_t port;
    float co2_ppm;
    float temperature_c;
    float humidity_rh;
    float pressure_hpa;
    uint32_t reads;
    uint64_t last_read_ms;
} g_room;

static hal_status_t room_init_or_start(sensor_source_t *self)
{
    (void)self;
    return HAL_OK;
}

static uint32_t room_ready_in_ms(const sensor_source_t *self)
{
    (void)self;
    return 0u;
}

static hal_status_t room_read(sensor_source_t *self, sensor_sample_t *out)
{
    const uint64_t now = g_clock.now_ms;
    out->co2_ppm = measurement_ok(g_room.co2_ppm, now, self->id);
    out->temperature_c = measurement_ok(g_room.temperature_c, now, self->id);
    out->humidity_rh = measurement_ok(g_room.humidity_rh, now, self->id);
    out->pressure_hpa = measurement_ok(g_room.pressure_hpa, now, self->id);
    g_room.reads++;
    g_room.last_read_ms = now;
    return HAL_OK;
}

static void room_init(void)
{
    memset(&g_room, 0, sizeof(g_room));
    g_room.port.name = "room";
    g_room.port.id = 1u;
    g_room.port.caps = (sensor_caps_t)(SENS_CAP_CO2 | SENS_CAP_TEMPERATURE | SENS_CAP_HUMIDITY |
                                       SENS_CAP_PRESSURE);
    g_room.port.init = room_init_or_start;
    g_room.port.start = room_init_or_start;
    g_room.port.ready_in_ms = room_ready_in_ms;
    g_room.port.read = room_read;
    g_room.co2_ppm = 620.0f;
    g_room.temperature_c = 22.0f;
    g_room.humidity_rh = 45.6f;
    g_room.pressure_hpa = 1013.2f;
}

// --- the finger --------------------------------------------------------------

static struct {
    port_input_t port;
    input_event_t events[EVENTS_MAX];
    size_t count;
    size_t taken;
} g_touch;

static bool touch_poll(port_input_t *self, input_event_t *out)
{
    (void)self;
    if (g_touch.taken == g_touch.count) {
        return false;
    }
    *out = g_touch.events[g_touch.taken++];
    return true;
}

// Down and up again, lifted now; the loop is woken as the touch task wakes it.
static void tap(void)
{
    const input_event_t up = {
        .kind = INPUT_TOUCH_UP, .x = 480u, .y = 270u, .id = 0u, .ts_ms = g_clock.now_ms};
    input_event_t down = up;
    down.kind = INPUT_TOUCH_DOWN;
    down.ts_ms -= 80u;
    g_touch.events[0] = down;
    g_touch.events[1] = up;
    g_touch.count = 2u;
    g_touch.taken = 0u;
    event_loop_post_input();
}

// --- the composition ---------------------------------------------------------

typedef struct {
    uint32_t calls;
    uint32_t order;  // among both hooks' calls
    uint64_t at_ms;
} hook_t;

static hook_t g_shown;  // main.c confirms an updated firmware in this one
static hook_t g_after;  // and starts the radio in this one
static uint32_t g_hook_calls;

static void note_hook(void *ctx)
{
    hook_t *h = (hook_t *)ctx;
    h->calls++;
    h->order = ++g_hook_calls;
    h->at_ms = g_clock.now_ms;
}

// The composition's watchdog, as the loop sees it.
static struct {
    uint32_t signs;
    uint64_t last_ms;
    uint64_t longest_gap_ms;
} g_life;

static void sign_of_life(void *ctx)
{
    (void)ctx;
    const uint64_t gap_ms = g_clock.now_ms - g_life.last_ms;
    g_life.longest_gap_ms = (gap_ms > g_life.longest_gap_ms) ? gap_ms : g_life.longest_gap_ms;
    g_life.last_ms = g_clock.now_ms;
    g_life.signs++;
}

static void start_with(bool a_sensor)
{
    fake_clock_init(&g_clock);
    fake_rtos_start(&g_clock);
    panel_init();
    room_init();
    memset(&g_touch, 0, sizeof(g_touch));
    g_touch.port.poll = touch_poll;
    memset(&g_shown, 0, sizeof(g_shown));
    memset(&g_after, 0, sizeof(g_after));
    g_hook_calls = 0u;
    memset(&g_life, 0, sizeof(g_life));
    g_zone = time_zone_eu(120);

    const port_clock_t *clock = fake_clock_port(&g_clock);
    const sensor_manager_config_t sensors_cfg = sensor_manager_config_default();
    sensor_manager_init(&g_sensors, clock, NULL, &sensors_cfg);
    if (a_sensor) {
        HAC_CHECK_EQ_INT(sensor_manager_add(&g_sensors, &g_room.port, CYCLE_MS), HAL_OK);
    }
    const update_policy_config_t policy_cfg = update_policy_config_default();
    const update_policy_limits_t limits = update_policy_limits_from_display(&g_panel.port);
    update_policy_init(&g_policy, clock, &policy_cfg, &limits);
    const screen_controller_config_t screens_cfg = screen_controller_config_default();
    screen_controller_init(&g_screens, &screens_cfg);

    const event_loop_deps_t deps = {
        .clock = clock,
        .display = &g_panel.port,
        .policy = &g_policy,
        .sensors = &g_sensors,
        .zone = &g_zone,
        .alive = sign_of_life,
        .input = &g_touch.port,
        .screens = &g_screens,
        .first_frame_shown = note_hook,
        .first_frame_shown_ctx = &g_shown,
        .after_first_frame = note_hook,
        .after_first_frame_ctx = &g_after,
        .around_redraw = panel_supply,
        .redraw_hold_ms = REDRAW_HOLD_MS,
    };
    HAC_CHECK(event_loop_start(&deps, 8192u, 5, 1));
}

static void start(void)
{
    start_with(true);
}

static void stop(void)
{
    fake_rtos_stop();
    HAC_CHECK(!g_panel.powered);
}

// --- the first frame ---------------------------------------------------------

static void the_first_frame_calls_both_hooks_once_it_is_on_the_glass(void)
{
    start();
    fake_rtos_run_until(MINUTE_MS);

    HAC_CHECK_EQ_INT(g_panel.fulls, 1);
    HAC_CHECK_EQ_INT(g_panel.partials, 0);
    HAC_CHECK(glass_shows_the_last_frame());
    HAC_CHECK_EQ_INT(g_shown.calls, 1);
    HAC_CHECK_EQ_INT(g_after.calls, 1);
    // The firmware confirmed first, then the radio; both with the panel idle.
    HAC_CHECK(g_shown.order < g_after.order);
    HAC_CHECK_EQ_U64(g_shown.at_ms, g_panel.idle_since_ms);
    HAC_CHECK_EQ_U64(g_after.at_ms, g_panel.idle_since_ms);
    stop();
}

// A firmware whose panel stays dark must not be confirmed: the bootloader is
// to bring the one before it back at the next reset. The radio does not wait.
static void a_frame_that_never_reaches_the_glass_is_not_reported_shown(void)
{
    start();
    g_panel.failures_left = FOR_EVER;
    fake_rtos_run_until(10u * MINUTE_MS);

    HAC_CHECK_EQ_INT(g_shown.calls, 0);
    HAC_CHECK_EQ_INT(g_after.calls, 1);
    HAC_CHECK_EQ_U64(g_after.at_ms, FULL_MS);

    // Tried again 1, 2, 4 ... 60 s after each failure, not at every tick, and
    // the sensors keep their own pace meanwhile.
    HAC_CHECK(g_panel.flushes >= 14u && g_panel.flushes < FLUSHES_KEPT);
    uint64_t backoff_ms = SECOND_MS;
    for (uint32_t i = 1u; i < g_panel.flushes && i < FLUSHES_KEPT; ++i) {
        const uint64_t waited = g_panel.flush_ms[i] - (g_panel.flush_ms[i - 1u] + FULL_MS);
        HAC_CHECK(waited >= backoff_ms && waited <= backoff_ms + TICK_MS);
        backoff_ms = (backoff_ms * 2u < MINUTE_MS) ? backoff_ms * 2u : MINUTE_MS;
    }
    HAC_CHECK(g_room.reads > 110u);

    // The screen works after all: now it is shown, and only now.
    g_panel.failures_left = 0u;
    fake_rtos_run_until(12u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_shown.calls, 1);
    HAC_CHECK_EQ_INT(g_after.calls, 1);
    HAC_CHECK(glass_shows_the_last_frame());
    stop();
}

// --- a redraw that reaches the glass -----------------------------------------

static void a_reading_past_its_delta_flushes_what_changed_and_no_more(void)
{
    static uint8_t before[PANEL_BYTES];
    start();
    fake_rtos_run_until(MINUTE_MS);
    memcpy(before, g_panel.glass, PANEL_BYTES);

    g_room.co2_ppm = 700.0f;
    fake_rtos_run_until(10u * MINUTE_MS);

    HAC_CHECK_EQ_INT(g_panel.fulls, 1);
    HAC_CHECK_EQ_INT(g_panel.partials, 1);
    HAC_CHECK(glass_shows_the_last_frame());
    const framebuffer_t old = view_of(before);
    const framebuffer_t new = view_of(g_panel.glass);
    rect_t changed;
    HAC_CHECK(framebuffer_diff_dirty_rect(&new, &old, &changed));
    HAC_CHECK(memcmp(&changed, &g_panel.last_partial, sizeof(changed)) == 0);
    HAC_CHECK_EQ_INT(update_policy_partials_since_full(&g_policy), 1);
    stop();
}

// --- a redraw that draws what the glass shows --------------------------------

// Humidity settled at 46.3 % after 45.6: more than half its delta off for 15
// minutes, so a redraw is due, but both draw "46 %", and with no wall clock
// the footer has no time to move. Leaves the loop some minutes after it.
static void settle_within_the_same_digits(void)
{
    fake_rtos_run_until(MINUTE_MS);
    g_room.humidity_rh = 46.3f;
    fake_rtos_run_until(26u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_panel.flushes, 1);
}

static void a_redraw_that_changes_nothing_is_done_at_once(void)
{
    start();
    settle_within_the_same_digits();
    HAC_CHECK_EQ_INT(g_panel.frames, 2);

    // Not tried again, and not a partial refresh spent.
    fake_rtos_run_until(3u * HOUR_MS);
    HAC_CHECK_EQ_INT(g_panel.frames, 2);
    HAC_CHECK_EQ_INT(g_panel.flushes, 1);
    HAC_CHECK_EQ_INT(update_policy_partials_since_full(&g_policy), 0);
    stop();
}

static void a_tap_after_such_a_redraw_is_answered_at_once(void)
{
    start();
    settle_within_the_same_digits();

    const uint64_t lifted_ms = g_clock.now_ms;
    tap();
    fake_rtos_run_until(lifted_ms + FULL_MS + SECOND_MS / 2u);
    HAC_CHECK_EQ_INT(g_panel.fulls, 2);
    HAC_CHECK(g_panel.flush_ms[1] >= lifted_ms && g_panel.flush_ms[1] <= lifted_ms + TICK_MS);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_screens), SCREEN_DIAGNOSTICS);
    HAC_CHECK(glass_shows_the_last_frame());
    stop();
}

// --- a redraw that fails -----------------------------------------------------

// The driver has the failed frame in its model of the glass, so a partial
// refresh after it finds nothing to drive and reports success over the old
// picture. The refresh that follows a failure has to be a full one, even this
// soon after the last.
static void after_a_failed_partial_refresh_the_next_one_is_full(void)
{
    start();
    fake_rtos_run_until(10u * SECOND_MS);
    g_room.co2_ppm = 700.0f;
    g_panel.failures_left = 1u;
    fake_rtos_run_until(30u * SECOND_MS);

    HAC_CHECK_EQ_INT(g_panel.partials, 1);
    HAC_CHECK_EQ_INT(g_panel.fulls, 2);
    HAC_CHECK(glass_shows_the_last_frame());
    const uint64_t failed_ms = g_panel.flush_ms[1] + PARTIAL_MS;
    HAC_CHECK(g_panel.flush_ms[2] >= failed_ms + SECOND_MS);
    HAC_CHECK(g_panel.flush_ms[2] <= failed_ms + SECOND_MS + TICK_MS);

    // And that settles it: the next change is a partial refresh again.
    g_room.co2_ppm = 800.0f;
    fake_rtos_run_until(MINUTE_MS);
    HAC_CHECK_EQ_INT(g_panel.partials, 2);
    HAC_CHECK_EQ_INT(g_panel.fulls, 2);
    HAC_CHECK(glass_shows_the_last_frame());
    HAC_CHECK_EQ_INT(g_shown.calls, 1);
    stop();
}

// --- a firmware update's milestones ------------------------------------------

// Flash written while the panel is driven spoils the picture, so the updater is
// to go on only once the milestone has been tried -- shown or not.
static void an_update_waits_until_each_milestone_has_been_tried(void)
{
    start();
    fake_rtos_run_until(MINUTE_MS);

    firmware_update_progress_t p = {.stage = FIRMWARE_UPDATE_CHECKING, .total_bytes = 1500000u};
    event_loop_firmware_update(&p);
    HAC_CHECK_EQ_INT(g_panel.fulls, 2);
    HAC_CHECK_EQ_U64(g_clock.now_ms, g_panel.idle_since_ms);
    p.stage = FIRMWARE_UPDATE_WRITING;
    event_loop_firmware_update(&p);
    HAC_CHECK_EQ_INT(g_panel.partials, 1);
    HAC_CHECK(glass_shows_the_last_frame());

    // 500 of 1.5 million bytes are still 0 % and 0 KiB: the same picture, and
    // nothing left to draw while the updater writes the next portion.
    p.written_bytes = 500u;
    event_loop_firmware_update(&p);
    const uint32_t frames = g_panel.frames;
    fake_rtos_run_until(g_clock.now_ms + 10u * SECOND_MS);
    HAC_CHECK_EQ_INT(g_panel.frames, frames);
    HAC_CHECK_EQ_INT(g_panel.flushes, 3);

    p.written_bytes = 150000u;
    g_panel.failures_left = 1u;
    const uint64_t asked_ms = g_clock.now_ms;
    event_loop_firmware_update(&p);
    HAC_CHECK_EQ_INT(g_panel.flushes, 4);
    HAC_CHECK(g_clock.now_ms <= asked_ms + PARTIAL_MS + TICK_MS);
    stop();
}

// The image on the card may be the one that cures the loop of what it hangs on.
static void a_loop_that_stands_still_holds_an_update_up_only_once(void)
{
    start();
    fake_rtos_run_until(MINUTE_MS);

    firmware_update_progress_t p = {.stage = FIRMWARE_UPDATE_CHECKING, .total_bytes = 1500000u};
    g_panel.stuck_ticks = pdMS_TO_TICKS(MINUTE_MS);
    const uint64_t stuck_ms = g_clock.now_ms;
    event_loop_firmware_update(&p);
    const uint64_t waited_ms = g_clock.now_ms - stuck_ms;
    HAC_CHECK(waited_ms >= 2u * FULL_MS && waited_ms <= 15u * SECOND_MS);

    p.stage = FIRMWARE_UPDATE_WRITING;
    for (uint32_t i = 1u; i < 10u; ++i) {
        p.written_bytes = i * 150000u;
        event_loop_firmware_update(&p);
    }
    HAC_CHECK_EQ_U64(g_clock.now_ms, stuck_ms + waited_ms);

    // Back: it draws the newest milestone, not the nine before it -- said
    // again, that one is on the glass already -- and the next one is waited
    // for again.
    fake_rtos_run_until(stuck_ms + MINUTE_MS + 10u * SECOND_MS);
    HAC_CHECK_EQ_INT(g_panel.fulls, 2);
    HAC_CHECK_EQ_INT(g_panel.partials, 1);
    HAC_CHECK(glass_shows_the_last_frame());
    event_loop_firmware_update(&p);
    HAC_CHECK_EQ_INT(g_panel.partials, 1);
    p.stage = FIRMWARE_UPDATE_VERIFYING;
    event_loop_firmware_update(&p);
    HAC_CHECK_EQ_INT(g_panel.partials, 2);
    HAC_CHECK_EQ_U64(g_clock.now_ms, g_panel.idle_since_ms);
    stop();
}

// --- the loop's sign of life ---------------------------------------------------

static void a_loop_with_nothing_to_do_still_gives_a_sign_of_life(void)
{
    start_with(false);
    fake_rtos_run_until(HOUR_MS);
    HAC_CHECK_EQ_INT(g_panel.frames, 1);
    HAC_CHECK(g_life.signs >= HOUR_MS / EVENT_LOOP_LONGEST_WAIT_MS);
    HAC_CHECK(g_life.longest_gap_ms <= EVENT_LOOP_LONGEST_WAIT_MS + FULL_MS);
    stop();
}

static void a_loop_that_stands_still_gives_none(void)
{
    start();
    fake_rtos_run_until(MINUTE_MS);
    g_panel.stuck_ticks = portMAX_DELAY;
    tap();
    fake_rtos_run_until(MINUTE_MS + SECOND_MS);
    const uint32_t signs = g_life.signs;
    fake_rtos_run_until(HOUR_MS);
    HAC_CHECK_EQ_INT(g_life.signs, signs);
    fake_rtos_stop();  // the panel's supply is still up: the loop never came back
}

// --- when the loop runs ------------------------------------------------------

// The clock is set 200 ms before the sensor's next reading, and the footer's
// time is due on the glass: flushed at once, it would make the reading late.
static void a_partial_redraw_lets_a_sensor_due_soon_go_first(void)
{
    start();
    fake_rtos_run_until(MINUTE_MS);
    const uint64_t due_ms = sensor_manager_next_deadline(&g_sensors);
    fake_rtos_run_until(due_ms - 200u);

    fake_clock_set_wall(&g_clock, 1798000000000u);
    event_loop_post_time();
    fake_rtos_run_until(due_ms + CYCLE_MS / 2u);
    HAC_CHECK_EQ_INT(g_panel.partials, 1);
    HAC_CHECK(g_room.last_read_ms >= due_ms && g_room.last_read_ms <= due_ms + TICK_MS);
    HAC_CHECK(g_panel.flush_ms[1] >= g_room.last_read_ms);
    HAC_CHECK(g_panel.flush_ms[1] <= g_room.last_read_ms + TICK_MS);
    stop();
}

static void a_tap_waits_for_no_sensor(void)
{
    start();
    fake_rtos_run_until(MINUTE_MS);
    const uint64_t due_ms = sensor_manager_next_deadline(&g_sensors);
    fake_rtos_run_until(due_ms - 200u);

    tap();
    fake_rtos_run_until(due_ms + CYCLE_MS / 2u);
    HAC_CHECK_EQ_INT(g_panel.fulls, 2);
    HAC_CHECK(g_panel.flush_ms[1] < due_ms - 200u + TICK_MS);
    stop();
}

static void with_nothing_to_draw_the_loop_wakes_for_the_sensors_alone(void)
{
    start();
    fake_rtos_run_until(MINUTE_MS);
    const uint32_t waits = fake_rtos_waits();
    const uint32_t reads = g_room.reads;
    fake_rtos_run_until(MINUTE_MS + HOUR_MS);

    HAC_CHECK_EQ_INT(g_room.reads - reads, HOUR_MS / CYCLE_MS);
    // A wait may end up to a tick early, and is then finished by a second.
    HAC_CHECK(fake_rtos_waits() - waits <= 2u * (HOUR_MS / CYCLE_MS));
    HAC_CHECK_EQ_INT(g_panel.frames, 1);
    stop();
}

int main(void)
{
    HAC_RUN(the_first_frame_calls_both_hooks_once_it_is_on_the_glass);
    HAC_RUN(a_frame_that_never_reaches_the_glass_is_not_reported_shown);
    HAC_RUN(a_reading_past_its_delta_flushes_what_changed_and_no_more);
    HAC_RUN(a_redraw_that_changes_nothing_is_done_at_once);
    HAC_RUN(a_tap_after_such_a_redraw_is_answered_at_once);
    HAC_RUN(after_a_failed_partial_refresh_the_next_one_is_full);
    HAC_RUN(an_update_waits_until_each_milestone_has_been_tried);
    HAC_RUN(a_loop_that_stands_still_holds_an_update_up_only_once);
    HAC_RUN(a_loop_with_nothing_to_do_still_gives_a_sign_of_life);
    HAC_RUN(a_loop_that_stands_still_gives_none);
    HAC_RUN(a_partial_redraw_lets_a_sensor_due_soon_go_first);
    HAC_RUN(a_tap_waits_for_no_sensor);
    HAC_RUN(with_nothing_to_draw_the_loop_wakes_for_the_sensors_alone);
    return hac_test_summary();
}
