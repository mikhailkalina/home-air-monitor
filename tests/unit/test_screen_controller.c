// SPDX-License-Identifier: Apache-2.0
//
// The screen controller (core/app/screen_controller.h) with the real update
// policy on the fake clock: a tap on the stripes, on a reading or on a line of the menu switches
// the screen and its redraw goes out at once, as a full refresh, and one on an option is the
// caller's to carry out and a partial one; the diagnostics screen redraws only
// when what it says changes, and then at once, is looked at every second
// while it is up, and so is what is said of the card, whose page asks for one or gives it up, and
// of the network, whose setup is up for as long as its page is on the glass, and of a newer
// firmware, whose page hands back the version that it offers; a history redraws for another period
// and for a new record; all of them go home after their timeouts -- kept up by any touch -- and a
// redraw that carried a tap reports the latency from the finger's lift to the end of the flush.

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "adp_flash_host.h"
#include "app/screen_controller.h"
#include "app/update_policy.h"
#include "fake_clock.h"
#include "fingers.h"
#include "frame/framebuffer.h"
#include "hac_test.h"
#include "history/history.h"
#include "ui/home_layout.h"
#include "ui/language.h"
#include "ui/menu_parts.h"
#include "ui/screen_menu.h"
#include "ui/view_model.h"

#define PANEL_W 960u
#define PANEL_H 540u
#define FULL_MS 3300u

static fake_clock_t g_clock;
static update_policy_t g_policy;
static screen_controller_t g_sc;
static air_reading_t g_reading;
static look_t g_look;
static sensor_manager_t g_mgr;
static sensor_source_t g_src = {.name = "scd4x", .id = 1u};
static card_facts_t g_card;
static network_facts_t g_given;
static reporter_status_t g_reporter;
static firmware_facts_t g_firmware;
static time_zone_t g_zone;
static uint8_t g_pixels[PANEL_W / 2u * PANEL_H];
static framebuffer_t g_fb;

#define FLASH_SECTORS 4u
#define WALL_MS 1790000000000u  // some time in 2026, at now_ms() = 0
static uint8_t g_flash_bytes[FLASH_SECTORS * ADP_FLASH_HOST_SECTOR_BYTES];
static adp_flash_host_t g_flash;
static history_t g_history;

static screen_inputs_t inputs(void)
{
    screen_inputs_t in;
    memset(&in, 0, sizeof(in));
    in.reading = &g_reading;
    in.now_ms = g_clock.now_ms;
    in.zone = &g_zone;
    in.look = &g_look;
    in.sensors = &g_mgr;
    in.history = &g_history;
    in.card = g_card;
    in.given = g_given;
    in.network = &g_reporter;
    in.firmware = g_firmware;
    return in;
}

static void setup(void)
{
    fake_clock_init(&g_clock);
    fake_clock_advance(&g_clock, 10000u);
    const update_policy_config_t cfg = update_policy_config_default();  // one redraw per 5 s
    const update_policy_limits_t limits = {.min_full_refresh_interval_ms = 60000u,
                                           .max_partial_refreshes_before_full = 20u};
    update_policy_init(&g_policy, fake_clock_port(&g_clock), &cfg, &limits);
    const screen_controller_config_t sc_cfg = screen_controller_config_default();
    screen_controller_init(&g_sc, &sc_cfg);
    air_reading_init(&g_reading);
    g_look = look_default();
    g_reading.air.co2_ppm = measurement_ok(700.0f, g_clock.now_ms, 1u);
    memset(&g_card, 0, sizeof(g_card));
    memset(&g_given, 0, sizeof(g_given));
    memset(&g_reporter, 0, sizeof(g_reporter));
    memset(&g_firmware, 0, sizeof(g_firmware));
    memset(&g_mgr, 0, sizeof(g_mgr));
    g_mgr.count = 1u;
    g_mgr.slots[0].source = &g_src;
    g_mgr.slots[0].state = SENSOR_SLOT_IDLE;
    g_mgr.slots[0].ever_ready = true;
    g_mgr.slots[0].inits = 1u;
    g_zone = time_zone_eu(120);
    framebuffer_init(&g_fb, g_pixels, sizeof(g_pixels), PANEL_W, PANEL_H, PIXFMT_GRAY4);
    memset(g_flash_bytes, PORT_FLASH_ERASED, sizeof(g_flash_bytes));
    adp_flash_host_init(&g_flash, g_flash_bytes, FLASH_SECTORS);
    history_init(&g_history, adp_flash_host_port(&g_flash));
}

// One pass of a loop: evaluate, and if due, render, "flush" (taking
// `flush_ms` on the clock) and commit. Returns the decision.
static update_decision_t pass(uint64_t flush_ms, screen_redraw_note_t *note)
{
    const screen_inputs_t in = inputs();
    update_decision_t d;
    screen_controller_evaluate(&g_sc, &g_policy, &in, &d);
    memset(note, 0, sizeof(*note));
    if (d.action != UPDATE_NONE) {
        screen_controller_render(&g_sc, &g_fb, &in);
        fake_clock_advance(&g_clock, flush_ms);
        update_policy_commit(&g_policy, &g_reading, &d);
        screen_controller_committed(&g_sc, g_clock.now_ms, note);
    }
    return d;
}

#define TAP_MS 100u

static screen_tap_t tap(finger_at_t at)
{
    const input_event_t down = {
        .kind = INPUT_TOUCH_DOWN, .x = at.x, .y = at.y, .ts_ms = g_clock.now_ms};
    HAC_CHECK_EQ_INT(screen_controller_input(&g_sc, &g_policy, &down).kind, SCREEN_TAP_NOTHING);
    fake_clock_advance(&g_clock, TAP_MS);
    const input_event_t up = {
        .kind = INPUT_TOUCH_UP, .x = at.x, .y = at.y, .ts_ms = g_clock.now_ms};
    return screen_controller_input(&g_sc, &g_policy, &up);
}

// Through the menu, as a person goes; its last redraw is still to come.
static void ask_for_the_diagnostics(void)
{
    screen_redraw_note_t note;
    HAC_CHECK_EQ_INT(tap(on_the_corner()).kind, SCREEN_TAP_CHANGES);
    (void)pass(FULL_MS, &note);
    HAC_CHECK_EQ_INT(note.screen, SCREEN_MENU);
    HAC_CHECK_EQ_INT(tap(on_diagnostics()).kind, SCREEN_TAP_CHANGES);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_DIAGNOSTICS);
}

static void a_tap_switches_the_screen_at_once_as_a_full_refresh(void)
{
    setup();
    screen_redraw_note_t note;
    update_decision_t d = pass(3300u, &note);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK(!note.screen_changed);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_HOME);
    uint8_t *home = malloc(sizeof(g_pixels));
    HAC_CHECK(home != NULL);
    memcpy(home, g_pixels, sizeof(g_pixels));

    // A second after the first frame -- inside the 5 s cycle a reading would
    // wait out -- a tap.
    fake_clock_advance(&g_clock, 1000u);
    const uint64_t lifted = g_clock.now_ms + TAP_MS;
    HAC_CHECK_EQ_INT(tap(on_the_corner()).kind, SCREEN_TAP_CHANGES);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_MENU);
    d = pass(FULL_MS, &note);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);  // a second after the first frame's
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_REQUEST);
    HAC_CHECK_EQ_INT((int)update_policy_partials_since_full(&g_policy), 0);
    HAC_CHECK(note.screen_changed);
    HAC_CHECK_EQ_INT(note.by, SCREEN_BY_TAP);
    HAC_CHECK_EQ_INT(note.screen, SCREEN_MENU);
    HAC_CHECK_EQ_U64(note.latency_ms, FULL_MS);  // the lift to the end of the flush
    HAC_CHECK_EQ_U64(g_clock.now_ms - lifted, FULL_MS);
    HAC_CHECK(memcmp(home, g_pixels, sizeof(g_pixels)) != 0);  // another picture

    // Nothing it shows has changed: no redraw.
    fake_clock_advance(&g_clock, 6000u);
    g_reading.air.co2_ppm =
        measurement_ok(950.0f, g_clock.now_ms, 1u);  // the home screen's business
    d = pass(0u, &note);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);

    // The same place goes home, the home screen drawn afresh -- fully, the budget
    // started over.
    HAC_CHECK_EQ_INT(tap(on_the_corner()).kind, SCREEN_TAP_CHANGES);
    d = pass(3300u, &note);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_REQUEST);
    HAC_CHECK_EQ_INT((int)update_policy_partials_since_full(&g_policy), 0);
    HAC_CHECK_EQ_INT(note.screen, SCREEN_HOME);
    HAC_CHECK_EQ_INT(note.by, SCREEN_BY_TAP);
    free(home);
}

static void the_diagnostics_screen_redraws_when_what_it_says_changes(void)
{
    setup();
    screen_redraw_note_t note;
    (void)pass(3300u, &note);
    fake_clock_advance(&g_clock, 6000u);
    ask_for_the_diagnostics();
    (void)pass(1200u, &note);

    // A source fails a second after the screen came: a partial redraw at
    // once, not held to the sensor cycle (docs/adr/0038's amendment).
    g_mgr.slots[0].failing = true;
    g_mgr.slots[0].failures = 1u;
    fake_clock_advance(&g_clock, 1000u);
    update_decision_t d = pass(500u, &note);
    HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_STATUS);
    HAC_CHECK(!d.held_for_redraw_interval);
    HAC_CHECK(!note.screen_changed);
    // Nothing more to say: nothing drawn.
    d = pass(500u, &note);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
    // Another failure 100 ms after that redraw: at once again.
    g_mgr.slots[0].failures = 2u;
    fake_clock_advance(&g_clock, 100u);
    d = pass(500u, &note);
    HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_STATUS);
    d = pass(500u, &note);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
}

