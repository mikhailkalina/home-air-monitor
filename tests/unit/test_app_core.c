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
// (docs/adr/0051-what-survives-a-deep-sleep.md), and about what a battery changes in a
// step (docs/adr/0052-the-battery-policy.md); whole days of both are
// scenario/test_deep_sleep.c's and test_battery_day.c's. What a FreeRTOS task adds around the loop
// is unit/test_event_loop.c's.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "adp_flash_host.h"
#include "adp_net_sim.h"
#include "adp_power_sim.h"
#include "adp_storage_host.h"
#include "adp_telemetry_loopback.h"
#include "app/app_core.h"
#include "app/battery_gauge.h"
#include "app/duty_cycle.h"
#include "app/link_hold.h"
#include "app/persisted_state.h"
#include "app/power_policy.h"
#include "app/power_status.h"
#include "app/screen_controller.h"
#include "app/update_policy.h"
#include "domain/civil_time.h"
#include "domain/firmware.h"
#include "domain/measurement.h"
#include "fake_clock.h"
#include "fake_device.h"
#include "hac_test.h"
#include "history/history.h"
#include "port_net.h"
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
static diag_device_state_t g_touch;  // what the composition says of the controller
static usb_link_t g_usb;             // ... of the USB cable's other end
static card_facts_t g_card;          // ... of the card
static recorder_state_t g_recorder;  // ... and of the recording onto it

// Only a device that sleeps has these.
static adp_power_sim_t g_power_port;
static power_status_t g_power;
static adp_storage_host_t g_storage;
static persisted_state_t g_sleep_room;

// Only a device that keeps a history has these.
#define WALL_MS 1790000000000u  // some time in 2026
#define HISTORY_SECTORS 4u
static uint8_t g_flash_bytes[HISTORY_SECTORS * ADP_FLASH_HOST_SECTOR_BYTES];
static adp_flash_host_t g_flash;
static history_t g_history;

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
    uint32_t choices;  // at the menu, and the last of them
    look_item_t item;
    uint8_t option;
    hal_status_t choice_stored;
    uint32_t events;
    uint32_t failed_events;
    uint32_t links;
    link_status_t link;
    uint64_t link_at_ms;
    uint32_t states;
    float state_co2_ppm;  // what the last one carried
    uint64_t online_at_ms;
    uint32_t modes;  // how often it changed, to which, and what the cell read then
    power_mode_t mode;
    float mode_mv;
    uint32_t histories;  // how often its flash answered otherwise, and what then
    hal_status_t history;
    uint32_t paced[POWER_EXTRA_LOOK + 1];
    uint64_t paced_at_ms;
    uint64_t work_due_ms;
    uint32_t works;
    uint32_t card_asks;  // on the card's page, and what the last one asked
    card_work_t card_work;
    uint32_t setups;  // how often the network's setup was opened or closed, and what it is now
    bool setup_open;
    uint32_t flushes_at_setup;
    uint32_t installs;  // how often a firmware was to be installed, and which the last time
    firmware_offer_t offer;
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

static void look_chosen(void *ctx, look_item_t item, uint8_t option, hal_status_t stored)
{
    (void)ctx;
    g_told.choices++;
    g_told.item = item;
    g_told.option = option;
    g_told.choice_stored = stored;
}

static void reported(void *ctx, const reporter_t *r, const reporter_note_t *note, uint64_t now_ms)
{
    (void)ctx;
    (void)r;
    g_told.online_at_ms = note->session_started ? now_ms : g_told.online_at_ms;
    if (note->state_published) {
        g_told.states++;
        g_told.state_co2_ppm = g_core.reading.air.co2_ppm.value;
    }
}

static void mode_changed(void *ctx, power_mode_t mode, const measurement_f32_t *battery_mv,
                         uint64_t now_ms)
{
    (void)ctx;
    HAC_CHECK_EQ_U64(now_ms, g_clock.now_ms);
    g_told.modes++;
    g_told.mode = mode;
    g_told.mode_mv = battery_mv->value;
}

static void paced(void *ctx, const duty_cycle_note_t *note, uint64_t now_ms)
{
    (void)ctx;
    g_told.paced[note->extra]++;
    g_told.paced_at_ms = now_ms;
}

static void history_status(void *ctx, hal_status_t status, const history_log_kept_t *end,
                           uint64_t now_ms)
{
    (void)ctx;
    HAC_CHECK(end == &g_history.log.end);
    HAC_CHECK_EQ_U64(now_ms, g_clock.now_ms);
    g_told.histories++;
    g_told.history = status;
}

static void link_changed(void *ctx, link_status_t shown, uint32_t changes, uint64_t now_ms)
{
    (void)ctx;
    g_told.links++;
    g_told.link = shown;
    g_told.link_at_ms = now_ms;
    HAC_CHECK_EQ_INT(changes, g_told.links);
}

static void redraw_begins(void *ctx, const update_decision_t *d, uint32_t partials, bool unreported,
                          uint64_t now_ms)
{
    (void)ctx;
    (void)partials;
    (void)unreported;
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
    .look_chosen = look_chosen,
    .reported = reported,
    .mode_changed = mode_changed,
    .paced = paced,
    .history_status = history_status,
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

static void facts(void *ctx, screen_inputs_t *in)
{
    (void)ctx;
    in->touch.state = g_touch;
    in->usb = g_usb;
    in->card = g_card;
    in->recorder = (screen_recorder_t){.present = true, .state = g_recorder};
}

static void ask_of_the_card(void *ctx, card_work_t work)
{
    HAC_CHECK(ctx == &g_panel);
    g_told.card_asks++;
    g_told.card_work = work;
    g_card.work = work;
}

static void network_setup(void *ctx, bool open)
{
    HAC_CHECK(ctx == &g_panel);
    g_told.setups++;
    g_told.setup_open = open;
    g_told.flushes_at_setup = g_panel.flushes;
}

static bool g_can_install;  // what the composition answers

static bool firmware_install(void *ctx, const firmware_offer_t *offer)
{
    HAC_CHECK(ctx == &g_panel);
    g_told.installs++;
    g_told.offer = *offer;
    return g_can_install;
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
    g_touch = DIAG_DEVICE_RUNNING;  // or the home screen answers no tap
    g_usb = USB_LINK_NONE;
    g_card = (card_facts_t){0};
    g_recorder = RECORDER_WAITING;
    g_can_install = true;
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
                .facts = facts,
                .card = ask_of_the_card,
                .network_setup = network_setup,
                .firmware_install = firmware_install,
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

// A tap at `at`, and the steps until the panel has done what it asks.
static void tap_and_look(finger_at_t at)
{
    fake_finger_tap(&g_finger, at, g_clock.now_ms);
    (void)app_core_step(&g_core);
}

// Through the menu, as a person goes.
static void go_to_the_diagnostics(void)
{
    tap_and_look(on_the_corner());
    fake_clock_advance(&g_clock, SECOND_MS);  // for the finger, which was down before its lift
    tap_and_look(on_diagnostics());
}

static void go_to_the_look(void)
{
    tap_and_look(on_the_corner());
    fake_clock_advance(&g_clock, SECOND_MS);
    tap_and_look(on_the_look());
    fake_clock_advance(&g_clock, SECOND_MS);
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
// the bar has no time to move. Leaves the core some minutes after it.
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
    fake_finger_tap(&g_finger, on_the_corner(), lifted_ms);
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_panel.fulls, 2);
    HAC_CHECK_EQ_U64(g_panel.flush_ms[1], lifted_ms);
    HAC_CHECK_EQ_INT(g_told.taps, 1);
    HAC_CHECK_EQ_INT(g_told.tapped_to, SCREEN_MENU);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_core.screens), SCREEN_MENU);
    HAC_CHECK(g_told.last.screen.screen_changed);
    HAC_CHECK_EQ_INT(g_told.last.screen.by, SCREEN_BY_TAP);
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

    fake_finger_tap(&g_finger, on_the_corner(), g_clock.now_ms);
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
    fake_finger_tap(&g_finger, on_the_corner(), g_clock.now_ms);
    p.stage = FIRMWARE_UPDATE_REFUSED;
    app_core_firmware_update(&g_core, &p);
    run_until(g_clock.now_ms + SECOND_MS);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_core.screens), SCREEN_FIRMWARE_UPDATE);

    fake_finger_tap(&g_finger, on_the_corner(), g_clock.now_ms);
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
    go_to_the_diagnostics();
    const uint64_t tapped_ms = g_core.screens.last_touch_ms;
    const uint32_t steps = g_steps;
    run_until(tapped_ms + SCREEN_CONTROLLER_DEFAULT_DIAGNOSTICS_TIMEOUT_MS - 1u);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_core.screens), SCREEN_DIAGNOSTICS);
    HAC_CHECK(g_steps - steps >=
              (SCREEN_CONTROLLER_DEFAULT_DIAGNOSTICS_TIMEOUT_MS - FAKE_PANEL_FULL_MS) /
                  SCREEN_CONTROLLER_LOOK_MS);
    run_until(tapped_ms + SCREEN_CONTROLLER_DEFAULT_DIAGNOSTICS_TIMEOUT_MS + SECOND_MS);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_core.screens), SCREEN_HOME);
    HAC_CHECK(g_told.last.screen.screen_changed);
    HAC_CHECK_EQ_INT(g_told.last.screen.by, SCREEN_BY_TIMEOUT);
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
    deps.discovery.device.sw_version = "v0.6.1";
    deps.discovery.takes_firmware = true;
    deps.discovery.caps = g_room.port.caps;
    deps.discovery.has_rssi = true;
    const reporter_config_t cfg = reporter_config_default();
    HAC_CHECK_EQ_INT(reporter_init(&g_reporter, &deps, &cfg), HAL_OK);
}

// As the composition does on USB, where the reporter only watches the network.
static void join(void)
{
    port_net_t *net = adp_net_sim_port(&g_net);
    HAC_CHECK_EQ_INT(net->up(net), HAL_OK);
}

static net_state_t network(void)
{
    const port_net_t *net = adp_net_sim_port(&g_net);
    return net->state(net);
}

static void the_link_reaches_the_screen_once_it_has_held(void)
{
    make_device();
    make_reporter();
    join();
    app_core_deps_t deps = usual_deps();
    deps.reporter = &g_reporter;
    init_core(&deps);

    run_until(30u * SECOND_MS);
    HAC_CHECK(g_told.states > 0u);
    HAC_CHECK_EQ_INT(g_core.reading.link, LINK_UNKNOWN);  // a place, nothing known yet
    HAC_CHECK_EQ_INT(g_core.reading.wifi_rssi_dbm, ADP_NET_SIM_DEFAULT_RSSI_DBM);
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
    join();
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

    // Room for the state, and nowhere to keep it.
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

// On a battery, the sensor measured every five minutes and, having no look, not in between. No
// button has been pressed: nothing listens for a touch.
static void start_on_battery(void)
{
    make_device();
    g_touch = DIAG_DEVICE_NONE;
    set_up_sensors();
    adp_power_sim_init(&g_power_port, POWER_SOURCE_BATTERY, 3900u);
    set_up_power();
    HAC_CHECK_EQ_INT(adp_storage_host_init(&g_storage, NULL), HAL_OK);
    const app_core_deps_t deps = sleeping_deps();
    init_core(&deps);
}

// The chip has slept until `wake_ms` and boots: nothing its RAM held is there.
static void boot_with(const app_core_deps_t *deps, uint64_t wake_ms)
{
    const float co2_ppm = g_room.co2_ppm;
    const float temperature_c = g_room.temperature_c;
    const bool asleep = g_room.asleep;  // the sensor's own, whatever the chip forgets
    fake_clock_advance(&g_clock, wake_ms - g_clock.now_ms);
    memset(&g_core, 0xA5, sizeof(g_core));
    memset(&g_sensors, 0xA5, sizeof(g_sensors));
    memset(&g_power, 0xA5, sizeof(g_power));
    memset(&g_sleep_room, 0xA5, sizeof(g_sleep_room));
    memset(g_glass_pixels, 0xA5, sizeof(g_glass_pixels));
    fake_panel_restart(&g_panel);
    fake_room_init(&g_room, &g_clock);
    g_room.co2_ppm = co2_ppm;
    g_room.temperature_c = temperature_c;
    g_room.asleep = asleep;
    set_up_sensors();
    set_up_power();
    init_core(deps);
}

static void boot_at(uint64_t wake_ms)
{
    const app_core_deps_t deps = sleeping_deps();
    boot_with(&deps, wake_ms);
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
    g_touch = DIAG_DEVICE_RUNNING;
    (void)app_core_step(&g_core);
    fake_finger_tap(&g_finger, on_the_corner(), g_clock.now_ms);
    HAC_CHECK(app_core_take_input(&g_core));  // asked for and not drawn yet
    HAC_CHECK_EQ_INT(app_core_prepare_sleep(&g_core, &wake_ms), APP_SLEEP_SCREEN);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_SCREEN);
    fake_clock_advance(&g_clock, SECOND_MS);
    tap_and_look(on_the_corner());  // and closed again, but only just
    HAC_CHECK_EQ_INT(app_core_prepare_sleep(&g_core, &wake_ms), APP_SLEEP_SCREEN);
    fake_clock_advance(&g_clock, APP_CORE_AFTER_A_PERSON_MS);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_TOUCH_SHOWN);
    HAC_CHECK_EQ_U64(wake_ms, untouched);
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

