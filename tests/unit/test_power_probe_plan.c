// SPDX-License-Identifier: Apache-2.0
//
// apps/firmware_esp32/main/bench/power_probe_plan.c, compiled on the host from where
// the firmware compiles it (see tests/CMakeLists.txt): the power probe's
// programs, what a boot does -- start a run, carry it on, run again a step a
// boot faulted into, skip one that faulted, or run the usual firmware -- and
// the rises' count (docs/adr/0042 and its amendments).

#include "power_probe_plan.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "hac_test.h"

#define SURVEY PROBE_PROGRAM_SURVEY
#define FLOORS PROBE_PROGRAM_FLOORS
#define RISES PROBE_PROGRAM_RISES
#define WAKES PROBE_PROGRAM_WAKES

// boot() with no NVS record, as every boot before the third
// program had.
static probe_boot_t boot(probe_program_t program, probe_reset_t reset, const probe_record_t *r,
                         bool done, bool button, bool usb)
{
    return probe_plan_boot(program, reset, r, NULL, done, button, usb);
}

// A program's steps walked from its first: each named, found in it, pulsed by
// its place; next() reaches DONE once and stays there. Returns how many.
static unsigned walk(probe_program_t program)
{
    probe_step_t s = probe_plan_first(program);
    unsigned seen = 0u;
    while (s != PROBE_STEP_DONE && seen <= (unsigned)PROBE_STEP_COUNT) {
        const probe_step_info_t *info = probe_plan_step(s);
        HAC_CHECK_EQ_INT((int)info->step, (int)s);
        HAC_CHECK(info->name != NULL && info->name[0] != '\0');
        HAC_CHECK(strchr(info->name, ' ') == NULL);  // one word for the log
        HAC_CHECK(info->title != NULL && info->title[0] != '\0');
        HAC_CHECK(probe_plan_in(program, s));
        HAC_CHECK_EQ_INT((int)probe_plan_pulses(program, s), (int)seen + 1);
        s = probe_plan_next(program, s);
        ++seen;
    }
    HAC_CHECK_EQ_INT((int)probe_plan_next(program, PROBE_STEP_DONE), (int)PROBE_STEP_DONE);
    HAC_CHECK(probe_plan_in(program, PROBE_STEP_DONE));
    return seen;
}

// The survey is the first run's program, step for step: its numbers are its
// pulses, as that run's trace has them.
static void the_survey_is_the_first_runs_program(void)
{
    HAC_CHECK_EQ_INT((int)walk(SURVEY), (int)PROBE_STEP_CARD_OUT + 1);
    HAC_CHECK_EQ_INT((int)probe_plan_first(SURVEY), (int)PROBE_STEP_BASELINE);
    for (probe_step_t s = PROBE_STEP_BASELINE; s <= PROBE_STEP_CARD_OUT;
         s = (probe_step_t)(s + 1)) {
        HAC_CHECK_EQ_INT((int)probe_plan_pulses(SURVEY, s), (int)s + 1);
    }
    HAC_CHECK_EQ_INT((int)probe_plan_step(PROBE_STEP_BASELINE)->kind, (int)PROBE_KIND_FIRMWARE);
    HAC_CHECK(!probe_plan_in(SURVEY, PROBE_STEP_PINS_RAIL_OFF));
    HAC_CHECK(!probe_plan_step(PROBE_STEP_ACTIONS)->resumes);
}

// The floors: their own seven steps, no baseline.
static void the_floors_have_their_own_steps(void)
{
    HAC_CHECK_EQ_INT((int)walk(FLOORS), 7);
    HAC_CHECK_EQ_INT((int)probe_plan_first(FLOORS), (int)PROBE_STEP_PINS_RAIL_OFF);
    HAC_CHECK(!probe_plan_in(FLOORS, PROBE_STEP_BASELINE));
    HAC_CHECK(!probe_plan_in(FLOORS, PROBE_STEP_AWAKE));
    // A step of the other program leads nowhere.
    HAC_CHECK_EQ_INT((int)probe_plan_next(FLOORS, PROBE_STEP_AWAKE), (int)PROBE_STEP_DONE);
    HAC_CHECK_EQ_INT((int)probe_plan_first((probe_program_t)7), (int)PROBE_STEP_DONE);
    HAC_CHECK_EQ_INT((int)probe_plan_step(PROBE_STEP_DONE)->kind, (int)PROBE_KIND_END);
    HAC_CHECK_EQ_INT((int)probe_plan_step((probe_step_t)99)->step, (int)PROBE_STEP_DONE);
}

