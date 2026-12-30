// SPDX-License-Identifier: Apache-2.0

#include "adp_flash.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp_err.h"
#include "esp_partition.h"

static hal_status_t status_of(esp_err_t err)
{
    return (err == ESP_OK) ? HAL_OK : HAL_ERR_IO;
}

static const esp_partition_t *partition_of(const port_flash_t *self)
{
    return ((const adp_flash_t *)self->impl)->partition;
}

static hal_status_t read_bytes(port_flash_t *self, uint32_t offset, void *data, size_t size)
{
    const hal_status_t st = port_flash_check(self, offset, data, size);
    return (st == HAL_OK) ? status_of(esp_partition_read(partition_of(self), offset, data, size))
                          : st;
}

static hal_status_t write_bytes(port_flash_t *self, uint32_t offset, const void *data, size_t size)
{
    const hal_status_t st = port_flash_check(self, offset, data, size);
    return (st == HAL_OK) ? status_of(esp_partition_write(partition_of(self), offset, data, size))
                          : st;
}

static hal_status_t erase_sector(port_flash_t *self, uint32_t sector)
{
    if (self->sector_count == 0u) {
        return HAL_ERR_NOT_FOUND;
    }
    if (sector >= self->sector_count) {
        return HAL_ERR_INVALID_ARG;
    }
    return status_of(esp_partition_erase_range(partition_of(self), sector * self->sector_bytes,
                                               self->sector_bytes));
}

hal_status_t adp_flash_init(adp_flash_t *f, const char *label)
{
    memset(f, 0, sizeof(*f));
    const esp_partition_t *p =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, label);
    f->partition = p;
    f->port.read = read_bytes;
    f->port.write = write_bytes;
    f->port.erase = erase_sector;
    f->port.impl = f;
    if (p == NULL) {
        return HAL_ERR_NOT_FOUND;
    }
    f->port.sector_bytes = p->erase_size;
    f->port.sector_count = p->size / p->erase_size;
    return HAL_OK;
}

port_flash_t *adp_flash_port(adp_flash_t *f)
{
    return &f->port;
}
