// SPDX-License-Identifier: Apache-2.0

#include "sim_sensors.h"

#include <stdio.h>
#include <string.h>

#include "bme68x_limits.h"
#include "board_config.h"  // plain data: where the board's sensors answer
#include "hal_status.h"
#include "recording/record_files.h"

// The sources' ids, which every measurement carries as its source_id, and
// which the priorities below are written in -- the same two the firmware
// gives the same two sensors.
#define SIM_CO2_SOURCE_ID 1u  // the SCD41, or its replay stand-in
#define SIM_ENV_SOURCE_ID 2u  // the BME68x, or its replay stand-in

// CHOICE: how often both are read on a battery (docs/phase-5-plan.md).
#define SIM_BATTERY_INTERVAL_MS 300000u

// The tags the two sources' recordings carry in their file names, the
// firmware's: what --record writes and what --recording reads a file's
// source from.
#define SIM_CO2_RECORDING_TAG "scd4x"
#define SIM_ENV_RECORDING_TAG "bme68x"

static const sensor_caps_t CO2_CAPS =
    (sensor_caps_t)(SENS_CAP_CO2 | SENS_CAP_TEMPERATURE | SENS_CAP_HUMIDITY);
static const sensor_caps_t ENV_CAPS = (sensor_caps_t)(SENS_CAP_TEMPERATURE | SENS_CAP_HUMIDITY |
                                                      SENS_CAP_PRESSURE | SENS_CAP_GAS_RES);

static bool id_taken(const sim_sensors_rig_t *r, uint8_t id)
{
    for (size_t i = 0u; i < r->count; ++i) {
        if (r->sources[i]->id == id) {
            return true;
        }
    }
    return false;
}

static void add_source(sim_sensors_rig_t *r, replay_source_t *rs)
{
    r->accuracy_caps[r->count] = replay_timeline_accuracy_caps(&rs->timeline);
    r->sources[r->count++] = &rs->port;
}

