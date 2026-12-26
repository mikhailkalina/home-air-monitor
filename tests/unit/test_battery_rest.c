// SPDX-License-Identifier: Apache-2.0
//
// apps/firmware_esp32/main/battery_rest.c, compiled from where the firmware compiles it: when
// the board sleeps, how, and in which order it lays itself down. The core and the board are
// stood in for here.

#include "battery_rest.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "fake_clock.h"
#include "hac_test.h"

#define LAYING_DOWN_MS 700u
#define FIVE_MINUTES_MS 300000u

static fake_clock_t g_clock;
static battery_rest_t g_rest;

// What the core and the board answer, and what they were asked, in order.
static struct {
    app_sleep_t core;
    uint64_t core_wake_ms;
    bool kept_awake;
    bool light_ok;
    uint32_t oversleeps_ms;
    bool button_held;

    char asked[16];
    uint64_t deep_ms;
    bool button_wakes;
    uint32_t light_ms;
    uint32_t usb_came;
} g_b;

static uint32_t g_errors;

// In RTC memory on the board: what the last sleep left.
static bool g_button_was_held;

static void note(char what)
{
    const size_t n = strlen(g_b.asked);
    if (n + 1u < sizeof(g_b.asked)) {
        g_b.asked[n] = what;
    }
}

static app_sleep_t prepare_core(void *ctx, uint64_t *wake_ms)
{
    (void)ctx;
    note('c');
    if (g_b.core == APP_SLEEP_READY) {
        *wake_ms = g_b.core_wake_ms;
    }
    return g_b.core;
}

static bool kept_awake(void *ctx)
{
    (void)ctx;
    return g_b.kept_awake;
}

static void lay_down(void *ctx)
{
    (void)ctx;
    note('l');
    g_clock.now_ms += LAYING_DOWN_MS;
}

static bool button_held(void *ctx)
{
    (void)ctx;
    return g_b.button_held;
}

static void deep_sleep(void *ctx, uint64_t ms, bool button_wakes)
{
    (void)ctx;
    note('d');
    g_b.deep_ms = ms;
    g_b.button_wakes = button_wakes;
}

static bool light_sleep(void *ctx, uint32_t ms)
{
    (void)ctx;
    note('s');
    g_b.light_ms = ms;
    if (g_b.light_ok) {
        g_clock.now_ms += ms + g_b.oversleeps_ms;
    }
    return g_b.light_ok;
}

static void usb_came(void *ctx)
{
    (void)ctx;
    g_b.usb_came++;
}

static void count_errors(const port_log_t *self, log_level_t level, const char *tag,
                         const char *msg, const log_field_t *fields, size_t count)
{
    (void)self;
    (void)tag;
    (void)msg;
    (void)fields;
    (void)count;
    g_errors += (level == LOG_LEVEL_ERROR) ? 1u : 0u;
}

static const port_log_t g_log = {.write = count_errors};

// A boot whose core says `core`: a lean wake, or one with everything set up.
static void boot(app_sleep_t core, bool lean, uint64_t awake_until_ms)
{
    fake_clock_init(&g_clock);
    g_clock.now_ms = 1000u;
    g_errors = 0u;
    memset(&g_b, 0, sizeof(g_b));
    g_b.core = core;
    g_b.core_wake_ms = g_clock.now_ms + FIVE_MINUTES_MS;
    g_b.light_ok = true;
    const battery_rest_deps_t deps = {
        .clock = fake_clock_port(&g_clock),
        .log = &g_log,
        .prepare_core = prepare_core,
        .kept_awake = kept_awake,
        .lay_down = lay_down,
        .button_held = button_held,
        .deep_sleep = deep_sleep,
        .light_sleep = light_sleep,
        .usb_came = usb_came,
        .lean = lean,
        .button_was_held = &g_button_was_held,
        .awake_until_ms = awake_until_ms,
    };
    battery_rest_init(&g_rest, &deps);
}

// The laying down takes its time, and the wake comes when the core wanted it.
static void a_ready_core_sleeps_until_its_wake_once_all_is_laid_down(void)
{
    boot(APP_SLEEP_READY, false, 0u);
    (void)battery_rest(&g_rest, 10000u);
    HAC_CHECK(strcmp(g_b.asked, "cld") == 0);
    HAC_CHECK_EQ_U64(g_b.deep_ms, FIVE_MINUTES_MS - LAYING_DOWN_MS);
}

