// SPDX-License-Identifier: Apache-2.0
//
// The core's loop (core/app/app_core.h) stepped from one deadline to the next on
// a fake clock, over a panel, a room and a finger in memory
// (tests/support/fake_device.h). The sensor manager, the update policy, the
// screens and, where a case needs it, the reporter are the real ones.
//
// Most of it is about how a redraw ends (docs/adr/0044-how-a-redraw-ends.md):
// on the glass, as the picture that was there already, or failed -- and what
// each means for the next redraw and for the composition. The rest is about a deep
// sleep: when it may come, and going on after the cold boot that ends it
// (docs/adr/0051-what-survives-a-deep-sleep.md); whole days of it are
// scenario/test_deep_sleep.c's. What a FreeRTOS task adds around the loop is
// unit/test_event_loop.c's.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "adp_net_sim.h"
#include "adp_power_sim.h"
#include "adp_storage_host.h"
#include "adp_telemetry_loopback.h"
#include "app/app_core.h"
#include "app/battery_gauge.h"
#include "app/link_hold.h"
#include "app/persisted_state.h"
#include "app/power_status.h"
#include "app/screen_controller.h"
#include "app/update_policy.h"
#include "domain/civil_time.h"
#include "domain/measurement.h"
#include "fake_clock.h"
#include "fake_device.h"
#include "hac_test.h"
#include "reporting/report_limits.h"
#include "reporting/reporter.h"
#include "reporting/topics.h"
#include "sensing/sensor_manager.h"
#include "ui/screen_firmware_update.h"

#define SECOND_MS 1000u
#define MINUTE_MS 60000u
#define HOUR_MS 3600000u
#define CYCLE_MS SENSOR_MANAGER_DEFAULT_INTERVAL_MS

static fake_clock_t g_clock;
static fake_panel_t g_panel;
static fake_room_t g_room;
static fake_finger_t g_finger;
static sensor_manager_t g_sensors;
static app_core_t g_core;
static uint8_t g_glass_pixels[FAKE_PANEL_BYTES];
static time_zone_t g_zone;
static uint32_t g_steps;

// Only a device that sleeps has these.
static adp_power_sim_t g_power_port;
static power_status_t g_power;
static adp_storage_host_t g_storage;
static persisted_state_t g_sleep_room;

// --- what the core tells -----------------------------------------------------------

typedef struct {
    uint32_t calls;
    uint32_t order;  // among all the hooks' calls
    uint64_t at_ms;
} hook_t;

static struct {
    uint32_t order;
    hook_t shown;  // the board confirms an updated firmware in this one
    hook_t over;   // and starts the radio in this one
    uint32_t begun;
    uint32_t ended[APP_REDRAW_FAILED + 1];
    app_redraw_t last;
    uint32_t deferred;
    uint32_t taps;
    screen_id_t tapped_to;
    uint32_t events;
    uint32_t failed_events;
    uint32_t links;
    link_status_t link;
    uint64_t link_at_ms;
    uint32_t states;
    uint64_t online_at_ms;
    uint64_t work_due_ms;
    uint32_t works;
} g_told;

static void note_hook(hook_t *h)
{
    h->calls++;
    h->order = ++g_told.order;
    h->at_ms = g_clock.now_ms;
}

static void tapped(void *ctx, const input_event_t *up, screen_id_t next)
{
    (void)ctx;
    HAC_CHECK_EQ_INT(up->kind, INPUT_TOUCH_UP);
    g_told.taps++;
    g_told.tapped_to = next;
}

static void reported(void *ctx, const reporter_t *r, const reporter_note_t *note, uint64_t now_ms)
{
    (void)ctx;
    (void)r;
    g_told.online_at_ms = note->session_started ? now_ms : g_told.online_at_ms;
    g_told.states += note->state_published ? 1u : 0u;
}

static void link_changed(void *ctx, link_status_t shown, uint32_t changes, uint64_t now_ms)
{
    (void)ctx;
    g_told.links++;
    g_told.link = shown;
    g_told.link_at_ms = now_ms;
    HAC_CHECK_EQ_INT(changes, g_told.links);
}

static void redraw_begins(void *ctx, const update_decision_t *d, uint32_t partials, uint64_t now_ms)
{
    (void)ctx;
    (void)partials;
    HAC_CHECK(d->action != UPDATE_NONE);
    HAC_CHECK_EQ_U64(now_ms, g_clock.now_ms);
    g_told.begun++;
}

static void redraw_ended(void *ctx, const app_redraw_t *r)
{
    (void)ctx;
    g_told.ended[r->result]++;
    g_told.last = *r;
    g_told.last.decision = NULL;  // the call's alone
}

static void redraw_deferred(void *ctx, const update_decision_t *d, uint64_t now_ms)
{
    (void)ctx;
    HAC_CHECK(d->next_deadline_ms > now_ms);
    g_told.deferred++;
}

static const app_observer_t OBSERVER = {
    .tapped = tapped,
    .reported = reported,
    .link_changed = link_changed,
    .redraw_begins = redraw_begins,
    .redraw_ended = redraw_ended,
    .redraw_deferred = redraw_deferred,
};

static void first_frame_shown(void *ctx)
{
    (void)ctx;
    note_hook(&g_told.shown);
}

static void first_redraw_over(void *ctx, bool shown)
{
    (void)ctx;
    HAC_CHECK(shown == (g_told.shown.calls == 1u));
    note_hook(&g_told.over);
}

static void on_reading(void *ctx, const air_reading_t *reading, const recorder_event_t *events,
                       size_t event_count, uint64_t now_ms)
{
    (void)ctx;
    (void)reading;
    for (size_t i = 0u; i < event_count; ++i) {
        HAC_CHECK_EQ_U64(events[i].now_ms, now_ms);
        g_told.events++;
        g_told.failed_events += events[i].failed ? 1u : 0u;
    }
}

static uint64_t work(void *ctx, uint64_t now_ms)
{
    (void)ctx;
    if (now_ms >= g_told.work_due_ms) {
        HAC_CHECK_EQ_U64(now_ms, g_told.work_due_ms);
        g_told.works++;
        g_told.work_due_ms = now_ms + 777u;
    }
    return g_told.work_due_ms;
}

// --- the composition ---------------------------------------------------------------

