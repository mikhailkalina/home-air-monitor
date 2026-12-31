// SPDX-License-Identifier: Apache-2.0
//
// The simulator's command line: what each option may be, and which go together.

#ifndef HAC_APPS_SIMULATOR_SIM_ARGS_H
#define HAC_APPS_SIMULATOR_SIM_ARGS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "sensing/sensor_manager.h"

#ifdef HAC_SIM_MQTT
#include "adp_telemetry_mqtt.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif

// The panel this build targets (docs/hardware/board_notes.md). It reaches the
// core only through port_display, which is why nothing in core/ repeats it.
#define SIM_PANEL_WIDTH 960u
#define SIM_PANEL_HEIGHT 540u

// --recording may be given once per source the manager can hold.
#define SIM_MAX_RECORDINGS SENSOR_MANAGER_MAX_SOURCES

// Where --broker's password comes from: the environment, never the command
// line, where every process listing shows it.
#define SIM_MQTT_PASSWORD_ENV "HAC_MQTT_PASSWORD"

// Room for what --broker and the MQTT client can say is wrong.
#define SIM_MQTT_ERROR_MAX 200u

typedef enum {
    SIM_SENSORS_REPLAY = 0,
    SIM_SENSORS_FAKE_I2C,
} sim_sensors_t;

typedef enum {
    SIM_TELEMETRY_OFF = 0,
    SIM_TELEMETRY_STDOUT,    // the broker model, every message it takes printed
    SIM_TELEMETRY_LOOPBACK,  // the broker model, its sessions and wills printed
    SIM_TELEMETRY_BROKER,    // a real broker, over libmosquitto
} sim_telemetry_mode_t;

typedef struct {
    const char *scenario_co2;
    const char *scenario_env;
    sim_sensors_t sensors;
    const char *frames_dir;
    double time_scale;
    float zoom;
    bool headless;
    uint32_t duration_s;  // 0 = until the window is closed
    bool duration_set;
    bool no_wall_time;
    bool wall_time_pinned;
    uint64_t wall_time_ms;  // the pinned start, when wall_time_pinned
    const char *record_dir;
    const char *recordings[SIM_MAX_RECORDINGS];
    size_t recording_count;
    const char *card_script;  // --card-script, unparsed
    const char *taps;         // --taps, unparsed
    sim_telemetry_mode_t telemetry;
    const char *device_id;        // --device-id, or the simulator's own
    const char *net_script;       // --net-script, unparsed
    const char *firmware_script;  // --firmware-script, unparsed
    const char *broker;           // --broker, as given
    const char *mqtt_user;        // --mqtt-user
    const char *power;            // --power, unparsed
#ifdef HAC_SIM_MQTT
    adp_telemetry_mqtt_url_t broker_url;  // --broker, parsed
#endif
} sim_args_t;

void sim_usage(const char *argv0);

// Returns false on a malformed command line, having said what was wrong.
// --help prints the usage and ends the process.
bool sim_args_parse(int argc, char **argv, sim_args_t *out);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_SIMULATOR_SIM_ARGS_H