// The rises: the counted rises first, then what the sensors cost on VDD3V3;
// only the rises resume after a reset.
static void the_rises_have_their_own_steps(void)
{
    HAC_CHECK_EQ_INT((int)walk(RISES), 4);
    HAC_CHECK_EQ_INT((int)probe_plan_first(RISES), (int)PROBE_STEP_RISES);
    HAC_CHECK(probe_plan_step(PROBE_STEP_RISES)->resumes);
    HAC_CHECK(!probe_plan_in(RISES, PROBE_STEP_PINS_RAIL_OFF));
    for (probe_step_t s = PROBE_STEP_BASELINE; s < PROBE_STEP_COUNT; s = (probe_step_t)(s + 1)) {
        HAC_CHECK(s == PROBE_STEP_RISES || !probe_plan_step(s)->resumes);
    }
}

// The wakes: two series of deep sleeps, each a step.
static void the_wakes_have_their_own_steps(void)
{
    HAC_CHECK_EQ_INT((int)walk(WAKES), 2);
    HAC_CHECK_EQ_INT((int)probe_plan_first(WAKES), (int)PROBE_STEP_WAKES_BARE);
    HAC_CHECK(!probe_plan_in(WAKES, PROBE_STEP_DEEP_SCD41_DOWN));
    HAC_CHECK(!probe_plan_in(RISES, PROBE_STEP_WAKES_BARE));
}

// The deep sleeps are last but for DONE, in each program: each ends in a reboot, and
// nothing after them may need what a reboot loses.
static void deep_sleeps_come_last(void)
{
    const probe_program_t programs[] = {SURVEY, FLOORS, RISES, WAKES};
    for (size_t i = 0u; i < sizeof(programs) / sizeof(programs[0]); ++i) {
        bool deep_seen = false;
        for (probe_step_t s = probe_plan_first(programs[i]); s != PROBE_STEP_DONE;
             s = probe_plan_next(programs[i], s)) {
            const bool deep = probe_plan_step(s)->kind == PROBE_KIND_DEEP;
            HAC_CHECK(deep || !deep_seen);
            deep_seen = deep_seen || deep;
        }
        HAC_CHECK(deep_seen);
    }
}

// A record made reads back valid with its fields; any byte changed does not.
static void a_record_is_checked(void)
{
    const probe_record_t r = probe_record_make(PROBE_STEP_DEEP_FLOOR, PROBE_STEP_DEEP_RAIL_ON, 2u);
    HAC_CHECK(probe_record_valid(&r));
    HAC_CHECK_EQ_INT(r.step, (int)PROBE_STEP_DEEP_FLOOR);
    HAC_CHECK_EQ_INT(r.sleeping, (int)PROBE_STEP_DEEP_RAIL_ON);
    HAC_CHECK_EQ_INT(r.faults, 2);
    HAC_CHECK_EQ_INT(r.started, 0);
    HAC_CHECK_EQ_INT(r.retries, 0);

    const probe_record_t run = probe_record_running(PROBE_STEP_RISES, 1u, 3u);
    HAC_CHECK(probe_record_valid(&run));
    HAC_CHECK_EQ_INT(run.started, 1);
    HAC_CHECK_EQ_INT(run.retries, 3);
    HAC_CHECK_EQ_INT(run.sleeping, (int)PROBE_STEP_COUNT);

    for (size_t i = 0u; i < sizeof(r); ++i) {
        probe_record_t bad = r;
        uint8_t *bytes = (uint8_t *)&bad;
        bytes[i] ^= 0x01u;  // the padding too: it is zeroed and checked
        HAC_CHECK(!probe_record_valid(&bad));
    }

    probe_record_t zero;
    memset(&zero, 0, sizeof(zero));
    HAC_CHECK(!probe_record_valid(&zero));
    HAC_CHECK(!probe_record_valid(NULL));
}