static void a_wake_gone_by_meanwhile_is_a_sleep_all_the_same(void)
{
    boot(APP_SLEEP_READY, false, 0u);
    g_b.core_wake_ms = g_clock.now_ms + LAYING_DOWN_MS / 2u;
    (void)battery_rest(&g_rest, 10000u);
    HAC_CHECK_EQ_U64(g_b.deep_ms, 1u);
}

static void an_empty_cell_sleeps_without_a_timer(void)
{
    boot(APP_SLEEP_READY, false, 0u);
    g_b.core_wake_ms = APP_CORE_NO_DEADLINE;
    (void)battery_rest(&g_rest, 10000u);
    HAC_CHECK(strcmp(g_b.asked, "cld") == 0);
    HAC_CHECK(g_b.deep_ms == BATTERY_REST_NO_TIMER);
}

// A core that has said yes is not to be stepped again, so it is not asked for nothing.
static void the_core_is_not_asked_while_the_board_stays_awake(void)
{
    boot(APP_SLEEP_READY, false, 0u);
    g_b.kept_awake = true;
    HAC_CHECK_EQ_INT(battery_rest(&g_rest, 5000u), 5000u);
    HAC_CHECK(strcmp(g_b.asked, "") == 0);
    g_b.kept_awake = false;
    (void)battery_rest(&g_rest, 5000u);
    HAC_CHECK(strcmp(g_b.asked, "cld") == 0);
}

static void the_buttons_minute_is_awake_to_its_end(void)
{
    boot(APP_SLEEP_READY, false, 1000u + BATTERY_REST_BUTTON_MS);
    g_clock.now_ms = 1000u + BATTERY_REST_BUTTON_MS - 1u;
    (void)battery_rest(&g_rest, 5000u);
    HAC_CHECK(strcmp(g_b.asked, "") == 0);
    g_clock.now_ms++;
    (void)battery_rest(&g_rest, 5000u);
    HAC_CHECK(strcmp(g_b.asked, "cld") == 0);
}

static void only_the_button_keeps_awake_and_not_on_an_empty_cell(void)
{
    const uint64_t now = 5000u;
    HAC_CHECK_EQ_U64(battery_rest_awake_until(true, POWER_MODE_BATTERY, now),
                     now + BATTERY_REST_BUTTON_MS);
    HAC_CHECK_EQ_U64(battery_rest_awake_until(true, POWER_MODE_LOW, now),
                     now + BATTERY_REST_BUTTON_MS);
    HAC_CHECK_EQ_U64(battery_rest_awake_until(true, POWER_MODE_CRITICAL, now), 0u);
    HAC_CHECK_EQ_U64(battery_rest_awake_until(false, POWER_MODE_BATTERY, now), 0u);
}

static void a_core_that_is_not_ready_is_waited_for(void)
{
    static const app_sleep_t not_ready[] = {
        APP_SLEEP_NO_ROOM, APP_SLEEP_ON_USB,   APP_SLEEP_NETWORK,
        APP_SLEEP_SCREEN,  APP_SLEEP_TOO_SOON, APP_SLEEP_MEASURING,
    };
    for (size_t i = 0u; i < sizeof(not_ready) / sizeof(not_ready[0]); ++i) {
        boot(not_ready[i], false, 0u);
        HAC_CHECK_EQ_INT(battery_rest(&g_rest, 5000u), 5000u);
        HAC_CHECK(strcmp(g_b.asked, "c") == 0);
        HAC_CHECK_EQ_INT(g_errors, 0);
    }
}

static void a_lean_wake_waits_for_its_sensors_in_light_sleep(void)
{
    boot(APP_SLEEP_MEASURING, true, 0u);
    HAC_CHECK_EQ_INT(battery_rest(&g_rest, 5000u), 0u);
    HAC_CHECK(strcmp(g_b.asked, "cs") == 0);
    HAC_CHECK_EQ_INT(g_b.light_ms, 5000);
    g_b.oversleeps_ms = 3u;
    HAC_CHECK_EQ_INT(battery_rest(&g_rest, 5000u), 0u);
    HAC_CHECK(strcmp(g_b.asked, "cscs") == 0);

    // Too short to be worth it, and refused: waited awake.
    HAC_CHECK_EQ_INT(battery_rest(&g_rest, BATTERY_REST_SHORTEST_LIGHT_MS - 1u),
                     BATTERY_REST_SHORTEST_LIGHT_MS - 1u);
    HAC_CHECK(strcmp(g_b.asked, "cscsc") == 0);
    g_b.light_ok = false;
    HAC_CHECK_EQ_INT(battery_rest(&g_rest, 5000u), 5000u);
    HAC_CHECK(strcmp(g_b.asked, "cscsccs") == 0);
}

