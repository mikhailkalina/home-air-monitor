// SPDX-License-Identifier: Apache-2.0
//
// The numbers bme68x_bsec_source.c works with beyond bme68x_limits.h's, in one
// place, marked as bme68x_limits.h marks its own (DATASHEET, ESTIMATE,
// CHOICE), plus:
//
//   BSEC      Bosch's BSEC 2.6.1.0, its headers or its integration guide
//             (BST-BME-Integration-Guide-AN011-61, 2024-07-25)
//   MEASURED  read off the library itself
//
// No Bosch header is included here, so the composition can include this
// file's source header without Bosch's include paths. Where a number here is
// one of Bosch's macros, bme68x_bsec_source.c checks the two agree at compile
// time.

#ifndef HAC_DRIVERS_BME68X_BME68X_BSEC_LIMITS_H
#define HAC_DRIVERS_BME68X_BME68X_BSEC_LIMITS_H

// CHOICE, within BSEC: ultra-low-power mode, a measurement every 300 s
// (BSEC_SAMPLE_RATE_ULP), the one mode for this sensor's life, on USB as on a
// battery (docs/adr/0049): Bosch asks that it is not changed, and what BSEC has
// learnt in one mode is worth nothing in the other. The configuration
// cmake/bsec.cmake links is the one for that rate ("_300s_"), and the two must
// agree. The composition registers the source with the sensor manager at this
// interval.
#define HAC_BSEC_PERIOD_MS 300000u

// BSEC, integration guide 3.2 and 3.3.4.1: a call of bsec_sensor_control()
// may come at most 6.25 % of the period after the time BSEC asked for before
// BSEC answers BSEC_W_SC_CALL_TIMING_VIOLATION. MEASURED on the host's library:
// 18 s late is accepted, 19 s is not. It says what "late" means in the log, and
// for how long a measurement that failed is still worth taking again for the
// call that asked for it.
#define HAC_BSEC_LATE_TOLERANCE_MS 18750u

// MEASURED: one instance of BSEC 2.6.1.0's IAQ solution, in bytes:
// bsec_get_instance_size_m() on the x86-64 Linux library, and the 1296 bytes
// of .bss Bosch's own size log lists for the ESP32-S3 library
// (bin/esp/esp32_s3/libalgobsec.a.Size.log). Each source holds its own
// instance through BSEC's multi-instance interface, so no two sources share
// a global (a test can make as many as it likes). init() refuses to run with
// HAL_ERR_NO_MEM if the library linked asks for more.
#define HAC_BSEC_INSTANCE_BYTES 1296u

// BSEC: BSEC_MAX_STATE_BLOB_SIZE, the most bsec_get_state_m() returns.
#define HAC_BSEC_STATE_BYTES 180u

// Room for the name of a configuration (HAC_BSEC_CONFIG_NAME, "bme680_iaq_33v_300s_4d")
// and its terminator, in what is stored of BSEC's state.
#define HAC_BSEC_CONFIG_NAME_BYTES 32u

// CHOICE: how often BSEC's state is stored: what a restart can cost of its
// learning at most, against wear of whatever keeps it. An hour is a quarter of
// a percent of the four days BSEC looks back over. On the board it is 24 writes
// a day of some 320 bytes into NVS, whose 24 KB of flash, good for 100,000
// erases a sector (DATASHEET of common NOR flash), then last for centuries.
#define HAC_BSEC_STATE_SAVE_INTERVAL_MS 3600000u

// ESTIMATE: how much warmer the board and its surroundings keep the sensor
// than the room, beyond the sensor's own heater -- which BSEC compensates for
// itself, by its configuration's mode and supply. BSEC subtracts this from its
// heat-compensated temperature (BSEC_INPUT_HEATSOURCE) and moves humidity to
// match. Not measured on this board: 0 until the temperature comparison of
// board_log.md's "Phase 3c's measurements" -- the BME68x beside a reference
// thermometer -- gives it a value. Bosch's own example uses the offset of its
// own application board, which is not this one.
#define HAC_BSEC_DEVICE_HEAT_C 0.0f

#endif  // HAC_DRIVERS_BME68X_BME68X_BSEC_LIMITS_H
