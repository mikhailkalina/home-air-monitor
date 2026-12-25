// SPDX-License-Identifier: Apache-2.0
//
// The sensor manager of docs/architecture.md 6.3: it drives every
// sensor_source_t through its life cycle (ports/port_sensor.h), keeps each
// source's latest sample, and merges them into one air_sample_t, a quantity at
// a time, by a priority the composition gives it.
//
// What it promises (docs/requirements.md 15.1, docs/adr/0017-sensor-manager.md):
//
//   * a failing source never stops the others. Each source has its own
//     schedule, and nothing here waits: init() is the only call that may take
//     a while, and only as long as the driver's own power-up and reset times.
//   * a failure is visible. What the failing source measures becomes
//     VAL_ERROR at once; where the priority names another source for a
//     quantity, the merge takes that one instead, and gives the quantity back
//     when the first recovers.
//   * a source that keeps failing is started over. After
//     failures_before_reinit failures in a row -- a read refused, a start
//     refused, or a measurement that never arrives -- the manager calls its
//     init() again, after a backoff that doubles up to a ceiling, so an
//     unplugged sensor costs one attempt per backoff period and is found
//     again when it is plugged back, without a reboot.
//   * a source that corrects its readings for conditions measured elsewhere
//     (sensor_source_t::set_ambient, docs/adr/0018) gets them handed over:
//     after it is initialised, and again whenever they have moved by more
//     than a threshold.
//   * a source may be slow. Its reading is good until the one after its next is
//     due, however long that is, and between two of them a quantity moves with
//     every reading of another source, where the priority names one (docs/adr/0049).
//
// Which source is which is not written here. The composition registers the
// sources with their ids and says, per quantity, which ids to prefer
// (sensor_manager_set_priority()); a quantity with no priority takes the
// sources in the order they were added. The core knows that temperature may come
// from two places, not that one of them is a BME68x.
//
// Like update_policy, the module is pure: no allocation, no stdio, and every
// "now" from the port_clock handed to sensor_manager_init(). It logs state
// changes -- a source failing, recovering, being started over -- through
// port_log, once per change rather than once per poll.

#ifndef HAC_CORE_SENSING_SENSOR_MANAGER_H
#define HAC_CORE_SENSING_SENSOR_MANAGER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "domain/measurement.h"
#include "hal_status.h"
#include "port_clock.h"
#include "port_log.h"
#include "port_sensor.h"

