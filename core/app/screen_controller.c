// SPDX-License-Identifier: Apache-2.0

#include "app/screen_controller.h"

#include <string.h>

#include "app/diagnostics_facts.h"
#include "text/text_append.h"
#include "ui/home_layout.h"
#include "ui/language.h"
#include "ui/menu_parts.h"
#include "ui/network_view.h"
#include "ui/screen_battery_empty.h"
#include "ui/screen_card.h"
#include "ui/screen_diagnostics.h"
#include "ui/screen_firmware.h"
#include "ui/screen_history.h"
#include "ui/screen_home.h"
#include "ui/screen_languages.h"
#include "ui/screen_look.h"
#include "ui/screen_menu.h"
#include "ui/screen_network.h"
#include "ui/screen_sensors.h"
#include "ui/view_model.h"

#define MS_PER_S 1000u

screen_controller_config_t screen_controller_config_default(void)
{
    screen_controller_config_t cfg;
    cfg.tap = tap_config_default();
    cfg.diagnostics_timeout_ms = SCREEN_CONTROLLER_DEFAULT_DIAGNOSTICS_TIMEOUT_MS;
    cfg.menu_timeout_ms = SCREEN_CONTROLLER_DEFAULT_MENU_TIMEOUT_MS;
    cfg.history_timeout_ms = SCREEN_CONTROLLER_DEFAULT_HISTORY_TIMEOUT_MS;
    cfg.setup_timeout_ms = SCREEN_CONTROLLER_DEFAULT_SETUP_TIMEOUT_MS;
    return cfg;
}

void screen_controller_init(screen_controller_t *sc, const screen_controller_config_t *cfg)
{
    memset(sc, 0, sizeof(*sc));
    sc->cfg = *cfg;
    tap_init(&sc->tap, &cfg->tap);
    sc->screen = SCREEN_HOME;
}

// Whether `screen` is the menu or one that it leads to: those give way to each other with a
// partial refresh.
static bool of_the_menu(screen_id_t screen)
{
    return screen != SCREEN_HOME && screen != SCREEN_FIRMWARE_UPDATE &&
           screen != SCREEN_BATTERY_EMPTY;
}

// Something else is to be on the glass, and until it is a touch is for neither.
static void begin_change(screen_controller_t *sc, screen_cause_t by, uint64_t asked_ms)
{
    sc->change_pending = true;
    sc->change_by = by;
    sc->change_asked_ms = asked_ms;
}

static void switch_to(screen_controller_t *sc, update_policy_t *policy, screen_id_t screen,
                      screen_cause_t by, uint64_t asked_ms)
{
    if (!of_the_menu(sc->screen) || !of_the_menu(screen)) {
        update_policy_request(policy);
        sc->menu_page = 0u;
    }
    sc->screen = screen;
    begin_change(sc, by, asked_ms);
}

// Whatever is touched before `from_ms` counts for nothing, a finger that is down included.
static void forget_touches_before(screen_controller_t *sc, uint64_t from_ms)
{
    tap_init(&sc->tap, &sc->cfg.tap);
    sc->input_from_ms = from_ms;
}

// The one that is up when nothing else is.
static screen_id_t rest_screen(const screen_controller_t *sc)
{
    return sc->cell_empty ? SCREEN_BATTERY_EMPTY : SCREEN_HOME;
}

void screen_controller_cell_empty(screen_controller_t *sc, update_policy_t *policy, bool empty,
                                  uint64_t now_ms)
{
    if (empty == sc->cell_empty) {
        return;
    }
    sc->cell_empty = empty;
    if (sc->screen != SCREEN_FIRMWARE_UPDATE) {
        switch_to(sc, policy, rest_screen(sc), SCREEN_BY_SUPPLY, now_ms);
    }
}

void screen_controller_resume(screen_controller_t *sc, bool cell_empty)
{
    sc->cell_empty = cell_empty;
    sc->screen = rest_screen(sc);
}

void screen_controller_firmware_update(screen_controller_t *sc, update_policy_t *policy,
                                       const firmware_update_progress_t *progress, uint64_t now_ms)
{
    forget_touches_before(sc, now_ms + 1u);
    if (sc->screen != SCREEN_FIRMWARE_UPDATE) {
        switch_to(sc, policy, SCREEN_FIRMWARE_UPDATE, SCREEN_BY_FIRMWARE, now_ms);
    }
    sc->update_changed = sc->update_changed || sc->update.stage != progress->stage ||
                         sc->update.done_bytes != progress->done_bytes ||
                         sc->update.total_bytes != progress->total_bytes;
    sc->update = *progress;
    sc->update_error_since_ms = now_ms;
}

