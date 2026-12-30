// SPDX-License-Identifier: Apache-2.0
//
// A crash's report on its way from the flash to the card,
// apps/firmware_esp32/main/crash_report.c, compiled from where the firmware
// compiles it. The flash with its dump is made here, as crash_dump.h promises
// it, and so is the card, in memory, which can be full or gone at any byte.

#include "crash_report.h"

#include <stdio.h>
#include <string.h>

#include "crash_dump.h"
#include "domain/crc32.h"
#include "fake_clock.h"
#include "hac_test.h"

// 2026-12-30T22:30:00Z, half past midnight of the 31st in Vilnius.
#define NIGHT_UTC 1798669800000ull

#define AREA_BYTES 65536u
#define DUMP_BYTES 10001u  // no multiple of what is copied at a time
#define DUMP_HEADER_BYTES 24u

#define HASH "306ea1093"
#define FIRST_FILE "crash/2026-12-31_elf306ea1093.bin"

static fake_clock_t g_clock;
static time_zone_t g_zone;

// --- the flash -------------------------------------------------------------------

static struct {
    bool fitted;  // the partition table has the partition
    hal_status_t open_status;
    unsigned good_opens;  // before open_status is the answer
    hal_status_t clear_status;
    uint8_t bytes[AREA_BYTES];
    crash_dump_facts_t facts;
    bool open;
    unsigned opens;
    unsigned clears;
} g_flash;

hal_status_t crash_dump_open(crash_dump_area_t *out)
{
    memset(out, 0, sizeof(*out));
    g_flash.opens++;
    if (!g_flash.fitted) {
        return HAL_ERR_NOT_FOUND;
    }
    if (g_flash.open_status != HAL_OK && g_flash.opens > g_flash.good_opens) {
        return g_flash.open_status;
    }
    HAC_CHECK(!g_flash.open);
    g_flash.open = true;
    out->bytes = g_flash.bytes;
    out->size = sizeof(g_flash.bytes);
    return HAL_OK;
}

void crash_dump_close(void)
{
    HAC_CHECK(g_flash.open);
    g_flash.open = false;
}

void crash_dump_facts(crash_dump_facts_t *out)
{
    HAC_CHECK(!g_flash.open);  // which maps the partition itself
    *out = g_flash.facts;
}

hal_status_t crash_dump_clear(void)
{
    HAC_CHECK(!g_flash.open);  // nobody reads what is being erased
    g_flash.clears++;
    if (g_flash.clear_status == HAL_OK) {
        memset(g_flash.bytes, 0xFF, 4096u);
    }
    return g_flash.clear_status;
}

static void set_word(size_t at, uint32_t word)
{
    memcpy(&g_flash.bytes[at], &word, sizeof(word));
}

// As ESP-IDF's panic handler leaves it.
static void a_crash(uint32_t length)
{
    for (size_t i = 0u; i < length; ++i) {
        g_flash.bytes[i] = (uint8_t)(i * 7u + (i >> 8));
    }
    set_word(0u, length);
    set_word(length - 4u, crc32_of(g_flash.bytes, length - 4u));
}

// --- the card --------------------------------------------------------------------

#define CARD_FILES_MAX 8u
#define CARD_ROOM_ALL UINT32_MAX

struct port_file_s {
    char path[PORT_FILES_PATH_MAX];
    uint8_t data[AREA_BYTES];
    size_t len;
    bool there;
    bool open;
};

static struct {
    port_files_t port;
    port_file_t files[CARD_FILES_MAX];
    size_t room;  // bytes until it is full, or gone
    hal_status_t refuses_with;
    hal_status_t close_status;
    hal_status_t list_status;
} g_card;

static port_file_t *on_card(const char *path)
{
    for (size_t i = 0u; i < CARD_FILES_MAX; ++i) {
        if (g_card.files[i].there && strcmp(g_card.files[i].path, path) == 0) {
            return &g_card.files[i];
        }
    }
    return NULL;
}

static size_t files_on_card(void)
{
    size_t n = 0u;
    for (size_t i = 0u; i < CARD_FILES_MAX; ++i) {
        n += g_card.files[i].there ? 1u : 0u;
    }
    return n;
}

