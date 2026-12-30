// SPDX-License-Identifier: Apache-2.0

#include "sim_log.h"

#include <stdio.h>

#include "app/power_policy.h"
#include "app/screen_controller.h"
#include "app/update_policy.h"
#include "hal_status.h"
#include "reporting/publish_policy.h"

static void tapped(void *ctx, const input_event_t *up, screen_id_t next)
{
    (void)ctx;
    printf("[screen] tap at %u,%u: %s next\n", up->x, up->y, screen_controller_screen_name(next));
}

static void reported(void *ctx, const reporter_t *reporter, const reporter_note_t *note,
                     uint64_t now_ms)
{
    const sim_log_t *l = ctx;
    (void)reporter;
    if (l->meter != NULL) {
        energy_meter_reported(l->meter, note, now_ms);
    }
    if (note->report_ended && note->outcome != LINK_SENT) {
        printf("[publish] a report failed: %s now_ms=%llu\n", link_status_name(note->outcome),
               (unsigned long long)now_ms);
    }
    if (note->online_published || note->discovery_published > 0u) {
        printf("[publish] %s%u discovery configs session=%u now_ms=%llu\n",
               note->online_published ? "online, " : "", note->discovery_published, note->session,
               (unsigned long long)now_ms);
    }
    if (note->state_published) {
        printf("[publish] state reason=%s session=%u now_ms=%llu\n",
               publish_policy_reason_name(note->reason), note->session, (unsigned long long)now_ms);
    }
    if (note->refused != HAL_OK) {
        printf("[publish] refused status=%d now_ms=%llu\n", (int)note->refused,
               (unsigned long long)now_ms);
    }
}

static void mode_changed(void *ctx, power_mode_t mode, const measurement_f32_t *battery_mv,
                         uint64_t now_ms)
{
    (void)ctx;
    printf("[power] %s, %.0f mV now_ms=%llu\n", power_mode_name(mode), (double)battery_mv->value,
           (unsigned long long)now_ms);
}

static void look_chosen(void *ctx, look_item_t item, uint8_t option, hal_status_t stored)
{
    (void)ctx;
    printf("[look] %s: %s, stored: %s\n", look_item_name(item), look_option_name(item, option),
           hal_status_name(stored));
}

static void paced(void *ctx, const duty_cycle_note_t *note, uint64_t now_ms)
{
    const sim_log_t *l = ctx;
    if (l->meter != NULL) {
        energy_meter_paced(l->meter, note);
    }
    if (note->extra == POWER_EXTRA_LOOK) {
        printf("[pace] a look: %s now_ms=%llu\n",
               (note->status != HAL_OK) ? hal_status_name(note->status)
               : note->moved            ? "the room has changed, measuring"
                                        : "still",
               (unsigned long long)now_ms);
    } else {
        printf("[pace] CO2 on the move: measuring again now_ms=%llu\n", (unsigned long long)now_ms);
    }
}

static void history_status(void *ctx, hal_status_t status, const history_log_kept_t *end,
                           uint64_t now_ms)
{
    (void)ctx;
    printf("[history] %s, written on from sector %u slot %u now_ms=%llu\n", hal_status_name(status),
           end->sector, end->used, (unsigned long long)now_ms);
}

static void link_changed(void *ctx, link_status_t shown, uint32_t changes, uint64_t now_ms)
{
    (void)ctx;
    (void)changes;
    printf("[link] %s now_ms=%llu\n", link_status_name(shown), (unsigned long long)now_ms);
}

// `now_ms` is the virtual clock's, so a log can say how long a change took to
// reach the glass -- as the firmware's own decision line does.
static void redraw_begins(void *ctx, const update_decision_t *d, uint32_t partials, bool unreported,
                          uint64_t now_ms)
{
    sim_log_t *l = ctx;
    l->panel_before_ms = l->panel->simulated_ms_total;
    const char *note = "";
    if (d->full_forced_by_budget) {
        note = "  (partial budget spent: full refresh required)";
    } else if (d->partial_past_budget) {
        note = "  (past the budget: the full refresh waits for the panel's minimum interval)";
    }
    printf("[policy] %-8s reason=%-12s partials=%u now_ms=%llu%s%s\n",
           update_policy_action_name(d->action), update_policy_reason_name(d->reason), partials,
           (unsigned long long)now_ms, unreported ? " unreported" : "", note);
}

// The screen that changed, and under a tap how long it took: the time the
// event waited for the loop on the virtual clock, plus the flush on the panel
// model -- the window waits that out in real time, after this.
static void print_screen(const screen_redraw_note_t *n, uint64_t flush_ms)
{
    if (!n->screen_changed) {
        return;
    }
    if (n->by != SCREEN_BY_TAP) {
        printf("[screen] %s (%s)\n", screen_controller_screen_name(n->screen),
               screen_controller_cause_name(n->by));
        return;
    }
    printf("[screen] %s (tap) latency_ms=%llu: %llu waiting for the loop + %llu on the glass\n",
           screen_controller_screen_name(n->screen), (unsigned long long)(n->latency_ms + flush_ms),
           (unsigned long long)n->latency_ms, (unsigned long long)flush_ms);
}

static void redraw_ended(void *ctx, const app_redraw_t *r)
{
    const sim_log_t *l = ctx;
    if (l->meter != NULL) {
        energy_meter_redrawn(l->meter, r);
    }
    switch (r->result) {
        case APP_REDRAW_FAILED:
            printf("[policy] flush failed: the next refresh is full\n");
            return;
        case APP_REDRAW_ALREADY_SHOWN:
            printf("[policy] partial refresh skipped: the glass shows this frame already\n");
            break;
        case APP_REDRAW_SHOWN:
            break;
    }
    print_screen(&r->screen, l->panel->simulated_ms_total - l->panel_before_ms);
}

// Only a panel with no partial mode gets here (ADR 0019).
static void redraw_deferred(void *ctx, const update_decision_t *d, uint64_t now_ms)
{
    (void)ctx;
    (void)now_ms;
    printf("[policy] deferred: a full refresh is due (%s) but the panel's minimum "
           "full-refresh interval has not elapsed; waiting until t=%llu ms\n",
           update_policy_reason_name(d->reason), (unsigned long long)d->next_deadline_ms);
}

app_observer_t sim_log_observer(sim_log_t *l)
{
    const app_observer_t o = {
        .ctx = l,
        .tapped = tapped,
        .reported = reported,
        .mode_changed = mode_changed,
        .look_chosen = look_chosen,
        .paced = paced,
        .history_status = history_status,
        .link_changed = link_changed,
        .redraw_begins = redraw_begins,
        .redraw_ended = redraw_ended,
        .redraw_deferred = redraw_deferred,
    };
    return o;
}