// A power-on without USB starts a run unless this image's is done; the
// button starts one regardless, USB or not; on USB nothing else does. The
// record a power-on finds is never trusted.
static void a_power_on_starts_a_run_off_usb_unless_done(void)
{
    const probe_record_t r = probe_record_make(PROBE_STEP_ACTIONS, PROBE_STEP_COUNT, 0u);

    probe_boot_t b = boot(SURVEY, PROBE_RESET_POWER_ON, &r, false, false, false);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_BASELINE);
    HAC_CHECK_EQ_INT((int)b.step, (int)PROBE_STEP_BASELINE);
    HAC_CHECK_EQ_INT(b.faults, 0);

    b = boot(FLOORS, PROBE_RESET_POWER_ON, &r, false, false, false);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_PROGRAM);  // no baseline
    HAC_CHECK_EQ_INT((int)b.step, (int)PROBE_STEP_PINS_RAIL_OFF);

    b = boot(FLOORS, PROBE_RESET_POWER_ON, &r, false, false, true);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_NORMAL);  // on USB: not measured

    b = boot(FLOORS, PROBE_RESET_POWER_ON, &r, true, false, false);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_NORMAL);  // done

    b = boot(FLOORS, PROBE_RESET_POWER_ON, NULL, true, true, true);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_PROGRAM);  // the button, whatever else

    b = boot((probe_program_t)7, PROBE_RESET_POWER_ON, NULL, false, true, false);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_NORMAL);
}

// A software reset or a wake carries a run on from its record, if the step is
// the program's; without one -- an update's restart -- the usual firmware.
static void a_run_carries_on_across_restarts_and_sleeps(void)
{
    const probe_record_t r =
        probe_record_make(PROBE_STEP_DEEP_CLKOUT_OFF, PROBE_STEP_DEEP_FLOOR, 1u);

    probe_boot_t b = boot(SURVEY, PROBE_RESET_DEEP_SLEEP, &r, false, false, false);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_PROGRAM);
    HAC_CHECK_EQ_INT((int)b.step, (int)PROBE_STEP_DEEP_CLKOUT_OFF);
    HAC_CHECK_EQ_INT((int)b.sleeping, (int)PROBE_STEP_DEEP_FLOOR);
    HAC_CHECK_EQ_INT(b.faults, 1);

    b = boot(SURVEY, PROBE_RESET_SOFTWARE, &r, false, false, true);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_PROGRAM);    // USB does not stop a run
    HAC_CHECK_EQ_INT((int)b.sleeping, (int)PROBE_STEP_COUNT);  // not a wake

    b = boot(FLOORS, PROBE_RESET_SOFTWARE, &r, false, false, false);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_NORMAL);  // not one of the floors'

    const probe_record_t f = probe_record_make(PROBE_STEP_LIGHT_FLOOR, PROBE_STEP_COUNT, 0u);
    b = boot(FLOORS, PROBE_RESET_SOFTWARE, &f, false, false, false);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_PROGRAM);
    HAC_CHECK_EQ_INT((int)b.step, (int)PROBE_STEP_LIGHT_FLOOR);

    b = boot(SURVEY, PROBE_RESET_SOFTWARE, NULL, false, false, false);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_NORMAL);

    // The last step's deep sleep wakes into DONE, to say so and record it --
    // the second recording's wake booted the usual firmware instead.
    const probe_record_t last =
        probe_record_make(PROBE_STEP_DONE, PROBE_STEP_DEEP_PINS_NO_CARD, 0u);
    b = boot(FLOORS, PROBE_RESET_DEEP_SLEEP, &last, false, false, false);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_PROGRAM);
    HAC_CHECK_EQ_INT((int)b.step, (int)PROBE_STEP_DONE);
    HAC_CHECK_EQ_INT((int)b.sleeping, (int)PROBE_STEP_DEEP_PINS_NO_CARD);
    b = boot(FLOORS, PROBE_RESET_POWER_ON, &last, true, false, false);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_NORMAL);  // done, and not a wake

    b = boot(SURVEY, PROBE_RESET_OTHER, &r, false, false, false);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_NORMAL);
}

