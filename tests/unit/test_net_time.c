// SPDX-License-Identifier: Apache-2.0
//
// Time from the network, apps/firmware_esp32/main/net_time.c
// (docs/adr/0023-wall-clock-and-the-time-of-the-last-update.md), compiled from
// where the firmware compiles it, with rtc_sync.c and the board's port_log
// under it and the PCF8563 model on the fake bus. The test plays the rest of the
// board: ESP-IDF's event task with the address, lwIP's with the server's answers,
// the console's, and the event loop, asleep from one deadline to the next.
//
// How the RTC is measured and set is test_rtc_sync.c's. Here it is who does
// what: what the other tasks leave to the loop and never do themselves, which
// times are believed, and what each outcome leaves in the log, in what `time`
// prints and in the RTC's health. The lines are compared whole: months of drift
// are read out of the card's log by these names.

#include "net_time.h"

#include <string.h>
#include <sys/time.h>

#include "adp_clock.h"
#include "adp_clock_virtual.h"
#include "adp_i2c_fake.h"
#include "adp_log.h"
#include "board_rtc_int.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_sntp.h"
#include "fake_clock.h"
#include "fake_rtos.h"
#include "hac_test.h"
#include "i2c_models/pcf8563_model.h"
#include "pcf8563.h"
#include "wall_clock.h"

#define RTC_ADDR 0x51u
#define SERVER "pool.ntp.org"

// 2026-10-25T01:00:00Z, the network's time at the boot.
#define BOOT_UTC_MS 1792890000000ull

#define HOUR_MS 3600000u
#define SYNC_MS 200000u  // two of the RTC's minutes and more

// The event loop's wait: a scheduler tick at least, and ten seconds at most
// (docs/adr/0045-a-hung-firmware-restarts.md).
#define LOOP_TICK_MS 10u
#define LOOP_WAIT_MAX_MS 10000u

// --- the board ---------------------------------------------------------------------

static struct {
    adp_clock_virtual_t clock;  // its wall time is the system time
    adp_i2c_fake_t bus;
    pcf8563_model_t chip;
    board_rtc_int_edge_t edge;
    bool interrupting;
    bool answer_in_a_step;  // the server's next answer comes in the middle of one
} g_board;

static uint64_t now_ms(void)
{
    return g_board.clock.now_ms;
}

static uint64_t utc_ms(void)
{
    return BOOT_UTC_MS + now_ms();
}

static void on_int(void *ctx, uint64_t at_us)
{
    (void)ctx;
    if (g_board.interrupting) {
        g_board.edge.count++;
        g_board.edge.at_ms = at_us / 1000u;
    }
}

hal_status_t board_rtc_int_start(const port_log_t *log)
{
    (void)log;
    g_board.interrupting = true;
    return HAL_OK;
}

static void answer(uint64_t server_ms);

void board_rtc_int_edge(board_rtc_int_edge_t *out)
{
    *out = g_board.edge;
    if (g_board.answer_in_a_step) {
        g_board.answer_in_a_step = false;
        answer(utc_ms());
    }
}

bool board_rtc_int_low(void)
{
    return g_board.chip.int_low;
}

// Named by the linker (--wrap, tests/CMakeLists.txt): the PC's own time is
// neither read nor set.
int __wrap_gettimeofday(struct timeval *tv, void *tz);
int __wrap_settimeofday(const struct timeval *tv, const struct timezone *tz);

// From the epoch at a power-on, as ESP-IDF's, until something sets it.
int __wrap_gettimeofday(struct timeval *tv, void *tz)
{
    (void)tz;
    const port_clock_t *clock = adp_clock_virtual_port(&g_board.clock);
    const uint64_t wall = clock->wall_ms(clock);
    const uint64_t ms = (wall != 0u) ? wall : now_ms();
    tv->tv_sec = (time_t)(ms / 1000u);
    tv->tv_usec = (suseconds_t)(ms % 1000u * 1000u);
    return 0;
}

