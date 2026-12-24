// SPDX-License-Identifier: Apache-2.0
//
// The simulator: composition and a wait loop, and nothing else.
//
// This is the same shape as apps/firmware_esp32/main/main.c and does the same
// job (docs/architecture.md 6.2): build adapters, hand them to the core
// (core/app/app_core.h), and wait between its steps -- here on a virtual clock.
// What runs in a step is the core's, the same on the board; if something here
// starts looking like a decision about air quality rather than about wiring,
// it belongs in core/.
//
//   simulator --scenario-co2 scenarios/co2_spike_meeting.csv
//             --scenario-env scenarios/normal_day.csv --time-scale 60
//   simulator --headless --frames out/ --duration 600
//   simulator --sensors fake-i2c --scenario-co2 ... --scenario-env ...
//   simulator --wall-time 2026-10-25T00:58:00Z ...    (or --no-wall-time)
//   simulator --record out/rec --scenario-co2 ... --scenario-env ...
//   simulator --recording card/data/2026-10-16_scd4x.csv
//             --recording card/data/2026-10-16_bme68x.csv
//   simulator --headless --taps "30:480,270;45:480,270" ...
//   simulator --telemetry loopback --net-script "600:down;1200:up" ...
//   simulator --telemetry stdout --device-id kitchen ...
//   simulator --headless --duration 86400 --power battery:3900 --deep-sleep ...
//   HAC_MQTT_PASSWORD=... simulator --broker mqtt://192.168.1.10:1883 --mqtt-user hac ...
//
// Its parts: the command line (sim_args.h), the sensors (sim_sensors.h), the
// panel and the touches (sim_panel.h), the MQTT side (sim_telemetry.h), and what
// is printed of the core's doings (sim_log.h).
//
// The wall clock: the PC's time of day when the run starts, or the one
// --wall-time pins, moving on with virtual time at --time-scale -- or none at
// all with --no-wall-time, which is the board with its RTC not yet set. The
// footer shows it in the board's zone, Vilnius
// (docs/adr/0023-wall-clock-and-the-time-of-the-last-update.md). Replaying
// recordings, it starts at the earliest of their first rows instead, unless
// one of those two options says otherwise.
//
// Recordings (docs/adr/0024-sd-card-recordings-and-debug-log.md): --record
// writes each source's rows into <dir>/data/ through the host's port_files,
// as the board writes them to its card, with the board's file names; and
// --recording replays such a file -- the board's, or the simulator's own --
// as the source that recorded it: the capabilities its header shows, the id
// and the priority that source has on the board, which the file name's tag
// says (_scd4x, _bme68x). So a day recorded on the board plays through the
// same sensor_manager merge.
//
// Touch (docs/adr/0025-touch-input-gt911.md): the window's clicks, and with
// --taps a script of taps for headless runs, go through port_input to
// core/app/screen_controller.c, as the board's GT911 does -- a tap switches
// between the home screen and the diagnostics screen, and a [screen] line says
// how long the change took to reach the glass on the panel model.
//
// Telemetry (docs/adr/0030-telemetry-ports-and-the-reporter.md): with
// --telemetry, core/reporting/reporter.c publishes the readings over
// port_telemetry to an MQTT broker model in memory
// (platform/host/adp_telemetry_loopback.h), over a simulated network
// (platform/host/adp_net_sim.h) that --net-script cuts and restores, as the
// board's will over Wi-Fi to a real broker. `stdout` prints every message the
// broker takes; `loopback` only the sessions and the wills, and a summary.
//
// The network on the screen (docs/adr/0031-the-network-on-the-screen.md):
// the status bar says "online", "no broker" or "no Wi-Fi" once the link has
// held that state for a minute (core/app/link_hold.h), and nothing without
// telemetry; each change is printed as a [link] line. The diagnostics
// screen shows the network's name, the signal, the address, and the
// session's state, messages, refusals and last message.
//
// A real broker (ADR 0030, amendment "The simulator on a real broker"): with
// --broker the same reporter publishes over libmosquitto
// (platform/host/adp_telemetry_mqtt.h) to a broker on the network -- a Home
// Assistant's -- and the simulator appears there as a device of its own. The
// broker, Home Assistant and libmosquitto's keepalive live in real time, so
// the loop then follows real time, headless too, at a --time-scale of 1 to
// 60, and a board's id (hac-<MAC>, core/reporting/topics.h) is refused: the
// simulator never takes a board's place. The password comes from
// HAC_MQTT_PASSWORD, never from the command line. The simulated network stays
// under it, and --net-script silences the session as Wi-Fi going would. The
// run ends -- --duration, Ctrl-C, the window closed, or the process killed --
// without a DISCONNECT, so the broker publishes the last will: Home Assistant
// shows the device unavailable, as when the board loses its power.
//
// Deep sleep (docs/adr/0051-what-survives-a-deep-sleep.md): with --deep-sleep, on a
// battery, whenever the core may sleep the simulated chip is switched off until the
// core's next step: what its RAM holds is wiped, and a boot sets everything up again
// over what goes on without it -- the clock, the sensors, the glass, the board's
// flash and RTC memory. The card's recorder goes on too, which the board's will have
// to be taught (phase 5e). Each sleep is a [sleep] line, and so is a new reason to
// stay awake.
//
// Not yet wired, and deliberately: the control panel.