static void the_diagnostics_screen_goes_home_untouched_and_touches_keep_it(void)
{
    setup();
    screen_redraw_note_t note;
    (void)pass(3300u, &note);
    HAC_CHECK_EQ_U64(screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms),
                     SCREEN_CONTROLLER_NO_DEADLINE);
    ask_for_the_diagnostics();
    const uint64_t lifted = g_clock.now_ms;
    (void)pass(1200u, &note);

    // While it is up the loop looks at it every second, well before the
    // timeout (docs/adr/0038's amendment).
    HAC_CHECK_EQ_U64(screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms),
                     g_clock.now_ms + SCREEN_CONTROLLER_LOOK_MS);
    HAC_CHECK(g_clock.now_ms + SCREEN_CONTROLLER_LOOK_MS <
              lifted + SCREEN_CONTROLLER_DEFAULT_DIAGNOSTICS_TIMEOUT_MS);

    // A drag across the glass half way: not a tap, but a touch -- the
    // timeout starts again from it.
    fake_clock_advance(&g_clock, 30000u);
    input_event_t ev = {.kind = INPUT_TOUCH_DOWN, .x = 100u, .y = 100u, .ts_ms = g_clock.now_ms};
    (void)screen_controller_input(&g_sc, &g_policy, &ev);
    ev.kind = INPUT_TOUCH_MOVE;
    ev.x = 400u;
    (void)screen_controller_input(&g_sc, &g_policy, &ev);
    ev.kind = INPUT_TOUCH_UP;
    HAC_CHECK_EQ_INT(screen_controller_input(&g_sc, &g_policy, &ev).kind, SCREEN_TAP_NOTHING);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_DIAGNOSTICS);
    const uint64_t due = g_clock.now_ms + SCREEN_CONTROLLER_DEFAULT_DIAGNOSTICS_TIMEOUT_MS;

    // Untouched from the original tap's timeout on: still up.
    fake_clock_advance(&g_clock,
                       lifted + SCREEN_CONTROLLER_DEFAULT_DIAGNOSTICS_TIMEOUT_MS - g_clock.now_ms);
    HAC_CHECK_EQ_U64(screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms),
                     g_clock.now_ms + SCREEN_CONTROLLER_LOOK_MS);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_DIAGNOSTICS);

    // Within a look of the timeout, the timeout is the deadline.
    fake_clock_advance(&g_clock, due - g_clock.now_ms - 1u);
    HAC_CHECK_EQ_U64(screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms), due);
    fake_clock_advance(&g_clock, 1u);
    HAC_CHECK_EQ_U64(screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms),
                     SCREEN_CONTROLLER_NO_DEADLINE);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_HOME);
    const update_decision_t d = pass(3300u, &note);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);  // the timeout's change is full too
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_REQUEST);
    HAC_CHECK(note.screen_changed);
    HAC_CHECK_EQ_INT(note.by, SCREEN_BY_TIMEOUT);
    HAC_CHECK_EQ_INT((int)g_sc.timeouts, 1);
}

static void taps_before_the_first_frame_are_part_of_it(void)
{
    setup();
    (void)tap(on_the_corner());
    screen_redraw_note_t note;
    const update_decision_t d = pass(3300u, &note);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_FIRST_FRAME);
    HAC_CHECK(note.screen_changed);
    HAC_CHECK_EQ_INT(note.screen, SCREEN_MENU);
}

static void firmware_update_locks_touch_and_shows_each_stage_without_waiting_for_a_cycle(void)
{
    setup();
    screen_redraw_note_t note;
    (void)pass(3300u, &note);
    ask_for_the_diagnostics();
    (void)pass(3300u, &note);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_DIAGNOSTICS);
    const uint32_t taps_before = g_sc.taps;

    // A gesture began on diagnostics before the update took over.
    const input_event_t down = {
        .kind = INPUT_TOUCH_DOWN, .x = 10u, .y = 10u, .ts_ms = g_clock.now_ms};
    (void)screen_controller_input(&g_sc, &g_policy, &down);
    firmware_update_progress_t progress = {.stage = FIRMWARE_UPDATE_CHECKING,
                                           .total_bytes = 1000000u};
    screen_controller_firmware_update(&g_sc, &g_policy, &progress, g_clock.now_ms);
    update_decision_t d = pass(0u, &note);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_FIRMWARE_UPDATE);
    HAC_CHECK(note.screen_changed);

    // Both a queued lift and fresh complete taps are ignored. The ordinary
    // diagnostics timeout cannot replace the update, however long it takes.
    input_event_t up = {.kind = INPUT_TOUCH_UP, .x = 10u, .y = 10u, .ts_ms = g_clock.now_ms + 1u};
    HAC_CHECK_EQ_INT(screen_controller_input(&g_sc, &g_policy, &up).kind, SCREEN_TAP_NOTHING);
    fake_clock_advance(&g_clock, SCREEN_CONTROLLER_DEFAULT_DIAGNOSTICS_TIMEOUT_MS + 1u);
    HAC_CHECK_EQ_U64(screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms),
                     SCREEN_CONTROLLER_NO_DEADLINE);

    const firmware_update_stage_t stages[] = {FIRMWARE_UPDATE_WRITING, FIRMWARE_UPDATE_VERIFYING,
                                              FIRMWARE_UPDATE_FINALIZING,
                                              FIRMWARE_UPDATE_RESTARTING};
    for (size_t i = 0u; i < sizeof(stages) / sizeof(stages[0]); ++i) {
        progress.stage = stages[i];
        progress.written_bytes = i == 0u ? 500000u : progress.total_bytes;
        screen_controller_firmware_update(&g_sc, &g_policy, &progress, g_clock.now_ms);
        d = pass(0u, &note);
        HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
        HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_STATUS);
        HAC_CHECK_EQ_INT(tap(on_the_corner()).kind, SCREEN_TAP_NOTHING);
        HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_FIRMWARE_UPDATE);
        HAC_CHECK_EQ_INT((int)g_sc.taps, (int)taps_before);
        d = pass(0u, &note);
        HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
    }
}

static void firmware_update_errors_unlock_touch_without_replaying_old_gestures(void)
{
    const firmware_update_stage_t errors[] = {FIRMWARE_UPDATE_FAILED, FIRMWARE_UPDATE_REFUSED};
    for (size_t i = 0u; i < sizeof(errors) / sizeof(errors[0]); ++i) {
        setup();
        screen_redraw_note_t note;
        firmware_update_progress_t progress = {.stage = FIRMWARE_UPDATE_CHECKING};
        screen_controller_firmware_update(&g_sc, &g_policy, &progress, g_clock.now_ms);
        // An update screen can itself be the boot's very first full frame.
        update_decision_t d = pass(0u, &note);
        HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
        HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_FIRST_FRAME);
        (void)tap(on_the_corner());
        const uint64_t old_touch_ms = g_clock.now_ms;
        fake_clock_advance(&g_clock, 1u);
        progress.stage = errors[i];
        screen_controller_firmware_update(&g_sc, &g_policy, &progress, g_clock.now_ms);
        d = pass(0u, &note);
        HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);

        // A whole queued tap from while the update was active, and an orphan
        // lift after it, must not dismiss the failure or switch to diagnostics.
        input_event_t ev = {.kind = INPUT_TOUCH_DOWN, .ts_ms = old_touch_ms - 50u};
        HAC_CHECK_EQ_INT(screen_controller_input(&g_sc, &g_policy, &ev).kind, SCREEN_TAP_NOTHING);
        ev.kind = INPUT_TOUCH_UP;
        ev.ts_ms = old_touch_ms;
        HAC_CHECK_EQ_INT(screen_controller_input(&g_sc, &g_policy, &ev).kind, SCREEN_TAP_NOTHING);
        ev.ts_ms = g_clock.now_ms + 1u;
        HAC_CHECK_EQ_INT(screen_controller_input(&g_sc, &g_policy, &ev).kind, SCREEN_TAP_NOTHING);
        HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_FIRMWARE_UPDATE);
        fake_clock_advance(&g_clock, 2u);
        HAC_CHECK_EQ_INT(tap(on_a_reading()).kind, SCREEN_TAP_CHANGES);  // anywhere
        d = pass(0u, &note);
        HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
        HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_HOME);
    }
}

static void firmware_update_failure_times_out_and_full_only_panels_show_progress(void)
{
    setup();
    g_policy.limits.max_partial_refreshes_before_full = 0u;
    screen_redraw_note_t note;
    firmware_update_progress_t progress = {.stage = FIRMWARE_UPDATE_CHECKING, .total_bytes = 100u};
    screen_controller_firmware_update(&g_sc, &g_policy, &progress, g_clock.now_ms);
    HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_FULL);
    progress.stage = FIRMWARE_UPDATE_WRITING;
    progress.written_bytes = 50u;
    screen_controller_firmware_update(&g_sc, &g_policy, &progress, g_clock.now_ms);
    HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_FULL);
    progress.stage = FIRMWARE_UPDATE_FAILED;
    screen_controller_firmware_update(&g_sc, &g_policy, &progress, g_clock.now_ms);
    HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_FULL);
    const uint64_t due = g_clock.now_ms + SCREEN_CONTROLLER_UPDATE_ERROR_TIMEOUT_MS;
    fake_clock_advance(&g_clock, SCREEN_CONTROLLER_UPDATE_ERROR_TIMEOUT_MS - 1u);
    HAC_CHECK_EQ_U64(screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms), due);
    fake_clock_advance(&g_clock, 1u);
    HAC_CHECK_EQ_U64(screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms),
                     SCREEN_CONTROLLER_NO_DEADLINE);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_HOME);
    HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_FULL);
}

// Everything the loops hand over for the diagnostics screen gets to it.
static void the_diagnostics_screen_gets_all_it_is_given(void)
{
    setup();
    ask_for_the_diagnostics();
    g_reading.wall_time_ms = 1792148862000u;  // 2026-10-16T11:07:42Z, summer time in g_zone
    reporter_status_t network;
    memset(&network, 0, sizeof(network));
    network.link = LINK_ONLINE;
    network.state = REPORTER_ONLINE;
    network.state_messages = 412u;
    network.published = true;
    network.last_published_ms = g_clock.now_ms;
    screen_inputs_t in = inputs();
    in.recorder.present = true;
    in.recorder.state = RECORDER_ON;
    in.card = (card_facts_t){.medium = CARD_MEDIUM_THERE, .type = "SDHC", .capacity_mb = 14772u};
    in.clock_source = "sntp";
    in.network = &network;
    in.touch.state = DIAG_DEVICE_RUNNING;
    in.rtc.state = DIAG_DEVICE_NO_TIME;
    update_decision_t d;
    screen_controller_evaluate(&g_sc, &g_policy, &in, &d);
    const diag_view_t *v = &g_sc.pending_diag;
    HAC_CHECK_EQ_INT(v->slot_count, 1);
    HAC_CHECK(strcmp(v->fields[VM_FIELD_CO2].source, "scd4x") == 0);
    HAC_CHECK(strcmp(v->card_state, "recording") == 0);
    HAC_CHECK(strcmp(v->card_size, "SDHC 14.4 GB") == 0);
    HAC_CHECK(strcmp(v->clock_source, "sntp") == 0);
    HAC_CHECK(strcmp(v->broker_state, "online") == 0);
    HAC_CHECK(strcmp(v->sent, "sent 412") == 0);
    HAC_CHECK(strcmp(v->last, "last 14:07") == 0);
    HAC_CHECK_EQ_INT(v->device_count, 2);

    // Without a recorder its state says nothing.
    in.recorder.present = false;
    screen_controller_evaluate(&g_sc, &g_policy, &in, &d);
    HAC_CHECK(strcmp(g_sc.pending_diag.card_state, "off") == 0);
}