// A redraw that failed before the sleep is tried again after it, full, at the time
// the backoff gave it and not at a wake before; and the backoff goes on doubling.
static void a_failed_redraw_is_tried_again_after_the_sleep(void)
{
    start_on_battery();
    (void)app_core_step(&g_core);
    g_room.temperature_c += 1.0f;  // which asks for no measurement a minute later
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
    HAC_CHECK_EQ_U64(wake_ms, g_clock.now_ms + 64u * SECOND_MS);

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

// --- the battery's pace (docs/adr/0052-the-battery-policy.md) -------------------------

// Whole days of it are scenario/test_battery_day.c's; here is what the core's step does.
static void start_reporting_on_battery(void)
{
    start_on_battery();
    make_reporter();
    app_core_deps_t deps = sleeping_deps();
    deps.reporter = &g_reporter;
    init_core(&deps);
}

// Steps at each deadline until it may sleep; the time it was awake.
static uint64_t awake_until_it_may_sleep(uint64_t *wake_ms)
{
    const uint64_t from_ms = g_clock.now_ms;
    for (unsigned i = 0u; i < 1000u; ++i) {
        const uint64_t due = app_core_step(&g_core);
        if (app_core_prepare_sleep(&g_core, wake_ms) == APP_SLEEP_READY) {
            return g_clock.now_ms - from_ms;
        }
        if (due > g_clock.now_ms) {
            // The network's own changes wake the board's loop: here, every 50 ms.
            const uint64_t wait_ms = due - g_clock.now_ms;
            fake_clock_advance(&g_clock, (wait_ms < 50u) ? wait_ms : 50u);
        }
    }
    HAC_CHECK(!"it never went to sleep");
    return UINT64_MAX;
}

// The panel and the radio each take the most the cell gives: one after the other. And
// a session is not cut by a sleep, nor its will published.
static void it_shows_then_reports_then_sleeps(void)
{
    start_reporting_on_battery();
    uint64_t wake_ms = 0u;
    HAC_CHECK_EQ_INT(network(), NET_DOWN);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_NETWORK);
    HAC_CHECK_EQ_INT(g_panel.fulls, 1);
    HAC_CHECK_EQ_INT(g_told.states, 0);
    HAC_CHECK_EQ_INT(network(), NET_CONNECTING);
    // Drawn before the first report: a link not known yet, and not a device without one.
    HAC_CHECK_EQ_INT(g_core.policy.kept.last_rendered.link, LINK_UNKNOWN);

    HAC_CHECK(awake_until_it_may_sleep(&wake_ms) < 30u * SECOND_MS);
    HAC_CHECK_EQ_INT(g_told.states, 1);
    HAC_CHECK_EQ_INT(network(), NET_DOWN);
    HAC_CHECK_EQ_INT(g_broker.wills_published, 0);
    // How the report went is on the glass at once: there is no minute to hold it for.
    HAC_CHECK_EQ_INT(g_told.link, LINK_SENT);
    HAC_CHECK_EQ_INT(g_panel.flushes, 2);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
    HAC_CHECK_EQ_U64(wake_ms, SLOW_CYCLE_MS);
}

// boot_at() of a device that reports.
static void boot_reporting_at(uint64_t wake_ms)
{
    memset(&g_reporter, 0xA5, sizeof(g_reporter));
    make_reporter();
    app_core_deps_t deps = sleeping_deps();
    deps.reporter = &g_reporter;
    boot_with(&deps, wake_ms);
    g_told.links = 0u;  // counted from the boot
}

// The last report's outcome goes with it through a sleep, and so does what
// that report said: a wake that finds nothing new draws and sends nothing.
static void a_quiet_wake_draws_and_reports_nothing(void)
{
    start_reporting_on_battery();
    uint64_t wake_ms = 0u;
    (void)awake_until_it_may_sleep(&wake_ms);
    const uint32_t flushes = g_panel.flushes;
    boot_reporting_at(wake_ms);
    HAC_CHECK_EQ_INT(g_core.reading.link, LINK_SENT);
    HAC_CHECK_EQ_INT(g_core.reading.wifi_rssi_dbm, ADP_NET_SIM_DEFAULT_RSSI_DBM);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    HAC_CHECK_EQ_INT(g_core.reading.link, LINK_SENT);
    HAC_CHECK_EQ_INT(g_core.reading.wifi_rssi_dbm, ADP_NET_SIM_DEFAULT_RSSI_DBM);
    HAC_CHECK_EQ_INT(g_panel.flushes, flushes);
    HAC_CHECK_EQ_INT(g_told.states, 1);
    HAC_CHECK_EQ_INT(g_told.links, 0);
}

static void how_a_report_failed_is_on_the_glass_before_the_sleep(void)
{
    start_reporting_on_battery();
    uint64_t wake_ms = 0u;
    (void)awake_until_it_may_sleep(&wake_ms);
    const uint32_t flushes = g_panel.flushes;
    adp_net_sim_set_link(&g_net, false);
    fake_clock_advance(&g_clock, wake_ms - g_clock.now_ms);
    g_room.co2_ppm += 200.0f;
    HAC_CHECK(awake_until_it_may_sleep(&wake_ms) >= REPORT_BATTERY_TIMEOUT_MS);
    HAC_CHECK_EQ_INT(g_told.link, LINK_NO_WIFI);
    HAC_CHECK_EQ_INT(g_told.states, 1);
    HAC_CHECK_EQ_INT(g_panel.flushes, flushes + 2u);  // the reading, and then the outcome
    HAC_CHECK_EQ_INT(g_core.policy.kept.last_rendered.link, LINK_NO_WIFI);
}

// The heartbeat is due and what is on the glass has gone stale; but the reading that
// changes both is five seconds away.
static void a_wake_shows_and_reports_what_it_measured(void)
{
    start_reporting_on_battery();
    uint64_t wake_ms = 0u;
    (void)awake_until_it_may_sleep(&wake_ms);
    const uint32_t flushes = g_panel.flushes;

    fake_clock_advance(&g_clock, HOUR_MS);
    const uint64_t woke_ms = g_clock.now_ms;
    g_room.co2_ppm += 200.0f;
    g_room.ready_in_ms = 5u * SECOND_MS;
    HAC_CHECK_EQ_U64(app_core_step(&g_core), woke_ms + 5u * SECOND_MS);
    fake_clock_advance(&g_clock, 4u * SECOND_MS);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_TOO_SOON);
    HAC_CHECK_EQ_INT(g_panel.flushes, flushes);
    HAC_CHECK_EQ_INT(network(), NET_DOWN);

    fake_clock_advance(&g_clock, SECOND_MS);
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK_EQ_INT(g_panel.flushes, flushes + 1u);
    HAC_CHECK_EQ_INT(g_told.states, 2);
    HAC_CHECK_EQ_F32(g_told.state_co2_ppm, 820.0f, 0.01f);
}

// The other sensor fell due while the first was being read: it is waited for too.
static void it_waits_for_every_sensor_that_is_due(void)
{
    static fake_room_t other;
    start_reporting_on_battery();
    uint64_t wake_ms = 0u;
    (void)awake_until_it_may_sleep(&wake_ms);
    fake_room_init(&other, &g_clock);
    other.port.id = g_room.port.id + 1u;
    HAC_CHECK_EQ_INT(sensor_manager_add(&g_sensors, &other.port, SLOW_CYCLE_MS), HAL_OK);
    (void)sensor_manager_poll(&g_sensors, &g_core.reading.air);

    fake_clock_advance(&g_clock, HOUR_MS);
    other.read_takes_ms = 200u;
    sensor_manager_move_next(&g_sensors, other.port.id, g_clock.now_ms);
    sensor_manager_move_next(&g_sensors, g_room.port.id, g_clock.now_ms + 50u);
    g_room.co2_ppm += 200.0f;
    const uint64_t due_ms = app_core_step(&g_core);
    HAC_CHECK_EQ_U64(due_ms, g_clock.now_ms);  // at once
    HAC_CHECK_EQ_INT(network(), NET_DOWN);
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK_EQ_INT(g_told.states, 2);
    HAC_CHECK_EQ_F32(g_told.state_co2_ppm, 820.0f, 0.01f);
}

// Who taps the screen, and an update from the card, are answered there and then.
static void somebody_waiting_does_not_wait_for_a_reading(void)
{
    start_on_battery();
    g_touch = DIAG_DEVICE_RUNNING;
    (void)app_core_step(&g_core);
    fake_clock_advance(&g_clock, SLOW_CYCLE_MS - g_clock.now_ms);
    g_room.ready_in_ms = 5u * SECOND_MS;
    (void)app_core_step(&g_core);
    const uint32_t flushes = g_panel.flushes;
    fake_finger_tap(&g_finger, on_the_corner(), g_clock.now_ms);
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_told.tapped_to, SCREEN_MENU);
    HAC_CHECK_EQ_INT(g_panel.flushes, flushes + 1u);

    start_on_battery();
    (void)app_core_step(&g_core);
    fake_clock_advance(&g_clock, SLOW_CYCLE_MS - g_clock.now_ms);
    g_room.ready_in_ms = 5u * SECOND_MS;
    (void)app_core_step(&g_core);
    const firmware_update_progress_t p = {.stage = FIRMWARE_UPDATE_CHECKING, .total_bytes = 1u};
    app_core_firmware_update(&g_core, &p);
    const uint32_t fulls = g_panel.fulls;
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_panel.fulls, fulls + 1u);
}

// A measurement that begins meanwhile holds no report up: the radio is on.
static void a_report_under_way_goes_on_through_a_measurement(void)
{
    start_reporting_on_battery();
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(network(), NET_CONNECTING);
    g_room.ready_in_ms = 9u * SECOND_MS;
    sensor_manager_measure_now(&g_sensors, g_room.port.id);
    const uint64_t began_ms = g_clock.now_ms;
    while (g_clock.now_ms < began_ms + 8u * SECOND_MS) {
        (void)app_core_step(&g_core);
        fake_clock_advance(&g_clock, 50u);
    }
    HAC_CHECK_EQ_INT(g_room.reads, 1);
    HAC_CHECK_EQ_INT(g_told.states, 1);
    HAC_CHECK_EQ_INT(network(), NET_DOWN);
}

static void co2_on_the_move_is_measured_again_and_told(void)
{
    start_on_battery();
    uint64_t wake_ms = 0u;
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    g_room.co2_ppm += 150.0f;
    boot_at(wake_ms);
    HAC_CHECK_EQ_U64(app_core_step(&g_core), SLOW_CYCLE_MS + MINUTE_MS);  // awake or not
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    HAC_CHECK_EQ_U64(wake_ms, SLOW_CYCLE_MS + MINUTE_MS);
    HAC_CHECK_EQ_INT(g_told.paced[POWER_EXTRA_MEASUREMENT], 0);
    boot_at(wake_ms);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    HAC_CHECK_EQ_INT(g_told.paced[POWER_EXTRA_MEASUREMENT], 1);
    HAC_CHECK_EQ_U64(g_told.paced_at_ms, SLOW_CYCLE_MS + MINUTE_MS);
    HAC_CHECK_EQ_INT(g_room.reads, 3);
}

// --- a report follows a CO2 measurement ---

#define HELD_AT_MS (100u * SECOND_MS)  // something to report, too soon after the first report
#define FREE_AT_MS (260u * SECOND_MS)  // the least between two reports is over

// The first report is out, and the room is warmer since: that is shown, and to be reported
// four minutes after the first. The next measurement is at SLOW_CYCLE_MS.
static void start_with_a_report_held(void)
{
    start_reporting_on_battery();
    uint64_t wake_ms = 0u;
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK_EQ_INT(g_told.states, 1);
    fake_clock_advance(&g_clock, HELD_AT_MS - g_clock.now_ms);
    g_room.temperature_c += 1.0f;
    sensor_manager_measure_now(&g_sensors, g_room.port.id);
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK_EQ_INT(g_told.states, 1);
    HAC_CHECK_EQ_U64(wake_ms, SLOW_CYCLE_MS);
}

// A wake or a person between two measurements starts no report: it goes out with the next.
static void a_report_waits_for_the_next_co2_measurement(void)
{
    start_with_a_report_held();
    uint64_t wake_ms = 0u;
    boot_reporting_at(FREE_AT_MS);  // as for a look
    // Until then, and not again and again.
    HAC_CHECK_EQ_U64(app_core_step(&g_core), SLOW_CYCLE_MS);
    HAC_CHECK_EQ_INT(network(), NET_DOWN);
    HAC_CHECK_EQ_INT(app_core_prepare_sleep(&g_core, &wake_ms), APP_SLEEP_READY);
    HAC_CHECK_EQ_U64(wake_ms, SLOW_CYCLE_MS);

    boot_reporting_at(wake_ms);
    g_room.co2_ppm = 700.0f;
    g_room.ready_in_ms = 5u * SECOND_MS;
    HAC_CHECK(awake_until_it_may_sleep(&wake_ms) < 30u * SECOND_MS);
    HAC_CHECK_EQ_INT(g_told.states, 2);
    HAC_CHECK_EQ_F32(g_told.state_co2_ppm, 700.0f, 0.01f);
}

// A failed one is tried again with a measurement as well.
static void so_does_the_next_try_after_a_failure(void)
{
    start_on_battery();
    make_reporter();
    adp_net_sim_set_link(&g_net, false);
    app_core_deps_t deps = sleeping_deps();
    deps.reporter = &g_reporter;
    init_core(&deps);
    uint64_t wake_ms = 0u;
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK_EQ_INT(g_told.link, LINK_NO_WIFI);

    fake_clock_advance(&g_clock, SLOW_CYCLE_MS - g_clock.now_ms);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);  // sooner than the next try
    boot_reporting_at(REPORT_BATTERY_TIMEOUT_MS + REPORT_BATTERY_RETRY_FIRST_MS + SECOND_MS);
    HAC_CHECK_EQ_U64(app_core_step(&g_core), 2u * SLOW_CYCLE_MS);
    HAC_CHECK_EQ_INT(network(), NET_DOWN);
    boot_reporting_at(2u * SLOW_CYCLE_MS);
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK_EQ_INT(g_told.states, 1);
}

// What will not come is not waited for.
static void with_a_co2_sensor_that_fails_a_report_waits_for_nothing(void)
{
    start_with_a_report_held();
    uint64_t wake_ms = 0u;
    g_room.failing = true;
    fake_clock_advance(&g_clock, 200u * SECOND_MS - g_clock.now_ms);
    sensor_manager_measure_now(&g_sensors, g_room.port.id);
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK_EQ_INT(g_told.states, 1);  // the least between two reports holds
    fake_clock_advance(&g_clock, FREE_AT_MS - g_clock.now_ms);
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK_EQ_INT(g_told.states, 2);
    HAC_CHECK(g_told.online_at_ms < SLOW_CYCLE_MS);
}

