// SPDX-License-Identifier: Apache-2.0
//
// The board's event loop, apps/firmware_esp32/main/event_loop.c, compiled from
// where the firmware compiles it (tests/CMakeLists.txt) and run on a fake
// FreeRTOS in virtual time (tests/support/fake_rtos/fake_rtos.h), with the real
// core over a panel, a room and a finger in memory (tests/support/fake_device.h).
//
// What the core does in a step is unit/test_app_core.c's. Here is what the task
// adds: when it wakes, a firmware update that waits for it, and a loop that
// stands still -- its sign of life, and an update that goes on without it
// (docs/adr/0045-a-hung-firmware-restarts.md).

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "adp_storage_host.h"
#include "app/app_core.h"
#include "app/persisted_state.h"
#include "config/settings.h"
#include "domain/civil_time.h"
#include "event_loop.h"
#include "fake_clock.h"
#include "fake_device.h"
#include "fake_rtos.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hac_test.h"
#include "sensing/sensor_manager.h"
#include "ui/screen_firmware_update.h"

#define TICK_MS 10u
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
static adp_storage_host_t g_storage;
static persisted_state_t g_sleep_room;

// Lifted now; the loop is woken as the touch task wakes it.
static void tap(void)
{
    fake_finger_tap(&g_finger, on_title(), g_clock.now_ms);
    event_loop_post_input();
}

static usb_link_t g_usb;

static void facts(void *ctx, screen_inputs_t *in)
{
    (void)ctx;
    in->usb = g_usb;
}

static void stand_still_for_a_minute(void)
{
    vTaskDelay(pdMS_TO_TICKS(MINUTE_MS));
}

static void stand_still_for_ever(void)
{
    vTaskDelay(portMAX_DELAY);
}

// --- the composition ---------------------------------------------------------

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

// The composition's rest: sleeps of its own, while it is let to.
static struct {
    bool sleeps;
    uint32_t calls;
    uint64_t slept_ms;
} g_rest;

static uint32_t rest(void *ctx, uint32_t wait_ms)
{
    (void)ctx;
    g_rest.calls++;
    if (!g_rest.sleeps) {
        return wait_ms;
    }
    g_clock.now_ms += wait_ms;
    g_rest.slept_ms += wait_ms;
    return 0u;
}

static void start_with(bool a_sensor)
{
    fake_clock_init(&g_clock);
    fake_rtos_start(&g_clock);
    fake_panel_init(&g_panel, &g_clock);
    fake_room_init(&g_room, &g_clock);
    fake_finger_init(&g_finger);
    memset(&g_life, 0, sizeof(g_life));
    memset(&g_rest, 0, sizeof(g_rest));
    g_usb = USB_LINK_NONE;
    g_zone = time_zone_eu(120);

    const port_clock_t *clock = fake_clock_port(&g_clock);
    const sensor_manager_config_t sensors_cfg = sensor_manager_config_default();
    sensor_manager_init(&g_sensors, clock, NULL, &sensors_cfg);
    if (a_sensor) {
        HAC_CHECK_EQ_INT(sensor_manager_add(&g_sensors, &g_room.port, CYCLE_MS), HAL_OK);
    }
    HAC_CHECK_EQ_INT(adp_storage_host_init(&g_storage, NULL), HAL_OK);
    const app_core_deps_t core = {
        .clock = clock,
        .display = &g_panel.port,
        .input = &g_finger.port,
        .zone = &g_zone,
        .sensors = &g_sensors,
        .glass_pixels = g_glass_pixels,
        .glass_pixels_size = sizeof(g_glass_pixels),
        .storage = adp_storage_host_port(&g_storage),
        .sleep_room = &g_sleep_room,
        .hooks = {.ctx = &g_panel, .facts = facts, .around_redraw = fake_panel_supply},
    };
    app_core_config_t cfg = app_core_config_default();
    HAC_CHECK_EQ_INT(app_core_init(&g_core, &core, &cfg), HAL_OK);
    const event_loop_deps_t deps = {
        .core = &g_core, .clock = clock, .alive = sign_of_life, .rest = rest};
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
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));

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
    HAC_CHECK(g_clock.now_ms <= asked_ms + FAKE_PANEL_PARTIAL_MS + TICK_MS);
    stop();
}

