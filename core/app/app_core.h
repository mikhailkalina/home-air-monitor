// SPDX-License-Identifier: Apache-2.0
//
// The device's loop without the waiting (docs/architecture.md 6.1): one step
// does everything that is due -- touch, the sensors, the reporter, the link the
// screen shows, a redraw -- and says when the next step is. Whoever calls it
// waits: a FreeRTOS task on the board (apps/firmware_esp32/main/event_loop.c),
// a virtual clock in the simulator, a test that jumps from one deadline to the
// next. An event that comes earlier -- a touch, news from the network -- is
// only a reason to call it now: what happened waits in its port.
//
// The composition sets up the modules it alone can: the sensor manager with
// its sources and their priorities, the reporter with its topics, the battery's
// gauge. The rest -- the policy, the screens, the link's hold, the recorder's
// watch, the reading itself -- lives here. This struct is not for a small
// stack.
//
// On a battery (docs/adr/0052-the-battery-policy.md) it paces the sensors for
// one, reports once in a while, and lets the composition put the device to
// sleep in between: app_core_prepare_sleep(). It does so only where the composition gave
// it room to put its state together in, `sleep_room`; without it a battery is
// run down as USB is used, awake. A cell that is empty is left alone
// (docs/adr/0054-the-cut-off.md): what was under way ends, nothing new begins, one last
// frame says so, and the sleep after it has no end but USB.
//
// It logs nothing. The board writes log lines for a card and the simulator
// prints its own, so each is told what happened (app_observer_t) and says it
// in its words. What a composition has to do for a step, or in it, are the
// hooks (app_hooks_t). docs/adr/0047-app-core.md.
//
// Pure: no allocation, no I/O but through the ports, one thread.

#ifndef HAC_CORE_APP_APP_CORE_H
#define HAC_CORE_APP_APP_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app/duty_cycle.h"
#include "app/link_hold.h"
#include "app/persisted_state.h"
#include "app/power_policy.h"
#include "app/power_status.h"
#include "app/screen_controller.h"
#include "app/update_policy.h"
#include "config/look.h"
#include "domain/card.h"
#include "domain/civil_time.h"
#include "domain/measurement.h"
#include "frame/framebuffer.h"
#include "hal_status.h"
#include "history/history.h"
#include "port_clock.h"
#include "port_display.h"
#include "port_input.h"
#include "port_storage.h"
#include "recording/recorder.h"
#include "reporting/reporter.h"
#include "sensing/sensor_manager.h"
#include "ui/screen_firmware_update.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APP_CORE_NO_DEADLINE UINT64_MAX

// How a redraw ended (docs/adr/0044-how-a-redraw-ends.md).
typedef enum {
    APP_REDRAW_SHOWN = 0,      // flushed: the frame is on the glass
    APP_REDRAW_ALREADY_SHOWN,  // it was there already: nothing to flush, and done
    APP_REDRAW_FAILED,         // it did not get there: to be tried again
} app_redraw_result_t;

typedef struct {
    app_redraw_result_t result;
    hal_status_t status;  // what the flush returned; HAL_OK if there was none
    bool no_framebuffer;  // failed before any flush: the display had none to draw into
    uint32_t failures;    // redraws failed in a row, this one among them
    uint32_t partials;    // partial refreshes since the last full one, with this one
    const update_decision_t *decision;
    screen_redraw_note_t screen;  // what it carried to the glass; zero if it failed
} app_redraw_t;