// An empty cell's screen is drawn once, full, takes home's place for whatever goes home,
// and answers no touch.
static void on_an_empty_cell_its_screen_takes_homes_place(void)
{
    setup();
    screen_redraw_note_t note;
    (void)pass(3300u, &note);
    screen_controller_cell_empty(&g_sc, &g_policy, false, g_clock.now_ms);
    HAC_CHECK(screen_controller_at_rest(&g_sc));  // it was not: nothing changes
    HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_NONE);

    ask_for_the_diagnostics();
    (void)pass(3300u, &note);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_DIAGNOSTICS);
    screen_controller_cell_empty(&g_sc, &g_policy, true, g_clock.now_ms);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_BATTERY_EMPTY);
    HAC_CHECK(!screen_controller_at_rest(&g_sc));
    const update_decision_t d = pass(3300u, &note);
    HAC_CHECK_EQ_INT(d.action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(d.reason, UPDATE_REASON_REQUEST);
    HAC_CHECK(note.screen_changed);
    HAC_CHECK_EQ_INT(note.by, SCREEN_BY_SUPPLY);
    HAC_CHECK_EQ_INT(note.screen, SCREEN_BATTERY_EMPTY);
    HAC_CHECK(screen_controller_at_rest(&g_sc));

    // It stays: whatever the reading does, however long, and whoever touches it.
    screen_controller_cell_empty(&g_sc, &g_policy, true, g_clock.now_ms);
    fake_clock_advance(&g_clock, 3600000u);
    g_reading.air.co2_ppm = measurement_ok(2000.0f, g_clock.now_ms, 1u);
    HAC_CHECK_EQ_U64(screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms),
                     SCREEN_CONTROLLER_NO_DEADLINE);
    HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_NONE);
    const uint32_t taps = g_sc.taps;
    (void)tap(on_the_corner());
    HAC_CHECK_EQ_INT(g_sc.taps, taps);
    HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_NONE);

    screen_controller_cell_empty(&g_sc, &g_policy, false, g_clock.now_ms);
    HAC_CHECK_EQ_INT(pass(3300u, &note).action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(note.screen, SCREEN_HOME);
}

// An update that is up is not taken off the glass: what follows it is.
static void an_update_is_over_before_the_empty_cells_screen(void)
{
    setup();
    screen_redraw_note_t note;
    const firmware_update_progress_t refused = {.stage = FIRMWARE_UPDATE_REFUSED};
    for (unsigned by_tap = 0u; by_tap < 2u; ++by_tap) {
        screen_controller_firmware_update(&g_sc, &g_policy, &refused, g_clock.now_ms);
        (void)pass(3300u, &note);
        HAC_CHECK_EQ_INT(note.by, SCREEN_BY_FIRMWARE);
        screen_controller_cell_empty(&g_sc, &g_policy, true, g_clock.now_ms);
        HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_FIRMWARE_UPDATE);
        HAC_CHECK(!screen_controller_at_rest(&g_sc));
        if (by_tap != 0u) {
            (void)tap(on_the_corner());
        } else {
            fake_clock_advance(&g_clock, SCREEN_CONTROLLER_UPDATE_ERROR_TIMEOUT_MS);
            (void)screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms);
        }
        HAC_CHECK_EQ_INT(pass(3300u, &note).action, UPDATE_FULL);
        HAC_CHECK_EQ_INT(note.screen, SCREEN_BATTERY_EMPTY);
        HAC_CHECK_EQ_INT(note.by, (by_tap != 0u) ? SCREEN_BY_TAP : SCREEN_BY_TIMEOUT);
        screen_controller_cell_empty(&g_sc, &g_policy, false, g_clock.now_ms);
        (void)pass(3300u, &note);
    }
}

// After a deep sleep the glass has the screen already; only a redraw that never got there
// is still asked for.
static void after_a_sleep_the_screen_is_the_one_on_the_glass(void)
{
    setup();
    screen_redraw_note_t note;
    (void)pass(3300u, &note);
    screen_controller_resume(&g_sc, true);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_BATTERY_EMPTY);
    HAC_CHECK(screen_controller_at_rest(&g_sc));
    HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_NONE);
    update_policy_request(&g_policy);
    HAC_CHECK_EQ_INT(pass(3300u, &note).action, UPDATE_FULL);
    screen_controller_resume(&g_sc, false);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_HOME);
}

// --- the menu ----------------------------------------------------------------------

// Of the bar on the home screen the stripes alone answer: the title beside them is only a name.
static void a_tap_on_the_title_does_nothing(void)
{
    setup();
    screen_redraw_note_t note;
    (void)pass(FULL_MS, &note);
    HAC_CHECK_EQ_INT(tap(on_the_title()).kind, SCREEN_TAP_NOTHING);
    HAC_CHECK_EQ_INT(tap((finger_at_t){150u, 36u}).kind, SCREEN_TAP_NOTHING);
    HAC_CHECK_EQ_INT((int)g_sc.taps, 2);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_HOME);
    HAC_CHECK(screen_controller_at_rest(&g_sc));
    HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_NONE);
}

static void open_the_menu(void)
{
    screen_redraw_note_t note;
    setup();
    (void)pass(FULL_MS, &note);
    (void)tap(on_the_corner());
    (void)pass(FULL_MS, &note);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_MENU);
}

static void open_the_look(void)
{
    screen_redraw_note_t note;
    open_the_menu();
    HAC_CHECK_EQ_INT(tap(on_the_look()).kind, SCREEN_TAP_CHANGES);
    HAC_CHECK_EQ_INT(pass(FULL_MS, &note).action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(note.screen, SCREEN_LOOK);
}

static void one_tap_leads_to(finger_at_t at, screen_id_t screen)
{
    screen_redraw_note_t note;
    HAC_CHECK_EQ_INT(tap(at).kind, SCREEN_TAP_CHANGES);
    HAC_CHECK_EQ_INT(pass(FULL_MS, &note).action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(note.screen, screen);
    HAC_CHECK_EQ_INT(note.by, SCREEN_BY_TAP);
}

// The menu of now, whose lines say what is chosen, is what was drawn last.
static bool the_menu_is_drawn_in_the_look(void)
{
    static uint8_t menu[PANEL_W / 2u * PANEL_H];
    memcpy(menu, g_pixels, sizeof(menu));
    const char *const *words = language_of(&g_look)->words;
    screen_menu_render(&g_fb, &g_look, words[WORD_CARD_SEARCHING], words[WORD_NOT_SET_UP], "");
    return memcmp(menu, g_pixels, sizeof(menu)) == 0;
}

// What the controller hands back is the caller's to put in force; the page then shows it with
// a partial refresh, the way back with a full one, and the menu has it on its line.
static void a_choice_is_handed_back_and_shown_at_once(void)
{
    open_the_look();
    screen_redraw_note_t note;
    const screen_tap_t t = tap(on_option(LOOK_LAYOUT, LAYOUT_CLIMATE));
    HAC_CHECK_EQ_INT(t.kind, SCREEN_TAP_CHOOSES);
    HAC_CHECK_EQ_INT(t.item, LOOK_LAYOUT);
    HAC_CHECK_EQ_INT(t.option, LAYOUT_CLIMATE);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_LOOK);
    HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_NONE);  // not in force yet

    // As many in a row as there are: none is held, none counts against the budget.
    for (unsigned i = 0u; i < 30u; ++i) {
        g_look.chosen[LOOK_LAYOUT] = (uint8_t)(i % 2u);
        g_look.chosen[LOOK_STYLE] = (uint8_t)(1u + i % 2u);
        const update_decision_t d = pass(250u, &note);
        HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
        HAC_CHECK(!note.screen_changed);
        HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_NONE);
    }
    // The readings meanwhile draw nothing.
    g_reading.air.co2_ppm = measurement_ok(1900.0f, g_clock.now_ms, 1u);
    HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_NONE);

    one_tap_leads_to(on_back(), SCREEN_MENU);
    HAC_CHECK(the_menu_is_drawn_in_the_look());
    one_tap_leads_to(on_the_corner(), SCREEN_HOME);
    HAC_CHECK_EQ_INT((int)update_policy_partials_since_full(&g_policy), 0);
}

// The home screen in the look that was handed in: another picture for each style and layout.
static void the_home_screen_is_drawn_in_the_look_it_is_given(void)
{
    static uint8_t pictures[STYLE_COUNT * LAYOUT_COUNT][PANEL_W / 2u * PANEL_H];
    setup();
    for (unsigned i = 0u; i < STYLE_COUNT * LAYOUT_COUNT; ++i) {
        g_look.chosen[LOOK_STYLE] = (uint8_t)(i / LAYOUT_COUNT);
        g_look.chosen[LOOK_LAYOUT] = (uint8_t)(i % LAYOUT_COUNT);
        const screen_inputs_t in = inputs();
        screen_controller_render(&g_sc, &g_fb, &in);
        memcpy(pictures[i], g_pixels, sizeof(g_pixels));
        for (unsigned other = 0u; other < i; ++other) {
            HAC_CHECK(memcmp(pictures[i], pictures[other], sizeof(g_pixels)) != 0);
        }
    }
}