// Until the first report Home Assistant expires what it has within minutes.
static void the_first_report_on_a_battery_does_not_wait(void)
{
    start_reporting_on_battery();
    adp_power_sim_set(&g_power_port, POWER_SOURCE_USB, 3900u);
    join();
    run_until(HELD_AT_MS);
    HAC_CHECK_EQ_INT(g_room.reads, 1);
    const uint32_t states = g_told.states;
    HAC_CHECK(states > 0u);
    adp_power_sim_set(&g_power_port, POWER_SOURCE_BATTERY, 3900u);
    uint64_t wake_ms = 0u;
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK_EQ_INT(g_told.states, states + 1u);
    HAC_CHECK_EQ_INT(g_room.reads, 1);
}

// --- numbers that are newer than the last report (docs/adr/0057) ---

// What the glass says of the last report: that the numbers beside it are newer.
static bool dots_on_the_glass(void)
{
    const air_reading_t *drawn = &g_core.policy.kept.last_rendered;
    return drawn->link == LINK_SENT && drawn->unreported;
}

// A redraw that no report follows says so, on through the sleep, and the report that
// comes in the end takes it off again.
static void numbers_newer_than_the_last_report_say_so_until_the_next(void)
{
    start_with_a_report_held();
    HAC_CHECK(dots_on_the_glass());
    const uint32_t flushes = g_panel.flushes;
    uint64_t wake_ms = 0u;
    boot_reporting_at(FREE_AT_MS);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    HAC_CHECK(dots_on_the_glass());
    HAC_CHECK_EQ_INT(g_panel.flushes, flushes);

    boot_reporting_at(wake_ms);
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK_EQ_INT(g_told.states, 2);
    HAC_CHECK_EQ_INT(g_panel.flushes, flushes + 1u);
    HAC_CHECK_EQ_INT(g_core.policy.kept.last_rendered.link, LINK_SENT);
    HAC_CHECK(!dots_on_the_glass());
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
}

// What is worth a redraw need not be worth a report: the wakes after it find it said.
static void numbers_that_nobody_is_to_have_stay_marked(void)
{
    start_reporting_on_battery();
    uint64_t wake_ms = 0u;
    (void)awake_until_it_may_sleep(&wake_ms);
    const uint32_t redraws = g_told.begun;
    g_room.co2_ppm += UPDATE_POLICY_DEFAULT_CO2_DELTA_PPM + 1.0f;
    for (unsigned i = 0u; i < 4u; ++i) {
        boot_reporting_at(wake_ms);
        HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
        HAC_CHECK(dots_on_the_glass());
        HAC_CHECK_EQ_INT(g_told.begun, redraws + 1u);
    }
    HAC_CHECK_EQ_INT(g_told.states, 1);
}

// The redraw of a wake that reports what it draws, and no other after it.
static void a_redraw_that_a_report_follows_says_nothing_of_it(void)
{
    start_reporting_on_battery();
    uint64_t wake_ms = 0u;
    (void)awake_until_it_may_sleep(&wake_ms);
    const uint32_t flushes = g_panel.flushes;
    g_room.temperature_c += 1.0f;
    boot_reporting_at(wake_ms);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_NETWORK);
    HAC_CHECK_EQ_INT(g_panel.flushes, flushes + 1u);
    HAC_CHECK(!dots_on_the_glass());
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK_EQ_INT(g_told.states, 2);
    HAC_CHECK_EQ_INT(g_panel.flushes, flushes + 1u);
}

// Numbers that move too little to be drawn ask for no redraw to say that nobody has them.
// With another redraw they are drawn, and then it says so: a button that changes no number
// leaves the tick.
static void only_a_redraw_of_other_numbers_says_so(void)
{
    start_reporting_on_battery();
    uint64_t wake_ms = 0u;
    (void)awake_until_it_may_sleep(&wake_ms);
    uint32_t flushes = g_panel.flushes;
    boot_reporting_at(wake_ms);
    g_touch = DIAG_DEVICE_RUNNING;
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_panel.flushes, ++flushes);  // the button's sign
    HAC_CHECK(!dots_on_the_glass());

    g_touch = DIAG_DEVICE_ASLEEP;
    fake_clock_advance(&g_clock, CYCLE_MS);
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK_EQ_INT(g_panel.flushes, ++flushes);
    g_room.co2_ppm += 10.0f;
    boot_reporting_at(wake_ms);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    HAC_CHECK_EQ_INT(g_panel.flushes, flushes);
    HAC_CHECK(!dots_on_the_glass());
    g_touch = DIAG_DEVICE_RUNNING;
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_panel.flushes, flushes + 1u);
    HAC_CHECK(dots_on_the_glass());
}

// A failure says more than that, whatever is drawn after it.
static void a_failed_report_is_not_covered_by_newer_numbers(void)
{
    start_reporting_on_battery();
    uint64_t wake_ms = 0u;
    (void)awake_until_it_may_sleep(&wake_ms);
    adp_net_sim_set_link(&g_net, false);
    fake_clock_advance(&g_clock, wake_ms - g_clock.now_ms);
    g_room.temperature_c += 1.0f;
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK_EQ_INT(g_core.policy.kept.last_rendered.link, LINK_NO_WIFI);
    const uint32_t flushes = g_panel.flushes;
    fake_clock_advance(&g_clock, 100u * SECOND_MS);  // sooner than the next try
    g_room.temperature_c += 1.0f;
    sensor_manager_measure_now(&g_sensors, g_room.port.id);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    HAC_CHECK_EQ_INT(g_panel.flushes, flushes + 1u);
    HAC_CHECK_EQ_INT(g_core.policy.kept.last_rendered.link, LINK_NO_WIFI);
}

// On USB the session has whatever is drawn within the minute.
static void on_usb_nothing_is_behind(void)
{
    start_with_a_report_held();
    HAC_CHECK(dots_on_the_glass());
    fake_clock_advance(&g_clock, 2u * CYCLE_MS);
    adp_power_sim_set(&g_power_port, POWER_SOURCE_USB, 3900u);
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_core.policy.kept.last_rendered.power_source, POWER_SOURCE_USB);
    HAC_CHECK(!g_core.policy.kept.last_rendered.unreported);
    g_room.temperature_c += 1.0f;
    sensor_manager_measure_now(&g_sensors, g_room.port.id);
    run_until(g_clock.now_ms + 5u * MINUTE_MS);
    const air_reading_t *drawn = &g_core.policy.kept.last_rendered;
    HAC_CHECK_EQ_F32(drawn->air.temperature_c.value, 24.0f, 0.01f);
    HAC_CHECK(!drawn->unreported);

    // Nor while the next state message, a minute after the last, has yet to come.
    for (const unsigned states = g_told.states; g_told.states == states;) {
        run_until(g_clock.now_ms + SECOND_MS);
    }
    g_room.co2_ppm += 10.0f;
    sensor_manager_measure_now(&g_sensors, g_room.port.id);
    fake_clock_advance(&g_clock, CYCLE_MS);
    g_touch = DIAG_DEVICE_RUNNING;
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(drawn->touch, TOUCH_WORKS);
    HAC_CHECK(drawn->air.co2_ppm.value > reporter_last_sent(&g_reporter)->co2_ppm.value + 9.0f);
    HAC_CHECK(!drawn->unreported);
}

// Nothing else would wake a device whose sensors are all gone.
static void without_a_sensor_it_still_wakes_to_report(void)
{
    make_device_with(false);
    g_touch = DIAG_DEVICE_NONE;
    adp_power_sim_init(&g_power_port, POWER_SOURCE_BATTERY, 3900u);
    set_up_power();
    HAC_CHECK_EQ_INT(adp_storage_host_init(&g_storage, NULL), HAL_OK);
    make_reporter();
    app_core_deps_t deps = sleeping_deps();
    deps.reporter = &g_reporter;
    init_core(&deps);
    uint64_t wake_ms = 0u;
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK_EQ_INT(g_told.states, 1);
    // An interval later than it is due: with sensors, one of their wakes would have come.
    HAC_CHECK_EQ_U64(wake_ms, g_reporter.last_published_ms + HOUR_MS - REPORT_BATTERY_EARLY_MS +
                                  DUTY_CYCLE_BATTERY_MS);
    fake_clock_advance(&g_clock, wake_ms - g_clock.now_ms);
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK_EQ_INT(g_told.states, 2);
}

static void nobody_need_be_told(void)
{
    start_on_battery();
    app_core_deps_t deps = sleeping_deps();
    memset(&deps.observer, 0, sizeof(deps.observer));
    init_core(&deps);
    (void)app_core_step(&g_core);
    g_room.co2_ppm += 150.0f;
    run_until(SLOW_CYCLE_MS + 5u * MINUTE_MS);
    HAC_CHECK(g_room.reads > 3u);
}

// A composition that cannot sleep has the battery's readings and USB's pace.
static void with_nowhere_to_sleep_a_battery_is_used_as_usb_is(void)
{
    make_device();
    adp_power_sim_init(&g_power_port, POWER_SOURCE_BATTERY, 3900u);
    set_up_power();
    make_reporter();
    join();
    app_core_deps_t deps = usual_deps();
    deps.power = &g_power;
    deps.reporter = &g_reporter;
    init_core(&deps);
    run_until(10u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_core.reading.power_source, POWER_SOURCE_BATTERY);
    HAC_CHECK(g_room.reads > 110u);
    HAC_CHECK(g_told.states >= 9u);
    HAC_CHECK_EQ_INT(network(), NET_UP);
}

// --- the sign that touch works --------------------------------------------------------

static void the_glass_says_whether_touch_works(void)
{
    static const struct {
        diag_device_state_t state;
        touch_status_t drawn;
    } k_states[] = {
        {DIAG_DEVICE_RUNNING, TOUCH_WORKS},  {DIAG_DEVICE_ASLEEP, TOUCH_OFF},
        {DIAG_DEVICE_RUNNING, TOUCH_WORKS},  {DIAG_DEVICE_MISSING, TOUCH_FAILED},
        {DIAG_DEVICE_RUNNING, TOUCH_WORKS},  {DIAG_DEVICE_NONE, TOUCH_OFF},
        {DIAG_DEVICE_MISSING, TOUCH_FAILED},
    };
    start();
    g_touch = DIAG_DEVICE_STARTING;
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_core.policy.kept.last_rendered.touch, TOUCH_OFF);
    for (uint32_t i = 0u; i < sizeof(k_states) / sizeof(k_states[0]); ++i) {
        g_touch = k_states[i].state;
        fake_clock_advance(&g_clock, CYCLE_MS);
        (void)app_core_step(&g_core);
        HAC_CHECK_EQ_INT(g_core.policy.kept.last_rendered.touch, k_states[i].drawn);
        HAC_CHECK_EQ_INT(g_panel.partials, i + 1u);
        HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
    }
    HAC_CHECK_EQ_INT(g_panel.fulls, 1);
}

// --- the sign of a PC ---------------------------------------------------------------

static usb_link_t usb_on_the_glass(void)
{
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
    return g_core.policy.kept.last_rendered.usb;
}

// A step a cycle later, with `usb` at the end of the cable.
static uint64_t step_with(usb_link_t usb, uint32_t later_ms)
{
    g_usb = usb;
    fake_clock_advance(&g_clock, later_ms);
    return app_core_step(&g_core);
}

static void the_glass_says_what_the_device_is_to_a_pc(void)
{
    start();
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(usb_on_the_glass(), USB_LINK_NONE);
    (void)step_with(USB_LINK_SERIAL, CYCLE_MS);
    HAC_CHECK_EQ_INT(usb_on_the_glass(), USB_LINK_SERIAL);
    (void)step_with(USB_LINK_DISK, CYCLE_MS);
    HAC_CHECK_EQ_INT(usb_on_the_glass(), USB_LINK_DISK);
    HAC_CHECK_EQ_INT(g_panel.partials, 2);
}

// The card's disk goes and the serial port takes a second to come: one redraw.
static void a_pc_gone_for_a_moment_stays_on_the_glass(void)
{
    start();
    (void)app_core_step(&g_core);
    (void)step_with(USB_LINK_DISK, CYCLE_MS);
    HAC_CHECK_EQ_INT(g_panel.partials, 1);
    for (unsigned round = 0u; round < 2u; ++round) {  // each time has all of its time
        (void)step_with(USB_LINK_NONE, 2u * CYCLE_MS);
        (void)step_with(USB_LINK_NONE, APP_CORE_PC_GONE_AFTER_MS - 1u);
        HAC_CHECK_EQ_INT(usb_on_the_glass(), (round == 0u) ? USB_LINK_DISK : USB_LINK_SERIAL);
        HAC_CHECK_EQ_INT(g_panel.partials, 1u + round);
        (void)step_with(USB_LINK_SERIAL, CYCLE_MS);
        HAC_CHECK_EQ_INT(usb_on_the_glass(), USB_LINK_SERIAL);
        HAC_CHECK_EQ_INT(g_panel.partials, 2);
    }
}

// The cable is still in, as with a charger or a PC that sleeps. The core asks to be called
// when the time is over: nothing else might.
static void a_pc_gone_for_longer_leaves_the_glass(void)
{
    start();
    (void)app_core_step(&g_core);
    (void)step_with(USB_LINK_SERIAL, CYCLE_MS);
    const uint64_t gone_ms = g_clock.now_ms + CYCLE_MS;
    const uint64_t due_ms = step_with(USB_LINK_NONE, CYCLE_MS);
    HAC_CHECK_EQ_INT(usb_on_the_glass(), USB_LINK_SERIAL);
    HAC_CHECK_EQ_U64(due_ms, gone_ms + APP_CORE_PC_GONE_AFTER_MS);
    run_until(due_ms + 1u);
    HAC_CHECK_EQ_INT(usb_on_the_glass(), USB_LINK_NONE);
    HAC_CHECK_EQ_INT(g_panel.partials, 2);
}