// A fault in a step whose code ran skips it, in the program's order, and
// counts; past the limit the run is over.
static void a_fault_skips_its_step_until_too_many(void)
{
    probe_record_t r = probe_record_running(PROBE_STEP_RAIL_CYCLES, 0u, 0u);
    probe_boot_t b = boot(SURVEY, PROBE_RESET_FAULT, &r, false, false, false);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_PROGRAM);
    HAC_CHECK_EQ_INT((int)b.step, (int)PROBE_STEP_LIGHT_SLEEP);
    HAC_CHECK_EQ_INT(b.faults, 1);
    HAC_CHECK(!b.resumed);

    r = probe_record_running(PROBE_STEP_MEASURE_WAKE, 0u, 0u);
    b = boot(FLOORS, PROBE_RESET_FAULT, &r, false, false, false);
    HAC_CHECK_EQ_INT((int)b.step, (int)PROBE_STEP_LIGHT_FLOOR);

    r = probe_record_running(PROBE_STEP_DEEP_PINS_NO_CARD, 1u, 0u);
    b = boot(FLOORS, PROBE_RESET_FAULT, &r, false, false, false);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_PROGRAM);
    HAC_CHECK_EQ_INT((int)b.step, (int)PROBE_STEP_DONE);  // to say done

    r = probe_record_running(PROBE_STEP_ACTIONS, (uint8_t)PROBE_PLAN_MAX_FAULTS, 0u);
    b = boot(SURVEY, PROBE_RESET_FAULT, &r, false, false, false);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_NORMAL);

    b = boot(SURVEY, PROBE_RESET_FAULT, NULL, false, false, false);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_NORMAL);
}

// A fault before a step's code ran -- the boot into it, its rail rise -- runs
// that step again rather than skipping it (the second recording lost two
// steps so), and still counts.
static void a_fault_at_the_boot_into_a_step_runs_it_again(void)
{
    probe_record_t r = probe_record_make(PROBE_STEP_SCD41_PERIODIC, PROBE_STEP_COUNT, 0u);
    probe_boot_t b = boot(FLOORS, PROBE_RESET_FAULT, &r, false, false, false);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_PROGRAM);
    HAC_CHECK_EQ_INT((int)b.step, (int)PROBE_STEP_SCD41_PERIODIC);
    HAC_CHECK_EQ_INT(b.faults, 1);

    // A deep sleep's wake that faults: the step it was to run, again.
    r = probe_record_make(PROBE_STEP_DEEP_SCD41_DOWN, PROBE_STEP_DEEP_SCD41_IDLE, 2u);
    b = boot(RISES, PROBE_RESET_FAULT, &r, false, false, false);
    HAC_CHECK_EQ_INT((int)b.step, (int)PROBE_STEP_DEEP_SCD41_DOWN);
    HAC_CHECK_EQ_INT(b.faults, 3);
    r = probe_record_make(PROBE_STEP_DEEP_SCD41_DOWN, PROBE_STEP_COUNT, 3u);
    b = boot(RISES, PROBE_RESET_FAULT, &r, false, false, false);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_NORMAL);  // bounded all the same

    // DONE faulted into: DONE again, whatever the count.
    r = probe_record_make(PROBE_STEP_DONE, PROBE_STEP_COUNT, 3u);
    b = boot(RISES, PROBE_RESET_FAULT, &r, false, false, false);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_PROGRAM);
    HAC_CHECK_EQ_INT((int)b.step, (int)PROBE_STEP_DONE);
}

