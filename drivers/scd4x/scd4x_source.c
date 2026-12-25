// SPDX-License-Identifier: Apache-2.0

#include "scd4x_source.h"

#include <stddef.h>
#include <string.h>

#include "scd4x_hal.h"
#include "scd4x_i2c.h"
#include "scd4x_limits.h"
#include "sensirion_common.h"
#include "sensirion_i2c.h"

#define LOG_TAG "scd4x"

// The conversions of datasheet 3.6.2: T = -45 + 175 * word / 65535 and
// RH = 100 * word / 65535. Done here from the raw words, in double, rather
// than with Sensirion's fixed-point scd4x_read_measurement(), whose
// 21875 / 8192 approximates 175000 / 65535 closely enough for display but
// puts the word for exactly 60 C at 59.998 -- and the range check is at the
// datasheet's limits.
#define TICKS_FULL_SCALE 65535.0
#define TEMPERATURE_OFFSET_C 45.0
#define TEMPERATURE_SPAN_C 175.0
#define HUMIDITY_SPAN_RH 100.0

#define PA_PER_HPA 100.0f

// get_serial_number: three words, 48 bits, big-endian (datasheet 3.10.2).
#define SERIAL_WORDS 3u
#define SERIAL_BYTES 6u
#define SERIAL_HEX_DIGITS 12u
#define BITS_PER_HEX_DIGIT 4u

static scd4x_source_t *self_of(sensor_source_t *port)
{
    return (scd4x_source_t *)port->impl;
}

static uint64_t now_ms(const scd4x_source_t *s)
{
    return s->cfg.clock->now_ms(s->cfg.clock);
}

static const char *mode_name(scd4x_mode_t mode)
{
    return mode == SCD4X_MODE_SINGLE_SHOT ? "single_shot" : "periodic";
}

const char *scd4x_variant_name(scd4x_variant_t variant)
{
    switch (variant) {
        case SCD4X_VARIANT_SCD40:
            return "SCD40";
        case SCD4X_VARIANT_SCD41:
            return "SCD41";
        case SCD4X_VARIANT_SCD43:
            return "SCD43";
        default:
            return "unknown";
    }
}

// What Sensirion's int16_t error code was, as the port saw it. Its code
// returns the HAL's own value unchanged, or CRC_ERROR when a word arrived
// with a bad checksum; scd4x_hal.c records the port's real answer.
static hal_status_t vendor_status(int16_t error)
{
    if (error == NO_ERROR) {
        return HAL_OK;
    }
    if (error == CRC_ERROR) {
        return HAL_ERR_IO;
    }
    const scd4x_hal_transfer_t last = scd4x_hal_last_transfer();
    return last.status != HAL_OK ? last.status : HAL_ERR_IO;
}

static void format_serial(uint64_t serial, char *out)
{
    static const char HEX[] = "0123456789abcdef";
    out[0] = '0';
    out[1] = 'x';
    for (unsigned i = 0; i < SERIAL_HEX_DIGITS; i++) {
        const unsigned shift = BITS_PER_HEX_DIGIT * (SERIAL_HEX_DIGITS - 1u - i);
        out[2u + i] = HEX[(serial >> shift) & 0xFu];
    }
    out[2u + SERIAL_HEX_DIGITS] = '\0';
}

static scd4x_variant_t variant_of(scd4x_sensor_variant v)
{
    switch (v) {
        case SCD4X_SENSOR_VARIANT_SCD40:
            return SCD4X_VARIANT_SCD40;
        case SCD4X_SENSOR_VARIANT_SCD41:
            return SCD4X_VARIANT_SCD41;
        case SCD4X_SENSOR_VARIANT_SCD43:
            return SCD4X_VARIANT_SCD43;
        default:
            return SCD4X_VARIANT_UNKNOWN;
    }
}