#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "adp_clock_virtual.h"
#include "adp_files_dir.h"
#include "adp_log_console.h"
#include "adp_power_sim.h"
#include "adp_storage_host.h"
#include "app/app_core.h"
#include "app/battery_gauge.h"
#include "app/link_hold.h"
#include "app/persisted_state.h"
#include "app/power_status.h"
#include "domain/civil_time.h"
#include "domain/measurement.h"
#include "epd_model.h"
#include "frame/framebuffer.h"
#include "hal_status.h"
#include "host_time.h"
#include "port_clock.h"
#include "port_log.h"
#include "recording/recorder.h"
#include "sensing/sensor_manager.h"
#include "sim_args.h"
#include "sim_log.h"
#include "sim_panel.h"
#include "sim_sensors.h"
#include "sim_telemetry.h"

#define SIM_BATTERY_SOURCE_ID 3u  // --power's gauge, as the board's: not a sensor's

// --power's gauge: a lithium cell's span, outside which the voltage is no
// cell (core/app/battery_gauge.h), as the board's limits say.
#define SIM_LOWEST_CELL_MV 2500u
#define SIM_HIGHEST_CELL_MV 4400u

// The zone the footer's time is shown in: the board's, Vilnius -- EET, UTC+2,
// with the EU's summer time -- as apps/firmware_esp32/main/main.c has it.
#define SIM_LOCAL_STANDARD_OFFSET_MIN 120

// In real time: how long one pass waits before looking again. Small enough that
// the window stays responsive, large enough not to spin a CPU.
#define SIM_TICK_MS 20u

// Headless with no deadline at all (no sources, no timer pending): how far
// virtual time moves per pass.
#define SIM_HEADLESS_STEP_MS 1000u

// The next step after one whose deadline is already past: virtual time does not
// move by itself, and the loop must.
#define SIM_OVERDUE_STEP_MS 1000u

// What the simulated chip has in its RAM, and loses in a deep sleep; the sensors'
// drivers' part of it is in their rig.
typedef struct {
    sensor_manager_t sensors;
    power_status_t power;
    persisted_state_t sleep_room;
    app_core_t core;
} sim_ram_t;

// Deep sleep: whether the chip is off, and what came of it all.
typedef struct {
    bool asleep;
    app_sleep_t last;  // the last answer, to print only a new one
    uint64_t since_ms;
    uint64_t total_ms;
    uint32_t count;
} sim_sleep_t;

// What fills the RAM of a chip that is off.
#define SIM_LOST_MEMORY 0xA5

// Everything there is one of. Static, in main(): the sensors' rig and the
// models are too large for comfort on the stack.
typedef struct {
    sim_args_t args;
    // The run follows real time: with a window, or in front of a real broker,
    // which lives in it. Otherwise the clock jumps from deadline to deadline.
    bool realtime;

    adp_clock_virtual_t vclock;
    adp_log_console_t console;
    const port_clock_t *clock;
    const port_log_t *log;
    time_zone_t zone;
    const char *wall_source;  // where the wall clock came from, for the start's lines
    const char *clock_word;   // ... and for the diagnostics screen; NULL without one

    sim_sensors_rig_t rig;
    sim_panel_t panel;
    adp_power_sim_t power_port;
    adp_storage_host_t storage;
    sim_telemetry_t telemetry;
    adp_files_dir_t record_dir;
    recorder_t recorder;

    sim_log_t core_log;
    uint8_t *glass_pixels;  // the core's second frame, RAM like the rest
    size_t frame_bytes;
    sim_ram_t ram;
    sim_sleep_t sleep;
} sim_t;

