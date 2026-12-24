// SPDX-License-Identifier: Apache-2.0

#include "power_probe_plan.h"

#include <stddef.h>
#include <string.h>

#define PROBE_RECORD_MAGIC 0x50524F42u  // "PROB"
#define PROBE_RECORD_VERSION 4u         // 4: the wakes' steps, which moved DONE
#define PROBE_RISES_MAGIC 0x52495345u   // "RISE"
#define PROBE_RISES_VERSION 1u
#define PROBE_WAKES_MAGIC 0x57414B45u  // "WAKE"
#define PROBE_WAKES_VERSION 1u
#define CHECK_SEED 0x811C9DC5u  // FNV-1a's offset basis
#define CHECK_PRIME 0x01000193u

static const probe_step_info_t k_steps[PROBE_STEP_COUNT] = {
    {PROBE_STEP_BASELINE, "baseline", "The usual firmware", PROBE_KIND_FIRMWARE, false},
    {PROBE_STEP_AWAKE, "awake", "Awake, radio off", PROBE_KIND_STATE, false},
    {PROBE_STEP_SENSORS, "sensors", "Sensors measuring", PROBE_KIND_STATE, false},
    {PROBE_STEP_AUTO_LIGHT_SLEEP, "auto_light_sleep", "Automatic light sleep", PROBE_KIND_STATE,
     false},
    {PROBE_STEP_WIFI_IDLE, "wifi_idle", "Wi-Fi associated", PROBE_KIND_STATE, false},
    {PROBE_STEP_MQTT_IDLE, "mqtt_idle", "MQTT session", PROBE_KIND_STATE, false},
    {PROBE_STEP_RAIL_OFF, "rail_off", "Switched rail off", PROBE_KIND_STATE, false},
    {PROBE_STEP_ACTIONS, "actions", "Each action alone", PROBE_KIND_ACTIONS, false},
    {PROBE_STEP_REPORT, "report", "A report from cold", PROBE_KIND_ACTIONS, false},
    {PROBE_STEP_RAIL_CYCLES, "rail_cycles", "The rail raised and dropped", PROBE_KIND_ACTIONS,
     false},
    {PROBE_STEP_LIGHT_SLEEP, "light_sleep", "Light sleep", PROBE_KIND_SLEEP, false},
    {PROBE_STEP_DEEP_RAIL_ON, "deep_rail_on", "Deep sleep, rail on", PROBE_KIND_DEEP, false},
    {PROBE_STEP_DEEP_FLOOR, "deep_floor", "Deep sleep, rail off", PROBE_KIND_DEEP, false},
    {PROBE_STEP_DEEP_CLKOUT_OFF, "deep_clkout_off", "Deep sleep, CLKOUT off", PROBE_KIND_DEEP,
     false},
    {PROBE_STEP_DEEP_TOUCH_AWAKE, "deep_touch_awake", "Deep sleep, touch awake", PROBE_KIND_DEEP,
     false},
    {PROBE_STEP_CARD_OUT, "card_out", "Deep sleep, no card", PROBE_KIND_DEEP, false},
    {PROBE_STEP_PINS_RAIL_OFF, "pins_rail_off", "Rail off: who feeds it", PROBE_KIND_STATE, false},
    {PROBE_STEP_SCD41_PERIODIC, "scd41_periodic", "The SCD41 every 5 s", PROBE_KIND_STATE, false},
    {PROBE_STEP_MEASURE_WAKE, "measure_wake", "A battery wake's measurement", PROBE_KIND_ACTIONS,
     false},
    {PROBE_STEP_LIGHT_FLOOR, "light_floor", "Light sleep, the floor", PROBE_KIND_SLEEP, false},
    {PROBE_STEP_DEEP_PINS_LOW, "deep_pins_low", "Deep sleep, panel pins low", PROBE_KIND_DEEP,
     false},
    {PROBE_STEP_DEEP_PINS_CLKOUT_OFF, "deep_pins_clkout_off", "Deep sleep, CLKOUT off",
     PROBE_KIND_DEEP, false},
    {PROBE_STEP_DEEP_PINS_NO_CARD, "deep_pins_no_card", "Deep sleep, no card", PROBE_KIND_DEEP,
     false},
    {PROBE_STEP_RISES, "rises", "Rail rises, counted", PROBE_KIND_ACTIONS, true},
    {PROBE_STEP_MEASURE_NO_RAIL, "measure_no_rail", "A measurement, rail off", PROBE_KIND_ACTIONS,
     false},
    {PROBE_STEP_DEEP_SCD41_IDLE, "deep_scd41_idle", "Deep sleep, SCD41 idle", PROBE_KIND_DEEP,
     false},
    {PROBE_STEP_DEEP_SCD41_DOWN, "deep_scd41_down", "Deep sleep, SCD41 asleep", PROBE_KIND_DEEP,
     false},
    {PROBE_STEP_WAKES_BARE, "wakes_bare", "Wakes, nothing done", PROBE_KIND_DEEP, false},
    {PROBE_STEP_WAKES_LOOK, "wakes_look", "Wakes, a look each", PROBE_KIND_DEEP, false},
    {PROBE_STEP_DONE, "done", "Done", PROBE_KIND_END, false},
};