// The source a recording came from, by the tag in its name -- the board's
// names (core/recording/record_files.h): <key>_<tag>[_<n>].csv.
static bool recording_source_id(const char *path, uint8_t *id)
{
    const char *base = path;
    for (const char *p = path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    record_name_t name;
    if (!record_name_parse(base, &name)) {
        return false;
    }
    if (strcmp(name.tag, SIM_CO2_RECORDING_TAG) == 0) {
        *id = SIM_CO2_SOURCE_ID;
        return true;
    }
    if (strcmp(name.tag, SIM_ENV_RECORDING_TAG) == 0) {
        *id = SIM_ENV_SOURCE_ID;
        return true;
    }
    return false;
}

// A recording replays as the source that wrote it, claiming what its header
// shows. Interpolated like a scenario: between BSEC's rows, 300 s apart, the
// temperature and the humidity go in a line to the next one, where on the board
// they moved with the SCD41 (docs/adr/0049).
static bool add_recording(sim_sensors_rig_t *r, const char *path, const port_clock_t *clock)
{
    uint8_t id = 0u;
    if (!recording_source_id(path, &id)) {
        fprintf(stderr,
                "%s: cannot tell which sensor recorded it -- a recording's name ends in _%s.csv "
                "or _%s.csv (optionally _<n> before .csv), as the board writes it\n",
                path, SIM_CO2_RECORDING_TAG, SIM_ENV_RECORDING_TAG);
        return false;
    }
    if (id_taken(r, id)) {
        fprintf(stderr, "%s: another file already plays that sensor\n", path);
        return false;
    }
    replay_source_t *rs = &r->recordings[r->recording_count];
    const hal_status_t st = replay_source_init(rs, path, (sensor_caps_t)0, id, clock, true);
    if (st != HAL_OK) {
        fprintf(stderr, "cannot load %s (status %d)\n", path, (int)st);
        return false;
    }
    rs->port.caps = replay_timeline_caps(&rs->timeline);
    r->recording_count++;
    add_source(r, rs);

    const uint64_t first = rs->timeline.first_utc_ms;
    if (first != 0u && (r->earliest_utc_ms == 0u || first < r->earliest_utc_ms)) {
        r->earliest_utc_ms = first;
    }
    return true;
}

// Replay: the CO2 file stands in for the SCD41, with the SCD41's three
// quantities, so the fallback of architecture 6.3 has something to fall back
// on; a column the file lacks is simply VAL_UNAVAILABLE. Recordings come
// first, so a scenario file cannot take a sensor a recording plays.
static bool build_replay(sim_sensors_rig_t *r, const sim_args_t *args, const port_clock_t *clock)
{
    for (size_t i = 0u; i < args->recording_count; ++i) {
        if (!add_recording(r, args->recordings[i], clock)) {
            return false;
        }
    }
    if (args->scenario_co2 != NULL) {
        if (id_taken(r, SIM_CO2_SOURCE_ID)) {
            fprintf(stderr, "--scenario-co2 and a _%s recording both play the SCD41\n",
                    SIM_CO2_RECORDING_TAG);
            return false;
        }
        const hal_status_t st = replay_source_init(&r->co2_replay, args->scenario_co2, CO2_CAPS,
                                                   SIM_CO2_SOURCE_ID, clock, true);
        if (st != HAL_OK) {
            fprintf(stderr, "cannot load %s (status %d)\n", args->scenario_co2, (int)st);
            return false;
        }
        add_source(r, &r->co2_replay);
    }
    if (args->scenario_env != NULL) {
        if (id_taken(r, SIM_ENV_SOURCE_ID)) {
            fprintf(stderr, "--scenario-env and a _%s recording both play the BME68x\n",
                    SIM_ENV_RECORDING_TAG);
            return false;
        }
        const hal_status_t st = replay_source_init(&r->env_replay, args->scenario_env, ENV_CAPS,
                                                   SIM_ENV_SOURCE_ID, clock, true);
        if (st != HAL_OK) {
            fprintf(stderr, "cannot load %s (status %d)\n", args->scenario_env, (int)st);
            return false;
        }
        // A file with an iaq column plays IAQ too, as the BSEC firmware's
        // BME68x does; without one the IAQ cell shows gas resistance, as the
        // firmware without BSEC does.
        const unsigned iaq_cap =
            (unsigned)replay_timeline_caps(&r->env_replay.timeline) & (unsigned)SENS_CAP_IAQ;
        r->env_replay.port.caps = (sensor_caps_t)((unsigned)ENV_CAPS | iaq_cap);
        add_source(r, &r->env_replay);
    }
    return true;
}

// The board's own drivers over the bus, at the addresses the sensors have there. On a
// battery the SCD41 measures when it is asked, not all the time.
static void set_up_drivers(sim_sensors_rig_t *r, const sim_args_t *args, const port_clock_t *clock,
                           const port_log_t *log)
{
    if (args->scenario_co2 != NULL) {
        const scd4x_source_config_t cfg = {
            .bus = adp_i2c_fake_port(&r->bus),
            .clock = clock,
            .log = log,
            .address = BOARD_SCD4X_I2C_ADDRESS,
            .id = SIM_CO2_SOURCE_ID,
            .mode = args->deep_sleep ? SCD4X_MODE_SINGLE_SHOT : SCD4X_MODE_PERIODIC,
        };
        (void)scd4x_source_setup(&r->scd4x, &cfg);
    }
    if (args->scenario_env != NULL) {
        const bme68x_source_config_t cfg = {
            .bus = adp_i2c_fake_port(&r->bus),
            .clock = clock,
            .log = log,
            .address = BOARD_BME68X_I2C_ADDRESS,
            .id = SIM_ENV_SOURCE_ID,
        };
        (void)bme68x_source_setup(&r->bme68x, &cfg);
    }
}

// Fake I2C: a model on the bus for each scenario given, measuring the room the files
// describe, and the board's own driver reading it. The BME680's die runs warmer than
// the room by exactly what its driver takes off, so the screen shows the room in both
// modes.
static bool build_fake_i2c(sim_sensors_rig_t *r, const sim_args_t *args,
                           adp_clock_virtual_t *vclock, const port_log_t *log)
{
    const hal_status_t st = scenario_world_init(&r->world, args->scenario_co2, args->scenario_env,
                                                true, HAC_BME68X_SELF_HEATING_C);
    if (st != HAL_OK) {
        fprintf(stderr, "cannot load the scenario files (status %d)\n", (int)st);
        return false;
    }
    r->world_loaded = true;
    adp_i2c_fake_init(&r->bus, vclock);

    if (args->scenario_co2 != NULL) {
        scd41_model_init(&r->scd41, vclock->now_ms);
        (void)adp_i2c_fake_attach(&r->bus, BOARD_SCD4X_I2C_ADDRESS, scd41_model_port(&r->scd41));
        r->sources[r->count++] = &r->scd4x.port;
    }
    if (args->scenario_env != NULL) {
        bme680_model_init(&r->bme680, vclock->now_ms);
        (void)adp_i2c_fake_attach(&r->bus, BOARD_BME68X_I2C_ADDRESS, bme680_model_port(&r->bme680));
        r->sources[r->count++] = &r->bme68x.port;
    }
    set_up_drivers(r, args, adp_clock_virtual_port(vclock), log);
    scenario_world_attach(&r->world, (args->scenario_co2 != NULL) ? &r->scd41 : NULL,
                          (args->scenario_env != NULL) ? &r->bme680 : NULL);
    return true;
}

void sim_sensors_reboot(sim_sensors_rig_t *r, const sim_args_t *args, const port_clock_t *clock,
                        const port_log_t *log)
{
    if (args->sensors == SIM_SENSORS_FAKE_I2C) {
        if (args->scenario_co2 != NULL) {
            // Sensirion's driver has one static instance, which a boot frees too.
            r->scd4x.port.deinit(&r->scd4x.port);
        }
        memset(&r->scd4x, 0, sizeof(r->scd4x));
        memset(&r->bme68x, 0, sizeof(r->bme68x));
        set_up_drivers(r, args, clock, log);
        return;
    }
    replay_source_forget(&r->co2_replay);
    replay_source_forget(&r->env_replay);
    for (size_t i = 0u; i < r->recording_count; ++i) {
        replay_source_forget(&r->recordings[i]);
    }
}

bool sim_sensors_build(sim_sensors_rig_t *r, const sim_args_t *args, adp_clock_virtual_t *vclock,
                       const port_log_t *log)
{
    return (args->sensors == SIM_SENSORS_FAKE_I2C)
               ? build_fake_i2c(r, args, vclock, log)
               : build_replay(r, args, adp_clock_virtual_port(vclock));
}

// The priorities of architecture 6.3: temperature and humidity from the
// BME68x, the SCD41 as fallback; CO2 from the SCD41 alone; pressure, gas and
// IAQ from the BME68x alone. Same as the firmware's.
static void set_priorities(sensor_manager_t *m)
{
    static const uint8_t prefer_env[] = {SIM_ENV_SOURCE_ID, SIM_CO2_SOURCE_ID};
    static const uint8_t only_env[] = {SIM_ENV_SOURCE_ID};
    static const uint8_t only_co2[] = {SIM_CO2_SOURCE_ID};
    (void)sensor_manager_set_priority(m, QUANTITY_TEMPERATURE, prefer_env, 2u);
    (void)sensor_manager_set_priority(m, QUANTITY_HUMIDITY, prefer_env, 2u);
    (void)sensor_manager_set_priority(m, QUANTITY_PRESSURE, only_env, 1u);
    (void)sensor_manager_set_priority(m, QUANTITY_CO2, only_co2, 1u);
    (void)sensor_manager_set_priority(m, QUANTITY_GAS_RESISTANCE, only_env, 1u);
    (void)sensor_manager_set_priority(m, QUANTITY_IAQ, only_env, 1u);
}

void sim_sensors_compose(sensor_manager_t *m, const sim_sensors_rig_t *r, const sim_args_t *args,
                         const port_clock_t *clock, const port_log_t *log)
{
    const sensor_manager_config_t cfg = sensor_manager_config_default();
    sensor_manager_init(m, clock, log, &cfg);
    for (size_t i = 0u; i < r->count; ++i) {
        (void)sensor_manager_add(m, r->sources[i],
                                 args->deep_sleep ? SIM_BATTERY_INTERVAL_MS
                                                  : SENSOR_MANAGER_DEFAULT_INTERVAL_MS);
    }
    set_priorities(m);
}

void sim_sensors_record(recorder_t *rec, const sim_sensors_rig_t *r)
{
    for (size_t i = 0u; i < r->count; ++i) {
        const uint8_t id = r->sources[i]->id;
        const char *tag = (id == SIM_CO2_SOURCE_ID) ? SIM_CO2_RECORDING_TAG : SIM_ENV_RECORDING_TAG;
        (void)recorder_add_source(rec, id, tag, r->accuracy_caps[i]);
    }
}

sensor_caps_t sim_sensors_caps(const sim_sensors_rig_t *r)
{
    unsigned caps = 0u;
    for (size_t i = 0u; i < r->count; ++i) {
        caps |= (unsigned)r->sources[i]->caps;
    }
    return (sensor_caps_t)caps;
}

void sim_sensors_dispose(sim_sensors_rig_t *r)
{
    for (size_t i = 0u; i < r->count; ++i) {
        r->sources[i]->deinit(r->sources[i]);
    }
    if (r->world_loaded) {
        scenario_world_dispose(&r->world);
    }
}
