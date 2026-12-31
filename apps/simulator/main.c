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
//   simulator --headless --taps "30:60,30;45:600,419" ...   (the menu, its Diagnostics)
//   simulator --record out/rec --card-script "600:low;1200:out;1800:in" ...
//   simulator --telemetry loopback --net-script "600:down;1200:up" ...
//   simulator --telemetry stdout --device-id kitchen ...
//   simulator --telemetry loopback --firmware-script "60:offer;120:install" ...
//   simulator --headless --duration 86400 --power battery:3900 ...
//   simulator --headless --duration 306000 --power profile:scenarios/battery_drain.csv ...
//   HAC_MQTT_PASSWORD=... simulator --broker mqtt://192.168.1.10:1883 --mqtt-user hac ...
//
// Its parts: the command line (sim_args.h), the sensors (sim_sensors.h), the
// panel and the touches (sim_panel.h), the card (sim_card.h), the supply
// (sim_power.h), the MQTT side (sim_telemetry.h), and what is printed of the
// core's doings (sim_log.h).
//
// The wall clock: the PC's time of day when the run starts, or the one
// --wall-time pins, moving on with virtual time at --time-scale -- or none at
// all with --no-wall-time, which is the board with its RTC not yet set. The
// status bar shows it in the board's zone, Vilnius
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
// The card on the screens (docs/adr/0064-the-card-on-the-screen.md): --record's directory is it,
// and --card-script has it taken out, fill up or go to a PC; without --record there is none. What
// the home screen's sign says of it is a [card] line at each change.
//
// Touch (docs/adr/0025-touch-input-gt911.md): the window's clicks, and with
// --taps a script of taps for headless runs, go through port_input to
// core/app/screen_controller.c, as the board's GT911 does -- a tap on the stripes opens the
// menu, one on the house there closes it, and a [screen] line says how long the change took
// to reach the glass on the panel model. What is chosen there (a [look] line) lasts until the
// run ends.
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
// the status bar's icons show a session, no broker or no Wi-Fi once the link has
// held that state for a minute (core/app/link_hold.h); each change is printed as
// a [link] line. The diagnostics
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
// Firmware over the network (docs/adr/0067-firmware-over-the-network.md): with --firmware-script
// somebody offers a newer one over the broker model, and Home Assistant asks for it, or a tap does
// on the menu's page; its stages reach the screen as on the board, and the run ends where the board
// would restart. Nothing is fetched. A real broker's offers, scripts/offer_firmware.py's, are
// taken the same way.
//
// A battery (docs/adr/0052-the-battery-policy.md): with --power, the core paces the
// sensors and the reports by its supply. Whenever it may sleep, the simulated chip is switched off
// until the core's next step or until USB comes (docs/adr/0051-what-survives-a-deep-sleep.md): what
// its RAM holds is wiped, and a boot sets everything up again over what goes on without it -- the
// clock, the sensors, the glass, the network, the card, the board's flash and RTC memory. Each
// sleep is a [sleep] line, each change of the core's mode a [power] line, and the run ends with
// what the battery was spent on and how long a cell would last so, an ESTIMATE
// (platform/host/energy_model.h).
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
#include "adp_flash_host.h"
#include "adp_log_console.h"
#include "adp_storage_host.h"
#include "app/app_core.h"
#include "app/link_hold.h"
#include "app/persisted_state.h"
#include "app/power_status.h"
#include "domain/civil_time.h"
#include "domain/measurement.h"
#include "energy_meter.h"
#include "epd_model.h"
#include "frame/framebuffer.h"
#include "hal_status.h"
#include "history/history.h"
#include "host_time.h"
#include "port_clock.h"
#include "port_log.h"
#include "recording/recorder.h"
#include "sensing/sensor_manager.h"
#include "sim_args.h"
#include "sim_card.h"
#include "sim_firmware.h"
#include "sim_log.h"
#include "sim_network.h"
#include "sim_panel.h"
#include "sim_power.h"
#include "sim_sensors.h"
#include "sim_telemetry.h"

// The zone the status bar's time is shown in: the board's, Vilnius -- EET, UTC+2,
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

// The history's part of the board's flash: a megabyte (apps/firmware_esp32/partitions.csv).
#define SIM_HISTORY_SECTORS 256u

// What the simulated chip has in its RAM, and loses in a deep sleep; the sensors'
// drivers' and the reporter's parts of it are in their rigs.
typedef struct {
    sensor_manager_t sensors;
    power_status_t power;
    persisted_state_t sleep_room;
    history_t history;
    app_core_t core;
    recorder_t recorder;
} sim_ram_t;

