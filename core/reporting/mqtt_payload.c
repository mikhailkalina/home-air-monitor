// SPDX-License-Identifier: Apache-2.0

#include "reporting/mqtt_payload.h"

#include "recording/record_format.h"
#include "reporting/json_writer.h"
#include "text/text_append.h"

// A quantity left out has no key and is not in the message: the VOC index,
// which no source provides.
static const struct {
    const char *key;
    const char *status_key;
} KEYS[QUANTITY_COUNT] = {
    [QUANTITY_TEMPERATURE] = {"temperature", "temperature_status"},
    [QUANTITY_HUMIDITY] = {"humidity", "humidity_status"},
    [QUANTITY_PRESSURE] = {"pressure", "pressure_status"},
    [QUANTITY_CO2] = {"co2", "co2_status"},
    [QUANTITY_IAQ] = {"iaq", "iaq_status"},
    [QUANTITY_GAS_RESISTANCE] = {"gas_resistance", "gas_resistance_status"},
};

const char *mqtt_payload_key(quantity_t quantity)
{
    return ((unsigned)quantity < (unsigned)QUANTITY_COUNT) ? KEYS[quantity].key : NULL;
}

const char *mqtt_payload_status_key(quantity_t quantity)
{
    return ((unsigned)quantity < (unsigned)QUANTITY_COUNT) ? KEYS[quantity].status_key : NULL;
}

// A value and its status. Only VAL_OK publishes a number; one that cannot be
// written as a JSON number is an error, as measurement_ok() would have
// called it.
static void put_value(json_writer_t *w, const measurement_f32_t *m, quantity_t quantity)
{
    const unsigned decimals = record_decimals(quantity);
    value_status_t status = m->status;
    if (status == VAL_OK && !text_fixed_representable((double)m->value, decimals)) {
        status = VAL_ERROR;
    }
    if (status == VAL_OK) {
        json_member_fixed(w, KEYS[quantity].key, (double)m->value, decimals);
    } else {
        json_member_null(w, KEYS[quantity].key);
    }
    json_member_string(w, KEYS[quantity].status_key, record_status_word(status));
}

// IAQ's accuracy; "" is ACC_NOT_REPORTED, or a value outside the scale: no
// verdict.
static void put_iaq_accuracy(json_writer_t *w, value_accuracy_t accuracy)
{
    const char *word = record_accuracy_word(accuracy);
    if (word[0] == '\0') {
        json_member_null(w, MQTT_PAYLOAD_IAQ_ACCURACY_KEY);
    } else {
        json_member_string(w, MQTT_PAYLOAD_IAQ_ACCURACY_KEY, word);
    }
}

// A whole number, null for anything but VAL_OK.
static void put_whole(json_writer_t *w, const char *key, const measurement_f32_t *m)
{
    if (m->status == VAL_OK && text_fixed_representable((double)m->value, 0u)) {
        json_member_fixed(w, key, (double)m->value, 0u);
    } else {
        json_member_null(w, key);
    }
}

static void put_supply(json_writer_t *w, const mqtt_state_t *state)
{
    if (state->power_source == POWER_SOURCE_USB) {
        json_member_null(w, MQTT_PAYLOAD_BATTERY_KEY);
    } else {
        put_whole(w, MQTT_PAYLOAD_BATTERY_KEY, &state->battery_percent);
    }
    put_whole(w, MQTT_PAYLOAD_BATTERY_MV_KEY, &state->battery_mv);
    if (state->power_source == POWER_SOURCE_UNKNOWN) {
        json_member_null(w, MQTT_PAYLOAD_POWER_SOURCE_KEY);
    } else {
        json_member_string(w, MQTT_PAYLOAD_POWER_SOURCE_KEY,
                           power_source_name(state->power_source));
    }
}

// Closes the message; its length, or 0 and nothing usable.
static size_t finish(json_writer_t *w)
{
    json_object_close(w);
    const size_t len = json_end(w);
    if (len == 0u && w->cap > 0u) {
        w->buf[0] = '\0';
    }
    return len;
}

size_t mqtt_payload_state(char *dst, size_t cap, const mqtt_state_t *state)
{
    json_writer_t w;
    json_begin(&w, dst, cap);
    json_object_open(&w);
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        if (KEYS[q].key == NULL) {
            continue;
        }
        put_value(&w, &state->air.by_quantity[q], (quantity_t)q);
        if ((quantity_t)q == QUANTITY_IAQ) {
            put_iaq_accuracy(&w, state->air.iaq.accuracy);
        }
    }
    put_supply(&w, state);
    if (state->has_rssi) {
        json_member_i64(&w, MQTT_PAYLOAD_RSSI_KEY, state->rssi_dbm);
    } else {
        json_member_null(&w, MQTT_PAYLOAD_RSSI_KEY);
    }
    json_member_u64(&w, MQTT_PAYLOAD_UPTIME_KEY, state->uptime_s);
    return finish(&w);
}

size_t mqtt_payload_firmware(char *dst, size_t cap, const char *running, const char *offered,
                             bool installing)
{
    json_writer_t w;
    json_begin(&w, dst, cap);
    json_object_open(&w);
    json_member_string(&w, "installed_version", running);
    json_member_string(&w, "latest_version", (offered != NULL) ? offered : running);
    json_member_bool(&w, "in_progress", installing);
    return finish(&w);
}