int __wrap_settimeofday(const struct timeval *tv, const struct timezone *tz)
{
    (void)tz;
    adp_clock_virtual_set_wall(&g_board.clock,
                               (uint64_t)tv->tv_sec * 1000u + (uint64_t)tv->tv_usec / 1000u);
    return 0;
}

static uint64_t system_ms(void)
{
    const port_clock_t *clock = adp_clock_virtual_port(&g_board.clock);
    return clock->wall_ms(clock);
}

// --- whose turn it is ----------------------------------------------------------------
//
// The bus and the log can wait, so they are the event loop's alone; and nothing
// is called with the lock held, under which a board's interrupts are off.

static bool g_loops_turn;
static uint32_t g_woken;
static uint32_t g_transfers_before;
static uint32_t g_woken_before;
static adp_log_t g_adp_log;

static net_time_status_t status(void)
{
    net_time_status_t st;
    net_time_status(&st);  // held already, the fake spinlock ends the test
    return st;
}

static uint32_t transfers(void)
{
    return g_board.chip.stats.reads + g_board.chip.stats.writes;
}

static void another_task_begins(void)
{
    g_loops_turn = false;
    g_transfers_before = transfers();
    g_woken_before = g_woken;
}

static void another_task_ends(void)
{
    g_loops_turn = true;
    HAC_CHECK_EQ_U64(transfers(), g_transfers_before);
    HAC_CHECK_EQ_U64(g_woken, g_woken_before + 1u);
}

static void wake(void)
{
    (void)status();
    g_woken++;
}

static void log_write(const port_log_t *self, log_level_t level, const char *tag, const char *msg,
                      const log_field_t *fields, size_t field_count)
{
    (void)self;
    HAC_CHECK(g_loops_turn);
    (void)status();
    port_log_write(adp_log_port(&g_adp_log), level, tag, msg, fields, field_count);
}

static const port_log_t LOG = {.write = log_write};

// --- ESP-IDF ---------------------------------------------------------------------------

static struct {
    esp_err_t register_err;
    esp_event_handler_t on_got_ip;
    void *on_got_ip_arg;
    esp_err_t start_err;
    uint32_t starts;
    uint32_t interval_ms;
    uint32_t completed;
} g_idf;

esp_event_base_t const IP_EVENT = "IP_EVENT";

esp_err_t esp_event_handler_instance_register(esp_event_base_t event_base, int32_t event_id,
                                              esp_event_handler_t event_handler,
                                              void *event_handler_arg,
                                              esp_event_handler_instance_t *instance)
{
    (void)instance;
    HAC_CHECK(event_base == IP_EVENT);
    HAC_CHECK_EQ_INT(event_id, IP_EVENT_STA_GOT_IP);
    g_idf.on_got_ip = event_handler;
    g_idf.on_got_ip_arg = event_handler_arg;
    return g_idf.register_err;
}

void esp_sntp_set_sync_interval(uint32_t interval_ms)
{
    g_idf.interval_ms = interval_ms;
}

esp_err_t esp_netif_sntp_init(const esp_sntp_config_t *config)
{
    HAC_CHECK(g_loops_turn);
    HAC_CHECK_EQ_U64(g_idf.interval_ms, HOUR_MS);
    HAC_CHECK(config->start);
    HAC_CHECK(!config->wait_for_sync);
    HAC_CHECK_EQ_U64(config->num_of_servers, 1u);
    HAC_CHECK(strcmp(config->servers[0], SERVER) == 0);
    g_idf.starts++;
    return g_idf.start_err;
}

void sntp_set_sync_status(sntp_sync_status_t sync_status)
{
    HAC_CHECK_EQ_INT(sync_status, SNTP_SYNC_STATUS_COMPLETED);
    g_idf.completed++;
}

// The station has an address: on ESP-IDF's event task.
static void address(void)
{
    another_task_begins();
    g_idf.on_got_ip(g_idf.on_got_ip_arg, IP_EVENT, IP_EVENT_STA_GOT_IP, NULL);
    another_task_ends();
}

