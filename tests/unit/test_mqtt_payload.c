// SPDX-License-Identifier: Apache-2.0
//
// core/reporting/mqtt_payload.c: the state message, byte for byte, for every
// status and every accuracy, for numbers JSON cannot hold, negative and
// negative-zero temperatures, and at the edge of the buffer.
// tests/unit/mqtt_messages_check.py parses the same messages with a real
// JSON parser.

#include "reporting/mqtt_payload.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

#include "hac_test.h"

#define TS 1000u
#define SCD4X 1u
#define BME68X 2u
#define BATTERY 3u

static mqtt_state_t full_state(void)
{
    mqtt_state_t state;
    memset(&state, 0, sizeof(state));
    state.air.temperature_c = measurement_ok(23.41f, TS, BME68X);
    state.air.humidity_rh = measurement_ok(48.2f, TS, BME68X);
    state.air.pressure_hpa = measurement_ok(1006.2144f, TS, BME68X);
    state.air.co2_ppm = measurement_ok(812.0f, TS, SCD4X);
    state.air.iaq = measurement_ok(51.37f, TS, BME68X);
    state.air.iaq.accuracy = ACC_LOW;
    state.air.gas_resistance_ohm = measurement_ok(153204.0f, TS, BME68X);
    state.battery_percent = measurement_ok(87.0f, TS, BATTERY);
    state.battery_mv = measurement_ok(3985.0f, TS, BATTERY);
    state.power_source = POWER_SOURCE_BATTERY;
    state.has_rssi = true;
    state.rssi_dbm = -61;
    state.uptime_s = 3600u;
    return state;
}

static bool contains(const char *haystack, const char *needle)
{
    return strstr(haystack, needle) != NULL;
}

static void a_full_reading_is_every_key_in_order(void)
{
    const mqtt_state_t state = full_state();
    char buf[MQTT_PAYLOAD_STATE_MAX];
    const char *expected = "{\"temperature\":23.41,\"temperature_status\":\"ok\","
                           "\"humidity\":48.20,\"humidity_status\":\"ok\","
                           "\"pressure\":1006.214,\"pressure_status\":\"ok\","
                           "\"co2\":812,\"co2_status\":\"ok\","
                           "\"iaq\":51.37,\"iaq_status\":\"ok\",\"iaq_accuracy\":\"low\","
                           "\"gas_resistance\":153204,\"gas_resistance_status\":\"ok\","
                           "\"battery\":87,\"battery_mv\":3985,\"power_source\":\"battery\","
                           "\"rssi\":-61,\"uptime\":3600}";
    HAC_CHECK_EQ_U64(mqtt_payload_state(buf, sizeof(buf), &state), strlen(expected));
    HAC_CHECK(strcmp(buf, expected) == 0);
}

static void nothing_known_yet_is_every_key_null_and_unavailable(void)
{
    mqtt_state_t state;
    memset(&state, 0, sizeof(state));
    char buf[MQTT_PAYLOAD_STATE_MAX];
    const char *expected = "{\"temperature\":null,\"temperature_status\":\"unavailable\","
                           "\"humidity\":null,\"humidity_status\":\"unavailable\","
                           "\"pressure\":null,\"pressure_status\":\"unavailable\","
                           "\"co2\":null,\"co2_status\":\"unavailable\","
                           "\"iaq\":null,\"iaq_status\":\"unavailable\",\"iaq_accuracy\":null,"
                           "\"gas_resistance\":null,\"gas_resistance_status\":\"unavailable\","
                           "\"battery\":null,\"battery_mv\":null,\"power_source\":null,"
                           "\"rssi\":null,\"uptime\":0}";
    HAC_CHECK_EQ_U64(mqtt_payload_state(buf, sizeof(buf), &state), strlen(expected));
    HAC_CHECK(strcmp(buf, expected) == 0);
}

