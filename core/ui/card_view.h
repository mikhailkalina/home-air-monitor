// SPDX-License-Identifier: Apache-2.0
//
// What the card's page (ui/screen_card.h) and its tile in the menu say, as text and nothing that
// still needs a decision (docs/adr/0064-the-card-on-the-screen.md). By the card's status
// (domain/measurement.h):
//
//   status        what the page says of it           in its middle          the button
//   SEARCHING     looking for a card                 not known yet          none
//   UNAVAILABLE   recording failed                   recording unavailable  none
//   LENT          the PC has the card                recording paused       none
//   EJECTED       the card can be removed            card ejected           connect
//   LOST          the card stopped answering         recording stopped      check again
//   UNREADABLE    the card cannot be read            recording unavailable  check again
//   ABSENT        no card found                      recording unavailable  check again
//   FULL          the card is full                   its room               eject
//   FAILED        recording failed                   recording stopped      eject
//   LOW           little space left                  its room               eject
//   RECORDING     recording                          its room               eject
//   READY         the card is ready                  its room               eject
//
// and beside each what there is to do about it, or what follows. Its room is what is free and used
// of the filesystem's, both from one count; while there is none, that is said instead, and no
// number of the card before it stays. While somebody has asked for the card to be ejected, the page
// says that it may not be taken out yet, and has no button; if that failed, the card goes on as
// before and the page says so.

#ifndef HAC_CORE_UI_CARD_VIEW_H
#define HAC_CORE_UI_CARD_VIEW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "domain/card.h"
#include "domain/civil_time.h"
#include "domain/measurement.h"
#include "ui/language.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CARD_VIEW_BYTES_PER_MB (1024u * 1024u)

// "< 1", "1023", "99,9", "2048"; and with a unit after it, in letters of two bytes.
#define CARD_VIEW_NUMBER_MAX 8
#define CARD_VIEW_SIZE_MAX 16
// A line of the page with one of them, or with a time.
#define CARD_VIEW_LINE_MAX 64

// A size as a PC counts it, "980 MB", "14.4 GB", "119 GB": MB without a fraction up to one GB, a
// tenth of a GB up to a hundred. What is less than one MB and not nothing is "< 1 MB".
void card_view_size_text(char *dst, size_t cap, uint64_t bytes, const language_t *language);

// What the page's button asks for.
typedef enum {
    CARD_BUTTON_NONE = 0,
    CARD_BUTTON_CHECK,  // to look for a card again
    CARD_BUTTON_USE,    // the same, for one that was ejected
    CARD_BUTTON_EJECT,  // which is asked about once more
} card_button_t;

typedef struct {
    card_status_t status;  // its sign
    const char *title;

    // The menu's: "Recording", and what is free, "9.6 GB"; "" where that is not known, or not what
    // matters of the card now.
    const char *in_short;
    char free_in_short[CARD_VIEW_SIZE_MAX];

    // Its room, or what is said in its place; NULL where there is room to show.
    const char *instead;
    char free_number[CARD_VIEW_NUMBER_MAX];
    const char *free_unit;
    char used[CARD_VIEW_LINE_MAX];   // "4.8 GB used"
    char total[CARD_VIEW_LINE_MAX];  // "SDHC · 14.4 GB in total"
    uint16_t used_permille;

    const char *advice;
    card_button_t button;

    // "Checked at 14:06", or with a date; "" where nothing was. The one part that is drawn and not
    // compared: the device looks every minute, and that is nothing to redraw for.
    char checked[CARD_VIEW_LINE_MAX];
} card_view_t;

// The present, for the time of the last check: `wall_ms` as air_reading_t has it, 0 when it is
// not known, was read at port_clock's `now_ms`.
typedef struct {
    uint64_t now_ms;
    uint64_t wall_ms;
    const time_zone_t *zone;
} card_view_time_t;

void card_view_build(card_view_t *v, card_status_t status, const card_facts_t *facts,
                     const card_view_time_t *time, const language_t *language);

// Whether the page showing `b` has nothing to redraw for `a`; the menu's part is not asked about.
bool card_view_equal(const card_view_t *a, const card_view_t *b);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_CARD_VIEW_H
