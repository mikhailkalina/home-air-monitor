// SPDX-License-Identifier: Apache-2.0
//
// The simulator's sensors: two ways to the same sensor_source_t
// (docs/architecture.md 5.4). Replay sources play the scenario files, or
// recordings from the board's card, straight into the core; or the real drivers
// -- the SCD4x and BME68x code the board runs -- read device models on the fake
// I2C bus, which measure a room played from the same files
// (platform/host/scenario_world.h). Either way core/sensing/sensor_manager.c
// drives them, with the ids and priorities the firmware gives the same two
// sensors (apps/firmware_esp32/main/main.c).

#ifndef HAC_APPS_SIMULATOR_SIM_SENSORS_H
#define HAC_APPS_SIMULATOR_SIM_SENSORS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "adp_clock_virtual.h"
#include "adp_i2c_fake.h"
#include "bme68x_source.h"
#include "i2c_models/bme680_model.h"
#include "i2c_models/scd41_model.h"
#include "port_clock.h"
#include "port_log.h"
#include "port_sensor.h"
#include "recording/recorder.h"
#include "replay/replay_source.h"
#include "scd4x_source.h"
#include "scenario_world.h"
#include "sensing/sensor_manager.h"
#include "sim_args.h"

#ifdef __cplusplus
extern "C" {
#endif

// The sources' ids, which every measurement carries as its source_id: the same two the
// firmware gives the same two sensors.
#define SIM_CO2_SOURCE_ID 1u  // the SCD41, or its replay stand-in
#define SIM_ENV_SOURCE_ID 2u  // the BME68x, or its replay stand-in

// Everything either mode builds. Keep it static: the drivers' state and the
// device models are too large for comfort on the stack, and the SCD4x driver
// allows one instance per image anyway.
typedef struct {
    // replay mode
    replay_source_t co2_replay;
    replay_source_t env_replay;
    replay_source_t recordings[SIM_MAX_RECORDINGS];
    size_t recording_count;
    uint64_t earliest_utc_ms;  // the earliest first row among the recordings; 0 for none

    // fake-i2c mode
    adp_i2c_fake_t bus;
    scd41_model_t scd41;
    bme680_model_t bme680;
    scenario_world_t world;
    bool world_loaded;
    scd4x_source_t scd4x;
    bme68x_source_t bme68x;

    sensor_source_t *sources[SENSOR_MANAGER_MAX_SOURCES];
    sensor_caps_t accuracy_caps[SENSOR_MANAGER_MAX_SOURCES];  // what each source's file rates
    size_t count;
} sim_sensors_rig_t;

// Loads what `args` names; false, having said why, when it cannot.
bool sim_sensors_build(sim_sensors_rig_t *r, const sim_args_t *args, adp_clock_virtual_t *vclock,
                       const port_log_t *log);

// The chip has just booted, from a deep sleep: the drivers are set up again and know
// nothing; the sensors, or the files that stand in for them, are as they were.
void sim_sensors_reboot(sim_sensors_rig_t *r, const sim_args_t *args, const port_clock_t *clock,
                        const port_log_t *log);

// The sensor manager over them, set up with the priorities, each read as often as the
// board reads it on USB: on a battery the core says.
void sim_sensors_compose(sensor_manager_t *m, const sim_sensors_rig_t *r, const port_clock_t *clock,
                         const port_log_t *log);

// Each source under the tag the board records it by.
void sim_sensors_record(recorder_t *rec, const sim_sensors_rig_t *r);

// What the sources can measure, together.
sensor_caps_t sim_sensors_caps(const sim_sensors_rig_t *r);

void sim_sensors_dispose(sim_sensors_rig_t *r);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_SIMULATOR_SIM_SENSORS_H