static hal_status_t card_open_append(port_files_t *self, const char *path, port_file_t **out)
{
    (void)self;
    HAC_CHECK(port_files_path_ok(path));
    HAC_CHECK(on_card(path) == NULL);  // a report is never put after another
    for (size_t i = 0u; i < CARD_FILES_MAX; ++i) {
        port_file_t *file = &g_card.files[i];
        if (!file->there) {
            memset(file, 0, sizeof(*file));
            (void)snprintf(file->path, sizeof(file->path), "%s", path);
            file->there = true;
            file->open = true;
            *out = file;
            return HAL_OK;
        }
    }
    return HAL_ERR_NO_MEM;
}

static hal_status_t card_append(port_files_t *self, port_file_t *file, const void *data, size_t len)
{
    (void)self;
    HAC_CHECK(file->open);
    if (len > g_card.room) {
        return g_card.refuses_with;
    }
    g_card.room -= len;
    memcpy(&file->data[file->len], data, len);
    file->len += len;
    return HAL_OK;
}

static hal_status_t card_close(port_files_t *self, port_file_t *file)
{
    (void)self;
    HAC_CHECK(file->open);
    file->open = false;
    return g_card.close_status;
}

static hal_status_t card_list(port_files_t *self, const char *dir, port_files_visit_fn visit,
                              void *ctx)
{
    (void)self;
    const size_t n = strlen(dir);
    for (size_t i = 0u; g_card.list_status == HAL_OK && i < CARD_FILES_MAX; ++i) {
        const port_file_t *file = &g_card.files[i];
        if (file->there && strncmp(file->path, dir, n) == 0 && file->path[n] == '/') {
            visit(ctx, &file->path[n + 1u], file->len);
        }
    }
    return g_card.list_status;
}

static hal_status_t card_remove(port_files_t *self, const char *path)
{
    (void)self;
    port_file_t *file = on_card(path);
    if (file == NULL) {
        return HAL_ERR_NOT_FOUND;
    }
    HAC_CHECK(!file->open);
    file->there = false;
    return HAL_OK;
}

// --- what is logged ----------------------------------------------------------------

#define SAID_BYTES 8192u

static struct {
    port_log_t port;
    char text[SAID_BYTES];
    size_t len;
} g_said;

static void say(const char *text)
{
    const size_t n = strlen(text);
    HAC_CHECK(g_said.len + n < SAID_BYTES);
    memcpy(&g_said.text[g_said.len], text, n + 1u);
    g_said.len += n;
}

static void said_write(const port_log_t *self, log_level_t level, const char *tag, const char *msg,
                       const log_field_t *fields, size_t field_count)
{
    (void)self;
    (void)level;
    (void)tag;
    say(msg);
    for (size_t i = 0u; i < field_count; ++i) {
        char number[24];
        (void)snprintf(number, sizeof(number), "%llu", (unsigned long long)fields[i].v.u64);
        say(" ");
        say(fields[i].key);
        say("=");
        say((fields[i].kind == LOG_FIELD_STR) ? fields[i].v.str : number);
    }
    say("\n");
}

static unsigned said(const char *what)
{
    unsigned n = 0u;
    for (const char *at = strstr(g_said.text, what); at != NULL; at = strstr(at + 1, what)) {
        n++;
    }
    return n;
}

// --- the firmware around it ----------------------------------------------------------

static unsigned g_clear_due;

static void clear_due(void)
{
    HAC_CHECK(!g_flash.open);
    HAC_CHECK(crash_report_busy());
    g_clear_due++;
}

// A boot: the RAM gone, the flash, the card and the clock not.
static void restart(void)
{
    memset(&g_said, 0, sizeof(g_said));
    g_said.port.write = said_write;
    g_clear_due = 0u;
    g_flash.opens = 0u;
    g_flash.clears = 0u;
    g_flash.open = false;
    const crash_report_deps_t deps = {
        .clock = fake_clock_port(&g_clock),
        .log = &g_said.port,
        .zone = &g_zone,
        .clear_due = clear_due,
    };
    crash_report_init(&deps);
}

