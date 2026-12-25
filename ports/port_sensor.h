// SPDX-License-Identifier: Apache-2.0
//
// The sensor abstraction, one level above the bus.
//
// sensor_source_t is the seam the simulator plugs into: on hardware, impl is
// a driver talking over port_i2c; on a PC it is CSV playback
// (platform/host/replay/replay_source.h). The sensor manager sees the same
// interface either way, which is what lets fault tolerance, thresholds and
// the UI be exercised without hardware (see docs/architecture.md §5.3).

#ifndef HAC_PORTS_PORT_SENSOR_H
#define HAC_PORTS_PORT_SENSOR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "domain/measurement.h"
#include "hal_status.h"

#ifdef __cplusplus
extern "C" {
#endif

// The quantities a source can produce, a bit for each quantity_t. A source may
// set several (e.g. a BME68x reports temperature, humidity, pressure and gas
// resistance together).
typedef enum {
    SENS_CAP_TEMPERATURE = 1u << QUANTITY_TEMPERATURE,
    SENS_CAP_HUMIDITY = 1u << QUANTITY_HUMIDITY,
    SENS_CAP_PRESSURE = 1u << QUANTITY_PRESSURE,
    SENS_CAP_CO2 = 1u << QUANTITY_CO2,
    SENS_CAP_IAQ = 1u << QUANTITY_IAQ,
    SENS_CAP_VOC = 1u << QUANTITY_VOC_INDEX,
    SENS_CAP_GAS_RES = 1u << QUANTITY_GAS_RESISTANCE,
} sensor_caps_t;

// The bit of one quantity, and whether `caps` has it: for a loop over them.
static inline sensor_caps_t sensor_cap_of(quantity_t quantity)
{
    return (sensor_caps_t)(1u << (unsigned)quantity);
}

static inline bool sensor_caps_have(sensor_caps_t caps, quantity_t quantity)
{
    return ((unsigned)caps & (unsigned)sensor_cap_of(quantity)) != 0u;
}

// One sample from a source. A quantity the source does not claim in `caps`
// (sensor_source_s::caps) is left at measurement_unavailable().
typedef air_sample_t sensor_sample_t;

// Makes `s` a sample in which every quantity `caps` claims has `status` and no
// number, as of `ts_ms` from source `id`, and any other is unavailable: what a
// source that failed gives, and where one that did not starts from.
static inline void sensor_sample_set_status(sensor_sample_t *s, sensor_caps_t caps,
                                            value_status_t status, uint64_t ts_ms, uint8_t id)
{
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        s->by_quantity[q] = sensor_caps_have(caps, (quantity_t)q)
                                ? measurement_status(status, ts_ms, id)
                                : measurement_unavailable();
    }
}

// What the rest of the system measured that a source can correct its own
// readings for (docs/adr/0018-ambient-compensation-through-port-sensor.md).
// A field the caller has no trustworthy value for is anything but VAL_OK,
// and the source ignores it.
typedef struct {
    measurement_f32_t pressure_hpa;  // the SCD4x's CO2 compensation (its datasheet, 3.7.5)
} sensor_ambient_t;

typedef struct sensor_source_s sensor_source_t;

