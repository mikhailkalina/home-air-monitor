// SPDX-License-Identifier: Apache-2.0

#include "crash_report.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "crash_dump.h"
#include "domain/crc32.h"
#include "recording/record_files.h"
#include "text/text_append.h"

#define TAG "crash_report"

// ESP-IDF's core dump as it lies in the flash: a header of six words, of which the first is the
// length of it all, then an ELF, then a CRC-32 of everything before it.
#define DUMP_HEADER_BYTES 24u
#define DUMP_CRC_BYTES 4u
#define DUMP_LENGTH_NONE UINT32_MAX  // erased

// CHOICE: what is handed to the card at a time, a multiple of its sector.
#define COPY_BYTES 4096u

// A tag of a file's name has a letter in it, and a hash may have none.
#define ELF_TAG_PREFIX "elf"
#define ELF_UNKNOWN "unknown"
_Static_assert(sizeof(ELF_TAG_PREFIX) + CRASH_DUMP_ELF_HASH_LEN <= RECORD_TAG_MAX, "the tag");

// Without a wall clock there is no telling one boot from another: they share a name's day.
#define UNDATED_SEQ 1u

#define ADDRESS_TEXT_BYTES 11u  // "0x42012345" and a space, or the terminator
#define CALLS_TEXT_BYTES (CRASH_DUMP_CALLS_MAX * ADDRESS_TEXT_BYTES)

typedef enum {
    DUMP_NONE = 0,
    DUMP_WHOLE,
    DUMP_DAMAGED,  // cut short by a loss of power, or what was there before the partition was
} dump_state_t;

typedef enum {
    COPIED = 0,
    COPY_ENOUGH,  // of this build today
    COPY_FAILED,
} copy_result_t;

typedef struct {
    dump_state_t state;
    size_t length;  // of a whole one; of a damaged one, what it says
} dump_t;

typedef struct {
    copy_result_t result;
    hal_status_t status;             // of a copy that failed
    char path[PORT_FILES_PATH_MAX];  // "" if it did not get as far as one
} copy_t;

// Whose turn it is. Written by the card's task while it is IDLE or COPYING, by the event loop's
// while a clearing is due.
typedef enum {
    PHASE_IDLE = 0,  // the next mount looks
    PHASE_COPYING,
    PHASE_CLEAR_DUE,
    PHASE_STUCK,  // it could not be cleared: a report copied already, not looked at again
} phase_t;

static struct {
    crash_report_deps_t deps;
    volatile uint32_t phase;
    bool no_room_told;
} s_report;

void crash_report_init(const crash_report_deps_t *deps)
{
    memset(&s_report, 0, sizeof(s_report));
    s_report.deps = *deps;
}

static uint64_t now_ms(void)
{
    return s_report.deps.clock->now_ms(s_report.deps.clock);
}

// --- the dump ----------------------------------------------------------------------

static uint32_t word_at(const uint8_t *bytes)
{
    uint32_t word;
    memcpy(&word, bytes, sizeof(word));
    return word;
}

// Whether the area holds a dump, whole by its own check, and how long it is.
static dump_t judge(const crash_dump_area_t *area)
{
    if (area->size < DUMP_HEADER_BYTES + DUMP_CRC_BYTES) {
        return (dump_t){.state = DUMP_NONE};
    }
    const uint32_t said = word_at(area->bytes);
    if (said == DUMP_LENGTH_NONE) {
        return (dump_t){.state = DUMP_NONE};
    }
    dump_t dump = {.state = DUMP_DAMAGED, .length = said};
    if (said < DUMP_HEADER_BYTES + DUMP_CRC_BYTES || said > area->size) {
        return dump;
    }
    const size_t checked = said - DUMP_CRC_BYTES;
    if (crc32_of(area->bytes, checked) == word_at(area->bytes + checked)) {
        dump.state = DUMP_WHOLE;
    }
    return dump;
}

static hal_status_t look(dump_t *out)
{
    crash_dump_area_t area;
    const hal_status_t status = crash_dump_open(&area);
    if (status == HAL_OK) {
        *out = judge(&area);
        crash_dump_close();
    }
    return status;
}

// --- the file ----------------------------------------------------------------------

// What a report's name says: when it was copied, and which build crashed.
typedef struct {
    char key[RECORD_KEY_MAX];
    char tag[RECORD_TAG_MAX];
} report_name_t;

