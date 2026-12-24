// SPDX-License-Identifier: Apache-2.0

#include "bme68x_bsec_source.h"

#include <stddef.h>
#include <string.h>

#include "bme68x_bsec_status.h"
#include "bme68x_limits.h"

// Bosch's BSEC2 headers and the configuration, from the archive outside this
// repository (cmake/bsec.cmake).
#include "bsec_datatypes.h"
#include "bsec_iaq.h"
#include "bsec_interface_multi.h"

// Bosch's float output (bme68x_defs.h's default), as in bme68x_source.c: BSEC
// takes degrees, percent, pascals and ohms.
#ifndef BME68X_USE_FPU
#error "bme68x_bsec_source.c expects Bosch's floating-point output (BME68X_USE_FPU)"
#endif

#ifndef HAC_BSEC_CONFIG_NAME
#error "HAC_BSEC_CONFIG_NAME must be defined by the build (cmake/bsec.cmake)"
#endif

_Static_assert(HAC_BSEC_STATE_BYTES == BSEC_MAX_STATE_BLOB_SIZE,
               "HAC_BSEC_STATE_BYTES must be the linked BSEC's BSEC_MAX_STATE_BLOB_SIZE");

#define LOG_TAG "bme68x_bsec"

#define NS_PER_MS 1000000
#define US_PER_MS 1000u
#define PA_PER_HPA 100.0f

_Static_assert(
    (int)(HAC_BSEC_DEVICE_HEAT_C * 100.0f) == 0,
    "keep_unheated() must take HAC_BSEC_DEVICE_HEAT_C off, humidity with it, as BSEC does");
_Static_assert(sizeof HAC_BSEC_CONFIG_NAME <= HAC_BSEC_CONFIG_NAME_BYTES,
               "HAC_BSEC_CONFIG_NAME_BYTES must hold the configuration's name");

// What BSEC is asked for, all at the rate of HAC_BSEC_PERIOD_MS: what the screen and the
// log show, and the two statuses the gas reading's is judged by. Not
// BSEC_OUTPUT_CO2_EQUIVALENT: an estimate from VOCs that must never be shown
// or published as CO2 (docs/requirements.md 4.1) is safest never computed.
// Not BSEC_OUTPUT_STATIC_IAQ or BSEC_OUTPUT_BREATH_VOC_EQUIVALENT: nothing
// here shows them. Raw pressure and gas are subscribed to although the sensor
// measures them anyway: an output nobody asks for is a measurement BSEC need
// not request, and the pressure would then not be converted at all.
static const uint8_t SUBSCRIBED[] = {
    BSEC_OUTPUT_IAQ,
    BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_TEMPERATURE,
    BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_HUMIDITY,
    BSEC_OUTPUT_RAW_PRESSURE,
    BSEC_OUTPUT_RAW_GAS,
    BSEC_OUTPUT_STABILIZATION_STATUS,
    BSEC_OUTPUT_RUN_IN_STATUS,
};
#define SUBSCRIBED_COUNT (sizeof SUBSCRIBED / sizeof SUBSCRIBED[0])

// The scratch space BSEC works on its configuration and state blobs in. Used
// within a call and by one task, which drives every source. Static rather than on the stack: 4 KB
// is half the event loop's.
static uint8_t s_work[BSEC_MAX_WORKBUFFER_SIZE];

static bme68x_bsec_source_t *self_of(sensor_source_t *port)
{
    return (bme68x_bsec_source_t *)port->impl;
}

static uint64_t now_ms(const bme68x_bsec_source_t *s)
{
    return s->cfg.clock->now_ms(s->cfg.clock);
}

// BSEC's time, in milliseconds, at the clock's `at_ms`: it goes on across the
// restarts the clock starts from zero at (ahead_after_restart()).
static int64_t bsec_ms(const bme68x_bsec_source_t *s, uint64_t at_ms)
{
    return (int64_t)at_ms + s->kept.bsec_ahead_ms;
}

static int64_t bsec_ns(const bme68x_bsec_source_t *s, uint64_t at_ms)
{
    return bsec_ms(s, at_ms) * NS_PER_MS;
}

// The clock's time at BSEC's `ns`. Rounded up: a call at the millisecond before
// BSEC's time would be early.
static uint64_t clock_ms(const bme68x_bsec_source_t *s, int64_t ns)
{
    const int64_t at_ms = (ns + NS_PER_MS - 1) / NS_PER_MS - s->kept.bsec_ahead_ms;
    return (at_ms > 0) ? (uint64_t)at_ms : 0u;
}

static bool within(float value, float min, float max)
{
    return value >= min && value <= max;  // false for NaN, too
}

// Whether BSEC wants `input` from this measurement: bit (id - 1) of
// bsec_bme_settings_t::process_data (bsec_datatypes.h, BSEC_PROCESS_*).
static bool wants(uint32_t process_data, uint8_t input)
{
    return ((process_data >> (input - 1u)) & 1u) != 0u;
}

static const char *bsec_result_name(int result)
{
    switch (result) {
        case BSEC_OK:
            return "ok";
        case BSEC_W_SC_CALL_TIMING_VIOLATION:
            return "call_timing_violation";
        case BSEC_W_DOSTEPS_TSINTRADIFFOUTOFRANGE:
            return "timestamps_out_of_order";
        case BSEC_W_SU_SAMPLERATEMISMATCH:
            return "sample_rate_mismatch";
        case BSEC_E_DOSTEPS_VALUELIMITS:
            return "value_limits";
        case BSEC_E_CONFIG_VERSIONMISMATCH:
            return "config_version_mismatch";
        case BSEC_E_CONFIG_CRCMISMATCH:
            return "config_crc_mismatch";
        case BSEC_E_CONFIG_FEATUREMISMATCH:
            return "config_feature_mismatch";
        default:
            return "other";
    }
}