// The server says it is `server_ms`: on lwIP's task.
static void answer(uint64_t server_ms)
{
    struct timeval tv = {
        .tv_sec = (time_t)(server_ms / 1000u),
        .tv_usec = (suseconds_t)(server_ms % 1000u * 1000u),
    };
    another_task_begins();
    sntp_sync_time(&tv);
    another_task_ends();
}

// --- the composition and its event loop --------------------------------------------------

static wall_clock_source_t g_source;
static wall_clock_rtc_health_t g_rtc_health;
static uint32_t g_loop_late_ms;  // every wake this much after its deadline

// A board up to net_time_init(): an RTC `rtc_minus_utc_ms` from the network's
// time, and the system time set from it.
static void boot(int64_t rtc_minus_utc_ms)
{
    memset(&g_board, 0, sizeof(g_board));
    memset(&g_idf, 0, sizeof(g_idf));
    memset(&g_rtc_health, 0, sizeof(g_rtc_health));
    g_loops_turn = true;
    g_woken = 0u;
    g_loop_late_ms = 0u;

    adp_clock_virtual_init(&g_board.clock, 1.0);
    adp_i2c_fake_init(&g_board.bus, &g_board.clock);
    const uint64_t rtc_ms = (uint64_t)((int64_t)BOOT_UTC_MS + rtc_minus_utc_ms);
    const uint32_t to_next_second_ms = (uint32_t)((1000u - rtc_ms % 1000u) % 1000u);
    pcf8563_model_init(&g_board.chip, 0u, to_next_second_ms * 1000u);
    pcf8563_model_on_int(&g_board.chip, on_int, NULL);
    (void)adp_i2c_fake_attach(&g_board.bus, RTC_ADDR, pcf8563_model_port(&g_board.chip));
    // A running clock's second is set and its phase stays.
    HAC_CHECK_EQ_INT(wall_clock_write_rtc(adp_i2c_fake_port(&g_board.bus), RTC_ADDR, rtc_ms),
                     HAL_OK);
    adp_clock_virtual_set_wall(&g_board.clock, rtc_ms);
    g_source = WALL_CLOCK_SOURCE_RTC;
    fake_esp_log_keep();
}

static hal_status_t start_with(wall_clock_rtc_health_t *rtc_health)
{
    const net_time_config_t cfg = {
        .bus = adp_i2c_fake_port(&g_board.bus),
        .rtc_address = RTC_ADDR,
        .clock = adp_clock_virtual_port(&g_board.clock),
        .log = &LOG,
        .wall_source = &g_source,
        .rtc_health = rtc_health,
        .server = SERVER,
        .wake = wake,
    };
    return net_time_init(&cfg);
}

static uint64_t step(void)
{
    pcf8563_model_advance(&g_board.chip, now_ms());  // INT falls at the tick
    return net_time_step(NULL, now_ms());
}

// The event loop's wait after a step that is next due at `due`.
static uint64_t wait_ms(uint64_t due)
{
    const uint64_t wait = (due > now_ms()) ? due - now_ms() : 0u;
    if (wait > LOOP_WAIT_MAX_MS) {
        return LOOP_WAIT_MAX_MS;
    }
    return (wait > LOOP_TICK_MS) ? wait : LOOP_TICK_MS;
}

static void run(uint64_t for_ms)
{
    const uint64_t until = now_ms() + for_ms;
    while (now_ms() < until) {
        const uint64_t next = now_ms() + wait_ms(step()) + g_loop_late_ms;
        adp_clock_virtual_advance(&g_board.clock, ((next < until) ? next : until) - now_ms());
    }
}

#define WAITING                                                                                \
    "I net_time: waiting for the network's first address server=pool.ntp.org interval_s=3600 " \
    "rtc_alarm_off=0\n"
#define STARTED "I net_time: sntp started server=pool.ntp.org interval_s=3600 esp_err=0\n"