// The image on the card may be the one that cures the loop of what it hangs on.
static void a_loop_that_stands_still_holds_an_update_up_only_once(void)
{
    start();
    fake_rtos_run_until(MINUTE_MS);

    firmware_update_progress_t p = {.stage = FIRMWARE_UPDATE_CHECKING, .total_bytes = 1500000u};
    g_panel.in_flush = stand_still_for_a_minute;
    const uint64_t stuck_ms = g_clock.now_ms;
    event_loop_firmware_update(&p);
    const uint64_t waited_ms = g_clock.now_ms - stuck_ms;
    HAC_CHECK(waited_ms >= 2u * FAKE_PANEL_FULL_MS && waited_ms <= 15u * SECOND_MS);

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
    HAC_CHECK(fake_panel_shows_the_last_frame(&g_panel));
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
    HAC_CHECK(g_life.longest_gap_ms <= EVENT_LOOP_LONGEST_WAIT_MS + FAKE_PANEL_FULL_MS);
    stop();
}

static void a_loop_that_stands_still_gives_none(void)
{
    start();
    fake_rtos_run_until(MINUTE_MS);
    g_panel.in_flush = stand_still_for_ever;
    tap();
    fake_rtos_run_until(MINUTE_MS + SECOND_MS);
    const uint32_t signs = g_life.signs;
    fake_rtos_run_until(HOUR_MS);
    HAC_CHECK_EQ_INT(g_life.signs, signs);
    fake_rtos_stop();  // the panel's supply is still up: the loop never came back
}

// --- when the loop runs ------------------------------------------------------

// The clock is set 200 ms before the sensor's next reading, and the bar's
// time is due on the glass. The redraw waits for nothing; the reading, which
// falls into it, is taken as soon as it is over.
static void the_clock_set_wakes_the_loop_and_the_sensor_is_read_after_the_redraw(void)
{
    start();
    fake_rtos_run_until(MINUTE_MS);
    const uint64_t due_ms = sensor_manager_slot(&g_sensors, 0u)->due_ms;
    const uint64_t set_ms = due_ms - 200u;
    fake_rtos_run_until(set_ms);

    fake_clock_set_wall(&g_clock, 1798000000000u);
    event_loop_post_time();
    fake_rtos_run_until(due_ms + CYCLE_MS / 2u);
    HAC_CHECK_EQ_INT(g_panel.partials, 1);
    HAC_CHECK(g_panel.flush_ms[1] < set_ms + TICK_MS);
    HAC_CHECK(g_room.last_read_ms >= due_ms);
    HAC_CHECK(g_room.last_read_ms <= g_panel.flush_ms[1] + FAKE_PANEL_PARTIAL_MS + TICK_MS);
    stop();
}

static void a_tap_wakes_the_loop_at_once(void)
{
    start();
    fake_rtos_run_until(MINUTE_MS);
    const uint64_t due_ms = sensor_manager_slot(&g_sensors, 0u)->due_ms;
    fake_rtos_run_until(due_ms - 200u);

    tap();
    fake_rtos_run_until(due_ms + CYCLE_MS / 2u);
    HAC_CHECK_EQ_INT(g_panel.fulls, 2);
    HAC_CHECK(g_panel.flush_ms[1] < due_ms - 200u + TICK_MS);
    stop();
}

