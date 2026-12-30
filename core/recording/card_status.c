// SPDX-License-Identifier: Apache-2.0

#include "recording/card_status.h"

#include <stdbool.h>

static bool short_of_room(card_status_t was, const card_facts_t *facts)
{
    const uint64_t bound =
        (was == CARD_LOW) ? CARD_STATUS_LOW_NO_MORE_BYTES - 1u : CARD_STATUS_LOW_BYTES;
    return card_room_known(facts) && facts->free_bytes <= bound;
}

// Of a card that is there.
static card_status_t while_there(card_status_t was, const card_facts_t *facts,
                                 recorder_state_t recorder)
{
    switch (recorder) {
        case RECORDER_FULL:
            return CARD_FULL;
        case RECORDER_FAILED:
            return CARD_FAILED;
        case RECORDER_NO_MEDIUM:  // a row found out before the card's owner did
            return CARD_ABSENT;
        case RECORDER_WAITING:
        case RECORDER_ON:
            break;
    }
    if (short_of_room(was, facts)) {
        return CARD_LOW;
    }
    return (recorder == RECORDER_ON) ? CARD_RECORDING : CARD_READY;
}

card_status_t card_status(card_status_t was, const card_facts_t *facts, recorder_state_t recorder)
{
    if (facts->work == CARD_WORK_MOUNT) {
        return CARD_SEARCHING;
    }
    switch (facts->medium) {
        case CARD_MEDIUM_THERE:
            return while_there(was, facts, recorder);
        case CARD_MEDIUM_NONE:
            return CARD_ABSENT;
        case CARD_MEDIUM_UNREADABLE:
            return CARD_UNREADABLE;
        case CARD_MEDIUM_LOST:
            return CARD_LOST;
        case CARD_MEDIUM_EJECTED:
            return CARD_EJECTED;
        case CARD_MEDIUM_LENT:
            return CARD_LENT;
        case CARD_MEDIUM_NO_OWNER:
            return CARD_UNAVAILABLE;
        case CARD_MEDIUM_UNKNOWN:
            break;
    }
    return CARD_SEARCHING;
}

const char *card_status_name(card_status_t status)
{
    switch (status) {
        case CARD_SEARCHING:
            return "searching";
        case CARD_UNAVAILABLE:
            return "unavailable";
        case CARD_LENT:
            return "lent";
        case CARD_EJECTED:
            return "ejected";
        case CARD_LOST:
            return "lost";
        case CARD_UNREADABLE:
            return "unreadable";
        case CARD_ABSENT:
            return "absent";
        case CARD_FULL:
            return "full";
        case CARD_FAILED:
            return "failed";
        case CARD_LOW:
            return "low";
        case CARD_RECORDING:
            return "recording";
        case CARD_READY:
            return "ready";
        case CARD_STATUS_COUNT:
            break;
    }
    return "?";
}