// A board on the network, SNTP asking.
static void boot_and_connect(int64_t rtc_minus_utc_ms)
{
    boot(rtc_minus_utc_ms);
    HAC_CHECK_EQ_INT(start_with(&g_rtc_health), HAL_OK);
    address();
    HAC_CHECK_EQ_U64(step(), RTC_SYNC_NO_DEADLINE);
    fake_esp_log_expect(WAITING STARTED);
}

// --- SNTP going ----------------------------------------------------------------------------

// An image without a network never sets it up; its console asks all the same.
static void before_its_init_there_is_nothing(void)
{
    g_board.chip.int_low = true;  // as a pin nobody has set up reads
    HAC_CHECK(!status().started);
    HAC_CHECK(!status().int_low);
    HAC_CHECK(!net_time_busy());
    net_time_forget_rtc_mark();
    HAC_CHECK_EQ_U64(g_woken, 0u);
}

static void the_loop_starts_sntp_at_the_first_address(void)
{
    boot(0);
    HAC_CHECK_EQ_INT(start_with(&g_rtc_health), HAL_OK);
    HAC_CHECK_EQ_U64(status().first_tick_ms, 508u);  // the datasheet's
    HAC_CHECK_EQ_U64(step(), RTC_SYNC_NO_DEADLINE);
    fake_esp_log_expect(WAITING);
    HAC_CHECK(status().started);
    HAC_CHECK(strcmp(status().server, SERVER) == 0);

    address();
    HAC_CHECK_EQ_U64(g_idf.starts, 0u);
    HAC_CHECK(!status().sntp_running);
    (void)step();
    HAC_CHECK_EQ_U64(g_idf.starts, 1u);
    HAC_CHECK(status().sntp_running);
    fake_esp_log_expect(STARTED);

    address();  // the link lost and found again
    (void)step();
    HAC_CHECK_EQ_U64(g_idf.starts, 1u);
    fake_esp_log_expect("");
}

static void a_start_that_failed_is_tried_at_the_next_address(void)
{
    boot(0);
    HAC_CHECK_EQ_INT(start_with(&g_rtc_health), HAL_OK);
    g_idf.start_err = ESP_ERR_NO_MEM;
    address();
    run(HOUR_MS);
    HAC_CHECK_EQ_U64(g_idf.starts, 1u);
    HAC_CHECK(!status().sntp_running);
    HAC_CHECK_EQ_INT(status().sntp_err, ESP_ERR_NO_MEM);
    fake_esp_log_expect(WAITING "E net_time: sntp not started: no time from the network "
                                "server=pool.ntp.org interval_s=3600 esp_err=257\n");

    g_idf.start_err = ESP_OK;
    address();
    (void)step();
    HAC_CHECK(status().sntp_running);
    HAC_CHECK_EQ_INT(status().sntp_err, ESP_OK);
    fake_esp_log_expect(STARTED);
}

static void with_no_address_to_wait_for_nothing_runs(void)
{
    boot(0);
    g_idf.register_err = ESP_FAIL;
    HAC_CHECK_EQ_INT(start_with(&g_rtc_health), HAL_ERR_IO);
    fake_esp_log_expect("E net_time: cannot wait for an address: no time from the network "
                        "esp_err=-1\n");
    HAC_CHECK(!status().started);
    HAC_CHECK_EQ_U64(step(), RTC_SYNC_NO_DEADLINE);
    net_time_forget_rtc_mark();  // the console's time_set, in such a boot
    HAC_CHECK_EQ_U64(g_woken, 0u);
    fake_esp_log_expect("");
}

// --- the server's answer ---------------------------------------------------------------------

