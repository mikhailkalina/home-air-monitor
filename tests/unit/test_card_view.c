// SPDX-License-Identifier: Apache-2.0
//
// What the card's page and its line in the menu say (core/ui/card_view.h): of each status, with
// its room known, being counted and not to be had; sizes and shares; when it was last looked at;
// an ejection under way and one that failed; and what is another picture.

#include "ui/card_view.h"

#include <string.h>

#include "hac_test.h"
#include "ui/language.h"

#define MB (1024ull * 1024u)
#define GB (1024ull * MB)
#define NOW_MS 90000000u
#define WALL_MS 1792148862000u  // 2026-10-16T11:07:42Z, 14:07 in g_zone

static const time_zone_t g_zone = {180, 0, {0u, 0u, 0u, 0}, {0u, 0u, 0u, 0}};
static const language_t *const k_english = &languages[LANGUAGE_ENGLISH];

static void check_text(const char *text, const char *expected, int line)
{
    hac_test_check(text != NULL && strcmp(text, expected) == 0, (text != NULL) ? text : "NULL",
                   expected, line);
}
#define CHECK_TEXT(text, expected) check_text(text, expected, __LINE__)

static card_facts_t there(uint64_t total_bytes, uint64_t free_bytes)
{
    return (card_facts_t){.medium = CARD_MEDIUM_THERE,
                          .mounts = 1u,
                          .type = "SDHC",
                          .capacity_mb = 14772u,
                          .space = CARD_SPACE_KNOWN,
                          .total_bytes = total_bytes,
                          .free_bytes = free_bytes,
                          .checked = true,
                          .checked_ms = NOW_MS - 30000u};
}

static card_view_t build_in(const language_t *language, card_status_t status,
                            const card_facts_t *facts)
{
    const card_view_time_t time = {.now_ms = NOW_MS, .wall_ms = WALL_MS, .zone = &g_zone};
    card_view_t v;
    card_view_build(&v, status, facts, &time, language);
    return v;
}

static card_view_t build(card_status_t status, const card_facts_t *facts)
{
    return build_in(k_english, status, facts);
}

// --- what is said ------------------------------------------------------------------------

static void what_is_said_of_a_card_that_is_not_in_use(void)
{
    static const struct {
        card_status_t status;
        const char *title;
        const char *summary;
        const char *instead;
        word_t advice;
        card_button_t button;
    } k_cases[] = {
        {CARD_SEARCHING, "Looking for a card", "Looking for a card", "Not known yet",
         WORD_ADVICE_SEARCHING, CARD_BUTTON_NONE},
        {CARD_UNAVAILABLE, "Recording failed", "Recording unavailable", "Recording unavailable",
         WORD_ADVICE_UNAVAILABLE, CARD_BUTTON_NONE},
        {CARD_LENT, "The PC has the card", "USB disk \u00b7 Recording paused", "Recording paused",
         WORD_ADVICE_LENT, CARD_BUTTON_NONE},
        {CARD_EJECTED, "The card can be removed", "Card ejected \u00b7 Safe to remove",
         "Card ejected", WORD_ADVICE_EJECTED, CARD_BUTTON_USE},
        {CARD_LOST, "The card stopped answering", "The card stopped answering", "Recording stopped",
         WORD_ADVICE_LOST, CARD_BUTTON_CHECK},
        {CARD_UNREADABLE, "The card cannot be read", "The card cannot be read",
         "Recording unavailable", WORD_ADVICE_UNREADABLE, CARD_BUTTON_CHECK},
        {CARD_ABSENT, "No card found", "No card found", "Recording unavailable", WORD_ADVICE_ABSENT,
         CARD_BUTTON_CHECK},
        {CARD_FAILED, "Recording failed", "Recording failed", "Recording stopped",
         WORD_ADVICE_FAILED, CARD_BUTTON_EJECT},
    };
    for (size_t i = 0u; i < sizeof(k_cases) / sizeof(k_cases[0]); ++i) {
        // As if the numbers of the card before were still there: none is shown.
        const card_facts_t f = there(14 * GB, 9 * GB);
        const card_view_t v = build(k_cases[i].status, &f);
        HAC_CHECK_EQ_INT(v.status, k_cases[i].status);
        CHECK_TEXT(v.title, k_cases[i].title);
        CHECK_TEXT(v.summary, k_cases[i].summary);
        CHECK_TEXT(v.instead, k_cases[i].instead);
        CHECK_TEXT(v.advice, k_english->words[k_cases[i].advice]);
        HAC_CHECK_EQ_INT(v.button, k_cases[i].button);
        HAC_CHECK(v.free_number[0] == '\0' && v.used[0] == '\0' && v.total[0] == '\0');
    }
}

