// SPDX-License-Identifier: Apache-2.0
//
// The device on a battery, for days of it in seconds: the core over the board's own
// sensor drivers, whose device models measure a scenario or a room of the test's, a
// panel in memory, a cell, and a broker behind a network. Every wait of the core's loop
// that may be a deep sleep is one: what the chip has in its RAM is wiped, the clock
// jumps, and everything is set up again as a boot does it. What goes on without the chip
// stays: the clock, the sensors, the glass, the storage, the network and the broker.
//
// What a day was is written down, for the test to hold it to something. One rig at a
// time; it checks by itself what is true of every day.

#ifndef HAC_TESTS_BATTERY_RIG_H
#define HAC_TESTS_BATTERY_RIG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app/app_core.h"
#include "app/power_policy.h"
#include "app/update_policy.h"
#include "config/settings.h"
#include "domain/measurement.h"
#include "energy_meter.h"
#include "reporting/reporter.h"

#define BATTERY_RIG_READINGS_MAX 8192u
#define BATTERY_RIG_REDRAWS_MAX 2048u
#define BATTERY_RIG_SLEEP_VERDICTS ((size_t)APP_SLEEP_NOT_STORED + 1u)

// A cell nowhere near any limit.
#define BATTERY_RIG_CELL_MV 3900u

// The room as the sensors have it at a moment.
typedef struct {
    float co2_ppm;
    float temperature_c;
    float humidity_rh;
} battery_rig_air_t;

typedef battery_rig_air_t (*battery_rig_room_fn)(uint64_t at_ms);

typedef struct {
    settings_t settings;
    // The room; NULL: scenarios/co2_spike_meeting.csv and normal_day.csv.
    battery_rig_room_fn room;
    bool reports;  // over MQTT
    // Every deep sleep that the core allows is waited out awake instead, everything kept:
    // what the device that sleeps is held to.
    bool keeps_its_ram;
} battery_rig_config_t;

typedef struct {
    uint64_t at_ms;
    air_reading_t reading;
} battery_rig_reading_t;

typedef struct {
    uint64_t at_ms;
    update_action_t action;
    app_redraw_result_t result;
    uint32_t glass;  // a sum of what the panel shows after it
} battery_rig_redraw_t;

typedef struct {
    battery_rig_reading_t readings[BATTERY_RIG_READINGS_MAX];  // one a step
    size_t reading_count;
    battery_rig_redraw_t redraws[BATTERY_RIG_REDRAWS_MAX];
    size_t redraw_count;

    uint32_t failures;  // of the sensors
    uint32_t looks_that_found;
    uint32_t extra_measurements;
    uint32_t failed_reports;
    uint32_t states;     // state messages the broker took
    uint32_t discovery;  // and discovery configs
    uint32_t wills;
    uint64_t asleep_ms;
    uint32_t verdicts[BATTERY_RIG_SLEEP_VERDICTS];  // app_core_prepare_sleep()'s

    energy_meter_t meter;  // on a battery: what it is charged for
} battery_rig_day_t;

// Power on, the clock at 0, the settings stored. `day` is written until
// battery_rig_end().
void battery_rig_begin(const battery_rig_config_t *cfg, battery_rig_day_t *day);

// Lives until `end_ms`, which may find the device asleep, or awake.
void battery_rig_run_until(uint64_t end_ms);

void battery_rig_end(void);

// Between two runs: the supply, which wakes a sleeping device when it is USB; the
// network; the bus stuck, so that no sensor answers; the panel, every flush of which fails.
void battery_rig_set_supply(power_source_t source, uint16_t cell_mv);
void battery_rig_set_network(bool present);
void battery_rig_hold_bus(bool held);
void battery_rig_break_panel(bool broken);

// The button, which wakes a sleeping device now, whatever it waits for; nothing of an awake
// one.
void battery_rig_press_button(void);

// Home Assistant asks for a setting, as its discovery config says to: the broker keeps it.
void battery_rig_ask(setting_t setting, const char *text);

bool battery_rig_asleep(void);
bool battery_rig_scd41_asleep(void);  // the sensor itself, by its own command
uint64_t battery_rig_now_ms(void);

// The core as it is, or was before the sleep under way.
power_mode_t battery_rig_mode(void);

// What the broker keeps for the status, the state and a setting's command; "" for nothing.
const char *battery_rig_kept_status(void);
const char *battery_rig_kept_state(void);
const char *battery_rig_kept_command(setting_t setting);

#endif  // HAC_TESTS_BATTERY_RIG_H