static void an_answer_sets_the_system_time_there_and_then(void)
{
    boot_and_connect(-12918);
    adp_clock_virtual_advance(&g_board.clock, 4321u);
    answer(utc_ms());
    HAC_CHECK_EQ_U64(system_ms(), utc_ms());
    HAC_CHECK_EQ_U64(g_idf.completed, 1u);
    HAC_CHECK_EQ_INT(g_source, WALL_CLOCK_SOURCE_RTC);  // the rest is the loop's

    HAC_CHECK(step() != RTC_SYNC_NO_DEADLINE);
    HAC_CHECK_EQ_INT(g_source, WALL_CLOCK_SOURCE_SNTP);
    fake_esp_log_expect("I net_time: synced utc=2026-10-25T01:00:04.321Z "
                        "system_minus_sntp_ms=-12918 source_was=rtc syncs=1\n");
    const net_time_status_t st = status();
    HAC_CHECK_EQ_U64(st.syncs, 1u);
    HAC_CHECK_EQ_U64(st.last_sync_ms, now_ms());
    HAC_CHECK_EQ_U64(st.last_sync_utc_ms, utc_ms());
    HAC_CHECK(st.step_known);
    HAC_CHECK_EQ_INT(st.system_minus_sntp_ms, -12918);
    HAC_CHECK_EQ_INT(st.phase, RTC_SYNC_WAIT_BEFORE);
}

// A power-on whose RTC had no time either: ESP-IDF's system time counts from
// the epoch then, and is nothing to be off from.
static void the_first_time_of_all_is_no_step(void)
{
    boot_and_connect(0);
    g_board.clock.wall_synced = false;
    g_source = WALL_CLOCK_SOURCE_NONE;
    adp_clock_virtual_advance(&g_board.clock, 4321u);
    answer(utc_ms());
    (void)step();
    HAC_CHECK_EQ_U64(system_ms(), utc_ms());
    HAC_CHECK(!status().step_known);
    fake_esp_log_expect("I net_time: synced utc=2026-10-25T01:00:04.321Z "
                        "system_minus_sntp_ms=none source_was=none syncs=1\n");
}

static void a_time_no_clock_here_can_have_is_refused(void)
{
    boot_and_connect(0);
    const uint64_t was = system_ms();
    answer(ADP_CLOCK_WALL_EARLIEST_MS - 1u);
    (void)step();
    (void)step();
    answer(WALL_CLOCK_LATEST_MS);
    HAC_CHECK_EQ_U64(step(), RTC_SYNC_NO_DEADLINE);
    HAC_CHECK_EQ_U64(system_ms(), was);
    HAC_CHECK_EQ_U64(g_idf.completed, 0u);
    HAC_CHECK_EQ_INT(g_source, WALL_CLOCK_SOURCE_RTC);
    HAC_CHECK_EQ_U64(status().refused, 2u);
    HAC_CHECK_EQ_U64(status().syncs, 0u);
    fake_esp_log_expect("W net_time: time refused: before 2026 or from 2100 on, nothing set "
                        "server_unix_s=1767225599 refused=1\n"
                        "W net_time: time refused: before 2026 or from 2100 on, nothing set "
                        "server_unix_s=4102444800 refused=2\n");

    answer(ADP_CLOCK_WALL_EARLIEST_MS);
    HAC_CHECK_EQ_U64(system_ms(), ADP_CLOCK_WALL_EARLIEST_MS);
}

// lwIP's task runs whenever it likes, the loop's step half done or not.
static void an_answer_during_a_step_waits_for_the_next(void)
{
    boot_and_connect(0);
    answer(utc_ms());
    g_board.answer_in_a_step = true;
    (void)step();
    HAC_CHECK_EQ_U64(status().syncs, 1u);
    (void)step();
    HAC_CHECK_EQ_U64(status().syncs, 2u);
    (void)step();
    HAC_CHECK_EQ_U64(status().syncs, 2u);
}

// --- the RTC after it ----------------------------------------------------------------------------

// An answer, and what the loop makes of it in `for_ms`: the lines after "synced"
// are kept.
static void sync_and_run(uint64_t for_ms)
{
    answer(utc_ms());
    (void)step();
    fake_esp_log_keep();
    run(for_ms);
}

static bool alarm_armed(void)
{
    return (g_board.chip.regs[1] & 0x02u) != 0u;  // AIE
}

