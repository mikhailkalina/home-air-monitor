// SPDX-License-Identifier: Apache-2.0
//
// What the device does with its card (core/recording/card_status.h), in one word: for every medium
// and every state of the recording; the two bounds of little room; and that nothing is said by a
// count that is not known.

#include "recording/card_status.h"

#include <string.h>

#include "hac_test.h"

#define MB (1024ull * 1024u)

static card_facts_t there(uint64_t free_bytes)
{
    return (card_facts_t){.medium = CARD_MEDIUM_THERE,
                          .space = CARD_SPACE_KNOWN,
                          .total_bytes = 14740u * MB,
                          .free_bytes = free_bytes};
}

// Whatever the recording has been at: without a card that takes it, that says nothing.
static void without_a_card_the_medium_decides(void)
{
    static const struct {
        card_medium_t medium;
        card_status_t status;
    } k_cases[] = {
        {CARD_MEDIUM_UNKNOWN, CARD_SEARCHING},     {CARD_MEDIUM_NONE, CARD_ABSENT},
        {CARD_MEDIUM_UNREADABLE, CARD_UNREADABLE}, {CARD_MEDIUM_LOST, CARD_LOST},
        {CARD_MEDIUM_EJECTED, CARD_EJECTED},       {CARD_MEDIUM_LENT, CARD_LENT},
        {CARD_MEDIUM_NO_OWNER, CARD_UNAVAILABLE},
    };
    for (size_t i = 0u; i < sizeof(k_cases) / sizeof(k_cases[0]); ++i) {
        const card_facts_t f = {.medium = k_cases[i].medium};
        for (int state = RECORDER_WAITING; state <= RECORDER_FAILED; ++state) {
            HAC_CHECK_EQ_INT(card_status(CARD_RECORDING, &f, (recorder_state_t)state),
                             k_cases[i].status);
        }
    }
}

static void with_one_the_recording_does(void)
{
    static const card_status_t k_status[] = {
        [RECORDER_WAITING] = CARD_READY,    [RECORDER_ON] = CARD_RECORDING,
        [RECORDER_NO_MEDIUM] = CARD_ABSENT, [RECORDER_FULL] = CARD_FULL,
        [RECORDER_FAILED] = CARD_FAILED,
    };
    for (int state = RECORDER_WAITING; state <= RECORDER_FAILED; ++state) {
        const card_facts_t f = there(9000u * MB);
        HAC_CHECK_EQ_INT(card_status(CARD_SEARCHING, &f, (recorder_state_t)state), k_status[state]);
    }
    // What was refused weighs more than what FatFs counts.
    const card_facts_t little = there(5u * MB);
    HAC_CHECK_EQ_INT(card_status(CARD_LOW, &little, RECORDER_FULL), CARD_FULL);
    HAC_CHECK_EQ_INT(card_status(CARD_LOW, &little, RECORDER_FAILED), CARD_FAILED);
}

// 128 MB is little and so is 160 less a byte, until there have been 160.
static void little_room_is_said_until_there_is_enough_again(void)
{
    card_status_t s = CARD_RECORDING;
    const struct {
        uint64_t free_bytes;
        card_status_t status;
    } k_steps[] = {
        {128u * MB + 1u, CARD_RECORDING},
        {128u * MB, CARD_LOW},
        {128u * MB + 1u, CARD_LOW},
        {160u * MB - 1u, CARD_LOW},
        {160u * MB, CARD_RECORDING},
        {159u * MB, CARD_RECORDING},
        {0u, CARD_LOW},
    };
    for (size_t i = 0u; i < sizeof(k_steps) / sizeof(k_steps[0]); ++i) {
        const card_facts_t f = there(k_steps[i].free_bytes);
        s = card_status(s, &f, RECORDER_ON);
        HAC_CHECK_EQ_INT(s, k_steps[i].status);
    }
    const card_facts_t f = there(64u * MB);
    HAC_CHECK_EQ_INT(card_status(CARD_READY, &f, RECORDER_WAITING), CARD_LOW);
}

// Not counted yet, not to be counted, or an answer that cannot be: none is "no room".
static void a_count_that_is_not_known_warns_of_nothing(void)
{
    card_facts_t f = there(0u);
    f.space = CARD_SPACE_COUNTING;
    HAC_CHECK_EQ_INT(card_status(CARD_LOW, &f, RECORDER_ON), CARD_RECORDING);
    f.space = CARD_SPACE_UNKNOWN;
    HAC_CHECK_EQ_INT(card_status(CARD_LOW, &f, RECORDER_ON), CARD_RECORDING);
    f.space = CARD_SPACE_KNOWN;
    f.total_bytes = 0u;
    HAC_CHECK_EQ_INT(card_status(CARD_LOW, &f, RECORDER_ON), CARD_RECORDING);
    f = there(100u * MB);
    f.total_bytes = 99u * MB;
    HAC_CHECK_EQ_INT(card_status(CARD_LOW, &f, RECORDER_ON), CARD_RECORDING);
}

// A look that somebody asked for is said, whatever was there; an ejection under way changes
// nothing until it is over.
static void what_is_asked_for_shows(void)
{
    for (int medium = CARD_MEDIUM_UNKNOWN; medium <= CARD_MEDIUM_NO_OWNER; ++medium) {
        const card_facts_t f = {.medium = (card_medium_t)medium, .work = CARD_WORK_MOUNT};
        HAC_CHECK_EQ_INT(card_status(CARD_ABSENT, &f, RECORDER_NO_MEDIUM), CARD_SEARCHING);
    }
    card_facts_t f = there(9000u * MB);
    f.work = CARD_WORK_EJECT;
    HAC_CHECK_EQ_INT(card_status(CARD_RECORDING, &f, RECORDER_ON), CARD_RECORDING);
}

static void each_has_a_name_of_its_own(void)
{
    for (int a = 0; a <= CARD_STATUS_COUNT; ++a) {
        for (int b = 0; b < a; ++b) {
            HAC_CHECK(strcmp(card_status_name((card_status_t)a),
                             card_status_name((card_status_t)b)) != 0);
        }
    }
}

int main(void)
{
    HAC_RUN(without_a_card_the_medium_decides);
    HAC_RUN(with_one_the_recording_does);
    HAC_RUN(little_room_is_said_until_there_is_enough_again);
    HAC_RUN(a_count_that_is_not_known_warns_of_nothing);
    HAC_RUN(what_is_asked_for_shows);
    HAC_RUN(each_has_a_name_of_its_own);
    return hac_test_summary();
}
