// SPDX-License-Identifier: Apache-2.0
//
// The SCD4x as a sensor_source_t (ports/port_sensor.h): CO2, temperature and
// humidity, read through Sensirion's own driver (vendor/scd4x_i2c.c) over
// port_i2c. It lives in drivers/, not platform/esp32_t5s3/, so a PC runs it
// over the fake bus and its SCD41 model exactly as the board runs it over
// adp_i2c (docs/adr/0014-sensor-sources-live-in-drivers.md).
//
// Two modes, one source -- set up in one of them, and in the one the pace asks for
// once set_interval() has said it:
//
//   * periodic (docs/requirements.md 11.2, USB power), when a reading is wanted
//     as often as the sensor gives one: start() starts the sensor's own
//     measurement, a new reading every 5 s; read() asks get_data_ready_status
//     and, when there is one, read_measurement.
//   * single shot (battery; SCD41 and SCD43 only), when it is wanted less often:
//     each start() triggers one measurement, and read() collects it 5 s later.
//     Between two of them look() reads temperature and humidity alone, by a
//     measure_single_shot_rht_only of 50 ms.
//
// Waiting. A command's execution time -- 1 ms for most, 500 ms for
// stop_periodic_measurement -- is waited inside Sensirion's call, through
// port_clock's delay_ms(): short, bounded, and only in init(), suspend(), power_down(),
// set_interval(), look() and scd4x_source_set_ambient_pressure(). A measurement
// of CO2 is never waited for.
// ready_in_ms() says when to call read(), and read() before then returns
// HAL_ERR_NOT_READY; in single-shot mode it does not even touch the bus,
// because the sensor must not be addressed while it measures.
//
// Busy, not absent. The sensor refuses its address while it executes a
// command (ports/port_i2c.h). So a refused address inside a window this
// source opened itself -- a single shot it started, plus SCD4X_BUSY_GRACE_MS
// -- means "still measuring", and read() returns HAL_ERR_NOT_READY; a read
// header refused right after an acknowledged read_measurement means "nothing
// buffered yet" (datasheet 3.6.2), likewise. A refused address anywhere else
// means the sensor is not answering.
//
// What read() leaves in `out`:
//
//   HAL_OK             CO2, temperature and humidity, each with its own
//                      status: VAL_ERROR outside the datasheet's range
//                      (scd4x_limits.h), else VAL_WARMUP after the first
//                      start(), CO2 for SCD4X_CO2_WARMUP_MS, temperature and
//                      humidity for SCD4X_RHT_WARMUP_MS -- and for that long
//                      after a change of mode, which changes how warm the sensor
//                      keeps itself -- else VAL_OK. For a sensor that a reset left
//                      measuring ("Resets") the time it has been at it
//                      counts. Every other field VAL_UNAVAILABLE.
//   HAL_ERR_NOT_READY  untouched: nothing new yet; ask again after
//                      ready_in_ms().
//   anything else      CO2, temperature and humidity VAL_ERROR: the bus or the
//                      sensor failed. HAL_ERR_NOT_FOUND: not answering;
//                      HAL_ERR_IO: a refused byte or a bad CRC;
//                      HAL_ERR_TIMEOUT: the bus.
//
// A stalled sensor -- one that never has data again -- is not an error here:
// read() keeps saying HAL_ERR_NOT_READY, and the readings it last returned
// age into VAL_STALE in the core (measurement_apply_age()).
//
// Resets. Whether a reset of the ESP32 power-cycles the sensor is the
// board's wiring (docs/hardware/board_notes.md, "The sensor wiring this
// implies"): fed from VDD3V3, as on this unit, none does; from the switched
// 3V3, RST does and esp_restart() does not. A sensor that kept its power is
// still measuring if it was, and then refuses all but five commands: init()
// asks for the serial number, which a measuring sensor refuses, and logs which
// case it was (found_measuring).
//
// One found so by the first init() after the source was set up, when a periodic
// measurement is what the pace asks for, is left to go on: its readings are good
// as soon as it has been measuring for its warm-up, before the reset and after it,
// where a sensor started over is off by a degree or two for minutes. Its
// settings are those the firmware before the reset gave it, and who it is stays
// unread until it is next idle. Any other is stopped and reinitialised, at about
// 0.56 s: an idle one, one that a battery's pace wants for single shots, and
// whatever a later init() finds, since that one is there to start a failing
// sensor over.
//
// Asleep (SCD41 and SCD43 only). power_down() leaves the sensor so for as long as it has its
// supply and nobody sends it a command, whatever happens to the ESP32. By its datasheet a
// wake_up ends that, which it never acknowledges. The board's sensor needs none: it refuses
// any command and wakes by it, while an empty probe, as a scan of the bus sends, leaves it
// asleep (docs/hardware/board_log.md, "What the SCD41 does where its datasheet is silent").
// init() wakes either, and logs that it did (woken). Two things come with it, by
// Sensirion's operation guide for the sensor (version 1, Table 1 and 4.3): the first
// measurement after a wake-up is to be discarded, which its warm-up does, and there is no
// self-calibration for a sensor put to sleep between its measurements, which this one never
// is: only when there are to be no more.
//
// The self-calibration (SCD41 only). The sensor takes the lowest CO2 of a period for
// that of fresh air, and in single shots tells the time by counting them, five minutes
// each. So the periods are written for the interval set_interval() named, before the
// first shot at it, and put back before the periodic measurement -- into the sensor's
// RAM, never its EEPROM, whose writes are few. It keeps them while it has its supply;
// init() has it load the factory's again. What it does not count: the shots beside the
// interval's, a tenth more on a lively day (docs/adr/0052), and the looks, which measure
// no CO2 -- an ASSUMPTION, as neither the datasheet nor the guide says.
//
// One SCD4x per image: see scd4x_hal.h.