// What happened, for a log. Each may be NULL. Pointers are for the call.
typedef struct {
    void *ctx;
    // A tap that changed what the screen is to show, `next`, or asked something of the card there.
    void (*tapped)(void *ctx, const input_event_t *up, screen_id_t next);
    // The reporter's step, every one: `note` says what it published, if anything.
    void (*reported)(void *ctx, const reporter_t *reporter, const reporter_note_t *note,
                     uint64_t now_ms);
    // The supply asks something else of the device: another mode, decided by a cell that
    // reads `battery_mv`, if it can be read.
    void (*mode_changed)(void *ctx, power_mode_t mode, const measurement_f32_t *battery_mv,
                         uint64_t now_ms);
    // A choice in the menu: `item` is `option` now, and will be after a restart if `stored` is
    // HAL_OK. For each of them, where one tap makes two.
    void (*look_chosen)(void *ctx, look_item_t item, uint8_t option, hal_status_t stored);
    // On a battery, between two regular measurements: an extra one asked for, or a look
    // taken.
    void (*paced)(void *ctx, const duty_cycle_note_t *note, uint64_t now_ms);
    // The history's flash answers otherwise than before, the first time among it: with HAL_OK
    // `end` is where its records are written on.
    void (*history_status)(void *ctx, hal_status_t status, const history_log_kept_t *end,
                           uint64_t now_ms);
    // The link the screen shows is another one, for the `changes`-th time.
    void (*link_changed)(void *ctx, link_status_t shown, uint32_t changes, uint64_t now_ms);
    // A redraw begins; `partials` as in app_redraw_t, before it. `unreported`: it says that
    // its numbers are newer than the last report's (air_reading_t).
    void (*redraw_begins)(void *ctx, const update_decision_t *d, uint32_t partials, bool unreported,
                          uint64_t now_ms);
    void (*redraw_ended)(void *ctx, const app_redraw_t *r);
    // A full refresh is due and the panel's minimum interval holds it, on a
    // panel that has no partial one: said once, until the next redraw.
    void (*redraw_deferred)(void *ctx, const update_decision_t *d, uint64_t now_ms);
} app_observer_t;

// What the composition does in a step. Each may be NULL, and none may wait but
// where it says so.
typedef struct {
    void *ctx;

    // Every step, after the poll: the reading as the screens will have it, and
    // the samples and failures since the last step, for a recorder.
    void (*on_reading)(void *ctx, const air_reading_t *reading, const recorder_event_t *events,
                       size_t event_count, uint64_t now_ms);

    // What the screens show that only the composition knows: the touch controller,
    // the USB cable's other end, and the recorder's state and its card, which are signs on the
    // home screen; the version of the firmware that runs, for the menu; the network and the broker
    // that somebody gave, for theirs; and for the diagnostics where the wall clock came from and
    // the RTC. Fills those fields of `in`; the rest are set already. Every step, and at every
    // redraw.
    void (*facts)(void *ctx, screen_inputs_t *in);

    // Somebody asks for `work` on the card. How far it is and what came of it is said by `facts`,
    // from its next call on: until it is over nothing else is asked for on the screen.
    void (*card)(void *ctx, card_work_t work);

    // Somebody has opened the network's setup from a phone, with `open`, or it is over: until the
    // other is said the device is to be a network of its own, or not. How far it is with that is
    // said by `facts`. It comes once the page is on the glass, and the panel idle. On a battery no
    // report begins while it is open, and the device does not sleep.
    void (*network_setup)(void *ctx, bool open);

    // The firmware `offer`, which is copied, is to be fetched and installed: somebody asks for it
    // at the screen or in Home Assistant (docs/adr/0067-firmware-over-the-network.md). True: it has
    // begun, and app_core_firmware_update() says how far it is, a failure included. Until then the
    // network is kept, and the device does not sleep. False: it cannot begin, which the screen
    // says as a failure. NULL: this device takes none.
    bool (*firmware_install)(void *ctx, const firmware_offer_t *offer);

    // Work of the composition's that has to be done on this thread, in short
    // steps, with a deadline of its own, which it returns; APP_CORE_NO_DEADLINE
    // for none. Every step, after the reporter's. May use the sensors' bus, for
    // some tens of milliseconds.
    uint64_t (*work)(void *ctx, uint64_t now_ms);

    // As a redraw begins, before the frame is rendered, with true; once it is
    // over, whatever came of it, with false: the panel's supply made ready
    // while the frame is rendered (docs/adr/0043, amendment). May wait some tens
    // of milliseconds as it begins.
    void (*around_redraw)(void *ctx, bool begins);

    // Once: a frame is on the glass for the first time, at whichever attempt
    // that was. While every flush fails, never.
    void (*first_frame_shown)(void *ctx);

    // Once: the first redraw is over and the panel idle, whether or not it was
    // shown; after first_frame_shown() if it was.
    void (*first_redraw_over)(void *ctx, bool shown);
} app_hooks_t;