// Whether the screen on the glass answers a touch that was made at `at_ms`.
static bool answers_touch(const screen_controller_t *sc, uint64_t at_ms)
{
    return !sc->change_pending && at_ms >= sc->input_from_ms &&
           sc->screen != SCREEN_BATTERY_EMPTY && !screen_controller_updating(sc);
}

// What a tap asks for of the screen that is up, as it is on the glass.
static menu_answer_t answer_to(const screen_controller_t *sc, const tap_event_t *tap)
{
    const look_t *glass = &sc->shown_look;
    switch (sc->screen) {
        case SCREEN_HOME:
            return screen_home_answer(glass, sc->shown_touch, tap->x, tap->y);
        case SCREEN_MENU:
            return screen_menu_answer(glass, &sc->shown_menu, tap->x, tap->y);
        case SCREEN_LOOK:
            return screen_look_answer(glass, tap->x, tap->y);
        case SCREEN_SENSORS:
            return screen_sensors_answer(glass, tap->x, tap->y);
        case SCREEN_HISTORY:
            return screen_history_answer(glass, sc->quantity, &sc->shown_graph.stretch, tap->x,
                                         tap->y);
        case SCREEN_LANGUAGES:
            return screen_languages_answer(glass, tap->x, tap->y);
        case SCREEN_CARD:
            return screen_card_answer(glass, sc->shown_card.button, tap->x, tap->y);
        case SCREEN_CARD_EJECT:
            return screen_card_eject_answer(glass, tap->x, tap->y);
        case SCREEN_NETWORK:
            return screen_network_answer(glass, tap->x, tap->y);
        case SCREEN_NETWORK_SETUP:
            return screen_network_setup_answer(glass, sc->shown_network.setup, tap->x, tap->y);
        case SCREEN_DIAGNOSTICS:
            return screen_diagnostics_answer(language_of(glass), tap->x, tap->y);
        case SCREEN_FIRMWARE:
            return screen_firmware_answer(glass, sc->shown_firmware.version[0] != '\0', tap->x,
                                          tap->y);
        case SCREEN_FIRMWARE_UPDATE:  // its error, and anywhere on it
            return (menu_answer_t){.action = MENU_HOME};
        case SCREEN_BATTERY_EMPTY:
        default:
            return (menu_answer_t){.action = MENU_NOTHING};
    }
}

// The screen that `action` asks for: the one that is up for none.
static screen_id_t next_screen(const screen_controller_t *sc, menu_action_t action)
{
    switch (action) {
        case MENU_OPEN:
            return SCREEN_MENU;
        case MENU_HOME:
            return rest_screen(sc);
        case MENU_LOOK:
            return SCREEN_LOOK;
        case MENU_SENSORS:
            return SCREEN_SENSORS;
        case MENU_HISTORY:
            return SCREEN_HISTORY;
        case MENU_LANGUAGES:
            return SCREEN_LANGUAGES;
        case MENU_DIAGNOSTICS:
            return SCREEN_DIAGNOSTICS;
        case MENU_CARD:
        case MENU_CARD_ASK:  // which says how far it is
            return SCREEN_CARD;
        case MENU_CARD_EJECT:
            return SCREEN_CARD_EJECT;
        case MENU_NETWORK:
            return SCREEN_NETWORK;
        case MENU_NETWORK_SETUP:
            return SCREEN_NETWORK_SETUP;
        case MENU_FIRMWARE:
            return SCREEN_FIRMWARE;
        case MENU_PAGE_BEFORE:
        case MENU_PAGE_AFTER:
        case MENU_FIRMWARE_INSTALL:  // whose first progress brings its screen
        case MENU_CHOICE:
        case MENU_PERIOD:
        case MENU_EARLIER:
        case MENU_LATER:
        case MENU_NOTHING:
        default:
            return sc->screen;
    }
}

// The history that comes next is of `quantity`, whatever it was the last time.
static void go_to_quantity(screen_controller_t *sc, quantity_t quantity)
{
    sc->quantity = quantity;
    sc->graph.period = graph_period_first(quantity);
    sc->graph.to_s = GRAPH_TO_NOW;
}