#ifndef HAC_DRIVERS_SCD4X_SCD4X_SOURCE_H
#define HAC_DRIVERS_SCD4X_SCD4X_SOURCE_H

#include <stdbool.h>
#include <stdint.h>

#include "hal_status.h"
#include "port_clock.h"
#include "port_i2c.h"
#include "port_log.h"
#include "port_sensor.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SCD4X_MODE_PERIODIC = 0,
    SCD4X_MODE_SINGLE_SHOT,
} scd4x_mode_t;

typedef enum {
    SCD4X_VARIANT_UNKNOWN = 0,  // get_sensor_variant failed or named no known part
    SCD4X_VARIANT_SCD40,
    SCD4X_VARIANT_SCD41,
    SCD4X_VARIANT_SCD43,
} scd4x_variant_t;

typedef struct {
    port_i2c_t *bus;
    const port_clock_t *clock;
    const port_log_t *log;  // may be NULL
    uint8_t address;        // BOARD_SCD4X_I2C_ADDRESS on the board
    uint8_t id;             // becomes source_id on every reading
    scd4x_mode_t mode;      // until set_interval() says otherwise
    // How long a sensor found measuring by itself has been at it, as far as is known: what it
    // has behind it of its warm-up. 0 when it is not known.
    uint64_t measured_for_ms;
    // Told when the periodic measurement begins, for a composition that writes down when,
    // to know the above after the next reset. May be NULL.
    void (*periodic_begins)(void);
} scd4x_source_config_t;

// "0x" and twelve hex digits: the 48-bit serial number, for the log.
#define SCD4X_SERIAL_TEXT_LEN 15u

// What a deep sleep leaves of a source in single-shot mode (suspend(), resume()).
typedef struct {
    bool started;          // since init(): the two times below are set
    uint64_t co2_good_ms;  // when each warm-up is over
    uint64_t rht_good_ms;
    bool failing;     // the last read failed; logged once per streak
    uint64_t serial;  // 48 bits; 0 until it could be asked
    scd4x_variant_t variant;
    // The interval the sensor's self-calibration is set for; 0 when that is not known.
    uint32_t calibrated_for_ms;
} scd4x_kept_t;

typedef struct {
    sensor_source_t port;
    scd4x_source_config_t cfg;
    scd4x_kept_t kept;
    scd4x_mode_t mode;     // the configuration's, until set_interval()
    uint32_t interval_ms;  // what set_interval() said last; 0 before

    bool initialized;
    bool init_tried;         // since it was set up: the next init() starts the sensor over
    bool goes_on;            // init() left it measuring, and start() has not been called
    bool measuring;          // periodic: running; single shot: a shot not yet collected
    uint64_t next_read_ms;   // what ready_in_ms() counts down to
    uint64_t busy_until_ms;  // single shot: not to be addressed before this
    bool found_measuring;    // by the last init()
    char serial_text[SCD4X_SERIAL_TEXT_LEN];
} scd4x_source_t;

// Wires `s->port` up as a sensor_source_t named "scd4x", with CO2,
// temperature and humidity capabilities, set_ambient() for the pressure,
// set_interval(), look() and power_down().
// Touches no bus: init() does that.
// `s` and everything `cfg` points to must outlive the source.
// HAL_ERR_INVALID_ARG on a NULL bus or clock.
hal_status_t scd4x_source_setup(scd4x_source_t *s, const scd4x_source_config_t *cfg);

// Hands the sensor the ambient pressure for its CO2 compensation (datasheet
// 3.7.5) -- allowed while it measures, and recommended where the pressure
// changes. HAL_ERR_INVALID_ARG outside 700-1200 hPa or before init();
// HAL_ERR_BUSY while a single shot is being measured. The source's
// set_ambient() (ports/port_sensor.h) is this, for a VAL_OK pressure; the
// sensor manager calls it with the merged pressure -- the BME68x's on the
// board -- after every init() and whenever it moves by a hectopascal
// (docs/adr/0018-ambient-compensation-through-port-sensor.md).
hal_status_t scd4x_source_set_ambient_pressure(scd4x_source_t *s, float pressure_hpa);

const char *scd4x_variant_name(scd4x_variant_t variant);

// How much of the sensor's life the memory of its self-calibration lasts when it
// measures every `interval_ms`, in percent, 100 at most: it is made for a shot every
// five minutes, and lasts proportionally less at more (scd4x_limits.h).
uint32_t scd4x_self_calibration_life_percent(uint32_t interval_ms);

// `hours` as the sensor must be told them to be so long when it measures every
// `interval_ms`: it counts each single shot as five minutes (Sensirion's operation guide
// for low power, 4.2.2). To the nearest step the sensor takes, and never 0.
uint16_t scd4x_self_calibration_period_h(uint16_t hours, uint32_t interval_ms);

#ifdef __cplusplus
}
#endif

#endif  // HAC_DRIVERS_SCD4X_SCD4X_SOURCE_H