static void log_bsec(const bme68x_bsec_source_t *s, log_level_t level, const char *msg,
                     const char *step, int result)
{
    const log_field_t fields[] = {
        log_str("step", step),
        log_i64("bsec_status", result),
        log_str("meaning", bsec_result_name(result)),
    };
    port_log_write(s->cfg.log, level, LOG_TAG, msg, fields, sizeof fields / sizeof fields[0]);
}

static void log_failure(const bme68x_bsec_source_t *s, const char *msg, const char *step,
                        hal_status_t status)
{
    const log_field_t fields[] = {
        log_str("step", step),
        log_str("status", hal_status_name(status)),
        log_u64("address", s->cfg.address),
    };
    port_log_write(s->cfg.log, LOG_LEVEL_WARN, LOG_TAG, msg, fields,
                   sizeof fields / sizeof fields[0]);
}

// "2.6.1.0", without stdio (drivers/ may not include it).
static size_t append_u8(char *out, size_t at, uint8_t v)
{
    char digits[3];
    size_t n = 0u;
    do {
        digits[n++] = (char)('0' + v % 10u);
        v = (uint8_t)(v / 10u);
    } while (v != 0u);
    while (n > 0u) {
        out[at++] = digits[--n];
    }
    return at;
}

static void format_version(const bsec_version_t *v, char out[BME68X_BSEC_VERSION_TEXT_LEN])
{
    size_t at = append_u8(out, 0u, v->major);
    out[at++] = '.';
    at = append_u8(out, at, v->minor);
    out[at++] = '.';
    at = append_u8(out, at, v->major_bugfix);
    out[at++] = '.';
    at = append_u8(out, at, v->minor_bugfix);
    out[at] = '\0';
}

// The bus, the sensor or BSEC failed: every capability VAL_ERROR, and the
// measurement abandoned -- the next start() may take it again (step()).
static hal_status_t fail(bme68x_bsec_source_t *s, sensor_sample_t *out, hal_status_t status,
                         const char *step)
{
    sensor_sample_set_status(out, s->port.caps, VAL_ERROR, now_ms(s), s->cfg.id);
    s->measuring = false;
    if (!s->kept.failing) {
        log_failure(s, "read failed", step, status);  // once, not every measurement
        s->kept.failing = true;
    }
    return status;
}

// --- BSEC's instance ---------------------------------------------------------

static bool instance_fits(const bme68x_bsec_source_t *s)
{
    const size_t needed = bsec_get_instance_size_m();
    if (needed <= sizeof s->kept.instance) {
        return true;
    }
    const log_field_t fields[] = {
        log_u64("needed_bytes", needed),
        log_u64("reserved_bytes", sizeof s->kept.instance),
    };
    port_log_write(s->cfg.log, LOG_LEVEL_ERROR, LOG_TAG,
                   "BSEC needs more than HAC_BSEC_INSTANCE_BYTES", fields,
                   sizeof fields / sizeof fields[0]);
    return false;
}

// BSEC with this configuration and nothing learnt.
static hal_status_t reset_bsec(bme68x_bsec_source_t *s)
{
    bsec_library_return_t r = bsec_init_m(s->kept.instance);
    if (r != BSEC_OK) {
        log_bsec(s, LOG_LEVEL_ERROR, "BSEC refused", "bsec_init", r);
        return HAL_ERR_IO;
    }
    bsec_version_t version;
    memset(&version, 0, sizeof version);
    (void)bsec_get_version_m(s->kept.instance, &version);
    format_version(&version, s->bsec_version_text);

    r = bsec_set_configuration_m(s->kept.instance, bsec_config_iaq,
                                 (uint32_t)sizeof bsec_config_iaq, s_work, (uint32_t)sizeof s_work);
    if (r != BSEC_OK) {
        log_bsec(s, LOG_LEVEL_ERROR, "BSEC refused its configuration", "bsec_set_configuration", r);
        return HAL_ERR_UNSUPPORTED;  // a configuration for another version or solution
    }
    return HAL_OK;
}

static hal_status_t subscribe(bme68x_bsec_source_t *s)
{
    bsec_sensor_configuration_t requested[SUBSCRIBED_COUNT];
    for (size_t i = 0u; i < SUBSCRIBED_COUNT; ++i) {
        requested[i].sample_rate = BSEC_SAMPLE_RATE_ULP;
        requested[i].sensor_id = SUBSCRIBED[i];
    }
    bsec_sensor_configuration_t required[BSEC_MAX_PHYSICAL_SENSOR];
    uint8_t n_required = BSEC_MAX_PHYSICAL_SENSOR;
    const bsec_library_return_t r = bsec_update_subscription_m(
        s->kept.instance, requested, (uint8_t)SUBSCRIBED_COUNT, required, &n_required);
    if (r != BSEC_OK) {
        // A warning too: BSEC_W_SU_SAMPLERATEMISMATCH means the configuration
        // linked is for another rate than HAC_BSEC_PERIOD_MS (cmake/bsec.cmake).
        log_bsec(s, LOG_LEVEL_ERROR, "BSEC refused the subscription", "bsec_update_subscription",
                 r);
        return HAL_ERR_UNSUPPORTED;
    }
    return HAL_OK;
}

