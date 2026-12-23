// SPDX-License-Identifier: Apache-2.0

#include "recording/record_format.h"

#include <string.h>

#include "domain/civil_time.h"
#include "text/text_append.h"

#define MS_PER_SECOND 1000u
#define YEAR_DIGITS 4u
#define TWO_DIGITS 2u
#define MS_DIGITS 3u

typedef struct {
    const char *name;
    // CHOICE: the decimals each value is written with, at or finer than what
    // the sensors resolve, so a replayed recording shows what the device
    // showed: the BME68x's temperature and humidity to 0.01 (its
    // compensation's own resolution), pressure to 0.001 hPa -- the 0.07 hPa
    // movements seen when a window closed (board_log.md, "Phase 3c's
    // measurements") stay readable -- CO2 in whole ppm (the SCD4x reports
    // nothing finer), IAQ to 0.01, the VOC index to 0.1, gas resistance in
    // whole ohms.
    unsigned decimals;
} column_t;

static const column_t COLUMNS[] = {
    [QUANTITY_TEMPERATURE] = {"temperature_c", 2u},
    [QUANTITY_HUMIDITY] = {"humidity_rh", 2u},
    [QUANTITY_PRESSURE] = {"pressure_hpa", 3u},
    [QUANTITY_CO2] = {"co2_ppm", 0u},
    [QUANTITY_IAQ] = {"iaq", 2u},
    [QUANTITY_VOC_INDEX] = {"voc_index", 1u},
    [QUANTITY_GAS_RESISTANCE] = {"gas_res_ohm", 0u},
};
_Static_assert(sizeof(COLUMNS) / sizeof(COLUMNS[0]) == (size_t)QUANTITY_COUNT,
               "a quantity without a column: a source that measures it could not be recorded");

const char *record_column_name(quantity_t quantity)
{
    return ((unsigned)quantity < (unsigned)QUANTITY_COUNT) ? COLUMNS[quantity].name : NULL;
}

unsigned record_decimals(quantity_t quantity)
{
    return ((unsigned)quantity < (unsigned)QUANTITY_COUNT) ? COLUMNS[quantity].decimals : 0u;
}

const char *record_status_word(value_status_t status)
{
    switch (status) {
        case VAL_OK:
            return "ok";
        case VAL_WARMUP:
            return "warmup";
        case VAL_STALE:
            return "stale";
        case VAL_ERROR:
            return "error";
        case VAL_UNAVAILABLE:
        default:
            return "unavailable";
    }
}

const char *record_accuracy_word(value_accuracy_t accuracy)
{
    switch (accuracy) {
        case ACC_UNRELIABLE:
            return "unreliable";
        case ACC_LOW:
            return "low";
        case ACC_MEDIUM:
            return "medium";
        case ACC_HIGH:
            return "high";
        case ACC_NOT_REPORTED:
        default:
            return "";
    }
}

bool record_accuracy_from_word(const char *word, size_t len, value_accuracy_t *out)
{
    for (unsigned a = (unsigned)ACC_NOT_REPORTED; a <= (unsigned)ACC_HIGH; ++a) {
        const char *candidate = record_accuracy_word((value_accuracy_t)a);
        if (strlen(candidate) == len && (len == 0u || memcmp(candidate, word, len) == 0)) {
            *out = (value_accuracy_t)a;
            return true;
        }
    }
    return false;
}

size_t record_format_utc(char *dst, size_t cap, size_t len, uint64_t unix_ms, bool with_ms)
{
    const civil_time_t t = civil_time_from_unix_ms(unix_ms);
    len = text_append_u64(dst, cap, len, (uint64_t)t.year, YEAR_DIGITS);
    len = text_append_char(dst, cap, len, '-');
    len = text_append_u64(dst, cap, len, t.month, TWO_DIGITS);
    len = text_append_char(dst, cap, len, '-');
    len = text_append_u64(dst, cap, len, t.day, TWO_DIGITS);
    len = text_append_char(dst, cap, len, 'T');
    len = text_append_u64(dst, cap, len, t.hour, TWO_DIGITS);
    len = text_append_char(dst, cap, len, ':');
    len = text_append_u64(dst, cap, len, t.minute, TWO_DIGITS);
    len = text_append_char(dst, cap, len, ':');
    len = text_append_u64(dst, cap, len, t.second, TWO_DIGITS);
    if (with_ms) {
        len = text_append_char(dst, cap, len, '.');
        len = text_append_u64(dst, cap, len, unix_ms % MS_PER_SECOND, MS_DIGITS);
    }
    return text_append_char(dst, cap, len, 'Z');
}