// The cable out: at once, and with the battery's percentage in one redraw, whether the serial
// port's end has noticed it yet or not.
static void without_a_cable_there_is_no_pc(void)
{
    static const usb_link_t k_said[] = {USB_LINK_SERIAL, USB_LINK_NONE};
    for (size_t i = 0u; i < sizeof(k_said) / sizeof(k_said[0]); ++i) {
        start_on_battery();
        adp_power_sim_set(&g_power_port, POWER_SOURCE_USB, 4200u);
        g_usb = USB_LINK_SERIAL;
        (void)app_core_step(&g_core);
        HAC_CHECK_EQ_INT(usb_on_the_glass(), USB_LINK_SERIAL);
        adp_power_sim_set(&g_power_port, POWER_SOURCE_BATTERY, 3900u);
        const uint32_t partials = g_panel.partials;
        (void)step_with(k_said[i], CYCLE_MS);
        run_until(g_clock.now_ms + APP_CORE_PC_GONE_AFTER_MS + CYCLE_MS);
        HAC_CHECK_EQ_INT(usb_on_the_glass(), USB_LINK_NONE);
        HAC_CHECK_EQ_INT(g_panel.partials, partials + 1u);
    }
}

// Steps at each deadline, and at once where that is what the answer asks for, until it
// may sleep; how often the sign was asked off.
static unsigned until_it_may_sleep(uint64_t *wake_ms)
{
    unsigned asked_off = 0u;
    for (unsigned i = 0u; i < 1000u; ++i) {
        const uint64_t due = app_core_step(&g_core);
        const app_sleep_t sleep = app_core_prepare_sleep(&g_core, wake_ms);
        if (sleep == APP_SLEEP_READY) {
            return asked_off;
        }
        if (sleep == APP_SLEEP_TOUCH_SHOWN) {
            ++asked_off;
        } else if (due > g_clock.now_ms) {
            fake_clock_advance(&g_clock, due - g_clock.now_ms);
        }
    }
    HAC_CHECK(!"it never went to sleep");
    return asked_off;
}

// Asleep the device hears no touch, and the glass keeps what it shows: the sign goes
// first. One partial refresh of it, and the wakes by the timer have nothing to correct.
static void the_sign_is_gone_before_the_sleep(void)
{
    const uint64_t untouched = 12345u;
    uint64_t wake_ms = untouched;
    start_on_battery();
    g_touch = DIAG_DEVICE_RUNNING;
    (void)app_core_step(&g_core);
    fake_clock_advance(&g_clock, 5u * SECOND_MS);  // as a report takes: the next redraw may go
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_TOUCH_SHOWN);
    HAC_CHECK_EQ_U64(wake_ms, untouched);
    HAC_CHECK_EQ_INT(g_core.policy.kept.last_rendered.touch, TOUCH_WORKS);
    HAC_CHECK_EQ_INT(g_panel.flushes, 1);

    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    HAC_CHECK_EQ_INT(g_core.policy.kept.last_rendered.touch, TOUCH_OFF);
    HAC_CHECK_EQ_INT(g_panel.partials, 1);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));

    g_touch = DIAG_DEVICE_ASLEEP;
    boot_at(wake_ms);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    HAC_CHECK_EQ_INT(g_panel.flushes, 2);
}

// A redraw just before is no way round it: the sleep waits out the time between two.
static void the_sign_goes_though_a_redraw_has_just_been(void)
{
    uint64_t wake_ms = 0u;
    start_on_battery();
    g_touch = DIAG_DEVICE_RUNNING;
    (void)app_core_step(&g_core);
    const uint64_t drawn_ms = g_clock.now_ms;
    HAC_CHECK_EQ_INT(until_it_may_sleep(&wake_ms), 1);
    HAC_CHECK(g_clock.now_ms < drawn_ms + UPDATE_POLICY_DEFAULT_MIN_REDRAW_INTERVAL_MS + SECOND_MS);
    HAC_CHECK_EQ_INT(g_core.policy.kept.last_rendered.touch, TOUCH_OFF);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
}

// The button's wake: whoever pressed it looks at the glass, and a sensor that measures
// for five seconds more does not hold the sign up.
static void the_sign_waits_for_no_reading(void)
{
    start_on_battery();
    uint64_t wake_ms = 0u;
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    boot_at(wake_ms);
    g_room.ready_in_ms = 5u * SECOND_MS;
    g_room.co2_ppm += 200.0f;
    g_touch = DIAG_DEVICE_STARTING;
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_panel.flushes, 1);
    g_touch = DIAG_DEVICE_RUNNING;
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_panel.flushes, 2);
    HAC_CHECK_EQ_INT(g_core.policy.kept.last_rendered.touch, TOUCH_WORKS);
    // The rest of the wake is as any other: the reading, once.
    fake_clock_advance(&g_clock, SECOND_MS);
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_panel.flushes, 2);
    fake_clock_advance(&g_clock, 4u * SECOND_MS);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_TOUCH_SHOWN);
    HAC_CHECK_EQ_INT(g_panel.flushes, 3);
}

// Whoever pressed the button is told at once that no touch will be answered. It keeps nobody
// awake, and stays on the glass through the sleeps, whose wakes do not ask the controller, and
// through a press that has not found it yet, until it answers.
static void a_touch_that_failed_is_said_until_it_answers(void)
{
    start_on_battery();
    uint64_t wake_ms = 0u;
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    boot_at(wake_ms);
    g_room.ready_in_ms = 5u * SECOND_MS;
    g_room.co2_ppm += 200.0f;
    g_touch = DIAG_DEVICE_MISSING;
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_panel.flushes, 2);  // before the reading
    HAC_CHECK_EQ_INT(g_core.policy.kept.last_rendered.touch, TOUCH_FAILED);
    fake_clock_advance(&g_clock, 5u * SECOND_MS);
    HAC_CHECK_EQ_INT(until_it_may_sleep(&wake_ms), 0);
    const uint32_t flushes = g_panel.flushes;

    static const diag_device_state_t k_not_asked[] = {DIAG_DEVICE_ASLEEP, DIAG_DEVICE_STARTING};
    for (uint32_t i = 0u; i < sizeof(k_not_asked) / sizeof(k_not_asked[0]); ++i) {
        g_touch = k_not_asked[i];
        boot_at(wake_ms);
        HAC_CHECK_EQ_INT(until_it_may_sleep(&wake_ms), 0);
        HAC_CHECK_EQ_INT(g_core.policy.kept.last_rendered.touch, TOUCH_FAILED);
        HAC_CHECK_EQ_INT(g_panel.flushes, flushes);
    }

    g_touch = DIAG_DEVICE_RUNNING;
    boot_at(wake_ms);
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_core.policy.kept.last_rendered.touch, TOUCH_WORKS);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
}

// USB in the moment before the sleep: the device stays awake and touch goes on working.
static void usb_brings_the_sign_back(void)
{
    uint64_t wake_ms = 0u;
    start_on_battery();
    g_touch = DIAG_DEVICE_RUNNING;
    (void)app_core_step(&g_core);
    fake_clock_advance(&g_clock, CYCLE_MS);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_TOUCH_SHOWN);
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_core.policy.kept.last_rendered.touch, TOUCH_OFF);
    adp_power_sim_set(&g_power_port, POWER_SOURCE_USB, 4200u);
    fake_clock_advance(&g_clock, CYCLE_MS);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_ON_USB);
    HAC_CHECK_EQ_INT(g_core.policy.kept.last_rendered.touch, TOUCH_WORKS);

    // Unplugged, it is taken off again.
    adp_power_sim_set(&g_power_port, POWER_SOURCE_BATTERY, 3900u);
    fake_clock_advance(&g_clock, CYCLE_MS);
    HAC_CHECK_EQ_INT(until_it_may_sleep(&wake_ms), 1);
    HAC_CHECK_EQ_INT(g_core.policy.kept.last_rendered.touch, TOUCH_OFF);
}

// A panel that refuses to take the sign off costs its retries, not the night: the sleep
// comes with the sign still there, and a later wake corrects it.
static void a_sign_that_does_not_go_keeps_nobody_awake(void)
{
    uint64_t wake_ms = 0u;
    start_on_battery();
    g_touch = DIAG_DEVICE_RUNNING;
    (void)app_core_step(&g_core);
    g_panel.failures_left = 6u;  // the sixth is followed by a wait of 32 s
    HAC_CHECK_EQ_INT(until_it_may_sleep(&wake_ms), 1);
    HAC_CHECK(g_clock.now_ms < MINUTE_MS);
    HAC_CHECK_EQ_INT(g_core.policy.kept.last_rendered.touch, TOUCH_WORKS);

    g_touch = DIAG_DEVICE_ASLEEP;
    boot_at(wake_ms);
    HAC_CHECK_EQ_INT(until_it_may_sleep(&wake_ms), 0);
    HAC_CHECK_EQ_INT(g_core.policy.kept.last_rendered.touch, TOUCH_OFF);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
}

// --- somebody at the menu, on a battery (docs/adr/0058-the-menu-and-the-look.md) --------

// A press of the button, and the menu some time after it.
static void open_the_menu_on_battery(void)
{
    start_on_battery();
    g_touch = DIAG_DEVICE_RUNNING;
    (void)app_core_step(&g_core);
    fake_clock_advance(&g_clock, 20u * SECOND_MS);
    tap_and_look(on_the_corner());
    fake_clock_advance(&g_clock, SECOND_MS);  // for the finger, which was down before its lift
}

static void check_home(bool with_the_sign)
{
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_core.screens), SCREEN_HOME);
    HAC_CHECK_EQ_INT(g_core.policy.kept.last_rendered.touch,
                     with_the_sign ? TOUCH_WORKS : TOUCH_OFF);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
}

// A screen that nobody closes: home comes without the sign, and the sleep with it.
static void left_alone_it_goes_home_and_to_sleep_in_one_redraw(void)
{
    for (unsigned diagnostics = 0u; diagnostics < 2u; ++diagnostics) {
        open_the_menu_on_battery();
        uint64_t touched_ms = g_clock.now_ms - SECOND_MS - FAKE_PANEL_FULL_MS;
        uint32_t left_after_ms = SCREEN_CONTROLLER_DEFAULT_MENU_TIMEOUT_MS;
        if (diagnostics != 0u) {
            touched_ms = g_clock.now_ms;
            left_after_ms = SCREEN_CONTROLLER_DEFAULT_DIAGNOSTICS_TIMEOUT_MS;
            tap_and_look(on_diagnostics());
        }
        const uint32_t fulls = g_panel.flushes - g_panel.partials;
        const uint32_t partials = g_panel.partials;
        uint64_t wake_ms = 0u;
        HAC_CHECK_EQ_INT(until_it_may_sleep(&wake_ms), 0);
        check_home(false);
        HAC_CHECK_EQ_INT(g_panel.flushes - g_panel.partials, fulls + 1u);
        HAC_CHECK_EQ_U64(g_clock.now_ms, touched_ms + left_after_ms + FAKE_PANEL_FULL_MS);
        // The diagnostics screen's own, while it is up, are its lines'.
        HAC_CHECK(diagnostics != 0u || g_panel.partials == partials);
    }
}

// Closed by a tap, there is somebody: home says that touch works, and it does, for a while.
static void closed_by_a_tap_it_stays_for_another(void)
{
    open_the_menu_on_battery();
    fake_clock_advance(&g_clock, MINUTE_MS / 2u);
    uint64_t wake_ms = 0u;
    tap_and_look(on_the_corner());
    check_home(true);
    const uint64_t home_ms = g_clock.now_ms;
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_SCREEN);

    // Back again just before it is over: as if it had been the first time.
    fake_clock_advance(&g_clock, APP_CORE_AFTER_A_PERSON_MS - 1u);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_SCREEN);
    HAC_CHECK_EQ_U64(app_core_step(&g_core), home_ms + APP_CORE_AFTER_A_PERSON_MS);
    tap_and_look(on_the_corner());
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_core.screens), SCREEN_MENU);
    fake_clock_advance(&g_clock, SECOND_MS);
    tap_and_look(on_the_corner());
    check_home(true);

    const uint64_t again_ms = g_clock.now_ms;
    const uint32_t partials = g_panel.partials;
    HAC_CHECK_EQ_INT(until_it_may_sleep(&wake_ms), 1);
    check_home(false);
    HAC_CHECK_EQ_INT(g_panel.partials, partials + 1u);
    HAC_CHECK_EQ_U64(g_clock.now_ms, again_ms + APP_CORE_AFTER_A_PERSON_MS + FAKE_PANEL_PARTIAL_MS);
}

// The sign has been asked off, and then somebody taps: touch goes on, and so does the sign.
static void a_tap_before_the_sleep_keeps_the_sign(void)
{
    start_on_battery();
    g_touch = DIAG_DEVICE_RUNNING;
    uint64_t wake_ms = 0u;
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_TOUCH_SHOWN);
    fake_clock_advance(&g_clock, SECOND_MS);
    tap_and_look(on_the_corner());
    fake_clock_advance(&g_clock, SECOND_MS);
    tap_and_look(on_the_corner());
    check_home(true);
}

// A board as sold never sleeps: touch works on after the menu has gone, and is said to.
static void without_a_sleep_the_sign_stays(void)
{
    start_on_battery();
    app_core_deps_t deps = sleeping_deps();
    deps.sleep_room = NULL;
    init_core(&deps);
    g_touch = DIAG_DEVICE_RUNNING;
    (void)app_core_step(&g_core);
    fake_clock_advance(&g_clock, SECOND_MS);
    tap_and_look(on_the_corner());
    run_until(3u * MINUTE_MS);
    HAC_CHECK_EQ_INT((int)g_core.screens.timeouts, 1);
    check_home(true);
}

static screen_id_t screen(void)
{
    return screen_controller_screen(&g_core.screens);
}

// --- the card (docs/adr/0064) ------------------------------------------------------------

static card_status_t card_on_the_glass(void)
{
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
    return g_core.policy.kept.last_rendered.card;
}

#define A_MB (1024ull * 1024u)

static void put_in_a_card(uint64_t free_mb)
{
    g_card = (card_facts_t){.medium = CARD_MEDIUM_THERE,
                            .mounts = 1u,
                            .type = "SDHC",
                            .space = CARD_SPACE_KNOWN,
                            .total_bytes = 14740u * A_MB,
                            .free_bytes = free_mb * A_MB};
    g_recorder = RECORDER_ON;
}