// Each program's steps in their order, DONE last.
static const probe_step_t k_survey[] = {
    PROBE_STEP_BASELINE,
    PROBE_STEP_AWAKE,
    PROBE_STEP_SENSORS,
    PROBE_STEP_AUTO_LIGHT_SLEEP,
    PROBE_STEP_WIFI_IDLE,
    PROBE_STEP_MQTT_IDLE,
    PROBE_STEP_RAIL_OFF,
    PROBE_STEP_ACTIONS,
    PROBE_STEP_REPORT,
    PROBE_STEP_RAIL_CYCLES,
    PROBE_STEP_LIGHT_SLEEP,
    PROBE_STEP_DEEP_RAIL_ON,
    PROBE_STEP_DEEP_FLOOR,
    PROBE_STEP_DEEP_CLKOUT_OFF,
    PROBE_STEP_DEEP_TOUCH_AWAKE,
    PROBE_STEP_CARD_OUT,
    PROBE_STEP_DONE,
};
static const probe_step_t k_floors[] = {
    PROBE_STEP_PINS_RAIL_OFF,     PROBE_STEP_SCD41_PERIODIC, PROBE_STEP_MEASURE_WAKE,
    PROBE_STEP_LIGHT_FLOOR,       PROBE_STEP_DEEP_PINS_LOW,  PROBE_STEP_DEEP_PINS_CLKOUT_OFF,
    PROBE_STEP_DEEP_PINS_NO_CARD, PROBE_STEP_DONE,
};
static const probe_step_t k_rises[] = {
    PROBE_STEP_RISES,
    PROBE_STEP_MEASURE_NO_RAIL,
    PROBE_STEP_DEEP_SCD41_IDLE,
    PROBE_STEP_DEEP_SCD41_DOWN,
    PROBE_STEP_DONE,
};

static const probe_step_t k_wakes[] = {
    PROBE_STEP_WAKES_BARE,
    PROBE_STEP_WAKES_LOOK,
    PROBE_STEP_DONE,
};

static const probe_step_t *steps_of(probe_program_t program, size_t *n)
{
    switch (program) {
        case PROBE_PROGRAM_SURVEY:
            *n = sizeof(k_survey) / sizeof(k_survey[0]);
            return k_survey;
        case PROBE_PROGRAM_FLOORS:
            *n = sizeof(k_floors) / sizeof(k_floors[0]);
            return k_floors;
        case PROBE_PROGRAM_RISES:
            *n = sizeof(k_rises) / sizeof(k_rises[0]);
            return k_rises;
        case PROBE_PROGRAM_WAKES:
            *n = sizeof(k_wakes) / sizeof(k_wakes[0]);
            return k_wakes;
    }
    *n = 0u;
    return NULL;
}

// The step's place in the program, or the program's length if it is not in it.
static size_t place_of(probe_program_t program, probe_step_t step, size_t *n)
{
    const probe_step_t *steps = steps_of(program, n);
    for (size_t i = 0u; i < *n; ++i) {
        if (steps[i] == step) {
            return i;
        }
    }
    return *n;
}

const probe_step_info_t *probe_plan_step(probe_step_t step)
{
    return ((unsigned)step < PROBE_STEP_COUNT) ? &k_steps[step] : &k_steps[PROBE_STEP_DONE];
}

probe_step_t probe_plan_first(probe_program_t program)
{
    size_t n = 0u;
    const probe_step_t *steps = steps_of(program, &n);
    return (n > 0u) ? steps[0] : PROBE_STEP_DONE;
}

bool probe_plan_in(probe_program_t program, probe_step_t step)
{
    size_t n = 0u;
    return place_of(program, step, &n) < n;
}

probe_step_t probe_plan_next(probe_program_t program, probe_step_t step)
{
    size_t n = 0u;
    const size_t i = place_of(program, step, &n);
    if (i + 1u >= n) {
        return PROBE_STEP_DONE;  // the last, DONE itself, or not in the program
    }
    return steps_of(program, &n)[i + 1u];
}

unsigned probe_plan_pulses(probe_program_t program, probe_step_t step)
{
    size_t n = 0u;
    const size_t i = place_of(program, step, &n);
    return (i < n) ? (unsigned)i + 1u : 1u;
}