static void make_device_with(bool a_sensor)
{
    memset(&g_told, 0, sizeof(g_told));
    g_steps = 0u;
    fake_clock_init(&g_clock);
    fake_panel_init(&g_panel, &g_clock);
    fake_room_init(&g_room, &g_clock);
    fake_finger_init(&g_finger);
    g_zone = time_zone_eu(120);
    const sensor_manager_config_t cfg = sensor_manager_config_default();
    sensor_manager_init(&g_sensors, fake_clock_port(&g_clock), NULL, &cfg);
    if (a_sensor) {
        HAC_CHECK_EQ_INT(sensor_manager_add(&g_sensors, &g_room.port, CYCLE_MS), HAL_OK);
    }
}

static void make_device(void)
{
    make_device_with(true);
}

static app_core_deps_t usual_deps(void)
{
    const app_core_deps_t deps = {
        .clock = fake_clock_port(&g_clock),
        .display = &g_panel.port,
        .input = &g_finger.port,
        .zone = &g_zone,
        .sensors = &g_sensors,
        .glass_pixels = g_glass_pixels,
        .glass_pixels_size = sizeof(g_glass_pixels),
        .observer = OBSERVER,
        .hooks =
            {
                .ctx = &g_panel,
                .on_reading = on_reading,
                .around_redraw = fake_panel_supply,
                .first_frame_shown = first_frame_shown,
                .first_redraw_over = first_redraw_over,
            },
    };
    return deps;
}

static void init_core(const app_core_deps_t *deps)
{
    const app_core_config_t cfg = app_core_config_default();
    HAC_CHECK_EQ_INT(app_core_init(&g_core, deps, &cfg), HAL_OK);
}

static void start(void)
{
    make_device();
    const app_core_deps_t deps = usual_deps();
    init_core(&deps);
}

// Steps, and jumps to the deadline each step names, until `end_ms`. A core that
// keeps naming the moment it is at would never let the time go on.
static void run_until(uint64_t end_ms)
{
    uint32_t at_one_moment = 0u;
    while (g_clock.now_ms < end_ms) {
        const uint64_t before = g_clock.now_ms;
        const uint64_t due = app_core_step(&g_core);
        g_steps++;
        if (due > g_clock.now_ms) {
            fake_clock_advance(&g_clock, ((due < end_ms) ? due : end_ms) - g_clock.now_ms);
        }
        at_one_moment = (g_clock.now_ms == before) ? at_one_moment + 1u : 0u;
        if (at_one_moment > 3u) {
            HAC_CHECK(!"the core asks for the same moment again and again");
            return;
        }
    }
}

// --- the first frame ---------------------------------------------------------------

static void the_first_frame_calls_both_hooks_once_it_is_on_the_glass(void)
{
    start();
    HAC_CHECK(app_core_step(&g_core) > g_clock.now_ms);  // and nothing is due after it
    run_until(MINUTE_MS);

    HAC_CHECK_EQ_INT(g_panel.fulls, 1);
    HAC_CHECK_EQ_INT(g_panel.partials, 0);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
    HAC_CHECK_EQ_INT(g_told.shown.calls, 1);
    HAC_CHECK_EQ_INT(g_told.over.calls, 1);
    // The firmware confirmed first, then the radio; both with the panel idle.
    HAC_CHECK(g_told.shown.order < g_told.over.order);
    HAC_CHECK_EQ_U64(g_told.shown.at_ms, g_panel.idle_since_ms);
    HAC_CHECK_EQ_U64(g_told.over.at_ms, g_panel.idle_since_ms);
    HAC_CHECK(!g_panel.powered);
}

// A firmware whose panel stays dark must not be confirmed: the bootloader is
// to bring the one before it back at the next reset. The radio does not wait.
static void a_frame_that_never_reaches_the_glass_is_not_reported_shown(void)
{
    start();
    g_panel.failures_left = FAKE_PANEL_FAILS_FOR_EVER;
    run_until(10u * MINUTE_MS);

    HAC_CHECK_EQ_INT(g_told.shown.calls, 0);
    HAC_CHECK_EQ_INT(g_told.over.calls, 1);
    HAC_CHECK_EQ_U64(g_told.over.at_ms, FAKE_PANEL_FULL_MS);
    HAC_CHECK_EQ_INT(g_told.last.status, HAL_ERR_IO);
    HAC_CHECK_EQ_INT(g_told.last.failures, g_panel.flushes);

    // Tried again 1, 2, 4 ... 60 s after each failure, not at every step, and
    // the sensors keep their own pace meanwhile.
    HAC_CHECK(g_panel.flushes >= 14u && g_panel.flushes < FAKE_PANEL_FLUSHES_KEPT);
    uint64_t backoff_ms = SECOND_MS;
    for (uint32_t i = 1u; i < g_panel.flushes && i < FAKE_PANEL_FLUSHES_KEPT; ++i) {
        const uint64_t failed_ms = g_panel.flush_ms[i - 1u] + FAKE_PANEL_FULL_MS;
        HAC_CHECK_EQ_U64(g_panel.flush_ms[i], failed_ms + backoff_ms);
        backoff_ms = (backoff_ms * 2u < MINUTE_MS) ? backoff_ms * 2u : MINUTE_MS;
    }
    HAC_CHECK(g_room.reads > 110u);

    // The screen works after all: now it is shown, and only now.
    g_panel.failures_left = 0u;
    run_until(12u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_told.shown.calls, 1);
    HAC_CHECK_EQ_INT(g_told.over.calls, 1);
    HAC_CHECK_EQ_INT(g_told.last.failures, 0);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
}

static void a_display_without_a_framebuffer_is_a_failed_redraw(void)
{
    start();
    g_panel.no_framebuffer = true;
    run_until(10u * SECOND_MS);
    HAC_CHECK(g_told.last.no_framebuffer);
    HAC_CHECK_EQ_INT(g_told.ended[APP_REDRAW_FAILED], 4);  // at 0, 1, 3 and 7 s
    HAC_CHECK_EQ_INT(g_panel.flushes, 0);

    g_panel.no_framebuffer = false;
    run_until(20u * SECOND_MS);
    HAC_CHECK(!g_told.last.no_framebuffer);
    HAC_CHECK_EQ_INT(g_told.shown.calls, 1);
}

// --- a redraw that reaches the glass -----------------------------------------------