static void log_failure(const scd4x_source_t *s, const char *msg, const char *step,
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

// measure_single_shot without its wait. Sensirion's scd4x_measure_single_shot()
// sleeps the whole 5000 ms inside the call; this sends the same command
// through the same framing (sensirion_i2c.h) and leaves the wait to
// ready_in_ms().
static hal_status_t send_without_wait(const scd4x_source_t *s, uint16_t command)
{
    uint8_t buffer[SENSIRION_COMMAND_SIZE];
    const uint16_t n = sensirion_i2c_add_command16_to_buffer(buffer, 0u, command);
    return vendor_status(sensirion_i2c_write_data(s->cfg.address, buffer, n));
}

static measurement_f32_t judge(const scd4x_source_t *s, float value, bool in_range,
                               uint64_t warm_at_ms, uint64_t now)
{
    if (!in_range) {
        return measurement_status(VAL_ERROR, now, s->cfg.id);
    }
    if (now < warm_at_ms) {
        return measurement_status(VAL_WARMUP, now, s->cfg.id);
    }
    return measurement_ok(value, now, s->cfg.id);
}

// Temperature and humidity; everything else VAL_UNAVAILABLE.
static void fill_rht(const scd4x_source_t *s, sensor_sample_t *out, uint16_t t_word,
                     uint16_t rh_word, uint64_t now)
{
    const float t = (float)(-TEMPERATURE_OFFSET_C + TEMPERATURE_SPAN_C * t_word / TICKS_FULL_SCALE);
    const float rh = (float)(HUMIDITY_SPAN_RH * rh_word / TICKS_FULL_SCALE);

    memset(out, 0, sizeof *out);
    out->temperature_c = judge(s, t, t >= SCD4X_TEMPERATURE_MIN_C && t <= SCD4X_TEMPERATURE_MAX_C,
                               s->kept.rht_good_ms, now);
    out->humidity_rh = judge(s, rh, rh >= SCD4X_HUMIDITY_MIN_RH && rh <= SCD4X_HUMIDITY_MAX_RH,
                             s->kept.rht_good_ms, now);
}

static void fill_sample(const scd4x_source_t *s, sensor_sample_t *out, uint16_t co2_word,
                        uint16_t t_word, uint16_t rh_word, uint64_t now)
{
    fill_rht(s, out, t_word, rh_word, now);
    out->co2_ppm =
        judge(s, (float)co2_word, co2_word >= SCD4X_CO2_MIN_PPM && co2_word <= SCD4X_CO2_MAX_PPM,
              s->kept.co2_good_ms, now);
}

// The bus or the sensor failed: every capability VAL_ERROR, and the next
// attempt no sooner than the sensor's own interval -- a failing sensor is not
// polled faster than a working one.
static hal_status_t fail(scd4x_source_t *s, sensor_sample_t *out, hal_status_t status)
{
    const uint64_t now = now_ms(s);
    sensor_sample_set_status(out, s->port.caps, VAL_ERROR, now, s->cfg.id);
    s->next_read_ms = now + SCD4X_PERIODIC_INTERVAL_MS;
    if (s->mode == SCD4X_MODE_SINGLE_SHOT) {
        s->measuring = false;  // the shot is lost; the next start() takes another
    }
    if (!s->kept.failing) {
        log_failure(s, "read failed", "read", status);  // once, not every interval
        s->kept.failing = true;
    }
    return status;
}

// Ask again soon -- but never sooner than a reading is expected anyway, so
// a read() before ready_in_ms() said to does not shorten the wait.
static hal_status_t not_yet(scd4x_source_t *s)
{
    const uint64_t retry_ms = now_ms(s) + SCD4X_NOT_READY_RETRY_MS;
    if (retry_ms > s->next_read_ms) {
        s->next_read_ms = retry_ms;
    }
    return HAL_ERR_NOT_READY;
}

// A failed read_measurement that means "not yet", not "gone" (scd4x_source.h,
// "Busy, not absent").
static bool means_not_yet(const scd4x_source_t *s, int16_t error)
{
    if (error == CRC_ERROR) {
        return false;
    }
    const scd4x_hal_transfer_t last = scd4x_hal_last_transfer();
    if (last.status != HAL_ERR_NOT_FOUND) {
        return false;
    }
    if (last.was_read) {
        return true;  // the command was acknowledged; nothing is buffered yet
    }
    return s->mode == SCD4X_MODE_SINGLE_SHOT && now_ms(s) < s->busy_until_ms + SCD4X_BUSY_GRACE_MS;
}

// The warm-ups of a sensor that has been measuring for `already_ms`.
static void begin_warm_up(scd4x_source_t *s, uint64_t already_ms)
{
    const uint64_t now = now_ms(s);
    s->kept.started = true;
    s->kept.co2_good_ms =
        now + ((already_ms < SCD4X_CO2_WARMUP_MS) ? SCD4X_CO2_WARMUP_MS - already_ms : 0u);
    s->kept.rht_good_ms =
        now + ((already_ms < SCD4X_RHT_WARMUP_MS) ? SCD4X_RHT_WARMUP_MS - already_ms : 0u);
}

static hal_status_t unusable(const scd4x_source_t *s, const char *step, hal_status_t status)
{
    log_failure(s, "sensor not usable", step, status);
    return status;
}

// Who the sensor is, which only an idle one says.
static hal_status_t read_identity(scd4x_source_t *s)
{
    uint16_t words[SERIAL_WORDS] = {0u, 0u, 0u};
    hal_status_t status = vendor_status(scd4x_get_serial_number(words, SERIAL_WORDS));
    if (status != HAL_OK) {
        return unusable(s, "get_serial_number", status);
    }
    // Sensirion copies the serial's bytes into `words` as they came off the
    // wire, most significant first, whatever this CPU's byte order.
    const uint8_t *bytes = (const uint8_t *)words;
    s->kept.serial = 0u;
    for (unsigned i = 0; i < SERIAL_BYTES; i++) {
        s->kept.serial = (s->kept.serial << 8) | bytes[i];
    }
    format_serial(s->kept.serial, s->serial_text);

    // get_sensor_variant arrived in datasheet version 1.6; firmware older
    // than that may refuse it, which leaves the variant unknown rather than
    // the sensor unusable. Any other failure is the bus.
    scd4x_sensor_variant variant = SCD4X_SENSOR_VARIANT_MASK;
    status = vendor_status(scd4x_get_sensor_variant(&variant));
    if (status == HAL_OK) {
        s->kept.variant = variant_of(variant);
    } else if (status != HAL_ERR_IO) {
        return unusable(s, "get_sensor_variant", status);
    }
    return HAL_OK;
}

static bool has_single_shots(const scd4x_source_t *s)
{
    return s->kept.variant != SCD4X_VARIANT_SCD40;
}

// Idle, and with the settings its EEPROM holds, whatever the last firmware changed.
static hal_status_t start_over(scd4x_source_t *s)
{
    hal_status_t status = vendor_status(scd4x_stop_periodic_measurement());
    if (status != HAL_OK) {
        return unusable(s, "stop_periodic_measurement", status);
    }
    status = vendor_status(scd4x_reinit());
    if (status != HAL_OK) {
        return unusable(s, "reinit", status);
    }
    s->kept.calibrated_for_ms = SCD4X_CALIBRATION_INTERVAL_MS;  // the EEPROM's: the factory's
    status = read_identity(s);
    if (status == HAL_OK && s->mode == SCD4X_MODE_SINGLE_SHOT && !has_single_shots(s)) {
        log_failure(s, "single shot needs an SCD41 or SCD43", "mode", HAL_ERR_UNSUPPORTED);
        return HAL_ERR_UNSUPPORTED;
    }
    return status;
}

static bool says_who_it_is(void)
{
    uint16_t words[SERIAL_WORDS];
    return scd4x_get_serial_number(words, SERIAL_WORDS) == NO_ERROR;
}

// Whether a sensor that refuses its serial number does so because it measures by itself:
// then it answers this, and one that is not there, or busy with a command, does not.
static bool measures_by_itself(void)
{
    bool ready = false;
    return vendor_status(scd4x_get_data_ready_status(&ready)) == HAL_OK;
}

// Whether the sensor measures by itself; and wakes one that has been asleep since a
// power_down(), this boot's or an earlier one's. Both refuse to say who they are, but one
// asleep is woken by the question (scd4x_source.h, "Asleep"), so it is asked twice, and
// only then sent the wake_up that its datasheet has for that. Returns whether it was asleep:
// one that is not there says as little, and start_over() then finds it missing.
static bool find_and_wake(scd4x_source_t *s)
{
    if (says_who_it_is()) {
        return false;
    }
    s->cfg.clock->delay_ms(s->cfg.clock, SCD4X_WAKE_UP_MS);
    if (says_who_it_is()) {
        return true;
    }
    s->found_measuring = measures_by_itself();
    if (!s->found_measuring) {
        (void)scd4x_wake_up();  // never acknowledged (its datasheet, 3.11.4)
    }
    return !s->found_measuring;
}

static hal_status_t src_init(sensor_source_t *self)
{
    scd4x_source_t *s = self_of(self);
    const bool first = !s->init_tried;
    memset(&s->kept, 0, sizeof s->kept);
    s->init_tried = true;
    s->initialized = false;
    s->goes_on = false;
    s->measuring = false;
    s->next_read_ms = 0u;
    s->busy_until_ms = 0u;
    s->found_measuring = false;
    format_serial(0u, s->serial_text);

    hal_status_t status = scd4x_hal_claim(s, s->cfg.bus, s->cfg.clock);
    if (status != HAL_OK) {
        return unusable(s, "claim", status);
    }
    scd4x_init(s->cfg.address);

    // The supply may have risen only just now (scd4x_limits.h).
    s->cfg.clock->delay_ms(s->cfg.clock, SCD4X_POWER_UP_MS);

    const bool woken = find_and_wake(s);
    if (s->found_measuring && first && s->mode == SCD4X_MODE_PERIODIC) {
        s->goes_on = true;
        begin_warm_up(s, s->cfg.measured_for_ms);
    } else {
        status = start_over(s);
        if (status != HAL_OK) {
            return status;
        }
    }

    const log_field_t fields[] = {
        log_u64("address", s->cfg.address),
        log_str("serial", s->serial_text),
        log_str("variant", scd4x_variant_name(s->kept.variant)),
        log_str("mode", mode_name(s->mode)),
        log_bool("found_measuring", s->found_measuring),
        log_bool("goes_on", s->goes_on),
        log_bool("woken", woken),
    };
    port_log_write(s->cfg.log, LOG_LEVEL_INFO, LOG_TAG, "sensor ready", fields,
                   sizeof fields / sizeof fields[0]);
    s->initialized = true;
    return HAL_OK;
}

// The interval the self-calibration has to be set for now. Periodic measurement keeps
// the time itself, as the factory's periods have it.
static uint32_t calibration_interval(const scd4x_source_t *s)
{
    return (s->mode == SCD4X_MODE_SINGLE_SHOT && s->interval_ms > 0u)
               ? s->interval_ms
               : SCD4X_CALIBRATION_INTERVAL_MS;
}

// Before a measurement, while the sensor is idle. A failure is the start's: the next one
// tries again.
static hal_status_t set_calibration(scd4x_source_t *s)
{
    const uint32_t interval_ms = calibration_interval(s);
    if (interval_ms == s->kept.calibrated_for_ms || s->kept.variant != SCD4X_VARIANT_SCD41) {
        return HAL_OK;
    }
    const uint16_t initial_h =
        scd4x_self_calibration_period_h(SCD4X_CALIBRATION_INITIAL_H, interval_ms);
    const uint16_t standard_h =
        scd4x_self_calibration_period_h(SCD4X_CALIBRATION_STANDARD_H, interval_ms);
    hal_status_t status =
        vendor_status(scd4x_set_automatic_self_calibration_initial_period(initial_h));
    if (status == HAL_OK) {
        status = vendor_status(scd4x_set_automatic_self_calibration_standard_period(standard_h));
    }
    if (status != HAL_OK) {
        log_failure(s, "self-calibration not set", "set_periods", status);
        return status;
    }
    s->kept.calibrated_for_ms = interval_ms;
    const log_field_t fields[] = {
        log_u64("interval_ms", interval_ms),
        log_u64("initial_h", initial_h),
        log_u64("standard_h", standard_h),
    };
    port_log_write(s->cfg.log, LOG_LEVEL_INFO, LOG_TAG, "self-calibration set", fields,
                   sizeof fields / sizeof fields[0]);
    return HAL_OK;
}

static hal_status_t start_periodic(scd4x_source_t *s)
{
    if (s->measuring) {
        return HAL_OK;
    }
    const uint64_t now = now_ms(s);
    if (s->goes_on) {
        s->goes_on = false;
        s->next_read_ms = now;  // its last reading waits to be fetched
    } else {
        hal_status_t status = set_calibration(s);
        if (status == HAL_OK) {
            status = vendor_status(scd4x_start_periodic_measurement());
        }
        if (status != HAL_OK) {
            return status;
        }
        s->next_read_ms = now + SCD4X_PERIODIC_INTERVAL_MS;
        if (s->cfg.periodic_begins != NULL) {
            s->cfg.periodic_begins();
        }
    }
    s->measuring = true;
    return HAL_OK;
}

static hal_status_t start_single_shot(scd4x_source_t *s)
{
    const uint64_t now = now_ms(s);
    if (now < s->busy_until_ms) {
        return HAL_ERR_BUSY;  // the previous shot is still being measured
    }
    hal_status_t status = set_calibration(s);
    if (status == HAL_OK) {
        status = send_without_wait(s, (uint16_t)SCD4X_MEASURE_SINGLE_SHOT_CMD_ID);
    }
    if (status != HAL_OK) {
        return status;
    }
    s->measuring = true;
    s->busy_until_ms = now + SCD4X_SINGLE_SHOT_MS;
    s->next_read_ms = s->busy_until_ms;
    return HAL_OK;
}

static hal_status_t src_start(sensor_source_t *self)
{
    scd4x_source_t *s = self_of(self);
    if (!s->initialized) {
        return HAL_ERR_INVALID_ARG;
    }
    const hal_status_t status =
        (s->mode == SCD4X_MODE_PERIODIC) ? start_periodic(s) : start_single_shot(s);
    if (status == HAL_OK && !s->kept.started) {
        begin_warm_up(s, 0u);
    }
    return status;
}

static uint32_t src_ready_in_ms(const sensor_source_t *self)
{
    const scd4x_source_t *s = (const scd4x_source_t *)self->impl;
    if (!s->measuring) {
        return 0u;
    }
    const uint64_t now = now_ms(s);
    if (s->next_read_ms <= now) {
        return 0u;
    }
    const uint64_t wait = s->next_read_ms - now;
    return wait > UINT32_MAX ? UINT32_MAX : (uint32_t)wait;
}

static hal_status_t src_read(sensor_source_t *self, sensor_sample_t *out)
{
    scd4x_source_t *s = self_of(self);
    if (!s->initialized || !s->measuring) {
        return HAL_ERR_NOT_READY;
    }
    const bool single_shot = (s->mode == SCD4X_MODE_SINGLE_SHOT);
    if (single_shot && now_ms(s) < s->busy_until_ms) {
        return HAL_ERR_NOT_READY;  // measuring: the sensor must not be addressed
    }

    if (!single_shot) {
        bool ready = false;
        const hal_status_t status = vendor_status(scd4x_get_data_ready_status(&ready));
        if (status != HAL_OK) {
            return fail(s, out, status);
        }
        if (!ready) {
            return not_yet(s);
        }
    }

    uint16_t co2 = 0u;
    uint16_t t = 0u;
    uint16_t rh = 0u;
    const int16_t error = scd4x_read_measurement_raw(&co2, &t, &rh);
    if (error != NO_ERROR) {
        if (means_not_yet(s, error)) {
            return not_yet(s);
        }
        return fail(s, out, vendor_status(error));
    }

    const uint64_t now = now_ms(s);
    fill_sample(s, out, co2, t, rh, now);
    if (s->kept.failing) {
        s->kept.failing = false;
        port_log_write(s->cfg.log, LOG_LEVEL_INFO, LOG_TAG, "reading again", NULL, 0u);
    }
    if (single_shot) {
        s->measuring = false;  // collected; the next start() takes another
    } else {
        s->next_read_ms = now + SCD4X_PERIODIC_INTERVAL_MS;
    }
    return HAL_OK;
}

// A stopped periodic measurement has nothing to go on with: its readings start
// anew, with init().
static hal_status_t suspend_periodic(scd4x_source_t *s, size_t *size)
{
    if (s->measuring || s->goes_on) {
        const hal_status_t status = vendor_status(scd4x_stop_periodic_measurement());
        if (status != HAL_OK) {
            return status;
        }
        s->measuring = false;
        s->goes_on = false;
    }
    *size = 0u;
    return HAL_OK;
}

static hal_status_t src_suspend(sensor_source_t *self, void *state, size_t *size)
{
    scd4x_source_t *s = self_of(self);
    if (!s->initialized) {
        *size = 0u;
        return HAL_OK;
    }
    if (s->mode == SCD4X_MODE_PERIODIC) {
        return suspend_periodic(s, size);
    }
    if (s->measuring) {
        return HAL_ERR_BUSY;  // ready_in_ms() says how long until read()
    }
    return sensor_state_write(state, size, &s->kept, sizeof s->kept);
}

// Only the single shots leave a state, so it is they that go on.
static hal_status_t src_resume(sensor_source_t *self, const void *state, size_t size)
{
    scd4x_source_t *s = self_of(self);
    hal_status_t status = sensor_state_read(state, size, &s->kept, sizeof s->kept);
    if (status == HAL_OK) {
        status = scd4x_hal_claim(s, s->cfg.bus, s->cfg.clock);
    }
    if (status != HAL_OK) {
        return status;
    }
    scd4x_init(s->cfg.address);
    format_serial(s->kept.serial, s->serial_text);
    s->mode = SCD4X_MODE_SINGLE_SHOT;
    s->interval_ms = s->kept.calibrated_for_ms;
    s->initialized = true;
    return HAL_OK;
}

// From idle alone (its datasheet, 3.11.3), and by the sensors that have single shots.
static hal_status_t src_power_down(sensor_source_t *self)
{
    scd4x_source_t *s = self_of(self);
    if (!s->initialized) {
        return HAL_ERR_NOT_READY;
    }
    if (s->measuring || s->goes_on) {
        return HAL_ERR_BUSY;
    }
    if (!has_single_shots(s)) {
        return HAL_ERR_UNSUPPORTED;
    }
    const hal_status_t status = vendor_status(scd4x_power_down());
    if (status == HAL_OK) {
        s->initialized = false;  // not a word to it now but init()'s: any would wake it
    }
    return status;
}

// Two readings apart by more than the sensor's own interval are two single shots:
// the periodic measurement between them would cost ten times as much.
static scd4x_mode_t mode_for(uint32_t interval_ms)
{
    return (interval_ms > SCD4X_PERIODIC_INTERVAL_MS) ? SCD4X_MODE_SINGLE_SHOT
                                                      : SCD4X_MODE_PERIODIC;
}

// The sensor idle, and known for who it is, before it measures in another mode.
// HAL_ERR_BUSY: the bus is another caller's, and the change is still to be made.
static hal_status_t leave_periodic(scd4x_source_t *s)
{
    hal_status_t status = HAL_OK;
    if (s->measuring || s->goes_on) {
        status = vendor_status(scd4x_stop_periodic_measurement());
        if (status == HAL_ERR_BUSY) {
            return status;  // the sensor has heard nothing, and measures on
        }
    }
    s->measuring = false;
    s->goes_on = false;
    if (status == HAL_OK && s->kept.serial == 0u) {
        status = read_identity(s);
        if (status == HAL_ERR_BUSY) {
            return status;  // idle, and asked again who it is at the next try
        }
    }
    s->initialized = s->kept.serial != 0u;  // still a stranger: init() starts it over
    return status;
}

static hal_status_t src_set_interval(sensor_source_t *self, uint32_t interval_ms)
{
    scd4x_source_t *s = self_of(self);
    const scd4x_mode_t mode = mode_for(interval_ms);
    if (mode == s->mode || !s->initialized) {
        s->mode = mode;
        s->interval_ms = interval_ms;
        return HAL_OK;
    }
    if (mode == SCD4X_MODE_SINGLE_SHOT && !has_single_shots(s)) {
        return HAL_ERR_UNSUPPORTED;
    }
    if (s->measuring && s->mode == SCD4X_MODE_SINGLE_SHOT) {
        return HAL_ERR_BUSY;
    }
    hal_status_t status = HAL_OK;
    if (mode == SCD4X_MODE_SINGLE_SHOT) {
        status = leave_periodic(s);
        if (status == HAL_ERR_BUSY) {
            return status;
        }
        if (status == HAL_OK && !has_single_shots(s)) {
            return HAL_ERR_UNSUPPORTED;  // only now known: the next start() is periodic again
        }
    }
    s->mode = mode;
    s->interval_ms = interval_ms;
    s->kept.rht_good_ms = now_ms(s) + SCD4X_RHT_WARMUP_MS;
    const log_field_t fields[] = {
        log_str("mode", mode_name(mode)),
        log_str("status", hal_status_name(status)),
    };
    port_log_write(s->cfg.log, LOG_LEVEL_INFO, LOG_TAG, "another mode", fields,
                   sizeof fields / sizeof fields[0]);
    return status;
}

static hal_status_t src_look(sensor_source_t *self, sensor_sample_t *out)
{
    scd4x_source_t *s = self_of(self);
    if (!s->initialized) {
        return HAL_ERR_NOT_READY;
    }
    if (s->mode != SCD4X_MODE_SINGLE_SHOT) {
        return HAL_ERR_UNSUPPORTED;
    }
    if (s->measuring) {
        return HAL_ERR_BUSY;
    }
    hal_status_t status = vendor_status(scd4x_measure_single_shot_rht_only());
    uint16_t co2 = 0u;  // none: 0 ppm is how the sensor says so (its datasheet, 3.11.2)
    uint16_t t = 0u;
    uint16_t rh = 0u;
    if (status == HAL_OK) {
        status = vendor_status(scd4x_read_measurement_raw(&co2, &t, &rh));
    }
    if (status == HAL_OK) {
        fill_rht(s, out, t, rh, now_ms(s));
    }
    return status;
}

static void src_deinit(sensor_source_t *self)
{
    scd4x_source_t *s = self_of(self);
    s->initialized = false;
    s->goes_on = false;
    s->measuring = false;
    scd4x_hal_release(s);
}

// The pressure, for the CO2 compensation; nothing else in `ambient` concerns
// this sensor. reinit() in init() puts the sensor back on its EEPROM's
// altitude setting, which is why the sensor manager hands this over again
// after every init() (docs/adr/0018-ambient-compensation-through-port-sensor.md).
static hal_status_t src_set_ambient(sensor_source_t *self, const sensor_ambient_t *ambient)
{
    scd4x_source_t *s = self_of(self);
    if (!s->initialized) {
        return HAL_ERR_NOT_READY;
    }
    if (ambient->pressure_hpa.status != VAL_OK) {
        return HAL_OK;
    }
    return scd4x_source_set_ambient_pressure(s, ambient->pressure_hpa.value);
}

hal_status_t scd4x_source_setup(scd4x_source_t *s, const scd4x_source_config_t *cfg)
{
    if (s == NULL || cfg == NULL || cfg->bus == NULL || cfg->clock == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    memset(s, 0, sizeof *s);
    s->cfg = *cfg;
    s->mode = cfg->mode;
    format_serial(0u, s->serial_text);

    s->port.name = LOG_TAG;
    s->port.id = cfg->id;
    s->port.caps = SENS_CAP_CO2 | SENS_CAP_TEMPERATURE | SENS_CAP_HUMIDITY;
    s->port.init = src_init;
    s->port.start = src_start;
    s->port.ready_in_ms = src_ready_in_ms;
    s->port.read = src_read;
    s->port.suspend = src_suspend;
    s->port.resume = src_resume;
    s->port.deinit = src_deinit;
    s->port.set_ambient = src_set_ambient;
    s->port.set_interval = src_set_interval;
    s->port.look = src_look;
    s->port.power_down = src_power_down;
    s->port.impl = s;
    return HAL_OK;
}

uint32_t scd4x_self_calibration_life_percent(uint32_t interval_ms)
{
    return (interval_ms >= SCD4X_CALIBRATION_INTERVAL_MS)
               ? 100u
               : interval_ms * 100u / SCD4X_CALIBRATION_INTERVAL_MS;
}

uint16_t scd4x_self_calibration_period_h(uint16_t hours, uint32_t interval_ms)
{
    const float steps = (float)hours * (float)SCD4X_CALIBRATION_INTERVAL_MS /
                        ((float)interval_ms * (float)SCD4X_CALIBRATION_STEP_H);
    const uint16_t whole = (uint16_t)(steps + 0.5f);
    return (uint16_t)(((whole > 0u) ? whole : 1u) * SCD4X_CALIBRATION_STEP_H);
}

hal_status_t scd4x_source_set_ambient_pressure(scd4x_source_t *s, float pressure_hpa)
{
    // Written so that NaN fails it too.
    if (!s->initialized || !(pressure_hpa >= SCD4X_AMBIENT_PRESSURE_MIN_HPA &&
                             pressure_hpa <= SCD4X_AMBIENT_PRESSURE_MAX_HPA)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (s->mode == SCD4X_MODE_SINGLE_SHOT && now_ms(s) < s->busy_until_ms) {
        return HAL_ERR_BUSY;
    }
    const uint32_t pa = (uint32_t)(pressure_hpa * PA_PER_HPA + 0.5f);
    return vendor_status(scd4x_set_ambient_pressure(pa));
}
