// SPDX-License-Identifier: Apache-2.0

#include "adp_flash_host.h"

#include <stdbool.h>
#include <string.h>

static hal_status_t read_bytes(port_flash_t *self, uint32_t offset, void *data, size_t size)
{
    const adp_flash_host_t *f = self->impl;
    const hal_status_t st = port_flash_check(self, offset, data, size);
    if (st == HAL_OK) {
        memcpy(data, &f->bytes[offset], size);
    }
    return st;
}

static hal_status_t write_bytes(port_flash_t *self, uint32_t offset, const void *data, size_t size)
{
    adp_flash_host_t *f = self->impl;
    const hal_status_t st = port_flash_check(self, offset, data, size);
    if (st != HAL_OK) {
        return st;
    }
    const uint8_t *from = data;
    bool over = false;
    for (size_t i = 0u; i < size; ++i) {
        uint8_t *to = &f->bytes[offset + i];
        over = over || *to != PORT_FLASH_ERASED;
        *to = (uint8_t)(*to & from[i]);
    }
    f->overwrites += over ? 1u : 0u;
    return HAL_OK;
}

static hal_status_t erase_sector(port_flash_t *self, uint32_t sector)
{
    adp_flash_host_t *f = self->impl;
    if (self->sector_count == 0u) {
        return HAL_ERR_NOT_FOUND;
    }
    if (sector >= self->sector_count) {
        return HAL_ERR_INVALID_ARG;
    }
    memset(&f->bytes[sector * self->sector_bytes], PORT_FLASH_ERASED, self->sector_bytes);
    f->erasures++;
    return HAL_OK;
}

void adp_flash_host_init(adp_flash_host_t *f, uint8_t *bytes, uint32_t sectors)
{
    memset(f, 0, sizeof(*f));
    f->bytes = bytes;
    f->port.sector_bytes = ADP_FLASH_HOST_SECTOR_BYTES;
    f->port.sector_count = sectors;
    f->port.read = read_bytes;
    f->port.write = write_bytes;
    f->port.erase = erase_sector;
    f->port.impl = f;
}

void adp_flash_host_erase_all(adp_flash_host_t *f)
{
    memset(f->bytes, PORT_FLASH_ERASED, (size_t)f->port.sector_bytes * f->port.sector_count);
}

port_flash_t *adp_flash_host_port(adp_flash_host_t *f)
{
    return &f->port;
}
