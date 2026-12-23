// SPDX-License-Identifier: Apache-2.0
//
// The BME68x as a sensor_source_t (ports/port_sensor.h) measured as Bosch's
// BSEC2 library asks, with BSEC's index of air quality among its readings
// (docs/adr/0020-bsec-iaq.md). Bosch's Sensor API reads the sensor over
// port_i2c, as in bme68x_source.h; BSEC decides when it measures and with
// which heater profile, and turns each measurement into its outputs.
//
// Built only with the library -- CONFIG_HAC_BSEC on the board, HAC_BSEC on
// the host (cmake/bsec.cmake) -- which is not in this repository. A build
// without it measures the same sensor through bme68x_source.h, and shows raw
// gas resistance where this source puts IAQ (docs/requirements.md 17.2).
// There is no port between the two: one real implementation, chosen by the
// composition.
//
// The schedule is BSEC's. Each call of bsec_sensor_control() says whether to
// measure now, with which oversampling and which heater temperature and
// duration, and when to call again: 300 s later in ultra-low-power mode
// (HAC_BSEC_PERIOD_MS, docs/adr/0049), counted from the call itself, so a late
// call moves every later one. The first one or two after a start are its
// "power-on conditioning" -- the heater at 380 C for a second, 3 s before the
// next -- and give no reading; then 400 C for 1943 ms (BSEC 2.6.1.0 with this
// configuration, seen on the host). This source makes the call only once its
// time has come, never before -- BSEC answers an early call with a warning and
// no measurement -- from whichever of start() and read() the caller makes at that
// time:
//
//   start()        HAL_OK: the schedule runs from now until the next init().
//                  If BSEC's time has come, its call and the measurement it
//                  asks for begin here; so does a measurement that failed no
//                  longer ago than BSEC tolerates, once more.
//   ready_in_ms()  while a measurement runs, how long until it is done, by
//                  Bosch's estimate plus the heater's time; otherwise how
//                  long until BSEC's next call. 0 means now.
//   read()         a finished measurement collected and handed to BSEC:
//                  HAL_OK with the sample. Otherwise HAL_ERR_NOT_READY with
//                  `out` untouched -- after making BSEC's call and starting
//                  its measurement, if their time has come; and after a
//                  measurement that only conditioned the heater. Before
//                  start(), it touches nothing.
//
// So under the sensor manager the call is made at the first poll after
// BSEC's time, and is as late as that poll. BSEC tolerates 6.25 % of the
// period, 18.75 s, and nothing the event loop does takes as long; a later call is
// still answered, and measured, with BSEC_W_SC_CALL_TIMING_VIOLATION. It is
// logged at WARN with how late it was and how many there have been, and
// counted in late_calls.
//
// What read() leaves in `out` on HAL_OK:
//
//   temperature,   BSEC's heat-compensated outputs -- the sensor's own
//   humidity       heating taken off by BSEC, HAC_BSEC_DEVICE_HEAT_C (an
//                  ESTIMATE) for the board's -- VAL_OK.
//   pressure       the sensor's, in hPa, VAL_OK; VAL_ERROR outside the
//                  operating range.
//   gas_resistance the sensor's, status by bme68x_bsec_gas_status(): BSEC's
//                  stabilization and run-in statuses, not a fixed burn-in.
//   iaq            BSEC's index, status by bme68x_bsec_iaq_status() from its
//                  accuracy (0 is a warm-up, 1-3 a reading), and the accuracy
//                  itself as value_accuracy_t (bme68x_bsec_iaq_accuracy());
//                  VAL_ERROR when BSEC returned none, as without valid gas.
//   co2, voc       VAL_UNAVAILABLE, always. BSEC's CO2 equivalent is an
//                  estimate from VOCs, not CO2 (requirements 4.1, 13.3): it
//                  is not subscribed to, so not even computed. Its breath-VOC
//                  equivalent, in ppm, is not the VOC index either.
//
// The first reading after init() is made otherwise, since the conditioning burst
// 3 s before it has warmed the sensor and changed its gas element: temperature and
// humidity are those of the measurement before that burst, gas resistance and IAQ
// are VAL_WARMUP, whatever BSEC says of them.
//
// A die temperature outside the operating range makes all five VAL_ERROR,
// and that measurement is not handed to BSEC. A bus or sensor failure makes
// all five VAL_ERROR and abandons the measurement, as in bme68x_source.h;
// BSEC's own refusals (a negative result) count as HAL_ERR_IO, warnings are
// logged once per streak and the outputs used.
//
// init() brings the sensor up exactly as bme68x_source does (bme68x_common.h:
// start-up time, soft reset, ids, a check that it sleeps) and then BSEC: the
// configuration of cmake/bsec.cmake and the subscription above, through
// BSEC's multi-instance interface into this source's own instance.
//
// What BSEC has learnt outlives both (docs/adr/0050). Called again -- a failing
// sensor started over -- init() takes the state from the instance before BSEC
// is reset and gives it back after. The first init() after a restart takes the
// one that `store` last saved, every HAC_BSEC_STATE_SAVE_INTERVAL_MS, and lets
// BSEC's time go on from it by the time that has passed on the wall clock: BSEC
// judges by itself whether the gap costs it its accuracy. One saved under another
// configuration, or that BSEC refuses, is not used: BSEC starts afresh, and the
// next save replaces it.