// Every status of every value: a number for VAL_OK only, the status word
// beside it. A stale value keeps its number on the screen and in the
// recordings, but not here: HA would stamp it with the time it arrived.
static void every_status_of_every_value(void)
{
    static const struct {
        value_status_t status;
        const char *word;
    } STATUSES[] = {
        {VAL_WARMUP, "warmup"},
        {VAL_STALE, "stale"},
        {VAL_ERROR, "error"},
        {VAL_UNAVAILABLE, "unavailable"},
    };
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        const char *key = mqtt_payload_key((quantity_t)q);
        if (key == NULL) {
            continue;  // not in the message: the_quantities_in_the_message()
        }
        for (size_t s = 0u; s < sizeof(STATUSES) / sizeof(STATUSES[0]); ++s) {
            mqtt_state_t state = full_state();
            // The number stays in the measurement, as ageing leaves it.
            state.air.by_quantity[q].status = STATUSES[s].status;

            char buf[MQTT_PAYLOAD_STATE_MAX];
            HAC_CHECK(mqtt_payload_state(buf, sizeof(buf), &state) != 0u);
            char fragment[96];
            fragment[0] = '\0';
            strcat(fragment, "\"");
            strcat(fragment, key);
            strcat(fragment, "\":null,\"");
            strcat(fragment, key);
            strcat(fragment, "_status\":\"");
            strcat(fragment, STATUSES[s].word);
            strcat(fragment, "\"");
            HAC_CHECK(contains(buf, fragment));
            // The other values are untouched.
            HAC_CHECK(contains(buf, (q == QUANTITY_CO2) ? "\"temperature\":23.41"
                                                        : "\"co2\":812,\"co2_status\":\"ok\""));
        }
    }
}

static void every_accuracy_of_iaq(void)
{
    static const struct {
        value_accuracy_t accuracy;
        const char *text;
    } ACCURACIES[] = {
        {ACC_NOT_REPORTED, "\"iaq_accuracy\":null,"},
        {ACC_UNRELIABLE, "\"iaq_accuracy\":\"unreliable\","},
        {ACC_LOW, "\"iaq_accuracy\":\"low\","},
        {ACC_MEDIUM, "\"iaq_accuracy\":\"medium\","},
        {ACC_HIGH, "\"iaq_accuracy\":\"high\","},
        // Outside the scale: no verdict, not an invented one.
        {(value_accuracy_t)99, "\"iaq_accuracy\":null,"},
    };
    for (size_t a = 0u; a < sizeof(ACCURACIES) / sizeof(ACCURACIES[0]); ++a) {
        mqtt_state_t state = full_state();
        state.air.iaq.accuracy = ACCURACIES[a].accuracy;
        char buf[MQTT_PAYLOAD_STATE_MAX];
        HAC_CHECK(mqtt_payload_state(buf, sizeof(buf), &state) != 0u);
        HAC_CHECK(contains(buf, "\"iaq\":51.37,\"iaq_status\":\"ok\","));
        HAC_CHECK(contains(buf, ACCURACIES[a].text));
    }

    // BSEC's accuracy 0: warming up, rated unreliable -- the accuracy still
    // published beside the missing number.
    mqtt_state_t state = full_state();
    state.air.iaq = measurement_status(VAL_WARMUP, TS, BME68X);
    state.air.iaq.accuracy = ACC_UNRELIABLE;
    char buf[MQTT_PAYLOAD_STATE_MAX];
    HAC_CHECK(mqtt_payload_state(buf, sizeof(buf), &state) != 0u);
    HAC_CHECK(
        contains(buf, "\"iaq\":null,\"iaq_status\":\"warmup\",\"iaq_accuracy\":\"unreliable\","));
}

// A VAL_OK that is not a number JSON can hold is published as what
// measurement_ok() would have made of it: an error.
static void nan_infinity_and_overflow_are_errors_not_numbers(void)
{
    const float bad[] = {NAN, INFINITY, -INFINITY, 1e20f};
    for (size_t i = 0u; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        mqtt_state_t state = full_state();
        state.air.temperature_c.value = bad[i];  // VAL_OK, as a buggy source might leave it
        state.air.gas_resistance_ohm.value = bad[i];
        char buf[MQTT_PAYLOAD_STATE_MAX];
        HAC_CHECK(mqtt_payload_state(buf, sizeof(buf), &state) != 0u);
        HAC_CHECK(contains(buf, "\"temperature\":null,\"temperature_status\":\"error\","));
        HAC_CHECK(contains(buf, "\"gas_resistance\":null,\"gas_resistance_status\":\"error\","));
        HAC_CHECK(!contains(buf, "nan") && !contains(buf, "inf"));
    }
}

static void negative_temperatures_and_negative_zero(void)
{
    static const struct {
        float value;
        const char *text;
    } CASES[] = {
        {-12.25f, "\"temperature\":-12.25,"},
        {-0.5f, "\"temperature\":-0.50,"},
        {-0.0f, "\"temperature\":0.00,"},
        {-0.004f, "\"temperature\":0.00,"},  // rounds to zero: never "-0.00"
        {-0.006f, "\"temperature\":-0.01,"},
        {0.004f, "\"temperature\":0.00,"},
        {-40.0f, "\"temperature\":-40.00,"},
    };
    for (size_t i = 0u; i < sizeof(CASES) / sizeof(CASES[0]); ++i) {
        mqtt_state_t state = full_state();
        state.air.temperature_c = measurement_ok(CASES[i].value, TS, BME68X);
        char buf[MQTT_PAYLOAD_STATE_MAX];
        HAC_CHECK(mqtt_payload_state(buf, sizeof(buf), &state) != 0u);
        HAC_CHECK(contains(buf, CASES[i].text));
        HAC_CHECK(!contains(buf, "-0.00"));
    }
}