size_t record_preamble(char *dst, size_t cap, const char *tag, uint8_t source_id)
{
    size_t len = text_append_str(dst, cap, 0u, "# home-air-monitor recording: source ");
    len = text_append_str(dst, cap, len, tag);
    len = text_append_str(dst, cap, len, ", id ");
    len = text_append_u64(dst, cap, len, source_id, 1u);
    len = text_append_char(dst, cap, len, '\n');
    return text_overflowed(len, cap) ? 0u : len;
}

// A column for each claimed quantity: "<name><suffix>".
static size_t append_columns(char *dst, size_t cap, size_t len, sensor_caps_t caps,
                             const char *suffix)
{
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        if (sensor_caps_have(caps, (quantity_t)q)) {
            len = text_append_char(dst, cap, len, ',');
            len = text_append_str(dst, cap, len, COLUMNS[q].name);
            len = text_append_str(dst, cap, len, suffix);
        }
    }
    return len;
}

size_t record_header(char *dst, size_t cap, sensor_caps_t caps, sensor_caps_t accuracy_caps)
{
    size_t len = text_append_str(dst, cap, 0u, "t_offset_s,utc");
    len = append_columns(dst, cap, len, caps, "");
    len = text_append_str(dst, cap, len, ",status");
    len = append_columns(dst, cap, len, caps, "_status");
    len = append_columns(dst, cap, len, (sensor_caps_t)(caps & accuracy_caps), "_acc");
    len = text_append_char(dst, cap, len, '\n');
    return text_overflowed(len, cap) ? 0u : len;
}

uint64_t record_sample_time_ms(const sensor_sample_t *sample, sensor_caps_t caps)
{
    uint64_t latest = 0u;
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        const uint64_t ts_ms = sample->by_quantity[q].ts_ms;
        if (sensor_caps_have(caps, (quantity_t)q) && ts_ms > latest) {
            latest = ts_ms;
        }
    }
    return latest;
}

size_t record_row(char *dst, size_t cap, const sensor_sample_t *sample, sensor_caps_t caps,
                  sensor_caps_t accuracy_caps, uint64_t t_offset_ms, uint64_t utc_ms)
{
    size_t len = text_append_u64(dst, cap, 0u, t_offset_ms / MS_PER_SECOND, 1u);
    len = text_append_char(dst, cap, len, '.');
    len = text_append_u64(dst, cap, len, t_offset_ms % MS_PER_SECOND, MS_DIGITS);
    len = text_append_char(dst, cap, len, ',');
    if (utc_ms != 0u) {
        len = record_format_utc(dst, cap, len, utc_ms, false);
    }

    // The values; the row's status is the first claimed quantity's.
    bool have_row_status = false;
    value_status_t row_status = VAL_UNAVAILABLE;
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        if (!sensor_caps_have(caps, (quantity_t)q)) {
            continue;
        }
        const measurement_f32_t *m = &sample->by_quantity[q];
        if (!have_row_status) {
            row_status = m->status;
            have_row_status = true;
        }
        len = text_append_char(dst, cap, len, ',');
        if (measurement_has_value(m)) {
            len = text_append_fixed(dst, cap, len, (double)m->value, COLUMNS[q].decimals);
        }
    }
    len = text_append_char(dst, cap, len, ',');
    len = text_append_str(dst, cap, len, record_status_word(row_status));

    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        if (sensor_caps_have(caps, (quantity_t)q)) {
            const value_status_t status = sample->by_quantity[q].status;
            len = text_append_char(dst, cap, len, ',');
            if (status != row_status) {
                len = text_append_str(dst, cap, len, record_status_word(status));
            }
        }
    }
    const sensor_caps_t rated = (sensor_caps_t)(caps & accuracy_caps);
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        if (sensor_caps_have(rated, (quantity_t)q)) {
            const value_accuracy_t accuracy = sample->by_quantity[q].accuracy;
            len = text_append_char(dst, cap, len, ',');
            len = text_append_str(dst, cap, len, record_accuracy_word(accuracy));
        }
    }
    len = text_append_char(dst, cap, len, '\n');
    return text_overflowed(len, cap) ? 0u : len;
}