// These pages say nothing of the link, the supply or the air: whatever changes there
// while they are up is drawn on the home screen, when that is back -- by the house in their corner,
// from each of them.
static void nothing_but_the_page_itself_redraws_it_and_the_house_leads_home(void)
{
    static uint8_t after[PANEL_W / 2u * PANEL_H];
    const struct {
        screen_id_t screen;
        finger_at_t line;
    } pages[] = {{SCREEN_MENU, on_a_reading()},          {SCREEN_LOOK, on_the_look()},
                 {SCREEN_SENSORS, on_the_sensors()},     {SCREEN_LANGUAGES, on_the_languages()},
                 {SCREEN_DIAGNOSTICS, on_diagnostics()}, {SCREEN_FIRMWARE, on_the_firmware()}};
    for (size_t i = 0u; i < sizeof(pages) / sizeof(pages[0]); ++i) {
        open_the_menu();
        screen_redraw_note_t note;
        (void)tap(pages[i].line);
        (void)pass(FULL_MS, &note);
        HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), pages[i].screen);
        g_reading.link = LINK_NO_WIFI;
        g_reading.touch = TOUCH_FAILED;
        g_reading.usb = USB_LINK_SERIAL;
        HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_NONE);

        one_tap_leads_to(on_the_corner(), SCREEN_HOME);
        memcpy(after, g_pixels, sizeof(after));
        HAC_CHECK_EQ_INT(g_policy.kept.last_rendered.link, LINK_NO_WIFI);
        HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_NONE);
        const screen_inputs_t in = inputs();
        screen_controller_render(&g_sc, &g_fb, &in);
        HAC_CHECK(memcmp(after, g_pixels, sizeof(after)) == 0);
    }
}

static void a_tap_beside_the_options_does_nothing(void)
{
    open_the_look();
    screen_redraw_note_t note;
    HAC_CHECK_EQ_INT(tap(on_a_reading()).kind, SCREEN_TAP_NOTHING);
    HAC_CHECK_EQ_INT(tap(on_option(LOOK_LAYOUT, LAYOUT_COUNT)).kind, SCREEN_TAP_NOTHING);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_LOOK);
    HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_NONE);
}

// The way back is as wide as the menu's name in the language on the glass: "Меню" reaches further
// than "Menu".
#define PAST_MENU ((finger_at_t){288u, 30u})

static void the_way_back_is_as_wide_as_its_word_on_the_glass(void)
{
    open_the_menu();
    HAC_CHECK_EQ_INT(tap(PAST_MENU).kind, SCREEN_TAP_NOTHING);
    HAC_CHECK_EQ_INT(tap(on_back()).kind, SCREEN_TAP_NOTHING);  // the menu is there
    (void)tap(on_the_languages());
    screen_redraw_note_t note;
    (void)pass(FULL_MS, &note);
    HAC_CHECK_EQ_INT(tap(PAST_MENU).kind, SCREEN_TAP_NOTHING);
    g_look.chosen[LOOK_LANGUAGE] = LANGUAGE_BELARUSIAN;
    (void)pass(250u, &note);
    one_tap_leads_to(PAST_MENU, SCREEN_MENU);
}

// ... and a flush that failed has left the old one there, whatever was drawn for it.
static void the_way_back_is_the_glasss_after_a_flush_that_failed(void)
{
    open_the_menu();
    g_look.chosen[LOOK_LANGUAGE] = LANGUAGE_BELARUSIAN;
    (void)tap(on_the_languages());
    screen_redraw_note_t note;
    (void)pass(FULL_MS, &note);
    g_look.chosen[LOOK_LANGUAGE] = LANGUAGE_ENGLISH;
    const screen_inputs_t in = inputs();
    screen_controller_render(&g_sc, &g_fb, &in);
    HAC_CHECK_EQ_INT(tap(PAST_MENU).kind, SCREEN_TAP_CHANGES);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_MENU);
}

// The languages stand on a page of their own, which leads back to the menu, and whatever is
// chosen there is in force at once: the page shows it and stays, and the menu speaks it.
static void the_languages_are_a_page_of_the_menu(void)
{
    open_the_menu();
    screen_redraw_note_t note;
    HAC_CHECK_EQ_INT(tap(on_the_languages()).kind, SCREEN_TAP_CHANGES);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_LANGUAGES);
    HAC_CHECK_EQ_INT(pass(FULL_MS, &note).action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(note.screen, SCREEN_LANGUAGES);

    const screen_tap_t t = tap(on_language(LANGUAGE_POLISH));
    HAC_CHECK_EQ_INT(t.kind, SCREEN_TAP_CHOOSES);
    HAC_CHECK_EQ_INT(t.item, LOOK_LANGUAGE);
    HAC_CHECK_EQ_INT(t.option, LANGUAGE_POLISH);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_LANGUAGES);
    HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_NONE);  // not in force yet
    g_look.chosen[LOOK_LANGUAGE] = t.option;
    HAC_CHECK_EQ_INT(pass(250u, &note).action, UPDATE_PARTIAL);
    HAC_CHECK(!note.screen_changed);
    HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_NONE);

    const uint64_t due = g_sc.last_touch_ms + SCREEN_CONTROLLER_DEFAULT_MENU_TIMEOUT_MS;
    HAC_CHECK_EQ_U64(screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms), due);
    one_tap_leads_to(on_back(), SCREEN_MENU);
    HAC_CHECK(the_menu_is_drawn_in_the_look());
    one_tap_leads_to(on_the_corner(), SCREEN_HOME);
}

// ... and so do the diagnostics, whose lines can be touched all over: nothing there is a way
// anywhere, though a finger on them begins the five minutes again.
static void the_diagnostics_lead_back_to_the_menu_and_by_their_header_alone(void)
{
    setup();
    screen_redraw_note_t note;
    (void)pass(FULL_MS, &note);
    ask_for_the_diagnostics();
    (void)pass(FULL_MS, &note);
    HAC_CHECK_EQ_INT(note.screen, SCREEN_DIAGNOSTICS);
    for (uint16_t y = MENU_HEADER_H; y < PANEL_H; y = (uint16_t)(y + 30u)) {
        fake_clock_advance(&g_clock, 20000u);
        HAC_CHECK_EQ_INT(tap((finger_at_t){480u, y}).kind, SCREEN_TAP_NOTHING);
        HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_DIAGNOSTICS);
        HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_NONE);
    }
    fake_clock_advance(&g_clock, SCREEN_CONTROLLER_DEFAULT_DIAGNOSTICS_TIMEOUT_MS - 1u);
    (void)screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_DIAGNOSTICS);
    // Not by the title either, nor at the header's other end.
    HAC_CHECK_EQ_INT(tap((finger_at_t){480u, 30u}).kind, SCREEN_TAP_NOTHING);
    HAC_CHECK_EQ_INT(tap((finger_at_t){PANEL_W - 40u, 30u}).kind, SCREEN_TAP_NOTHING);
    one_tap_leads_to(on_back(), SCREEN_MENU);
    // The menu's own minute, from that tap.
    const uint64_t home_ms = g_sc.last_touch_ms + SCREEN_CONTROLLER_DEFAULT_MENU_TIMEOUT_MS;
    g_clock.now_ms = home_ms - 1u;
    HAC_CHECK_EQ_U64(screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms), home_ms);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_MENU);
    one_tap_leads_to(on_the_corner(), SCREEN_HOME);
}

// Left alone, a page goes home and not to the menu: there is nobody to choose anything there.
static void the_pages_of_the_menu_go_home_by_themselves(void)
{
    const struct {
        finger_at_t line;
        uint32_t after_ms;
    } pages[] = {{on_the_look(), SCREEN_CONTROLLER_DEFAULT_MENU_TIMEOUT_MS},
                 {on_the_sensors(), SCREEN_CONTROLLER_DEFAULT_MENU_TIMEOUT_MS},
                 {on_the_languages(), SCREEN_CONTROLLER_DEFAULT_MENU_TIMEOUT_MS},
                 {on_the_card(), SCREEN_CONTROLLER_DEFAULT_MENU_TIMEOUT_MS},
                 {on_the_network(), SCREEN_CONTROLLER_DEFAULT_MENU_TIMEOUT_MS},
                 {on_the_firmware(), SCREEN_CONTROLLER_DEFAULT_MENU_TIMEOUT_MS},
                 {on_diagnostics(), SCREEN_CONTROLLER_DEFAULT_DIAGNOSTICS_TIMEOUT_MS}};
    for (size_t i = 0u; i < sizeof(pages) / sizeof(pages[0]); ++i) {
        open_the_menu();
        screen_redraw_note_t note;
        (void)tap(pages[i].line);
        const uint64_t tapped_ms = g_clock.now_ms;
        (void)pass(FULL_MS, &note);
        fake_clock_advance(&g_clock, tapped_ms + pages[i].after_ms - g_clock.now_ms);
        (void)screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms);
        HAC_CHECK_EQ_INT(pass(FULL_MS, &note).action, UPDATE_FULL);
        HAC_CHECK_EQ_INT(note.screen, SCREEN_HOME);
        HAC_CHECK_EQ_INT(note.by, SCREEN_BY_TIMEOUT);
    }
}

// The menu and the firmware's page say which one runs, and nothing where nobody has said.
static void the_menu_and_the_firmwares_page_say_which_one_runs(void)
{
    static uint8_t without[PANEL_W / 2u * PANEL_H];
    for (int screen = (int)SCREEN_HOME; screen <= (int)SCREEN_BATTERY_EMPTY; ++screen) {
        setup();
        g_sc.screen = (screen_id_t)screen;
        screen_inputs_t in = inputs();
        screen_controller_render(&g_sc, &g_fb, &in);
        memcpy(without, g_pixels, sizeof(without));
        in.firmware.version = "f47154f";
        screen_controller_render(&g_sc, &g_fb, &in);
        const bool another = memcmp(without, g_pixels, sizeof(without)) != 0;
        HAC_CHECK(another == (screen == (int)SCREEN_MENU || screen == (int)SCREEN_FIRMWARE));
    }
}

// Every screen is another one in another language; of the diagnostics, a developer's, that is
// the header alone.
static bool speaks_from(screen_id_t screen, size_t first_row)
{
    static uint8_t english[PANEL_W / 2u * PANEL_H];
    g_sc.screen = screen;
    screen_inputs_t in = inputs();
    g_look.chosen[LOOK_LANGUAGE] = LANGUAGE_ENGLISH;
    screen_controller_render(&g_sc, &g_fb, &in);
    memcpy(english, g_pixels, sizeof(english));
    g_look.chosen[LOOK_LANGUAGE] = LANGUAGE_BELARUSIAN;
    screen_controller_render(&g_sc, &g_fb, &in);
    const size_t before = first_row * g_fb.stride;
    return memcmp(english + before, g_pixels + before, sizeof(english) - before) != 0;
}