static void begin(void)
{
    fake_clock_init(&g_clock);
    fake_clock_set_wall(&g_clock, NIGHT_UTC);
    g_zone = time_zone_eu(120);

    memset(&g_flash, 0, sizeof(g_flash));
    g_flash.fitted = true;
    memset(g_flash.bytes, 0xFF, sizeof(g_flash.bytes));
    g_flash.facts = (crash_dump_facts_t){
        .elf_hash = HASH,
        .task = "console_repl",
        .cause = 29u,
        .address = 0u,
        .calls = {0x42012345u, 0x4037abcdu},
        .call_count = 2u,
    };

    memset(&g_card, 0, sizeof(g_card));
    g_card.port = (port_files_t){
        .open_append = card_open_append,
        .append = card_append,
        .close = card_close,
        .list = card_list,
        .remove = card_remove,
    };
    g_card.room = CARD_ROOM_ALL;
    restart();
}

static void mount(void)
{
    crash_report_to_card(&g_card.port);
}

static bool holds_the_dump(const char *path, size_t length)
{
    const port_file_t *file = on_card(path);
    return file != NULL && file->len == length && memcmp(file->data, g_flash.bytes, length) == 0;
}

static bool dump_is_there(void)
{
    uint32_t word;
    memcpy(&word, g_flash.bytes, sizeof(word));
    return word != UINT32_MAX;
}

// --- a crash's way to the card -----------------------------------------------------------

static void without_a_crash_nothing_is_said_or_written(void)
{
    begin();
    mount();
    crash_report_step();
    HAC_CHECK_EQ_U64(files_on_card(), 0u);
    HAC_CHECK_EQ_INT(g_flash.clears, 0);
    HAC_CHECK_EQ_INT(g_clear_due, 0);
    HAC_CHECK_EQ_U64(g_said.len, 0u);
    HAC_CHECK(!crash_report_busy());
    HAC_CHECK(!g_flash.open);
}

// The day is the zone's, the build the one that crashed.
static void a_crash_is_copied_byte_for_byte_and_only_then_cleared(void)
{
    begin();
    a_crash(DUMP_BYTES);
    mount();
    HAC_CHECK_EQ_U64(files_on_card(), 1u);
    HAC_CHECK(holds_the_dump(FIRST_FILE, DUMP_BYTES));
    HAC_CHECK_EQ_INT(g_clear_due, 1);

    // Not by the card's task, whose this was: the panel may be driven now.
    HAC_CHECK_EQ_INT(g_flash.clears, 0);
    HAC_CHECK(crash_report_busy());

    crash_report_step();
    HAC_CHECK_EQ_INT(g_flash.clears, 1);
    HAC_CHECK(!dump_is_there());
    HAC_CHECK(!crash_report_busy());

    crash_report_step();
    mount();
    restart();
    mount();
    HAC_CHECK_EQ_INT(g_flash.clears, 0);
    HAC_CHECK_EQ_U64(files_on_card(), 1u);
}

static void the_log_says_what_crashed_and_where_its_report_is(void)
{
    begin();
    a_crash(DUMP_BYTES);
    mount();
    HAC_CHECK_EQ_INT(
        said("the firmware crashed task=console_repl elf=" HASH " cause=29 address=0x00000000\n"),
        1);
    HAC_CHECK_EQ_INT(said("it was at calls=0x42012345 0x4037abcd\n"), 1);
    HAC_CHECK_EQ_INT(said("its report is on the card"), 1);
    HAC_CHECK_EQ_INT(said("file=" FIRST_FILE " bytes=10001 status=ok"), 1);
    crash_report_step();
    HAC_CHECK_EQ_INT(said("the flash is free for the next report status=ok"), 1);
}

// The watchdog's words, as ESP-IDF has them: two lines, and beside them registers that no
// exception has set.
static void a_panic_with_a_reason_is_told_by_it_in_one_line(void)
{
    begin();
    (void)snprintf(g_flash.facts.reason, sizeof(g_flash.facts.reason), "%s",
                   "\nTask watchdog got triggered.\r\n - event loop (CPU 0/1)\n");
    (void)snprintf(g_flash.facts.task, sizeof(g_flash.facts.task), "%s", "IDLE1");
    g_flash.facts.cause = 395552u;
    g_flash.facts.address = 0xa5a5a5a5u;
    a_crash(DUMP_BYTES);
    mount();
    HAC_CHECK_EQ_INT(said("the firmware crashed task=IDLE1 elf=" HASH
                          " reason=Task watchdog got triggered. - event loop (CPU 0/1)\n"),
                     1);
    HAC_CHECK_EQ_INT(said("cause="), 0);
}