// Whether `action` turns the menu over, asked at `asked_ms`.
static bool go_to_page(screen_controller_t *sc, menu_action_t action, uint64_t asked_ms)
{
    if (action != MENU_PAGE_BEFORE && action != MENU_PAGE_AFTER) {
        return false;
    }
    const uint8_t shown = sc->shown_menu.page;
    sc->menu_page = (uint8_t)((action == MENU_PAGE_AFTER) ? shown + 1u : shown - 1u);
    begin_change(sc, SCREEN_BY_TAP, asked_ms);
    return true;
}

// Whether `answer` asks for another graph on the same screen, which screen_controller_evaluate()
// then sees. One of another period ends now, wherever the one before it did.
static bool go_to_graph(screen_controller_t *sc, const menu_answer_t *answer)
{
    const graph_stretch_t *glass = &sc->shown_graph.stretch;
    switch (answer->action) {
        case MENU_PERIOD:
            if (answer->period == sc->graph.period) {
                return false;
            }
            sc->graph.period = answer->period;
            sc->graph.to_s = GRAPH_TO_NOW;
            return true;
        case MENU_EARLIER:
            sc->graph.to_s = graph_stretch_earlier(glass);
            return true;
        case MENU_LATER:
            sc->graph.to_s = graph_stretch_later(glass);
            return true;
        default:
            return false;
    }
}

screen_tap_t screen_controller_input(screen_controller_t *sc, update_policy_t *policy,
                                     const input_event_t *ev)
{
    const screen_tap_t nothing = {.kind = SCREEN_TAP_NOTHING};
    if (!answers_touch(sc, ev->ts_ms)) {
        return nothing;
    }
    sc->last_touch_ms = ev->ts_ms;
    tap_event_t tap;
    if (!tap_feed(&sc->tap, ev, &tap)) {
        return nothing;
    }
    sc->taps++;
    const menu_answer_t answer = answer_to(sc, &tap);
    if (answer.action == MENU_CHOICE) {
        return (screen_tap_t){.kind = SCREEN_TAP_CHOOSES, .choices = answer.choices};
    }
    if (answer.action == MENU_FIRMWARE_INSTALL) {
        return (screen_tap_t){.kind = SCREEN_TAP_INSTALLS, .version = sc->shown_firmware.version};
    }
    // What brings another screen is timed from the finger's lift, which is when the tap became one.
    if (go_to_graph(sc, &answer) || go_to_page(sc, answer.action, tap.up_ms)) {
        return (screen_tap_t){.kind = SCREEN_TAP_CHANGES};
    }
    const screen_id_t next = next_screen(sc, answer.action);
    const bool changes = next != sc->screen;
    if (changes) {
        if (next == SCREEN_HISTORY) {
            go_to_quantity(sc, answer.quantity);
        }
        switch_to(sc, policy, next, SCREEN_BY_TAP, tap.up_ms);
    }
    if (answer.action == MENU_CARD_ASK) {
        return (screen_tap_t){.kind = SCREEN_TAP_ASKS_CARD, .work = answer.work};
    }
    return changes ? (screen_tap_t){.kind = SCREEN_TAP_CHANGES} : nothing;
}

// When the screen that is up gives way to the one at rest: `after_ms` from the last touch, or
// from the tap that brought it if it is later -- the same one, unless the clocks disagree.
static uint64_t untouched_for(const screen_controller_t *sc, uint32_t after_ms)
{
    uint64_t since = sc->last_touch_ms;
    if (sc->change_by == SCREEN_BY_TAP && sc->change_asked_ms > since) {
        since = sc->change_asked_ms;
    }
    return since + after_ms;
}

static uint64_t home_at(const screen_controller_t *sc)
{
    switch (sc->screen) {
        case SCREEN_MENU:
        case SCREEN_LOOK:
        case SCREEN_SENSORS:
        case SCREEN_LANGUAGES:
        case SCREEN_CARD:
        case SCREEN_CARD_EJECT:
        case SCREEN_NETWORK:
        case SCREEN_FIRMWARE:
            return untouched_for(sc, sc->cfg.menu_timeout_ms);
        case SCREEN_NETWORK_SETUP:
            return untouched_for(sc, sc->cfg.setup_timeout_ms);
        case SCREEN_HISTORY:
            return untouched_for(sc, sc->cfg.history_timeout_ms);
        case SCREEN_DIAGNOSTICS:
            return untouched_for(sc, sc->cfg.diagnostics_timeout_ms);
        case SCREEN_FIRMWARE_UPDATE:
            return screen_controller_updating(sc)
                       ? SCREEN_CONTROLLER_NO_DEADLINE
                       : sc->update_error_since_ms + SCREEN_CONTROLLER_UPDATE_ERROR_TIMEOUT_MS;
        case SCREEN_HOME:
        case SCREEN_BATTERY_EMPTY:
        default:
            return SCREEN_CONTROLLER_NO_DEADLINE;
    }
}

