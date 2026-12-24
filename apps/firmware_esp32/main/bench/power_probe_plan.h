// SPDX-License-Identifier: Apache-2.0
//
// The power probe's program and the decisions it takes at a boot -- pure, so
// the host tests them (tests/unit/test_power_probe_plan.c). The steps run in
// power_probe.c; the plan and what each step settles are in
// docs/hardware/phase-5-bench-plan.md, the design in docs/adr/0042.
//
// Four programs, one per image (CONFIG_HAC_POWER_PROBE_PROGRAM): the survey
// of the first run (2026-12-19), every state and action; the floors of the
// second, what the survey left open -- the rail's back-feed, the true sleep
// floors, the SCD41's periodic cost, a battery wake's measurement (ADR 0042,
// amendment); the rises of the third, how often a rise of the rail really
// down resets the chip, plain and with the rail pre-charged, and what the
// sensors cost on the always-on rail (ADR 0042, third amendment); and the
// wakes, what a wake from deep sleep costs before the firmware does anything,
// and with a look at the SCD41 (ADR 0053).
//
// A run: a power-on boot without USB (the cell connected through the PPK2)
// starts it -- the survey with the usual firmware as step 0, which then
// restarts itself into the program, the floors with their first step; the
// program's restarts and deep sleeps carry it from step to step in RTC
// memory, mirrored in NVS for a power-on reset mid-run, which a rail rise can
// cause; at the end it says so on the panel and in NVS, and the next power-on
// boots the usual firmware.

#ifndef HAC_APPS_FIRMWARE_ESP32_POWER_PROBE_PLAN_H
#define HAC_APPS_FIRMWARE_ESP32_POWER_PROBE_PLAN_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PROBE_STEP_BASELINE = 0,      // the usual firmware, as it runs every day
    PROBE_STEP_AWAKE,             // awake, radio off, rail up, sensors idle
    PROBE_STEP_SENSORS,           // ... with the sensors measuring as today
    PROBE_STEP_AUTO_LIGHT_SLEEP,  // ... idle again, automatic light sleep
    PROBE_STEP_WIFI_IDLE,         // associated: modem sleep, then max modem + light sleep
    PROBE_STEP_MQTT_IDLE,         // ... with an MQTT session
    PROBE_STEP_RAIL_OFF,          // awake, radio off, rail down, bus released
    PROBE_STEP_ACTIONS,           // refreshes, measurements, a card write: each alone
    PROBE_STEP_REPORT,            // a report from cold: radio, join, session, radio off
    PROBE_STEP_RAIL_CYCLES,       // the rail raised and dropped
    PROBE_STEP_LIGHT_SLEEP,       // light sleep, rail up then down
    PROBE_STEP_DEEP_RAIL_ON,      // deep sleep, rail up
    PROBE_STEP_DEEP_FLOOR,        // deep sleep, rail down, touch asleep, CLKOUT on
    PROBE_STEP_DEEP_CLKOUT_OFF,   // ... with CLKOUT off
    PROBE_STEP_DEEP_TOUCH_AWAKE,  // ... with the touch controller awake
    PROBE_STEP_CARD_OUT,          // optional: the card taken out, the floor again
    // The floors' (program 2):
    PROBE_STEP_PINS_RAIL_OFF,   // awake, rail down: pins as left, the panel's low, markers too
    PROBE_STEP_SCD41_PERIODIC,  // awake, rail up: idle, then the SCD41 every 5 s alone
    PROBE_STEP_MEASURE_WAKE,    // a battery wake's measurement: rail up, both sensors, down
    PROBE_STEP_LIGHT_FLOOR,     // light sleep, rail down, panel pins low: CLKOUT on, off
    PROBE_STEP_DEEP_PINS_LOW,   // deep sleep, rail down, panel pins low, CLKOUT on
    PROBE_STEP_DEEP_PINS_CLKOUT_OFF,  // ... CLKOUT off
    PROBE_STEP_DEEP_PINS_NO_CARD,     // optional: ... the card taken out
    // The rises' (program 3):
    PROBE_STEP_RISES,            // the rail raised after it was really down, each counted
    PROBE_STEP_MEASURE_NO_RAIL,  // a battery wake's measurement with the rail down
    PROBE_STEP_DEEP_SCD41_IDLE,  // deep sleep, rail down, pins low, CLKOUT off: SCD41 idle
    PROBE_STEP_DEEP_SCD41_DOWN,  // ... the SCD41 powered down by command
    // The wakes' (program 4), each a series of deep sleeps:
    PROBE_STEP_WAKES_BARE,  // every wake back to sleep as app_main() begins
    PROBE_STEP_WAKES_LOOK,  // ... after the bus, the RTC's time and a look at the SCD41
    PROBE_STEP_DONE,
    PROBE_STEP_COUNT,
} probe_step_t;