static void a_reading_past_its_delta_flushes_what_changed_and_no_more(void)
{
    static uint8_t before[FAKE_PANEL_BYTES];
    start();
    run_until(MINUTE_MS);
    memcpy(before, g_panel.glass, FAKE_PANEL_BYTES);

    g_room.co2_ppm = 700.0f;
    run_until(10u * MINUTE_MS);

    HAC_CHECK_EQ_INT(g_panel.fulls, 1);
    HAC_CHECK_EQ_INT(g_panel.partials, 1);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
    const framebuffer_t old = fake_panel_view(before);
    const framebuffer_t new = fake_panel_view(g_panel.glass);
    rect_t changed;
    HAC_CHECK(framebuffer_diff_dirty_rect(&new, &old, &changed));
    HAC_CHECK(memcmp(&changed, &g_panel.last_partial, sizeof(changed)) == 0);
    HAC_CHECK_EQ_INT(g_told.last.result, APP_REDRAW_SHOWN);
    HAC_CHECK_EQ_INT(g_told.last.partials, 1);
}

// --- a redraw that draws what the glass shows --------------------------------------

// Humidity settled at 46.3 % after 45.6: more than half its delta off for 15
// minutes, so a redraw is due, but both draw "46 %", and with no wall clock
// the footer has no time to move. Leaves the core some minutes after it.
static void settle_within_the_same_digits(void)
{
    run_until(MINUTE_MS);
    g_room.humidity_rh = 46.3f;
    run_until(26u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_panel.flushes, 1);
}

static void a_redraw_that_changes_nothing_is_done_at_once(void)
{
    start();
    settle_within_the_same_digits();
    HAC_CHECK_EQ_INT(g_panel.frames, 2);
    HAC_CHECK_EQ_INT(g_told.ended[APP_REDRAW_ALREADY_SHOWN], 1);

    // Not tried again, and not a partial refresh spent.
    run_until(3u * HOUR_MS);
    HAC_CHECK_EQ_INT(g_panel.frames, 2);
    HAC_CHECK_EQ_INT(g_panel.flushes, 1);
    HAC_CHECK_EQ_INT(update_policy_partials_since_full(&g_core.policy), 0);
}

static void a_tap_after_such_a_redraw_is_answered_at_once(void)
{
    start();
    settle_within_the_same_digits();

    const uint64_t lifted_ms = g_clock.now_ms;
    fake_finger_tap(&g_finger, lifted_ms);
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_panel.fulls, 2);
    HAC_CHECK_EQ_U64(g_panel.flush_ms[1], lifted_ms);
    HAC_CHECK_EQ_INT(g_told.taps, 1);
    HAC_CHECK_EQ_INT(g_told.tapped_to, SCREEN_DIAGNOSTICS);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_core.screens), SCREEN_DIAGNOSTICS);
    HAC_CHECK(g_told.last.screen.screen_changed && g_told.last.screen.by_tap);
    HAC_CHECK_EQ_U64(g_told.last.screen.latency_ms, FAKE_PANEL_FULL_MS);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
}

// --- a redraw that fails -----------------------------------------------------------

// The driver has the failed frame in its model of the glass, so a partial
// refresh after it finds nothing to drive and reports success over the old
// picture. The refresh that follows a failure has to be a full one, even this
// soon after the last.
static void after_a_failed_partial_refresh_the_next_one_is_full(void)
{
    start();
    run_until(10u * SECOND_MS);
    g_room.co2_ppm = 700.0f;
    g_panel.failures_left = 1u;
    run_until(30u * SECOND_MS);

    HAC_CHECK_EQ_INT(g_panel.partials, 1);
    HAC_CHECK_EQ_INT(g_panel.fulls, 2);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
    HAC_CHECK_EQ_U64(g_panel.flush_ms[2], g_panel.flush_ms[1] + FAKE_PANEL_PARTIAL_MS + SECOND_MS);

    // And that settles it: the next change is a partial refresh again.
    g_room.co2_ppm = 800.0f;
    run_until(MINUTE_MS);
    HAC_CHECK_EQ_INT(g_panel.partials, 2);
    HAC_CHECK_EQ_INT(g_panel.fulls, 2);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
    HAC_CHECK_EQ_INT(g_told.shown.calls, 1);
}

// --- a redraw that waits -----------------------------------------------------------

// A panel with no partial mode: past the first frame a change has to wait for
// the panel's minimum interval, which is said once.
static void a_deferred_full_refresh_is_told_once(void)
{
    make_device();
    g_panel.port.max_partial_refreshes_before_full = 0u;
    const app_core_deps_t deps = usual_deps();
    init_core(&deps);
    run_until(10u * SECOND_MS);
    g_room.co2_ppm = 700.0f;
    run_until(MINUTE_MS);
    HAC_CHECK_EQ_INT(g_told.deferred, 1);
    HAC_CHECK_EQ_INT(g_panel.flushes, 1);

    run_until(2u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_panel.fulls, 2);
    g_room.co2_ppm = 800.0f;
    run_until(2u * MINUTE_MS + 2u * CYCLE_MS);
    HAC_CHECK_EQ_INT(g_told.deferred, 2);
}

// --- a firmware update's milestones ------------------------------------------------

static void a_milestone_is_tried_past_the_backoff_and_drops_what_was_touched(void)
{
    start();
    run_until(MINUTE_MS);
    g_room.co2_ppm = 700.0f;
    g_panel.failures_left = 1u;
    run_until(MINUTE_MS + SECOND_MS / 2u);
    HAC_CHECK_EQ_INT(g_told.ended[APP_REDRAW_FAILED], 1);
    HAC_CHECK(g_core.redraw_not_before_ms > g_clock.now_ms);

    fake_finger_tap(&g_finger, g_clock.now_ms);
    const firmware_update_progress_t p = {.stage = FIRMWARE_UPDATE_CHECKING,
                                          .total_bytes = 1500000u};
    app_core_firmware_update(&g_core, &p);
    const uint64_t asked_ms = g_clock.now_ms;
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_U64(g_panel.flush_ms[2], asked_ms);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_core.screens), SCREEN_FIRMWARE_UPDATE);
    HAC_CHECK_EQ_INT(g_told.taps, 0);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
}