static void what_is_said_of_one_that_is(void)
{
    static const struct {
        card_status_t status;
        const char *title;
        const char *known;     // the menu's, with 9.6 GB free of 14.4
        const char *counting;  // ... and while that is counted
        const char *instead;   // of the number, meanwhile
        word_t advice;
    } k_cases[] = {
        {CARD_FULL, "The card is full", "The card is full \u00b7 Recording stopped",
         "The card is full \u00b7 Recording stopped", "Recording stopped", WORD_ADVICE_FULL},
        {CARD_LOW, "Little space left", "Little space left \u00b7 9.6 GB free",
         "Little space left \u00b7 Counting free space", "Counting free space", WORD_ADVICE_LOW},
        {CARD_RECORDING, "Recording", "Recording \u00b7 9.6 GB free",
         "Recording \u00b7 Counting free space", "Counting free space", WORD_ADVICE_RECORDING},
        {CARD_READY, "The card is ready", "The card is ready \u00b7 Waiting for data",
         "The card is ready \u00b7 Waiting for data", "Waiting for data", WORD_ADVICE_READY},
    };
    for (size_t i = 0u; i < sizeof(k_cases) / sizeof(k_cases[0]); ++i) {
        card_facts_t f = there(144 * GB / 10u, 96 * GB / 10u);
        card_view_t v = build(k_cases[i].status, &f);
        CHECK_TEXT(v.title, k_cases[i].title);
        CHECK_TEXT(v.summary, k_cases[i].known);
        CHECK_TEXT(v.advice, k_english->words[k_cases[i].advice]);
        HAC_CHECK_EQ_INT(v.button, CARD_BUTTON_EJECT);
        HAC_CHECK(v.instead == NULL);
        CHECK_TEXT(v.free_number, "9.6");
        CHECK_TEXT(v.free_unit, "GB");
        CHECK_TEXT(v.used, "4.8 GB used");
        CHECK_TEXT(v.total, "SDHC \u00b7 14.4 GB in total");
        HAC_CHECK_EQ_INT(v.used_permille, 333);

        f.space = CARD_SPACE_COUNTING;
        v = build(k_cases[i].status, &f);
        CHECK_TEXT(v.summary, k_cases[i].counting);
        CHECK_TEXT(v.instead, k_cases[i].instead);
        HAC_CHECK(v.free_number[0] == '\0' && v.used[0] == '\0' && v.total[0] == '\0');
        HAC_CHECK_EQ_INT(v.button, CARD_BUTTON_EJECT);
    }
}

// An answer that did not come, or one that cannot be: no number, and no count that goes on. The
// menu's line, which has no room for it in some languages, says nothing of it.
static void a_room_that_is_not_to_be_had_is_not_nothing(void)
{
    card_facts_t f[] = {there(14 * GB, 9 * GB), there(0u, 0u), there(9 * GB, 9 * GB + 1u)};
    f[0].space = CARD_SPACE_UNKNOWN;
    for (size_t i = 0u; i < sizeof(f) / sizeof(f[0]); ++i) {
        const card_view_t v = build(CARD_RECORDING, &f[i]);
        CHECK_TEXT(v.instead, "Free space unknown");
        CHECK_TEXT(v.summary, "Recording");
        CHECK_TEXT(v.free_number, "");
    }
}

// --- sizes -------------------------------------------------------------------------------