// Whether the screen that is up says what changes without an event.
static bool looks_by_itself(screen_id_t screen)
{
    return screen == SCREEN_DIAGNOSTICS || screen == SCREEN_MENU || screen == SCREEN_CARD ||
           screen == SCREEN_CARD_EJECT || screen == SCREEN_NETWORK ||
           screen == SCREEN_NETWORK_SETUP || screen == SCREEN_FIRMWARE;
}

uint64_t screen_controller_tick(screen_controller_t *sc, update_policy_t *policy, uint64_t now_ms)
{
    const uint64_t until_ms = home_at(sc);
    if (until_ms == SCREEN_CONTROLLER_NO_DEADLINE) {
        return until_ms;
    }
    if (now_ms >= until_ms) {
        sc->timeouts++;
        switch_to(sc, policy, rest_screen(sc), SCREEN_BY_TIMEOUT, now_ms);
        return SCREEN_CONTROLLER_NO_DEADLINE;
    }
    const uint64_t look_ms = now_ms + SCREEN_CONTROLLER_LOOK_MS;
    return (looks_by_itself(sc->screen) && look_ms < until_ms) ? look_ms : until_ms;
}

bool screen_controller_left_alone(const screen_controller_t *sc)
{
    return sc->change_pending && sc->change_by == SCREEN_BY_TIMEOUT;
}

static void find_the_facts(diag_facts_t *f, const screen_inputs_t *in)
{
    memset(f, 0, sizeof(*f));
    f->reading = in->reading;
    diagnostics_facts_sources(f, in->sensors);
    f->recorder =
        in->recorder.present ? diagnostics_facts_recorder(in->recorder.state) : DIAG_RECORDER_NONE;
    f->card = in->card;
    f->clock_source = in->clock_source;
    diagnostics_facts_network(f, in->network);
    f->now_ms = in->now_ms;
    f->zone = in->zone;
    f->touch = in->touch;
    f->rtc = in->rtc;
}

// What the diagnostics screen would show now, into sc->pending_diag. The facts
// are off the stack again before anything is drawn, and before the menu's other views.
static void build_diagnostics(screen_controller_t *sc, const screen_inputs_t *in)
{
    diag_facts_t f;
    find_the_facts(&f, in);
    diag_view_build(&sc->pending_diag, &f);
}

static diag_health_t health_now(const screen_inputs_t *in)
{
    diag_facts_t f;
    find_the_facts(&f, in);
    return diag_health(&f);
}

// What there is to say of the card now, into sc->pending_card.
static void build_card(screen_controller_t *sc, const screen_inputs_t *in)
{
    const card_view_time_t time = {
        .now_ms = in->now_ms, .wall_ms = in->reading->wall_time_ms, .zone = in->zone};
    card_view_build(&sc->pending_card, in->reading->card, &in->card, &time, language_of(in->look));
}

// How it goes with the network now, into sc->pending_network.
static void look_at_the_network(screen_controller_t *sc, const screen_inputs_t *in)
{
    const network_setup_state_t setup = in->given.setup.state;
    sc->pending_network = (screen_network_state_t){
        .wifi = in->given.wifi,
        .rssi_dbm = in->given.rssi_dbm,
        .link = (in->network != NULL) ? in->network->link : LINK_OFF,
        // Its page is up before it is asked for, and says the same then.
        .setup = (setup == NETWORK_SETUP_CLOSED) ? NETWORK_SETUP_OPENING : setup,
    };
}

// Whether the screen that is up would say something else of it.
static bool network_changed(screen_controller_t *sc, const screen_inputs_t *in)
{
    look_at_the_network(sc, in);
    const screen_network_state_t *now = &sc->pending_network;
    const screen_network_state_t *shown = &sc->shown_network;
    return (sc->screen == SCREEN_NETWORK_SETUP)
               ? now->setup != shown->setup
               : now->wifi != shown->wifi || now->rssi_dbm != shown->rssi_dbm ||
                     now->link != shown->link;
}