// --- what BSEC has learnt ----------------------------------------------------

// The instance's state into s->record, with the time it is of. False, logged, if
// BSEC does not give it.
static bool take_state(bme68x_bsec_source_t *s)
{
    bme68x_bsec_record_t *record = &s->record;
    memset(record, 0, sizeof *record);
    const bsec_library_return_t r =
        bsec_get_state_m(s->kept.instance, 0u, record->state, (uint32_t)sizeof record->state,
                         s_work, (uint32_t)sizeof s_work, &record->state_len);
    if (r != BSEC_OK) {
        log_bsec(s, LOG_LEVEL_WARN, "BSEC gave no state", "bsec_get_state", r);
        return false;
    }
    memcpy(record->config, HAC_BSEC_CONFIG_NAME, sizeof HAC_BSEC_CONFIG_NAME);
    record->bsec_ms = bsec_ms(s, now_ms(s));
    record->wall_ms = s->cfg.clock->wall_ms(s->cfg.clock);
    return true;
}

// The stored state into s->record. False if there is none, or none of this
// configuration: BSEC takes another's without a word, and with it an accuracy it
// has not earned.
static bool load_state(bme68x_bsec_source_t *s)
{
    port_storage_t *storage = s->cfg.storage;
    bme68x_bsec_record_t *record = &s->record;
    if (storage == NULL) {
        return false;
    }
    const hal_status_t status =
        storage->kv_get(storage, BME68X_BSEC_STATE_KEY, record, sizeof *record);
    if (status != HAL_OK) {
        if (status != HAL_ERR_NOT_FOUND) {
            log_failure(s, "stored BSEC state not read", "load", status);
        }
        return false;
    }
    record->config[sizeof record->config - 1u] = '\0';
    if (strcmp(record->config, HAC_BSEC_CONFIG_NAME) != 0 ||
        record->state_len > sizeof record->state) {
        const log_field_t fields[] = {
            log_str("stored_config", record->config),
            log_u64("stored_bytes", record->state_len),
        };
        port_log_write(s->cfg.log, LOG_LEVEL_WARN, LOG_TAG,
                       "stored BSEC state is not this configuration's", fields,
                       sizeof fields / sizeof fields[0]);
        return false;
    }
    return true;
}

// How far BSEC's time is ahead of the clock's after a restart: at what it was
// when s->record was taken, plus the time since by the wall clock. BSEC then
// judges the gap itself. Where the wall clock cannot tell, 0: BSEC sees time gone
// back, and runs in again.
static int64_t ahead_after_restart(const bme68x_bsec_source_t *s)
{
    const bme68x_bsec_record_t *record = &s->record;
    const uint64_t wall_ms = s->cfg.clock->wall_ms(s->cfg.clock);
    if (record->wall_ms == 0u || wall_ms < record->wall_ms) {
        return 0;
    }
    return record->bsec_ms + (int64_t)(wall_ms - record->wall_ms) - (int64_t)now_ms(s);
}

// The state to start BSEC with, into s->record, and where it is from; NULL if
// there is none.
static const char *find_state(bme68x_bsec_source_t *s)
{
    if (s->bsec_started) {
        return take_state(s) ? "kept_since_boot" : NULL;
    }
    s->kept.next_save_ms = now_ms(s) + HAC_BSEC_STATE_SAVE_INTERVAL_MS;
    if (!load_state(s)) {
        return NULL;
    }
    s->kept.bsec_ahead_ms = ahead_after_restart(s);
    return "restored";
}

// BSEC reset, configured and subscribed; what it had learnt before, in this boot
// or stored, given back.
static hal_status_t start_bsec(bme68x_bsec_source_t *s)
{
    if (!instance_fits(s)) {
        return HAL_ERR_NO_MEM;
    }
    const char *from = find_state(s);
    hal_status_t status = reset_bsec(s);
    if (status == HAL_OK && from != NULL) {
        const bsec_library_return_t r =
            bsec_set_state_m(s->kept.instance, s->record.state, s->record.state_len, s_work,
                             (uint32_t)sizeof s_work);
        if (r != BSEC_OK) {
            // Whatever it took of the blob, start clean rather than half-restored.
            log_bsec(s, LOG_LEVEL_WARN, "BSEC state not taken; starting afresh", "bsec_set_state",
                     r);
            from = NULL;
            s->kept.bsec_ahead_ms = 0;
            status = reset_bsec(s);
        }
    }
    if (status != HAL_OK) {
        return status;
    }
    s->bsec_started = true;
    s->state_from = (from != NULL) ? from : "fresh";
    return subscribe(s);
}

// Every HAC_BSEC_STATE_SAVE_INTERVAL_MS. A save that failed waits as long.
static void save_state_if_due(bme68x_bsec_source_t *s)
{
    port_storage_t *storage = s->cfg.storage;
    const uint64_t now = now_ms(s);
    if (storage == NULL || now < s->kept.next_save_ms) {
        return;
    }
    s->kept.next_save_ms = now + HAC_BSEC_STATE_SAVE_INTERVAL_MS;
    if (!take_state(s)) {
        return;
    }
    const hal_status_t status =
        storage->kv_set(storage, BME68X_BSEC_STATE_KEY, &s->record, sizeof s->record);
    if (status != HAL_OK) {
        log_failure(s, "BSEC state not saved", "save", status);
        return;
    }
    const log_field_t fields[] = {
        log_str("accuracy", bme68x_bsec_accuracy_name(s->kept.iaq_accuracy)),
        log_u64("measurements", s->kept.measurements),
    };
    port_log_write(s->cfg.log, LOG_LEVEL_INFO, LOG_TAG, "BSEC state saved", fields,
                   sizeof fields / sizeof fields[0]);
}

