// SPDX-License-Identifier: Apache-2.0
//
// platform/esp32_t5s3/adp_storage.c over a fake of ESP-IDF's NVS that holds one
// blob: what each of NVS's answers becomes, and that no handle is left open. What
// NVS and the RTC memory themselves do is tested on the board, by the port's
// contract (tests/contract/esp32/test_port_storage_contract.c).

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "adp_storage.h"
#include "hac_test.h"
#include "nvs.h"
#include "nvs_flash.h"

// --- the fake ------------------------------------------------------------------

typedef struct {
    esp_err_t init_result;
    esp_err_t get_result;  // instead of the blob, if not ESP_OK
    esp_err_t set_result;
    esp_err_t commit_result;
    char namespace_name[16];  // "" until one is opened for writing
    char key[16];
    uint8_t pending[64];  // set, not yet committed
    uint8_t kept[64];
    size_t len;  // 0: no blob
    int open_handles;
} fake_nvs_t;

static fake_nvs_t s_nvs;

esp_err_t nvs_flash_init(void)
{
    return s_nvs.init_result;
}

esp_err_t nvs_open(const char *namespace_name, nvs_open_mode_t open_mode, nvs_handle_t *out_handle)
{
    if (open_mode == NVS_READWRITE) {
        strncpy(s_nvs.namespace_name, namespace_name, sizeof s_nvs.namespace_name - 1u);
    } else if (strcmp(s_nvs.namespace_name, namespace_name) != 0) {
        return ESP_ERR_NVS_NOT_FOUND;  // as NVS says of a namespace nothing was written to
    }
    *out_handle = 1u;
    s_nvs.open_handles++;
    return ESP_OK;
}

void nvs_close(nvs_handle_t handle)
{
    HAC_CHECK_EQ_INT((int)handle, 1);
    s_nvs.open_handles--;
}

esp_err_t nvs_get_blob(nvs_handle_t handle, const char *key, void *out_value, size_t *length)
{
    (void)handle;
    if (s_nvs.get_result != ESP_OK) {
        return s_nvs.get_result;
    }
    if (s_nvs.len == 0u || strcmp(s_nvs.key, key) != 0) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    if (s_nvs.len > *length) {
        return ESP_ERR_NVS_INVALID_LENGTH;
    }
    memcpy(out_value, s_nvs.kept, s_nvs.len);
    *length = s_nvs.len;
    return ESP_OK;
}

esp_err_t nvs_set_blob(nvs_handle_t handle, const char *key, const void *value, size_t length)
{
    (void)handle;
    if (s_nvs.set_result != ESP_OK) {
        return s_nvs.set_result;
    }
    strncpy(s_nvs.key, key, sizeof s_nvs.key - 1u);
    memcpy(s_nvs.pending, value, length);
    s_nvs.len = length;
    return ESP_OK;
}

esp_err_t nvs_commit(nvs_handle_t handle)
{
    (void)handle;
    if (s_nvs.commit_result == ESP_OK) {
        memcpy(s_nvs.kept, s_nvs.pending, sizeof s_nvs.kept);
    }
    return s_nvs.commit_result;
}

// --- the tests -------------------------------------------------------------------

static adp_storage_t s_storage;
static const uint8_t DATA[8] = {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u};

static hal_status_t get(const char *key, void *data, size_t size)
{
    port_storage_t *s = adp_storage_port(&s_storage);
    return s->kv_get(s, key, data, size);
}

static hal_status_t set(const char *key, const void *data, size_t size)
{
    port_storage_t *s = adp_storage_port(&s_storage);
    return s->kv_set(s, key, data, size);
}

static void what_is_saved_is_loaded(void)
{
    memset(&s_nvs, 0, sizeof s_nvs);
    uint8_t out[sizeof DATA] = {0u};
    HAC_CHECK_EQ_INT(get("test", out, sizeof out), HAL_ERR_NOT_FOUND);  // no namespace
    HAC_CHECK_EQ_INT(set("test", DATA, sizeof DATA), HAL_OK);
    HAC_CHECK_EQ_INT(get("test", out, sizeof out), HAL_OK);
    HAC_CHECK(memcmp(out, DATA, sizeof DATA) == 0);
    HAC_CHECK_EQ_INT(get("other", out, sizeof out), HAL_ERR_NOT_FOUND);  // no such key
    HAC_CHECK_EQ_INT(s_nvs.open_handles, 0);
}

static void a_blob_of_another_size_is_none(void)
{
    memset(&s_nvs, 0, sizeof s_nvs);
    HAC_CHECK_EQ_INT(set("test", DATA, sizeof DATA), HAL_OK);
    uint8_t out[sizeof DATA + 1u];
    HAC_CHECK_EQ_INT(get("test", out, sizeof DATA + 1u), HAL_ERR_NOT_FOUND);
    HAC_CHECK_EQ_INT(get("test", out, sizeof DATA - 1u), HAL_ERR_NOT_FOUND);
    HAC_CHECK_EQ_INT(s_nvs.open_handles, 0);
}

static void nvs_s_failures_are_told_apart(void)
{
    uint8_t out[sizeof DATA];
    memset(&s_nvs, 0, sizeof s_nvs);
    s_nvs.init_result = ESP_FAIL;
    HAC_CHECK_EQ_INT(get("test", out, sizeof out), HAL_ERR_IO);
    HAC_CHECK_EQ_INT(set("test", DATA, sizeof DATA), HAL_ERR_IO);

    memset(&s_nvs, 0, sizeof s_nvs);
    s_nvs.set_result = ESP_ERR_NVS_NOT_ENOUGH_SPACE;
    HAC_CHECK_EQ_INT(set("test", DATA, sizeof DATA), HAL_ERR_NO_MEM);
    s_nvs.set_result = ESP_OK;
    s_nvs.commit_result = ESP_FAIL;
    HAC_CHECK_EQ_INT(set("test", DATA, sizeof DATA), HAL_ERR_IO);
    s_nvs.get_result = ESP_FAIL;
    HAC_CHECK_EQ_INT(get("test", out, sizeof out), HAL_ERR_IO);
    HAC_CHECK_EQ_INT(s_nvs.open_handles, 0);
}

// Nothing the port refuses gets as far as NVS, which has limits of its own.
static void what_cannot_be_is_refused_before_nvs(void)
{
    memset(&s_nvs, 0, sizeof s_nvs);
    s_nvs.init_result = ESP_FAIL;  // would be HAL_ERR_IO
    uint8_t out[sizeof DATA];
    HAC_CHECK_EQ_INT(get("sixteen_letters_", out, sizeof out), HAL_ERR_INVALID_ARG);
    HAC_CHECK_EQ_INT(set("Capital", DATA, sizeof DATA), HAL_ERR_INVALID_ARG);
    HAC_CHECK_EQ_INT(set("test", DATA, 0u), HAL_ERR_INVALID_ARG);
}

int main(void)
{
    adp_storage_init(&s_storage);
    HAC_RUN(what_is_saved_is_loaded);
    HAC_RUN(a_blob_of_another_size_is_none);
    HAC_RUN(nvs_s_failures_are_told_apart);
    HAC_RUN(what_cannot_be_is_refused_before_nvs);
    return hac_test_summary();
}
