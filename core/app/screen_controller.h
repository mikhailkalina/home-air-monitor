// SPDX-License-Identifier: Apache-2.0
//
// Which screen is on the panel, and the one consumer of port_input
// (docs/adr/0025-touch-input-gt911.md). app_core (core/app/app_core.h) calls
// it as it calls sensor_manager_poll() and update_policy, and it says when it
// next wants to be called.
//
// The ordinary screens: home (core/ui/screen_home.h) and the menu's: the menu itself
// (core/ui/screen_menu.h), whose tiles are more than one page of it holds, and what they open --
// the look (core/ui/screen_look.h), the sensors (core/ui/screen_sensors.h), and under it the
// history of each (core/ui/screen_history.h), the languages (core/ui/screen_languages.h), the
// recordings' card (core/ui/screen_card.h), which has one more that asks before the card is given
// up, the network (core/ui/screen_network.h), which has one more too, the diagnostics
// (core/ui/screen_diagnostics.h) and the firmware (core/ui/screen_firmware.h). A tap
// (core/app/tap.h) on the stripes in the home screen's corner opens the menu, and one on a reading
// there its history. A page's header has a button for each page above it, the same however it was
// come to, and the house in the corner leads home from each; the menu is come back to at the page
// that it was left at. A tap on nothing does nothing. All of them go home on
// their own once nothing has touched the panel for a while -- a screen left up would otherwise hide
// the readings the device exists to show
// (docs/adr/0058-the-menu-and-the-look.md, docs/adr/0062-the-history-of-the-readings.md).
//
// A choice on a page is the caller's to carry out:
// screen_controller_input() says which, and the look that is then in force comes back with
// screen_inputs_t; and so is what is asked of the card, and how far it is. A firmware that is to be
// installed is the caller's too: how far that is comes as screen_controller_firmware_update().
//
// A tap counts for the screen that was on the glass under it: one made before a new screen
// has come is for neither.
//
// A change of screen goes out at once. From home and back it is a full refresh,
// update_policy_request(), as it is for an update and an empty cell; among the menu's
// screens a partial one of what differs
// (docs/adr/0034-a-change-of-screen-is-a-full-refresh.md, "Amendment"). No
// separate feedback for the tap: the screen changing is the feedback. When
// the redraw that carries it reaches the glass, screen_controller_committed()
// says so, with the time from the touch to that moment -- what the loops
// log as the latency a person sees.
//
// While a screen is up, what makes it redraw is that screen's own business:
// the home screen's is update_policy_evaluate() over the reading. The others each compare what
// they would say with what they do, and ask update_policy_evaluate_partial_content(): the
// diagnostics the view they were drawn from (diag_view_equal()), and so the menu
// (screen_menu_equal()) and the card's page (card_view_equal()); the sensors' page the readings, by
// what moves the home screen (update_policy_readings_moved()); the network's pages how it goes
// with that, the firmware's whether there is a newer one; a history its stretch of time, and how
// many records there are if that one ends now; and all of them the look.
//
// A firmware update is modal (ui/screen_firmware_update.h): milestones
// redraw immediately, while touch and the diagnostics timeout are ignored.
// Failure unlocks touch and returns home by tap or after a short timeout.
//
// While the cell is empty (screen_controller_cell_empty()) the battery-empty screen
// (ui/screen_battery_empty.h) takes the home screen's place: it is drawn once, answers no
// touch, and stays on the glass until USB comes.
//
// Pure: no allocation, no I/O, every time from the events or the caller.

#ifndef HAC_CORE_APP_SCREEN_CONTROLLER_H
#define HAC_CORE_APP_SCREEN_CONTROLLER_H

#include <stdbool.h>
#include <stdint.h>

#include "app/tap.h"
#include "app/update_policy.h"
#include "config/look.h"
#include "domain/card.h"
#include "domain/civil_time.h"
#include "domain/firmware.h"
#include "domain/measurement.h"
#include "domain/network.h"
#include "frame/framebuffer.h"
#include "history/history.h"
#include "port_input.h"
#include "recording/recorder.h"
#include "reporting/reporter.h"
#include "sensing/sensor_manager.h"
#include "ui/card_view.h"
#include "ui/diagnostics_view.h"
#include "ui/firmware_view.h"
#include "ui/graph_stretch.h"
#include "ui/screen_firmware_update.h"
#include "ui/screen_menu.h"

