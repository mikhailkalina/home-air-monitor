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

#include "app/link_hold.h"
#include "app/power_status.h"
#include "app/redraw_hold.h"
#include "app/screen_controller.h"
#include "app/update_policy.h"
#include "domain/civil_time.h"
#include "domain/measurement.h"
#include "frame/framebuffer.h"
#include "hal_status.h"
#include "port_clock.h"
#include "port_display.h"
#include "port_input.h"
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
    // A tap that changed what the screen is to show: `next`.
    void (*tapped)(void *ctx, const input_event_t *up, screen_id_t next);
    // The reporter's step, every one: `note` says what it published, if anything.
    void (*reported)(void *ctx, const reporter_t *reporter, const reporter_note_t *note,
                     uint64_t now_ms);
    // The link the screen shows is another one, for the `changes`-th time.
    void (*link_changed)(void *ctx, link_status_t shown, uint32_t changes, uint64_t now_ms);
    // A redraw begins, after waiting `held_ms` for a sensor; `partials` as in
    // app_redraw_t, before it.
    void (*redraw_begins)(void *ctx, const update_decision_t *d, uint32_t partials,
                          uint32_t held_ms, uint64_t now_ms);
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

    // What the diagnostics screen shows that only the composition knows: the
    // recorder's state, where the wall clock came from, the touch controller
    // and the RTC. Fills those fields of `in`; the rest are set already.
    void (*facts)(void *ctx, screen_inputs_t *in);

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

typedef struct {
    const port_clock_t *clock;
    port_display_t *display;
    port_input_t *input;        // may be NULL: no touch
    const time_zone_t *zone;    // the local time the footer shows
    sensor_manager_t *sensors;  // set up, its sources and priorities added
    power_status_t *power;      // set up, or NULL: the bar has no battery
    reporter_t *reporter;       // set up, or NULL: no telemetry, no link on the screen

    // Room for a second frame, what the glass shows, so that a partial refresh
    // is only as large as what changed: framebuffer_required_size() of the
    // display's. Not in this struct, because the composition knows which memory
    // has a quarter of a megabyte to spare.
    uint8_t *glass_pixels;
    size_t glass_pixels_size;

    app_observer_t observer;
    app_hooks_t hooks;
} app_core_deps_t;

typedef struct {
    update_policy_config_t policy;
    screen_controller_config_t screens;
    link_hold_config_t link;

    // How long a partial redraw may wait for a sensor due meanwhile, whose
    // deadline the flush, on this thread, would run over (app/redraw_hold.h,
    // docs/adr/0043, second amendment). 0, the default: it never waits. Full
    // refreshes, so every change of screen, and an update's progress never do.
    uint32_t redraw_hold_ms;
} app_core_config_t;

// Read by a composition for its log or its summary; written here alone.
typedef struct {
    app_core_deps_t deps;
    uint32_t redraw_hold_ms;

    air_reading_t reading;
    update_policy_t policy;
    screen_controller_t screens;
    link_hold_t link;
    reporter_status_t network;  // what the reporter and its network said last
    recorder_watch_t watch;
    recorder_event_t events[RECORDER_MAX_SOURCES];
    framebuffer_t glass;  // what the last flush that succeeded put there

    redraw_hold_t hold;
    uint32_t failures;              // redraws failed in a row
    uint64_t redraw_not_before_ms;  // after one: none is tried sooner
    bool deferral_told;

    bool update_pending;  // a firmware update's milestone waits for its redraw
    bool frame_shown;     // the first of the two hooks has run
    bool redraw_over;     // and the second
} app_core_t;

// The modules' own defaults, and no hold.
app_core_config_t app_core_config_default(void);

// `deps` is copied; what it points at must outlive the core. HAL_ERR_INVALID_ARG
// when something required is missing or glass_pixels is too small.
hal_status_t app_core_init(app_core_t *c, const app_core_deps_t *deps,
                           const app_core_config_t *cfg);

// Hands every event waiting in the input port to the screens. A step does so
// itself; for a composition that looks at its input more often than it steps.
// True: a tap has made a redraw due, so step now.
bool app_core_take_input(app_core_t *c);

// A firmware update has got to `progress`: the next step tries to show it, past
// any backoff, and what was touched before it counts for nothing
// (docs/adr/0039-firmware-update-progress-and-touch-lock.md).
void app_core_firmware_update(app_core_t *c, const firmware_update_progress_t *progress);

// Does what is due, and returns when to step again on the clock's now_ms():
// possibly a moment already past, or APP_CORE_NO_DEADLINE when only an event
// can change anything. Stepping sooner does no harm.
uint64_t app_core_step(app_core_t *c);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_APP_APP_CORE_H