static bool speaks(screen_id_t screen)
{
    return speaks_from(screen, 0u);
}

static void the_screens_speak_the_language_that_is_chosen(void)
{
    setup();
    g_reading.air.temperature_c = measurement_ok(23.4f, g_clock.now_ms, 1u);
    HAC_CHECK(speaks(SCREEN_HOME));
    HAC_CHECK(speaks(SCREEN_MENU));
    HAC_CHECK(speaks(SCREEN_LOOK));
    HAC_CHECK(speaks(SCREEN_SENSORS));
    HAC_CHECK(speaks(SCREEN_SENSOR));
    HAC_CHECK(speaks(SCREEN_HISTORY));
    HAC_CHECK(speaks(SCREEN_LANGUAGES));
    HAC_CHECK(speaks(SCREEN_NETWORK));
    HAC_CHECK(speaks(SCREEN_NETWORK_SETUP));
    HAC_CHECK(speaks(SCREEN_FIRMWARE_UPDATE));
    HAC_CHECK(speaks(SCREEN_BATTERY_EMPTY));
    HAC_CHECK(speaks(SCREEN_DIAGNOSTICS));
    HAC_CHECK(!speaks_from(SCREEN_DIAGNOSTICS, MENU_HEADER_H));
}

static void the_look_goes_home_a_minute_after_the_last_touch(void)
{
    open_the_look();
    screen_redraw_note_t note;
    fake_clock_advance(&g_clock, 50000u);
    (void)tap(on_option(LOOK_STYLE, STYLE_LIST));
    const uint64_t due = g_clock.now_ms + SCREEN_CONTROLLER_DEFAULT_MENU_TIMEOUT_MS;
    HAC_CHECK_EQ_U64(screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms), due);
    fake_clock_advance(&g_clock, SCREEN_CONTROLLER_DEFAULT_MENU_TIMEOUT_MS - 1u);
    HAC_CHECK_EQ_U64(screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms), due);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_LOOK);
    fake_clock_advance(&g_clock, 1u);
    HAC_CHECK_EQ_U64(screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms),
                     SCREEN_CONTROLLER_NO_DEADLINE);
    HAC_CHECK_EQ_INT(pass(FULL_MS, &note).action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(note.screen, SCREEN_HOME);
    HAC_CHECK_EQ_INT(note.by, SCREEN_BY_TIMEOUT);
}

// A full refresh takes two seconds, and a finger is quicker: what it touches then it chose
// from a screen that is gone, or from one that it has not seen yet.
static void a_tap_before_the_new_screen_has_come_counts_for_neither(void)
{
    setup();
    screen_redraw_note_t note;
    (void)pass(FULL_MS, &note);
    (void)tap(on_the_corner());
    HAC_CHECK_EQ_INT(tap(on_the_corner()).kind, SCREEN_TAP_NOTHING);  // twice, for it seems dead
    const uint64_t flush_began = g_clock.now_ms;
    (void)pass(FULL_MS, &note);
    HAC_CHECK_EQ_INT(note.screen, SCREEN_MENU);

    // Touched while the panel was driven, and polled after it.
    input_event_t ev = {.kind = INPUT_TOUCH_DOWN, .x = on_the_corner().x, .y = on_the_corner().y};
    ev.ts_ms = flush_began + 500u;
    HAC_CHECK_EQ_INT(screen_controller_input(&g_sc, &g_policy, &ev).kind, SCREEN_TAP_NOTHING);
    ev.kind = INPUT_TOUCH_UP;
    ev.ts_ms = flush_began + 600u;
    HAC_CHECK_EQ_INT(screen_controller_input(&g_sc, &g_policy, &ev).kind, SCREEN_TAP_NOTHING);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_MENU);
    HAC_CHECK_EQ_INT((int)g_sc.taps, 1);

    HAC_CHECK_EQ_INT(tap(on_the_corner()).kind, SCREEN_TAP_CHANGES);  // the first that saw it
}

// --- the sensors and their histories -------------------------------------------------

static void check_a_history(quantity_t quantity)
{
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_HISTORY);
    HAC_CHECK_EQ_INT(g_sc.quantity, quantity);
    HAC_CHECK_EQ_INT(g_sc.graph.period, graph_period_first(quantity));
}

// On the home screen a finger on a reading opens the history of that one, wherever the layout and
// the style on the glass have it.
static void a_tap_on_a_reading_opens_its_history(void)
{
    static const quantity_t k_own[VM_FIELD_COUNT] = {
        [VM_FIELD_CO2] = QUANTITY_CO2,           [VM_FIELD_TEMPERATURE] = QUANTITY_TEMPERATURE,
        [VM_FIELD_HUMIDITY] = QUANTITY_HUMIDITY, [VM_FIELD_PRESSURE] = QUANTITY_PRESSURE,
        [VM_FIELD_IAQ] = QUANTITY_IAQ,
    };
    for (unsigned i = 0u; i < STYLE_COUNT * LAYOUT_COUNT; ++i) {
        const home_layout_t *layout = &home_layouts[i / LAYOUT_COUNT][i % LAYOUT_COUNT];
        for (size_t w = 0u; w < layout->widget_count; ++w) {
            const rect_t *place = &layout->widgets[w].place;
            setup();
            g_look.chosen[LOOK_STYLE] = (uint8_t)(i / LAYOUT_COUNT);
            g_look.chosen[LOOK_LAYOUT] = (uint8_t)(i % LAYOUT_COUNT);
            screen_redraw_note_t note;
            (void)pass(FULL_MS, &note);
            one_tap_leads_to((finger_at_t){(uint16_t)(place->x + place->w / 2u),
                                           (uint16_t)(place->y + place->h / 2u)},
                             SCREEN_HISTORY);
            check_a_history(k_own[layout->widgets[w].field]);
        }
    }
}

// From wherever a history was opened, one step up is its sensor's page, then the sensors, then the
// menu; each a new screen.
static void one_step_up_at_a_time_from_a_history_to_the_menu(void)
{
    for (unsigned from_home = 0u; from_home < 2u; ++from_home) {
        screen_redraw_note_t note;
        if (from_home != 0u) {
            setup();
            (void)pass(FULL_MS, &note);
            one_tap_leads_to(on_a_reading(), SCREEN_HISTORY);
        } else {
            open_the_menu();
            one_tap_leads_to(on_the_sensors(), SCREEN_SENSORS);
            one_tap_leads_to(on_the_sensor(QUANTITY_CO2), SCREEN_SENSOR);
            one_tap_leads_to(on_the_history(), SCREEN_HISTORY);
        }
        check_a_history(QUANTITY_CO2);
        one_tap_leads_to(on_back(), SCREEN_SENSOR);
        HAC_CHECK_EQ_INT(g_sc.quantity, QUANTITY_CO2);
        one_tap_leads_to(on_back(), SCREEN_SENSORS);
        one_tap_leads_to(on_back(), SCREEN_MENU);
    }
}

// The house leads home from each of them, and nothing else on them but their own buttons leads
// anywhere.
static void the_house_leads_home_from_the_sensors_too(void)
{
    for (unsigned deep = 1u; deep <= 3u; ++deep) {
        open_the_menu();
        one_tap_leads_to(on_the_sensors(), SCREEN_SENSORS);
        if (deep >= 2u) {
            one_tap_leads_to(on_the_sensor(QUANTITY_IAQ), SCREEN_SENSOR);
        }
        if (deep >= 3u) {
            one_tap_leads_to(on_the_history(), SCREEN_HISTORY);
        }
        HAC_CHECK_EQ_INT(tap(on_a_reading()).kind, SCREEN_TAP_NOTHING);  // a name, or a number
        one_tap_leads_to(on_the_corner(), SCREEN_HOME);
    }
}

// The units are chosen on their sensor's page, as everything on the page of the look is.
static void a_unit_is_chosen_on_its_sensors_page(void)
{
    open_the_menu();
    one_tap_leads_to(on_the_sensors(), SCREEN_SENSORS);
    one_tap_leads_to(on_the_sensor(QUANTITY_PRESSURE), SCREEN_SENSOR);
    const screen_tap_t t = tap(on_option(LOOK_PRESSURE, PRESSURE_INHG));
    HAC_CHECK_EQ_INT(t.kind, SCREEN_TAP_CHOOSES);
    HAC_CHECK_EQ_INT(t.item, LOOK_PRESSURE);
    HAC_CHECK_EQ_INT(t.option, PRESSURE_INHG);
    screen_redraw_note_t note;
    HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_NONE);  // not in force yet
    g_look.chosen[LOOK_PRESSURE] = t.option;
    HAC_CHECK_EQ_INT(pass(250u, &note).action, UPDATE_PARTIAL);
    HAC_CHECK(!note.screen_changed);
    // One without a choice has nothing there.
    one_tap_leads_to(on_back(), SCREEN_SENSORS);
    one_tap_leads_to(on_the_sensor(QUANTITY_CO2), SCREEN_SENSOR);
    HAC_CHECK_EQ_INT(tap(on_option(LOOK_PRESSURE, PRESSURE_INHG)).kind, SCREEN_TAP_NOTHING);
}

static void open_a_history(void)
{
    screen_redraw_note_t note;
    setup();
    (void)pass(FULL_MS, &note);
    one_tap_leads_to(on_a_reading(), SCREEN_HISTORY);
}

// Another period is another graph on the same screen: a partial refresh at once, as often as
// somebody taps, and none for the period that is there.
static void another_period_is_a_partial_refresh_at_once(void)
{
    open_a_history();
    screen_redraw_note_t note;
    HAC_CHECK_EQ_INT(tap(on_period(GRAPH_8_HOURS)).kind, SCREEN_TAP_NOTHING);
    for (unsigned i = (unsigned)GRAPH_8_HOURS + 1u; i <= 30u; ++i) {
        const graph_period_t period = (graph_period_t)(i % GRAPH_PERIOD_COUNT);
        HAC_CHECK_EQ_INT(tap(on_period(period)).kind, SCREEN_TAP_CHANGES);
        HAC_CHECK_EQ_INT(g_sc.graph.period, period);
        const update_decision_t d = pass(500u, &note);
        HAC_CHECK_EQ_INT(d.action, UPDATE_PARTIAL);
        HAC_CHECK(!note.screen_changed);
        HAC_CHECK_EQ_INT(note.screen, SCREEN_HISTORY);
        HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_NONE);
    }
    // Whatever was looked at the last time, a history begins with the same.
    (void)tap(on_period(GRAPH_WEEK));
    (void)pass(500u, &note);
    one_tap_leads_to(on_back(), SCREEN_SENSOR);
    one_tap_leads_to(on_the_history(), SCREEN_HISTORY);
    check_a_history(QUANTITY_CO2);
}