typedef enum {
    PROBE_PROGRAM_SURVEY = 1,  // the first run's: every state and action (ADR 0042)
    PROBE_PROGRAM_FLOORS = 2,  // the second's: what the first left open
    PROBE_PROGRAM_RISES = 3,   // the third's: the rail's rise, and the sensors on VDD3V3
    PROBE_PROGRAM_WAKES = 4,   // what a wake costs
} probe_program_t;

typedef enum {
    PROBE_KIND_FIRMWARE,  // the usual firmware runs
    PROBE_KIND_STATE,     // windows of a state, each a set time
    PROBE_KIND_ACTIONS,   // actions, each repeated, a window each
    PROBE_KIND_SLEEP,     // a light sleep's windows
    PROBE_KIND_DEEP,      // one deep sleep: the step ends in a reboot
    PROBE_KIND_END,
} probe_kind_t;

typedef struct {
    probe_step_t step;
    const char *name;   // for the log: one word, no spaces
    const char *title;  // for the panel
    probe_kind_t kind;
    // A reset in it is what it measures: the next boot carries the step on
    // where it was, keeping its own count, and no fault is charged.
    bool resumes;
} probe_step_info_t;

// Every step's description; PROBE_STEP_DONE's for anything out of range.
const probe_step_info_t *probe_plan_step(probe_step_t step);

// A program's first step; PROBE_STEP_DONE for a program that does not exist.
probe_step_t probe_plan_first(probe_program_t program);

// Whether `step` is one of `program`'s (DONE is every program's).
bool probe_plan_in(probe_program_t program, probe_step_t step);

// The step after `step` in `program`; PROBE_STEP_DONE after its last, after
// DONE, and for a step not in it.
probe_step_t probe_plan_next(probe_program_t program, probe_step_t step);

// Pulses on the step marker at a step's start: its place in the program plus
// one, so that the first step has one too; the survey's are its step numbers
// plus one, as the first run's trace has them.
unsigned probe_plan_pulses(probe_program_t program, probe_step_t step);

// --- what a boot does ---------------------------------------------------------------

// Why the chip reset, as the plan needs it.
typedef enum {
    PROBE_RESET_POWER_ON,    // power-on, and RST (the EN pin)
    PROBE_RESET_SOFTWARE,    // esp_restart(): the probe's own, or an update's
    PROBE_RESET_DEEP_SLEEP,  // a deep sleep's timer
    PROBE_RESET_FAULT,       // panic, a watchdog, a brownout
    PROBE_RESET_OTHER,       // USB, JTAG and the rest
} probe_reset_t;

typedef enum {
    PROBE_MODE_NORMAL,    // the usual firmware, nothing measured
    PROBE_MODE_BASELINE,  // step 0: the usual firmware, then the program
    PROBE_MODE_PROGRAM,   // the program, from a step
} probe_mode_t;

// What survives from one boot of a run to the next: RTC memory, which a
// software reset, a deep sleep and a brownout keep and a power-on clears or
// leaves as garbage -- hence the magic and the check -- and the same record
// in NVS, which a power-on keeps.
typedef struct {
    uint32_t magic;
    uint16_t version;
    uint8_t step;      // the step to run at the next boot
    uint8_t sleeping;  // the deep-sleep step that boot wakes from, or PROBE_STEP_COUNT
    uint8_t faults;    // resets by a fault during the run
    uint8_t started;   // 1 once the step's own code runs: a fault before is the boot's
    uint8_t retries;   // boots that carried a resuming step on without it moving
    uint8_t pad;
    uint32_t check;
} probe_record_t;

// The most faults a run carries on through; past it, the usual firmware.
#define PROBE_PLAN_MAX_FAULTS 3u
// The most boots in a row a resuming step is carried on without moving.
#define PROBE_PLAN_MAX_RETRIES 4u

// A record holding `step` (and `sleeping`, `faults`), not started, its check
// filled: what a restart or a deep sleep leaves for the next step.
probe_record_t probe_record_make(probe_step_t step, probe_step_t sleeping, uint8_t faults);

// A record of `step` running: what a step leaves while its code runs.
probe_record_t probe_record_running(probe_step_t step, uint8_t faults, uint8_t retries);

// Its magic, version and check agree and its steps are in range.
bool probe_record_valid(const probe_record_t *r);

typedef struct {
    probe_mode_t mode;
    probe_step_t step;      // PROBE_MODE_PROGRAM: where to resume
    probe_step_t sleeping;  // the deep sleep this boot wakes from, or PROBE_STEP_COUNT
    uint8_t faults;         // the run's, this boot's counted
    uint8_t retries;        // a resuming step's boots without progress, this one counted
    bool resumed;           // a resuming step carried on after a reset in it
} probe_boot_t;