static void rssi_is_published_only_while_the_network_is_up(void)
{
    mqtt_state_t state = full_state();
    char buf[MQTT_PAYLOAD_STATE_MAX];
    state.rssi_dbm = -128;
    HAC_CHECK(mqtt_payload_state(buf, sizeof(buf), &state) != 0u);
    HAC_CHECK(contains(buf, "\"rssi\":-128,"));
    state.rssi_dbm = 0;
    HAC_CHECK(mqtt_payload_state(buf, sizeof(buf), &state) != 0u);
    HAC_CHECK(contains(buf, "\"rssi\":0,"));
    state.has_rssi = false;
    state.rssi_dbm = -61;
    HAC_CHECK(mqtt_payload_state(buf, sizeof(buf), &state) != 0u);
    HAC_CHECK(contains(buf, "\"rssi\":null,"));
    state.uptime_s = UINT32_MAX;
    HAC_CHECK(mqtt_payload_state(buf, sizeof(buf), &state) != 0u);
    HAC_CHECK(contains(buf, "\"uptime\":4294967295}"));
}

// The supply as the screen has it: a percentage only of a cell.
static void the_supply(void)
{
    static const struct {
        power_source_t source;
        value_status_t status;  // the gauge's
        const char *text;
    } CASES[] = {
        {POWER_SOURCE_BATTERY, VAL_OK,
         "\"battery\":87,\"battery_mv\":3985,\"power_source\":\"battery\","},
        {POWER_SOURCE_BATTERY, VAL_ERROR,
         "\"battery\":null,\"battery_mv\":null,\"power_source\":\"battery\","},
        {POWER_SOURCE_BATTERY, VAL_STALE,
         "\"battery\":null,\"battery_mv\":null,\"power_source\":\"battery\","},
        // The charger's voltage, which is no cell's.
        {POWER_SOURCE_USB, VAL_OK,
         "\"battery\":null,\"battery_mv\":3985,\"power_source\":\"usb\","},
        {POWER_SOURCE_UNKNOWN, VAL_OK, "\"battery\":87,\"battery_mv\":3985,\"power_source\":null,"},
    };
    char buf[MQTT_PAYLOAD_STATE_MAX];
    for (size_t i = 0u; i < sizeof(CASES) / sizeof(CASES[0]); ++i) {
        mqtt_state_t state = full_state();
        state.power_source = CASES[i].source;
        state.battery_percent.status = CASES[i].status;
        state.battery_mv.status = CASES[i].status;
        HAC_CHECK(mqtt_payload_state(buf, sizeof(buf), &state) != 0u);
        HAC_CHECK(contains(buf, CASES[i].text));
    }
    // Whole numbers, and none that JSON cannot hold.
    mqtt_state_t state = full_state();
    state.battery_percent.value = 86.6f;
    state.battery_mv.value = NAN;
    HAC_CHECK(mqtt_payload_state(buf, sizeof(buf), &state) != 0u);
    HAC_CHECK(contains(buf, "\"battery\":87,\"battery_mv\":null,"));
}

static void a_buffer_exactly_large_enough_and_one_byte_short(void)
{
    const mqtt_state_t state = full_state();
    char reference[MQTT_PAYLOAD_STATE_MAX];
    const size_t n = mqtt_payload_state(reference, sizeof(reference), &state);
    HAC_CHECK(n > 0u);

    char buf[MQTT_PAYLOAD_STATE_MAX];
    memset(buf, 'X', sizeof(buf));
    HAC_CHECK_EQ_U64(mqtt_payload_state(buf, n + 1u, &state), n);
    HAC_CHECK(strcmp(buf, reference) == 0);

    memset(buf, 'X', sizeof(buf));
    HAC_CHECK_EQ_U64(mqtt_payload_state(buf, n, &state), 0u);
    HAC_CHECK(buf[0] == '\0');  // nothing that could be sent by mistake
    HAC_CHECK(buf[n] == 'X');   // and nothing written past the buffer

    HAC_CHECK_EQ_U64(mqtt_payload_state(buf, 0u, &state), 0u);
}