// Touched while the last kilobytes were written: that finger must not send away
// the refusal, which nobody has read yet. The next one does.
static void a_tap_from_before_a_refusal_does_not_dismiss_it(void)
{
    start();
    run_until(MINUTE_MS);
    firmware_update_progress_t p = {.stage = FIRMWARE_UPDATE_CHECKING, .total_bytes = 1500000u};
    app_core_firmware_update(&g_core, &p);
    run_until(g_clock.now_ms + 1u);
    fake_finger_tap(&g_finger, g_clock.now_ms);
    p.stage = FIRMWARE_UPDATE_REFUSED;
    app_core_firmware_update(&g_core, &p);
    run_until(g_clock.now_ms + SECOND_MS);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_core.screens), SCREEN_FIRMWARE_UPDATE);

    fake_finger_tap(&g_finger, g_clock.now_ms);
    run_until(g_clock.now_ms + 1u);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_core.screens), SCREEN_HOME);
}

// --- what else a step does ---------------------------------------------------------

static void every_sample_and_failure_reaches_the_recorder_once(void)
{
    start();
    run_until(10u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_told.events, g_room.reads);
    HAC_CHECK_EQ_INT(g_told.failed_events, 0);

    const uint32_t reads = g_room.reads;
    g_room.failing = true;
    run_until(11u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_room.reads, reads);
    HAC_CHECK(g_told.failed_events >= 3u);
    HAC_CHECK_EQ_INT(g_core.reading.air.co2_ppm.status, VAL_ERROR);
}

// A driver waits out its sensor's commands inside the poll. Aged against the
// time before it, every value would come from the future and count as stale.
static void a_value_is_fresh_however_long_its_reading_took(void)
{
    start();
    g_room.read_takes_ms = 30u;
    run_until(MINUTE_MS);
    HAC_CHECK_EQ_INT(g_core.reading.air.co2_ppm.status, VAL_OK);
}

static void a_value_that_is_not_replaced_goes_stale(void)
{
    start();
    run_until(MINUTE_MS);
    g_room.ready_in_ms = HOUR_MS;
    // The board's loop looks at least every ten seconds (event_loop.h).
    for (uint32_t i = 0u; i < 60u; ++i) {
        (void)app_core_step(&g_core);
        fake_clock_advance(&g_clock, 10u * SECOND_MS);
    }
    HAC_CHECK_EQ_INT(g_core.reading.air.co2_ppm.status, VAL_STALE);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
    HAC_CHECK_EQ_INT(g_panel.flushes, 2);
}

// Without a sensor nothing but the screen's own deadlines moves the time.
static void the_diagnostics_screen_is_looked_at_and_goes_home_by_itself(void)
{
    make_device_with(false);
    const app_core_deps_t deps = usual_deps();
    init_core(&deps);
    run_until(MINUTE_MS);
    fake_finger_tap(&g_finger, g_clock.now_ms);
    const uint32_t steps = g_steps;
    run_until(MINUTE_MS + SCREEN_CONTROLLER_DEFAULT_DIAGNOSTICS_TIMEOUT_MS - 1u);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_core.screens), SCREEN_DIAGNOSTICS);
    HAC_CHECK(g_steps - steps >=
              (SCREEN_CONTROLLER_DEFAULT_DIAGNOSTICS_TIMEOUT_MS - FAKE_PANEL_FULL_MS) /
                  SCREEN_CONTROLLER_DIAGNOSTICS_LOOK_MS);
    run_until(MINUTE_MS + SCREEN_CONTROLLER_DEFAULT_DIAGNOSTICS_TIMEOUT_MS + SECOND_MS);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_core.screens), SCREEN_HOME);
    HAC_CHECK(g_told.last.screen.screen_changed && !g_told.last.screen.by_tap);
}

static void the_compositions_work_runs_at_the_times_it_names(void)
{
    make_device();
    app_core_deps_t deps = usual_deps();
    deps.hooks.work = work;
    // Nothing drawn, so that nothing but the work's own deadline moves the time.
    g_panel.no_framebuffer = true;
    init_core(&deps);
    run_until(777u * 100u);
    HAC_CHECK_EQ_INT(g_told.works, 100);
}

static void with_nothing_to_do_it_steps_for_the_sensors_alone(void)
{
    start();
    run_until(MINUTE_MS);
    const uint32_t steps = g_steps;
    const uint32_t reads = g_room.reads;
    run_until(MINUTE_MS + HOUR_MS);
    HAC_CHECK_EQ_INT(g_room.reads - reads, HOUR_MS / CYCLE_MS);
    HAC_CHECK_EQ_INT(g_steps - steps, HOUR_MS / CYCLE_MS);
}

static const battery_curve_point_t CURVE[] = {{3300u, 0u}, {4100u, 100u}};

static void the_power_ports_answer_is_on_the_reading(void)
{
    static adp_power_sim_t supply;
    static power_status_t power;
    make_device();
    adp_power_sim_init(&supply, POWER_SOURCE_BATTERY, 3700u);
    battery_gauge_config_t gauge = battery_gauge_config_default();
    gauge.curve = CURVE;
    gauge.curve_points = sizeof(CURVE) / sizeof(CURVE[0]);
    gauge.lowest_cell_mv = 2500u;
    gauge.highest_cell_mv = 4400u;
    gauge.source_id = 3u;
    power_status_init(&power, adp_power_sim_port(&supply), &gauge);
    app_core_deps_t deps = usual_deps();
    deps.power = &power;
    init_core(&deps);
    run_until(MINUTE_MS);
    HAC_CHECK_EQ_INT(g_core.reading.power_source, POWER_SOURCE_BATTERY);
    HAC_CHECK_EQ_INT((int)g_core.reading.battery_percent.value, 50);
    const uint32_t flushes = g_panel.flushes;

    // USB plugged in: the bar says so in the next frame.
    adp_power_sim_set(&supply, POWER_SOURCE_USB, 4220u);
    run_until(2u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_core.reading.power_source, POWER_SOURCE_USB);
    HAC_CHECK_EQ_INT(g_panel.flushes, flushes + 1u);
}

// --- the network -------------------------------------------------------------------

static mqtt_topics_t g_topics;
static reporter_t g_reporter;
static adp_net_sim_t g_net;
static loopback_broker_t g_broker;
static adp_telemetry_loopback_t g_client;