static bool has_telemetry(const sim_t *s)
{
    return s->args.telemetry != SIM_TELEMETRY_OFF;
}

static bool has_recorder(const sim_t *s)
{
    return s->args.record_dir != NULL;
}

// --- the composition ---------------------------------------------------------------

// The wall clock: pinned, none, a recording's own first row, or this PC's.
static void set_wall_clock(sim_t *s)
{
    if (s->args.no_wall_time) {
        return;
    }
    uint64_t wall = host_wall_ms();
    s->wall_source = "this PC's";
    s->clock_word = "PC";
    if (s->args.wall_time_pinned) {
        wall = s->args.wall_time_ms;
        s->wall_source = "--wall-time";
        s->clock_word = "--wall-time";
    } else if (s->rig.earliest_utc_ms != 0u) {
        wall = s->rig.earliest_utc_ms;
        s->wall_source = "the recording's first row";
        s->clock_word = "recording";
    }
    adp_clock_virtual_set_wall(&s->vclock, wall);
}

static void print_start(const sim_t *s)
{
    const port_display_t *d = s->panel.display;
    printf("[sim] panel %ux%u, %u grey levels; policy limits: min full refresh %u ms, "
           "%u partial refreshes before a full one\n",
           d->width, d->height, 16u, d->min_full_refresh_interval_ms,
           d->max_partial_refreshes_before_full);
    printf("[sim] time scale x%.4g, %s, sensors: %s\n", s->args.time_scale,
           s->args.headless ? "headless" : "windowed",
           (s->args.sensors == SIM_SENSORS_FAKE_I2C) ? "fake-i2c (drivers over device models)"
                                                     : "replay");
    const uint64_t wall_ms = s->clock->wall_ms(s->clock);
    if (wall_ms == 0u) {
        printf("[sim] wall clock: none (--no-wall-time): the footer says \"updated --:--\"\n");
    } else {
        const civil_time_t utc = civil_time_from_unix_ms(wall_ms);
        const civil_time_t local = civil_time_local(wall_ms, &s->zone);
        printf("[sim] wall clock: %04d-%02u-%02uT%02u:%02u:%02uZ (%s), %02u:%02u in Vilnius\n",
               (int)utc.year, utc.month, utc.day, utc.hour, utc.minute, utc.second, s->wall_source,
               local.hour, local.minute);
    }
    for (size_t i = 0u; i < s->rig.recording_count; ++i) {
        printf("[sim] recording %s plays source id %u\n", s->rig.recordings[i].name,
               (unsigned)s->rig.recordings[i].port.id);
    }
}

// --record: the board's recorder over a directory, the same tags, so the files
// are named and laid out as on the card.
static bool start_recording(sim_t *s)
{
    const char *dir = s->args.record_dir;
    if (adp_files_dir_init(&s->record_dir, dir) != HAL_OK) {
        fprintf(stderr, "--record: cannot use %s as the card (is its parent there?)\n", dir);
        return false;
    }
    const recorder_config_t cfg = recorder_config_default();
    recorder_init(&s->recorder, adp_files_dir_port(&s->record_dir), s->log, &s->zone, &cfg);
    sim_sensors_record(&s->recorder, &s->rig);
    printf("[sim] recording into %s/data/\n", dir);
    return true;
}

// --power: a straight line from 3,300 mV empty to 4,200 mV full, not the
// board's ESTIMATE (platform/esp32_t5s3/board_battery.c): the simulator
// shows the plumbing, not a cell.
static void set_up_power(sim_t *s)
{
    static const battery_curve_point_t k_curve[] = {{3300u, 0u}, {4200u, 100u}};
    battery_gauge_config_t cfg = battery_gauge_config_default();
    cfg.curve = k_curve;
    cfg.curve_points = sizeof(k_curve) / sizeof(k_curve[0]);
    cfg.lowest_cell_mv = SIM_LOWEST_CELL_MV;
    cfg.highest_cell_mv = SIM_HIGHEST_CELL_MV;
    cfg.source_id = SIM_BATTERY_SOURCE_ID;
    power_status_init(&s->ram.power, adp_power_sim_port(&s->power_port), &cfg);
}