#ifdef __cplusplus
extern "C" {
#endif

// The board has two sensors; four leaves room for one more and a stand-in.
#define SENSOR_MANAGER_MAX_SOURCES 4u

// Returned by sensor_manager_poll() when no source is registered.
#define SENSOR_MANAGER_NO_DEADLINE UINT64_MAX

// CHOICE: how often a source is asked for a measurement unless its
// composition says otherwise. Requirements 11.2 asks for a sensor read every
// 5 to 30 s on USB power; 5 s is the SCD4x's own periodic interval (its
// datasheet, 3.6.1), so nothing is read faster than the CO2 sensor produces.
#define SENSOR_MANAGER_DEFAULT_INTERVAL_MS 5000u

// CHOICE: a reading older than this is VAL_STALE (requirements 9.2), and
// loses the merge to a fresh one from a lower-priority source. Six default
// intervals: one missed read is not an alarm, a stopped sensor is within half
// a minute. A source whose own interval is longer than half of it is given two of
// those instead: one missed read is no alarm at any pace.
#define SENSOR_MANAGER_DEFAULT_MAX_AGE_MS 30000u

// CHOICE: a measurement still not delivered this long after the cycle began
// is a failure, though the source only ever said "not yet" -- a sensor that
// stopped producing data is otherwise never started over. As long as a
// reading stays fresh, so what the stalled source measures goes from VAL_STALE to
// VAL_ERROR rather than straight from VAL_OK. A source that said, as it was
// started, that it would take longer than half of this is given twice what it
// said: BSEC's next call may be minutes away.
#define SENSOR_MANAGER_DEFAULT_STALL_TIMEOUT_MS 30000u

// CHOICE: failures in a row before the source is initialised again. One
// glitch on a shared bus is retried at the next interval; the third in a row
// means the sensor is not what the driver thinks it is any more.
#define SENSOR_MANAGER_DEFAULT_FAILURES_BEFORE_REINIT 3u

// CHOICE: how soon after a failure a source is asked again, if its own interval
// is longer: a glitch, or a sensor pulled out, must not cost a source measured
// every five minutes a quarter of an hour. The default interval, so a source at
// that pace is asked no more often failing than working.
#define SENSOR_MANAGER_DEFAULT_FAILURE_RETRY_MS SENSOR_MANAGER_DEFAULT_INTERVAL_MS

// CHOICE: the backoff before a re-init, doubling from the first to the
// ceiling for as long as no reading succeeds. The ceiling trades two costs
// against each other (docs/adr/0017-sensor-manager.md): how long a sensor
// plugged back in waits to be found, and what an absent one costs -- on the
// board, each attempt at an absent sensor is a few failed transfers and the
// ESP-IDF I2C driver's error lines for each. At 120 s an absent sensor is
// tried 30 times an hour and a replugged one is back within two minutes.
#define SENSOR_MANAGER_DEFAULT_BACKOFF_FIRST_MS 5000u
#define SENSOR_MANAGER_DEFAULT_BACKOFF_MAX_MS 120000u

// CHOICE: the soonest a source that said "not yet" (HAL_ERR_NOT_READY from
// read(), HAL_ERR_BUSY from start()) is asked again when its ready_in_ms()
// does not name a later time. A floor, so a source that answers "not yet"
// with ready_in_ms() == 0 cannot make the caller spin.
#define SENSOR_MANAGER_DEFAULT_RETRY_MS 100u

// CHOICE: how far the merged pressure must move before it is handed to the
// sources that compensate for it again. The SCD4x takes it in whole hPa (its
// datasheet, 3.7.5), so a smaller step changes nothing it computes.
#define SENSOR_MANAGER_DEFAULT_PRESSURE_DELTA_HPA 1.0f

// CHOICE: how far apart two sources' readings may lie and still be of one moment, from which
// the one's number then moves with the other's (docs/adr/0049, third amendment). On a battery
// both are read in one wake, the SCD41's single shot some 2 s after BSEC's measurement, and
// 15 s after it at most: what a wake waits for, and a shot's length. On USB the SCD41's last
// reading is 5 s old at most. A source that is itself read this often moves with no other: its
// own next reading is as near.
#define SENSOR_MANAGER_BESIDE_MS 15000u

typedef struct {
    uint32_t max_age_ms;
    uint32_t stall_timeout_ms;
    uint32_t failures_before_reinit;  // at least 1
    uint32_t failure_retry_ms;
    uint32_t backoff_first_ms;
    uint32_t backoff_max_ms;
    uint32_t retry_ms;
    float pressure_delta_hpa;
} sensor_manager_config_t;

// Where one source is in its life cycle.
typedef enum {
    SENSOR_SLOT_UNINIT = 0,  // init() not tried yet
    SENSOR_SLOT_IDLE,        // initialised; the next start() is due at due_ms
    SENSOR_SLOT_MEASURING,   // started; read() is due at due_ms
    SENSOR_SLOT_BACKOFF,     // failing; init() again at due_ms
} sensor_slot_state_t;

// One registered source and what the manager knows about it. Public so a
// composition can log it and a test can inspect it; written only by this
// module.
typedef struct {
    sensor_source_t *source;
    uint32_t interval_ms;

    sensor_slot_state_t state;
    uint64_t due_ms;            // when this slot next needs a call
    uint64_t next_start_ms;     // the next cycle's start, interval_ms after this one's
    uint64_t cycle_started_ms;  // when the measurement now awaited was first asked for
    bool in_cycle;              // cycle_started_ms is set
    uint32_t said_ms;           // how long the source said that it would take
    bool interval_told;         // the source knows interval_ms (its set_interval())

    uint32_t consecutive_failures;  // since the last successful read
    uint32_t reinit_attempts;       // re-inits since the last successful read
    uint64_t failed_ms;             // the last failure
    bool failing;                   // a failure was logged and no read succeeded since
    bool ever_ready;                // init() has succeeded at least once

    // The latest sample, restricted to the source's capabilities, each of them
    // VAL_ERROR after a failure.
    sensor_sample_t sample;

    // What the source that each quantity moves with until this one's next sample read at
    // the moment of this sample; VAL_UNAVAILABLE where there is no such reading.
    air_sample_t beside;

    // Its readings before this moment are not set against later ones: it was told of
    // another interval then, and may measure another way since (its set_interval()).
    uint64_t alike_from_ms;

    // What set_ambient() was last handed since the last init().
    bool ambient_sent;
    float ambient_pressure_hpa;

    // Counters, for tests and logs.
    uint32_t inits;  // init() calls, successful or not
    uint32_t reads;  // successful reads
    uint32_t failures;
} sensor_manager_slot_t;

typedef struct {
    const port_clock_t *clock;
    const port_log_t *log;  // may be NULL
    sensor_manager_config_t cfg;

    sensor_manager_slot_t slots[SENSOR_MANAGER_MAX_SOURCES];
    size_t count;

    // Per quantity: source ids, most preferred first; 0 ends the list.
    uint8_t priority[QUANTITY_COUNT][SENSOR_MANAGER_MAX_SOURCES];

    // How each number of the last merge goes on, for the diagnostics screen and the log.
    measurement_follow_t follows[QUANTITY_COUNT];

    // Each number as it was last moved with another source: where it stands when it can move
    // no further. VAL_UNAVAILABLE for one that never was.
    air_sample_t moved;
} sensor_manager_t;

// The defaults above.
sensor_manager_config_t sensor_manager_config_default(void);

// An empty manager. `clock` and `cfg` are required (the clock is kept by
// pointer, so it must outlive the manager); `log` may be NULL.
void sensor_manager_init(sensor_manager_t *m, const port_clock_t *clock, const port_log_t *log,
                         const sensor_manager_config_t *cfg);

// Registers `source`, to be measured every `interval_ms`. Nothing is called on
// it yet: the first sensor_manager_poll() initialises it. The source must
// outlive the manager. HAL_ERR_INVALID_ARG for a NULL source, an id of 0 (it
// means "no source" in a measurement), an id already registered, or an
// interval of 0; HAL_ERR_NO_MEM when SENSOR_MANAGER_MAX_SOURCES are already
// registered.
hal_status_t sensor_manager_add(sensor_manager_t *m, sensor_source_t *source, uint32_t interval_ms);

// Which sources to take `quantity` from, most preferred first: `count` source
// ids, at most SENSOR_MANAGER_MAX_SOURCES. An id not registered, or whose
// source lacks the capability, is skipped when the merge runs, so the order
// may name a source added later. HAL_ERR_INVALID_ARG for an id of 0, a quantity
// out of range or too many ids.
hal_status_t sensor_manager_set_priority(sensor_manager_t *m, quantity_t quantity,
                                         const uint8_t *ids, size_t count);

// Calls whatever is due -- init(), start(), read(), set_ambient() -- then
// writes the merge of what the sources have into `merged`, every quantity of
// it. Returns the point on the clock at which it next needs to be called, and
// never one that has already passed: the caller waits until then, or until
// something else wakes it. Calling earlier is harmless.
//
// The call takes time -- the drivers wait out their sensors' command times
// on the clock -- so the values it writes are stamped later than the moment
// it was called. A caller that sets them against the clock afterwards must read
// it again first: against the earlier time every fresh value would be "from the
// future", of unknown age.
//
// The merge, per quantity: among the sources the priority names (or all, in the
// order added), the one whose value is best -- VAL_OK, then VAL_STALE (aged
// with max_age_ms, or two intervals of its source), then VAL_WARMUP, then VAL_ERROR, then
// VAL_UNAVAILABLE -- and of equals the one named first.
//
// If that one is VAL_OK and is not read every few seconds itself (SENSOR_MANAGER_BESIDE_MS),
// the value moves from its last reading to its next with the source named after it: its own
// number, plus what the other's has changed by since the two were read together. The
// level stays the preferred sensor's, whose id the value keeps; the time is the
// other one's. Two sensors that disagree by half a degree so never alternate
// on the screen. While the other one has no good reading, or had none beside the preferred
// one's, or was told of another interval since, the number stands: where it was moved to last,
// or as the preferred one read it. Which of these it was is in `follows`.
uint64_t sensor_manager_poll(sensor_manager_t *m, air_sample_t *merged);

// --- the pace, set by whoever knows the supply (core/app/duty_cycle.h) ------------

// `id` is measured every `interval_ms` from here on, counted from the start of its
// last measurement, and told so. Nothing changes for the interval it has. False for
// an id not registered or an interval of 0.
bool sensor_manager_set_interval(sensor_manager_t *m, uint8_t id, uint32_t interval_ms);

// A measurement of `id` besides the regular ones, at the next poll: they go on when
// they were due. Nothing happens unless the source is idle.
void sensor_manager_measure_now(sensor_manager_t *m, uint8_t id);

// The next regular measurement of `id` moved to `at_ms`, and those after it with it.
// Nothing happens unless the source is idle.
void sensor_manager_move_next(sensor_manager_t *m, uint8_t id, uint64_t at_ms);

// The source's look() if it is idle and not failing: HAL_ERR_NOT_READY if it is not,
// HAL_ERR_UNSUPPORTED if it has none. `out` is what it saw, and nothing else here
// knows of it: no reading, no failure.
hal_status_t sensor_manager_look(sensor_manager_t *m, uint8_t id, sensor_sample_t *out);

// Whether a source is measuring and will be read within `within_ms`.
bool sensor_manager_measuring(const sensor_manager_t *m, uint64_t now_ms, uint32_t within_ms);

// When the slot registered `index`-th is worth waking a sleeping device for: when its
// source can measure next, which BSEC's says itself. One that is started over again
// and again is not worth it by itself: it rides along, or waits for its interval.
// SENSOR_MANAGER_NO_DEADLINE past the last slot.
uint64_t sensor_manager_wake_ms(const sensor_manager_t *m, size_t index, uint64_t now_ms);

// The slot `quantity` is taken from while its source works: the first its priority
// names that measures it. NULL if there is none.
const sensor_manager_slot_t *sensor_manager_preferred(const sensor_manager_t *m,
                                                      quantity_t quantity);

// --- through a deep sleep (docs/adr/0051-what-survives-a-deep-sleep.md) ---------

// CHOICE: room for what the sources of one device need to go on, all together
// (sensor_source_t's suspend()): BSEC's whole instance with its source's own, some
// 1,550 bytes, and a few dozen for each of the others.
#define SENSOR_MANAGER_STATES_BYTES 2048u

typedef struct {
    size_t count;
    struct {
        uint8_t id;                  // the source's
        uint16_t state_bytes;        // of its state in `states`; 0: it starts over
        sensor_manager_slot_t slot;  // but its source, the new setup's
    } slots[SENSOR_MANAGER_MAX_SOURCES];
    air_sample_t moved;
    uint8_t states[SENSOR_MANAGER_STATES_BYTES];  // one after another, in that order
} sensor_manager_kept_t;

// Before the sleep: every source suspended, and what the manager and they go on
// with in `out`. HAL_ERR_BUSY while a source is measuring: nothing is to be put to
// sleep yet, and the next poll goes on as if this had not been called. Nothing else
// is in the way of a sleep: a source that failed to suspend, or that had no room
// left, is started over after it.
hal_status_t sensor_manager_suspend(sensor_manager_t *m, sensor_manager_kept_t *out);

// For a sleep that no measurement is to end, once sensor_manager_suspend() has returned
// HAL_OK with `kept`: every sensor that has less to draw than idle is put to that. Its source
// starts over when it is polled next, at once, after the sleep or without it. A sensor that
// refuses is left idle, and is in the way of nothing; one that was failing is not asked.
void sensor_manager_power_down(sensor_manager_t *m, sensor_manager_kept_t *kept);

// The sleep did not come after all.
void sensor_manager_stay_awake(sensor_manager_t *m);

// After it: a manager just set up, its sources added, goes on as if it had not
// slept. A source with nothing to go on with, or that refuses what it is given, is
// initialised when it is due next, its last reading good until it is too old; one
// that was not there before is initialised at once.
void sensor_manager_resume(sensor_manager_t *m, const sensor_manager_kept_t *kept);

// The slot registered `index`-th, or NULL past the last.
const sensor_manager_slot_t *sensor_manager_slot(const sensor_manager_t *m, size_t index);

// Stable, allocation-free names for logs. Never NULL.
const char *sensor_manager_slot_state_name(sensor_slot_state_t state);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_SENSING_SENSOR_MANAGER_H