// What there is to say of a newer firmware now, into sc->pending_firmware.
static void look_at_the_firmware(screen_controller_t *sc, const screen_inputs_t *in)
{
    screen_firmware_state_t *now = &sc->pending_firmware;
    const firmware_offer_t *offer = in->firmware.offer;
    memset(now, 0, sizeof(*now));
    now->news = in->firmware.news;
    (void)text_append_str(now->version, sizeof(now->version), 0u,
                          (offer != NULL) ? offer->version : "");
}

static bool firmware_changed(screen_controller_t *sc, const screen_inputs_t *in)
{
    look_at_the_firmware(sc, in);
    const screen_firmware_state_t *now = &sc->pending_firmware;
    const screen_firmware_state_t *shown = &sc->shown_firmware;
    return now->news != shown->news || strcmp(now->version, shown->version) != 0;
}

static network_view_t network_now(const screen_controller_t *sc, const screen_inputs_t *in)
{
    network_view_t v;
    network_view_build(&v, &in->given, sc->pending_network.link, language_of(in->look));
    return v;
}

static firmware_view_t firmware_now(const screen_inputs_t *in)
{
    firmware_view_t v;
    firmware_view_build(&v, &in->firmware, language_of(in->look));
    return v;
}

// What the menu would say now, into sc->pending_menu.
static void build_menu(screen_controller_t *sc, const screen_inputs_t *in)
{
    build_card(sc, in);
    look_at_the_network(sc, in);
    const diag_health_t health = health_now(in);
    const network_view_t network = network_now(sc, in);
    const firmware_view_t firmware = firmware_now(in);
    const screen_menu_facts_t facts = {
        .card = &sc->pending_card, .network = &network, .firmware = &firmware, .health = health};
    screen_menu_build(&sc->pending_menu, sc->menu_page, in->look, &facts);
}

// Whether the graph that is asked for is another than the one on the glass. One that is past gets
// nothing new.
static bool graph_changed(const screen_controller_t *sc, const screen_inputs_t *in)
{
    const screen_graph_t *asked = &sc->graph;
    const screen_graph_t *shown = &sc->shown_graph;
    const uint32_t records = (in->history != NULL) ? in->history->records : 0u;
    return asked->period != shown->period || asked->to_s != shown->to_s ||
           (asked->to_s == GRAPH_TO_NOW && records != shown->records);
}

// Whether the screen that is up, which is one of the menu's, would say something else than it does
// in the same look.
static bool says_something_else(screen_controller_t *sc, const update_policy_t *policy,
                                const screen_inputs_t *in)
{
    switch (sc->screen) {
        case SCREEN_MENU:
            build_menu(sc, in);
            return !screen_menu_equal(&sc->pending_menu, &sc->shown_menu);
        case SCREEN_SENSORS:
            return update_policy_readings_moved(policy, in->reading, home_layout_of(in->look));
        case SCREEN_HISTORY:
            return graph_changed(sc, in);
        case SCREEN_CARD:
            build_card(sc, in);
            return !card_view_equal(&sc->pending_card, &sc->shown_card);
        case SCREEN_NETWORK:
        case SCREEN_NETWORK_SETUP:
            return network_changed(sc, in);
        case SCREEN_DIAGNOSTICS:
            build_diagnostics(sc, in);
            return !diag_view_equal(&sc->pending_diag, &sc->shown_diag);
        case SCREEN_FIRMWARE:
            return firmware_changed(sc, in);
        case SCREEN_LOOK:
        case SCREEN_LANGUAGES:
        case SCREEN_CARD_EJECT:
        case SCREEN_HOME:
        case SCREEN_FIRMWARE_UPDATE:
        case SCREEN_BATTERY_EMPTY:
        default:
            return false;
    }
}

// What there is to draw of the screen that is up, which is none of home and the update. Of the
// battery-empty screen nothing but what was asked for.
static update_content_t content_to_draw(screen_controller_t *sc, const update_policy_t *policy,
                                        const screen_inputs_t *in)
{
    if (sc->change_pending) {
        return UPDATE_CONTENT_PAGE;
    }
    if (!of_the_menu(sc->screen)) {
        return UPDATE_CONTENT_SAME;
    }
    const bool other_look = memcmp(in->look, &sc->shown_look, sizeof(sc->shown_look)) != 0;
    return (other_look || says_something_else(sc, policy, in)) ? UPDATE_CONTENT_CHANGED
                                                               : UPDATE_CONTENT_SAME;
}