// A power-on during a run -- a rail rise that took the supply down that far --
// carries it on from NVS as a fault would, not from the first step (the
// second recording looped on step 1 so); the button still starts afresh, USB
// still runs the usual firmware, and an NVS record of another program counts
// for nothing.
static void a_power_on_mid_run_carries_it_on_from_nvs(void)
{
    const probe_record_t s = probe_record_running(PROBE_STEP_MEASURE_NO_RAIL, 0u, 0u);
    probe_boot_t b = probe_plan_boot(RISES, PROBE_RESET_POWER_ON, NULL, &s, false, false, false);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_PROGRAM);
    HAC_CHECK_EQ_INT((int)b.step, (int)PROBE_STEP_DEEP_SCD41_IDLE);  // skipped: it had run
    HAC_CHECK_EQ_INT(b.faults, 1);

    b = probe_plan_boot(RISES, PROBE_RESET_POWER_ON, NULL, &s, true, false, false);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_PROGRAM);  // a run under way beats "done"

    b = probe_plan_boot(RISES, PROBE_RESET_POWER_ON, NULL, &s, false, true, false);
    HAC_CHECK_EQ_INT((int)b.step, (int)PROBE_STEP_RISES);  // the button: afresh
    HAC_CHECK_EQ_INT(b.faults, 0);

    b = probe_plan_boot(RISES, PROBE_RESET_POWER_ON, NULL, &s, false, false, true);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_NORMAL);  // USB

    const probe_record_t other = probe_record_running(PROBE_STEP_LIGHT_FLOOR, 0u, 0u);
    b = probe_plan_boot(RISES, PROBE_RESET_POWER_ON, NULL, &other, false, false, false);
    HAC_CHECK_EQ_INT((int)b.step, (int)PROBE_STEP_RISES);  // a new run

    // A brownout that left RTC memory garbage falls back on NVS too; on USB not.
    probe_record_t garbage;
    memset(&garbage, 0xA5, sizeof(garbage));
    b = probe_plan_boot(RISES, PROBE_RESET_FAULT, &garbage, &s, false, false, false);
    HAC_CHECK_EQ_INT((int)b.step, (int)PROBE_STEP_DEEP_SCD41_IDLE);
    b = probe_plan_boot(RISES, PROBE_RESET_FAULT, &garbage, &s, false, false, true);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_NORMAL);

    // A boot that carries a run on leaves its decision behind at once.
    b = probe_plan_boot(RISES, PROBE_RESET_POWER_ON, NULL, &s, false, false, false);
    const probe_record_t left = probe_record_of_boot(&b);
    HAC_CHECK(probe_record_valid(&left));
    HAC_CHECK_EQ_INT(left.step, (int)PROBE_STEP_DEEP_SCD41_IDLE);
    HAC_CHECK_EQ_INT(left.faults, 1);
    HAC_CHECK_EQ_INT(left.started, 0);
}

// The rises resume where a reset left them, charging no fault, but only so
// many boots in a row without the step moving: a boot whose own rail rise
// resets the chip every time would loop otherwise.
static void the_rises_resume_after_a_reset(void)
{
    probe_record_t r = probe_record_running(PROBE_STEP_RISES, 1u, 0u);
    probe_boot_t b = boot(RISES, PROBE_RESET_FAULT, &r, false, false, false);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_PROGRAM);
    HAC_CHECK_EQ_INT((int)b.step, (int)PROBE_STEP_RISES);
    HAC_CHECK(b.resumed);
    HAC_CHECK_EQ_INT(b.faults, 1);  // not charged
    HAC_CHECK_EQ_INT(b.retries, 1);

    b = probe_plan_boot(RISES, PROBE_RESET_POWER_ON, NULL, &r, false, false, false);
    HAC_CHECK(b.resumed);
    HAC_CHECK_EQ_INT((int)b.step, (int)PROBE_STEP_RISES);

    // Not yet started -- the run's first boot after the program began -- the
    // same: it is the step that resumes, started or not.
    r = probe_record_make(PROBE_STEP_RISES, PROBE_STEP_COUNT, 0u);
    b = boot(RISES, PROBE_RESET_FAULT, &r, false, false, false);
    HAC_CHECK(b.resumed);

    r = probe_record_running(PROBE_STEP_RISES, 0u, (uint8_t)(PROBE_PLAN_MAX_RETRIES - 1u));
    b = boot(RISES, PROBE_RESET_FAULT, &r, false, false, false);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_PROGRAM);
    HAC_CHECK_EQ_INT(b.retries, (int)PROBE_PLAN_MAX_RETRIES);
    r = probe_record_running(PROBE_STEP_RISES, 0u, (uint8_t)PROBE_PLAN_MAX_RETRIES);
    b = boot(RISES, PROBE_RESET_FAULT, &r, false, false, false);
    HAC_CHECK_EQ_INT((int)b.mode, (int)PROBE_MODE_NORMAL);

    // A restart into the rises is no resumption.
    r = probe_record_make(PROBE_STEP_RISES, PROBE_STEP_COUNT, 0u);
    b = boot(RISES, PROBE_RESET_SOFTWARE, &r, false, false, false);
    HAC_CHECK(!b.resumed);
}