// One partial refresh for each other sign, none for what is written under the same one.
static void the_glass_says_what_the_device_does_with_its_card(void)
{
    start();
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(card_on_the_glass(), CARD_SEARCHING);
    put_in_a_card(9830u);
    (void)step_with(USB_LINK_NONE, CYCLE_MS);
    HAC_CHECK_EQ_INT(card_on_the_glass(), CARD_RECORDING);
    HAC_CHECK_EQ_INT(g_panel.partials, 1);
    for (unsigned i = 0u; i < 10u; ++i) {
        g_card.free_bytes -= 100u * A_MB;
        g_card.checked_ms = g_clock.now_ms;
        (void)step_with(USB_LINK_NONE, CYCLE_MS);
    }
    HAC_CHECK_EQ_INT(g_panel.partials, 1);
    g_recorder = RECORDER_FULL;
    (void)step_with(USB_LINK_NONE, CYCLE_MS);
    HAC_CHECK_EQ_INT(card_on_the_glass(), CARD_FULL);
    HAC_CHECK_EQ_INT(g_panel.partials, 2);
}

// Low from one bound on and until the other: what it was is part of what it is, a sleep between.
static void a_warning_of_little_room_outlives_a_sleep(void)
{
    start_on_battery();
    uint64_t wake_ms = 0u;
    put_in_a_card(100u);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    HAC_CHECK_EQ_INT(card_on_the_glass(), CARD_LOW);
    boot_at(wake_ms);
    put_in_a_card(140u);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    HAC_CHECK_EQ_INT(g_core.reading.card, CARD_LOW);
    HAC_CHECK_EQ_INT(g_panel.partials, 0);
    boot_at(wake_ms);
    put_in_a_card(200u);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    HAC_CHECK_EQ_INT(card_on_the_glass(), CARD_RECORDING);
    HAC_CHECK_EQ_INT(g_panel.partials, 1);
}

// Asked of the composition once, at the second tap, and what comes of it is on the page a second
// after it has.
static void a_card_is_given_up_from_its_page(void)
{
    start();
    put_in_a_card(9830u);
    run_until(SECOND_MS);
    tap_and_look(on_the_corner());
    fake_clock_advance(&g_clock, SECOND_MS);
    tap_and_look(on_the_card());
    fake_clock_advance(&g_clock, SECOND_MS);
    HAC_CHECK_EQ_INT(screen(), SCREEN_CARD);
    tap_and_look(on_the_foot());
    fake_clock_advance(&g_clock, SECOND_MS);
    HAC_CHECK_EQ_INT(screen(), SCREEN_CARD_EJECT);
    HAC_CHECK_EQ_INT(g_told.card_asks, 0);
    tap_and_look(on_eject());
    HAC_CHECK_EQ_INT(screen(), SCREEN_CARD);
    HAC_CHECK_EQ_INT(g_told.card_asks, 1);
    HAC_CHECK_EQ_INT(g_told.card_work, CARD_WORK_EJECT);

    const uint32_t partials = g_panel.partials;
    g_card = (card_facts_t){.medium = CARD_MEDIUM_EJECTED, .mounts = 1u};
    run_until(g_clock.now_ms + SCREEN_CONTROLLER_LOOK_MS + 1u);
    HAC_CHECK_EQ_INT(g_panel.partials, partials + 1u);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
    tap_and_look(on_the_foot());
    HAC_CHECK_EQ_INT(g_told.card_asks, 2);
    HAC_CHECK_EQ_INT(g_told.card_work, CARD_WORK_MOUNT);
}

// A composition without a card of its own has nobody to ask.
static void without_a_hook_nothing_is_asked_of_the_card(void)
{
    make_device();
    app_core_deps_t deps = usual_deps();
    deps.hooks.card = NULL;
    init_core(&deps);
    g_card.medium = CARD_MEDIUM_NONE;
    run_until(SECOND_MS);
    tap_and_look(on_the_corner());
    fake_clock_advance(&g_clock, SECOND_MS);
    tap_and_look(on_the_card());
    fake_clock_advance(&g_clock, SECOND_MS);
    tap_and_look(on_the_foot());
    HAC_CHECK_EQ_INT(screen(), SCREEN_CARD);
    HAC_CHECK_EQ_INT(g_told.card_asks, 0);
}

// --- the network's setup (docs/adr/0066-the-network-set-up-from-a-phone.md) -------------

// On a battery, some time after whatever was drawn last: touch is listened for, and the glass says
// so.
static void press_the_button(void)
{
    fake_clock_advance(&g_clock, 5u * SECOND_MS);
    g_touch = DIAG_DEVICE_RUNNING;
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_core.policy.kept.last_rendered.touch, TOUCH_WORKS);
}

// From the home screen, a second between two taps.
static void go_to_the_network(void)
{
    tap_and_look(on_the_corner());
    fake_clock_advance(&g_clock, SECOND_MS);
    tap_and_look(on_the_network());
    fake_clock_advance(&g_clock, SECOND_MS);
    HAC_CHECK_EQ_INT(screen(), SCREEN_NETWORK);
}

// Once each way, and with the page on the glass: a radio that starts, and a panel that is driven,
// each take the most that the supply gives.
static void the_setup_opens_after_its_page_and_closes_with_it(void)
{
    start();
    run_until(SECOND_MS);
    go_to_the_network();
    HAC_CHECK_EQ_INT(g_told.setups, 0);
    const uint32_t flushes = g_panel.flushes;
    tap_and_look(on_the_foot());
    HAC_CHECK_EQ_INT(screen(), SCREEN_NETWORK_SETUP);
    HAC_CHECK_EQ_INT(g_told.setups, 1);
    HAC_CHECK(g_told.setup_open);
    HAC_CHECK_EQ_INT(g_told.flushes_at_setup, flushes + 1u);
    run_until(g_clock.now_ms + 60u * SECOND_MS);
    HAC_CHECK_EQ_INT(g_told.setups, 1);
    tap_and_look(on_the_foot());
    HAC_CHECK_EQ_INT(screen(), SCREEN_NETWORK);
    HAC_CHECK_EQ_INT(g_told.setups, 2);
    HAC_CHECK(!g_told.setup_open);
}

// A page that has not reached the glass opens nothing.
static void a_page_that_is_not_drawn_opens_no_setup(void)
{
    start();
    run_until(SECOND_MS);
    go_to_the_network();
    g_panel.failures_left = 1u;
    tap_and_look(on_the_foot());
    HAC_CHECK_EQ_INT(screen(), SCREEN_NETWORK_SETUP);
    HAC_CHECK_EQ_INT(g_told.setups, 0);
    run_until(g_clock.now_ms + 30u * SECOND_MS);
    HAC_CHECK_EQ_INT(g_told.setups, 1);
}

static void a_firmware_update_ends_the_setup(void)
{
    start();
    run_until(SECOND_MS);
    go_to_the_network();
    tap_and_look(on_the_foot());
    HAC_CHECK(g_told.setup_open);
    const firmware_update_progress_t progress = {.stage = FIRMWARE_UPDATE_CHECKING};
    app_core_firmware_update(&g_core, &progress);
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_told.setups, 2);
    HAC_CHECK(!g_told.setup_open);
}

static void without_a_hook_nothing_is_set_up(void)
{
    make_device();
    app_core_deps_t deps = usual_deps();
    deps.hooks.network_setup = NULL;
    init_core(&deps);
    run_until(SECOND_MS);
    go_to_the_network();
    tap_and_look(on_the_foot());
    HAC_CHECK_EQ_INT(screen(), SCREEN_NETWORK_SETUP);
    HAC_CHECK_EQ_INT(g_told.setups, 0);
}

// On a battery the device is awake for as long as the setup is up, and begins no report, for which
// it has no network; when it is over it reports and sleeps as ever.
static void on_a_battery_no_report_begins_while_the_setup_is_up(void)
{
    start_reporting_on_battery();
    uint64_t wake_ms = 0u;
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK_EQ_INT(g_told.states, 1);
    press_the_button();
    go_to_the_network();
    tap_and_look(on_the_foot());
    HAC_CHECK(g_told.setup_open);

    // Far past where the air has changed and the next report is due.
    g_room.co2_ppm += 800.0f;
    const uint64_t almost_ms =
        g_clock.now_ms + SCREEN_CONTROLLER_DEFAULT_SETUP_TIMEOUT_MS - 10u * SECOND_MS;
    while (g_clock.now_ms < almost_ms) {
        (void)app_core_step(&g_core);
        HAC_CHECK_EQ_INT(app_core_prepare_sleep(&g_core, &wake_ms), APP_SLEEP_SCREEN);
        HAC_CHECK_EQ_INT(network(), NET_DOWN);
        fake_clock_advance(&g_clock, SECOND_MS / 2u);
    }
    HAC_CHECK(g_told.setup_open);
    HAC_CHECK_EQ_INT(g_told.states, 1);
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK(!g_told.setup_open);
    boot_reporting_at(wake_ms);  // with the next CO2 measurement, which every report waits for
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK_EQ_INT(g_told.states, 2);
}

// The mode as the policy leaves it, without the half hour that leads there.
static void the_cell_is_empty_now(void)
{
    g_core.duty.policy.kept.mode = POWER_MODE_CRITICAL;
}

// --- a firmware from the network (docs/adr/0067-firmware-over-the-network.md) -------------

#define HEX64 "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff"
#define OFFER_OF(version) version " 1748336 " HEX64 " " HEX64 HEX64 " http://pi/" version ".bin"
#define OFFER_BYTES 1748336u

// Whoever puts an offer out, or Home Assistant: another client of the broker, which keeps what it
// says.
static adp_telemetry_loopback_t g_other;

static void the_broker_keeps(const char *topic, const char *payload)
{
    static const char k_id[] = "the-owner";
    port_telemetry_t *t = &g_other.port;
    if (g_other.broker != &g_broker || !t->is_connected(t)) {
        HAC_CHECK_EQ_INT(adp_telemetry_loopback_init(&g_other, &g_broker), HAL_OK);
        const telemetry_session_t s = {.client_id = k_id, .keepalive_s = 60u};
        HAC_CHECK_EQ_INT(t->connect(t, &s), HAL_OK);
    }
    HAC_CHECK_EQ_INT(t->publish(t, topic, (const uint8_t *)payload, strlen(payload), 1u, true),
                     HAL_OK);
}

static void somebody_offers(const char *offer)
{
    the_broker_keeps("homeair/test/firmware/offer", offer);
}

static void home_assistant_asks_for_it(void)
{
    the_broker_keeps("homeair/test/firmware/install", "install");
}

// What Home Assistant has been told last.
static bool said_to_install(bool installing)
{
    const char *text = installing ? "\"in_progress\":true}" : "\"in_progress\":false}";
    const loopback_message_t *m =
        loopback_broker_retained(&g_broker, "homeair/test/firmware/state");
    const size_t len = strlen(text);
    return m != NULL && m->len > len && memcmp(m->payload + m->len - len, text, len) == 0;
}

static void start_with_an_offer(const app_core_deps_t *with)
{
    make_device();
    make_reporter();
    memset(&g_other, 0, sizeof(g_other));
    somebody_offers(OFFER_OF("v0.6.2"));
    join();
    app_core_deps_t deps = *with;
    deps.reporter = &g_reporter;
    init_core(&deps);
    run_until(30u * SECOND_MS);
    HAC_CHECK(said_to_install(false));
}

static void go_to_the_firmware(void)
{
    tap_and_look(on_the_corner());
    fake_clock_advance(&g_clock, SECOND_MS);
    tap_and_look(on_the_page_after());
    fake_clock_advance(&g_clock, SECOND_MS);
    tap_and_look(on_the_firmware());
    fake_clock_advance(&g_clock, SECOND_MS);
    HAC_CHECK_EQ_INT(screen(), SCREEN_FIRMWARE);
}

static void it_gets_to(firmware_update_stage_t stage)
{
    const firmware_update_progress_t progress = {.stage = stage, .total_bytes = OFFER_BYTES};
    app_core_firmware_update(&g_core, &progress);
}

static void check_it_began(void)
{
    HAC_CHECK_EQ_INT(g_told.installs, 1);
    HAC_CHECK(strcmp(g_told.offer.version, "v0.6.2") == 0);
    HAC_CHECK(strcmp(g_told.offer.url, "http://pi/v0.6.2.bin") == 0);
    HAC_CHECK_EQ_INT(screen(), SCREEN_FIRMWARE_UPDATE);
    HAC_CHECK(screen_controller_updating(&g_core.screens));
    HAC_CHECK_EQ_INT(g_core.screens.update.stage, FIRMWARE_UPDATE_FETCHING);
    HAC_CHECK_EQ_U64(g_core.screens.update.total_bytes, OFFER_BYTES);
}

// The screen and Home Assistant say so at once, and again when nothing came of it; meanwhile it is
// asked for only once, whoever asks.
static void a_tap_installs_what_is_offered(void)
{
    const app_core_deps_t deps = usual_deps();
    start_with_an_offer(&deps);
    go_to_the_firmware();
    HAC_CHECK_EQ_INT(g_told.installs, 0);
    const uint32_t fulls = g_panel.fulls;
    tap_and_look(on_the_foot());
    check_it_began();
    HAC_CHECK_EQ_INT(g_told.tapped_to, SCREEN_FIRMWARE_UPDATE);
    HAC_CHECK_EQ_INT(g_panel.fulls, fulls + 1u);
    HAC_CHECK(said_to_install(true));

    it_gets_to(FIRMWARE_UPDATE_WRITING);
    home_assistant_asks_for_it();
    run_until(g_clock.now_ms + 5u * SECOND_MS);
    HAC_CHECK_EQ_INT(g_told.installs, 1);
    HAC_CHECK_EQ_INT(screen(), SCREEN_FIRMWARE_UPDATE);
    HAC_CHECK(said_to_install(true));

    it_gets_to(FIRMWARE_UPDATE_FAILED);
    run_until(g_clock.now_ms + SECOND_MS);
    HAC_CHECK(said_to_install(false));
    HAC_CHECK_EQ_INT(screen(), SCREEN_FIRMWARE_UPDATE);  // for whoever is there to read it
    run_until(g_clock.now_ms + SCREEN_CONTROLLER_UPDATE_ERROR_TIMEOUT_MS);
    HAC_CHECK_EQ_INT(screen(), SCREEN_HOME);
}