static void make_reporter(void)
{
    const port_clock_t *clock = fake_clock_port(&g_clock);
    adp_net_sim_init(&g_net, clock);
    loopback_broker_init(&g_broker, clock);
    HAC_CHECK_EQ_INT(adp_telemetry_loopback_init(&g_client, &g_broker), HAL_OK);
    adp_net_sim_set_listener(&g_net, adp_telemetry_loopback_net_listener, &g_client);
    HAC_CHECK_EQ_INT(mqtt_topics_init(&g_topics, "homeair", "test", MQTT_DISCOVERY_PREFIX_DEFAULT),
                     HAL_OK);
    reporter_deps_t deps = {
        .telemetry = adp_telemetry_loopback_port(&g_client),
        .net = adp_net_sim_port(&g_net),
        .topics = &g_topics,
    };
    deps.discovery.device.name = "Test Monitor";
    deps.discovery.caps = g_room.port.caps;
    deps.discovery.has_rssi = true;
    const reporter_config_t cfg = reporter_config_default();
    HAC_CHECK_EQ_INT(reporter_init(&g_reporter, &deps, &cfg), HAL_OK);
    port_net_t *net = adp_net_sim_port(&g_net);
    HAC_CHECK_EQ_INT(net->up(net), HAL_OK);
}

static void the_link_reaches_the_screen_once_it_has_held(void)
{
    make_device();
    make_reporter();
    app_core_deps_t deps = usual_deps();
    deps.reporter = &g_reporter;
    init_core(&deps);

    run_until(30u * SECOND_MS);
    HAC_CHECK(g_told.states > 0u);
    HAC_CHECK_EQ_INT(g_core.reading.link, LINK_UNKNOWN);  // a place, no word yet
    HAC_CHECK_EQ_INT(g_told.links, 1);
    run_until(3u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_core.reading.link, LINK_ONLINE);
    HAC_CHECK_EQ_INT(g_told.link, LINK_ONLINE);
    HAC_CHECK_EQ_INT(g_told.links, 2);
    const uint32_t flushes = g_panel.flushes;

    // Half a minute without the network is nobody's business but the
    // reporter's; two minutes are on the glass.
    adp_net_sim_set_link(&g_net, false);
    run_until(3u * MINUTE_MS + 30u * SECOND_MS);
    adp_net_sim_set_link(&g_net, true);
    run_until(6u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_panel.flushes, flushes);
    adp_net_sim_set_link(&g_net, false);
    run_until(8u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_told.link, LINK_NO_WIFI);
    HAC_CHECK_EQ_INT(g_panel.flushes, flushes + 1u);
}

// Without a sensor nothing but their own deadlines moves the time.
static void the_reporter_and_the_link_step_at_their_own_times(void)
{
    make_device_with(false);
    make_reporter();
    app_core_deps_t deps = usual_deps();
    deps.reporter = &g_reporter;
    init_core(&deps);
    run_until(10u * SECOND_MS);  // the network joined, which wakes the board's loop
    run_until(HOUR_MS);
    HAC_CHECK(g_told.online_at_ms > 0u);
    HAC_CHECK_EQ_INT(g_told.link, LINK_ONLINE);
    HAC_CHECK_EQ_U64(g_told.link_at_ms, g_told.online_at_ms + LINK_HOLD_DEFAULT_MS);
    HAC_CHECK(g_told.states >= HOUR_MS / REPORT_HEARTBEAT_MS - 1u);

    // Offline there is not even a heartbeat to step for.
    adp_net_sim_set_link(&g_net, false);
    run_until(2u * HOUR_MS);
    HAC_CHECK_EQ_INT(g_told.link, LINK_NO_WIFI);
    HAC_CHECK_EQ_U64(g_told.link_at_ms, HOUR_MS + LINK_HOLD_DEFAULT_MS);
}

static void without_a_reporter_there_is_no_link_to_show(void)
{
    start();
    run_until(5u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_core.reading.link, LINK_OFF);
    HAC_CHECK_EQ_INT(g_panel.flushes, 1);
}

// --- a bare composition ------------------------------------------------------------

static void it_runs_with_nothing_but_what_it_requires(void)
{
    make_device();
    g_panel.powered = true;  // no hook to raise it
    app_core_deps_t deps = usual_deps();
    deps.input = NULL;
    memset(&deps.observer, 0, sizeof(deps.observer));
    memset(&deps.hooks, 0, sizeof(deps.hooks));
    init_core(&deps);
    HAC_CHECK(!app_core_take_input(&g_core));
    g_panel.failures_left = 1u;
    run_until(MINUTE_MS);
    g_room.co2_ppm = 700.0f;
    run_until(2u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_panel.fulls, 2);
    HAC_CHECK_EQ_INT(g_panel.partials, 1);

    const firmware_update_progress_t p = {.stage = FIRMWARE_UPDATE_CHECKING, .total_bytes = 1u};
    app_core_firmware_update(&g_core, &p);
    run_until(3u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_panel.fulls, 3);
}

static void init_refuses_what_it_cannot_run_with(void)
{
    make_device();
    const app_core_config_t cfg = app_core_config_default();
    const app_core_deps_t good = usual_deps();
    HAC_CHECK_EQ_INT(app_core_init(&g_core, &good, &cfg), HAL_OK);
    HAC_CHECK_EQ_INT(app_core_init(NULL, &good, &cfg), HAL_ERR_INVALID_ARG);
    HAC_CHECK_EQ_INT(app_core_init(&g_core, NULL, &cfg), HAL_ERR_INVALID_ARG);
    HAC_CHECK_EQ_INT(app_core_init(&g_core, &good, NULL), HAL_ERR_INVALID_ARG);

    app_core_deps_t bad = good;
    bad.clock = NULL;
    HAC_CHECK_EQ_INT(app_core_init(&g_core, &bad, &cfg), HAL_ERR_INVALID_ARG);
    bad = good;
    bad.display = NULL;
    HAC_CHECK_EQ_INT(app_core_init(&g_core, &bad, &cfg), HAL_ERR_INVALID_ARG);
    bad = good;
    bad.zone = NULL;
    HAC_CHECK_EQ_INT(app_core_init(&g_core, &bad, &cfg), HAL_ERR_INVALID_ARG);
    bad = good;
    bad.sensors = NULL;
    HAC_CHECK_EQ_INT(app_core_init(&g_core, &bad, &cfg), HAL_ERR_INVALID_ARG);
    bad = good;
    bad.glass_pixels = NULL;
    HAC_CHECK_EQ_INT(app_core_init(&g_core, &bad, &cfg), HAL_ERR_INVALID_ARG);
    bad = good;
    bad.glass_pixels_size--;
    HAC_CHECK_EQ_INT(app_core_init(&g_core, &bad, &cfg), HAL_ERR_INVALID_ARG);

    // Storage for a deep sleep and room for the state go together.
    adp_storage_host_t storage;
    HAC_CHECK_EQ_INT(adp_storage_host_init(&storage, NULL), HAL_OK);
    bad = good;
    bad.storage = adp_storage_host_port(&storage);
    HAC_CHECK_EQ_INT(app_core_init(&g_core, &bad, &cfg), HAL_ERR_INVALID_ARG);
    bad = good;
    bad.sleep_room = &g_sleep_room;
    HAC_CHECK_EQ_INT(app_core_init(&g_core, &bad, &cfg), HAL_ERR_INVALID_ARG);
}