// --- the measurement BSEC asks for --------------------------------------------

static void log_heater_change(bme68x_bsec_source_t *s, uint16_t temp_c, uint16_t dur_ms)
{
    if (temp_c == s->kept.heater_temp_c && dur_ms == s->kept.heater_dur_ms) {
        return;
    }
    s->kept.heater_temp_c = temp_c;
    s->kept.heater_dur_ms = dur_ms;
    const log_field_t fields[] = {
        log_u64("heater_c", temp_c),
        log_u64("heater_ms", dur_ms),
    };
    port_log_write(s->cfg.log, LOG_LEVEL_INFO, LOG_TAG, "heater profile", fields,
                   sizeof fields / sizeof fields[0]);
}

// What BSEC asks for, for measure().
static void take_settings(bme68x_bsec_source_t *s, const bsec_bme_settings_t *set)
{
    s->conf.os_temp = set->temperature_oversampling;
    s->conf.os_pres = set->pressure_oversampling;
    s->conf.os_hum = set->humidity_oversampling;
    s->conf.filter = HAC_BME68X_FILTER;
    s->conf.odr = BME68X_ODR_NONE;

    memset(&s->heater, 0, sizeof s->heater);
    s->heater.enable = (set->run_gas != 0u) ? BME68X_ENABLE : BME68X_DISABLE;
    s->heater.heatr_temp = set->heater_temperature;
    s->heater.heatr_dur = set->heater_duration;
    s->process_data = set->process_data;
}

// Configures the sensor as BSEC last asked and starts a forced measurement.
static hal_status_t measure(bme68x_bsec_source_t *s, uint64_t now)
{
    // Asleep first: Bosch's bme68x_set_op_mode(), under every call below,
    // would otherwise wait for it with no bound (bme68x_common.h).
    hal_status_t status = bme68x_check_asleep(&s->dev);
    if (status != HAL_OK) {
        return status;
    }

    status = bme68x_vendor_status(&s->dev, bme68x_set_conf(&s->conf, &s->dev));
    if (status != HAL_OK) {
        return status;
    }

    status = bme68x_vendor_status(&s->dev,
                                  bme68x_set_heatr_conf(BME68X_FORCED_MODE, &s->heater, &s->dev));
    if (status != HAL_OK) {
        return status;
    }
    status = bme68x_vendor_status(&s->dev, bme68x_set_op_mode(BME68X_FORCED_MODE, &s->dev));
    if (status != HAL_OK) {
        return status;
    }

    // Bosch's estimate of the conversions, plus the heater's time, as in
    // bme68x_source.c.
    const uint32_t heater_us =
        (s->heater.enable == BME68X_ENABLE) ? (uint32_t)s->heater.heatr_dur * US_PER_MS : 0u;
    const uint32_t us = bme68x_get_meas_dur(BME68X_FORCED_MODE, &s->conf, &s->dev) + heater_us;
    const uint32_t ms = us / US_PER_MS + ((us % US_PER_MS) != 0u ? 1u : 0u);

    s->measuring = true;
    s->measured_at_ms = now;
    s->ready_at_ms = now + ms;
    s->next_read_ms = s->ready_at_ms;
    s->kept.measurements++;
    log_heater_change(s, s->heater.heatr_temp, s->heater.heatr_dur);
    return HAL_OK;
}

// BSEC's call, made now: whatever it asks for begins.
static hal_status_t call_bsec(bme68x_bsec_source_t *s, uint64_t now)
{
    bsec_bme_settings_t set;
    memset(&set, 0, sizeof set);
    s->owed = false;  // whatever the call before this one asked for, its time is over
    const bsec_library_return_t r = bsec_sensor_control_m(s->kept.instance, bsec_ns(s, now), &set);
    if (r < BSEC_OK) {
        log_bsec(s, LOG_LEVEL_WARN, "BSEC refused the call", "bsec_sensor_control", r);
        return HAL_ERR_IO;
    }
    if (r == BSEC_W_SC_CALL_TIMING_VIOLATION) {
        if (s->kept.late_calls < UINT32_MAX) {
            s->kept.late_calls++;
        }
        const log_field_t fields[] = {
            log_u64("late_ms", (s->kept.next_call_known && now > s->kept.next_call_ms)
                                   ? now - s->kept.next_call_ms
                                   : 0u),
            log_u64("tolerance_ms", HAC_BSEC_LATE_TOLERANCE_MS),
            log_bool("first_since_init", !s->kept.next_call_known),
            log_u64("late_calls", s->kept.late_calls),
        };
        port_log_write(s->cfg.log, LOG_LEVEL_WARN, LOG_TAG, "BSEC called late", fields,
                       sizeof fields / sizeof fields[0]);
    } else if (r > BSEC_OK) {
        log_bsec(s, LOG_LEVEL_WARN, "BSEC warned", "bsec_sensor_control", r);
    }

    s->kept.next_call_ms = clock_ms(s, set.next_call);
    s->kept.next_call_known = true;
    if (set.trigger_measurement == 0u) {
        return HAL_OK;  // nothing to measure at this call
    }
    if (set.op_mode != BME68X_FORCED_MODE) {
        // BSEC's IAQ solution asks a BME680 for forced mode only; parallel
        // mode is the BME688's gas scanner, which this source does not run.
        const log_field_t fields[] = {log_u64("op_mode", set.op_mode)};
        port_log_write(s->cfg.log, LOG_LEVEL_WARN, LOG_TAG, "BSEC asked for an unsupported mode",
                       fields, 1u);
        return HAL_ERR_UNSUPPORTED;
    }
    take_settings(s, &set);
    s->owed = true;
    s->asked_ms = now;
    return measure(s, now);
}