static bool start_power(sim_t *s)
{
    adp_power_sim_init(&s->power_port, POWER_SOURCE_UNKNOWN, 0u);
    if (!adp_power_sim_parse(&s->power_port, s->args.power)) {
        fprintf(stderr, "--power must be usb or battery:<mv>, <mv> 1 to 9999, not %s\n",
                s->args.power);
        return false;
    }
    set_up_power(s);
    printf("[sim] power: %s, the node at %u mV\n", power_source_name(s->power_port.source),
           (unsigned)s->power_port.battery_mv);
    return true;
}

// --- the core's hooks, `ctx` the simulator ---

// What the board's card's task does with the events its loop posts, here in the
// same loop: the simulator does not mind waiting on a disk.
static void on_reading(void *ctx, const air_reading_t *reading, const recorder_event_t *events,
                       size_t event_count, uint64_t now_ms)
{
    sim_t *s = ctx;
    (void)reading;
    if (has_recorder(s)) {
        for (size_t i = 0u; i < event_count; ++i) {
            recorder_record(&s->recorder, &events[i]);
        }
        recorder_tick(&s->recorder, now_ms);
    }
    if (has_telemetry(s)) {
        sim_telemetry_before_step(&s->telemetry, now_ms);
    }
}

static void facts(void *ctx, screen_inputs_t *in)
{
    const sim_t *s = ctx;
    in->recorder.present = has_recorder(s);
    in->recorder.state = s->recorder.medium.state;
    in->clock_source = s->clock_word;
}

// Set up by a power-on and by every boot after a deep sleep alike.
static bool set_up_core(sim_t *s)
{
    const app_core_deps_t deps = {
        .clock = s->clock,
        .display = s->panel.display,
        .input = &s->panel.input,
        .zone = &s->zone,
        .sensors = &s->ram.sensors,
        .power = (s->args.power != NULL) ? &s->ram.power : NULL,
        .reporter = has_telemetry(s) ? &s->telemetry.reporter : NULL,
        .glass_pixels = s->glass_pixels,
        .glass_pixels_size = s->frame_bytes,
        .storage = s->args.deep_sleep ? adp_storage_host_port(&s->storage) : NULL,
        .sleep_room = s->args.deep_sleep ? &s->ram.sleep_room : NULL,
        .observer = sim_log_observer(&s->core_log),
        .hooks = {.ctx = s, .on_reading = on_reading, .facts = facts},
    };
    const app_core_config_t cfg = app_core_config_default();
    return app_core_init(&s->ram.core, &deps, &cfg) == HAL_OK;
}

static bool start_core(sim_t *s)
{
    const port_display_t *d = s->panel.display;
    s->frame_bytes = framebuffer_required_size(d->width, d->height, d->format);
    s->glass_pixels = malloc(s->frame_bytes);
    s->core_log.panel = s->panel.model;
    (void)adp_storage_host_init(&s->storage, NULL);
    if (!set_up_core(s)) {
        fprintf(stderr, "cannot start the core: no memory for a %zu-byte frame?\n", s->frame_bytes);
        return false;
    }
    return true;
}

// Everything, in the order the board has it. 0, or the process's exit status.
static int compose(sim_t *s)
{
    adp_clock_virtual_init(&s->vclock, s->args.time_scale);
    s->clock = adp_clock_virtual_port(&s->vclock);
    adp_log_console_init(&s->console);
    s->log = adp_log_console_port(&s->console);
    s->zone = time_zone_eu(SIM_LOCAL_STANDARD_OFFSET_MIN);

    if (!sim_sensors_build(&s->rig, &s->args, &s->vclock, s->log)) {
        return 1;
    }
    sim_sensors_compose(&s->ram.sensors, &s->rig, &s->args, s->clock, s->log);
    set_wall_clock(s);
    const int panel = sim_panel_start(&s->panel, &s->args, s->clock);
    if (panel != 0) {
        return panel;
    }
    print_start(s);
    if (has_recorder(s) && !start_recording(s)) {
        return 1;
    }
    if (s->args.power != NULL && !start_power(s)) {
        return 2;
    }
    if (has_telemetry(s) && !sim_telemetry_start(&s->telemetry, &s->args, sim_sensors_caps(&s->rig),
                                                 s->clock, s->log)) {
        return 2;
    }
    return start_core(s) ? 0 : 1;
}

// --- the wait loop --------------------------------------------------------------------

// Ctrl-C or SIGTERM ends the run as --duration would: the summary is printed,
// and a real broker's session ends without a DISCONNECT, so the broker
// publishes its will. A second one kills at once.
static volatile sig_atomic_t g_stop_requested = 0;