// The rises' count: interleaved variants, each rise counted once by its
// outcome, a reset with none under way counted apart, and the step over when
// every rise is counted or too many resets came between them.
static void the_rises_are_counted(void)
{
    probe_rises_t r;
    probe_rises_init(&r);
    HAC_CHECK(probe_rises_valid(&r));
    HAC_CHECK(!probe_rises_over(&r));
    HAC_CHECK_EQ_INT((int)probe_rises_variant(&r), 0);

    probe_rises_begin(&r);
    HAC_CHECK(probe_rises_valid(&r));
    probe_rises_end(&r, PROBE_RISE_OK);
    HAC_CHECK_EQ_INT(r.counts[0][PROBE_RISE_OK], 1);
    HAC_CHECK_EQ_INT((int)probe_rises_variant(&r), 1);

    probe_rises_begin(&r);  // variant 1, then a reset
    probe_rises_after_reset(&r, PROBE_RISE_BROWNOUT);
    HAC_CHECK_EQ_INT(r.counts[1][PROBE_RISE_BROWNOUT], 1);
    HAC_CHECK_EQ_INT(r.pending, 0);
    HAC_CHECK_EQ_INT(r.others, 0);
    HAC_CHECK_EQ_INT((int)probe_rises_variant(&r), 2);

    probe_rises_after_reset(&r, PROBE_RISE_POWER_ON);  // none under way
    HAC_CHECK_EQ_INT(r.others, 1);
    HAC_CHECK_EQ_INT((int)probe_rises_variant(&r), 2);  // no rise spent

    probe_rises_begin(&r);
    probe_rises_end(&r, (probe_rise_outcome_t)99);  // out of range: "other"
    HAC_CHECK_EQ_INT(r.counts[2][PROBE_RISE_OTHER], 1);
    HAC_CHECK(probe_rises_valid(&r));

    unsigned rises = 3u;
    while (!probe_rises_over(&r)) {
        probe_rises_begin(&r);
        probe_rises_end(&r, PROBE_RISE_OK);
        ++rises;
    }
    HAC_CHECK_EQ_INT((int)rises, (int)(PROBE_RISE_VARIANTS * PROBE_RISE_REPS));
    unsigned total = 0u;
    for (unsigned v = 0u; v < PROBE_RISE_VARIANTS; ++v) {
        unsigned per = 0u;
        for (unsigned o = 0u; o < PROBE_RISE_OUTCOMES; ++o) {
            per += r.counts[v][o];
        }
        HAC_CHECK_EQ_INT((int)per, (int)PROBE_RISE_REPS);
        total += per;
    }
    HAC_CHECK_EQ_INT((int)total, (int)rises);
    probe_rises_end(&r, PROBE_RISE_OK);  // past the end: nothing counted
    HAC_CHECK(probe_rises_valid(&r));
    HAC_CHECK_EQ_INT(r.counts[0][PROBE_RISE_OK], (int)PROBE_RISE_REPS);

    probe_rises_init(&r);
    for (unsigned i = 0u; i <= PROBE_RISE_MAX_OTHERS; ++i) {
        HAC_CHECK(!probe_rises_over(&r));
        probe_rises_after_reset(&r, PROBE_RISE_OTHER);
    }
    HAC_CHECK(probe_rises_over(&r));  // given up

    probe_rises_t bad = r;
    bad.counts[0][0] ^= 1u;
    HAC_CHECK(!probe_rises_valid(&bad));
    HAC_CHECK(!probe_rises_valid(NULL));
}