static void a_size_is_said_as_a_pc_does(void)
{
    static const struct {
        uint64_t bytes;
        const char *text;
    } k_cases[] = {
        {0u, "0 MB"},
        {1u, "< 1 MB"},
        {MB - 1u, "< 1 MB"},
        {MB, "1 MB"},
        {64u * MB, "64 MB"},
        {GB - 1u, "1023 MB"},
        {GB, "1.0 GB"},
        {GB + GB / 20u, "1.0 GB"},
        {GB + GB / 20u + 1u, "1.1 GB"},
        {96u * GB / 10u, "9.6 GB"},
        {99u * GB + 9u * GB / 10u, "99.9 GB"},
        {99u * GB + 96u * GB / 100u, "100 GB"},
        {119u * GB + GB / 2u, "120 GB"},
        {2048u * GB, "2048 GB"},
    };
    for (size_t i = 0u; i < sizeof(k_cases) / sizeof(k_cases[0]); ++i) {
        char text[CARD_VIEW_SIZE_MAX];
        card_view_size_text(text, sizeof(text), k_cases[i].bytes, k_english);
        CHECK_TEXT(text, k_cases[i].text);
    }
    char text[CARD_VIEW_SIZE_MAX];
    card_view_size_text(text, sizeof(text), 96u * GB / 10u, &languages[LANGUAGE_RUSSIAN]);
    CHECK_TEXT(text, "9,6 \u0413\u0411");
}

// Of the bytes, before anything is rounded: a card that is all but full is not a tenth empty.
static void the_share_is_of_the_bytes(void)
{
    static const struct {
        uint64_t total;
        uint64_t free;
        int permille;
    } k_cases[] = {
        {14 * GB, 14 * GB, 0},   {14 * GB, 0u, 1000},    {3 * GB, 2 * GB, 333},
        {10 * GB, 4 * MB, 1000}, {10 * GB, 6 * MB, 999}, {2048 * GB, 1024 * GB, 500},
    };
    for (size_t i = 0u; i < sizeof(k_cases) / sizeof(k_cases[0]); ++i) {
        const card_facts_t f = there(k_cases[i].total, k_cases[i].free);
        HAC_CHECK_EQ_INT(build(CARD_RECORDING, &f).used_permille, k_cases[i].permille);
    }
    const card_facts_t full = there(14 * GB, 0u);
    CHECK_TEXT(build(CARD_FULL, &full).free_number, "0");
    card_facts_t no_type = there(14 * GB, 0u);
    no_type.type = NULL;
    CHECK_TEXT(build(CARD_FULL, &no_type).total, "14.0 GB in total");
}

// --- when --------------------------------------------------------------------------------

static void when_it_was_looked_at_is_said_with_a_date_if_it_was_not_today(void)
{
    card_facts_t f = there(14 * GB, 9 * GB);
    CHECK_TEXT(build(CARD_RECORDING, &f).checked, "Checked at 14:07");
    f.checked_ms = NOW_MS - 3600000u;
    CHECK_TEXT(build(CARD_ABSENT, &f).checked, "Checked at 13:07");
    f.checked_ms = NOW_MS - 15u * 3600000u;
    CHECK_TEXT(build(CARD_ABSENT, &f).checked, "Checked 15.10 23:07");
}

// Nobody has looked, the clock is not set, or the look was before a restart of the other clock;
// and of a card that is looked for, lent or ejected no look says anything.
static void or_nothing_is_said_of_it(void)
{
    card_facts_t f = there(14 * GB, 9 * GB);
    CHECK_TEXT(build(CARD_SEARCHING, &f).checked, "");
    CHECK_TEXT(build(CARD_LENT, &f).checked, "");
    CHECK_TEXT(build(CARD_EJECTED, &f).checked, "");
    f.checked_ms = NOW_MS + 1u;
    CHECK_TEXT(build(CARD_RECORDING, &f).checked, "");
    f.checked_ms = 0u;
    f.checked = false;
    CHECK_TEXT(build(CARD_RECORDING, &f).checked, "");
    f.checked = true;
    const card_view_time_t no_clock = {.now_ms = NOW_MS, .wall_ms = 0u, .zone = &g_zone};
    card_view_t v;
    card_view_build(&v, CARD_RECORDING, &f, &no_clock, k_english);
    CHECK_TEXT(v.checked, "");
}