static void the_rtc_is_measured_and_set(void)
{
    boot_and_connect(-12918);
    sync_and_run(SYNC_MS);
    fake_esp_log_expect("I net_time: rtc against sntp rtc_minus_sntp_ms=-12918 "
                        "uncertainty_ms=2 since_write_s=- drift_ppm=- "
                        "drift_uncertainty_ppm=-\n"
                        "I net_time: rtc written utc=2026-10-25T01:00:16.000Z "
                        "first_tick_ms=508 start_late_ms=0 stopped_ms=30 "
                        "rearms=0 start_window_ms=0\n"
                        "I net_time: rtc landed residual_ms=1 uncertainty_ms=2 "
                        "first_tick_ms=507 learned=true\n");
    const net_time_status_t st = status();
    HAC_CHECK_EQ_INT(st.phase, RTC_SYNC_IDLE);
    HAC_CHECK_EQ_U64(st.int_edges, 2u);
    HAC_CHECK(st.offset_known);
    HAC_CHECK_EQ_INT(st.rtc_minus_sntp_ms, -12918);
    HAC_CHECK_EQ_U64(st.offset_uncertainty_ms, 2u);
    HAC_CHECK(!st.drift_known);
    HAC_CHECK_EQ_U64(st.writes, 1u);
    HAC_CHECK_EQ_U64(st.write_failures, 0u);
    HAC_CHECK(st.landed_known);
    HAC_CHECK_EQ_INT(st.residual_ms, 1);
    HAC_CHECK_EQ_U64(st.first_tick_ms, 507u);
    HAC_CHECK(st.first_tick_learned);
    HAC_CHECK_EQ_INT(wall_clock_health_condition(&g_rtc_health), WALL_CLOCK_RTC_HOLDS_TIME);
    HAC_CHECK_EQ_U64(g_rtc_health.failures, 0u);
}

// What a deep sleep waits for: while the alarm is armed, nobody else would let INT go.
static void it_is_busy_until_the_rtc_has_landed(void)
{
    boot_and_connect(-12918);
    HAC_CHECK(!net_time_busy());
    answer(utc_ms());
    (void)step();
    const uint64_t since = now_ms();
    HAC_CHECK(alarm_armed());
    while (net_time_busy() && now_ms() < since + HOUR_MS) {
        run(LOOP_TICK_MS);
    }
    HAC_CHECK_EQ_U64(status().writes, 1u);
    HAC_CHECK_EQ_INT(status().phase, RTC_SYNC_IDLE);
    HAC_CHECK(status().landed_known);
    HAC_CHECK(!alarm_armed());
    HAC_CHECK(now_ms() < since + SYNC_MS);
}

// The board's own chip: 21 ppm slow, its first tick a second after a start.
static void an_hour_later_there_is_a_drift(void)
{
    boot_and_connect(-12918);
    g_board.chip.ppm = -21;
    g_board.chip.first_tick_after_start_us = 1000000u;
    sync_and_run(HOUR_MS);
    HAC_CHECK_EQ_INT(status().residual_ms, -492);
    sync_and_run(SYNC_MS);
    fake_esp_log_expect("I net_time: rtc against sntp rtc_minus_sntp_ms=-568 "
                        "uncertainty_ms=2 since_write_s=3600 drift_ppm=-21.111 "
                        "drift_uncertainty_ppm=1.111\n"
                        "I net_time: rtc written utc=2026-10-25T02:01:04.000Z "
                        "first_tick_ms=1000 start_late_ms=0 stopped_ms=30 "
                        "rearms=0 start_window_ms=0\n"
                        "I net_time: rtc landed residual_ms=-1 uncertainty_ms=2 "
                        "first_tick_ms=1001 learned=true\n");
    const net_time_status_t st = status();
    HAC_CHECK(st.drift_known);
    HAC_CHECK_EQ_F32(st.drift_ppm, -21.111f, 0.001f);
    HAC_CHECK_EQ_F32(st.drift_uncertainty_ppm, 1.111f, 0.001f);
}