// A series: each wake but the last goes back to sleep; how late each was is kept as
// the least, the most and a sum.
static void a_series_of_wakes_is_counted(void)
{
    probe_wakes_t w;
    probe_wakes_init(&w, PROBE_STEP_WAKES_LOOK);
    HAC_CHECK(probe_wakes_valid(&w));
    HAC_CHECK_EQ_INT(w.step, (int)PROBE_STEP_WAKES_LOOK);

    uint64_t now_us = 1000000u;
    unsigned wakes = 0u;
    bool more = true;
    while (more && wakes < 2u * PROBE_WAKES) {
        HAC_CHECK(probe_wakes_under_way(&w));
        probe_wakes_sleep(&w, now_us + 3000000u);
        HAC_CHECK(probe_wakes_under_way(&w));
        const uint32_t boot_us = (wakes == 0u) ? 90000u : (wakes == 1u) ? 50000u : 60000u;
        now_us += 3000000u + boot_us;
        more = probe_wakes_woke(&w, now_us, 20000u);
        if (wakes % 2u == 0u) {
            probe_wakes_looked(&w);
        }
        ++wakes;
    }
    HAC_CHECK_EQ_INT((int)wakes, (int)PROBE_WAKES);
    HAC_CHECK(!probe_wakes_under_way(&w));
    HAC_CHECK(probe_wakes_valid(&w));  // over, and still to be told
    HAC_CHECK_EQ_INT(w.count, (int)PROBE_WAKES);
    HAC_CHECK_EQ_INT(w.looks_ok, (int)PROBE_WAKES / 2);
    HAC_CHECK_EQ_INT((int)w.boot_min_us, 50000);
    HAC_CHECK_EQ_INT((int)w.boot_max_us, 90000);
    HAC_CHECK_EQ_INT((int)w.boot_sum_us, 90000 + 50000 + 60000 * ((int)PROBE_WAKES - 2));
    HAC_CHECK_EQ_INT((int)w.app_sum_us, 20000 * (int)PROBE_WAKES);

    // A wake that seems to come before it was due: the slow clock's two calibrations.
    probe_wakes_init(&w, PROBE_STEP_WAKES_BARE);
    probe_wakes_sleep(&w, 5000u);
    HAC_CHECK(probe_wakes_woke(&w, 4000u, 1000u));
    HAC_CHECK_EQ_INT((int)w.boot_max_us, 0);
}

// What a power-on leaves in RTC memory, or a bit gone, is no series: the chip would
// otherwise go to sleep at a boot nobody asked to.
static void a_damaged_series_is_none(void)
{
    probe_wakes_t w;
    memset(&w, 0, sizeof(w));
    HAC_CHECK(!probe_wakes_valid(&w));
    HAC_CHECK(!probe_wakes_under_way(&w));
    probe_wakes_init(&w, PROBE_STEP_WAKES_BARE);
    for (size_t i = 0u; i < offsetof(probe_wakes_t, check) + sizeof(w.check); ++i) {
        probe_wakes_t bad = w;
        ((uint8_t *)&bad)[i] ^= 0x10u;
        HAC_CHECK(!probe_wakes_under_way(&bad));
    }
}

int main(void)
{
    HAC_RUN(the_survey_is_the_first_runs_program);
    HAC_RUN(the_floors_have_their_own_steps);
    HAC_RUN(deep_sleeps_come_last);
    HAC_RUN(a_record_is_checked);
    HAC_RUN(a_power_on_starts_a_run_off_usb_unless_done);
    HAC_RUN(a_run_carries_on_across_restarts_and_sleeps);
    HAC_RUN(a_fault_skips_its_step_until_too_many);
    HAC_RUN(the_rises_have_their_own_steps);
    HAC_RUN(the_wakes_have_their_own_steps);
    HAC_RUN(a_fault_at_the_boot_into_a_step_runs_it_again);
    HAC_RUN(a_power_on_mid_run_carries_it_on_from_nvs);
    HAC_RUN(the_rises_resume_after_a_reset);
    HAC_RUN(the_rises_are_counted);
    HAC_RUN(a_series_of_wakes_is_counted);
    HAC_RUN(a_damaged_series_is_none);
    return hac_test_summary();
}