static void on_stop_signal(int sig)
{
    g_stop_requested = 1;
    (void)signal(sig, SIG_DFL);
}

static uint64_t stop_at_ms(const sim_t *s)
{
    return (s->args.duration_s == 0u) ? UINT64_MAX : (uint64_t)s->args.duration_s * 1000u;
}

// Nothing to watch, so the clock jumps straight to what comes next: the core's
// deadline, a scripted tap, the network's script or the broker's own business.
static void jump(sim_t *s, uint64_t next_step_ms, uint64_t next_network_ms)
{
    const uint64_t now = s->clock->now_ms(s->clock);
    const uint64_t next_touch_ms = sim_panel_next_touch_ms(&s->panel);
    uint64_t target = next_step_ms;
    target = (next_touch_ms < target) ? next_touch_ms : target;
    target = (next_network_ms < target) ? next_network_ms : target;
    if (target == APP_CORE_NO_DEADLINE) {
        target = now + SIM_HEADLESS_STEP_MS;
    }
    target = (stop_at_ms(s) < target) ? stop_at_ms(s) : target;
    if (target > now) {
        adp_clock_virtual_advance(&s->vclock, target - now);
    }
}

// Virtual time follows real time through --time-scale.
static void follow_real_time(sim_t *s, uint64_t *last_real_ms)
{
    const uint64_t now = host_monotonic_ms();
    const uint64_t elapsed = (now >= *last_real_ms) ? now - *last_real_ms : 0u;
    *last_real_ms = now;
    adp_clock_virtual_advance(&s->vclock, adp_clock_virtual_scale_ms(&s->vclock, elapsed));
}

// --- deep sleep: --deep-sleep ---

// The chip is off from here on. Not zeros: whatever would go on reading it is to be
// seen.
static void switch_off(sim_t *s, uint64_t now_ms, uint64_t wake_ms)
{
    printf("[sleep] deep sleep now_ms=%llu until %llu\n", (unsigned long long)now_ms,
           (unsigned long long)wake_ms);
    memset(&s->ram, SIM_LOST_MEMORY, sizeof(s->ram));
    memset(s->glass_pixels, SIM_LOST_MEMORY, s->frame_bytes);
    s->sleep.asleep = true;
    s->sleep.since_ms = now_ms;
    s->sleep.count++;
}

// Everything that compose() set up in the chip, once more.
static void boot(sim_t *s, uint64_t now_ms)
{
    s->sleep.asleep = false;
    s->sleep.total_ms += now_ms - s->sleep.since_ms;
    sim_panel_restart(&s->panel);
    sim_sensors_reboot(&s->rig, &s->args, s->clock, s->log);
    sim_sensors_compose(&s->ram.sensors, &s->rig, &s->args, s->clock, s->log);
    set_up_power(s);
    (void)set_up_core(s);
}

// Returns when the loop is to look again: at the wake, or at the core's next step.
static uint64_t sleep_or_wait(sim_t *s, uint64_t next_step_ms)
{
    const uint64_t now_ms = s->clock->now_ms(s->clock);
    uint64_t wake_ms = next_step_ms;
    const app_sleep_t sleep = app_core_prepare_sleep(&s->ram.core, &wake_ms);
    if (sleep == APP_SLEEP_READY) {
        switch_off(s, now_ms, wake_ms);
    } else if (sleep != s->sleep.last && sleep != APP_SLEEP_MEASURING &&
               sleep != APP_SLEEP_TOO_SOON) {
        printf("[sleep] stays awake: %s now_ms=%llu\n", app_sleep_name(sleep),
               (unsigned long long)now_ms);
    }
    s->sleep.last = sleep;
    return wake_ms;
}

static uint64_t step(sim_t *s)
{
    if (s->sleep.asleep) {
        boot(s, s->clock->now_ms(s->clock));
    }
    uint64_t next = app_core_step(&s->ram.core);
    if (s->args.deep_sleep) {
        next = sleep_or_wait(s, next);
    }
    const uint64_t now = s->clock->now_ms(s->clock);
    return (next > now) ? next : now + SIM_OVERDUE_STEP_MS;
}

// Touch at every pass, not only at the core's steps: a tap that changes the screen is
// a redraw due now. Asleep, nobody sees it.
static bool take_touch(sim_t *s)
{
    if (s->sleep.asleep) {
        sim_panel_drop_touches(&s->panel);
        return false;
    }
    return app_core_take_input(&s->ram.core);
}