// The longest message there can be still fits MQTT_PAYLOAD_STATE_MAX, with
// the margin the header claims.
static void the_longest_message_fits(void)
{
    mqtt_state_t state = full_state();
    // Each at the largest magnitude text_append_fixed() writes for its decimals.
    state.air.temperature_c.value = -9.9e12f;
    state.air.humidity_rh.value = -9.9e12f;
    state.air.pressure_hpa.value = -9.9e11f;
    state.air.co2_ppm.value = -9.9e14f;
    state.air.iaq.value = -9.9e12f;
    state.air.iaq.accuracy = ACC_UNRELIABLE;
    state.air.gas_resistance_ohm.value = -9.9e14f;
    state.battery_percent.value = -9.9e14f;
    state.battery_mv.value = -9.9e14f;
    state.rssi_dbm = INT8_MIN;
    state.uptime_s = UINT32_MAX;
    char buf[MQTT_PAYLOAD_STATE_MAX];
    const size_t numbers = mqtt_payload_state(buf, sizeof(buf), &state);
    HAC_CHECK(numbers > 0u && numbers < 470u);
    HAC_CHECK(!contains(buf, "null,\"temperature_status\""));  // all written as numbers

    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        state.air.by_quantity[q].status = VAL_UNAVAILABLE;
    }
    const size_t words = mqtt_payload_state(buf, sizeof(buf), &state);
    HAC_CHECK(words > 0u && words < 470u);
}

// Every quantity but the VOC index, which no source provides: one added to
// quantity_t is left out only on purpose.
static void the_quantities_in_the_message(void)
{
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        const bool carried = q != (unsigned)QUANTITY_VOC_INDEX;
        HAC_CHECK((mqtt_payload_key((quantity_t)q) != NULL) == carried);
        HAC_CHECK((mqtt_payload_status_key((quantity_t)q) != NULL) == carried);
    }
    HAC_CHECK(mqtt_payload_key(QUANTITY_COUNT) == NULL);
    HAC_CHECK(mqtt_payload_status_key(QUANTITY_COUNT) == NULL);
    HAC_CHECK(strcmp(mqtt_payload_status_key(QUANTITY_GAS_RESISTANCE), "gas_resistance_status") ==
              0);
}

// What Home Assistant's `update` reads: with nothing newer the latest is the one that runs, or
// it would not know whether there is.
static void the_firmwares_message(void)
{
    char buf[MQTT_PAYLOAD_FIRMWARE_MAX];
    const char *none = "{\"installed_version\":\"v0.6.1\",\"latest_version\":\"v0.6.1\","
                       "\"in_progress\":false}";
    HAC_CHECK_EQ_U64(mqtt_payload_firmware(buf, sizeof(buf), "v0.6.1", NULL, false), strlen(none));
    HAC_CHECK(strcmp(buf, none) == 0);
    const char *one = "{\"installed_version\":\"v0.6.1\",\"latest_version\":\"v0.6.2\","
                      "\"in_progress\":true}";
    HAC_CHECK_EQ_U64(mqtt_payload_firmware(buf, sizeof(buf), "v0.6.1", "v0.6.2", true),
                     strlen(one));
    HAC_CHECK(strcmp(buf, one) == 0);

    // One byte short is refused and leaves nothing.
    HAC_CHECK_EQ_U64(mqtt_payload_firmware(buf, strlen(one), "v0.6.1", "v0.6.2", true), 0u);
    HAC_CHECK(buf[0] == '\0');
    // The longest that an image's description holds, each of its characters escaped.
    char longest[32];
    memset(longest, '"', sizeof(longest) - 1u);
    longest[sizeof(longest) - 1u] = '\0';
    HAC_CHECK(mqtt_payload_firmware(buf, sizeof(buf), longest, NULL, false) > 0u);
}

int main(void)
{
    HAC_RUN(a_full_reading_is_every_key_in_order);
    HAC_RUN(nothing_known_yet_is_every_key_null_and_unavailable);
    HAC_RUN(every_status_of_every_value);
    HAC_RUN(every_accuracy_of_iaq);
    HAC_RUN(nan_infinity_and_overflow_are_errors_not_numbers);
    HAC_RUN(negative_temperatures_and_negative_zero);
    HAC_RUN(rssi_is_published_only_while_the_network_is_up);
    HAC_RUN(the_supply);
    HAC_RUN(a_buffer_exactly_large_enough_and_one_byte_short);
    HAC_RUN(the_longest_message_fits);
    HAC_RUN(the_quantities_in_the_message);
    HAC_RUN(the_firmwares_message);
    return hac_test_summary();
}
