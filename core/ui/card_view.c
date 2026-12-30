// SPDX-License-Identifier: Apache-2.0

#include "ui/card_view.h"

#include <string.h>

#include "text/text_append.h"
#include "ui/view_model.h"

#define BYTES_PER_GB (1024ull * CARD_VIEW_BYTES_PER_MB)
#define TENTHS_PER_GB 10u
#define TENTHS_SHOWN_UP_TO 1000u  // "99.9", then "100"
#define PERMILLE 1000u
#define SEPARATOR " · "

// --- its sizes ---------------------------------------------------------------------------

static size_t append_gb(char *dst, size_t cap, uint64_t bytes, char decimal_sign)
{
    const uint64_t tenths = (bytes * TENTHS_PER_GB + BYTES_PER_GB / 2u) / BYTES_PER_GB;
    if (tenths >= TENTHS_SHOWN_UP_TO) {
        return text_append_u64(dst, cap, 0u, (bytes + BYTES_PER_GB / 2u) / BYTES_PER_GB, 1u);
    }
    size_t len = text_append_u64(dst, cap, 0u, tenths / TENTHS_PER_GB, 1u);
    len = text_append_char(dst, cap, len, decimal_sign);
    return text_append_u64(dst, cap, len, tenths % TENTHS_PER_GB, 1u);
}

// The number of a size, and returns its unit.
static const char *size_number(char *dst, size_t cap, uint64_t bytes, const language_t *language)
{
    if (bytes >= BYTES_PER_GB) {
        (void)append_gb(dst, cap, bytes, language->decimal_sign);
        return language->words[WORD_GB];
    }
    const uint64_t mb = bytes / CARD_VIEW_BYTES_PER_MB;
    const bool less = mb == 0u && bytes > 0u;
    const size_t len = text_append_str(dst, cap, 0u, less ? "< " : "");
    (void)text_append_u64(dst, cap, len, less ? 1u : mb, 1u);
    return language->words[WORD_MB];
}

void card_view_size_text(char *dst, size_t cap, uint64_t bytes, const language_t *language)
{
    const char *unit = size_number(dst, cap, bytes, language);
    const size_t len = text_append_char(dst, cap, strlen(dst), ' ');
    (void)text_append_str(dst, cap, len, unit);
}

// `word` with a size in it.
static void fill_size(char dst[CARD_VIEW_LINE_MAX], word_t word, uint64_t bytes,
                      const language_t *language)
{
    char size[CARD_VIEW_SIZE_MAX];
    card_view_size_text(size, sizeof(size), bytes, language);
    language_fill(dst, CARD_VIEW_LINE_MAX, language->words[word], size);
}

static void build_room(card_view_t *v, const card_facts_t *facts, const language_t *language)
{
    const uint64_t used = facts->total_bytes - facts->free_bytes;
    v->instead = NULL;
    v->free_unit = size_number(v->free_number, sizeof(v->free_number), facts->free_bytes, language);
    fill_size(v->used, WORD_USED_SPACE, used, language);
    char total[CARD_VIEW_LINE_MAX];
    fill_size(total, WORD_TOTAL_SPACE, facts->total_bytes, language);
    size_t len = 0u;
    if (facts->type != NULL) {
        len = text_append_str(v->total, sizeof(v->total), len, facts->type);
        len = text_append_str(v->total, sizeof(v->total), len, SEPARATOR);
    }
    (void)text_append_str(v->total, sizeof(v->total), len, total);
    v->used_permille = (uint16_t)((double)used / (double)facts->total_bytes * PERMILLE + 0.5);
}

// --- what is said ------------------------------------------------------------------------

typedef enum {
    ROOM_NOT_SHOWN = 0,
    ROOM_SHOWN,       // if it is known; else `instead`
    ROOM_IS_AWAITED,  // ... else how far the count of it is; in the menu that it is counted
} room_t;

typedef struct {
    word_t title;
    word_t what;   // the menu's, and ...
    word_t means;  // ... what that means; WORD_COUNT for nothing
    word_t instead;
    word_t advice;
    card_button_t button;
    room_t room;
} says_t;