// What a finger meant is what it saw.
static void an_offer_that_changed_under_the_finger_is_not_installed(void)
{
    const app_core_deps_t deps = usual_deps();
    start_with_an_offer(&deps);
    go_to_the_firmware();
    g_panel.failures_left = 1u;  // the glass goes on saying v0.6.2
    somebody_offers(OFFER_OF("v0.6.3"));
    (void)app_core_step(&g_core);
    const uint32_t taps = g_told.taps;
    fake_finger_tap(&g_finger, on_the_foot(), g_clock.now_ms);
    HAC_CHECK(!app_core_take_input(&g_core));
    HAC_CHECK_EQ_INT(g_told.installs, 0);
    HAC_CHECK_EQ_INT(g_told.taps, taps);
    HAC_CHECK_EQ_INT(screen(), SCREEN_FIRMWARE);
}

static void home_assistant_installs_it_as_a_tap_does(void)
{
    const app_core_deps_t deps = usual_deps();
    start_with_an_offer(&deps);
    home_assistant_asks_for_it();
    (void)app_core_step(&g_core);
    check_it_began();
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
    run_until(g_clock.now_ms + SECOND_MS);
    HAC_CHECK(said_to_install(true));
    HAC_CHECK(loopback_broker_retained(&g_broker, "homeair/test/firmware/install") == NULL);
}

static void what_cannot_begin_is_a_failure_on_the_screen(void)
{
    const app_core_deps_t deps = usual_deps();
    start_with_an_offer(&deps);
    g_can_install = false;
    go_to_the_firmware();
    tap_and_look(on_the_foot());
    HAC_CHECK_EQ_INT(g_told.installs, 1);
    HAC_CHECK_EQ_INT(screen(), SCREEN_FIRMWARE_UPDATE);
    HAC_CHECK_EQ_INT(g_core.screens.update.stage, FIRMWARE_UPDATE_FAILED);
    run_until(g_clock.now_ms + SECOND_MS);
    HAC_CHECK(said_to_install(false));
}

static void without_a_hook_nothing_is_installed(void)
{
    app_core_deps_t deps = usual_deps();
    deps.hooks.firmware_install = NULL;
    start_with_an_offer(&deps);
    go_to_the_firmware();
    tap_and_look(on_the_foot());
    HAC_CHECK_EQ_INT(screen(), SCREEN_FIRMWARE);
    HAC_CHECK(said_to_install(false));
}

static void start_on_battery_with_an_offer(void)
{
    start_reporting_on_battery();
    memset(&g_other, 0, sizeof(g_other));
    somebody_offers(OFFER_OF("v0.6.2"));
    uint64_t wake_ms = 0u;
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK(said_to_install(false));
    HAC_CHECK_EQ_INT(network(), NET_DOWN);
}

// For as long as it takes the device stays awake and on its network, which a report would have
// left; and once it has come to nothing, it reports and sleeps as before.
static void check_it_is_fetched_and_given_up_on_a_battery(void)
{
    uint64_t wake_ms = 0u;
    check_it_began();
    const uint64_t until_ms = g_clock.now_ms + 4u * MINUTE_MS;
    bool up = false;
    while (g_clock.now_ms < until_ms) {
        (void)app_core_step(&g_core);
        HAC_CHECK(app_core_prepare_sleep(&g_core, &wake_ms) != APP_SLEEP_READY);
        up = up || network() == NET_UP;
        HAC_CHECK(!up || network() == NET_UP);
        fake_clock_advance(&g_clock, SECOND_MS / 2u);
    }
    HAC_CHECK(up);
    HAC_CHECK(said_to_install(true));
    it_gets_to(FIRMWARE_UPDATE_FAILED);
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK(said_to_install(false));
    HAC_CHECK_EQ_INT(network(), NET_DOWN);
    HAC_CHECK_EQ_INT(screen(), SCREEN_HOME);
    HAC_CHECK_EQ_INT(g_told.installs, 1);
    HAC_CHECK_EQ_INT(g_broker.wills_published, 0);
}

static void on_a_battery_a_tap_brings_the_network_up_and_keeps_it(void)
{
    start_on_battery_with_an_offer();
    press_the_button();
    go_to_the_firmware();
    tap_and_look(on_the_foot());
    check_it_is_fetched_and_given_up_on_a_battery();
}

// Home Assistant's command waits at the broker for the next report.
static void on_a_battery_a_report_that_finds_the_command_goes_on(void)
{
    start_on_battery_with_an_offer();
    home_assistant_asks_for_it();
    g_room.co2_ppm += 400.0f;
    fake_clock_advance(&g_clock, SLOW_CYCLE_MS);
    uint64_t due_ms = APP_CORE_NO_DEADLINE;
    for (unsigned i = 0u; i < 200u && g_told.installs == 0u; ++i) {
        fake_clock_advance(&g_clock, 50u);
        due_ms = app_core_step(&g_core);
    }
    HAC_CHECK(due_ms <= g_clock.now_ms);  // its screen, after the redraw that came first
    check_it_is_fetched_and_given_up_on_a_battery();
}

// The cell that its writing takes is the one that is to last until USB comes.
static void nothing_is_installed_from_an_empty_cell(void)
{
    start_on_battery_with_an_offer();
    home_assistant_asks_for_it();
    g_room.co2_ppm += 400.0f;
    fake_clock_advance(&g_clock, SLOW_CYCLE_MS);
    (void)app_core_step(&g_core);
    HAC_CHECK(reporter_busy(&g_reporter));
    the_cell_is_empty_now();
    uint64_t wake_ms = 0u;
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK_EQ_INT(g_told.installs, 0);
    HAC_CHECK_EQ_INT(screen(), SCREEN_BATTERY_EMPTY);
    HAC_CHECK_EQ_INT(network(), NET_DOWN);
}

// --- a panel that keeps failing, on a battery (docs/adr/0044, amendment) ----------------

// Wake after wake, up to the boot of the first one from `end_ms` on.
static void live_on_battery_until(uint64_t end_ms)
{
    while (g_clock.now_ms < end_ms) {
        uint64_t wake_ms = 0u;
        (void)until_it_may_sleep(&wake_ms);
        boot_at(wake_ms);
    }
}

// Each try is a wake, a rise of the panel's rail and a refresh: a few dozen a day, not one
// a minute, and the measurements as ever.
static void a_dead_panel_is_tried_once_an_hour(void)
{
    start_on_battery();
    g_panel.failures_left = FAKE_PANEL_FAILS_FOR_EVER;
    live_on_battery_until(24u * HOUR_MS);
    HAC_CHECK(g_panel.flushes >= FAKE_PANEL_FLUSHES_KEPT);
    HAC_CHECK(g_panel.flushes <= 12u + 24u);
    uint64_t backoff_ms = SECOND_MS;
    for (uint32_t i = 1u; i < FAKE_PANEL_FLUSHES_KEPT; ++i) {
        const uint64_t failed_ms = g_panel.flush_ms[i - 1u] + FAKE_PANEL_FULL_MS;
        HAC_CHECK_EQ_U64(g_panel.flush_ms[i], failed_ms + backoff_ms);
        backoff_ms = (backoff_ms * 2u < HOUR_MS) ? backoff_ms * 2u : HOUR_MS;
    }
    HAC_CHECK(g_told.events >= 24u * HOUR_MS / SLOW_CYCLE_MS);
    HAC_CHECK_EQ_INT(g_told.failed_events, 0);
}

// The board keeps awake for the first frame of a firmware just installed, which confirms it:
// not for good, though. The frame that comes days later, sleeps in between, is still its first.
static void the_first_frame_may_come_after_sleeps(void)
{
    start_on_battery();
    g_panel.failures_left = FAKE_PANEL_FAILS_FOR_EVER;
    HAC_CHECK(!app_core_panel_given_up(&g_core));
    while (g_panel.flushes < APP_CORE_FRAME_TRIES) {
        HAC_CHECK(!app_core_panel_given_up(&g_core));
        const uint64_t due = app_core_step(&g_core);
        fake_clock_advance(&g_clock, (due > g_clock.now_ms) ? due - g_clock.now_ms : 0u);
    }
    HAC_CHECK(app_core_panel_given_up(&g_core));
    live_on_battery_until(48u * HOUR_MS);
    HAC_CHECK(app_core_panel_given_up(&g_core));
    HAC_CHECK_EQ_INT(g_told.shown.calls, 0);

    g_panel.failures_left = 0u;
    live_on_battery_until(50u * HOUR_MS);
    HAC_CHECK(g_core.sleeps > 0u);
    HAC_CHECK(!app_core_panel_given_up(&g_core));
    HAC_CHECK_EQ_INT(g_told.shown.calls, 1);
}

// Nobody waits an hour for a panel that works again: USB plugged in tries it at once, and
// so does the button, though not a wake by the timer.
static void a_supply_or_a_person_that_comes_has_it_tried_at_once(void)
{
    start_on_battery();
    g_panel.failures_left = FAKE_PANEL_FAILS_FOR_EVER;
    live_on_battery_until(6u * HOUR_MS);
    uint64_t wake_ms = 0u;
    (void)until_it_may_sleep(&wake_ms);
    g_panel.failures_left = 0u;
    const uint32_t flushes = g_panel.flushes;
    boot_at(g_clock.now_ms + SECOND_MS);
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_panel.flushes, flushes);
    g_touch = DIAG_DEVICE_RUNNING;
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_panel.flushes, flushes + 1u);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
    HAC_CHECK_EQ_INT(g_core.policy.kept.last_rendered.touch, TOUCH_WORKS);

    start_on_battery();
    g_panel.failures_left = FAKE_PANEL_FAILS_FOR_EVER;
    live_on_battery_until(6u * HOUR_MS);
    (void)until_it_may_sleep(&wake_ms);
    g_panel.failures_left = 0u;
    adp_power_sim_set(&g_power_port, POWER_SOURCE_USB, 4200u);
    boot_at(g_clock.now_ms + SECOND_MS);
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_told.ended[APP_REDRAW_SHOWN], 1);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
}

// A tap asks for a screen that the panel cannot show, and the way home fails as well.
static void a_tap_on_a_dead_panel_keeps_nobody_awake(void)
{
    start_on_battery();
    g_touch = DIAG_DEVICE_RUNNING;
    (void)app_core_step(&g_core);
    g_panel.failures_left = FAKE_PANEL_FAILS_FOR_EVER;
    fake_finger_tap(&g_finger, on_the_corner(), g_clock.now_ms);
    const uint64_t tapped_ms = g_clock.now_ms;
    uint64_t wake_ms = 0u;
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_SCREEN);
    HAC_CHECK_EQ_INT(screen(), SCREEN_MENU);
    (void)until_it_may_sleep(&wake_ms);
    HAC_CHECK_EQ_INT(screen(), SCREEN_HOME);
    HAC_CHECK(g_clock.now_ms - tapped_ms <= SCREEN_CONTROLLER_DEFAULT_MENU_TIMEOUT_MS + MINUTE_MS);
}

// --- the look (docs/adr/0058-the-menu-and-the-look.md) --------------------------------

static void start_with_a_storage(void)
{
    make_device();
    HAC_CHECK_EQ_INT(adp_storage_host_init(&g_storage, NULL), HAL_OK);
    app_core_deps_t deps = usual_deps();
    deps.storage = adp_storage_host_port(&g_storage);
    init_core(&deps);
}

// The page comes, and shows a choice, with a partial refresh; the home screen comes back in it with
// a full one, and so it does after a power cut.
static void a_choice_is_in_force_at_once_and_after_a_restart(void)
{
    start_with_a_storage();
    run_until(MINUTE_MS);
    go_to_the_look();
    HAC_CHECK_EQ_INT(g_panel.fulls, 2);
    HAC_CHECK_EQ_INT(g_panel.partials, 1);
    HAC_CHECK_EQ_INT(g_told.taps, 2);

    const style_id_t style = (style_id_t)look_default().chosen[LOOK_STYLE];
    fake_finger_tap(&g_finger, on_the_picture(LAYOUT_CLIMATE, style), g_clock.now_ms);
    HAC_CHECK(app_core_take_input(&g_core));  // a loop that waits steps now
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_panel.partials, 2);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
    HAC_CHECK_EQ_INT(g_told.choices, 1);
    HAC_CHECK_EQ_INT(g_told.item, LOOK_LAYOUT);
    HAC_CHECK_EQ_INT(g_told.option, LAYOUT_CLIMATE);
    HAC_CHECK_EQ_INT(g_told.choice_stored, HAL_OK);
    HAC_CHECK_EQ_INT(g_told.taps, 2);  // no change of screen

    // What is chosen already is nothing to do.
    run_until(g_clock.now_ms + SECOND_MS);
    fake_finger_tap(&g_finger, on_the_picture(LAYOUT_CLIMATE, style), g_clock.now_ms);
    HAC_CHECK(!app_core_take_input(&g_core));
    HAC_CHECK_EQ_INT(g_told.choices, 1);

    run_until(g_clock.now_ms + SECOND_MS);
    tap_and_look(on_the_way_to_the_menu());
    HAC_CHECK_EQ_INT(screen(), SCREEN_MENU);
    HAC_CHECK_EQ_INT(g_panel.fulls, 2);
    run_until(g_clock.now_ms + SECOND_MS);
    tap_and_look(on_the_corner());
    HAC_CHECK_EQ_INT(g_panel.fulls, 3);
    HAC_CHECK_EQ_INT(screen(), SCREEN_HOME);
    HAC_CHECK_EQ_INT(update_policy_partials_since_full(&g_core.policy), 0);

    app_core_deps_t deps = usual_deps();
    deps.storage = adp_storage_host_port(&g_storage);
    init_core(&deps);
    HAC_CHECK_EQ_INT(g_core.look.chosen[LOOK_LAYOUT], LAYOUT_CLIMATE);
    HAC_CHECK_EQ_INT(g_core.look.chosen[LOOK_STYLE], style);
}