// --- deep sleep (docs/adr/0051) ----------------------------------------------------

#define SLOW_CYCLE_MS 300000u

static void set_up_power(void)
{
    static const battery_curve_point_t k_curve[] = {{3000u, 0u}, {4200u, 100u}};
    battery_gauge_config_t cfg = battery_gauge_config_default();
    cfg.curve = k_curve;
    cfg.curve_points = 2u;
    cfg.lowest_cell_mv = 2500u;
    cfg.highest_cell_mv = 4400u;
    cfg.source_id = 3u;
    power_status_init(&g_power, adp_power_sim_port(&g_power_port), &cfg);
}

static app_core_deps_t sleeping_deps(void)
{
    app_core_deps_t deps = usual_deps();
    deps.power = &g_power;
    deps.storage = adp_storage_host_port(&g_storage);
    deps.sleep_room = &g_sleep_room;
    return deps;
}

static void set_up_sensors(void)
{
    const sensor_manager_config_t cfg = sensor_manager_config_default();
    sensor_manager_init(&g_sensors, fake_clock_port(&g_clock), NULL, &cfg);
    HAC_CHECK_EQ_INT(sensor_manager_add(&g_sensors, &g_room.port, SLOW_CYCLE_MS), HAL_OK);
}

// On a battery, the sensor measured every five minutes.
static void start_on_battery(void)
{
    make_device();
    set_up_sensors();
    adp_power_sim_init(&g_power_port, POWER_SOURCE_BATTERY, 3900u);
    set_up_power();
    HAC_CHECK_EQ_INT(adp_storage_host_init(&g_storage, NULL), HAL_OK);
    const app_core_deps_t deps = sleeping_deps();
    init_core(&deps);
}

// The chip has slept until `wake_ms` and boots: nothing its RAM held is there.
static void boot_at(uint64_t wake_ms)
{
    const float co2_ppm = g_room.co2_ppm;
    fake_clock_advance(&g_clock, wake_ms - g_clock.now_ms);
    memset(&g_core, 0xA5, sizeof(g_core));
    memset(&g_sensors, 0xA5, sizeof(g_sensors));
    memset(&g_power, 0xA5, sizeof(g_power));
    memset(&g_sleep_room, 0xA5, sizeof(g_sleep_room));
    memset(g_glass_pixels, 0xA5, sizeof(g_glass_pixels));
    fake_panel_restart(&g_panel);
    fake_room_init(&g_room, &g_clock);
    g_room.co2_ppm = co2_ppm;
    set_up_sensors();
    set_up_power();
    const app_core_deps_t deps = sleeping_deps();
    init_core(&deps);
}

static app_sleep_t step_and_ask(uint64_t *wake_ms)
{
    (void)app_core_step(&g_core);
    return app_core_prepare_sleep(&g_core, wake_ms);
}

static void on_a_battery_it_sleeps_until_its_next_step(void)
{
    start_on_battery();
    const uint64_t due = app_core_step(&g_core);
    uint64_t wake_ms = 0u;
    HAC_CHECK_EQ_INT(app_core_prepare_sleep(&g_core, &wake_ms), APP_SLEEP_READY);
    HAC_CHECK_EQ_U64(wake_ms, due);
    HAC_CHECK_EQ_U64(wake_ms, SLOW_CYCLE_MS);
    HAC_CHECK_EQ_INT(g_core.sleeps, 0);  // the one to come is not behind it
}

static void after_a_deep_sleep_it_goes_on_where_it_was(void)
{
    start_on_battery();
    uint64_t wake_ms = 0u;
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    for (uint32_t sleeps = 1u; sleeps <= 5u; ++sleeps) {
        g_room.co2_ppm += 100.0f;
        boot_at(wake_ms);
        HAC_CHECK_EQ_INT(g_core.sleeps, sleeps);
        HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
        HAC_CHECK_EQ_INT(g_room.inits, 0);
        HAC_CHECK_EQ_INT(g_room.reads, sleeps + 1u);
        // One partial refresh each, of what changed, over the picture of the boot
        // before: no trace of it is left, and nothing flashes.
        HAC_CHECK_EQ_INT(g_panel.fulls, 1);
        HAC_CHECK_EQ_INT(g_panel.partials, sleeps);
        HAC_CHECK_EQ_INT(g_panel.assumed, sleeps);
        HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
        HAC_CHECK((uint32_t)g_panel.last_partial.w * g_panel.last_partial.h <
                  FAKE_PANEL_W * FAKE_PANEL_H / 4u);
        HAC_CHECK_EQ_INT(g_told.last.partials, sleeps);
    }
    // Once a power-on, not once a boot.
    HAC_CHECK_EQ_INT(g_told.shown.calls, 1);
    HAC_CHECK_EQ_INT(g_told.over.calls, 1);
}

// Every sample to the recorder once, and none again after the boot.
static void the_recorders_watch_goes_on_too(void)
{
    start_on_battery();
    uint64_t wake_ms = 0u;
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    HAC_CHECK_EQ_INT(g_told.events, 1);
    boot_at(wake_ms - SECOND_MS);
    HAC_CHECK(app_core_step(&g_core) == wake_ms);
    HAC_CHECK_EQ_INT(g_told.events, 1);
    boot_at(wake_ms);
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_told.events, 2);
}