static const says_t k_says[CARD_STATUS_COUNT] = {
    [CARD_SEARCHING] = {WORD_CARD_SEARCHING, WORD_CARD_SEARCHING, WORD_COUNT, WORD_NOT_KNOWN_YET,
                        WORD_ADVICE_SEARCHING, CARD_BUTTON_NONE, ROOM_NOT_SHOWN},
    [CARD_UNAVAILABLE] = {WORD_CARD_FAILED, WORD_RECORDING_UNAVAILABLE, WORD_COUNT,
                          WORD_RECORDING_UNAVAILABLE, WORD_ADVICE_UNAVAILABLE, CARD_BUTTON_NONE,
                          ROOM_NOT_SHOWN},
    [CARD_LENT] = {WORD_CARD_LENT, WORD_USB_DISK, WORD_RECORDING_PAUSED, WORD_RECORDING_PAUSED,
                   WORD_ADVICE_LENT, CARD_BUTTON_NONE, ROOM_NOT_SHOWN},
    [CARD_EJECTED] = {WORD_CARD_EJECTED, WORD_CARD_DISCONNECTED, WORD_MAY_BE_REMOVED,
                      WORD_CARD_DISCONNECTED, WORD_ADVICE_EJECTED, CARD_BUTTON_USE, ROOM_NOT_SHOWN},
    [CARD_LOST] = {WORD_CARD_LOST, WORD_CARD_LOST, WORD_COUNT, WORD_RECORDING_STOPPED,
                   WORD_ADVICE_LOST, CARD_BUTTON_CHECK, ROOM_NOT_SHOWN},
    [CARD_UNREADABLE] = {WORD_CARD_UNREADABLE, WORD_CARD_UNREADABLE, WORD_COUNT,
                         WORD_RECORDING_UNAVAILABLE, WORD_ADVICE_UNREADABLE, CARD_BUTTON_CHECK,
                         ROOM_NOT_SHOWN},
    [CARD_ABSENT] = {WORD_CARD_ABSENT, WORD_CARD_ABSENT, WORD_COUNT, WORD_RECORDING_UNAVAILABLE,
                     WORD_ADVICE_ABSENT, CARD_BUTTON_CHECK, ROOM_NOT_SHOWN},
    [CARD_FULL] = {WORD_CARD_FULL, WORD_CARD_FULL, WORD_RECORDING_STOPPED, WORD_RECORDING_STOPPED,
                   WORD_ADVICE_FULL, CARD_BUTTON_EJECT, ROOM_SHOWN},
    [CARD_FAILED] = {WORD_CARD_FAILED, WORD_CARD_FAILED, WORD_COUNT, WORD_RECORDING_STOPPED,
                     WORD_ADVICE_FAILED, CARD_BUTTON_EJECT, ROOM_NOT_SHOWN},
    [CARD_LOW] = {WORD_CARD_LOW, WORD_CARD_LOW, WORD_COUNT, WORD_COUNT, WORD_ADVICE_LOW,
                  CARD_BUTTON_EJECT, ROOM_IS_AWAITED},
    [CARD_RECORDING] = {WORD_CARD_RECORDING, WORD_CARD_RECORDING, WORD_COUNT, WORD_COUNT,
                        WORD_ADVICE_RECORDING, CARD_BUTTON_EJECT, ROOM_IS_AWAITED},
    [CARD_READY] = {WORD_CARD_READY, WORD_CARD_READY, WORD_WAITING_FOR_DATA, WORD_WAITING_FOR_DATA,
                    WORD_ADVICE_READY, CARD_BUTTON_EJECT, ROOM_SHOWN},
};

static const says_t k_ejecting = {
    WORD_CARD_EJECTING,       WORD_CARD_EJECTING, WORD_COUNT,     WORD_DO_NOT_REMOVE,
    WORD_RECORDING_WILL_STOP, CARD_BUTTON_NONE,   ROOM_NOT_SHOWN,
};