// One picture is a layout and a style: a tap on one that differs in both is two choices, each of
// them kept, and one redraw.
static void a_picture_is_two_choices_and_one_redraw(void)
{
    start_with_a_storage();
    run_until(MINUTE_MS);
    go_to_the_look();
    const uint32_t flushes = g_panel.flushes;
    tap_and_look(on_the_picture(LAYOUT_CLIMATE, STYLE_LIST));
    HAC_CHECK_EQ_INT(g_told.choices, 2);
    HAC_CHECK_EQ_INT(g_told.choice_stored, HAL_OK);
    HAC_CHECK_EQ_INT(g_panel.flushes, flushes + 1u);

    app_core_deps_t deps = usual_deps();
    deps.storage = adp_storage_host_port(&g_storage);
    init_core(&deps);
    HAC_CHECK_EQ_INT(g_core.look.chosen[LOOK_LAYOUT], LAYOUT_CLIMATE);
    HAC_CHECK_EQ_INT(g_core.look.chosen[LOOK_STYLE], STYLE_LIST);
}

static hal_status_t broken_kv_set(port_storage_t *self, const char *key, const void *data,
                                  size_t size)
{
    (void)self;
    (void)key;
    (void)data;
    (void)size;
    return HAL_ERR_IO;
}

// Whoever chose it sees it; that the next restart forgets it is the log's to say.
static void a_choice_that_cannot_be_kept_is_in_force_all_the_same(void)
{
    start_with_a_storage();
    g_storage.port.kv_set = broken_kv_set;
    (void)app_core_step(&g_core);
    tap_and_look(on_the_corner());
    tap_and_look(on_the_corner());  // held down over the end of the redraw: nothing yet
    HAC_CHECK_EQ_INT(screen(), SCREEN_MENU);
    fake_clock_advance(&g_clock, SECOND_MS);
    tap_and_look(on_the_look());
    fake_clock_advance(&g_clock, SECOND_MS);
    tap_and_look(on_the_picture(LAYOUT_AIR, STYLE_LIST));
    HAC_CHECK_EQ_INT(g_core.look.chosen[LOOK_STYLE], STYLE_LIST);
    HAC_CHECK_EQ_INT(g_told.choice_stored, HAL_ERR_IO);
    HAC_CHECK_EQ_INT(g_panel.partials, 2);

    start();  // nowhere to keep it
    (void)app_core_step(&g_core);
    go_to_the_look();
    tap_and_look(on_the_picture(LAYOUT_CLIMATE, STYLE_LIST));
    HAC_CHECK_EQ_INT(g_core.look.chosen[LOOK_LAYOUT], LAYOUT_CLIMATE);
    HAC_CHECK_EQ_INT(g_told.choice_stored, HAL_ERR_UNSUPPORTED);
}

// A deep sleep is no restart: the frame on the glass is in that look, whatever the flash says,
// and the next partial refresh is over it.
static void a_choice_goes_through_a_deep_sleep(void)
{
    start_on_battery();
    g_touch = DIAG_DEVICE_RUNNING;
    (void)app_core_step(&g_core);
    g_storage.port.kv_set = broken_kv_set;
    go_to_the_look();
    tap_and_look(on_the_picture(LAYOUT_AIR, STYLE_LINES));
    fake_clock_advance(&g_clock, SECOND_MS);
    tap_and_look(on_the_corner());
    uint64_t wake_ms = 0u;
    HAC_CHECK_EQ_INT(until_it_may_sleep(&wake_ms), 1);
    const uint32_t fulls = g_panel.fulls;

    g_touch = DIAG_DEVICE_ASLEEP;
    g_room.co2_ppm += 300.0f;
    boot_at(wake_ms);
    HAC_CHECK_EQ_INT(g_core.look.chosen[LOOK_STYLE], STYLE_LINES);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    HAC_CHECK_EQ_INT(g_panel.fulls, fulls);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
    // CO2's own place there, the upper left (ui/home_layouts.c), and the bar's time is not set.
    HAC_CHECK(g_panel.last_partial.x + g_panel.last_partial.w <= 510u);
    HAC_CHECK(g_panel.last_partial.y + g_panel.last_partial.h <= 320u);
}

// Any other start forgets what was not kept in flash.
static void a_restart_takes_the_look_from_the_flash(void)
{
    start_on_battery();
    look_t look = look_default();
    look.chosen[LOOK_PRESSURE] = PRESSURE_KPA;
    HAC_CHECK_EQ_INT(look_save(adp_storage_host_port(&g_storage), &look, LOOK_PRESSURE), HAL_OK);
    uint64_t wake_ms = 0u;
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    adp_storage_host_lose_retained(&g_storage);
    boot_at(wake_ms);
    HAC_CHECK_EQ_INT(g_core.look.chosen[LOOK_PRESSURE], PRESSURE_KPA);
}

// --- the history (docs/adr/0062-the-history-of-the-readings.md) --------------------------

static void make_history(void)
{
    memset(&g_history, 0xA5, sizeof(g_history));  // as a boot finds it
    history_init(&g_history, adp_flash_host_port(&g_flash));
}

static void make_history_in_an_empty_flash(void)
{
    adp_flash_host_init(&g_flash, g_flash_bytes, HISTORY_SECTORS);
    adp_flash_host_erase_all(&g_flash);
    make_history();
}

static void start_with_a_history(void)
{
    make_device();
    fake_clock_advance(&g_clock, SECOND_MS);  // nothing is measured at 0
    fake_clock_set_wall(&g_clock, WALL_MS);
    make_history_in_an_empty_flash();
    app_core_deps_t deps = usual_deps();
    deps.history = &g_history;
    init_core(&deps);
}

// How many records of CO2 the last hour has.
static uint32_t recorded(void)
{
    const uint64_t now_ms = fake_clock_port(&g_clock)->wall_ms(fake_clock_port(&g_clock));
    const uint32_t now_s = (uint32_t)(now_ms / 1000u);
    return history_read(&g_history, QUANTITY_CO2, (history_until_t){now_s, now_s}, 3600u, 60u)
        ->count;
}

// Of the readings that come every five seconds, one a minute; and where they are kept is told
// once, with the first.
static void one_reading_a_minute_is_recorded(void)
{
    start_with_a_history();
    run_until(10u * MINUTE_MS + 2u * SECOND_MS);
    HAC_CHECK_EQ_INT((int)recorded(), 11);
    HAC_CHECK_EQ_INT(g_told.histories, 1);
    HAC_CHECK_EQ_INT(g_told.history, HAL_OK);
}

static void without_the_time_nothing_is_recorded(void)
{
    start_with_a_history();
    g_clock.wall_synced = false;
    run_until(10u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_told.histories, 0);
    fake_clock_set_wall(&g_clock, WALL_MS);
    run_until(12u * MINUTE_MS + SECOND_MS);
    HAC_CHECK(recorded() >= 2u && recorded() <= 3u);
}

static hal_status_t broken_write(port_flash_t *self, uint32_t offset, const void *data, size_t size)
{
    (void)self;
    (void)offset;
    (void)data;
    (void)size;
    return HAL_ERR_IO;
}

// It is said once when the flash fails and once when it works again; everything else goes on.
static void a_history_that_fails_stops_nothing(void)
{
    start_with_a_history();
    run_until(2u * MINUTE_MS);
    const uint32_t before = recorded();
    hal_status_t (*const write)(port_flash_t *, uint32_t, const void *, size_t) =
        g_flash.port.write;
    g_flash.port.write = broken_write;
    g_room.co2_ppm += 200.0f;
    run_until(6u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_told.histories, 2);
    HAC_CHECK_EQ_INT(g_told.history, HAL_ERR_IO);
    HAC_CHECK_EQ_INT((int)recorded(), (int)before);
    HAC_CHECK(g_panel.flushes >= 2u && fake_panel_shows_the_last_frame(&g_panel));
    g_flash.port.write = write;
    run_until(8u * MINUTE_MS);
    HAC_CHECK_EQ_INT(g_told.histories, 3);
    HAC_CHECK_EQ_INT(g_told.history, HAL_OK);
    HAC_CHECK(recorded() > before);
}

// Somebody who looks at the graph sees each new record there, by partial refreshes.
static void the_graph_grows_while_it_is_looked_at(void)
{
    start_with_a_history();
    run_until(3u * MINUTE_MS + SECOND_MS);
    tap_and_look(on_a_reading());
    HAC_CHECK_EQ_INT(screen(), SCREEN_HISTORY);
    const uint32_t fulls = g_panel.fulls;
    const uint32_t partials = g_panel.partials;
    run_until(g_clock.now_ms + MINUTE_MS + SECOND_MS);
    HAC_CHECK_EQ_INT(screen(), SCREEN_HISTORY);
    HAC_CHECK_EQ_INT(g_panel.fulls, fulls);
    HAC_CHECK_EQ_INT(g_panel.partials, partials + 1u);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
    // Another period at once.
    fake_finger_tap(&g_finger, on_period(GRAPH_DAY), g_clock.now_ms);
    HAC_CHECK(app_core_take_input(&g_core));
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT(g_panel.partials, partials + 2u);
    HAC_CHECK_EQ_INT(g_panel.fulls, fulls);
}

static app_core_deps_t recording_deps(void)
{
    app_core_deps_t deps = sleeping_deps();
    deps.history = &g_history;
    return deps;
}

// A battery's wake has one record of what it measured, the last of it among that, and goes on
// after the sleep in the place where the one before it was, without looking for it.
static void a_wake_makes_one_record_of_all_it_measured(void)
{
    start_on_battery();
    fake_clock_advance(&g_clock, SECOND_MS);
    fake_clock_set_wall(&g_clock, WALL_MS);
    make_history_in_an_empty_flash();
    app_core_deps_t deps = recording_deps();
    init_core(&deps);
    uint64_t wake_ms = 0u;
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    HAC_CHECK_EQ_INT((int)recorded(), 1);
    for (uint32_t sleeps = 1u; sleeps <= 5u; ++sleeps) {
        make_history();
        boot_with(&deps, wake_ms);
        HAC_CHECK(g_history.log.end.open);
        HAC_CHECK_EQ_INT((int)g_history.log.end.used, (int)sleeps + 1);
        g_room.ready_in_ms = 5u * SECOND_MS;
        g_room.co2_ppm = 800.0f + (float)sleeps;
        (void)app_core_step(&g_core);
        HAC_CHECK_EQ_INT((int)g_history.log.end.used, (int)sleeps + 1);  // not before it is there
        (void)awake_until_it_may_sleep(&wake_ms);
        HAC_CHECK_EQ_INT((int)g_history.log.end.used, (int)sleeps + 2);
        HAC_CHECK_EQ_INT((int)recorded(), (int)sleeps + 1);
        HAC_CHECK_EQ_INT(g_history.series.last, 800 + (int)sleeps);
    }
    HAC_CHECK_EQ_INT((int)g_flash.overwrites, 0);
}

// The first sensor of a wake has read, and the second is due: one record, once both are there.
static void a_record_waits_for_every_sensor_that_is_due(void)
{
    static fake_room_t other;
    start_on_battery();
    fake_clock_advance(&g_clock, SECOND_MS);
    fake_clock_set_wall(&g_clock, WALL_MS);
    make_history_in_an_empty_flash();
    const app_core_deps_t deps = recording_deps();
    init_core(&deps);
    uint64_t wake_ms = 0u;
    (void)awake_until_it_may_sleep(&wake_ms);
    fake_room_init(&other, &g_clock);
    other.port.id = g_room.port.id + 1u;
    HAC_CHECK_EQ_INT(sensor_manager_add(&g_sensors, &other.port, SLOW_CYCLE_MS), HAL_OK);
    (void)sensor_manager_poll(&g_sensors, &g_core.reading.air);

    fake_clock_advance(&g_clock, SLOW_CYCLE_MS);
    other.read_takes_ms = 200u;
    sensor_manager_move_next(&g_sensors, other.port.id, g_clock.now_ms);
    sensor_manager_move_next(&g_sensors, g_room.port.id, g_clock.now_ms + 50u);
    g_room.co2_ppm = 820.0f;
    (void)app_core_step(&g_core);
    HAC_CHECK_EQ_INT((int)recorded(), 1);
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK_EQ_INT((int)recorded(), 2);
    HAC_CHECK_EQ_INT(g_history.series.last, 820);
}

// --- the cut-off (docs/adr/0054-the-cut-off.md) ---------------------------------------

// A cell run down in a room where nothing moves, a wake in five minutes, to the last step
// before the wake that finds it empty.
static uint64_t run_the_cell_down(void)
{
    start_on_battery();
    uint64_t wake_ms = 0u;
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    adp_power_sim_set(&g_power_port, POWER_SOURCE_BATTERY, POWER_POLICY_CRITICAL_MV - 100u);
    for (unsigned i = 0u; i < 10u; ++i) {
        boot_at(wake_ms);
        const power_policy_kept_t *k = &g_core.duty.policy.kept;
        if (k->cell_empty &&
            g_clock.now_ms - k->cell_empty_since_ms >= POWER_POLICY_CRITICAL_HOLD_MS) {
            return wake_ms;
        }
        HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
        HAC_CHECK(wake_ms != APP_CORE_NO_DEADLINE);
    }
    HAC_CHECK(!"the cell never read empty for long enough");
    return wake_ms;
}

// One frame that says so, no measurement, and no time to wake at. The gauge's median
// comes first, and then the ten minutes it must have read so.
static void an_empty_cell_is_left_alone(void)
{
    uint64_t wake_ms = run_the_cell_down();
    HAC_CHECK(g_clock.now_ms >= POWER_POLICY_CRITICAL_HOLD_MS);
    HAC_CHECK(g_clock.now_ms <= 30u * MINUTE_MS);
    const uint32_t reads = g_room.reads;
    HAC_CHECK_EQ_INT(g_panel.fulls, 1);
    HAC_CHECK_EQ_INT(screen(), SCREEN_HOME);
    HAC_CHECK_EQ_INT(g_told.mode, POWER_MODE_LOW);
    const uint32_t modes = g_told.modes;

    HAC_CHECK(!g_room.asleep);  // no sleep before this one put the sensor to it

    g_touch = DIAG_DEVICE_RUNNING;  // the button's wake, say: no sign of it to take off
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    HAC_CHECK_EQ_U64(wake_ms, APP_CORE_NO_DEADLINE);
    HAC_CHECK(g_room.asleep);
    HAC_CHECK_EQ_INT(g_panel.fulls, 2);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
    HAC_CHECK_EQ_INT(g_told.last.screen.screen, SCREEN_BATTERY_EMPTY);
    HAC_CHECK(g_told.last.screen.screen_changed);
    HAC_CHECK_EQ_INT(g_told.last.screen.by, SCREEN_BY_SUPPLY);
    HAC_CHECK_EQ_INT(g_room.reads, reads);
    HAC_CHECK_EQ_INT(g_told.modes, modes + 1u);  // said once, with what decided it
    HAC_CHECK_EQ_INT(g_told.mode, POWER_MODE_CRITICAL);
    HAC_CHECK(g_told.mode_mv <= (float)POWER_POLICY_CRITICAL_MV);
}