// --- what was asked for ------------------------------------------------------------------

// Until the device says that it is done, the card is not to be taken out, and nothing is to ask.
static void an_ejection_under_way_says_so_alone(void)
{
    card_facts_t f = there(14 * GB, 9 * GB);
    f.work = CARD_WORK_EJECT;
    const card_view_t v = build(CARD_RECORDING, &f);
    CHECK_TEXT(v.title, "Ejecting...");
    CHECK_TEXT(v.summary, "Ejecting...");
    CHECK_TEXT(v.instead, "Do not remove the card");
    CHECK_TEXT(v.free_number, "");
    CHECK_TEXT(v.checked, "");
    HAC_CHECK_EQ_INT(v.button, CARD_BUTTON_NONE);
}

// The card goes on as before, and can be asked for again; once it is gone by itself, that is what
// there is to say.
static void one_that_failed_is_said_while_the_card_is_there(void)
{
    card_facts_t f = there(14 * GB, 9 * GB);
    f.eject_failed = true;
    const card_view_t v = build(CARD_RECORDING, &f);
    CHECK_TEXT(v.title, "Recording");
    CHECK_TEXT(v.advice, "The card could not be ejected.");
    HAC_CHECK_EQ_INT(v.button, CARD_BUTTON_EJECT);
    CHECK_TEXT(v.free_number, "9.0");
    CHECK_TEXT(build(CARD_LOST, &f).advice, k_english->words[WORD_ADVICE_LOST]);
}

// --- what is another picture -------------------------------------------------------------

static void all_that_is_drawn_is_compared_but_when_it_was_looked_at(void)
{
    const card_facts_t was = there(14 * GB, 9 * GB);
    const card_view_t shown = build(CARD_RECORDING, &was);
    HAC_CHECK(card_view_equal(&shown, &shown));

    card_facts_t f = was;
    f.checked_ms -= 600000u;
    card_view_t v = build(CARD_RECORDING, &f);
    HAC_CHECK(strcmp(v.checked, shown.checked) != 0 && card_view_equal(&v, &shown));

    f = was;
    f.free_bytes -= 200u * MB;
    v = build(CARD_RECORDING, &f);
    HAC_CHECK(!card_view_equal(&v, &shown));
    f = was;
    f.type = "SDXC";
    v = build(CARD_RECORDING, &f);
    HAC_CHECK(!card_view_equal(&v, &shown));
    f = was;
    f.eject_failed = true;
    v = build(CARD_RECORDING, &f);
    HAC_CHECK(!card_view_equal(&v, &shown));
    v = build(CARD_READY, &was);
    HAC_CHECK(!card_view_equal(&v, &shown));
    v = build_in(&languages[LANGUAGE_GERMAN], CARD_RECORDING, &was);
    HAC_CHECK(!card_view_equal(&v, &shown));
    // Two that say the same of the card, and have another sign and another thing to do.
    f = there(0u, 0u);
    const card_view_t absent = build(CARD_ABSENT, &f);
    v = build(CARD_UNREADABLE, &f);
    HAC_CHECK(!card_view_equal(&v, &absent));
}

int main(void)
{
    HAC_RUN(what_is_said_of_a_card_that_is_not_in_use);
    HAC_RUN(what_is_said_of_one_that_is);
    HAC_RUN(a_room_that_is_not_to_be_had_is_not_nothing);
    HAC_RUN(a_size_is_said_as_a_pc_does);
    HAC_RUN(the_share_is_of_the_bytes);
    HAC_RUN(when_it_was_looked_at_is_said_with_a_date_if_it_was_not_today);
    HAC_RUN(or_nothing_is_said_of_it);
    HAC_RUN(an_ejection_under_way_says_so_alone);
    HAC_RUN(one_that_failed_is_said_while_the_card_is_there);
    HAC_RUN(all_that_is_drawn_is_compared_but_when_it_was_looked_at);
    return hac_test_summary();
}