// Makes BSEC's call if its time has come and no measurement is waiting to be
// collected. Never early. Between two calls, a measurement that failed is taken
// again, while BSEC would still take it for the one it asked for.
static hal_status_t step(bme68x_bsec_source_t *s, uint64_t now)
{
    if (s->measuring) {
        return HAL_OK;
    }
    if (now >= s->kept.next_call_ms) {
        return call_bsec(s, now);
    }
    if (s->owed && now - s->asked_ms <= HAC_BSEC_LATE_TOLERANCE_MS) {
        return measure(s, now);
    }
    return HAL_OK;
}

// --- BSEC's outputs ----------------------------------------------------------

typedef struct {
    bool have_temperature, have_humidity, have_pressure, have_gas, have_iaq;
    bool have_stabilization, have_run_in;
    float temperature_c, humidity_rh, pressure_pa, gas_ohm, iaq;
    uint8_t iaq_accuracy;
    bool stabilized, run_in_done;
} outputs_t;

static void collect_outputs(const bsec_output_t *o, uint8_t n, outputs_t *out)
{
    memset(out, 0, sizeof *out);
    for (uint8_t i = 0u; i < n; ++i) {
        switch (o[i].sensor_id) {
            case BSEC_OUTPUT_IAQ:
                out->have_iaq = true;
                out->iaq = o[i].signal;
                out->iaq_accuracy = o[i].accuracy;
                break;
            case BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_TEMPERATURE:
                out->have_temperature = true;
                out->temperature_c = o[i].signal;
                break;
            case BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_HUMIDITY:
                out->have_humidity = true;
                out->humidity_rh = o[i].signal;
                break;
            case BSEC_OUTPUT_RAW_PRESSURE:
                out->have_pressure = true;
                out->pressure_pa = o[i].signal;
                break;
            case BSEC_OUTPUT_RAW_GAS:
                out->have_gas = true;
                out->gas_ohm = o[i].signal;
                break;
            case BSEC_OUTPUT_STABILIZATION_STATUS:
                out->have_stabilization = true;
                out->stabilized = o[i].signal > 0.5f;
                break;
            case BSEC_OUTPUT_RUN_IN_STATUS:
                out->have_run_in = true;
                out->run_in_done = o[i].signal > 0.5f;
                break;
            default:
                break;
        }
    }
}

// What changed in BSEC's verdicts, said once per change.
static void log_verdicts(bme68x_bsec_source_t *s, const outputs_t *o)
{
    if (o->have_iaq && (!s->kept.have_accuracy || o->iaq_accuracy != s->kept.iaq_accuracy)) {
        const log_field_t fields[] = {
            log_str("from",
                    s->kept.have_accuracy ? bme68x_bsec_accuracy_name(s->kept.iaq_accuracy) : "-"),
            log_str("to", bme68x_bsec_accuracy_name(o->iaq_accuracy)),
            log_f32("iaq", o->iaq),
            log_u64("measurements", s->kept.measurements),
        };
        port_log_write(s->cfg.log, LOG_LEVEL_INFO, LOG_TAG, "iaq accuracy", fields,
                       sizeof fields / sizeof fields[0]);
        s->kept.have_accuracy = true;
        s->kept.iaq_accuracy = o->iaq_accuracy;
    }
    const bool stabilized = o->have_stabilization ? o->stabilized : s->kept.stabilized;
    const bool run_in_done = o->have_run_in ? o->run_in_done : s->kept.run_in_done;
    if ((o->have_stabilization || o->have_run_in) &&
        (!s->kept.have_gas_state || stabilized != s->kept.stabilized ||
         run_in_done != s->kept.run_in_done)) {
        const log_field_t fields[] = {
            log_bool("stabilized", stabilized),
            log_bool("run_in_done", run_in_done),
            log_u64("measurements", s->kept.measurements),
        };
        port_log_write(s->cfg.log, LOG_LEVEL_INFO, LOG_TAG, "gas sensor status", fields,
                       sizeof fields / sizeof fields[0]);
        s->kept.have_gas_state = true;
        s->kept.stabilized = stabilized;
        s->kept.run_in_done = run_in_done;
    }
}

static measurement_f32_t humidity(const bme68x_bsec_source_t *s, float rh, uint64_t now)
{
    return within(rh, HAC_BME68X_HUMIDITY_MIN_RH, HAC_BME68X_HUMIDITY_MAX_RH)
               ? measurement_ok(rh, now, s->cfg.id)
               : measurement_status(VAL_ERROR, now, s->cfg.id);
}

