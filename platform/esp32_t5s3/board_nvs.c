// SPDX-License-Identifier: Apache-2.0

#include "board_nvs.h"

#include "esp_err.h"
#include "nvs.h"
#include "nvs_flash.h"

#define NAMESPACE "hac"

static hal_status_t status_of(esp_err_t err)
{
    switch (err) {
        case ESP_OK:
            return HAL_OK;
        case ESP_ERR_NVS_NOT_FOUND:       // the key, or nothing ever saved under NAMESPACE
        case ESP_ERR_NVS_INVALID_LENGTH:  // a longer blob than asked for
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

hal_status_t board_nvs_load(void *ctx, void *data, size_t size)
{
    const board_nvs_blob_t *blob = (const board_nvs_blob_t *)ctx;
    nvs_handle_t handle;
    esp_err_t err = open_namespace(NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return status_of(err);
    }
    size_t len = size;
    err = nvs_get_blob(handle, blob->key, data, &len);
    nvs_close(handle);
    return (err == ESP_OK && len != size) ? HAL_ERR_NOT_FOUND : status_of(err);
}

hal_status_t board_nvs_save(void *ctx, const void *data, size_t size)
{
    const board_nvs_blob_t *blob = (const board_nvs_blob_t *)ctx;
    nvs_handle_t handle;
    esp_err_t err = open_namespace(NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return status_of(err);
    }
    err = nvs_set_blob(handle, blob->key, data, size);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return status_of(err);
}