static void as_many_calls_as_there_can_be_are_all_in_the_log(void)
{
    begin();
    g_flash.facts.call_count = CRASH_DUMP_CALLS_MAX;
    for (size_t i = 0u; i < CRASH_DUMP_CALLS_MAX; ++i) {
        g_flash.facts.calls[i] = 0x42000000u + (uint32_t)i;
    }
    a_crash(DUMP_BYTES);
    mount();
    HAC_CHECK_EQ_INT(said(" 0x4200000e 0x4200000f\n"), 1);
}

static void a_dump_as_large_as_its_partition_is_one(void)
{
    begin();
    a_crash(AREA_BYTES);
    mount();
    HAC_CHECK(holds_the_dump(FIRST_FILE, AREA_BYTES));
}

// --- without a card, or with one that lets it down ------------------------------------------

// The task calls with a card alone. What is held here is the report until then.
static void a_report_waits_for_a_card_through_restarts(void)
{
    begin();
    a_crash(DUMP_BYTES);
    crash_report_step();
    restart();
    crash_report_step();
    HAC_CHECK_EQ_INT(g_flash.clears, 0);
    HAC_CHECK(!crash_report_busy());
    mount();
    HAC_CHECK(holds_the_dump(FIRST_FILE, DUMP_BYTES));
}

static void a_card_without_room_gets_no_half_of_a_report_and_the_flash_keeps_it(void)
{
    begin();
    a_crash(DUMP_BYTES);
    g_card.room = DUMP_BYTES - 1u;
    g_card.refuses_with = HAL_ERR_NO_MEM;
    mount();
    crash_report_step();
    HAC_CHECK_EQ_U64(files_on_card(), 0u);
    HAC_CHECK_EQ_INT(g_flash.clears, 0);
    HAC_CHECK_EQ_INT(g_clear_due, 0);
    HAC_CHECK(!crash_report_busy());
    HAC_CHECK_EQ_INT(said("could not be copied"), 1);
    HAC_CHECK_EQ_INT(said("status=no_mem"), 1);

    // Another card, or room made on this one.
    g_card.room = CARD_ROOM_ALL;
    mount();
    HAC_CHECK(holds_the_dump(FIRST_FILE, DUMP_BYTES));
    crash_report_step();
    HAC_CHECK(!dump_is_there());
}

// FAT may keep what it was given until the file is closed, and only then say so.
static void a_copy_that_fails_as_it_is_closed_is_none(void)
{
    begin();
    a_crash(DUMP_BYTES);
    g_card.close_status = HAL_ERR_IO;
    mount();
    crash_report_step();
    HAC_CHECK_EQ_U64(files_on_card(), 0u);
    HAC_CHECK(dump_is_there());
    HAC_CHECK_EQ_INT(said("status=io"), 1);
}

static void a_card_pulled_out_before_the_copy_changes_nothing(void)
{
    begin();
    a_crash(DUMP_BYTES);
    g_card.list_status = HAL_ERR_NOT_READY;
    mount();
    crash_report_step();
    HAC_CHECK_EQ_U64(files_on_card(), 0u);
    HAC_CHECK(dump_is_there());
    HAC_CHECK(!crash_report_busy());
    HAC_CHECK_EQ_INT(said("status=not_ready"), 1);
}

// --- what is no report --------------------------------------------------------------------

// What a loss of power in the middle of a panic leaves, or a partition's bytes from before.
static void what_is_no_whole_dump_is_cleared_and_not_copied(void)
{
    begin();
    a_crash(DUMP_BYTES);
    g_flash.bytes[5000] ^= 1u;
    mount();
    HAC_CHECK_EQ_U64(files_on_card(), 0u);
    HAC_CHECK_EQ_INT(said("no whole report"), 1);
    HAC_CHECK_EQ_INT(said("the firmware crashed"), 0);
    crash_report_step();
    HAC_CHECK(!dump_is_there());

    // Lengths that no dump has: the last would be read past the partition's end.
    static const uint32_t LENGTHS[] = {0u, 1u, DUMP_HEADER_BYTES + 3u, AREA_BYTES + 1u,
                                       UINT32_MAX - 1u};
    for (size_t i = 0u; i < sizeof(LENGTHS) / sizeof(LENGTHS[0]); ++i) {
        begin();
        set_word(0u, LENGTHS[i]);
        mount();
        crash_report_step();
        HAC_CHECK_EQ_U64(files_on_card(), 0u);
        HAC_CHECK(!dump_is_there());
    }
}

