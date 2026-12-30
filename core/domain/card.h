// SPDX-License-Identifier: Apache-2.0
//
// The card that the device records to, as whoever owns it knows it: what the screens say of it is
// decided from this (core/recording/card_status.h, core/ui/card_view.h), and drawn from it alone
// (docs/adr/0064-the-card-on-the-screen.md). And what a person may ask of it.

#ifndef HAC_CORE_DOMAIN_CARD_H
#define HAC_CORE_DOMAIN_CARD_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CARD_MEDIUM_UNKNOWN = 0,  // not looked for yet
    CARD_MEDIUM_THERE,        // its files can be opened
    CARD_MEDIUM_NONE,         // the last look found none that answers
    CARD_MEDIUM_UNREADABLE,   // one that answers, without a filesystem the device reads
    CARD_MEDIUM_LOST,         // it was there, and stopped answering
    CARD_MEDIUM_EJECTED,      // given up on purpose, until it is asked for again
    CARD_MEDIUM_LENT,         // an external disk to a PC (docs/adr/0036-the-card-as-a-usb-disk.md)
    CARD_MEDIUM_NO_OWNER,     // nothing here writes to one: its part did not start
} card_medium_t;

// How far the device is with counting the room on it.
typedef enum {
    CARD_SPACE_COUNTING = 0,  // not yet, since the card came
    CARD_SPACE_KNOWN,
    CARD_SPACE_UNKNOWN,  // it was asked and could not say
} card_space_t;

// What a person asks of it, and what is under way because one did: a look for a card that the
// device takes by itself is none of these.
typedef enum {
    CARD_WORK_NONE = 0,
    CARD_WORK_MOUNT,
    CARD_WORK_EJECT,
} card_work_t;

typedef struct {
    card_medium_t medium;
    card_work_t work;
    bool eject_failed;  // the last one asked for; the card is still in use
    uint32_t mounts;    // another number is another card, or may be

    // Of a card that is there.
    const char *type;      // "SDSC", "SDHC", "SDXC"; NULL while it is not known
    uint32_t capacity_mb;  // the chip's
    card_space_t space;
    uint64_t total_bytes;  // the filesystem's; it and the next one together, from one answer
    uint64_t free_bytes;

    // When it was last looked for, or its room counted, on port_clock.
    bool checked;
    uint64_t checked_ms;
} card_facts_t;

// Whether its two sizes may be shown and reckoned with.
static inline bool card_room_known(const card_facts_t *f)
{
    return f->space == CARD_SPACE_KNOWN && f->total_bytes > 0u && f->free_bytes <= f->total_bytes;
}

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_DOMAIN_CARD_H