static void name_report(report_name_t *name, const char *elf_hash)
{
    const port_clock_t *clock = s_report.deps.clock;
    const uint64_t wall_ms = clock->wall_ms(clock);
    if (wall_ms == 0u) {
        record_key_undated(name->key, sizeof(name->key), UNDATED_SEQ);
    } else {
        const civil_time_t local = civil_time_local(wall_ms, s_report.deps.zone);
        record_key_for_day(name->key, sizeof(name->key), &local);
    }
    const size_t len = text_append_str(name->tag, sizeof(name->tag), 0u, ELF_TAG_PREFIX);
    (void)text_append_str(name->tag, sizeof(name->tag), len,
                          (elf_hash[0] != '\0') ? elf_hash : ELF_UNKNOWN);
}

static hal_status_t append_dump(port_files_t *files, port_file_t *file, size_t length)
{
    crash_dump_area_t area;
    hal_status_t status = crash_dump_open(&area);
    if (status != HAL_OK) {
        return status;
    }
    for (size_t at = 0u; at < length && status == HAL_OK; at += COPY_BYTES) {
        const size_t left = length - at;
        status = files->append(files, file, area.bytes + at,
                               (left < COPY_BYTES) ? left : (size_t)COPY_BYTES);
    }
    crash_dump_close();
    return status;
}

// The whole of it on the card, or no file.
static hal_status_t write_file(port_files_t *files, const char *path, size_t length)
{
    port_file_t *file = NULL;
    hal_status_t status = files->open_append(files, path, &file);
    if (status != HAL_OK) {
        return status;
    }
    status = append_dump(files, file, length);
    const hal_status_t closed = files->close(files, file);  // which flushes it
    status = (status == HAL_OK) ? closed : status;
    if (status != HAL_OK) {
        (void)files->remove(files, path);
    }
    return status;
}

// --- the log -------------------------------------------------------------------------

static void append_address(char *text, size_t cap, size_t *len, uint32_t address)
{
    static const char DIGITS[] = "0123456789abcdef";
    *len = text_append_str(text, cap, *len, (*len > 0u) ? " 0x" : "0x");
    for (unsigned shift = 32u; shift > 0u; shift -= 4u) {
        *len = text_append_char(text, cap, *len, DIGITS[(address >> (shift - 4u)) & 0xFu]);
    }
}

// ESP-IDF's words can be of several lines, and what is logged is one: whatever parts them, a
// space, and none at an end.
static void make_one_line(char *text)
{
    size_t len = 0u;
    bool gap = false;
    for (const char *c = text; *c != '\0'; ++c) {
        if (*c == ' ' || *c == '\n' || *c == '\r') {
            gap = len > 0u;
            continue;
        }
        if (gap) {
            text[len++] = ' ';
            gap = false;
        }
        text[len++] = *c;
    }
    text[len] = '\0';
}

// What the crash was, whether or not anybody ever decodes the file: a task, why, and the
// calls, which addr2line turns into lines of the source with the same ELF. A panic with words
// of its own, the watchdog's or an abort's, has no exception, and its registers mean nothing.
static void log_facts(crash_dump_facts_t *f)
{
    make_one_line(f->reason);
    const log_field_t task = log_str("task", f->task);
    const log_field_t elf = log_str("elf", f->elf_hash);
    char address[ADDRESS_TEXT_BYTES];
    size_t len = 0u;
    append_address(address, sizeof(address), &len, f->address);
    const log_field_t panic[] = {task, elf, log_str("reason", f->reason)};
    const log_field_t exception[] = {task, elf, log_u64("cause", f->cause),
                                     log_str("address", address)};
    const bool words = f->reason[0] != '\0';
    port_log_write(
        s_report.deps.log, LOG_LEVEL_WARN, TAG, "the firmware crashed", words ? panic : exception,
        words ? sizeof(panic) / sizeof(panic[0]) : sizeof(exception) / sizeof(exception[0]));

    char calls[CALLS_TEXT_BYTES] = "";
    len = 0u;
    for (size_t i = 0u; i < f->call_count; ++i) {
        append_address(calls, sizeof(calls), &len, f->calls[i]);
    }
    const log_field_t where[] = {log_str("calls", calls)};
    port_log_write(s_report.deps.log, LOG_LEVEL_WARN, TAG, "it was at", where, 1u);
}

static void log_copy(const copy_t *copy, size_t length, uint64_t took_ms)
{
    const log_field_t fields[] = {
        log_str("file", copy->path),
        log_u64("bytes", length),
        log_str("status", hal_status_name(copy->status)),
        log_u64("took_ms", took_ms),
    };
    const size_t count = sizeof(fields) / sizeof(fields[0]);
    const port_log_t *log = s_report.deps.log;
    switch (copy->result) {
        case COPIED:
            port_log_write(log, LOG_LEVEL_WARN, TAG,
                           "its report is on the card; it may hold passwords", fields, count);
            break;
        case COPY_ENOUGH:
            port_log_write(log, LOG_LEVEL_WARN, TAG,
                           "enough reports of this build today: this one stays in the flash", NULL,
                           0u);
            break;
        case COPY_FAILED:
        default:
            port_log_write(log, LOG_LEVEL_ERROR, TAG,
                           "its report could not be copied: it stays in the flash", fields, count);
            break;
    }
}