static void fill_sample(bme68x_bsec_source_t *s, sensor_sample_t *out, const outputs_t *o,
                        bool gas_valid, uint64_t now)
{
    memset(out, 0, sizeof *out);  // what the sensor does not measure: VAL_UNAVAILABLE
    const uint8_t id = s->cfg.id;

    out->temperature_c = o->have_temperature ? measurement_ok(o->temperature_c, now, id)
                                             : measurement_status(VAL_ERROR, now, id);
    out->humidity_rh = o->have_humidity ? humidity(s, o->humidity_rh, now)
                                        : measurement_status(VAL_ERROR, now, id);

    const float p_hpa = o->pressure_pa / PA_PER_HPA;
    out->pressure_hpa = (o->have_pressure &&
                         within(p_hpa, HAC_BME68X_PRESSURE_MIN_HPA, HAC_BME68X_PRESSURE_MAX_HPA))
                            ? measurement_ok(p_hpa, now, id)
                            : measurement_status(VAL_ERROR, now, id);

    const value_status_t gas_status =
        bme68x_bsec_gas_status(gas_valid && o->have_gas, s->kept.stabilized, s->kept.run_in_done);
    out->gas_resistance_ohm = (gas_status == VAL_OK) ? measurement_ok(o->gas_ohm, now, id)
                                                     : measurement_status(gas_status, now, id);

    const value_status_t iaq_status =
        o->have_iaq ? bme68x_bsec_iaq_status(o->iaq_accuracy) : VAL_ERROR;
    out->iaq = (iaq_status == VAL_OK) ? measurement_ok(o->iaq, now, id)
                                      : measurement_status(iaq_status, now, id);
    if (o->have_iaq) {
        out->iaq.accuracy = bme68x_bsec_iaq_accuracy(o->iaq_accuracy);
    }
}

// The first measurement since init(): the sensor converts temperature and humidity
// before it heats, so these are of a sensor nothing has warmed yet.
static void keep_unheated(bme68x_bsec_source_t *s, const struct bme68x_data *d, uint64_t now)
{
    if (s->kept.unheated_kept) {
        return;
    }
    s->kept.unheated_temperature_c = measurement_ok(d->temperature, now, s->cfg.id);
    s->kept.unheated_humidity_rh = humidity(s, d->humidity, now);
    s->kept.unheated_kept = true;
}

// The first reading since init() comes 3 s after the burst that conditions the
// heater, and only its pressure is the room's (docs/adr/0049, "Amendment"). BSEC
// takes off the warmth of a heater conditioned for longer, 1.09 C where one burst
// leaves some 0.4, and moves humidity with it: the measurement before the burst has
// both right. The burst also leaves the gas resistance too high, by a tenth on the
// board, and with it IAQ too good; nothing has those two right.
static void correct_first_reading(bme68x_bsec_source_t *s, sensor_sample_t *out, uint64_t now)
{
    if (s->kept.first_reading_given) {
        return;
    }
    s->kept.first_reading_given = true;
    out->temperature_c = s->kept.unheated_temperature_c;
    out->humidity_rh = s->kept.unheated_humidity_rh;
    if (out->gas_resistance_ohm.status == VAL_OK) {
        out->gas_resistance_ohm = measurement_status(VAL_WARMUP, now, s->cfg.id);
    }
    if (out->iaq.status == VAL_OK) {
        out->iaq = measurement_status(VAL_WARMUP, now, s->cfg.id);
        out->iaq.accuracy = ACC_UNRELIABLE;
    }
}

// The finished measurement handed to BSEC, and its outputs into `out`.
// HAL_ERR_NOT_READY, `out` untouched, if BSEC has none of it: the measurements
// that condition the heater after a start give nothing.
static hal_status_t process(bme68x_bsec_source_t *s, sensor_sample_t *out,
                            const struct bme68x_data *d)
{
    const uint64_t now = now_ms(s);
    const bool gas_valid = (d->status & BME68X_GASM_VALID_MSK) != 0u;
    const bool heat_stab = (d->status & BME68X_HEAT_STAB_MSK) != 0u;

    // Outside the operating range humidity and pressure go with the
    // temperature (bme68x_source.h), and BSEC is not handed what the sensor
    // cannot have measured.
    if (!within(d->temperature, HAC_BME68X_TEMPERATURE_MIN_C, HAC_BME68X_TEMPERATURE_MAX_C)) {
        sensor_sample_set_status(out, s->port.caps, VAL_ERROR, now, s->cfg.id);
        return HAL_OK;
    }
    keep_unheated(s, d, now);

    // Gas the sensor did not mark valid is not a reading and is not handed
    // over. Heater stability is not required: Bosch's own integration
    // (bsec_integration.c in the BSEC archive) hands BSEC every valid gas
    // value, and BSEC's run-in judges the element. Logged, once per streak.
    if (!gas_valid || !heat_stab) {
        if (!s->kept.gas_failing) {
            const log_field_t fields[] = {
                log_bool("gas_valid", gas_valid),
                log_bool("heat_stab", heat_stab),
                log_u64("heater_c", s->kept.heater_temp_c),
                log_u64("heater_ms", s->kept.heater_dur_ms),
            };
            port_log_write(s->cfg.log, gas_valid ? LOG_LEVEL_INFO : LOG_LEVEL_WARN, LOG_TAG,
                           gas_valid ? "gas valid, heater not stable" : "gas not measured", fields,
                           sizeof fields / sizeof fields[0]);
            s->kept.gas_failing = true;
        }
    } else {
        s->kept.gas_failing = false;
    }

    const int64_t ts = bsec_ns(s, s->measured_at_ms);
    bsec_input_t inputs[BSEC_MAX_PHYSICAL_SENSOR];
    uint8_t n = 0u;
    if (wants(s->process_data, BSEC_INPUT_HEATSOURCE)) {
        inputs[n++] = (bsec_input_t){ts, HAC_BSEC_DEVICE_HEAT_C, 1u, BSEC_INPUT_HEATSOURCE};
    }
    if (wants(s->process_data, BSEC_INPUT_TEMPERATURE)) {
        inputs[n++] = (bsec_input_t){ts, d->temperature, 1u, BSEC_INPUT_TEMPERATURE};
    }
    if (wants(s->process_data, BSEC_INPUT_HUMIDITY)) {
        inputs[n++] = (bsec_input_t){ts, d->humidity, 1u, BSEC_INPUT_HUMIDITY};
    }
    if (wants(s->process_data, BSEC_INPUT_PRESSURE)) {
        inputs[n++] = (bsec_input_t){ts, d->pressure, 1u, BSEC_INPUT_PRESSURE};
    }
    if (wants(s->process_data, BSEC_INPUT_GASRESISTOR) && gas_valid) {
        inputs[n++] = (bsec_input_t){ts, d->gas_resistance, 1u, BSEC_INPUT_GASRESISTOR};
    }

    bsec_output_t outputs[BSEC_NUMBER_OUTPUTS];
    uint8_t n_out = BSEC_NUMBER_OUTPUTS;
    const bsec_library_return_t r = bsec_do_steps_m(s->kept.instance, inputs, n, outputs, &n_out);
    if (r < BSEC_OK) {
        log_bsec(s, LOG_LEVEL_WARN, "BSEC refused the measurement", "bsec_do_steps", r);
        return fail(s, out, HAL_ERR_IO, "bsec_do_steps");
    }
    if (r > BSEC_OK) {
        if (!s->kept.bsec_warning) {
            log_bsec(s, LOG_LEVEL_WARN, "BSEC warned", "bsec_do_steps", r);
            s->kept.bsec_warning = true;
        }
    } else {
        s->kept.bsec_warning = false;
    }

    if (n_out == 0u) {
        return HAL_ERR_NOT_READY;
    }

    outputs_t o;
    collect_outputs(outputs, n_out, &o);
    log_verdicts(s, &o);
    fill_sample(s, out, &o, gas_valid, now);
    correct_first_reading(s, out, now);
    if (s->kept.failing) {
        s->kept.failing = false;
        port_log_write(s->cfg.log, LOG_LEVEL_INFO, LOG_TAG, "reading again", NULL, 0u);
    }
    save_state_if_due(s);
    return HAL_OK;
}