// Why the core may not be put to sleep now, or that it may.
typedef enum {
    APP_SLEEP_READY = 0,    // its state is stored: cut the power, wake it at the time given
    APP_SLEEP_NO_ROOM,      // the composition gave it nowhere to keep its state
    APP_SLEEP_ON_USB,       // or on a supply that is not known
    APP_SLEEP_NETWORK,      // a report is under way
    APP_SLEEP_SCREEN,       // somebody is looking: another screen than home is up, or asked for,
                            // or was closed by a tap a moment ago (APP_CORE_AFTER_A_PERSON_MS)
    APP_SLEEP_TOO_SOON,     // something is due before a sleep pays (shortest_sleep_ms)
    APP_SLEEP_MEASURING,    // a sensor is; the next step collects it
    APP_SLEEP_TOUCH_SHOWN,  // the glass says that touch works: a step, now, takes that off it
    APP_SLEEP_NOT_STORED,   // the storage failed
} app_sleep_t;

typedef struct {
    const port_clock_t *clock;
    port_display_t *display;
    port_input_t *input;        // may be NULL: no touch
    const time_zone_t *zone;    // the local time the status bar shows
    sensor_manager_t *sensors;  // set up, its sources and priorities added
    power_status_t *power;      // set up, or NULL: the bar has no battery
    reporter_t *reporter;       // set up, or NULL: no telemetry
    history_t *history;         // set up, or NULL: the graphs have nothing to show

    // Room for a second frame, what the glass shows, so that a partial refresh
    // is only as large as what changed: framebuffer_required_size() of the
    // display's. Not in this struct, because the composition knows which memory
    // has a quarter of a megabyte to spare.
    uint8_t *glass_pixels;
    size_t glass_pixels_size;

    // Where the look is kept that the owner has chosen (core/config/look.h), read once, as
    // the core is set up. NULL: a choice in the menu lasts until the next restart.
    port_storage_t *storage;
    // Room to put together in what goes to `storage` before a deep sleep, of the
    // composition's for the reason above. NULL: never put to sleep. Not without `storage`.
    persisted_state_t *sleep_room;

    app_observer_t observer;
    app_hooks_t hooks;
} app_core_deps_t;

// CHOICE: a deep sleep shorter than this is not worth its wake, by a wide margin. A wake of the
// battery firmware is some 17 mC, laying the board down included: seven seconds of the 2.5 mA
// that light sleep draws more (docs/hardware/board_notes.md, "What it draws").
#define APP_CORE_DEFAULT_SHORTEST_SLEEP_MS 20000u

// CHOICE: how often a battery's device tries the frame it is to leave on the glass, an empty
// cell's last one or the home screen after another, before it sleeps without it. The
// panel's failures that clear themselves are over by then, 3 s after the first, and one
// that does not must not hold up the sleep. A later wake tries again.
#define APP_CORE_FRAME_TRIES 3u

// CHOICE: how long a PC must be gone from the USB cable before the glass says so, but for a
// cable that is out, which says so at once. A PC loses the serial port for about a second when
// the card's disk goes and the port comes back (docs/adr/0036-the-card-as-a-usb-disk.md):
// shown, that would be a redraw for nothing and one to put it right.
#define APP_CORE_PC_GONE_AFTER_MS 3000u

// CHOICE, the owner's of 2026-12-28: on a battery, how long touch goes on after somebody's tap has
// put the home screen on the glass, before the device sleeps: time to look at a new layout and to
// go back for another (docs/adr/0058-the-menu-and-the-look.md).
#define APP_CORE_AFTER_A_PERSON_MS 10000u

typedef struct {
    update_policy_config_t policy;
    screen_controller_config_t screens;
    link_hold_config_t link;
    uint32_t shortest_sleep_ms;
} app_core_config_t;

