// SPDX-License-Identifier: Apache-2.0
//
// What the device does with the card, in the one word that the home screen's sign, the menu and
// the card's page all go by (docs/adr/0064-the-card-on-the-screen.md): whether the card is there
// decides whether anything can be recorded, then comes how the recording goes, then the room.

#ifndef HAC_CORE_RECORDING_CARD_STATUS_H
#define HAC_CORE_RECORDING_CARD_STATUS_H

#include <stdint.h>

#include "domain/card.h"
#include "domain/measurement.h"
#include "recording/record_writer.h"

#ifdef __cplusplus
extern "C" {
#endif

// CHOICE: with no more room than this the card is short of it, and until there is this much
// again: two bounds, so that a day's files, removed and written, do not turn the sign over and
// back. A day of recordings and log is some 4 MB, so the first warning comes a month ahead. FatFs
// keeps the number some tens of MB too high (docs/hardware/board_log.md, "The free space `sd`
// prints is too high").
#define CARD_STATUS_LOW_BYTES (128ull * 1024u * 1024u)
#define CARD_STATUS_LOW_NO_MORE_BYTES (160ull * 1024u * 1024u)

// `was` is what it was the last time, `recorder` how the recording goes.
card_status_t card_status(card_status_t was, const card_facts_t *facts, recorder_state_t recorder);

// "searching", "unavailable", "lent", ... for logs; never NULL.
const char *card_status_name(card_status_t status);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_RECORDING_CARD_STATUS_H
