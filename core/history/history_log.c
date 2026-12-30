// SPDX-License-Identifier: Apache-2.0

#include "history/history_log.h"

#include <stddef.h>
#include <string.h>

#include "domain/crc32.h"

// "HAH1", as the bytes lie in memory. Another number for records that mean something else.
#define MAGIC 0x31484148u

// Slots read at a time: a week of them in some twenty milliseconds, and little of a stack.
#define SLOTS_AT_ONCE 16u

typedef struct {
    uint32_t magic;
    uint32_t sequence;
    uint32_t unused;
    uint32_t check;  // of all before it
} header_t;

typedef struct {
    uint32_t utc_s;
    int16_t values[HISTORY_LOG_VALUES];
    uint16_t check;  // the lower half of the CRC of all before it
} slot_t;

_Static_assert(sizeof(header_t) == HISTORY_LOG_SLOT_BYTES, "a header takes a slot");
_Static_assert(sizeof(slot_t) == HISTORY_LOG_SLOT_BYTES, "a record is as the flash has it");

static uint16_t check_of(const slot_t *s)
{
    return (uint16_t)crc32_of(s, offsetof(slot_t, check));
}

static uint32_t slots_in_sector(const history_log_t *l)
{
    return l->flash->sector_bytes / HISTORY_LOG_SLOT_BYTES;
}

static uint32_t offset_of(const history_log_t *l, uint32_t sector, uint32_t slot)
{
    return sector * l->flash->sector_bytes + slot * HISTORY_LOG_SLOT_BYTES;
}

static bool is_erased(const slot_t *s)
{
    const uint8_t *bytes = (const uint8_t *)s;
    for (size_t i = 0u; i < sizeof(*s); ++i) {
        if (bytes[i] != PORT_FLASH_ERASED) {
            return false;
        }
    }
    return true;
}

static bool is_whole(const slot_t *s)
{
    return !is_erased(s) && s->check == check_of(s);
}

// The number of `sector`, 0 for one without a header.
static hal_status_t read_sequence(const history_log_t *l, uint32_t sector, uint32_t *sequence)
{
    header_t h;
    const hal_status_t st = l->flash->read(l->flash, offset_of(l, sector, 0u), &h, sizeof(h));
    if (st != HAL_OK) {
        return st;
    }
    const bool ours = h.magic == MAGIC && h.check == crc32_of(&h, offsetof(header_t, check));
    *sequence = ours ? h.sequence : 0u;
    return HAL_OK;
}

typedef void (*slots_fn)(void *ctx, uint32_t first, const slot_t *slots, uint32_t count);

// Every slot of `sector` after its header.
static hal_status_t read_slots(const history_log_t *l, uint32_t sector, slots_fn take, void *ctx)
{
    slot_t slots[SLOTS_AT_ONCE];
    const uint32_t end = slots_in_sector(l);
    for (uint32_t first = 1u; first < end; first += SLOTS_AT_ONCE) {
        const uint32_t count = (end - first < SLOTS_AT_ONCE) ? end - first : SLOTS_AT_ONCE;
        const hal_status_t st = l->flash->read(l->flash, offset_of(l, sector, first), slots,
                                               count * HISTORY_LOG_SLOT_BYTES);
        if (st != HAL_OK) {
            return st;
        }
        take(ctx, first, slots, count);
    }
    return HAL_OK;
}

// Up to the last slot with anything in it, a record that a loss of power cut short too.
static void count_used(void *ctx, uint32_t first, const slot_t *slots, uint32_t count)
{
    uint32_t *used = ctx;
    for (uint32_t i = 0u; i < count; ++i) {
        if (!is_erased(&slots[i])) {
            *used = first + i + 1u;
        }
    }
}

void history_log_init(history_log_t *l, port_flash_t *flash)
{
    memset(l, 0, sizeof(*l));
    l->flash = flash;
}

void history_log_resume(history_log_t *l, const history_log_kept_t *end)
{
    l->end = *end;
}

hal_status_t history_log_open(history_log_t *l)
{
    if (l->end.open) {
        return HAL_OK;
    }
    if (l->flash->sector_count == 0u) {
        return HAL_ERR_NOT_FOUND;
    }
    history_log_kept_t end = {.open = true};
    for (uint32_t sector = 0u; sector < l->flash->sector_count; ++sector) {
        uint32_t sequence = 0u;
        const hal_status_t st = read_sequence(l, sector, &sequence);
        if (st != HAL_OK) {
            return st;
        }
        if (sequence > end.sequence) {
            end = (history_log_kept_t){true, sequence, sector, 1u};
        }
    }
    if (end.sequence != 0u) {
        const hal_status_t st = read_slots(l, end.sector, count_used, &end.used);
        if (st != HAL_OK) {
            return st;
        }
    }
    l->end = end;
    return HAL_OK;
}

// The next sector of the ring, erased and with its header. The end stays where it was if that
// fails, and the sector is erased again the next time.
static hal_status_t begin_sector(history_log_t *l)
{
    const uint32_t sector =
        (l->end.sequence == 0u) ? 0u : (l->end.sector + 1u) % l->flash->sector_count;
    header_t h = {.magic = MAGIC, .sequence = l->end.sequence + 1u};
    h.check = crc32_of(&h, offsetof(header_t, check));
    hal_status_t st = l->flash->erase(l->flash, sector);
    if (st == HAL_OK) {
        st = l->flash->write(l->flash, offset_of(l, sector, 0u), &h, sizeof(h));
    }
    if (st == HAL_OK) {
        l->end = (history_log_kept_t){true, h.sequence, sector, 1u};
    }
    return st;
}