// --- sensor_source_t ---------------------------------------------------------

// All but what BSEC has learnt, with its time, and what is counted since setup.
static void forget_since_init(bme68x_bsec_kept_t *k)
{
    k->running = false;
    k->next_call_known = false;
    k->next_call_ms = 0u;
    k->heater_temp_c = 0u;
    k->heater_dur_ms = 0u;
    k->unheated_kept = false;
    k->first_reading_given = false;
    k->have_accuracy = false;
    k->have_gas_state = false;
    k->stabilized = false;
    k->run_in_done = false;
    k->failing = false;
    k->gas_failing = false;
    k->bsec_warning = false;
}

static hal_status_t src_init(sensor_source_t *self)
{
    bme68x_bsec_source_t *s = self_of(self);
    s->initialized = false;
    s->measuring = false;
    s->owed = false;
    s->ready_at_ms = 0u;
    s->next_read_ms = 0u;
    forget_since_init(&s->kept);
    bme68x_format_id(0u, s->chip_id_text);
    bme68x_format_id(0u, s->variant_id_text);

    // Start-up time, soft reset, ids, calibration, asleep (bme68x_common.h).
    const char *step = "init";
    hal_status_t status = bme68x_bring_up(&s->dev, &s->hal, &step);
    bme68x_format_id(s->dev.chip_id, s->chip_id_text);
    if (status == HAL_ERR_UNSUPPORTED) {
        const log_field_t fields[] = {
            log_str("chip_id", s->chip_id_text),
            log_u64("address", s->cfg.address),
        };
        port_log_write(s->cfg.log, LOG_LEVEL_WARN, LOG_TAG, "not a BME68x", fields,
                       sizeof fields / sizeof fields[0]);
        return status;
    }
    if (status != HAL_OK) {
        log_failure(s, "sensor not usable", step, status);
        return status;
    }
    bme68x_identity_of(&s->dev, &s->kept.identity);
    const uint8_t variant_id = s->kept.identity.variant_id;
    bme68x_format_id(variant_id, s->variant_id_text);
    if (variant_id != BME68X_VARIANT_GAS_LOW) {
        // The configuration is a BME680's (cmake/bsec.cmake): BSEC runs, but
        // its heater profile and models are not this part's.
        const log_field_t fields[] = {
            log_str("variant", bme68x_variant_name(variant_id)),
            log_str("config", HAC_BSEC_CONFIG_NAME),
        };
        port_log_write(s->cfg.log, LOG_LEVEL_WARN, LOG_TAG, "BSEC configuration is a BME680's",
                       fields, sizeof fields / sizeof fields[0]);
    }

    memset(&s->conf, 0, sizeof s->conf);
    status = start_bsec(s);
    if (status != HAL_OK) {
        return status;
    }

    const log_field_t fields[] = {
        log_u64("address", s->cfg.address),
        log_str("chip_id", s->chip_id_text),
        log_str("variant", bme68x_variant_name(variant_id)),
        log_str("bsec", s->bsec_version_text),
        log_str("config", HAC_BSEC_CONFIG_NAME),
        log_str("state", s->state_from),
    };
    port_log_write(s->cfg.log, LOG_LEVEL_INFO, LOG_TAG, "sensor ready", fields,
                   sizeof fields / sizeof fields[0]);
    if (!s->calibration_logged) {
        bme68x_log_calibration(s->cfg.log, LOG_TAG, &s->dev.calib);
        s->calibration_logged = true;
    }
    s->initialized = true;
    return HAL_OK;
}