// Whether the card that the question is about can still be given up.
static bool question_stands(const screen_controller_t *sc, const card_facts_t *card)
{
    return card->medium == CARD_MEDIUM_THERE && card->work == CARD_WORK_NONE &&
           card->mounts == sc->card_mounts;
}

void screen_controller_evaluate(screen_controller_t *sc, update_policy_t *policy,
                                const screen_inputs_t *in, update_decision_t *out)
{
    if (sc->screen == SCREEN_CARD_EJECT && !question_stands(sc, &in->card)) {
        switch_to(sc, policy, SCREEN_CARD, SCREEN_BY_CARD, in->now_ms);
    }
    if (sc->screen == SCREEN_FIRMWARE_UPDATE) {
        update_policy_evaluate_progress(policy, sc->update_changed, out);
        return;
    }
    if (sc->screen == SCREEN_HOME) {
        update_policy_evaluate(policy, in->reading, home_layout_of(in->look), out);
        return;
    }
    // A person's taps pace the others, and the readings and a history's records, a few a minute;
    // none is up for long, and the way home is a full refresh. So their redraws, one in the place
    // of another among them, stay partial without a count limit and go out at once
    // (docs/adr/0034-a-change-of-screen-is-a-full-refresh.md, "Amendment").
    update_policy_evaluate_partial_content(policy, content_to_draw(sc, policy, in), out);
}

static void render_history(screen_controller_t *sc, framebuffer_t *fb, const screen_inputs_t *in)
{
    sc->pending_graph = sc->graph;
    graph_stretch_t *s = &sc->pending_graph.stretch;
    const uint32_t now_s = (uint32_t)(in->reading->wall_time_ms / MS_PER_S);
    const bool past = sc->graph.to_s != GRAPH_TO_NOW && sc->graph.to_s < now_s;
    *s = (graph_stretch_t){
        .period = sc->graph.period, .to_s = past ? sc->graph.to_s : now_s, .now_s = now_s};
    const history_series_t *series = NULL;
    if (in->history != NULL) {
        sc->pending_graph.records = in->history->records;
        s->oldest_s = history_oldest_s(in->history);
        series = history_read(in->history, sc->quantity, (history_until_t){s->to_s, now_s},
                              graph_period_s(s->period), SCREEN_HISTORY_COLUMNS);
    }
    screen_history_render(fb, in->look, sc->quantity, s, series, in->zone);
}

static void render_sensors(framebuffer_t *fb, const screen_inputs_t *in)
{
    view_model_t vm;
    view_model_build(&vm, in->reading, in->now_ms, in->zone, in->look);
    screen_sensors_render(fb, in->look, &vm);
}

static void render_firmware(framebuffer_t *fb, const screen_inputs_t *in)
{
    const firmware_view_t firmware = firmware_now(in);
    screen_firmware_render(fb, in->look, &firmware);
}

static void render_network(const screen_controller_t *sc, framebuffer_t *fb,
                           const screen_inputs_t *in)
{
    const network_view_t network = network_now(sc, in);
    screen_network_render(fb, in->look, &network);
}

// The menu, or the page of it that is up.
static void render_menu(screen_controller_t *sc, framebuffer_t *fb, const screen_inputs_t *in)
{
    look_at_the_network(sc, in);
    look_at_the_firmware(sc, in);
    switch (sc->screen) {
        case SCREEN_MENU:
            build_menu(sc, in);
            screen_menu_render(fb, in->look, &sc->pending_menu);
            return;
        case SCREEN_LOOK:
            screen_look_render(fb, in->look);
            return;
        case SCREEN_SENSORS:
            render_sensors(fb, in);
            return;
        case SCREEN_HISTORY:
            render_history(sc, fb, in);
            return;
        case SCREEN_LANGUAGES:
            screen_languages_render(fb, in->look);
            return;
        case SCREEN_CARD:
            build_card(sc, in);
            sc->card_mounts = in->card.mounts;
            screen_card_render(fb, in->look, &sc->pending_card);
            return;
        case SCREEN_CARD_EJECT:
            screen_card_eject_render(fb, in->look);
            return;
        case SCREEN_NETWORK:
            render_network(sc, fb, in);
            return;
        case SCREEN_NETWORK_SETUP:
            screen_network_setup_render(fb, in->look, &in->given.setup);
            return;
        case SCREEN_DIAGNOSTICS:
            build_diagnostics(sc, in);
            screen_diagnostics_render(fb, &sc->pending_diag, language_of(in->look));
            return;
        case SCREEN_FIRMWARE:
            render_firmware(fb, in);
            return;
        case SCREEN_HOME:
        case SCREEN_FIRMWARE_UPDATE:
        case SCREEN_BATTERY_EMPTY:
        default:
            return;
    }
}