// --- the card's task ----------------------------------------------------------------

static copy_result_t copy_out(port_files_t *files, const char *elf_hash, size_t length,
                              copy_t *copy)
{
    report_name_t name;
    name_report(&name, elf_hash);
    uint32_t index = 0u;
    copy->status =
        record_next_index(files, CRASH_REPORT_DIR, name.key, name.tag, CRASH_REPORT_EXT, &index);
    if (copy->status != HAL_OK) {
        return COPY_FAILED;
    }
    if (index > CRASH_REPORT_A_DAY) {
        return COPY_ENOUGH;
    }
    if (!record_name_build(copy->path, sizeof(copy->path), CRASH_REPORT_DIR, name.key, name.tag,
                           index, CRASH_REPORT_EXT)) {
        copy->status = HAL_ERR_INVALID_ARG;
        return COPY_FAILED;
    }
    copy->status = write_file(files, copy->path, length);
    return (copy->status == HAL_OK) ? COPIED : COPY_FAILED;
}

static bool report_to_card(port_files_t *files, size_t length)
{
    const uint64_t began = now_ms();
    crash_dump_facts_t facts;
    crash_dump_facts(&facts);
    log_facts(&facts);
    copy_t copy = {.status = HAL_OK};
    copy.result = copy_out(files, facts.elf_hash, length, &copy);
    log_copy(&copy, length, now_ms() - began);
    return copy.result == COPIED;
}

// What is there, dealt with. True: it is to be cleared.
static bool deal_with(port_files_t *files, const dump_t *dump)
{
    switch (dump->state) {
        case DUMP_WHOLE:
            return report_to_card(files, dump->length);
        case DUMP_DAMAGED: {
            const log_field_t fields[] = {log_u64("length", dump->length)};
            port_log_write(s_report.deps.log, LOG_LEVEL_WARN, TAG,
                           "what is in the flash is no whole report: nothing to copy", fields, 1u);
            return true;
        }
        case DUMP_NONE:
        default:
            return false;
    }
}

static void tell_no_area(hal_status_t status)
{
    if (s_report.no_room_told) {
        return;
    }
    s_report.no_room_told = true;
    if (status == HAL_ERR_NOT_FOUND) {
        port_log_write(s_report.deps.log, LOG_LEVEL_INFO, TAG,
                       "no crash reports: this board's partition table has no room for one, a "
                       "flash over USB brings it",
                       NULL, 0u);
        return;
    }
    const log_field_t fields[] = {log_str("status", hal_status_name(status))};
    port_log_write(s_report.deps.log, LOG_LEVEL_ERROR, TAG, "the reports' flash cannot be read",
                   fields, 1u);
}

void crash_report_to_card(port_files_t *files)
{
    if (s_report.phase != PHASE_IDLE) {
        return;
    }
    s_report.phase = PHASE_COPYING;
    dump_t dump;
    const hal_status_t status = look(&dump);
    if (status != HAL_OK) {
        tell_no_area(status);
    }
    const bool to_clear = status == HAL_OK && deal_with(files, &dump);
    s_report.phase = to_clear ? PHASE_CLEAR_DUE : PHASE_IDLE;
    if (to_clear) {
        s_report.deps.clear_due();
    }
}

// --- the event loop's task -----------------------------------------------------------

void crash_report_step(void)
{
    if (s_report.phase != PHASE_CLEAR_DUE) {
        return;
    }
    const uint64_t began = now_ms();
    const hal_status_t status = crash_dump_clear();
    const log_field_t fields[] = {
        log_str("status", hal_status_name(status)),
        log_u64("took_ms", now_ms() - began),
    };
    const bool cleared = status == HAL_OK;
    port_log_write(s_report.deps.log, cleared ? LOG_LEVEL_INFO : LOG_LEVEL_ERROR, TAG,
                   cleared ? "the flash is free for the next report"
                           : "the flash could not be cleared: the next boot copies this again",
                   fields, sizeof(fields) / sizeof(fields[0]));
    s_report.phase = cleared ? PHASE_IDLE : PHASE_STUCK;
}

bool crash_report_busy(void)
{
    return s_report.phase == PHASE_COPYING || s_report.phase == PHASE_CLEAR_DUE;
}