static void a_board_without_the_partition_says_so_once(void)
{
    begin();
    g_flash.fitted = false;
    mount();
    mount();
    crash_report_step();
    HAC_CHECK_EQ_INT(said("no crash reports"), 1);
    HAC_CHECK_EQ_INT(said("\n"), 1);
    HAC_CHECK_EQ_INT(g_flash.clears, 0);
    HAC_CHECK(!crash_report_busy());
}

static void a_flash_that_cannot_be_read_is_an_error_and_no_absence(void)
{
    begin();
    a_crash(DUMP_BYTES);
    g_flash.open_status = HAL_ERR_IO;
    mount();
    crash_report_step();
    HAC_CHECK_EQ_INT(said("cannot be read status=io"), 1);
    HAC_CHECK_EQ_INT(said("no crash reports"), 0);
    HAC_CHECK(dump_is_there());
}

static void a_flash_that_lets_go_in_the_middle_leaves_no_file(void)
{
    begin();
    a_crash(DUMP_BYTES);
    g_flash.open_status = HAL_ERR_IO;
    g_flash.good_opens = 1u;
    mount();
    crash_report_step();
    HAC_CHECK_EQ_INT(said("could not be copied"), 1);
    HAC_CHECK_EQ_U64(files_on_card(), 0u);
    HAC_CHECK(dump_is_there());
}

// --- names ----------------------------------------------------------------------------------

static void the_next_crash_of_a_day_gets_a_file_of_its_own(void)
{
    begin();
    a_crash(DUMP_BYTES);
    mount();
    crash_report_step();
    a_crash(DUMP_BYTES - 1000u);
    restart();
    mount();
    HAC_CHECK_EQ_U64(on_card(FIRST_FILE)->len, DUMP_BYTES);
    HAC_CHECK(holds_the_dump("crash/2026-12-31_elf" HASH "_2.bin", DUMP_BYTES - 1000u));
}

static void a_build_whose_hash_is_all_digits_has_a_name_too(void)
{
    begin();
    (void)snprintf(g_flash.facts.elf_hash, sizeof(g_flash.facts.elf_hash), "%s", "306110934");
    a_crash(DUMP_BYTES);
    mount();
    HAC_CHECK(holds_the_dump("crash/2026-12-31_elf306110934.bin", DUMP_BYTES));
}

static void a_dump_that_does_not_name_its_build_is_copied_all_the_same(void)
{
    begin();
    memset(&g_flash.facts, 0, sizeof(g_flash.facts));
    a_crash(DUMP_BYTES);
    mount();
    HAC_CHECK(holds_the_dump("crash/2026-12-31_elfunknown.bin", DUMP_BYTES));
}

static void without_a_wall_clock_a_report_has_no_day(void)
{
    begin();
    fake_clock_init(&g_clock);
    a_crash(DUMP_BYTES);
    mount();
    HAC_CHECK(holds_the_dump("crash/undated-0001_elf" HASH ".bin", DUMP_BYTES));
    crash_report_step();
    a_crash(DUMP_BYTES);
    mount();
    HAC_CHECK(holds_the_dump("crash/undated-0001_elf" HASH "_2.bin", DUMP_BYTES));
}

// --- a firmware that crashes again and again ----------------------------------------------------

static void crash_and_boot(void)
{
    a_crash(DUMP_BYTES);
    restart();
    mount();
    crash_report_step();
}

