// SPDX-License-Identifier: Apache-2.0
//
// apps/firmware_esp32/main/redraw_hold.c, compiled on the host from where the
// firmware compiles it (see tests/CMakeLists.txt): a partial redraw waits for
// a sensor due within its window, and never past the window.

#include "redraw_hold.h"

#include <stdbool.h>
#include <stdint.h>

#include "hac_test.h"

#define MAX_MS 500u
#define T0 1000000u

static void a_sensor_due_inside_the_window_is_served_first(void)
{
    redraw_hold_t h = {0};
    HAC_CHECK(redraw_hold_step(&h, T0, T0 + 20u, MAX_MS));
    HAC_CHECK_EQ_U64(redraw_hold_until(&h, MAX_MS), T0 + MAX_MS);
    // Served; the next one is seconds away: the redraw goes, 30 ms held.
    HAC_CHECK(!redraw_hold_step(&h, T0 + 30u, T0 + 3020u, MAX_MS));
    HAC_CHECK_EQ_U64(redraw_hold_end(&h, T0 + 30u), 30u);
    HAC_CHECK_EQ_U64(redraw_hold_until(&h, MAX_MS), 0u);
}

// The event loop's ticks round a wait down, so it can wake before the
// deadline it waited for: the case that sent a redraw out 1-34 ms before
// BSEC's call. Nothing served, the redraw still waits.
static void a_wake_before_the_deadline_keeps_waiting(void)
{
    redraw_hold_t h = {0};
    HAC_CHECK(redraw_hold_step(&h, T0, T0 + 15u, MAX_MS));
    HAC_CHECK(redraw_hold_step(&h, T0 + 8u, T0 + 15u, MAX_MS));
    HAC_CHECK(redraw_hold_step(&h, T0 + 15u, T0 + 15u, MAX_MS));  // due now, not served yet
    HAC_CHECK(!redraw_hold_step(&h, T0 + 18u, T0 + 3015u, MAX_MS));
    HAC_CHECK_EQ_U64(redraw_hold_end(&h, T0 + 18u), 18u);
}

static void a_sensor_due_past_the_window_is_not_waited_for(void)
{
    redraw_hold_t h = {0};
    HAC_CHECK(!redraw_hold_step(&h, T0, T0 + MAX_MS + 1u, MAX_MS));
    HAC_CHECK_EQ_U64(redraw_hold_end(&h, T0), 0u);
    HAC_CHECK(!redraw_hold_step(&h, T0, UINT64_MAX, MAX_MS));  // no sensor at all
    HAC_CHECK(redraw_hold_step(&h, T0, T0 + MAX_MS, MAX_MS));  // the last moment counts
}

// BSEC's call, then its reading 230 ms later: both inside the window counted
// from when the redraw became due, or the second is left for after it.
static void a_second_sensor_shares_the_first_ones_window(void)
{
    redraw_hold_t h = {0};
    HAC_CHECK(redraw_hold_step(&h, T0, T0 + 200u, MAX_MS));
    HAC_CHECK(redraw_hold_step(&h, T0 + 205u, T0 + 430u, MAX_MS));
    HAC_CHECK(!redraw_hold_step(&h, T0 + 435u, T0 + 3200u, MAX_MS));
    HAC_CHECK_EQ_U64(redraw_hold_end(&h, T0 + 435u), 435u);

    HAC_CHECK(redraw_hold_step(&h, T0, T0 + 300u, MAX_MS));
    HAC_CHECK(!redraw_hold_step(&h, T0 + 305u, T0 + 530u, MAX_MS));
    HAC_CHECK_EQ_U64(redraw_hold_end(&h, T0 + 305u), 305u);
}

// A source that is always due -- failing, or never getting served -- cannot
// keep the screen from being redrawn.
static void a_sensor_always_due_holds_no_longer_than_the_window(void)
{
    redraw_hold_t h = {0};
    uint64_t now = T0;
    while (redraw_hold_step(&h, now, now + 5u, MAX_MS)) {
        now += 10u;
        if (now > T0 + 2u * MAX_MS) {
            break;  // it would never end: the check below says so
        }
    }
    HAC_CHECK_EQ_U64(redraw_hold_end(&h, now), MAX_MS);

    HAC_CHECK(redraw_hold_step(&h, T0, 0u, MAX_MS));  // overdue: the next pass serves it
    HAC_CHECK(!redraw_hold_step(&h, T0 + MAX_MS, 0u, MAX_MS));
}

static void each_redraw_has_a_window_of_its_own(void)
{
    redraw_hold_t h = {0};
    HAC_CHECK(redraw_hold_step(&h, T0, T0 + 100u, MAX_MS));
    (void)redraw_hold_end(&h, T0 + 105u);
    HAC_CHECK(redraw_hold_step(&h, T0 + 9000u, T0 + 9400u, MAX_MS));
    HAC_CHECK_EQ_U64(redraw_hold_until(&h, MAX_MS), T0 + 9000u + MAX_MS);
}

static void a_window_of_zero_never_holds(void)
{
    redraw_hold_t h = {0};
    HAC_CHECK(!redraw_hold_step(&h, T0, T0, 0u));
    HAC_CHECK(!redraw_hold_step(&h, T0, T0 + 1u, 0u));
    HAC_CHECK_EQ_U64(redraw_hold_end(&h, T0), 0u);
}

int main(void)
{
    HAC_RUN(a_sensor_due_inside_the_window_is_served_first);
    HAC_RUN(a_wake_before_the_deadline_keeps_waiting);
    HAC_RUN(a_sensor_due_past_the_window_is_not_waited_for);
    HAC_RUN(a_second_sensor_shares_the_first_ones_window);
    HAC_RUN(a_sensor_always_due_holds_no_longer_than_the_window);
    HAC_RUN(each_redraw_has_a_window_of_its_own);
    HAC_RUN(a_window_of_zero_never_holds);
    return hac_test_summary();
}