static void a_picture_that_need_not_change_is_left_alone(void)
{
    start_on_battery();
    uint64_t wake_ms = 0u;
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    boot_at(wake_ms);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    HAC_CHECK_EQ_INT(g_panel.flushes, 1);
    HAC_CHECK_EQ_INT(g_panel.frames, 1);  // not even drawn
    HAC_CHECK_EQ_INT(g_panel.assumed, 0);
}

// A redraw that drew what was there already leaves the glass as it is and the policy
// with a newer reading: it is that one the picture is of from then on.
static void after_a_redraw_that_changed_nothing_too(void)
{
    start_on_battery();
    uint64_t wake_ms = 0u;
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    for (unsigned i = 0u; i < 10u && g_told.ended[APP_REDRAW_ALREADY_SHOWN] == 0u; ++i) {
        boot_at(wake_ms);
        g_room.humidity_rh = 46.3f;  // half its delta off, for long; still "46 %"
        HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    }
    HAC_CHECK_EQ_INT(g_told.ended[APP_REDRAW_ALREADY_SHOWN], 1);
    HAC_CHECK_EQ_INT(g_panel.flushes, 1);
    HAC_CHECK_EQ_U64(g_core.rendered_ms, g_core.policy.kept.last_rendered.air.co2_ppm.ts_ms);

    g_room.co2_ppm += 100.0f;
    boot_at(wake_ms);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    HAC_CHECK_EQ_INT(g_panel.partials, 1);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
}

// What stops a sleep, one at a time from a device that would go to sleep; each
// leaves `wake_ms` alone and the loop going on.
static void why_it_does_not_sleep(void)
{
    const uint64_t untouched = 12345u;
    uint64_t wake_ms = untouched;

    start_on_battery();
    adp_power_sim_set(&g_power_port, POWER_SOURCE_USB, 4200u);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_ON_USB);
    adp_power_sim_set(&g_power_port, POWER_SOURCE_UNKNOWN, 0u);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_ON_USB);

    start_on_battery();
    (void)app_core_step(&g_core);
    fake_finger_tap(&g_finger, g_clock.now_ms);
    HAC_CHECK(app_core_take_input(&g_core));  // asked for and not drawn yet
    HAC_CHECK_EQ_INT(app_core_prepare_sleep(&g_core, &wake_ms), APP_SLEEP_SCREEN);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_SCREEN);
    fake_finger_tap(&g_finger, g_clock.now_ms);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    wake_ms = untouched;

    start_on_battery();
    (void)app_core_step(&g_core);
    fake_clock_advance(&g_clock,
                       SLOW_CYCLE_MS - g_clock.now_ms - APP_CORE_DEFAULT_SHORTEST_SLEEP_MS + 1u);
    HAC_CHECK_EQ_INT(app_core_prepare_sleep(&g_core, &wake_ms), APP_SLEEP_TOO_SOON);
    g_clock.now_ms -= 1u;
    HAC_CHECK_EQ_INT(app_core_prepare_sleep(&g_core, &wake_ms), APP_SLEEP_READY);
    wake_ms = untouched;

    start_on_battery();
    g_room.ready_in_ms = 30u * SECOND_MS;  // longer than the shortest sleep
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_MEASURING);
    fake_clock_advance(&g_clock, 30u * SECOND_MS);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    HAC_CHECK_EQ_INT(g_room.reads, 1);
    wake_ms = untouched;

    start();  // a composition with nowhere to keep anything
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_NO_ROOM);
    HAC_CHECK_EQ_U64(wake_ms, untouched);
}

static hal_status_t broken_retained_set(port_storage_t *self, const void *data, size_t size)
{
    (void)self;
    (void)data;
    (void)size;
    return HAL_ERR_IO;
}

static void a_state_that_was_not_stored_is_a_night_awake(void)
{
    start_on_battery();
    g_storage.port.retained_set = broken_retained_set;
    g_room.periodic = true;
    g_room.ready_in_ms = 30u * SECOND_MS;
    uint64_t wake_ms = 0u;
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_NOT_STORED);
    HAC_CHECK_EQ_U64(wake_ms, 0u);
    // The measurement that suspend() ended is asked for again when it was due.
    run_until(MINUTE_MS + 2u * SECOND_MS);
    HAC_CHECK_EQ_INT(g_room.reads, 1);
    run_until(3u * SLOW_CYCLE_MS + MINUTE_MS);
    HAC_CHECK_EQ_INT(g_room.reads, 4);
    HAC_CHECK_EQ_INT(g_room.inits, 1);
    HAC_CHECK_EQ_INT(g_told.failed_events, 0);
}

// Its session would be cut, and its will published, at every sleep.
static void a_reporter_keeps_it_awake(void)
{
    start_on_battery();
    adp_net_sim_t net;
    loopback_broker_t broker;
    adp_telemetry_loopback_t client;
    mqtt_topics_t topics;
    reporter_t reporter;
    adp_net_sim_init(&net, fake_clock_port(&g_clock));
    loopback_broker_init(&broker, fake_clock_port(&g_clock));
    HAC_CHECK_EQ_INT(adp_telemetry_loopback_init(&client, &broker), HAL_OK);
    HAC_CHECK_EQ_INT(mqtt_topics_init(&topics, "homeair", "t", MQTT_DISCOVERY_PREFIX_DEFAULT),
                     HAL_OK);
    reporter_deps_t rdeps = {.telemetry = adp_telemetry_loopback_port(&client),
                             .net = adp_net_sim_port(&net),
                             .topics = &topics};
    rdeps.discovery.device.name = "T";
    rdeps.discovery.caps = SENS_CAP_CO2;
    const reporter_config_t rcfg = reporter_config_default();
    HAC_CHECK_EQ_INT(reporter_init(&reporter, &rdeps, &rcfg), HAL_OK);
    app_core_deps_t deps = sleeping_deps();
    deps.reporter = &reporter;
    init_core(&deps);
    uint64_t wake_ms = 0u;
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_NETWORK);
}