// A minute's record while the graph is up is on it at once; the readings between two of them are
// not its business.
static void a_new_record_is_drawn_while_the_graph_is_up(void)
{
    static uint8_t before[PANEL_W / 2u * PANEL_H];
    open_a_history();
    memcpy(before, g_pixels, sizeof(before));
    screen_redraw_note_t note;
    g_reading.air.co2_ppm = measurement_ok(950.0f, g_clock.now_ms, 1u);
    HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_NONE);

    g_reading.wall_time_ms = WALL_MS + g_clock.now_ms;
    HAC_CHECK_EQ_INT(
        history_step(&g_history, &g_reading.air, g_clock.now_ms, g_reading.wall_time_ms),
        HISTORY_RECORDED);
    HAC_CHECK_EQ_INT(pass(500u, &note).action, UPDATE_PARTIAL);
    HAC_CHECK(memcmp(before, g_pixels, sizeof(before)) != 0);
    HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_NONE);
}

// A record of `ppm` at `now_ms`, on the screens' clock too.
static void record(float ppm, uint64_t now_ms)
{
    g_clock.now_ms = now_ms;
    g_reading.wall_time_ms = WALL_MS + now_ms;
    g_reading.air.co2_ppm = measurement_ok(ppm, now_ms, 1u);
    HAC_CHECK_EQ_INT(history_step(&g_history, &g_reading.air, now_ms, g_reading.wall_time_ms),
                     HISTORY_RECORDED);
}

static void check_a_step_to(finger_at_t at, uint32_t to_s)
{
    screen_redraw_note_t note;
    HAC_CHECK_EQ_INT(tap(at).kind, SCREEN_TAP_CHANGES);
    HAC_CHECK_EQ_U64(g_sc.graph.to_s, to_s);
    HAC_CHECK_EQ_INT(pass(500u, &note).action, UPDATE_PARTIAL);
    HAC_CHECK(!note.screen_changed);
    HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_NONE);
}

// Twenty hours of records, of which eight are shown: back twice, where they end, and forth again.
// The graph of what is past stands still while new records come, and the one of now does not.
static void the_steps_lead_back_as_far_as_there_are_records(void)
{
    setup();
    for (uint64_t i = 1u; i <= 20u * 30u; ++i) {  // one in two minutes: the flash here is small
        record(500.0f + (float)i, i * 2u * 60000u);
    }
    screen_redraw_note_t note;
    (void)pass(FULL_MS, &note);
    one_tap_leads_to(on_a_reading(), SCREEN_HISTORY);
    HAC_CHECK_EQ_INT(tap(on_the_step_forth()).kind, SCREEN_TAP_NOTHING);  // nothing after now
    const uint32_t end_s = g_sc.shown_graph.stretch.to_s;
    check_a_step_to(on_the_step_back(), end_s - 8u * 3600u);
    HAC_CHECK_EQ_U64(g_history.series.count, 241u);
    record(700.0f, g_clock.now_ms + 60000u);
    HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_NONE);
    check_a_step_to(on_the_step_back(), end_s - 16u * 3600u);
    HAC_CHECK_EQ_INT(tap(on_the_step_back()).kind, SCREEN_TAP_NOTHING);

    // Another length of time ends where this one did.
    HAC_CHECK_EQ_INT(tap(on_period(GRAPH_HOUR)).kind, SCREEN_TAP_CHANGES);
    HAC_CHECK_EQ_INT(pass(500u, &note).action, UPDATE_PARTIAL);
    HAC_CHECK_EQ_U64(g_sc.shown_graph.stretch.to_s, end_s - 16u * 3600u);
    HAC_CHECK_EQ_INT(tap(on_period(GRAPH_8_HOURS)).kind, SCREEN_TAP_CHANGES);
    HAC_CHECK_EQ_INT(pass(500u, &note).action, UPDATE_PARTIAL);

    check_a_step_to(on_the_step_forth(), end_s - 8u * 3600u);
    check_a_step_to(on_the_step_forth(), GRAPH_TO_NOW);
    HAC_CHECK_EQ_U64(g_sc.shown_graph.stretch.to_s, g_reading.wall_time_ms / 1000u);
    record(710.0f, g_clock.now_ms + 60000u);
    HAC_CHECK_EQ_INT(pass(500u, &note).action, UPDATE_PARTIAL);
}

static void a_history_opens_with_now_whatever_was_looked_at(void)
{
    setup();
    for (uint64_t hour = 1u; hour <= 40u; ++hour) {
        record(700.0f, hour * 3600000u);
    }
    screen_redraw_note_t note;
    (void)pass(FULL_MS, &note);
    one_tap_leads_to(on_a_reading(), SCREEN_HISTORY);
    HAC_CHECK_EQ_INT(tap(on_the_step_back()).kind, SCREEN_TAP_CHANGES);
    (void)pass(500u, &note);
    one_tap_leads_to(on_back(), SCREEN_SENSOR);
    one_tap_leads_to(on_the_history(), SCREEN_HISTORY);
    HAC_CHECK_EQ_U64(g_sc.graph.to_s, GRAPH_TO_NOW);
    HAC_CHECK_EQ_U64(g_sc.shown_graph.stretch.to_s, g_sc.shown_graph.stretch.now_s);
    // The clock is set back while somebody looks at what is past: it is not past any more.
    HAC_CHECK_EQ_INT(tap(on_the_step_back()).kind, SCREEN_TAP_CHANGES);
    g_reading.wall_time_ms -= 30u * 3600000u;
    HAC_CHECK_EQ_INT(pass(500u, &note).action, UPDATE_PARTIAL);
    HAC_CHECK_EQ_U64(g_sc.shown_graph.stretch.to_s, g_sc.shown_graph.stretch.now_s);
}

// Without a place for one there is a history all the same, with nothing in it.
static void without_a_history_the_graph_is_empty(void)
{
    open_a_history();
    static uint8_t empty[PANEL_W / 2u * PANEL_H];
    memcpy(empty, g_pixels, sizeof(empty));
    screen_inputs_t in = inputs();
    in.history = NULL;
    update_decision_t d;
    screen_controller_evaluate(&g_sc, &g_policy, &in, &d);
    HAC_CHECK_EQ_INT(d.action, UPDATE_NONE);
    screen_controller_render(&g_sc, &g_fb, &in);
    HAC_CHECK(memcmp(empty, g_pixels, sizeof(empty)) == 0);
}

// It is looked at longer than a menu, and every tap on it counts.
static void a_history_goes_home_two_minutes_after_the_last_touch(void)
{
    open_a_history();
    screen_redraw_note_t note;
    fake_clock_advance(&g_clock, SCREEN_CONTROLLER_DEFAULT_HISTORY_TIMEOUT_MS / 2u);
    (void)tap(on_period(GRAPH_DAY));
    (void)pass(500u, &note);
    const uint64_t due = g_sc.last_touch_ms + SCREEN_CONTROLLER_DEFAULT_HISTORY_TIMEOUT_MS;
    HAC_CHECK_EQ_U64(screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms), due);
    fake_clock_advance(&g_clock, due - g_clock.now_ms);
    (void)screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms);
    HAC_CHECK_EQ_INT(pass(FULL_MS, &note).action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(note.screen, SCREEN_HOME);
    HAC_CHECK_EQ_INT(note.by, SCREEN_BY_TIMEOUT);
}

// --- the firmware --------------------------------------------------------------------------

static const firmware_offer_t k_offer = {.version = "v0.6.2", .bytes = 1748336u};
static const firmware_offer_t k_next = {.version = "v0.6.3", .bytes = 1748336u};

static void one_is_offered(const firmware_offer_t *offer)
{
    g_firmware =
        (firmware_facts_t){.version = "v0.6.1", .news = FIRMWARE_NEWS_OFFER, .offer = offer};
}

static void open_the_firmware(void)
{
    screen_redraw_note_t note;
    (void)pass(FULL_MS, &note);
    one_tap_leads_to(on_the_corner(), SCREEN_MENU);
    one_tap_leads_to(on_the_firmware(), SCREEN_FIRMWARE);
}

// A partial refresh at once, and nothing more to draw then.
static void check_a_partial_redraw(void)
{
    screen_redraw_note_t note;
    HAC_CHECK_EQ_INT(pass(500u, &note).action, UPDATE_PARTIAL);
    HAC_CHECK(!note.screen_changed);
    HAC_CHECK_EQ_INT(pass(500u, &note).action, UPDATE_NONE);
}

// What comes of the tap is the caller's: the page stays until its first progress is reported.
static void the_button_hands_back_the_version_on_the_glass(void)
{
    setup();
    one_is_offered(&k_offer);
    open_the_firmware();
    one_is_offered(&k_next);  // not on the glass yet
    const screen_tap_t t = tap(on_the_foot());
    HAC_CHECK_EQ_INT(t.kind, SCREEN_TAP_INSTALLS);
    HAC_CHECK(strcmp(t.version, "v0.6.2") == 0);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_FIRMWARE);
    HAC_CHECK(!screen_controller_updating(&g_sc));
    check_a_partial_redraw();
    HAC_CHECK(strcmp(tap(on_the_foot()).version, "v0.6.3") == 0);

    const firmware_update_progress_t begun = {.stage = FIRMWARE_UPDATE_CHECKING};
    screen_controller_firmware_update(&g_sc, &g_policy, &begun, g_clock.now_ms);
    HAC_CHECK(screen_controller_updating(&g_sc));
    const firmware_update_progress_t failed = {.stage = FIRMWARE_UPDATE_FAILED};
    screen_controller_firmware_update(&g_sc, &g_policy, &failed, g_clock.now_ms);
    HAC_CHECK(!screen_controller_updating(&g_sc));
}

static void without_an_offer_there_is_no_button(void)
{
    setup();
    open_the_firmware();
    HAC_CHECK_EQ_INT(tap(on_the_foot()).kind, SCREEN_TAP_NOTHING);
    one_tap_leads_to(on_back(), SCREEN_MENU);
}