// The life cycle the sensor manager (core/sensing/sensor_manager.h) drives, and
// tests/contract/port_sensor_contract.c holds every implementation to:
//
//   init()         bring the sensor to a known state. May be called again at
//                  any time, without deinit(), to start over -- after a
//                  failure, or after the sensor was unplugged and plugged
//                  back: it forgets every measurement in progress, as a
//                  reset would.
//   start()        begin a measurement, or -- for a sensor that measures on
//                  its own schedule -- make sure it is measuring. Calling it
//                  again before read() has collected the last one is
//                  allowed: HAL_OK or HAL_ERR_BUSY, never a second
//                  measurement on top of the first. HAL_ERR_BUSY also when the bus
//                  was another caller's: not yet, and no failure of the sensor's.
//   ready_in_ms()  how long until read() is worth calling; 0 means now.
//   read()         HAL_OK with a sample, HAL_ERR_NOT_READY with `out`
//                  untouched, or a failure.
//   set_ambient()  optional (NULL when the source corrects for nothing):
//                  hand it conditions measured elsewhere. HAL_OK when taken
//                  or when nothing in `ambient` concerns it,
//                  HAL_ERR_INVALID_ARG for a VAL_OK value outside what it
//                  accepts, HAL_ERR_BUSY when it cannot take one now,
//                  HAL_ERR_NOT_READY before init(). Lost by init(), which
//                  restores the sensor's own defaults.
//   set_interval() optional (NULL when the source measures the same way at any
//                  pace): how far apart the start()s will be from now on, for a
//                  sensor that has a mode for each (the SCD4x's periodic one and
//                  its single shots). Also before init(), and init() keeps it.
//                  HAL_ERR_BUSY while a measurement is to be collected first or the
//                  bus is another caller's: the source has its old interval still,
//                  and is to be told again. HAL_ERR_UNSUPPORTED when this sensor cannot
//                  do otherwise than it does. After a failure of the sensor's the
//                  source has it all the same, and init() brings the sensor to it.
//   look()         optional (NULL when the sensor has nothing quicker than a
//                  measurement): some of what it measures, at once and for little
//                  energy, the rest of the sample VAL_UNAVAILABLE. Waits for the
//                  sensor, some tens of milliseconds. HAL_ERR_BUSY while a
//                  measurement start() began is under way, HAL_ERR_NOT_READY before
//                  init(), HAL_ERR_UNSUPPORTED while the sensor measures by itself.
//                  No measurement: start() and read() go on as if it had not been.
//
// Through a deep sleep the sensor keeps its supply and goes on, while the source
// comes back as from its setup, with nothing in memory
// (docs/adr/0051-what-survives-a-deep-sleep.md):
//
//   suspend()      before it: leaves the sensor idle, and writes into `state` what
//                  the source needs to go on. `size` comes in as the room there
//                  and goes out as the bytes written: 0 if there is nothing to go
//                  on with, and init() is what follows the sleep. HAL_ERR_BUSY
//                  while a measurement that start() began is running or not
//                  collected, HAL_ERR_NO_MEM with too little room, both with
//                  nothing written; or what the sensor's failure was. A source
//                  that is not put to sleep after all goes on with the next
//                  start().
//   resume()       after it, instead of init(): the source as it was at
//                  suspend(), from the bytes that wrote, with nothing said to the
//                  sensor. HAL_ERR_INVALID_ARG for bytes that are not such;
//                  init() then does as after a reset.
//   power_down()   optional (NULL when the sensor draws no less than it does idle):
//                  before a sleep that no measurement is to end, once suspend() has
//                  left it idle. The least it can draw. What suspend() wrote is worth
//                  nothing after it: only init() brings the sensor back, also after a
//                  reset, and until then every other call is refused.
//                  HAL_ERR_BUSY while it measures, HAL_ERR_NOT_READY before init(),
//                  HAL_ERR_UNSUPPORTED when this sensor cannot, or what its failure was:
//                  after these it is as suspend() left it.
struct sensor_source_s {
    const char *name;
    uint8_t id;          // becomes measurement_f32_t::source_id on every reading
    sensor_caps_t caps;  // OR of the SENS_CAP_* bits this source can produce

    hal_status_t (*init)(sensor_source_t *self);
    hal_status_t (*start)(sensor_source_t *self);          // begin a measurement
    uint32_t (*ready_in_ms)(const sensor_source_t *self);  // when to call read()
    hal_status_t (*read)(sensor_source_t *self, sensor_sample_t *out);
    hal_status_t (*suspend)(sensor_source_t *self, void *state, size_t *size);
    hal_status_t (*resume)(sensor_source_t *self, const void *state, size_t size);
    void (*deinit)(sensor_source_t *self);
    hal_status_t (*set_ambient)(sensor_source_t *self, const sensor_ambient_t *ambient);
    hal_status_t (*set_interval)(sensor_source_t *self, uint32_t interval_ms);
    hal_status_t (*look)(sensor_source_t *self, sensor_sample_t *out);
    hal_status_t (*power_down)(sensor_source_t *self);

    void *impl;
};

// The two halves of suspend() and resume() in a source that has all it goes on
// with in one struct without pointers, `kept`.
static inline hal_status_t sensor_state_write(void *state, size_t *size, const void *kept,
                                              size_t kept_bytes)
{
    if (*size < kept_bytes) {
        return HAL_ERR_NO_MEM;
    }
    memcpy(state, kept, kept_bytes);
    *size = kept_bytes;
    return HAL_OK;
}

static inline hal_status_t sensor_state_read(const void *state, size_t size, void *kept,
                                             size_t kept_bytes)
{
    if (size != kept_bytes) {
        return HAL_ERR_INVALID_ARG;
    }
    memcpy(kept, state, kept_bytes);
    return HAL_OK;
}

#ifdef __cplusplus
}
#endif

#endif  // HAC_PORTS_PORT_SENSOR_H