// FNV-1a over the `n` bytes before a structure's check.
static uint32_t fnv(const void *data, size_t n)
{
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t h = CHECK_SEED;
    for (size_t i = 0u; i < n; ++i) {
        h = (h ^ bytes[i]) * CHECK_PRIME;
    }
    return h;
}

static uint32_t check_of(const probe_record_t *r)
{
    return fnv(r, offsetof(probe_record_t, check));
}

static probe_record_t record(probe_step_t step, probe_step_t sleeping, uint8_t faults, bool started,
                             uint8_t retries)
{
    probe_record_t r;
    memset(&r, 0, sizeof(r));
    r.magic = PROBE_RECORD_MAGIC;
    r.version = PROBE_RECORD_VERSION;
    r.step = (uint8_t)step;
    r.sleeping = (uint8_t)sleeping;
    r.faults = faults;
    r.started = started ? 1u : 0u;
    r.retries = retries;
    r.check = check_of(&r);
    return r;
}

probe_record_t probe_record_make(probe_step_t step, probe_step_t sleeping, uint8_t faults)
{
    return record(step, sleeping, faults, false, 0u);
}

probe_record_t probe_record_running(probe_step_t step, uint8_t faults, uint8_t retries)
{
    return record(step, PROBE_STEP_COUNT, faults, true, retries);
}

probe_record_t probe_record_of_boot(const probe_boot_t *boot)
{
    return record(boot->step, PROBE_STEP_COUNT, boot->faults, false, boot->retries);
}

bool probe_record_valid(const probe_record_t *r)
{
    return r != NULL && r->magic == PROBE_RECORD_MAGIC && r->version == PROBE_RECORD_VERSION &&
           r->step <= (uint8_t)PROBE_STEP_DONE && r->sleeping <= (uint8_t)PROBE_STEP_COUNT &&
           r->started <= 1u && r->check == check_of(r);
}

// A record of a step this program has, DONE included: the last step's deep
// sleep wakes into DONE, which then says so and records it. A run that said
// so has cleared its records.
static bool of_program(probe_program_t program, const probe_record_t *r)
{
    return probe_record_valid(r) && probe_plan_in(program, (probe_step_t)r->step);
}

// A run carried on after a reset that was not its own: a fault, or a power-on
// mid-run. `b` comes in as the usual firmware's.
static probe_boot_t carry_on(probe_program_t program, const probe_record_t *r, probe_boot_t b)
{
    const probe_step_t step = (probe_step_t)r->step;
    if (step == PROBE_STEP_DONE) {
        b.mode = PROBE_MODE_PROGRAM;  // to say done, again
        b.step = step;
        b.faults = r->faults;
        return b;
    }
    if (probe_plan_step(step)->resumes) {
        // The reset is what the step measures; its own count moves it on,
        // and a boot that resets before the step can count is bounded here.
        if (r->retries < PROBE_PLAN_MAX_RETRIES) {
            b.mode = PROBE_MODE_PROGRAM;
            b.step = step;
            b.faults = r->faults;
            b.retries = (uint8_t)(r->retries + 1u);
            b.resumed = true;
        }
        return b;
    }
    if (r->faults < PROBE_PLAN_MAX_FAULTS) {
        b.mode = PROBE_MODE_PROGRAM;
        b.faults = (uint8_t)(r->faults + 1u);
        // A step whose code ran is skipped: one that faults every time would
        // otherwise run for ever. One whose code had not started yet is run
        // again: the boot into it faulted -- a rail rise, as the second
        // recording's skipped steps were. Past the last step this is DONE.
        b.step = (r->started != 0u) ? probe_plan_next(program, step) : step;
    }
    return b;
}

probe_boot_t probe_plan_boot(probe_program_t program, probe_reset_t reset,
                             const probe_record_t *record, const probe_record_t *stored, bool done,
                             bool button_held, bool usb_present)
{
    probe_boot_t b = {
        .mode = PROBE_MODE_NORMAL,
        .step = PROBE_STEP_DONE,
        .sleeping = PROBE_STEP_COUNT,
        .faults = 0u,
        .retries = 0u,
        .resumed = false,
    };
    const probe_step_t first = probe_plan_first(program);
    if (first == PROBE_STEP_DONE) {
        return b;
    }
    switch (reset) {
        case PROBE_RESET_POWER_ON:
            if (button_held) {
                b.mode = (first == PROBE_STEP_BASELINE) ? PROBE_MODE_BASELINE : PROBE_MODE_PROGRAM;
                b.step = first;
            } else if (usb_present) {
                // Nothing is measured on USB.
            } else if (of_program(program, stored)) {
                b = carry_on(program, stored, b);
            } else if (!done) {
                b.mode = (first == PROBE_STEP_BASELINE) ? PROBE_MODE_BASELINE : PROBE_MODE_PROGRAM;
                b.step = first;
            }
            break;
        case PROBE_RESET_SOFTWARE:
        case PROBE_RESET_DEEP_SLEEP:
            if (of_program(program, record)) {
                b.mode = PROBE_MODE_PROGRAM;
                b.step = (probe_step_t)record->step;
                b.faults = record->faults;
                if (reset == PROBE_RESET_DEEP_SLEEP) {
                    b.sleeping = (probe_step_t)record->sleeping;
                }
            }
            break;
        case PROBE_RESET_FAULT:
            if (of_program(program, record)) {
                b = carry_on(program, record, b);
            } else if (!usb_present && of_program(program, stored)) {
                b = carry_on(program, stored, b);
            }
            break;
        case PROBE_RESET_OTHER:
            break;
    }
    return b;
}