// The loop held at every start's moment.
static void a_write_that_missed_its_moment_is_a_warning(void)
{
    boot_and_connect(0);
    g_loop_late_ms = 500u;
    sync_and_run(SYNC_MS);
    fake_esp_log_expect("I net_time: rtc against sntp rtc_minus_sntp_ms=0 "
                        "uncertainty_ms=2 since_write_s=- drift_ppm=- "
                        "drift_uncertainty_ppm=-\n"
                        "W net_time: rtc written late: its moment missed "
                        "utc=2026-10-25T01:01:06.000Z first_tick_ms=508 "
                        "start_late_ms=0 stopped_ms=3 rearms=3 start_window_ms=0\n"
                        "I net_time: rtc landed residual_ms=-472 uncertainty_ms=2 "
                        "first_tick_ms=507 learned=true\n");
    HAC_CHECK_EQ_U64(status().writes, 1u);
}

// INT no longer reaches the pin: what was known of the RTC is known no more.
static void without_an_edge_the_rtc_is_set_unmeasured(void)
{
    boot_and_connect(0);
    sync_and_run(HOUR_MS);
    sync_and_run(HOUR_MS);
    HAC_CHECK(status().offset_known && status().drift_known && status().landed_known);
    pcf8563_model_on_int(&g_board.chip, NULL, NULL);
    sync_and_run(SYNC_MS);
    fake_esp_log_expect("W net_time: rtc against sntp: nothing to compare "
                        "why=no INT edge\n"
                        "I net_time: rtc written utc=2026-10-25T03:01:04.000Z "
                        "first_tick_ms=507 start_late_ms=0 stopped_ms=30 "
                        "rearms=0 start_window_ms=0\n"
                        "W net_time: rtc landed: not seen why=no INT edge\n");
    const net_time_status_t st = status();
    HAC_CHECK(!st.offset_known);
    HAC_CHECK(!st.drift_known);
    HAC_CHECK(!st.landed_known);
    HAC_CHECK_EQ_U64(st.writes, 3u);
}

static void an_rtc_that_does_not_answer_costs_the_rtc_alone(void)
{
    boot(-12918);
    adp_i2c_fake_init(&g_board.bus, &g_board.clock);  // nothing on it
    HAC_CHECK_EQ_INT(start_with(&g_rtc_health), HAL_OK);
    fake_esp_log_expect("I net_time: waiting for the network's first address "
                        "server=pool.ntp.org interval_s=3600 rtc_alarm_off=3\n");
    address();
    (void)step();
    fake_esp_log_expect(STARTED);
    answer(utc_ms());
    run(SYNC_MS);
    fake_esp_log_expect("I net_time: synced utc=2026-10-25T01:00:00.000Z "
                        "system_minus_sntp_ms=-12918 source_was=rtc syncs=1\n"
                        "W net_time: rtc against sntp: nothing to compare "
                        "why=rtc: not answering\n"
                        "E net_time: rtc write failed why=rtc: not written status=3\n");
    HAC_CHECK_EQ_U64(system_ms(), utc_ms());
    HAC_CHECK_EQ_U64(status().writes, 0u);
    HAC_CHECK_EQ_U64(status().write_failures, 1u);
    HAC_CHECK_EQ_INT(wall_clock_health_condition(&g_rtc_health), WALL_CLOCK_RTC_NOT_ANSWERING);
    HAC_CHECK_EQ_U64(g_rtc_health.failures, 1u);
}

// The system time gone while the RTC's minute was waited for.
static void a_step_with_two_outcomes_tells_both(void)
{
    boot_and_connect(0);
    sync_and_run(LOOP_TICK_MS);
    g_board.clock.wall_synced = false;
    run(SYNC_MS);
    fake_esp_log_expect("W net_time: rtc against sntp: nothing to compare "
                        "why=no wall time\n"
                        "E net_time: rtc write failed why=no wall time status=4\n");
    HAC_CHECK_EQ_U64(status().write_failures, 1u);
}

static void the_rtcs_health_need_not_be_kept(void)
{
    boot(0);
    HAC_CHECK_EQ_INT(start_with(NULL), HAL_OK);
    address();
    (void)step();
    sync_and_run(HOUR_MS);
    HAC_CHECK_EQ_U64(status().writes, 1u);
    adp_i2c_fake_init(&g_board.bus, &g_board.clock);
    sync_and_run(SYNC_MS);
    HAC_CHECK_EQ_U64(status().write_failures, 1u);
}