// Whoever holds the button sees the disk's icon before the next reading.
static void the_card_lent_wakes_the_loop_at_once(void)
{
    start();
    fake_rtos_run_until(MINUTE_MS);
    const uint64_t due_ms = sensor_manager_slot(&g_sensors, 0u)->due_ms;
    fake_rtos_run_until(due_ms - 200u);

    g_usb = USB_LINK_DISK;
    event_loop_post_usb();
    fake_rtos_run_until(due_ms + CYCLE_MS / 2u);
    HAC_CHECK_EQ_INT(g_panel.partials, 1);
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

// The redraw stays due for as long as the panel fails; the loop sleeps until it
// is tried again, whatever the sensors want meanwhile.
static void a_failing_panel_does_not_keep_the_loop_awake(void)
{
    start();
    g_panel.failures_left = FAKE_PANEL_FAILS_FOR_EVER;
    fake_rtos_run_until(MINUTE_MS + HOUR_MS);

    HAC_CHECK(g_panel.flushes >= 60u && g_panel.flushes <= 70u);
    HAC_CHECK(fake_rtos_waits() <= 2u * (HOUR_MS / CYCLE_MS + g_panel.flushes));
    stop();
}

// The time between two steps is the composition's to sleep through, and the loop goes on
// when it is over, not a wait later.
static void a_wait_slept_through_is_not_waited_again(void)
{
    start();
    fake_rtos_run_until(MINUTE_MS);
    HAC_CHECK(g_rest.calls > 0u);
    const uint32_t reads = g_room.reads;
    g_rest.sleeps = true;
    fake_rtos_run_until(MINUTE_MS + HOUR_MS);
    // The tick every pass waits comes on top: 7 s of the hour's 720 readings.
    HAC_CHECK(g_room.reads - reads >= HOUR_MS / CYCLE_MS - 2u);
    HAC_CHECK(g_rest.slept_ms >= HOUR_MS * 9u / 10u);
    stop();
}

static uint32_t interval_told(void)
{
    settings_t s;
    HAC_CHECK(event_loop_settings(&s));
    return s.interval_s;
}

// The console's task only leaves them: the flash is the loop's to write.
static void settings_are_stored_by_the_loop(void)
{
    start();
    HAC_CHECK_EQ_INT(interval_told(), SETTINGS_INTERVAL_DEFAULT_S);
    fake_rtos_run_until(MINUTE_MS);
    HAC_CHECK(event_loop_change_setting(SETTING_INTERVAL, "60"));
    HAC_CHECK(event_loop_change_setting(SETTING_DYNAMIC, "off"));
    HAC_CHECK(event_loop_change_setting(SETTING_INTERVAL, "120"));
    port_storage_t *storage = adp_storage_host_port(&g_storage);
    HAC_CHECK_EQ_INT(settings_load(storage).interval_s, SETTINGS_INTERVAL_DEFAULT_S);
    fake_rtos_run_until(g_clock.now_ms + TICK_MS);
    HAC_CHECK_EQ_INT(settings_load(storage).interval_s, 120);
    HAC_CHECK(!settings_load(storage).dynamic);
    HAC_CHECK(!g_core.duty.settings.dynamic);
    HAC_CHECK_EQ_INT(interval_told(), 120);
    stop();
}

// Home Assistant may have changed one since: the console says what holds, and changing the
// other leaves it alone.
static void a_setting_changed_elsewhere_is_told_and_kept(void)
{
    start();
    fake_rtos_run_until(MINUTE_MS);
    const settings_t elsewhere = {.interval_s = 600u, .dynamic = true};
    HAC_CHECK_EQ_INT(app_core_change_settings(&g_core, &elsewhere), HAL_OK);
    HAC_CHECK(event_loop_change_setting(SETTING_DYNAMIC, "off"));
    fake_rtos_run_until(g_clock.now_ms + SECOND_MS);
    HAC_CHECK_EQ_INT(interval_told(), 600);
    HAC_CHECK_EQ_INT(settings_load(adp_storage_host_port(&g_storage)).interval_s, 600);
    HAC_CHECK(!g_core.duty.settings.dynamic);
    stop();
}

static void no_setting_waits_that_cannot_be_kept(void)
{
    start();
    HAC_CHECK(!event_loop_change_setting(SETTING_INTERVAL, "300000000"));
    unsigned taken = 0u;
    while (taken < 100u && event_loop_change_setting(SETTING_INTERVAL, "60")) {
        ++taken;
    }
    HAC_CHECK(taken >= 2u && taken < 100u);
    fake_rtos_run_until(MINUTE_MS);
    HAC_CHECK(event_loop_change_setting(SETTING_INTERVAL, "60"));
    stop();
}

// What was posted during a step is looked at before anything sleeps.
static void nothing_sleeps_while_something_is_posted(void)
{
    start();
    fake_rtos_run_until(MINUTE_MS);
    g_panel.in_flush = event_loop_post_network;
    const uint32_t calls = g_rest.calls;
    const uint32_t signs = g_life.signs;
    tap();
    fake_rtos_run_until(g_clock.now_ms + FAKE_PANEL_FULL_MS + TICK_MS);
    HAC_CHECK_EQ_INT(g_panel.fulls, 2);
    HAC_CHECK(g_life.signs - signs >= 2u);
    // One pass, the one with the redraw, went on without it.
    HAC_CHECK_EQ_INT((g_life.signs - signs) - (g_rest.calls - calls), 1);
    stop();
}

int main(void)
{
    HAC_RUN(an_update_waits_until_each_milestone_has_been_tried);
    HAC_RUN(a_loop_that_stands_still_holds_an_update_up_only_once);
    HAC_RUN(a_loop_with_nothing_to_do_still_gives_a_sign_of_life);
    HAC_RUN(a_loop_that_stands_still_gives_none);
    HAC_RUN(the_clock_set_wakes_the_loop_and_the_sensor_is_read_after_the_redraw);
    HAC_RUN(a_tap_wakes_the_loop_at_once);
    HAC_RUN(the_card_lent_wakes_the_loop_at_once);
    HAC_RUN(with_nothing_to_draw_the_loop_wakes_for_the_sensors_alone);
    HAC_RUN(a_failing_panel_does_not_keep_the_loop_awake);
    HAC_RUN(a_wait_slept_through_is_not_waited_again);
    HAC_RUN(settings_are_stored_by_the_loop);
    HAC_RUN(a_setting_changed_elsewhere_is_told_and_kept);
    HAC_RUN(no_setting_waits_that_cannot_be_kept);
    HAC_RUN(nothing_sleeps_while_something_is_posted);
    return hac_test_summary();
}