// Nobody taps for it to come: the loop looks every second.
static void an_offer_that_comes_or_goes_is_shown_where_it_is_said(void)
{
    static const finger_at_t k_nowhere = {940u, 30u};
    for (int page = 0; page <= 1; ++page) {
        setup();
        open_the_firmware();
        if (page == 0) {
            one_tap_leads_to(on_back(), SCREEN_MENU);
        }
        screen_redraw_note_t note;
        HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_NONE);
        HAC_CHECK_EQ_U64(screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms),
                         g_clock.now_ms + SCREEN_CONTROLLER_LOOK_MS);
        one_is_offered(&k_offer);
        g_firmware.version = NULL;  // the line of the menu says what is offered, or this
        check_a_partial_redraw();
        one_is_offered(&k_next);
        g_firmware.version = NULL;
        check_a_partial_redraw();
        g_firmware = (firmware_facts_t){.news = FIRMWARE_NEWS_NONE};
        check_a_partial_redraw();
        HAC_CHECK_EQ_INT(tap(k_nowhere).kind, SCREEN_TAP_NOTHING);
    }
    // On the page, that there is none is news too.
    setup();
    open_the_firmware();
    g_firmware.news = FIRMWARE_NEWS_NONE;
    check_a_partial_redraw();
}

static void the_home_screen_says_nothing_of_an_offer(void)
{
    setup();
    screen_redraw_note_t note;
    (void)pass(FULL_MS, &note);
    one_is_offered(&k_offer);
    HAC_CHECK_EQ_INT(pass(0u, &note).action, UPDATE_NONE);
}

// --- the card ------------------------------------------------------------------------------

#define MB (1024ull * 1024u)

static void a_card_is_recorded_to(void)
{
    g_card = (card_facts_t){.medium = CARD_MEDIUM_THERE,
                            .mounts = 1u,
                            .type = "SDHC",
                            .space = CARD_SPACE_KNOWN,
                            .total_bytes = 14740u * MB,
                            .free_bytes = 9830u * MB,
                            .checked = true,
                            .checked_ms = g_clock.now_ms};
    g_reading.card = CARD_RECORDING;
}

static void there_is_no_card(void)
{
    g_card = (card_facts_t){.medium = CARD_MEDIUM_NONE};
    g_reading.card = CARD_ABSENT;
}

static void open_the_card(void)
{
    screen_redraw_note_t note;
    (void)pass(FULL_MS, &note);
    one_tap_leads_to(on_the_corner(), SCREEN_MENU);
    one_tap_leads_to(on_the_card(), SCREEN_CARD);
}

static void open_the_question(void)
{
    open_the_card();
    one_tap_leads_to(on_the_foot(), SCREEN_CARD_EJECT);
}

// In place and at once, and once.
static void check_drawn_in_place(void)
{
    screen_redraw_note_t note;
    HAC_CHECK_EQ_INT(pass(500u, &note).action, UPDATE_PARTIAL);
    HAC_CHECK(!note.screen_changed);
    HAC_CHECK_EQ_INT(pass(500u, &note).action, UPDATE_NONE);
}

static void check_nothing_to_draw(void)
{
    screen_redraw_note_t note;
    HAC_CHECK_EQ_INT(pass(500u, &note).action, UPDATE_NONE);
}

static void the_card_is_a_page_of_the_menu(void)
{
    setup();
    a_card_is_recorded_to();
    open_the_card();
    HAC_CHECK_EQ_INT(tap((finger_at_t){480u, 250u}).kind, SCREEN_TAP_NOTHING);
    one_tap_leads_to(on_back(), SCREEN_MENU);
    one_tap_leads_to(on_the_card(), SCREEN_CARD);
    one_tap_leads_to(on_the_corner(), SCREEN_HOME);
}

// What the device finds out by itself shows within a second; that it has looked again, or a few
// megabytes more on the card, is nothing to draw for.
static void what_is_said_of_the_card_follows_it(void)
{
    setup();
    a_card_is_recorded_to();
    open_the_card();
    HAC_CHECK_EQ_U64(screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms),
                     g_clock.now_ms + SCREEN_CONTROLLER_LOOK_MS);
    g_card.checked_ms = g_clock.now_ms;
    g_card.free_bytes -= 3u * MB;
    check_nothing_to_draw();
    g_card.free_bytes -= 200u * MB;
    check_drawn_in_place();
    there_is_no_card();
    check_drawn_in_place();

    // The menu's line too, which has less to say.
    one_tap_leads_to(on_back(), SCREEN_MENU);
    HAC_CHECK_EQ_U64(screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms),
                     g_clock.now_ms + SCREEN_CONTROLLER_LOOK_MS);
    check_nothing_to_draw();
    a_card_is_recorded_to();
    check_drawn_in_place();
    g_card.type = "SDXC";
    check_nothing_to_draw();
}

// The look that a person asks for is made while the page is up, and it says so meanwhile.
static void a_card_is_looked_for_again_when_somebody_asks(void)
{
    setup();
    there_is_no_card();
    open_the_card();
    const screen_tap_t asks = tap(on_the_foot());
    HAC_CHECK_EQ_INT(asks.kind, SCREEN_TAP_ASKS_CARD);
    HAC_CHECK_EQ_INT(asks.work, CARD_WORK_MOUNT);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_CARD);
    check_nothing_to_draw();  // it is for the device to say how far it is
    g_card.work = CARD_WORK_MOUNT;
    g_reading.card = CARD_SEARCHING;
    check_drawn_in_place();
    HAC_CHECK_EQ_INT(tap(on_the_foot()).kind, SCREEN_TAP_NOTHING);
}

static void a_card_is_given_up_only_when_somebody_says_so_twice(void)
{
    setup();
    a_card_is_recorded_to();
    open_the_question();
    one_tap_leads_to(on_cancel(), SCREEN_CARD);
    one_tap_leads_to(on_the_foot(), SCREEN_CARD_EJECT);
    one_tap_leads_to(on_back(), SCREEN_CARD);
    one_tap_leads_to(on_the_foot(), SCREEN_CARD_EJECT);
    const screen_tap_t asks = tap(on_eject());
    HAC_CHECK_EQ_INT(asks.kind, SCREEN_TAP_ASKS_CARD);
    HAC_CHECK_EQ_INT(asks.work, CARD_WORK_EJECT);
    HAC_CHECK_EQ_INT(screen_controller_screen(&g_sc), SCREEN_CARD);

    g_card.work = CARD_WORK_EJECT;
    screen_redraw_note_t note;
    HAC_CHECK_EQ_INT(pass(FULL_MS, &note).action, UPDATE_FULL);
    HAC_CHECK_EQ_INT(tap(on_the_foot()).kind, SCREEN_TAP_NOTHING);
    g_card = (card_facts_t){.medium = CARD_MEDIUM_EJECTED};
    g_reading.card = CARD_EJECTED;
    check_drawn_in_place();
    HAC_CHECK_EQ_INT(tap(on_the_foot()).work, CARD_WORK_MOUNT);
}

// A question about a card that is gone, given up already or another one has nobody to ask.
static void the_question_goes_with_its_card(void)
{
    for (int i = 0; i < 3; ++i) {
        setup();
        a_card_is_recorded_to();
        open_the_question();
        g_card.free_bytes -= 500u * MB;
        g_card.checked_ms = g_clock.now_ms;
        check_nothing_to_draw();
        if (i == 0) {
            g_card.medium = CARD_MEDIUM_LENT;
            g_reading.card = CARD_LENT;
        } else if (i == 1) {
            g_card.work = CARD_WORK_EJECT;
        } else {
            g_card.mounts++;
        }
        screen_redraw_note_t note;
        HAC_CHECK_EQ_INT(pass(FULL_MS, &note).action, UPDATE_FULL);
        HAC_CHECK_EQ_INT(note.screen, SCREEN_CARD);
        HAC_CHECK_EQ_INT(note.by, SCREEN_BY_CARD);
    }
}

// Its button is the glass's: what has come since is not what the finger was on.
static void the_cards_button_is_the_one_that_was_drawn(void)
{
    setup();
    a_card_is_recorded_to();
    open_the_card();
    there_is_no_card();
    // Known to be drawn anew, and not on the glass yet.
    const screen_inputs_t in = inputs();
    update_decision_t due;
    screen_controller_evaluate(&g_sc, &g_policy, &in, &due);
    HAC_CHECK(due.action != UPDATE_NONE);
    HAC_CHECK_EQ_INT(tap(on_the_foot()).kind, SCREEN_TAP_CHANGES);
    screen_redraw_note_t note;
    (void)pass(FULL_MS, &note);
    HAC_CHECK_EQ_INT(note.screen, SCREEN_CARD);  // ... and the question finds no card
}

// --- the network ---------------------------------------------------------------------------

static void a_network_is_joined(void)
{
    g_given = (network_facts_t){
        .ssid = "Home", .wifi = NETWORK_WIFI_CONNECTED, .rssi_dbm = -60, .broker = "192.168.1.10"};
    g_reporter.link = LINK_ONLINE;
}

static void open_the_network(void)
{
    screen_redraw_note_t note;
    setup();
    a_network_is_joined();
    (void)pass(FULL_MS, &note);
    one_tap_leads_to(on_the_corner(), SCREEN_MENU);
    one_tap_leads_to(on_the_network(), SCREEN_NETWORK);
}

static void open_its_setup(void)
{
    open_the_network();
    one_tap_leads_to(on_the_foot(), SCREEN_NETWORK_SETUP);
}

static void the_network_is_a_page_of_the_menu(void)
{
    open_the_network();
    HAC_CHECK_EQ_INT(tap((finger_at_t){480u, 150u}).kind, SCREEN_TAP_NOTHING);
    one_tap_leads_to(on_back(), SCREEN_MENU);
    one_tap_leads_to(on_the_network(), SCREEN_NETWORK);
    one_tap_leads_to(on_the_corner(), SCREEN_HOME);
}

// Within a second, each on the page that says it: the menu's line has neither the signal nor the
// broker.
static void what_is_said_of_the_network_follows_it(void)
{
    open_the_network();
    HAC_CHECK_EQ_U64(screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms),
                     g_clock.now_ms + SCREEN_CONTROLLER_LOOK_MS);
    check_nothing_to_draw();
    g_given.rssi_dbm = -61;
    check_drawn_in_place();
    g_reporter.link = LINK_NO_BROKER;
    check_drawn_in_place();
    g_given.wifi = NETWORK_WIFI_REFUSED;
    check_drawn_in_place();

    one_tap_leads_to(on_back(), SCREEN_MENU);
    g_given.wifi = NETWORK_WIFI_CONNECTED;
    check_drawn_in_place();
    g_given.rssi_dbm = -50;
    g_reporter.link = LINK_ONLINE;
    check_nothing_to_draw();
}