static hal_status_t src_start(sensor_source_t *self)
{
    bme68x_bsec_source_t *s = self_of(self);
    if (!s->initialized) {
        return HAL_ERR_INVALID_ARG;
    }
    s->kept.running = true;
    return step(s, now_ms(s));
}

static uint32_t src_ready_in_ms(const sensor_source_t *self)
{
    const bme68x_bsec_source_t *s = (const bme68x_bsec_source_t *)self->impl;
    if (!s->initialized || !s->kept.running) {
        return 0u;
    }
    const uint64_t now = now_ms(s);
    const uint64_t at = s->measuring ? s->next_read_ms : s->kept.next_call_ms;
    if (at <= now) {
        return 0u;
    }
    const uint64_t wait = at - now;
    return wait > UINT32_MAX ? UINT32_MAX : (uint32_t)wait;
}

static hal_status_t src_read(sensor_source_t *self, sensor_sample_t *out)
{
    bme68x_bsec_source_t *s = self_of(self);
    if (!s->initialized || !s->kept.running) {
        return HAL_ERR_NOT_READY;
    }
    if (!s->measuring) {
        const hal_status_t status = step(s, now_ms(s));
        if (status != HAL_OK) {
            return fail(s, out, status, "measure");
        }
        return HAL_ERR_NOT_READY;  // BSEC's measurement has begun, or its time has not come
    }
    if (now_ms(s) < s->ready_at_ms) {
        return HAL_ERR_NOT_READY;  // not done by Bosch's estimate: the bus is left alone
    }

    // On no new data, Bosch's call has already polled five times, 10 ms
    // apart, before it says so.
    struct bme68x_data data;
    memset(&data, 0, sizeof data);
    uint8_t fields = 0u;
    hal_status_t status =
        bme68x_vendor_status(&s->dev, bme68x_get_data(BME68X_FORCED_MODE, &data, &fields, &s->dev));
    if (status == HAL_OK && fields == 0u) {
        status = HAL_ERR_NOT_READY;
    }
    if (status == HAL_ERR_NOT_READY) {
        const uint64_t now = now_ms(s);
        if (now >= s->ready_at_ms + HAC_BME68X_MEASUREMENT_GRACE_MS) {
            return fail(s, out, HAL_ERR_TIMEOUT, "measurement_overdue");
        }
        s->next_read_ms = now + HAC_BME68X_NOT_READY_RETRY_MS;
        return HAL_ERR_NOT_READY;
    }
    if (status != HAL_OK) {
        return fail(s, out, status, "get_data");
    }

    s->measuring = false;  // collected; BSEC's next call starts another
    s->owed = false;
    return process(s, out, &data);
}

// Between forced measurements the sensor sleeps by itself: nothing to tell it. A
// measurement that failed and is owed to BSEC still is not kept: a sleep outlasts
// the time BSEC would take it in.
static hal_status_t src_suspend(sensor_source_t *self, void *state, size_t *size)
{
    const bme68x_bsec_source_t *s = self_of(self);
    if (!s->initialized) {
        *size = 0u;
        return HAL_OK;
    }
    if (s->measuring) {
        return HAL_ERR_BUSY;  // ready_in_ms() says how long until read()
    }
    return sensor_state_write(state, size, &s->kept, sizeof s->kept);
}

static hal_status_t src_resume(sensor_source_t *self, const void *state, size_t size)
{
    bme68x_bsec_source_t *s = self_of(self);
    const hal_status_t status = sensor_state_read(state, size, &s->kept, sizeof s->kept);
    if (status != HAL_OK) {
        return status;
    }
    bme68x_take_up(&s->dev, &s->hal, &s->kept.identity);
    s->bsec_started = true;
    s->initialized = true;
    return HAL_OK;
}

static void src_deinit(sensor_source_t *self)
{
    bme68x_bsec_source_t *s = self_of(self);
    s->initialized = false;
    s->kept.running = false;
    s->measuring = false;
}

hal_status_t bme68x_bsec_source_setup(bme68x_bsec_source_t *s,
                                      const bme68x_bsec_source_config_t *cfg)
{
    if (s == NULL || cfg == NULL || cfg->bus == NULL || cfg->clock == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    memset(s, 0, sizeof *s);
    s->cfg = *cfg;
    s->hal = (bme68x_hal_t){.bus = cfg->bus, .clock = cfg->clock, .address = cfg->address};
    bme68x_format_id(0u, s->chip_id_text);
    bme68x_format_id(0u, s->variant_id_text);

    s->port.name = LOG_TAG;
    s->port.id = cfg->id;
    s->port.caps = SENS_CAP_TEMPERATURE | SENS_CAP_HUMIDITY | SENS_CAP_PRESSURE | SENS_CAP_GAS_RES |
                   SENS_CAP_IAQ;
    s->port.init = src_init;
    s->port.start = src_start;
    s->port.ready_in_ms = src_ready_in_ms;
    s->port.read = src_read;
    s->port.suspend = src_suspend;
    s->port.resume = src_resume;
    s->port.deinit = src_deinit;
    s->port.impl = s;
    return HAL_OK;
}