// Whoever presses the button finds the frame there: it costs a boot and nothing else,
// touch included, whose sign would say that it works.
static void the_button_starts_nothing_on_an_empty_cell(void)
{
    uint64_t wake_ms = run_the_cell_down();
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    const uint32_t frames = g_panel.frames;
    const uint32_t modes = g_told.modes;
    for (uint32_t i = 1u; i <= 3u; ++i) {
        boot_at(g_clock.now_ms + i * HOUR_MS);
        HAC_CHECK_EQ_INT(screen(), SCREEN_BATTERY_EMPTY);
        g_touch = DIAG_DEVICE_RUNNING;
        fake_finger_tap(&g_finger, on_the_corner(), g_clock.now_ms);
        HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
        HAC_CHECK_EQ_U64(wake_ms, APP_CORE_NO_DEADLINE);
    }
    HAC_CHECK_EQ_INT(g_told.taps, 0);
    HAC_CHECK_EQ_INT(g_told.modes, modes);  // the same mode after a sleep is no change
    HAC_CHECK_EQ_INT(g_room.reads, 0);      // since the boots: a sensor asleep keeps no count
    HAC_CHECK(g_room.asleep);
    HAC_CHECK_EQ_INT(g_panel.frames, frames);
}

static void usb_brings_the_home_screen_and_the_measurements_back(void)
{
    uint64_t wake_ms = run_the_cell_down();
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    adp_power_sim_set(&g_power_port, POWER_SOURCE_USB, 4220u);
    boot_at(g_clock.now_ms + 24u * HOUR_MS);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_ON_USB);
    HAC_CHECK_EQ_INT(screen(), SCREEN_HOME);
    HAC_CHECK_EQ_INT(g_panel.fulls, 3);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
    HAC_CHECK_EQ_INT(g_room.inits, 1);
    HAC_CHECK_EQ_INT(g_room.reads, 1);  // the first since it woke
}

// The state that could not be stored: the device stays awake, its sensor asleep already.
// USB gets it back there too.
static void a_sensor_put_to_sleep_for_a_sleep_that_did_not_come_comes_back(void)
{
    uint64_t wake_ms = run_the_cell_down();
    g_storage.port.retained_set = broken_retained_set;
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_NOT_STORED);
    HAC_CHECK(g_room.asleep);
    const uint32_t reads = g_room.reads;
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_NOT_STORED);
    HAC_CHECK_EQ_INT(g_room.reads, reads);

    adp_power_sim_set(&g_power_port, POWER_SOURCE_USB, 4220u);
    run_until(g_clock.now_ms + MINUTE_MS);
    HAC_CHECK(!g_room.asleep);
    HAC_CHECK(g_room.reads > reads);
}

// A panel that fails is no reason to drain the cell: a few tries, seconds apart, and the
// sleep. The button's next wake tries again.
static void a_last_frame_that_fails_does_not_hold_the_sleep_up(void)
{
    uint64_t wake_ms = run_the_cell_down();
    const uint64_t from_ms = g_clock.now_ms;
    g_panel.failures_left = APP_CORE_FRAME_TRIES;
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_SCREEN);
    (void)until_it_may_sleep(&wake_ms);
    HAC_CHECK_EQ_U64(wake_ms, APP_CORE_NO_DEADLINE);
    HAC_CHECK_EQ_INT(g_told.ended[APP_REDRAW_FAILED], APP_CORE_FRAME_TRIES);
    // The backoff's first two waits, and three flushes.
    HAC_CHECK(g_clock.now_ms - from_ms <= 3u * SECOND_MS + 3u * FAKE_PANEL_FULL_MS);

    const uint32_t shown = g_told.ended[APP_REDRAW_SHOWN];
    boot_at(g_clock.now_ms + HOUR_MS);
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    HAC_CHECK_EQ_INT(g_told.ended[APP_REDRAW_SHOWN], shown + 1u);
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
}

// A panel that had failed for hours before has not used the last frame's tries up.
static void the_last_frame_has_tries_of_its_own(void)
{
    start_on_battery();
    g_panel.failures_left = FAKE_PANEL_FAILS_FOR_EVER;
    live_on_battery_until(6u * HOUR_MS);
    adp_power_sim_set(&g_power_port, POWER_SOURCE_BATTERY, POWER_POLICY_CRITICAL_MV - 100u);
    uint32_t before = g_panel.flushes;
    uint64_t wake_ms = 0u;
    (void)until_it_may_sleep(&wake_ms);
    while (wake_ms != APP_CORE_NO_DEADLINE && g_clock.now_ms < 12u * HOUR_MS) {
        boot_at(wake_ms);
        before = g_panel.flushes;
        (void)until_it_may_sleep(&wake_ms);
    }
    HAC_CHECK_EQ_U64(wake_ms, APP_CORE_NO_DEADLINE);
    HAC_CHECK_EQ_INT(screen(), SCREEN_BATTERY_EMPTY);
    HAC_CHECK_EQ_INT(g_panel.flushes, before + APP_CORE_FRAME_TRIES);
}

// Nothing is cut short: the measurement is collected, the session closed with its goodbye,
// and only then is the panel driven.
static void what_was_under_way_ends_before_the_last_frame(void)
{
    start_reporting_on_battery();
    g_room.ready_in_ms = 5u * SECOND_MS;
    uint64_t wake_ms = 0u;
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK_EQ_INT(g_told.states, 1);
    // What the next wake measures is news enough for a report.
    fake_clock_advance(&g_clock, wake_ms - g_clock.now_ms);
    g_room.co2_ppm += 400.0f;
    (void)app_core_step(&g_core);
    fake_clock_advance(&g_clock, 5u * SECOND_MS);
    (void)app_core_step(&g_core);
    HAC_CHECK(reporter_busy(&g_reporter));
    const uint32_t reads = g_room.reads;
    sensor_manager_measure_now(&g_sensors, g_room.port.id);
    (void)app_core_step(&g_core);
    const uint32_t flushes = g_panel.flushes;

    the_cell_is_empty_now();
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_NETWORK);
    HAC_CHECK_EQ_INT(g_panel.flushes, flushes);
    HAC_CHECK(awake_until_it_may_sleep(&wake_ms) < 30u * SECOND_MS);
    HAC_CHECK_EQ_U64(wake_ms, APP_CORE_NO_DEADLINE);
    HAC_CHECK_EQ_INT(g_room.reads, reads + 1u);
    HAC_CHECK_EQ_INT(g_told.states, 2);
    HAC_CHECK_EQ_INT(network(), NET_DOWN);
    HAC_CHECK_EQ_INT(g_broker.wills_published, 0);
    HAC_CHECK_EQ_INT(g_panel.flushes, flushes + 1u);
    HAC_CHECK_EQ_INT(screen(), SCREEN_BATTERY_EMPTY);
}

// A report that is owed is not begun: the radio's current is what empties a cell fastest.
static void no_report_begins_on_an_empty_cell(void)
{
    start_reporting_on_battery();
    uint64_t wake_ms = 0u;
    (void)awake_until_it_may_sleep(&wake_ms);
    HAC_CHECK_EQ_INT(g_told.states, 1);
    the_cell_is_empty_now();
    fake_clock_advance(&g_clock, 3u * HOUR_MS);  // hours after the next was due
    HAC_CHECK_EQ_INT(step_and_ask(&wake_ms), APP_SLEEP_READY);
    HAC_CHECK_EQ_INT(g_told.states, 1);
    HAC_CHECK_EQ_INT(network(), NET_DOWN);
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
    HAC_RUN(a_failed_redraw_is_tried_again_after_the_sleep);
    HAC_RUN(without_a_block_to_believe_it_starts_from_nothing);
    HAC_RUN(it_shows_then_reports_then_sleeps);
    HAC_RUN(a_wake_shows_and_reports_what_it_measured);
    HAC_RUN(a_quiet_wake_draws_and_reports_nothing);
    HAC_RUN(how_a_report_failed_is_on_the_glass_before_the_sleep);
    HAC_RUN(it_waits_for_every_sensor_that_is_due);
    HAC_RUN(somebody_waiting_does_not_wait_for_a_reading);
    HAC_RUN(a_report_under_way_goes_on_through_a_measurement);
    HAC_RUN(nobody_need_be_told);
    HAC_RUN(co2_on_the_move_is_measured_again_and_told);
    HAC_RUN(an_empty_cell_is_left_alone);
    HAC_RUN(the_button_starts_nothing_on_an_empty_cell);
    HAC_RUN(usb_brings_the_home_screen_and_the_measurements_back);
    HAC_RUN(a_last_frame_that_fails_does_not_hold_the_sleep_up);
    HAC_RUN(the_last_frame_has_tries_of_its_own);
    HAC_RUN(what_was_under_way_ends_before_the_last_frame);
    HAC_RUN(no_report_begins_on_an_empty_cell);
    HAC_RUN(a_sensor_put_to_sleep_for_a_sleep_that_did_not_come_comes_back);
    HAC_RUN(a_report_waits_for_the_next_co2_measurement);
    HAC_RUN(so_does_the_next_try_after_a_failure);
    HAC_RUN(with_a_co2_sensor_that_fails_a_report_waits_for_nothing);
    HAC_RUN(the_first_report_on_a_battery_does_not_wait);
    HAC_RUN(numbers_newer_than_the_last_report_say_so_until_the_next);
    HAC_RUN(numbers_that_nobody_is_to_have_stay_marked);
    HAC_RUN(a_redraw_that_a_report_follows_says_nothing_of_it);
    HAC_RUN(only_a_redraw_of_other_numbers_says_so);
    HAC_RUN(a_failed_report_is_not_covered_by_newer_numbers);
    HAC_RUN(on_usb_nothing_is_behind);
    HAC_RUN(without_a_sensor_it_still_wakes_to_report);
    HAC_RUN(with_nowhere_to_sleep_a_battery_is_used_as_usb_is);
    HAC_RUN(the_glass_says_whether_touch_works);
    HAC_RUN(the_glass_says_what_the_device_is_to_a_pc);
    HAC_RUN(a_pc_gone_for_a_moment_stays_on_the_glass);
    HAC_RUN(a_pc_gone_for_longer_leaves_the_glass);
    HAC_RUN(without_a_cable_there_is_no_pc);
    HAC_RUN(the_sign_is_gone_before_the_sleep);
    HAC_RUN(the_sign_goes_though_a_redraw_has_just_been);
    HAC_RUN(the_sign_waits_for_no_reading);
    HAC_RUN(a_touch_that_failed_is_said_until_it_answers);
    HAC_RUN(usb_brings_the_sign_back);
    HAC_RUN(a_sign_that_does_not_go_keeps_nobody_awake);
    HAC_RUN(left_alone_it_goes_home_and_to_sleep_in_one_redraw);
    HAC_RUN(closed_by_a_tap_it_stays_for_another);
    HAC_RUN(a_tap_before_the_sleep_keeps_the_sign);
    HAC_RUN(without_a_sleep_the_sign_stays);
    HAC_RUN(the_glass_says_what_the_device_does_with_its_card);
    HAC_RUN(a_warning_of_little_room_outlives_a_sleep);
    HAC_RUN(a_card_is_given_up_from_its_page);
    HAC_RUN(without_a_hook_nothing_is_asked_of_the_card);
    HAC_RUN(the_setup_opens_after_its_page_and_closes_with_it);
    HAC_RUN(a_page_that_is_not_drawn_opens_no_setup);
    HAC_RUN(a_firmware_update_ends_the_setup);
    HAC_RUN(without_a_hook_nothing_is_set_up);
    HAC_RUN(on_a_battery_no_report_begins_while_the_setup_is_up);
    HAC_RUN(a_tap_installs_what_is_offered);
    HAC_RUN(an_offer_that_changed_under_the_finger_is_not_installed);
    HAC_RUN(home_assistant_installs_it_as_a_tap_does);
    HAC_RUN(what_cannot_begin_is_a_failure_on_the_screen);
    HAC_RUN(without_a_hook_nothing_is_installed);
    HAC_RUN(on_a_battery_a_tap_brings_the_network_up_and_keeps_it);
    HAC_RUN(on_a_battery_a_report_that_finds_the_command_goes_on);
    HAC_RUN(nothing_is_installed_from_an_empty_cell);
    HAC_RUN(a_dead_panel_is_tried_once_an_hour);
    HAC_RUN(the_first_frame_may_come_after_sleeps);
    HAC_RUN(a_supply_or_a_person_that_comes_has_it_tried_at_once);
    HAC_RUN(a_tap_on_a_dead_panel_keeps_nobody_awake);
    HAC_RUN(a_choice_is_in_force_at_once_and_after_a_restart);
    HAC_RUN(a_picture_is_two_choices_and_one_redraw);
    HAC_RUN(a_choice_that_cannot_be_kept_is_in_force_all_the_same);
    HAC_RUN(a_choice_goes_through_a_deep_sleep);
    HAC_RUN(a_restart_takes_the_look_from_the_flash);
    HAC_RUN(one_reading_a_minute_is_recorded);
    HAC_RUN(without_the_time_nothing_is_recorded);
    HAC_RUN(a_history_that_fails_stops_nothing);
    HAC_RUN(the_graph_grows_while_it_is_looked_at);
    HAC_RUN(a_wake_makes_one_record_of_all_it_measured);
    HAC_RUN(a_record_waits_for_every_sensor_that_is_due);
    HAC_RUN(every_reason_has_a_name);
    return hac_test_summary();
}