#ifdef __cplusplus
extern "C" {
#endif

// CHOICE: the diagnostics screen goes home after this long untouched. Long
// enough to watch the network's states change on it while testing -- an
// outage's loss and return take minutes -- short enough that it is not what
// the room sees for long. The owner's, 2026-10-23: a minute before. The way
// home is a full refresh, which starts the partial-refresh budget over, so
// the redraws the screen makes while it is up cost the home screen nothing
// (docs/adr/0038-the-diagnostics-screen-is-a-developers.md).
#define SCREEN_CONTROLLER_DEFAULT_DIAGNOSTICS_TIMEOUT_MS 300000u

// CHOICE: the menu, the look and the languages go home after this long untouched. Long enough to
// look from one tile to the next, and nothing is lost by it: each choice is in force already.
#define SCREEN_CONTROLLER_DEFAULT_MENU_TIMEOUT_MS 60000u

// CHOICE: a history goes home after this long untouched. It is read longer than a menu; and on a
// battery the device stays awake for as long.
#define SCREEN_CONTROLLER_DEFAULT_HISTORY_TIMEOUT_MS 120000u

// CHOICE: the network's setup from a phone goes home after this long untouched, and is over with
// that: time to find the phone, to join, and to look a password up. It is the only end that nobody
// asks for, and until then the device is off its network, and awake.
#define SCREEN_CONTROLLER_DEFAULT_SETUP_TIMEOUT_MS 600000u

// CHOICE: while the diagnostics screen is up, or one that says how it is with the card, the network
// or the firmware, the loop looks at what it would say at least this often, so a change no event
// announces -- the signal the network adapter reads on its own task, the card's state, the RTC
// written at the console -- is on the glass within a second and a partial refresh, whatever the
// sensors' pace. A look that finds nothing changed draws nothing
// (docs/adr/0038-the-diagnostics-screen-is-a-developers.md, "Amendment").
#define SCREEN_CONTROLLER_LOOK_MS 1000u

// CHOICE: leave an update failure visible long enough to read, then go home.
#define SCREEN_CONTROLLER_UPDATE_ERROR_TIMEOUT_MS 10000u

#define SCREEN_CONTROLLER_NO_DEADLINE UINT64_MAX

typedef enum {
    SCREEN_HOME = 0,
    SCREEN_MENU,
    SCREEN_LOOK,
    SCREEN_SENSORS,
    SCREEN_HISTORY,
    SCREEN_LANGUAGES,
    SCREEN_CARD,
    SCREEN_CARD_EJECT,
    SCREEN_NETWORK,
    SCREEN_NETWORK_SETUP,
    SCREEN_DIAGNOSTICS,
    SCREEN_FIRMWARE,
    SCREEN_FIRMWARE_UPDATE,
    SCREEN_BATTERY_EMPTY,
} screen_id_t;

// What asked for a change of screen.
typedef enum {
    SCREEN_BY_TAP = 0,
    SCREEN_BY_TIMEOUT,   // nobody has touched for a while, or the update's error has stood
    SCREEN_BY_FIRMWARE,  // an update has begun
    SCREEN_BY_SUPPLY,    // the cell is empty, or USB is in again
    SCREEN_BY_CARD,      // the card that was asked about is not there any more
} screen_cause_t;

typedef struct {
    tap_config_t tap;
    uint32_t diagnostics_timeout_ms;
    uint32_t menu_timeout_ms;
    uint32_t history_timeout_ms;
    uint32_t setup_timeout_ms;
} screen_controller_config_t;

// What an event from port_input came to.
typedef enum {
    SCREEN_TAP_NOTHING = 0,  // no tap yet, or nothing there to tap
    SCREEN_TAP_CHANGES,      // another screen or page, or another graph on this one: to be redrawn
    SCREEN_TAP_CHOOSES,      // `choices` are to be in force, and may be already
    SCREEN_TAP_ASKS_CARD,    // `work` is to be done on the card: something to be redrawn too
    SCREEN_TAP_INSTALLS,     // the firmware `version` is to be installed
} screen_tap_kind_t;

typedef struct {
    screen_tap_kind_t kind;
    look_choices_t choices;
    card_work_t work;
    const char *version;  // as the glass offers it; valid until the next redraw
} screen_tap_t;

// What the recorder says, if there is one: on the board the card's task
// owns it, and hands this over (apps/firmware_esp32/main/card_writer.h).
typedef struct {
    bool present;
    recorder_state_t state;
} screen_recorder_t;

// What the screens draw from, read together after the poll.
typedef struct {
    const air_reading_t *reading;  // required
    // port_clock's time at which reading->wall_time_ms was read
    // (view_model_build()).
    uint64_t now_ms;
    const time_zone_t *zone;          // required: the home screen's local time
    const look_t *look;               // required: the owner's choices, as they are now
    const sensor_manager_t *sensors;  // may be NULL
    history_t *history;               // may be NULL: the graphs have nothing to show
    screen_recorder_t recorder;
    card_facts_t card;  // what it records to; what the bar's sign says of it is the reading's
    // The reporter and its network (reporter_status()), or NULL without
    // telemetry; the held link the bar shows is the reading's.
    const reporter_status_t *network;
    network_facts_t given;  // the network and the broker that somebody gave, and their setup
    // The devices beside the sensors (diagnostics_view.h); zero: none.
    diag_touch_t touch;
    diag_rtc_t rtc;
    usb_link_t usb;            // as it is now; what the bar shows is the reading's
    const char *clock_source;  // may be NULL (diagnostics_view.h)
    firmware_facts_t firmware;
} screen_inputs_t;

// What a redraw that reached the panel carried.
typedef struct {
    bool screen_changed;  // it put a new screen on the glass
    screen_cause_t by;    // and this asked for it
    screen_id_t screen;
    uint64_t latency_ms;  // from when it was asked, by a tap the finger's lift, to the end
                          // of the flush
} screen_redraw_note_t;

// Which graph is asked for, and what was drawn of it.
typedef struct {
    graph_period_t period;
    uint32_t to_s;            // where it ends (ui/graph_stretch.h); GRAPH_TO_NOW
    uint32_t records;         // that the history had then (history_t)
    graph_stretch_t stretch;  // of one that was drawn
} screen_graph_t;

// What changes of the network while one of its screens is up: its names do not.
typedef struct {
    network_wifi_t wifi;
    int8_t rssi_dbm;
    link_status_t link;
    network_setup_state_t setup;
} screen_network_state_t;

// What changes of the firmware while a screen that says so is up.
typedef struct {
    firmware_news_t news;
    char version[FIRMWARE_VERSION_MAX];  // that is offered; "" for none
} screen_firmware_state_t;

typedef struct {
    screen_controller_config_t cfg;
    tap_t tap;

    screen_id_t screen;  // the one to show
    bool cell_empty;     // the one to go back to is the battery-empty screen, not home
    uint64_t last_touch_ms;

    bool change_pending;  // a change of screen not yet on the glass
    screen_cause_t change_by;
    uint64_t change_asked_ms;

    // Whether the stripes and the readings on the glass answer, as it says itself.
    touch_status_t shown_touch;
    touch_status_t pending_touch;

    // The page of the menu to show; and what the menu says, on the glass and in the frame being
    // drawn now. Such views are kept here rather than on the event loop's stack, which has a few
    // kilobytes free.
    uint8_t menu_page;
    screen_menu_view_t shown_menu;
    screen_menu_view_t pending_menu;

    diag_view_t shown_diag;
    diag_view_t pending_diag;

    // What the card's page says of the card, likewise; and which card that page was of, for the one
    // that asks about it.
    card_view_t shown_card;
    card_view_t pending_card;
    uint32_t card_mounts;

    // How it goes with the network, on the glass and in the frame being drawn now.
    screen_network_state_t shown_network;
    screen_network_state_t pending_network;

    // What is said of a newer firmware, likewise.
    screen_firmware_state_t shown_firmware;
    screen_firmware_state_t pending_firmware;

    // The look that the screen on the glass is drawn in, and that of the one being drawn now.
    look_t shown_look;
    look_t pending_look;

    // Whose history is up, which stretch of it, and which one is on the glass and which is being
    // drawn now.
    quantity_t quantity;
    screen_graph_t graph;
    screen_graph_t shown_graph;
    screen_graph_t pending_graph;

    firmware_update_progress_t update;
    bool update_changed;
    uint64_t update_error_since_ms;
    uint64_t input_from_ms;  // what was touched before is not for the screen on the glass

    uint32_t taps;
    uint32_t timeouts;
} screen_controller_t;

screen_controller_config_t screen_controller_config_default(void);

// The home screen, nothing pending.
void screen_controller_init(screen_controller_t *sc, const screen_controller_config_t *cfg);

// Reports a modal firmware update, resetting any in-flight gesture. Active
// updates ignore touch and screen timeouts. A failure unlocks touch and goes
// home by tap or after SCREEN_CONTROLLER_UPDATE_ERROR_TIMEOUT_MS.
void screen_controller_firmware_update(screen_controller_t *sc, update_policy_t *policy,
                                       const firmware_update_progress_t *progress, uint64_t now_ms);

// Whether the cell is empty, as it is now; nothing happens unless that has changed. The
// battery-empty screen, or home again, is asked of `policy` as another screen is -- once a
// firmware update that is up is over.
void screen_controller_cell_empty(screen_controller_t *sc, update_policy_t *policy, bool empty,
                                  uint64_t now_ms);

// After a deep sleep, which began with home or, on an empty cell, the battery-empty screen
// to show: that one, and no redraw asked for but what `policy` still remembers.
void screen_controller_resume(screen_controller_t *sc, bool cell_empty);

// One event from port_input.
screen_tap_t screen_controller_input(screen_controller_t *sc, update_policy_t *policy,
                                     const input_event_t *ev);

// At `now_ms`: the menu's and its pages' timeouts. Returns when it
// next needs calling without an event -- on a screen that says what changes without one the next
// look (SCREEN_CONTROLLER_LOOK_MS) if that comes before the timeout;
// SCREEN_CONTROLLER_NO_DEADLINE on the home and the battery-empty screen.
uint64_t screen_controller_tick(screen_controller_t *sc, update_policy_t *policy, uint64_t now_ms);

// Whether the screen to show has yet to be drawn and is the way home from one that nobody
// touched any more: there is nobody to touch this one either.
bool screen_controller_left_alone(const screen_controller_t *sc);

// Whether the screen to show is to be redrawn now, and how: `policy`'s
// decision for that screen. Asked about a card that is gone, or is another by now, the page of the
// card takes the question's place.
void screen_controller_evaluate(screen_controller_t *sc, update_policy_t *policy,
                                const screen_inputs_t *in, update_decision_t *out);

// Draws the screen to show into `fb`.
void screen_controller_render(screen_controller_t *sc, framebuffer_t *fb,
                              const screen_inputs_t *in);

// The redraw rendered last is on the glass at `now_ms`: flushed just now, or
// found there already. Fills `note` with what it carried.
void screen_controller_committed(screen_controller_t *sc, uint64_t now_ms,
                                 screen_redraw_note_t *note);

screen_id_t screen_controller_screen(const screen_controller_t *sc);

// Whether a firmware update is under way, by what was last reported of it.
bool screen_controller_updating(const screen_controller_t *sc);

// Whether the page of the network's setup is the one to show, and stands on the glass: from then
// on, and until it is not, the device is to be a network of its own.
bool screen_controller_setup_shown(const screen_controller_t *sc);

// The home screen is up, or on an empty cell its stand-in, and nobody has asked for
// another: nothing of the screens is lost if they start from it again.
bool screen_controller_at_rest(const screen_controller_t *sc);

// "home", "menu", "look", "sensors", "history", "languages", "card", "card_eject",
// "network", "network_setup", "diagnostics", "firmware", "firmware_update", "battery_empty"; never
// NULL.
const char *screen_controller_screen_name(screen_id_t screen);

// "tap", "timeout", "firmware", "supply", "card"; never NULL.
const char *screen_controller_cause_name(screen_cause_t by);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_APP_SCREEN_CONTROLLER_H