static word_t count_of_room(const card_facts_t *facts)
{
    return (facts->space == CARD_SPACE_COUNTING) ? WORD_COUNTING_SPACE : WORD_SPACE_UNKNOWN;
}

// "Recording · 9.6 GB free", "The card is full · Recording stopped", "No card found".
static void build_summary(card_view_t *v, const says_t *says, const card_facts_t *facts,
                          const language_t *language)
{
    char means[CARD_VIEW_LINE_MAX] = "";
    if (says->means != WORD_COUNT) {
        (void)text_append_str(means, sizeof(means), 0u, language->words[says->means]);
    } else if (says->room == ROOM_IS_AWAITED && card_room_known(facts)) {
        fill_size(means, WORD_FREE_SPACE, facts->free_bytes, language);
    } else if (says->room == ROOM_IS_AWAITED && facts->space == CARD_SPACE_COUNTING) {
        (void)text_append_str(means, sizeof(means), 0u, language->words[WORD_COUNTING_SPACE]);
    }
    size_t len = text_append_str(v->summary, sizeof(v->summary), 0u, language->words[says->what]);
    if (means[0] != '\0') {
        len = text_append_str(v->summary, sizeof(v->summary), len, SEPARATOR);
        (void)text_append_str(v->summary, sizeof(v->summary), len, means);
    }
}

// When it was last looked at, for a status that a look can change.
static void build_checked(card_view_t *v, const card_facts_t *facts, const card_view_time_t *time,
                          const language_t *language)
{
    const uint64_t age_ms = time->now_ms - facts->checked_ms;
    if (!facts->checked || facts->checked_ms > time->now_ms || age_ms >= time->wall_ms) {
        return;
    }
    const uint64_t at_ms = time->wall_ms - age_ms;
    const civil_time_t at = civil_time_local(at_ms, time->zone);
    const civil_time_t now = civil_time_local(time->wall_ms, time->zone);
    const bool today = at.year == now.year && at.month == now.month && at.day == now.day;
    char text[VM_UPDATED_TEXT_MAX];
    if (today) {
        view_model_time_text(text, sizeof(text), &at);
    } else {
        view_model_local_date_time_text(text, sizeof(text), at_ms, time->zone, language);
    }
    language_fill(v->checked, sizeof(v->checked),
                  language->words[today ? WORD_CHECKED_AT : WORD_CHECKED_ON], text);
}

void card_view_build(card_view_t *v, card_status_t status, const card_facts_t *facts,
                     const card_view_time_t *time, const language_t *language)
{
    memset(v, 0, sizeof(*v));
    const bool ejecting = facts->work == CARD_WORK_EJECT;
    const says_t *says = ejecting ? &k_ejecting : &k_says[status];
    v->status = status;
    v->title = language->words[says->title];
    build_summary(v, says, facts, language);
    v->button = says->button;
    const bool failed = facts->eject_failed && says->button == CARD_BUTTON_EJECT;
    v->advice = language->words[failed ? WORD_EJECT_FAILED : says->advice];
    if (says->room != ROOM_NOT_SHOWN && card_room_known(facts)) {
        build_room(v, facts, language);
    } else {
        v->instead =
            language->words[(says->instead != WORD_COUNT) ? says->instead : count_of_room(facts)];
    }
    if (!ejecting && status != CARD_SEARCHING && status != CARD_LENT && status != CARD_EJECTED) {
        build_checked(v, facts, time, language);
    }
}

bool card_view_equal(const card_view_t *a, const card_view_t *b)
{
    // The words are the languages' own, so another word or language is another pointer.
    return a->status == b->status && a->title == b->title && a->instead == b->instead &&
           a->free_unit == b->free_unit && a->used_permille == b->used_permille &&
           a->advice == b->advice && a->button == b->button &&
           strcmp(a->summary, b->summary) == 0 && strcmp(a->free_number, b->free_number) == 0 &&
           strcmp(a->used, b->used) == 0 && strcmp(a->total, b->total) == 0;
}