// Read by a composition for its log or its summary; written here alone.
typedef struct {
    app_core_deps_t deps;

    air_reading_t reading;
    update_policy_t policy;
    screen_controller_t screens;
    look_t look;  // the owner's choices in the menu
    link_hold_t link;
    duty_cycle_t duty;
    reporter_status_t network;  // what the reporter and its network said last
    recorder_watch_t watch;
    recorder_event_t events[RECORDER_MAX_SOURCES];
    framebuffer_t glass;       // what the last flush that succeeded put there
    bool glass_known;          // `glass` holds it: not yet after a deep sleep
    uint64_t rendered_ms;      // when what is there was drawn
    uint64_t others_due_ms;    // what the last step returned but for the sensors' and ...
    uint64_t report_due_ms;    // ... the reporter's
    bool report_follows;       // a report is to carry what this step draws
    uint32_t sleeps;           // deep sleeps since the last cold start
    bool about_to_sleep;       // the touch sign is to go: APP_SLEEP_TOUCH_SHOWN was said, or
                               // nobody closed the last screen
    uint64_t person_until_ms;  // somebody has just closed one, and may want it back
    bool setup_open;           // hooks.network_setup said so
    bool installing;           // hooks.firmware_install has begun, and it is not over
    bool pc_gone;              // the glass still says that there is one
    uint64_t pc_gone_since_ms;

    uint32_t failures;              // redraws failed in a row
    uint64_t redraw_not_before_ms;  // after one: none is tried sooner
    bool deferral_told;
    bool history_told;  // observer.history_status was, of ...
    hal_status_t history_status;
    uint32_t shortest_sleep_ms;

    bool update_pending;  // a firmware update's milestone waits for its redraw
    bool frame_shown;     // the first of the two hooks has run
    bool redraw_over;     // and the second
} app_core_t;

// The modules' own defaults, and no hold.
app_core_config_t app_core_config_default(void);

// `deps` is copied; what it points at must outlive the core. HAL_ERR_INVALID_ARG
// when something required is missing or glass_pixels is too small.
//
// After a deep sleep that app_core_prepare_sleep() allowed, the core goes on from
// where it was, with the sensor manager and the power status it is given, which have
// just been set up: `sleeps` is not 0. After anything else -- no block stored, a
// damaged one, a clock that has started again from 0 -- it starts from nothing. The
// once-only hooks are not run again after a sleep.
hal_status_t app_core_init(app_core_t *c, const app_core_deps_t *deps,
                           const app_core_config_t *cfg);

// Hands every event waiting in the input port to the screens. A step does so
// itself; for a composition that looks at its input more often than it steps.
// True: a tap has made a redraw due, so step now. What the menu's taps choose is in force and
// stored here too.
bool app_core_take_input(app_core_t *c);

// A firmware update has got to `progress`: the next step tries to show it, past
// any backoff, and what was touched before it counts for nothing
// (docs/adr/0039-firmware-update-progress-and-touch-lock.md). A failure ends what
// hooks.firmware_install began.
void app_core_firmware_update(app_core_t *c, const firmware_update_progress_t *progress);

// Does what is due, and returns when to step again on the clock's now_ms():
// possibly a moment already past, or APP_CORE_NO_DEADLINE when only an event
// can change anything. Stepping sooner does no harm.
uint64_t app_core_step(app_core_t *c);

// Between two steps: may the device be put into a deep sleep now, everything it is
// made of but the clock, the sensors, the glass and `storage` without power?
// APP_SLEEP_READY: yes, until `*wake_ms`, which is when its sensors are worth waking for
// -- a report that falls due meanwhile rides along -- or APP_CORE_NO_DEADLINE with a
// cell that is not to be drained any further: then only USB wakes it, and the sensors that
// can draw less than idle have been put to that. The core is not to
// be stepped again but by the boot that follows. Anything else: no, step it when it
// said -- after APP_SLEEP_TOUCH_SHOWN at once -- and `*wake_ms` is left alone. Whoever calls it
// does the sleeping: it is one platform's, and does not return
// (docs/adr/0051-what-survives-a-deep-sleep.md).
app_sleep_t app_core_prepare_sleep(app_core_t *c, uint64_t *wake_ms);

// Whether the panel has failed APP_CORE_FRAME_TRIES times in a row at the frame that a sleep
// is to leave on the glass, so that no sleep waits for it any longer: neither this core's nor
// one that the composition holds up for its own first frame. The tries go on, an hour apart on
// a battery, and `first_frame_shown` comes with the one that succeeds, sleeps in between or not.
bool app_core_panel_given_up(const app_core_t *c);

// "ready", "no_room", "on_usb"..., for logs; never NULL.
const char *app_sleep_name(app_sleep_t sleep);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_APP_APP_CORE_H
