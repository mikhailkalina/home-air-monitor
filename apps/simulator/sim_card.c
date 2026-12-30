// SPDX-License-Identifier: Apache-2.0

#include "sim_card.h"

#include <stdio.h>

#include "recording/card_status.h"

#define BYTES_PER_MB (1024ull * 1024ull)

// CHOICE: a card of 16 GB, a third of it used, as docs/status-bar/README.md's pictures have it.
#define SIM_CARD_CAPACITY_MB 14772u
#define SIM_CARD_TOTAL_MB 14740u
#define SIM_CARD_FREE_MB 9830u
#define SIM_CARD_LOW_FREE_MB 100u

// CHOICE: long enough for the page to say what is under way.
#define SIM_CARD_WORK_MS 1000u

// As the board's card's task counts it (apps/firmware_esp32/main/card_writer.h).
#define SIM_CARD_COUNT_INTERVAL_MS 60000u

// Room for what --card-script can say is wrong.
#define SIM_CARD_SCRIPT_ERROR_MAX 256u

enum { SLOT_IN = 0, SLOT_LOW, SLOT_FULL, SLOT_UNREADABLE, SLOT_OUT, SLOT_LENT };
static const char *const k_words[] = {
    [SLOT_IN] = "in",     [SLOT_LOW] = "low",
    [SLOT_FULL] = "full", [SLOT_UNREADABLE] = "unreadable",
    [SLOT_OUT] = "out",   [SLOT_LENT] = "lent",
};

// --- what is there ------------------------------------------------------------------------

static uint64_t free_mb_of(size_t slot)
{
    switch (slot) {
        case SLOT_LOW:
            return SIM_CARD_LOW_FREE_MB;
        case SLOT_FULL:
            return 0u;
        default:
            return SIM_CARD_FREE_MB;
    }
}

static void count_room(sim_card_t *c, const recorder_t *r, uint64_t now_ms)
{
    const uint64_t room = free_mb_of(c->slot) * BYTES_PER_MB;
    const uint64_t written = c->bytes + recorder_bytes_written(r);
    c->facts.space = CARD_SPACE_KNOWN;
    c->facts.total_bytes = SIM_CARD_TOTAL_MB * BYTES_PER_MB;
    c->facts.free_bytes = (written < room) ? room - written : 0u;
    c->facts.checked = true;
    c->facts.checked_ms = now_ms;
    c->next_count_ms = now_ms + SIM_CARD_COUNT_INTERVAL_MS;
}

// Nothing of a card's own is said once it is not there.
static void without_card(sim_card_t *c, card_medium_t medium)
{
    adp_files_dir_set_present(&c->dir, false);
    c->facts = (card_facts_t){
        .medium = medium,
        .work = c->facts.work,
        .mounts = c->facts.mounts,
        .checked = c->facts.checked,
        .checked_ms = c->facts.checked_ms,
    };
}

static void with_card(sim_card_t *c, recorder_t *r, uint64_t now_ms)
{
    adp_files_dir_set_present(&c->dir, true);
    adp_files_dir_set_limit(&c->dir, (c->slot == SLOT_FULL) ? 1u : 0u);
    recorder_new_medium(r);
    c->facts = (card_facts_t){
        .medium = CARD_MEDIUM_THERE,
        .work = c->facts.work,
        .mounts = c->facts.mounts + 1u,
        .type = "SDHC",
        .capacity_mb = SIM_CARD_CAPACITY_MB,
    };
    count_room(c, r, now_ms);
}

// Looked for: what is in the slot.
static void look(sim_card_t *c, recorder_t *r, uint64_t now_ms)
{
    if (c->slot == SLOT_OUT) {
        without_card(c, CARD_MEDIUM_NONE);
    } else if (c->slot == SLOT_UNREADABLE) {
        without_card(c, CARD_MEDIUM_UNREADABLE);
    } else {
        with_card(c, r, now_ms);
    }
    c->facts.checked = true;
    c->facts.checked_ms = now_ms;
}

// --- the script ------------------------------------------------------------------------

static void change(sim_card_t *c, recorder_t *r, size_t slot, uint64_t now_ms)
{
    const bool in_use = c->facts.medium == CARD_MEDIUM_THERE;
    c->slot = slot;
    if (slot == SLOT_LENT) {  // the board closes its files first
        (void)recorder_close(r, now_ms);
        without_card(c, CARD_MEDIUM_LENT);
        return;
    }
    if (in_use) {  // another card has been put in, or none: whatever was open went with this one
        without_card(c, CARD_MEDIUM_LOST);
        (void)recorder_close(r, now_ms);
    }
    if (c->facts.medium != CARD_MEDIUM_EJECTED && !(in_use && slot == SLOT_OUT)) {
        look(c, r, now_ms);
    }
}

