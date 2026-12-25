// SPDX-License-Identifier: Apache-2.0
//
// Every number the SCD4x driver (scd4x_source.c, scd4x_hal.c) works with
// that is not a command code, in one place, each marked with where it comes
// from:
//
//   DATASHEET  Sensirion SCD4x datasheet, version 1.7, April 2025, with the
//              table or section it is in
//   MEASURED   on this project's board, with when
//   ESTIMATE   no source gives it; a reasoned guess, naming what replaces it
//   CHOICE     not a property of the sensor at all, but this driver's own
//              decision
//
// Command execution times are not here. Sensirion's code
// (vendor/scd4x_i2c.c) waits them itself, and the fake bus's SCD41 model
// (platform/host/i2c_models/scd41_model.c) holds the datasheet's figures
// independently -- so a vendor wait shorter than the datasheet makes the
// model refuse the next transfer and a test fail, rather than passing
// silently because both sides read the same constant.

#ifndef HAC_DRIVERS_SCD4X_SCD4X_LIMITS_H
#define HAC_DRIVERS_SCD4X_SCD4X_LIMITS_H

// DATASHEET, Table 7: the sensor reaches idle at most 30 ms after its supply
// rises. A driver cannot know how recently that happened -- on a board that
// powers the sensor from the switched 3V3, EPDiy's init raises it
// (docs/hardware/board_notes.md, "The sensor wiring this implies") -- so
// init() waits this out first.
#define SCD4X_POWER_UP_MS 30u

// DATASHEET, Table 9: wake_up takes at most 30 ms. The one sensor seen waking took 2 at
// most (docs/hardware/board_log.md, "What the SCD41 does where its datasheet is silent").
#define SCD4X_WAKE_UP_MS 30u

// DATASHEET, 3.6.1: the periodic measurement's signal update interval.
#define SCD4X_PERIODIC_INTERVAL_MS 5000u

// DATASHEET, Table 9: measure_single_shot's maximum duration.
#define SCD4X_SINGLE_SHOT_MS 5000u

// DATASHEET: the interval between single shots that the sensor's self-calibration is
// made for, its memory lasting the sensor's life (Sensirion's operation guide for low
// power, 4.2.2 and 4.2.4).
#define SCD4X_CALIBRATION_INTERVAL_MS 300000u

// DATASHEET, 3.11: the self-calibration takes the lowest CO2 of a period for fresh air's,
// its first period and those after it by the factory's setting; whole multiples of 4 h, 0
// being a correction at once.
#define SCD4X_CALIBRATION_INITIAL_H 44u
#define SCD4X_CALIBRATION_STANDARD_H 156u
#define SCD4X_CALIBRATION_STEP_H 4u

// DATASHEET, Table 1: the CO2 output range is 0 - 40,000 ppm.
#define SCD4X_CO2_MAX_PPM 40000u

// DATASHEET, 3.11.2: a reading with CO2 = 0 ppm is how the sensor reports
// "no CO2 value" (measure_single_shot_rht_only returns exactly that). Real
// air is never near 0 ppm, so 0 is an error, not a reading, and the lowest
// value accepted is 1.
#define SCD4X_CO2_MIN_PPM 1u

// DATASHEET, Table 3: the temperature measurement range, -10 to 60 C.
#define SCD4X_TEMPERATURE_MIN_C (-10.0f)
#define SCD4X_TEMPERATURE_MAX_C 60.0f

// DATASHEET, Table 2: the humidity measurement range, 0 to 100 %RH. The
// conversion (100 * word / 65535) cannot leave it; the check stays, so a
// changed conversion cannot slip past it.
#define SCD4X_HUMIDITY_MIN_RH 0.0f
#define SCD4X_HUMIDITY_MAX_RH 100.0f

// DATASHEET, 3.7.5: set_ambient_pressure accepts 70,000 - 120,000 Pa.
#define SCD4X_AMBIENT_PRESSURE_MIN_HPA 700.0f
#define SCD4X_AMBIENT_PRESSURE_MAX_HPA 1200.0f

// How long after the first start() following init() a reading is VAL_WARMUP
// rather than VAL_OK. The datasheet gives no warm-up for periodic measurement.
// CO2 is good long before temperature and humidity, so each has its own. Both
// start again with every init() that starts the sensor over; one that goes on
// measuring through a reset has behind it what it had its supply for
// (scd4x_source.h, "Resets").

// ESTIMATE: one CO2 response time (tau63, Table 1). In 16 recorded starts the
// first CO2 shown after it went on without a step into the ones that followed.
// To replace: a run with this at 0, from a cold start -- but not by less than a single
// shot takes: the first one after a wake_up must be discarded (Sensirion's operation
// guide, Table 1), and this is what does it.
#define SCD4X_CO2_WARMUP_MS 60000u

// CHOICE, the owner's of 2026-12-24: over by the second reading of a source measured
// every five minutes, a minute of margin off, since that is where the number on the
// screen can begin to move with this sensor (docs/adr/0049, second amendment). What the
// sensor takes off for its own warmth is that of a settled one. By 29 recorded starts in
// periodic mode against the BME680 beside it (docs/hardware/board_log.md, "Ten minutes of
// one temperature"), after 12 minutes or more without power it reads 1.1 C low and 3 % RH
// high at first, 0.4-0.6 C low at four minutes, 0.3-0.4 at five, and at eight is within
// 0.2 C; after a shorter cut it starts 1 C high and is there in three minutes. That is
// within the datasheet's own accuracy, 0.8 C and 6 % RH (Tables 2 and 3). After a change of
// mode the sensor's own warmth changes too, and with it what it reads, by 4 C: taken to be over
// as soon, an ESTIMATE. The one change recorded was within 0.1 C at ten minutes, and has nothing
// before that (docs/hardware/board_log.md, "The SCD41's single shots").
#define SCD4X_RHT_WARMUP_MS 240000u

// ESTIMATE: how long past a single shot's 5000 ms a refused address still
// means "measuring", not "gone". The datasheet's 5000 ms is a maximum, so a
// sensor still busy after it is out of specification -- but it is the
// sensor's clock against this board's, and nothing measures how far apart
// they run. Two shots seen in the test app, both ready at the first read after
// 5000 ms on this board's clock (2026-10-16), so the grace was never needed --
// too few to drop it. To replace: the battery mode's shots
// (docs/phase-5-plan.md, 5e).
#define SCD4X_BUSY_GRACE_MS 1000u

// CHOICE: how soon to ask again after the sensor said "not yet" -- a
// get_data_ready_status that was not ready, or a refused read. Sensirion's
// example polls every 100 ms; a quarter of a second costs one 1 ms command
// per poll and is still a twentieth of the 5 s interval.
#define SCD4X_NOT_READY_RETRY_MS 250u

#endif  // HAC_DRIVERS_SCD4X_SCD4X_LIMITS_H