static bool run_goes_on(sim_t *s, uint64_t now_ms)
{
    bool on = sim_panel_present(&s->panel);
    if (now_ms >= stop_at_ms(s)) {
        on = false;
    }
    if (g_stop_requested) {
        printf("[sim] stopped by a signal at now_ms=%llu\n", (unsigned long long)now_ms);
        on = false;
    }
    return on;
}

static void run(sim_t *s)
{
    uint64_t last_real_ms = host_monotonic_ms();
    uint64_t next_step_ms = 0u;
    for (;;) {
        // What the network and the broker will do by themselves, and when: on
        // the board their adapters wake the loop; here it looks then.
        const uint64_t next_network_ms =
            has_telemetry(s) ? sim_telemetry_next_ms(&s->telemetry) : UINT64_MAX;
        if (s->realtime) {
            follow_real_time(s, &last_real_ms);
        } else {
            jump(s, next_step_ms, next_network_ms);
        }
        const uint64_t now_ms = s->clock->now_ms(s->clock);

        const bool network = has_telemetry(s) && sim_telemetry_wakes(&s->telemetry, now_ms);
        const bool tapped = take_touch(s);
        if (network || tapped || now_ms >= next_step_ms) {
            next_step_ms = step(s);
        }
        if (!run_goes_on(s, now_ms)) {
            return;
        }
        if (s->realtime) {
            host_sleep_ms(SIM_TICK_MS);
        }
    }
}

// --- the end ------------------------------------------------------------------------------

static void print_end(sim_t *s)
{
    epd_model_log_summary(s->panel.model);
    if (has_recorder(s)) {
        recorder_close(&s->recorder, s->clock->now_ms(s->clock));
        printf("[sim] recorded %u rows, %llu bytes, %u dropped, into %s/data/\n",
               recorder_rows_written(&s->recorder),
               (unsigned long long)recorder_bytes_written(&s->recorder),
               recorder_rows_dropped(&s->recorder), s->args.record_dir);
    }
    if (has_telemetry(s)) {
        sim_telemetry_summary(&s->telemetry);
        const link_hold_t *link = &s->ram.core.link;
        printf("[sim] link on the screen: %u changes, last %s\n", link->changes,
               link_status_name(link_hold_shown(link)));
    }
    if (s->args.deep_sleep) {
        const uint64_t now_ms = s->clock->now_ms(s->clock);
        const uint64_t asleep_ms =
            s->sleep.total_ms + (s->sleep.asleep ? now_ms - s->sleep.since_ms : 0u);
        printf("[sleep] summary: %u deep sleeps, %llu of %llu s asleep\n", s->sleep.count,
               (unsigned long long)(asleep_ms / 1000u), (unsigned long long)(now_ms / 1000u));
    }
}

static void dispose(sim_t *s)
{
    if (has_recorder(s)) {
        adp_files_dir_deinit(&s->record_dir);
    }
    if (has_telemetry(s)) {
        sim_telemetry_end(&s->telemetry);
    }
    sim_panel_close(&s->panel);
    sim_sensors_dispose(&s->rig);
    free(s->glass_pixels);
}

int main(int argc, char **argv)
{
    static sim_t s;
    if (!sim_args_parse(argc, argv, &s.args)) {
        return 2;
    }
    // A run in real time is watched as it happens, or logged into a file beside
    // a Home Assistant: each line goes out as it is printed, not when a buffer
    // fills. Set before anything is printed, as setvbuf() must be.
    s.realtime = !s.args.headless || s.args.telemetry == SIM_TELEMETRY_BROKER;
    if (s.realtime) {
        (void)setvbuf(stdout, NULL, _IOLBF, 0);
    }
    if (s.args.scenario_co2 == NULL && s.args.scenario_env == NULL &&
        s.args.recording_count == 0u) {
        fprintf(stderr,
                "nothing to replay: pass --scenario-co2, --scenario-env or --recording\n\n");
        sim_usage(argv[0]);
        return 2;
    }
    const int status = compose(&s);
    if (status != 0) {
        return status;
    }
    (void)signal(SIGINT, on_stop_signal);
    (void)signal(SIGTERM, on_stop_signal);
    run(&s);
    print_end(&s);
    dispose(&s);
    return 0;
}