// The core wants a step at once, and the light sleep would come before it.
static void a_sign_to_be_taken_off_is_not_waited_for(void)
{
    boot(APP_SLEEP_TOUCH_SHOWN, true, 0u);
    HAC_CHECK_EQ_INT(battery_rest(&g_rest, 5000u), 0u);
    HAC_CHECK(strcmp(g_b.asked, "c") == 0);
    HAC_CHECK_EQ_INT(g_errors, 0);
}

static void usb_in_a_lean_wake_is_told(void)
{
    boot(APP_SLEEP_ON_USB, true, 0u);
    (void)battery_rest(&g_rest, 5000u);
    HAC_CHECK_EQ_INT(g_b.usb_came, 1);
    boot(APP_SLEEP_TOO_SOON, true, 0u);
    (void)battery_rest(&g_rest, 5000u);
    HAC_CHECK_EQ_INT(g_b.usb_came, 0);
    // A boot that has everything goes on with it.
    boot(APP_SLEEP_ON_USB, false, 0u);
    (void)battery_rest(&g_rest, 5000u);
    HAC_CHECK_EQ_INT(g_b.usb_came, 0);
}

// Whether the sleep a boot goes into now ends at the button.
static bool ends_at_the_button(bool lean, bool held)
{
    boot(APP_SLEEP_READY, lean, 0u);
    g_b.button_held = held;
    (void)battery_rest(&g_rest, 5000u);
    HAC_CHECK(strncmp(g_b.asked, "cld", 3u) == 0);  // which on the board returns nowhere
    return g_b.button_wakes;
}

// A lean wake cannot answer a press; the boot that ends its sleep at once can.
static void a_press_during_a_lean_wake_is_answered(void)
{
    g_button_was_held = false;
    HAC_CHECK(ends_at_the_button(true, false));
    HAC_CHECK(ends_at_the_button(true, true));
}

// Held on, or with something lying on it, the button has had its answer: otherwise it would
// end each sleep at once, a whole boot and a minute awake every time.
static void a_button_held_on_has_one_answer(void)
{
    g_button_was_held = false;
    HAC_CHECK(ends_at_the_button(true, true));    // the lean wake
    HAC_CHECK(!ends_at_the_button(false, true));  // the button's own boot, after its minute
    HAC_CHECK(!ends_at_the_button(true, true));
    HAC_CHECK(!ends_at_the_button(true, true));
    HAC_CHECK(ends_at_the_button(true, false));  // let go
    HAC_CHECK(ends_at_the_button(true, true));   // and pressed anew
}

static void a_state_that_cannot_be_stored_is_said_once(void)
{
    boot(APP_SLEEP_NOT_STORED, false, 0u);
    for (unsigned i = 0u; i < 3u; ++i) {
        HAC_CHECK_EQ_INT(battery_rest(&g_rest, 5000u), 5000u);
    }
    HAC_CHECK(strcmp(g_b.asked, "ccc") == 0);
    HAC_CHECK_EQ_INT(g_errors, 1);
}

int main(void)
{
    HAC_RUN(a_ready_core_sleeps_until_its_wake_once_all_is_laid_down);
    HAC_RUN(a_wake_gone_by_meanwhile_is_a_sleep_all_the_same);
    HAC_RUN(an_empty_cell_sleeps_without_a_timer);
    HAC_RUN(the_core_is_not_asked_while_the_board_stays_awake);
    HAC_RUN(the_buttons_minute_is_awake_to_its_end);
    HAC_RUN(only_the_button_keeps_awake_and_not_on_an_empty_cell);
    HAC_RUN(a_core_that_is_not_ready_is_waited_for);
    HAC_RUN(a_lean_wake_waits_for_its_sensors_in_light_sleep);
    HAC_RUN(a_sign_to_be_taken_off_is_not_waited_for);
    HAC_RUN(usb_in_a_lean_wake_is_told);
    HAC_RUN(a_press_during_a_lean_wake_is_answered);
    HAC_RUN(a_button_held_on_has_one_answer);
    HAC_RUN(a_state_that_cannot_be_stored_is_said_once);
    return hac_test_summary();
}