// Deep sleep: whether the chip is off, and what came of it all.
typedef struct {
    bool asleep;
    bool lean;         // woken on a battery: the board sets up no touch then (ADR 0053)
    app_sleep_t last;  // the last answer, to print only a new one
    uint64_t since_ms;
    uint64_t total_ms;
    uint32_t count;
} sim_sleep_t;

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
    sim_power_t power;
    adp_storage_host_t storage;
    adp_flash_host_t flash;
    uint8_t flash_bytes[SIM_HISTORY_SECTORS * ADP_FLASH_HOST_SECTOR_BYTES];
    sim_telemetry_t telemetry;
    sim_card_t card;
    sim_network_t network;
    sim_firmware_t firmware;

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

static sim_telemetry_t *telemetry_of(sim_t *s)
{
    return has_telemetry(s) ? &s->telemetry : NULL;
}

static bool has_power(const sim_t *s)
{
    return s->args.power != NULL;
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
        printf("[sim] wall clock: none (--no-wall-time): the status bar says \"--:--\"\n");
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

static void set_up_card(sim_t *s)
{
    sim_card_set_up(&s->card, &s->ram.recorder, &s->rig, s->log, &s->zone);
}

// --- the core's hooks, `ctx` the simulator ---

// What the board's card's task does with the events its loop posts, here in the
// same loop: the simulator does not mind waiting on a disk.
static void on_reading(void *ctx, const air_reading_t *reading, const recorder_event_t *events,
                       size_t event_count, uint64_t now_ms)
{
    sim_t *s = ctx;
    (void)reading;
    energy_meter_samples(&s->power.meter, events, event_count);
    if (s->card.fitted) {
        for (size_t i = 0u; i < event_count; ++i) {
            recorder_record(&s->ram.recorder, &events[i]);
        }
        recorder_tick(&s->ram.recorder, now_ms);
    }
    if (has_telemetry(s)) {
        sim_telemetry_before_step(&s->telemetry, now_ms);
    }
}

static void facts(void *ctx, screen_inputs_t *in)
{
    sim_t *s = ctx;
    in->recorder.present = s->card.fitted;
    in->recorder.state = s->ram.recorder.medium.state;
    in->card = s->card.facts;
    in->clock_source = s->clock_word;
    in->touch.state = s->sleep.lean ? DIAG_DEVICE_ASLEEP : DIAG_DEVICE_RUNNING;
    // On USB, a desk's device: a PC has its serial port, or its card.
    in->usb = (in->reading->power_source == POWER_SOURCE_USB) ? USB_LINK_SERIAL : USB_LINK_NONE;
    if (s->card.facts.medium == CARD_MEDIUM_LENT) {
        in->usb = USB_LINK_DISK;
    }
    in->firmware.version = SIM_FIRMWARE_VERSION;
    in->given = sim_network_facts(&s->network, telemetry_of(s));
}

static void ask_of_the_card(void *ctx, card_work_t work)
{
    sim_t *s = ctx;
    sim_card_ask(&s->card, work, s->clock->now_ms(s->clock));
}

static void set_the_network_up(void *ctx, bool open)
{
    sim_t *s = ctx;
    sim_network_set_up(&s->network, telemetry_of(s), open, s->clock->now_ms(s->clock));
}

static bool install_firmware(void *ctx, const firmware_offer_t *offer)
{
    sim_t *s = ctx;
    return sim_firmware_install(&s->firmware, offer, s->clock->now_ms(s->clock));
}

// Set up by a power-on and by every boot after a deep sleep alike.
static bool set_up_core(sim_t *s)
{
    history_init(&s->ram.history, adp_flash_host_port(&s->flash));
    const app_core_deps_t deps = {
        .clock = s->clock,
        .display = s->panel.display,
        .input = &s->panel.input,
        .zone = &s->zone,
        .sensors = &s->ram.sensors,
        .power = has_power(s) ? &s->ram.power : NULL,
        .reporter = has_telemetry(s) ? &s->telemetry.reporter : NULL,
        .history = &s->ram.history,
        .glass_pixels = s->glass_pixels,
        .glass_pixels_size = s->frame_bytes,
        .storage = adp_storage_host_port(&s->storage),
        .sleep_room = has_power(s) ? &s->ram.sleep_room : NULL,
        .observer = sim_log_observer(&s->core_log),
        .hooks = {.ctx = s,
                  .on_reading = on_reading,
                  .facts = facts,
                  .card = ask_of_the_card,
                  .network_setup = set_the_network_up,
                  .firmware_install = install_firmware},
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
    s->core_log.meter = has_power(s) ? &s->power.meter : NULL;
    (void)adp_storage_host_init(&s->storage, NULL);
    adp_flash_host_init(&s->flash, s->flash_bytes, SIM_HISTORY_SECTORS);
    adp_flash_host_erase_all(&s->flash);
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
    sim_sensors_compose(&s->ram.sensors, &s->rig, s->clock, s->log);
    set_wall_clock(s);
    const int panel = sim_panel_start(&s->panel, &s->args, s->clock);
    if (panel != 0) {
        return panel;
    }
    print_start(s);
    if (!sim_card_start(&s->card, &s->args)) {
        return 1;
    }
    set_up_card(s);
    if (has_power(s)) {
        if (!sim_power_start(&s->power, &s->args, SIM_CO2_SOURCE_ID)) {
            return 2;
        }
        sim_power_set_up(&s->power, &s->ram.power);
    }
    if (has_telemetry(s) && !sim_telemetry_start(&s->telemetry, &s->args, sim_sensors_caps(&s->rig),
                                                 SIM_FIRMWARE_VERSION, s->clock, s->log)) {
        return 2;
    }
    if (!sim_firmware_start(&s->firmware, &s->args, telemetry_of(s))) {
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

// The clock moves on, and the supply with it.
static void pass(sim_t *s, uint64_t ms)
{
    adp_clock_virtual_advance(&s->vclock, ms);
    if (has_power(s)) {
        sim_power_at(&s->power, s->clock->now_ms(s->clock), ms);
    }
}

// Nothing to watch, so the clock jumps straight to what comes next: the core's
// deadline, a scripted tap, the network's script or the broker's own business, the card's, the
// network's setup, a firmware's script and its installation.
static void jump(sim_t *s, uint64_t next_step_ms, uint64_t next_network_ms)
{
    const uint64_t next_card_ms = s->sleep.asleep ? UINT64_MAX : sim_card_next_ms(&s->card);
    const uint64_t next_setup_ms = sim_network_next_ms(&s->network);
    const uint64_t next_firmware_ms = sim_firmware_next_ms(&s->firmware);
    const uint64_t now = s->clock->now_ms(s->clock);
    const uint64_t next_touch_ms = sim_panel_next_touch_ms(&s->panel);
    uint64_t target = next_step_ms;
    target = (next_touch_ms < target) ? next_touch_ms : target;
    target = (next_network_ms < target) ? next_network_ms : target;
    target = (next_card_ms < target) ? next_card_ms : target;
    target = (next_setup_ms < target) ? next_setup_ms : target;
    target = (next_firmware_ms < target) ? next_firmware_ms : target;
    if (target == APP_CORE_NO_DEADLINE) {
        target = now + SIM_HEADLESS_STEP_MS;
    }
    target = (stop_at_ms(s) < target) ? stop_at_ms(s) : target;
    if (target > now) {
        pass(s, target - now);
    }
}

// Virtual time follows real time through --time-scale.
static void follow_real_time(sim_t *s, uint64_t *last_real_ms)
{
    const uint64_t now = host_monotonic_ms();
    const uint64_t elapsed = (now >= *last_real_ms) ? now - *last_real_ms : 0u;
    *last_real_ms = now;
    pass(s, adp_clock_virtual_scale_ms(&s->vclock, elapsed));
}

// --- on a battery -----------------------------------------------------------------------

// The chip is off from here on.
static void switch_off(sim_t *s, uint64_t now_ms, uint64_t wake_ms)
{
    printf("[sleep] deep sleep now_ms=%llu until ", (unsigned long long)now_ms);
    if (wake_ms == APP_CORE_NO_DEADLINE) {
        printf("USB comes\n");
    } else {
        printf("%llu\n", (unsigned long long)wake_ms);
    }
    sim_card_suspend(&s->card, &s->ram.recorder, now_ms);
    memset(&s->ram, SIM_LOST_MEMORY, sizeof(s->ram));
    memset(s->glass_pixels, SIM_LOST_MEMORY, s->frame_bytes);
    if (has_telemetry(s)) {
        sim_telemetry_switch_off(&s->telemetry, now_ms);
    }
    s->sleep.asleep = true;
    s->sleep.since_ms = now_ms;
    s->sleep.count++;
}

// Everything that compose() set up in the chip, once more.
static void boot(sim_t *s, uint64_t now_ms)
{
    s->sleep.asleep = false;
    s->sleep.lean = true;
    s->sleep.total_ms += now_ms - s->sleep.since_ms;
    energy_meter_woke(&s->power.meter);
    sim_panel_restart(&s->panel);
    sim_sensors_reboot(&s->rig, &s->args, s->clock, s->log);
    sim_sensors_compose(&s->ram.sensors, &s->rig, s->clock, s->log);
    sim_power_set_up(&s->power, &s->ram.power);
    set_up_card(s);
    if (has_telemetry(s)) {
        sim_telemetry_reboot(&s->telemetry, s->log);
    }
    (void)set_up_core(s);
}

// Worth a line: somebody or something keeps it awake that has no line of its own.
static bool is_news(app_sleep_t sleep)
{
    return sleep == APP_SLEEP_SCREEN || sleep == APP_SLEEP_NOT_STORED;
}

// Returns when the loop is to look again: at the wake, when USB comes, or at the core's
// next step.
static uint64_t sleep_or_wait(sim_t *s, uint64_t next_step_ms)
{
    const uint64_t now_ms = s->clock->now_ms(s->clock);
    uint64_t wake_ms = 0u;
    const app_sleep_t sleep = app_core_prepare_sleep(&s->ram.core, &wake_ms);
    if (sleep != APP_SLEEP_READY && is_news(sleep) && sleep != s->sleep.last) {
        printf("[sleep] stays awake: %s now_ms=%llu\n", app_sleep_name(sleep),
               (unsigned long long)now_ms);
    }
    s->sleep.last = sleep;
    if (sleep == APP_SLEEP_TOUCH_SHOWN) {
        return now_ms;
    }
    if (sleep != APP_SLEEP_READY) {
        return next_step_ms;
    }
    switch_off(s, now_ms, wake_ms);
    const uint64_t usb_ms = sim_power_next_usb_ms(&s->power, now_ms);
    return (usb_ms < wake_ms) ? usb_ms : wake_ms;
}

static uint64_t step(sim_t *s)
{
    const uint64_t before_ms = s->clock->now_ms(s->clock);
    if (s->sleep.asleep) {
        boot(s, before_ms);
    }
    if (s->power.port.source == POWER_SOURCE_USB) {
        s->sleep.lean = false;  // the board restarts with everything
    }
    sim_card_at(&s->card, &s->ram.recorder, before_ms);
    sim_network_at(&s->network, before_ms);
    sim_firmware_at(&s->firmware, &s->ram.core, before_ms);
    uint64_t next = app_core_step(&s->ram.core);
    sim_card_say(&s->card, &s->ram.recorder, before_ms);
    if (has_power(s)) {
        // The drivers waited for their sensors on the same clock while it stepped.
        const uint64_t after_ms = s->clock->now_ms(s->clock);
        sim_power_at(&s->power, after_ms, after_ms - before_ms);
        next = sleep_or_wait(s, next);
    }
    const uint64_t now = s->clock->now_ms(s->clock);
    // The touch sign is taken off at once, and only once.
    return (next > now || s->sleep.last == APP_SLEEP_TOUCH_SHOWN) ? next
                                                                  : now + SIM_OVERDUE_STEP_MS;
}

// Touch at every pass, not only at the core's steps: a tap that changes the screen is
// a redraw due now. Asleep, and in a wake with no touch, nobody sees it.
static bool take_touch(sim_t *s)
{
    if (s->sleep.asleep || s->sleep.lean) {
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
    if (sim_firmware_restarts(&s->firmware)) {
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
        sim_firmware_script(&s->firmware, now_ms);

        // Asleep it hears nothing of the network's.
        const bool network =
            has_telemetry(s) && sim_telemetry_wakes(&s->telemetry, now_ms) && !s->sleep.asleep;
        const bool card = !s->sleep.asleep && now_ms >= sim_card_next_ms(&s->card);
        const bool setup = now_ms >= sim_network_next_ms(&s->network);
        const bool firmware = now_ms >= sim_firmware_next_stage_ms(&s->firmware);
        const bool tapped = take_touch(s);
        if (network || card || setup || firmware || tapped || now_ms >= next_step_ms) {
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
    sim_card_end(&s->card, s->sleep.asleep ? NULL : &s->ram.recorder, s->clock->now_ms(s->clock));
    const bool slept = s->sleep.count > 0u;
    if (has_telemetry(s)) {
        sim_telemetry_summary(&s->telemetry, slept);
    }
    if (has_telemetry(s) && !slept) {
        const link_hold_t *link = &s->ram.core.link;
        printf("[sim] link on the screen: %u changes, last %s\n", link->changes,
               link_status_name(link_hold_shown(link)));
    }
    if (slept) {
        const uint64_t now_ms = s->clock->now_ms(s->clock);
        const uint64_t asleep_ms =
            s->sleep.total_ms + (s->sleep.asleep ? now_ms - s->sleep.since_ms : 0u);
        printf("[sleep] summary: %u deep sleeps, %llu of %llu s asleep\n", s->sleep.count,
               (unsigned long long)(asleep_ms / 1000u), (unsigned long long)(now_ms / 1000u));
    }
    if (has_power(s)) {
        sim_power_summary(&s->power);
    }
}

static void dispose(sim_t *s)
{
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
