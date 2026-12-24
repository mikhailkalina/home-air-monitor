// SPDX-License-Identifier: Apache-2.0

#include "adp_storage.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp_attr.h"
#include "esp_err.h"
#include "nvs.h"
#include "nvs_flash.h"

#define NAMESPACE "hac"

// The retained block. RTC_DATA_ATTR and not RTC_NOINIT_ATTR: nothing but a wake
// from deep sleep may find one.
static RTC_DATA_ATTR uint8_t s_retained[PORT_STORAGE_RETAINED_MAX_BYTES];
static RTC_DATA_ATTR size_t s_retained_size;  // 0: none

static hal_status_t status_of(esp_err_t err)
{
    switch (err) {
        case ESP_OK:
            return HAL_OK;
        case ESP_ERR_NVS_NOT_FOUND:       // the key, or nothing ever saved under NAMESPACE
        case ESP_ERR_NVS_INVALID_LENGTH:  // a longer value than asked for
            return HAL_ERR_NOT_FOUND;
        case ESP_ERR_NVS_NOT_ENOUGH_SPACE:
            return HAL_ERR_NO_MEM;
        default:
            return HAL_ERR_IO;
    }
}

// The partition is opened by whoever comes first, this or the station
// (adp_net.c): a second nvs_flash_init() does nothing. Never erased.
static esp_err_t open_namespace(nvs_open_mode_t mode, nvs_handle_t *out)
{
    const esp_err_t err = nvs_flash_init();
    return (err == ESP_OK) ? nvs_open(NAMESPACE, mode, out) : err;
}

static hal_status_t kv_get(port_storage_t *self, const char *key, void *data, size_t size)
{
    (void)self;
    if (!port_storage_key_ok(key) || data == NULL || !port_storage_value_size_ok(size)) {
        return HAL_ERR_INVALID_ARG;
    }
    nvs_handle_t handle;
    esp_err_t err = open_namespace(NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return status_of(err);
    }
    size_t len = size;
    err = nvs_get_blob(handle, key, data, &len);
    nvs_close(handle);
    return (err == ESP_OK && len != size) ? HAL_ERR_NOT_FOUND : status_of(err);
}

static hal_status_t kv_set(port_storage_t *self, const char *key, const void *data, size_t size)
{
    (void)self;
    if (!port_storage_key_ok(key) || data == NULL || !port_storage_value_size_ok(size)) {
        return HAL_ERR_INVALID_ARG;
    }
    nvs_handle_t handle;
    esp_err_t err = open_namespace(NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return status_of(err);
    }
    err = nvs_set_blob(handle, key, data, size);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return status_of(err);
}

static hal_status_t retained_get(port_storage_t *self, void *data, size_t size)
{
    (void)self;
    if (data == NULL || !port_storage_retained_size_ok(size)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (s_retained_size != size) {
        return HAL_ERR_NOT_FOUND;
    }
    memcpy(data, s_retained, size);
    return HAL_OK;
}

static hal_status_t retained_set(port_storage_t *self, const void *data, size_t size)
{
    (void)self;
    if (data == NULL || !port_storage_retained_size_ok(size)) {
        return HAL_ERR_INVALID_ARG;
    }
    memcpy(s_retained, data, size);
    s_retained_size = size;
    return HAL_OK;
}

void adp_storage_init(adp_storage_t *s)
{
    s->port.kv_get = kv_get;
    s->port.kv_set = kv_set;
    s->port.retained_get = retained_get;
    s->port.retained_set = retained_set;
    s->port.impl = s;
}

port_storage_t *adp_storage_port(adp_storage_t *s)
{
    return &s->port;
}
