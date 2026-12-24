// SPDX-License-Identifier: Apache-2.0

#include "fault_inject.h"

#include <string.h>

static fault_inject_t *self_of(sensor_source_t *port)
{
    return (fault_inject_t *)port->impl;
}

static const fault_inject_t *self_of_const(const sensor_source_t *port)
{
    return (const fault_inject_t *)port->impl;
}

static void force_sample_status(sensor_sample_t *s, sensor_caps_t caps, value_status_t status)
{
    // Each field keeps the timestamp and source_id the inner read already
    // gave it: a forced fault still says *when* and *from whom* it did not
    // get a trustworthy number.
    for (unsigned q = 0u; q < (unsigned)QUANTITY_COUNT; ++q) {
        measurement_f32_t *m = &s->by_quantity[q];
        if (sensor_caps_have(caps, (quantity_t)q)) {
            *m = measurement_status(status, m->ts_ms, m->source_id);
        }
    }
}

static hal_status_t fi_init(sensor_source_t *self)
{
    fault_inject_t *fi = self_of(self);
    fi->calls.inits++;
    if (fi->kind == FAULT_ABSENT) {
        return HAL_ERR_NOT_FOUND;  // nothing answers at the address
    }
    return fi->inner->init(fi->inner);
}

static hal_status_t fi_start(sensor_source_t *self)
{
    fault_inject_t *fi = self_of(self);
    fi->calls.starts++;
    if (fi->kind == FAULT_ABSENT) {
        return HAL_ERR_NOT_FOUND;
    }
    return fi->inner->start(fi->inner);
}

static uint32_t fi_ready_in_ms(const sensor_source_t *self)
{
    const fault_inject_t *fi = self_of_const(self);
    return fi->inner->ready_in_ms(fi->inner);
}

static hal_status_t fi_read(sensor_source_t *self, sensor_sample_t *out)
{
    fault_inject_t *fi = self_of(self);
    fi->calls.reads++;

    if (fi->kind == FAULT_ABSENT) {
        return HAL_ERR_NOT_FOUND;
    }
    if (fi->kind == FAULT_SILENT) {
        return HAL_ERR_NOT_READY;  // nothing new, however long the caller waits
    }
    if (fi->kind == FAULT_BUS_NACK) {
        return HAL_ERR_IO;  // as if the device NACKed: no I/O succeeded at all
    }
    if (fi->kind == FAULT_BUS_TIMEOUT) {
        return HAL_ERR_TIMEOUT;  // as if the bus stopped answering
    }
    if (fi->kind == FAULT_STUCK && fi->have_last_good) {
        *out = fi->last_good;
        return HAL_OK;
    }

    hal_status_t status = fi->inner->read(fi->inner, out);
    if (status != HAL_OK) {
        return status;
    }

    // Cache every real reading, fault or not, so a later switch to
    // FAULT_STUCK always has something recent to freeze on.
    fi->last_good = *out;
    fi->have_last_good = true;

    if (fi->kind == FAULT_FORCE_STATUS) {
        force_sample_status(out, fi->inner->caps, fi->forced_status);
    }
    return HAL_OK;
}

static hal_status_t fi_suspend(sensor_source_t *self, void *state, size_t *size)
{
    fault_inject_t *fi = self_of(self);
    return fi->inner->suspend(fi->inner, state, size);
}

static hal_status_t fi_resume(sensor_source_t *self, const void *state, size_t size)
{
    fault_inject_t *fi = self_of(self);
    return fi->inner->resume(fi->inner, state, size);
}

static void fi_deinit(sensor_source_t *self)
{
    fault_inject_t *fi = self_of(self);
    fi->inner->deinit(fi->inner);
}

static hal_status_t fi_set_ambient(sensor_source_t *self, const sensor_ambient_t *ambient)
{
    fault_inject_t *fi = self_of(self);
    fi->calls.set_ambients++;
    if (fi->kind == FAULT_ABSENT) {
        return HAL_ERR_NOT_FOUND;
    }
    return fi->inner->set_ambient(fi->inner, ambient);
}

static hal_status_t fi_set_interval(sensor_source_t *self, uint32_t interval_ms)
{
    fault_inject_t *fi = self_of(self);
    return fi->inner->set_interval(fi->inner, interval_ms);
}

static hal_status_t fi_look(sensor_source_t *self, sensor_sample_t *out)
{
    fault_inject_t *fi = self_of(self);
    fi->calls.looks++;
    return (fi->kind == FAULT_ABSENT) ? HAL_ERR_NOT_FOUND : fi->inner->look(fi->inner, out);
}

void fault_inject_init(fault_inject_t *fi, sensor_source_t *inner)
{
    memset(fi, 0, sizeof(*fi));
    fi->inner = inner;
    fi->kind = FAULT_NONE;

    fi->port.name = inner->name;
    fi->port.id = inner->id;
    fi->port.caps = inner->caps;
    fi->port.init = fi_init;
    fi->port.start = fi_start;
    fi->port.ready_in_ms = fi_ready_in_ms;
    fi->port.read = fi_read;
    fi->port.suspend = fi_suspend;
    fi->port.resume = fi_resume;
    fi->port.deinit = fi_deinit;
    fi->port.set_ambient = (inner->set_ambient != NULL) ? fi_set_ambient : NULL;
    fi->port.set_interval = (inner->set_interval != NULL) ? fi_set_interval : NULL;
    fi->port.look = (inner->look != NULL) ? fi_look : NULL;
    fi->port.impl = fi;
}

void fault_inject_set(fault_inject_t *fi, fault_kind_t kind)
{
    fi->kind = kind;
}

void fault_inject_set_forced_status(fault_inject_t *fi, value_status_t status)
{
    fi->forced_status = status;
}

void fault_inject_clear(fault_inject_t *fi)
{
    fault_inject_set(fi, FAULT_NONE);
}