// The decision at a boot. A power-on without USB starts a run unless this
// image's run is done -- the button held at power-on starts one regardless;
// a power-on on USB never does, since nothing is measured there (the first
// image ran its whole program on USB, unmeasured, and was done by the time
// the cell was connected). A power-on without USB while NVS holds a run
// carries that run on: a rail rise can reset the chip as a power-on does
// (the second recording's loop). A software reset or a deep sleep's wake with
// a valid record of one of the program's steps carries the run on. A fault --
// or such a power-on -- carries it on too: a resuming step where it was, a
// step whose code had not started yet (the boot into it faulted) again, and
// any other skipped, until too many; anything else is the usual firmware.
// `record` is RTC memory's, `stored` NVS's; `usb_present` is G1's level
// (BOARD_USB_SENSE_GPIO).
probe_boot_t probe_plan_boot(probe_program_t program, probe_reset_t reset,
                             const probe_record_t *record, const probe_record_t *stored, bool done,
                             bool button_held, bool usb_present);

// The record a boot that carries a run on leaves at once, before anything that
// may reset the chip again: its step, not started, its counts.
probe_record_t probe_record_of_boot(const probe_boot_t *boot);

// --- the rises' count (program 3) ----------------------------------------------------

#define PROBE_RISE_VARIANTS 3u    // plain, and two pre-charge times (power_probe.c)
#define PROBE_RISE_REPS 10u       // each variant's rises, interleaved
#define PROBE_RISE_MAX_OTHERS 3u  // resets with no rise under way before the step gives up

typedef enum {
    PROBE_RISE_OK = 0,    // the chip ran on
    PROBE_RISE_BROWNOUT,  // the brownout detector reset it
    PROBE_RISE_POWER_ON,  // a power-on reset: the supply fell further
    PROBE_RISE_OTHER,     // any other reset
    PROBE_RISE_OUTCOMES,
} probe_rise_outcome_t;

// The step's count, in NVS across its resets.
typedef struct {
    uint32_t magic;
    uint16_t version;
    uint8_t next;     // the next rise's number, 0 to VARIANTS x REPS
    uint8_t pending;  // a rise was under way: a reset now is its outcome
    uint8_t others;   // resets with no rise under way
    uint8_t counts[PROBE_RISE_VARIANTS][PROBE_RISE_OUTCOMES];
    uint8_t pad[3];
    uint32_t check;
} probe_rises_t;

void probe_rises_init(probe_rises_t *r);
bool probe_rises_valid(const probe_rises_t *r);
// The variant of the next rise: rises interleave the variants.
unsigned probe_rises_variant(const probe_rises_t *r);
// Every rise counted, or too many resets between them.
bool probe_rises_over(const probe_rises_t *r);
// A rise about to happen.
void probe_rises_begin(probe_rises_t *r);
// The rise under way ended so: counted under its variant, the next one due.
void probe_rises_end(probe_rises_t *r, probe_rise_outcome_t outcome);
// A boot after a reset mid-step: the rise under way ended so, or, none being
// under way, one more reset between rises.
void probe_rises_after_reset(probe_rises_t *r, probe_rise_outcome_t outcome);

// --- the wakes' count (program 4) ----------------------------------------------------

// CHOICE: a series' wakes. At 3 s each (power_probe.c) a minute, and an average of
// twenty.
#define PROBE_WAKES 20u

// A series of deep sleeps, in RTC memory through them. Times in microseconds: `boot`
// from when the timer was to wake the chip to app_main(), `app` the part of it after
// ESP-IDF started its own timer -- the rest is the ROM's and the bootloader's.
typedef struct {
    uint32_t magic;
    uint16_t version;
    uint8_t step;  // the series'
    uint8_t left;  // wakes still to come
    uint8_t count;
    uint8_t looks_ok;
    uint8_t pad[6];
    uint64_t due_us;  // the RTC timer's time the next wake is due at
    uint32_t boot_min_us;
    uint32_t boot_max_us;
    uint32_t boot_sum_us;
    uint32_t app_sum_us;
    uint32_t check;
} probe_wakes_t;

// A new series of `step`, PROBE_WAKES to come.
void probe_wakes_init(probe_wakes_t *w, probe_step_t step);
// A series under way: whole, and wakes left.
bool probe_wakes_under_way(const probe_wakes_t *w);
// Whole, under way or over: what it counted may be told.
bool probe_wakes_valid(const probe_wakes_t *w);
// The chip about to sleep until `due_us`.
void probe_wakes_sleep(probe_wakes_t *w, uint64_t due_us);
// Woken, and in app_main() at `now_us`, `app_us` after ESP-IDF's timer started. True:
// back to sleep; false: that was the last.
bool probe_wakes_woke(probe_wakes_t *w, uint64_t now_us, uint64_t app_us);
// The wake's look at the SCD41 was answered.
void probe_wakes_looked(probe_wakes_t *w);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_POWER_PROBE_PLAN_H