#ifndef HAC_DRIVERS_BME68X_BME68X_BSEC_SOURCE_H
#define HAC_DRIVERS_BME68X_BME68X_BSEC_SOURCE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "bme68x.h"
#include "bme68x_bsec_limits.h"
#include "bme68x_common.h"
#include "bme68x_hal.h"
#include "hal_status.h"
#include "port_clock.h"
#include "port_i2c.h"
#include "port_log.h"
#include "port_sensor.h"

#ifdef __cplusplus
extern "C" {
#endif

// BSEC's state as it is stored: whole, or not at all.
typedef struct {
    char config[HAC_BSEC_CONFIG_NAME_BYTES];  // the configuration that learnt it
    int64_t bsec_ms;                          // BSEC's time when it was taken
    uint64_t wall_ms;                         // and the wall clock's, UTC; 0 if it was not set
    uint32_t state_len;
    uint8_t state[HAC_BSEC_STATE_BYTES];
} bme68x_bsec_record_t;

// Where the record is kept through a restart and a loss of power. Functions and
// not a port: the board has one, over NVS, and no other program runs BSEC.
typedef struct {
    // The record last saved. HAL_ERR_NOT_FOUND if there is none of `size` bytes.
    hal_status_t (*load)(void *ctx, void *record, size_t size);
    // Once HAL_OK, a load() gives this record; until then, the one before.
    hal_status_t (*save)(void *ctx, const void *record, size_t size);
    void *ctx;
} bme68x_bsec_store_t;

typedef struct {
    port_i2c_t *bus;
    const port_clock_t *clock;
    const port_log_t *log;      // may be NULL
    uint8_t address;            // BOARD_BME68X_I2C_ADDRESS on the board
    uint8_t id;                 // becomes source_id on every reading
    bme68x_bsec_store_t store;  // without load and save, a restart starts BSEC afresh
} bme68x_bsec_source_config_t;

// "255.255.255.255" and its terminator.
#define BME68X_BSEC_VERSION_TEXT_LEN 16u

typedef struct {
    sensor_source_t port;
    bme68x_bsec_source_config_t cfg;
    bme68x_hal_t hal;

    // Bosch's Sensor API: the calibration it read, and the settings BSEC last
    // asked for, with which of the inputs it wants from the measurement.
    struct bme68x_dev dev;
    struct bme68x_conf conf;
    struct bme68x_heatr_conf heater;
    uint32_t process_data;

    // BSEC: this source's instance, and its state on the way out or in.
    _Alignas(max_align_t) uint8_t instance[HAC_BSEC_INSTANCE_BYTES];
    bool bsec_started;       // the instance has been initialised since setup
    int64_t bsec_ahead_ms;   // BSEC's time less the clock's: what went before this boot
    const char *state_from;  // what the last init() started BSEC with, for the log
    uint64_t next_save_ms;
    bme68x_bsec_record_t record;
    char bsec_version_text[BME68X_BSEC_VERSION_TEXT_LEN];

    bool initialized;
    bool running;             // start() since init()
    bool next_call_known;     // BSEC has named its next call since init()
    uint64_t next_call_ms;    // when BSEC wants bsec_sensor_control() next
    bool owed;                // a measurement BSEC asked for that it has not been given
    uint64_t asked_ms;        // when it asked
    bool measuring;           // a measurement BSEC asked for, not yet collected
    uint64_t measured_at_ms;  // when it began: its inputs' time stamp
    uint64_t ready_at_ms;     // when it should be done
    uint64_t next_read_ms;    // what ready_in_ms() counts down to while measuring
    uint16_t heater_temp_c;   // the heater profile last used, logged on a change
    uint16_t heater_dur_ms;

    // For the first reading since init(): what the sensor measured before its
    // heater first ran.
    bool unheated_kept;
    measurement_f32_t unheated_temperature_c;
    measurement_f32_t unheated_humidity_rh;
    bool first_reading_given;

    // BSEC's verdicts, logged on a change.
    bool have_accuracy;
    uint8_t iaq_accuracy;
    bool have_gas_state;
    bool stabilized;
    bool run_in_done;

    uint32_t measurements;    // measurements begun since setup
    uint32_t late_calls;      // calls BSEC answered BSEC_W_SC_CALL_TIMING_VIOLATION
    bool failing;             // the last read failed; logged once per streak
    bool gas_failing;         // the last gas value was not valid; likewise
    bool bsec_warning;        // the last bsec_do_steps() warned; likewise
    bool calibration_logged;  // the first init() logs the sensor's calibration

    uint8_t chip_id;
    uint8_t variant_id;
    char chip_id_text[BME68X_ID_TEXT_LEN];
    char variant_id_text[BME68X_ID_TEXT_LEN];
} bme68x_bsec_source_t;

// Wires `s->port` up as a sensor_source_t named "bme68x_bsec", with
// temperature, humidity, pressure, gas-resistance and IAQ capabilities. Touches
// neither the bus nor BSEC: init() does that. `s` and everything `cfg` points
// to must outlive the source. HAL_ERR_INVALID_ARG on a NULL bus or clock.
hal_status_t bme68x_bsec_source_setup(bme68x_bsec_source_t *s,
                                      const bme68x_bsec_source_config_t *cfg);

#ifdef __cplusplus
}
#endif

#endif  // HAC_DRIVERS_BME68X_BME68X_BSEC_SOURCE_H