// --- the rises' count ------------------------------------------------------------------

static uint32_t rises_check(const probe_rises_t *r)
{
    return fnv(r, offsetof(probe_rises_t, check));
}

static void rises_seal(probe_rises_t *r)
{
    r->check = rises_check(r);
}

void probe_rises_init(probe_rises_t *r)
{
    memset(r, 0, sizeof(*r));
    r->magic = PROBE_RISES_MAGIC;
    r->version = PROBE_RISES_VERSION;
    rises_seal(r);
}

bool probe_rises_valid(const probe_rises_t *r)
{
    return r != NULL && r->magic == PROBE_RISES_MAGIC && r->version == PROBE_RISES_VERSION &&
           r->next <= PROBE_RISE_VARIANTS * PROBE_RISE_REPS && r->pending <= 1u &&
           r->check == rises_check(r);
}

unsigned probe_rises_variant(const probe_rises_t *r)
{
    return (unsigned)r->next % PROBE_RISE_VARIANTS;
}

bool probe_rises_over(const probe_rises_t *r)
{
    return r->next >= PROBE_RISE_VARIANTS * PROBE_RISE_REPS || r->others > PROBE_RISE_MAX_OTHERS;
}

void probe_rises_begin(probe_rises_t *r)
{
    r->pending = 1u;
    rises_seal(r);
}

void probe_rises_end(probe_rises_t *r, probe_rise_outcome_t outcome)
{
    if ((unsigned)outcome >= PROBE_RISE_OUTCOMES) {
        outcome = PROBE_RISE_OTHER;
    }
    if (r->next < PROBE_RISE_VARIANTS * PROBE_RISE_REPS) {  // past the last, nothing to count
        ++r->counts[probe_rises_variant(r)][outcome];
        ++r->next;
    }
    r->pending = 0u;
    rises_seal(r);
}

void probe_rises_after_reset(probe_rises_t *r, probe_rise_outcome_t outcome)
{
    if (r->pending != 0u) {
        probe_rises_end(r, outcome);
        return;
    }
    if (r->others < UINT8_MAX) {
        ++r->others;
    }
    rises_seal(r);
}

// --- the wakes' count --------------------------------------------------------------------

static void wakes_seal(probe_wakes_t *w)
{
    w->check = fnv(w, offsetof(probe_wakes_t, check));
}

void probe_wakes_init(probe_wakes_t *w, probe_step_t step)
{
    memset(w, 0, sizeof(*w));
    w->magic = PROBE_WAKES_MAGIC;
    w->version = PROBE_WAKES_VERSION;
    w->step = (uint8_t)step;
    w->left = PROBE_WAKES;
    w->boot_min_us = UINT32_MAX;
    wakes_seal(w);
}

bool probe_wakes_valid(const probe_wakes_t *w)
{
    return w->magic == PROBE_WAKES_MAGIC && w->version == PROBE_WAKES_VERSION &&
           w->check == fnv(w, offsetof(probe_wakes_t, check));
}

bool probe_wakes_under_way(const probe_wakes_t *w)
{
    return probe_wakes_valid(w) && w->left > 0u;
}

void probe_wakes_sleep(probe_wakes_t *w, uint64_t due_us)
{
    w->due_us = due_us;
    wakes_seal(w);
}

bool probe_wakes_woke(probe_wakes_t *w, uint64_t now_us, uint64_t app_us)
{
    // The two calibrations of the slow clock, before the sleep and after it, may
    // disagree by more than a very quick boot took.
    const uint32_t boot_us = (now_us > w->due_us) ? (uint32_t)(now_us - w->due_us) : 0u;
    w->boot_min_us = (boot_us < w->boot_min_us) ? boot_us : w->boot_min_us;
    w->boot_max_us = (boot_us > w->boot_max_us) ? boot_us : w->boot_max_us;
    w->boot_sum_us += boot_us;
    w->app_sum_us += (uint32_t)app_us;
    ++w->count;
    --w->left;
    wakes_seal(w);
    return w->left > 0u;
}

void probe_wakes_looked(probe_wakes_t *w)
{
    ++w->looks_ok;
    wakes_seal(w);
}