static void a_build_that_crashes_at_every_boot_does_not_fill_the_card(void)
{
    begin();
    for (unsigned i = 0u; i < CRASH_REPORT_A_DAY; ++i) {
        crash_and_boot();
        HAC_CHECK_EQ_INT(g_flash.clears, 1);
    }
    HAC_CHECK_EQ_U64(files_on_card(), CRASH_REPORT_A_DAY);

    // The one too many is still told of, and still there for the next day.
    crash_and_boot();
    HAC_CHECK_EQ_U64(files_on_card(), CRASH_REPORT_A_DAY);
    HAC_CHECK_EQ_INT(said("the firmware crashed"), 1);
    HAC_CHECK_EQ_INT(said("enough reports of this build today"), 1);
    HAC_CHECK_EQ_INT(g_flash.clears, 0);
    HAC_CHECK(!crash_report_busy());

    // Another build has its own.
    (void)snprintf(g_flash.facts.elf_hash, sizeof(g_flash.facts.elf_hash), "%s", "0123abcde");
    crash_and_boot();
    HAC_CHECK(on_card("crash/2026-12-31_elf0123abcde.bin") != NULL);

    (void)snprintf(g_flash.facts.elf_hash, sizeof(g_flash.facts.elf_hash), "%s", HASH);
    fake_clock_advance(&g_clock, 24u * 3600u * 1000u);
    crash_and_boot();
    HAC_CHECK(on_card("crash/2027-01-01_elf" HASH ".bin") != NULL);
}

// Its report is on the card already: the same boot is not to put it there again and again.
static void a_flash_that_cannot_be_cleared_is_copied_from_once_a_boot(void)
{
    begin();
    a_crash(DUMP_BYTES);
    g_flash.clear_status = HAL_ERR_IO;
    mount();
    crash_report_step();
    HAC_CHECK_EQ_INT(said("could not be cleared"), 1);
    HAC_CHECK(!crash_report_busy());
    mount();
    crash_report_step();
    HAC_CHECK_EQ_U64(files_on_card(), 1u);
    HAC_CHECK_EQ_INT(g_flash.clears, 1);
}

// The card pulled out and put back before the event loop has come to it.
static void a_mount_before_the_clearing_copies_nothing_twice(void)
{
    begin();
    a_crash(DUMP_BYTES);
    mount();
    const unsigned opens = g_flash.opens;
    mount();
    HAC_CHECK_EQ_U64(files_on_card(), 1u);
    HAC_CHECK_EQ_INT(g_flash.opens, opens);
    crash_report_step();
    HAC_CHECK_EQ_INT(g_flash.clears, 1);
}

int main(void)
{
    HAC_RUN(without_a_crash_nothing_is_said_or_written);
    HAC_RUN(a_crash_is_copied_byte_for_byte_and_only_then_cleared);
    HAC_RUN(the_log_says_what_crashed_and_where_its_report_is);
    HAC_RUN(a_panic_with_a_reason_is_told_by_it_in_one_line);
    HAC_RUN(as_many_calls_as_there_can_be_are_all_in_the_log);
    HAC_RUN(a_dump_as_large_as_its_partition_is_one);
    HAC_RUN(a_report_waits_for_a_card_through_restarts);
    HAC_RUN(a_card_without_room_gets_no_half_of_a_report_and_the_flash_keeps_it);
    HAC_RUN(a_copy_that_fails_as_it_is_closed_is_none);
    HAC_RUN(a_card_pulled_out_before_the_copy_changes_nothing);
    HAC_RUN(what_is_no_whole_dump_is_cleared_and_not_copied);
    HAC_RUN(a_board_without_the_partition_says_so_once);
    HAC_RUN(a_flash_that_cannot_be_read_is_an_error_and_no_absence);
    HAC_RUN(a_flash_that_lets_go_in_the_middle_leaves_no_file);
    HAC_RUN(the_next_crash_of_a_day_gets_a_file_of_its_own);
    HAC_RUN(a_build_whose_hash_is_all_digits_has_a_name_too);
    HAC_RUN(a_dump_that_does_not_name_its_build_is_copied_all_the_same);
    HAC_RUN(without_a_wall_clock_a_report_has_no_day);
    HAC_RUN(a_build_that_crashes_at_every_boot_does_not_fill_the_card);
    HAC_RUN(a_flash_that_cannot_be_cleared_is_copied_from_once_a_boot);
    HAC_RUN(a_mount_before_the_clearing_copies_nothing_twice);
    return hac_test_summary();
}