void screen_controller_render(screen_controller_t *sc, framebuffer_t *fb, const screen_inputs_t *in)
{
    sc->pending_look = *in->look;
    sc->pending_touch = in->reading->touch;
    if (sc->screen == SCREEN_FIRMWARE_UPDATE) {
        screen_firmware_update_render(fb, &sc->update, language_of(in->look));
        return;
    }
    if (sc->screen == SCREEN_HOME) {
        view_model_t vm;
        view_model_build(&vm, in->reading, in->now_ms, in->zone, in->look);
        screen_home_render(fb, &vm, in->look);
        return;
    }
    if (sc->screen == SCREEN_BATTERY_EMPTY) {
        screen_battery_empty_render(fb, in->reading->wall_time_ms, in->zone, language_of(in->look));
        return;
    }
    render_menu(sc, fb, in);
}

void screen_controller_committed(screen_controller_t *sc, uint64_t now_ms,
                                 screen_redraw_note_t *note)
{
    memset(note, 0, sizeof(*note));
    note->screen = sc->screen;
    sc->update_changed = false;
    sc->shown_look = sc->pending_look;
    sc->shown_touch = sc->pending_touch;
    sc->shown_menu = sc->pending_menu;
    sc->shown_diag = sc->pending_diag;
    sc->shown_graph = sc->pending_graph;
    sc->shown_card = sc->pending_card;
    sc->shown_network = sc->pending_network;
    sc->shown_firmware = sc->pending_firmware;
    if (!sc->change_pending) {
        return;
    }
    sc->change_pending = false;
    forget_touches_before(sc, now_ms);
    note->screen_changed = true;
    note->by = sc->change_by;
    note->latency_ms = (now_ms >= sc->change_asked_ms) ? now_ms - sc->change_asked_ms : 0u;
}

screen_id_t screen_controller_screen(const screen_controller_t *sc)
{
    return sc->screen;
}

bool screen_controller_updating(const screen_controller_t *sc)
{
    return sc->screen == SCREEN_FIRMWARE_UPDATE && firmware_update_active(&sc->update);
}

bool screen_controller_setup_shown(const screen_controller_t *sc)
{
    return sc->screen == SCREEN_NETWORK_SETUP && !sc->change_pending;
}

bool screen_controller_at_rest(const screen_controller_t *sc)
{
    return sc->screen == rest_screen(sc) && !sc->change_pending;
}

const char *screen_controller_screen_name(screen_id_t screen)
{
    switch (screen) {
        case SCREEN_HOME:
            return "home";
        case SCREEN_MENU:
            return "menu";
        case SCREEN_LOOK:
            return "look";
        case SCREEN_SENSORS:
            return "sensors";
        case SCREEN_HISTORY:
            return "history";
        case SCREEN_LANGUAGES:
            return "languages";
        case SCREEN_CARD:
            return "card";
        case SCREEN_CARD_EJECT:
            return "card_eject";
        case SCREEN_NETWORK:
            return "network";
        case SCREEN_NETWORK_SETUP:
            return "network_setup";
        case SCREEN_DIAGNOSTICS:
            return "diagnostics";
        case SCREEN_FIRMWARE:
            return "firmware";
        case SCREEN_FIRMWARE_UPDATE:
            return "firmware_update";
        case SCREEN_BATTERY_EMPTY:
            return "battery_empty";
    }
    return "?";
}

const char *screen_controller_cause_name(screen_cause_t by)
{
    switch (by) {
        case SCREEN_BY_TAP:
            return "tap";
        case SCREEN_BY_TIMEOUT:
            return "timeout";
        case SCREEN_BY_FIRMWARE:
            return "firmware";
        case SCREEN_BY_SUPPLY:
            return "supply";
        case SCREEN_BY_CARD:
            return "card";
    }
    return "?";
}