// A redraw that failed before the sleep is tried again after it, full, at the time
// the backoff gave it and not at a wake before; and the backoff goes on doubling.
static void a_failed_redraw_is_tried_again_after_the_sleep(void)
{
    start_on_battery();
    (void)app_core_step(&g_core);
    g_room.co2_ppm += 100.0f;
    fake_clock_advance(&g_clock, SLOW_CYCLE_MS - g_clock.now_ms);
    g_panel.failures_left = 7u;  // the sixth is followed by a wait of 32 s
    uint64_t wake_ms = 0u;
    app_sleep_t sleep = APP_SLEEP_TOO_SOON;
    for (unsigned i = 0u; i < 6u; ++i) {
        const uint64_t due = app_core_step(&g_core);
        sleep = app_core_prepare_sleep(&g_core, &wake_ms);
        if (sleep == APP_SLEEP_TOO_SOON) {
            fake_clock_advance(&g_clock, due - g_clock.now_ms);
        }
    }
    HAC_CHECK_EQ_INT(sleep, APP_SLEEP_READY);
    HAC_CHECK_EQ_INT(g_told.last.failures, 6);
    HAC_CHECK_EQ_U64(wake_ms, g_clock.now_ms + 32u * SECOND_MS);

    const uint32_t flushes = g_panel.flushes;
    boot_at(wake_ms - SECOND_MS);
    HAC_CHECK_EQ_U64(app_core_step(&g_core), wake_ms);
    HAC_CHECK_EQ_INT(g_panel.flushes, flushes);

    fake_clock_advance(&g_clock, SECOND_MS);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    HAC_CHECK_EQ_INT(g_told.last.failures, 7);
    HAC_CHECK_EQ_U64(wake_ms, g_clock.now_ms + MINUTE_MS);

    boot_at(wake_ms);
    const uint32_t fulls = g_panel.fulls;
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_panel.fulls, fulls + 1u);
    HAC_CHECK_EQ_INT(g_told.last.result, APP_REDRAW_SHOWN);
    HAC_CHECK_EQ_INT(g_told.last.failures, 0);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
}

static void check_it_started_from_nothing(void)
{
    HAC_CHECK_EQ_INT(g_core.sleeps, 0);
    const uint32_t fulls = g_panel.fulls;
    memset(&g_told, 0, sizeof(g_told));
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_panel.fulls, fulls + 1u);
    HAC_CHECK_EQ_INT(g_room.inits, 1);
    HAC_CHECK_EQ_INT(g_told.shown.calls, 1);
    HAC_CHECK_EQ_INT(g_told.over.calls, 1);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
}

// Whatever the retained memory holds, the device comes up, and as from a power-on.
static void without_a_block_to_believe_it_starts_from_nothing(void)
{
    uint64_t wake_ms = 0u;
    start_on_battery();
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    adp_storage_host_lose_retained(&g_storage);  // a reset that is no wake
    boot_at(wake_ms);
    check_it_started_from_nothing();

    start_on_battery();
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    g_storage.retained[sizeof(persisted_state_t) / 2u] ^= 1u;
    boot_at(wake_ms);
    check_it_started_from_nothing();

    start_on_battery();
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    g_clock.now_ms = 0u;  // the clock did not live through it
    boot_at(SECOND_MS);
    check_it_started_from_nothing();
}

static void every_reason_has_a_name(void)
{
    for (int i = (int)APP_SLEEP_READY; i <= (int)APP_SLEEP_NOT_STORED; ++i) {
        const char *name = app_sleep_name((app_sleep_t)i);
        HAC_CHECK(name != NULL && name[0] != '?');
        for (int j = 0; j < i; ++j) {
            HAC_CHECK(strcmp(name, app_sleep_name((app_sleep_t)j)) != 0);
        }
    }
    HAC_CHECK(app_sleep_name((app_sleep_t)99)[0] == '?');
}

int main(void)
{
    HAC_RUN(the_first_frame_calls_both_hooks_once_it_is_on_the_glass);
    HAC_RUN(a_frame_that_never_reaches_the_glass_is_not_reported_shown);
    HAC_RUN(a_display_without_a_framebuffer_is_a_failed_redraw);
    HAC_RUN(a_reading_past_its_delta_flushes_what_changed_and_no_more);
    HAC_RUN(a_redraw_that_changes_nothing_is_done_at_once);
    HAC_RUN(a_tap_after_such_a_redraw_is_answered_at_once);
    HAC_RUN(after_a_failed_partial_refresh_the_next_one_is_full);
    HAC_RUN(a_deferred_full_refresh_is_told_once);
    HAC_RUN(a_milestone_is_tried_past_the_backoff_and_drops_what_was_touched);
    HAC_RUN(a_tap_from_before_a_refusal_does_not_dismiss_it);
    HAC_RUN(every_sample_and_failure_reaches_the_recorder_once);
    HAC_RUN(a_value_is_fresh_however_long_its_reading_took);
    HAC_RUN(a_value_that_is_not_replaced_goes_stale);
    HAC_RUN(the_diagnostics_screen_is_looked_at_and_goes_home_by_itself);
    HAC_RUN(the_compositions_work_runs_at_the_times_it_names);
    HAC_RUN(with_nothing_to_do_it_steps_for_the_sensors_alone);
    HAC_RUN(the_power_ports_answer_is_on_the_reading);
    HAC_RUN(the_link_reaches_the_screen_once_it_has_held);
    HAC_RUN(the_reporter_and_the_link_step_at_their_own_times);
    HAC_RUN(without_a_reporter_there_is_no_link_to_show);
    HAC_RUN(it_runs_with_nothing_but_what_it_requires);
    HAC_RUN(init_refuses_what_it_cannot_run_with);

    HAC_RUN(on_a_battery_it_sleeps_until_its_next_step);
    HAC_RUN(after_a_deep_sleep_it_goes_on_where_it_was);
    HAC_RUN(the_recorders_watch_goes_on_too);
    HAC_RUN(a_picture_that_need_not_change_is_left_alone);
    HAC_RUN(after_a_redraw_that_changed_nothing_too);
    HAC_RUN(why_it_does_not_sleep);
    HAC_RUN(a_state_that_was_not_stored_is_a_night_awake);
    HAC_RUN(a_reporter_keeps_it_awake);
    HAC_RUN(a_failed_redraw_is_tried_again_after_the_sleep);
    HAC_RUN(without_a_block_to_believe_it_starts_from_nothing);
    HAC_RUN(every_reason_has_a_name);
    return hac_test_summary();
}