static bool read_script(sim_card_t *c, const char *text)
{
    char err[SIM_CARD_SCRIPT_ERROR_MAX];
    const host_script_words_t words = {k_words, sizeof(k_words) / sizeof(k_words[0])};
    if (host_script_parse(text, &words, c->events, SIM_CARD_MAX_EVENTS, &c->event_count, err,
                          sizeof(err)) != HAL_OK) {
        fprintf(stderr, "--card-script: %s\n", err);
        return false;
    }
    return true;
}

// --- what somebody asks -----------------------------------------------------------------

void sim_card_ask(sim_card_t *c, card_work_t work, uint64_t now_ms)
{
    if (c->facts.work == CARD_WORK_NONE) {
        c->facts.work = work;
        c->work_done_ms = now_ms + SIM_CARD_WORK_MS;
    }
}

static void do_work(sim_card_t *c, recorder_t *r, uint64_t now_ms)
{
    const card_work_t work = c->facts.work;
    c->facts.work = CARD_WORK_NONE;
    if (work == CARD_WORK_EJECT && c->facts.medium == CARD_MEDIUM_THERE) {
        (void)recorder_close(r, now_ms);
        without_card(c, CARD_MEDIUM_EJECTED);
    } else if (work == CARD_WORK_MOUNT && c->facts.medium != CARD_MEDIUM_LENT) {
        look(c, r, now_ms);
    }
}

// --- the composition's calls ------------------------------------------------------------

bool sim_card_start(sim_card_t *c, const sim_args_t *args)
{
    c->root = args->record_dir;
    c->fitted = c->root != NULL;
    if (!c->fitted) {
        c->slot = SLOT_OUT;
        look(c, NULL, 0u);
        return true;
    }
    if (adp_files_dir_init(&c->dir, c->root) != HAL_OK) {
        fprintf(stderr, "--record: cannot use %s as the card (is its parent there?)\n", c->root);
        return false;
    }
    if (args->card_script != NULL && !read_script(c, args->card_script)) {
        return false;
    }
    printf("[sim] recording into %s/data/\n", c->root);
    return true;
}

void sim_card_set_up(sim_card_t *c, recorder_t *r, const sim_sensors_rig_t *rig,
                     const port_log_t *log, const time_zone_t *zone)
{
    if (!c->fitted) {
        return;
    }
    const recorder_config_t cfg = recorder_config_default();
    recorder_init(r, adp_files_dir_port(&c->dir), log, zone, &cfg);
    sim_sensors_record(r, rig);
    if (c->suspended) {
        recorder_resume(r, &c->kept);
    } else {
        look(c, r, 0u);
    }
}

static void count_recorded(sim_card_t *c, const recorder_t *r)
{
    c->rows += recorder_rows_written(r);
    c->rows_dropped += recorder_rows_dropped(r);
    c->bytes += recorder_bytes_written(r);
}

void sim_card_suspend(sim_card_t *c, recorder_t *r, uint64_t now_ms)
{
    if (c->fitted) {
        recorder_suspend(r, now_ms, &c->kept);
        c->suspended = true;
        count_recorded(c, r);
    }
}

void sim_card_at(sim_card_t *c, recorder_t *r, uint64_t now_ms)
{
    while (c->next_event < c->event_count && c->events[c->next_event].at_ms <= now_ms) {
        change(c, r, c->events[c->next_event++].word, now_ms);
    }
    if (c->facts.work != CARD_WORK_NONE && now_ms >= c->work_done_ms) {
        do_work(c, r, now_ms);
    }
    if (c->facts.medium == CARD_MEDIUM_THERE && now_ms >= c->next_count_ms) {
        count_room(c, r, now_ms);
    }
}

uint64_t sim_card_next_ms(const sim_card_t *c)
{
    const uint64_t scripted =
        (c->next_event < c->event_count) ? c->events[c->next_event].at_ms : UINT64_MAX;
    const uint64_t asked = (c->facts.work != CARD_WORK_NONE) ? c->work_done_ms : UINT64_MAX;
    return (scripted < asked) ? scripted : asked;
}

void sim_card_say(sim_card_t *c, const recorder_t *r, uint64_t now_ms)
{
    const recorder_state_t recording = c->fitted ? r->medium.state : RECORDER_WAITING;
    const card_status_t is = card_status(c->is, &c->facts, recording);
    if (!c->said || is != c->is) {
        printf("[card] %s now_ms=%llu\n", card_status_name(is), (unsigned long long)now_ms);
    }
    c->is = is;
    c->said = true;
}

void sim_card_end(sim_card_t *c, recorder_t *r, uint64_t now_ms)
{
    if (!c->fitted) {
        return;
    }
    if (r != NULL) {
        (void)recorder_close(r, now_ms);
        count_recorded(c, r);
    }
    printf("[sim] recorded %u rows, %llu bytes, %u dropped, into %s/data/\n", c->rows,
           (unsigned long long)c->bytes, c->rows_dropped, c->root);
    adp_files_dir_deinit(&c->dir);
}
