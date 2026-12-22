// SPDX-License-Identifier: Apache-2.0

#include "adp_power_sim.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#define BATTERY_PREFIX "battery:"
#define MAX_PARSED_MV 9999L

static power_source_t sim_source(const port_power_t *self)
{
    const adp_power_sim_t *sim = (const adp_power_sim_t *)self->impl;
    return sim->source;
}

static hal_status_t sim_battery_mv(port_power_t *self, uint16_t *mv)
{
    adp_power_sim_t *sim = (adp_power_sim_t *)self->impl;
    if (mv == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    ++sim->reads;
    if (sim->refuse) {
        return HAL_ERR_BUSY;
    }
    *mv = sim->battery_mv;
    return HAL_OK;
}

void adp_power_sim_init(adp_power_sim_t *sim, power_source_t source, uint16_t battery_mv)
{
    memset(sim, 0, sizeof(*sim));
    sim->port.source = sim_source;
    sim->port.battery_mv = sim_battery_mv;
    sim->port.impl = sim;
    sim->source = source;
    sim->battery_mv = battery_mv;
}

port_power_t *adp_power_sim_port(adp_power_sim_t *sim)
{
    return &sim->port;
}

void adp_power_sim_set(adp_power_sim_t *sim, power_source_t source, uint16_t battery_mv)
{
    sim->source = source;
    sim->battery_mv = battery_mv;
}

void adp_power_sim_refuse(adp_power_sim_t *sim, bool refuse)
{
    sim->refuse = refuse;
}

bool adp_power_sim_parse(adp_power_sim_t *sim, const char *arg)
{
    if (arg == NULL) {
        return false;
    }
    if (strcmp(arg, "usb") == 0) {
        adp_power_sim_set(sim, POWER_SOURCE_USB, (uint16_t)ADP_POWER_SIM_USB_MV);
        return true;
    }
    const size_t prefix = strlen(BATTERY_PREFIX);
    if (strncmp(arg, BATTERY_PREFIX, prefix) != 0 || arg[prefix] == '\0') {
        return false;
    }
    char *end = NULL;
    const long mv = strtol(arg + prefix, &end, 10);
    if (end == NULL || *end != '\0' || mv < 1L || mv > MAX_PARSED_MV) {
        return false;
    }
    adp_power_sim_set(sim, POWER_SOURCE_BATTERY, (uint16_t)mv);
    return true;
}