// Asked for and not drawn yet is not up, and neither is one that somebody has just left: the radio
// is not to change what it is while the panel is driven.
static void the_setup_is_up_from_its_page_on_the_glass_to_whatever_ends_it(void)
{
    const struct {
        finger_at_t at;
        screen_id_t leads_to;
    } ends[] = {{on_the_foot(), SCREEN_NETWORK},
                {on_back(), SCREEN_NETWORK},
                {on_the_corner(), SCREEN_HOME}};
    screen_redraw_note_t note;
    for (size_t i = 0u; i < sizeof(ends) / sizeof(ends[0]); ++i) {
        open_the_network();
        HAC_CHECK(!screen_controller_setup_shown(&g_sc));
        HAC_CHECK_EQ_INT(tap(on_the_foot()).kind, SCREEN_TAP_CHANGES);
        HAC_CHECK(!screen_controller_setup_shown(&g_sc));
        (void)pass(FULL_MS, &note);
        HAC_CHECK(screen_controller_setup_shown(&g_sc));
        HAC_CHECK_EQ_INT(tap(ends[i].at).kind, SCREEN_TAP_CHANGES);
        HAC_CHECK(!screen_controller_setup_shown(&g_sc));
        (void)pass(FULL_MS, &note);
        HAC_CHECK_EQ_INT(note.screen, ends[i].leads_to);
        HAC_CHECK(!screen_controller_setup_shown(&g_sc));
    }
    // ... an update of the firmware and an empty cell too, which nobody taps.
    open_its_setup();
    const firmware_update_progress_t progress = {.stage = FIRMWARE_UPDATE_CHECKING};
    screen_controller_firmware_update(&g_sc, &g_policy, &progress, g_clock.now_ms);
    HAC_CHECK(!screen_controller_setup_shown(&g_sc));
    open_its_setup();
    screen_controller_cell_empty(&g_sc, &g_policy, true, g_clock.now_ms);
    HAC_CHECK(!screen_controller_setup_shown(&g_sc));
}

static void the_setups_page_says_how_far_it_is(void)
{
    open_its_setup();
    HAC_CHECK_EQ_U64(screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms),
                     g_clock.now_ms + SCREEN_CONTROLLER_LOOK_MS);
    g_given.setup.state = NETWORK_SETUP_OPENING;
    check_nothing_to_draw();  // as it said before anybody had begun with it
    g_given.wifi = NETWORK_WIFI_CONNECTING;
    check_nothing_to_draw();
    g_given.setup = (network_setup_t){.state = NETWORK_SETUP_OPEN,
                                      .name = "HomeAir-5CF8",
                                      .password = "48271935",
                                      .address = "192.168.4.1"};
    check_drawn_in_place();
    // What is kept is kept: there is nothing to cancel any more, but home leads home.
    g_given.setup = (network_setup_t){.state = NETWORK_SETUP_KEPT};
    check_drawn_in_place();
    HAC_CHECK_EQ_INT(tap(on_the_foot()).kind, SCREEN_TAP_NOTHING);
    one_tap_leads_to(on_the_corner(), SCREEN_HOME);
}

static void the_setup_goes_home_ten_minutes_after_the_last_touch(void)
{
    open_its_setup();
    screen_redraw_note_t note;
    fake_clock_advance(&g_clock, 500000u);
    (void)tap((finger_at_t){480u, 250u});
    const uint64_t due = g_clock.now_ms + SCREEN_CONTROLLER_DEFAULT_SETUP_TIMEOUT_MS;
    g_clock.now_ms = due - 1u;
    HAC_CHECK_EQ_U64(screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms), due);
    HAC_CHECK(screen_controller_setup_shown(&g_sc));
    fake_clock_advance(&g_clock, 1u);
    (void)screen_controller_tick(&g_sc, &g_policy, g_clock.now_ms);
    HAC_CHECK(!screen_controller_setup_shown(&g_sc));
    (void)pass(FULL_MS, &note);
    HAC_CHECK_EQ_INT(note.screen, SCREEN_HOME);
    HAC_CHECK_EQ_INT(note.by, SCREEN_BY_TIMEOUT);
}

static void every_screen_has_a_name(void)
{
    for (int i = (int)SCREEN_HOME; i <= (int)SCREEN_BATTERY_EMPTY; ++i) {
        HAC_CHECK(screen_controller_screen_name((screen_id_t)i)[0] != '?');
    }
    HAC_CHECK(strcmp(screen_controller_screen_name(SCREEN_MENU), "menu") == 0);
    HAC_CHECK(strcmp(screen_controller_screen_name(SCREEN_LOOK), "look") == 0);
    HAC_CHECK(strcmp(screen_controller_screen_name(SCREEN_SENSORS), "sensors") == 0);
    HAC_CHECK(strcmp(screen_controller_screen_name(SCREEN_SENSOR), "sensor") == 0);
    HAC_CHECK(strcmp(screen_controller_screen_name(SCREEN_HISTORY), "history") == 0);
    HAC_CHECK(strcmp(screen_controller_screen_name(SCREEN_LANGUAGES), "languages") == 0);
    HAC_CHECK(strcmp(screen_controller_screen_name(SCREEN_CARD), "card") == 0);
    HAC_CHECK(strcmp(screen_controller_screen_name(SCREEN_CARD_EJECT), "card_eject") == 0);
    HAC_CHECK(strcmp(screen_controller_screen_name(SCREEN_NETWORK), "network") == 0);
    HAC_CHECK(strcmp(screen_controller_screen_name(SCREEN_NETWORK_SETUP), "network_setup") == 0);
    HAC_CHECK(strcmp(screen_controller_screen_name(SCREEN_DIAGNOSTICS), "diagnostics") == 0);
    HAC_CHECK(strcmp(screen_controller_screen_name(SCREEN_BATTERY_EMPTY), "battery_empty") == 0);
}

int main(void)
{
    HAC_RUN(firmware_update_locks_touch_and_shows_each_stage_without_waiting_for_a_cycle);
    HAC_RUN(firmware_update_errors_unlock_touch_without_replaying_old_gestures);
    HAC_RUN(firmware_update_failure_times_out_and_full_only_panels_show_progress);
    HAC_RUN(a_tap_switches_the_screen_at_once_as_a_full_refresh);
    HAC_RUN(the_diagnostics_screen_redraws_when_what_it_says_changes);
    HAC_RUN(the_diagnostics_screen_goes_home_untouched_and_touches_keep_it);
    HAC_RUN(taps_before_the_first_frame_are_part_of_it);
    HAC_RUN(the_diagnostics_screen_gets_all_it_is_given);
    HAC_RUN(on_an_empty_cell_its_screen_takes_homes_place);
    HAC_RUN(an_update_is_over_before_the_empty_cells_screen);
    HAC_RUN(after_a_sleep_the_screen_is_the_one_on_the_glass);
    HAC_RUN(a_tap_on_the_title_does_nothing);
    HAC_RUN(a_choice_is_handed_back_and_shown_at_once);
    HAC_RUN(the_home_screen_is_drawn_in_the_look_it_is_given);
    HAC_RUN(a_tap_beside_the_options_does_nothing);
    HAC_RUN(the_way_back_is_as_wide_as_its_word_on_the_glass);
    HAC_RUN(the_way_back_is_the_glasss_after_a_flush_that_failed);
    HAC_RUN(the_languages_are_a_page_of_the_menu);
    HAC_RUN(the_diagnostics_lead_back_to_the_menu_and_by_their_header_alone);
    HAC_RUN(the_pages_of_the_menu_go_home_by_themselves);
    HAC_RUN(the_menu_and_the_firmwares_page_say_which_one_runs);
    HAC_RUN(nothing_but_the_page_itself_redraws_it_and_the_house_leads_home);
    HAC_RUN(the_screens_speak_the_language_that_is_chosen);
    HAC_RUN(the_look_goes_home_a_minute_after_the_last_touch);
    HAC_RUN(a_tap_before_the_new_screen_has_come_counts_for_neither);
    HAC_RUN(a_tap_on_a_reading_opens_its_history);
    HAC_RUN(one_step_up_at_a_time_from_a_history_to_the_menu);
    HAC_RUN(the_house_leads_home_from_the_sensors_too);
    HAC_RUN(a_unit_is_chosen_on_its_sensors_page);
    HAC_RUN(another_period_is_a_partial_refresh_at_once);
    HAC_RUN(a_new_record_is_drawn_while_the_graph_is_up);
    HAC_RUN(the_steps_lead_back_as_far_as_there_are_records);
    HAC_RUN(a_history_opens_with_now_whatever_was_looked_at);
    HAC_RUN(without_a_history_the_graph_is_empty);
    HAC_RUN(a_history_goes_home_two_minutes_after_the_last_touch);
    HAC_RUN(the_card_is_a_page_of_the_menu);
    HAC_RUN(what_is_said_of_the_card_follows_it);
    HAC_RUN(a_card_is_looked_for_again_when_somebody_asks);
    HAC_RUN(a_card_is_given_up_only_when_somebody_says_so_twice);
    HAC_RUN(the_question_goes_with_its_card);
    HAC_RUN(the_cards_button_is_the_one_that_was_drawn);
    HAC_RUN(the_network_is_a_page_of_the_menu);
    HAC_RUN(what_is_said_of_the_network_follows_it);
    HAC_RUN(the_setup_is_up_from_its_page_on_the_glass_to_whatever_ends_it);
    HAC_RUN(the_setups_page_says_how_far_it_is);
    HAC_RUN(the_setup_goes_home_ten_minutes_after_the_last_touch);
    HAC_RUN(every_screen_has_a_name);
    HAC_RUN(the_button_hands_back_the_version_on_the_glass);
    HAC_RUN(without_an_offer_there_is_no_button);
    HAC_RUN(an_offer_that_comes_or_goes_is_shown_where_it_is_said);
    HAC_RUN(the_home_screen_says_nothing_of_an_offer);
    return hac_test_summary();
}
