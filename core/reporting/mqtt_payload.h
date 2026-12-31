// SPDX-License-Identifier: Apache-2.0
//
// The state message: one JSON object, every key always present and always in
// this order (docs/adr/0029-mqtt-topics-payload-and-discovery.md):
//
//   {"temperature":23.41,"temperature_status":"ok",
//    "humidity":48.20,"humidity_status":"ok",
//    "pressure":1006.214,"pressure_status":"ok",
//    "co2":812,"co2_status":"ok",
//    "iaq":null,"iaq_status":"warmup","iaq_accuracy":"unreliable",
//    "gas_resistance":153204,"gas_resistance_status":"ok",
//    "battery":87,"battery_mv":3985,"power_source":"battery",
//    "rssi":-61,"uptime":3600}
//
// (one line on the wire, no whitespace). For each quantity it carries:
//
//   <key>          the number, for VAL_OK; null for anything else, VAL_STALE
//                  included -- Home Assistant stamps a state with the time it
//                  arrives, so an old number would enter its history as new.
//                  Null makes HA show "unknown", a gap in its history rather
//                  than a flat line.
//   <key>_status   "ok", "warmup", "stale", "error", "unavailable": the
//                  recordings' words (record_format.h). A VAL_OK value that
//                  is not a finite number, or too large to write, is
//                  published as null with "error" -- what measurement_ok()
//                  would have made of it.
//
// The numbers carry the recordings' decimals (record_decimals()): HA's
// history is a second archive of the same readings. "iaq_accuracy" is the
// source's verdict on IAQ (docs/adr/0021): "unreliable", "low", "medium",
// "high", or null when the source gives none. "rssi" is the Wi-Fi signal in
// dBm while the network is up, null otherwise; "uptime" whole seconds.
//
// The supply (docs/adr/0054-the-cut-off.md): "power_source" is "usb" or "battery", null
// where the device cannot tell. "battery" is the cell's charge in whole percent, null on
// USB, where what is read is the charger's voltage and no cell's -- the screen shows none
// either -- and while the gauge has no good reading. "battery_mv" is that voltage on
// either supply. They have no status: a null "battery" beside "battery" as the source
// says that the gauge has failed.
//
// A quantity this build does not measure is still in the message, null and
// "unavailable": the schema is the same for every build, and Home Assistant
// is told which entities exist by discovery (ha_discovery.h), not by the
// state. The VOC index, which no source provides, is not in it yet; adding a
// key later breaks no reader.
//
// And the firmware's message, on a topic of its own
// (docs/adr/0067-firmware-over-the-network.md), in the words that Home Assistant's `update` reads
// without a template:
//
//   {"installed_version":"v0.6.1","latest_version":"v0.6.2","in_progress":false}
//
// Where nothing newer is offered the latest is the one that runs: without one Home Assistant
// would not know whether there is.

#ifndef HAC_CORE_REPORTING_MQTT_PAYLOAD_H
#define HAC_CORE_REPORTING_MQTT_PAYLOAD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "domain/measurement.h"

#ifdef __cplusplus
extern "C" {
#endif

// Room for any state message mqtt_payload_state() writes, terminator
// included: the longest, every number at the largest text_append_fixed()
// writes, is under 470 bytes (tests/unit/test_mqtt_payload.c holds it).
#define MQTT_PAYLOAD_STATE_MAX 512u

// What the message says: the air, and of the device itself what Home
// Assistant files under diagnostics.
typedef struct {
    air_sample_t air;
    measurement_f32_t battery_percent;
    measurement_f32_t battery_mv;
    power_source_t power_source;
    bool has_rssi;  // the network is up, and rssi_dbm is its signal
    int8_t rssi_dbm;
    uint32_t uptime_s;  // since the device started
} mqtt_state_t;

// Room for any firmware's message, terminator included: the version that runs has 32 characters
// at the most, by the image's own description, and each could need two.
#define MQTT_PAYLOAD_FIRMWARE_MAX 192u

// The keys that are not a quantity's.
#define MQTT_PAYLOAD_IAQ_ACCURACY_KEY "iaq_accuracy"
#define MQTT_PAYLOAD_BATTERY_KEY "battery"
#define MQTT_PAYLOAD_BATTERY_MV_KEY "battery_mv"
#define MQTT_PAYLOAD_POWER_SOURCE_KEY "power_source"
#define MQTT_PAYLOAD_RSSI_KEY "rssi"
#define MQTT_PAYLOAD_UPTIME_KEY "uptime"

// "temperature", "humidity", "pressure", "co2", "iaq", "gas_resistance"; NULL
// for a quantity the message does not carry, or out of range.
const char *mqtt_payload_key(quantity_t quantity);

// The same with "_status".
const char *mqtt_payload_status_key(quantity_t quantity);

// The message for `state` into `dst`, terminated; its length, or 0 when it
// does not fit `cap` (nothing usable is left in `dst` then).
size_t mqtt_payload_state(char *dst, size_t cap, const mqtt_state_t *state);

// The firmware's: the version that runs, the one that is offered or NULL, and whether it is being
// installed. As mqtt_payload_state().
size_t mqtt_payload_firmware(char *dst, size_t cap, const char *running, const char *offered,
                             bool installing);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_REPORTING_MQTT_PAYLOAD_H