// The console's time_set in the middle of the third hour's sync.
static void an_rtc_set_by_hand_ends_the_sync_and_the_mark(void)
{
    boot_and_connect(0);
    sync_and_run(HOUR_MS);
    sync_and_run(HOUR_MS);
    HAC_CHECK(status().drift_known);
    sync_and_run(LOOP_TICK_MS);
    HAC_CHECK_EQ_INT(status().phase, RTC_SYNC_WAIT_BEFORE);
    HAC_CHECK(alarm_armed());

    another_task_begins();
    net_time_forget_rtc_mark();
    another_task_ends();
    run(HOUR_MS);
    fake_esp_log_expect("");
    HAC_CHECK_EQ_INT(status().phase, RTC_SYNC_IDLE);
    HAC_CHECK(!alarm_armed());

    sync_and_run(SYNC_MS);
    fake_esp_log_expect("I net_time: rtc against sntp rtc_minus_sntp_ms=0 "
                        "uncertainty_ms=2 since_write_s=- drift_ppm=- "
                        "drift_uncertainty_ppm=-\n"
                        "I net_time: rtc written utc=2026-10-25T04:01:01.000Z "
                        "first_tick_ms=507 start_late_ms=0 stopped_ms=30 "
                        "rearms=0 start_window_ms=0\n"
                        "I net_time: rtc landed residual_ms=0 uncertainty_ms=2 "
                        "first_tick_ms=507 learned=true\n");
    HAC_CHECK(!status().drift_known);
}

static void an_alarm_a_reset_left_armed_is_taken_back(void)
{
    boot(0);
    HAC_CHECK_EQ_INT(pcf8563_alarm_at_minute(adp_i2c_fake_port(&g_board.bus), RTC_ADDR, 1u),
                     HAL_OK);
    adp_clock_virtual_advance(&g_board.clock, SYNC_MS);
    pcf8563_model_advance(&g_board.chip, now_ms());
    HAC_CHECK(g_board.chip.int_low);
    HAC_CHECK_EQ_INT(start_with(&g_rtc_health), HAL_OK);
    HAC_CHECK(!alarm_armed());
    HAC_CHECK(!status().int_low);
}

int main(void)
{
    static fake_clock_t idle;  // ESP-IDF's log asks for a time, and nothing compares it
    fake_clock_init(&idle);
    fake_rtos_start(&idle);
    adp_log_init(&g_adp_log);
    HAC_RUN(before_its_init_there_is_nothing);
    HAC_RUN(the_loop_starts_sntp_at_the_first_address);
    HAC_RUN(a_start_that_failed_is_tried_at_the_next_address);
    HAC_RUN(with_no_address_to_wait_for_nothing_runs);
    HAC_RUN(an_answer_sets_the_system_time_there_and_then);
    HAC_RUN(the_first_time_of_all_is_no_step);
    HAC_RUN(a_time_no_clock_here_can_have_is_refused);
    HAC_RUN(an_answer_during_a_step_waits_for_the_next);
    HAC_RUN(the_rtc_is_measured_and_set);
    HAC_RUN(it_is_busy_until_the_rtc_has_landed);
    HAC_RUN(an_hour_later_there_is_a_drift);
    HAC_RUN(a_write_that_missed_its_moment_is_a_warning);
    HAC_RUN(without_an_edge_the_rtc_is_set_unmeasured);
    HAC_RUN(an_rtc_that_does_not_answer_costs_the_rtc_alone);
    HAC_RUN(a_step_with_two_outcomes_tells_both);
    HAC_RUN(the_rtcs_health_need_not_be_kept);
    HAC_RUN(an_rtc_set_by_hand_ends_the_sync_and_the_mark);
    HAC_RUN(an_alarm_a_reset_left_armed_is_taken_back);
    fake_rtos_stop();
    return hac_test_summary();
}