// Whether the slot that the end names can be written: an end that was kept may be older than the
// flash.
static hal_status_t next_is_erased(const history_log_t *l, bool *erased)
{
    slot_t s;
    const uint32_t offset = offset_of(l, l->end.sector, l->end.used);
    const hal_status_t st = l->flash->read(l->flash, offset, &s, sizeof(s));
    *erased = st == HAL_OK && is_erased(&s);
    return st;
}

static bool sector_is_full(const history_log_t *l)
{
    return l->end.sequence == 0u || l->end.used >= slots_in_sector(l);
}

// The end is at a slot that can be written.
static hal_status_t make_room(history_log_t *l)
{
    if (sector_is_full(l)) {
        return begin_sector(l);
    }
    bool erased = false;
    const hal_status_t st = next_is_erased(l, &erased);
    if (st != HAL_OK || erased) {
        return st;
    }
    l->end.open = false;
    const hal_status_t found = history_log_open(l);
    return (found == HAL_OK && sector_is_full(l)) ? begin_sector(l) : found;
}

hal_status_t history_log_append(history_log_t *l, const history_record_t *r)
{
    hal_status_t st = history_log_open(l);
    if (st == HAL_OK) {
        st = make_room(l);
    }
    if (st != HAL_OK) {
        return st;
    }
    slot_t s = {.utc_s = r->utc_s};
    memcpy(s.values, r->values, sizeof(s.values));
    s.check = check_of(&s);
    st = l->flash->write(l->flash, offset_of(l, l->end.sector, l->end.used), &s, sizeof(s));
    l->end.used++;  // whatever is there now, it is erased no more
    return st;
}

typedef struct {
    history_log_visit_fn visit;
    void *ctx;
} visitor_t;

static void visit_slots(void *ctx, uint32_t first, const slot_t *slots, uint32_t count)
{
    const visitor_t *v = ctx;
    (void)first;
    for (uint32_t i = 0u; i < count; ++i) {
        if (!is_whole(&slots[i])) {
            continue;
        }
        history_record_t r = {.utc_s = slots[i].utc_s};
        memcpy(r.values, slots[i].values, sizeof(r.values));
        v->visit(v->ctx, &r);
    }
}

// How many sectors have records.
static uint32_t sectors_held(const history_log_t *l)
{
    return (l->end.sequence < l->flash->sector_count) ? l->end.sequence : l->flash->sector_count;
}

// The sector filled so many before the one being filled now. `ours`: it still is what it was then.
static hal_status_t sector_before_end(const history_log_t *l, uint32_t back, uint32_t *sector,
                                      bool *ours)
{
    const uint32_t count = l->flash->sector_count;
    *sector = (l->end.sector + count - back) % count;
    uint32_t sequence = 0u;
    const hal_status_t st = read_sequence(l, *sector, &sequence);
    *ours = st == HAL_OK && sequence == l->end.sequence - back;
    return st;
}

hal_status_t history_log_visit(history_log_t *l, uint32_t newest, history_log_visit_fn visit,
                               void *ctx)
{
    const hal_status_t opened = history_log_open(l);
    if (opened != HAL_OK) {
        return opened;
    }
    visitor_t v = {.visit = visit, .ctx = ctx};
    // The one being filled, however little is in it, and as many full ones as hold them all.
    uint32_t sectors = newest / (slots_in_sector(l) - 1u) + 2u;
    sectors = (sectors < sectors_held(l)) ? sectors : sectors_held(l);
    for (uint32_t back = sectors; back-- > 0u;) {
        uint32_t sector = 0u;
        bool ours = false;
        hal_status_t st = sector_before_end(l, back, &sector, &ours);
        if (ours) {
            st = read_slots(l, sector, visit_slots, &v);
        }
        if (st != HAL_OK) {
            return st;
        }
    }
    return HAL_OK;
}

// The first record of `sector` that is whole; 0 if none is.
static hal_status_t first_in_sector(const history_log_t *l, uint32_t sector, uint32_t *utc_s)
{
    for (uint32_t slot = 1u; slot < slots_in_sector(l); ++slot) {
        slot_t s;
        const hal_status_t st = l->flash->read(l->flash, offset_of(l, sector, slot), &s, sizeof(s));
        if (st != HAL_OK) {
            return st;
        }
        if (is_whole(&s)) {
            *utc_s = s.utc_s;
            return HAL_OK;
        }
    }
    return HAL_OK;
}

hal_status_t history_log_oldest(history_log_t *l, uint32_t *utc_s)
{
    *utc_s = 0u;
    hal_status_t st = history_log_open(l);
    if (st != HAL_OK) {
        return st;
    }
    for (uint32_t back = sectors_held(l); st == HAL_OK && *utc_s == 0u && back-- > 0u;) {
        uint32_t sector = 0u;
        bool ours = false;
        st = sector_before_end(l, back, &sector, &ours);
        if (ours) {
            st = first_in_sector(l, sector, utc_s);
        }
    }
    return st;
}
