// SPDX-License-Identifier: Apache-2.0

#include "adp_storage_host.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

// The file: this line, then values[] as it lies in memory. Read back by the build
// that wrote it or one like it; for a developer's PC, not an interchange format.
static const char MAGIC[16] = "hac-storage-v1\n";

// Room for the path of the file written before it takes the other's place.
#define TMP_SUFFIX ".tmp"
#define TMP_PATH_MAX (ADP_STORAGE_HOST_PATH_MAX + sizeof(TMP_SUFFIX))

static adp_storage_host_t *self_of(port_storage_t *port)
{
    return (adp_storage_host_t *)port->impl;
}

// --- the file ------------------------------------------------------------------

static hal_status_t read_file(adp_storage_host_t *s)
{
    FILE *f = fopen(s->path, "rb");
    if (f == NULL) {
        return (errno == ENOENT) ? HAL_OK : HAL_ERR_IO;  // nothing saved yet
    }
    char magic[sizeof(MAGIC)];
    const bool ours = fread(magic, sizeof(magic), 1u, f) == 1u &&
                      memcmp(magic, MAGIC, sizeof(MAGIC)) == 0 &&
                      fread(s->values, sizeof(s->values), 1u, f) == 1u;
    (void)fclose(f);
    if (!ours) {
        memset(s->values, 0, sizeof(s->values));
        return HAL_ERR_IO;
    }
    return HAL_OK;
}

// Whole, or the one before: a file beside it, renamed over it.
static hal_status_t write_file(const adp_storage_host_t *s)
{
    if (s->path[0] == '\0') {
        return HAL_OK;
    }
    char tmp[TMP_PATH_MAX];
    (void)snprintf(tmp, sizeof(tmp), "%s%s", s->path, TMP_SUFFIX);
    FILE *f = fopen(tmp, "wb");
    if (f == NULL) {
        return HAL_ERR_IO;
    }
    const bool written = fwrite(MAGIC, sizeof(MAGIC), 1u, f) == 1u &&
                         fwrite(s->values, sizeof(s->values), 1u, f) == 1u;
    const bool closed = fclose(f) == 0;
    if (!written || !closed || rename(tmp, s->path) != 0) {
        (void)remove(tmp);
        return HAL_ERR_IO;
    }
    return HAL_OK;
}

// --- the values by key --------------------------------------------------------------

// The value under `key`, or a free place for one if `or_free`; NULL for neither.
static adp_storage_host_value_t *find(adp_storage_host_t *s, const char *key, bool or_free)
{
    adp_storage_host_value_t *free_one = NULL;
    for (size_t i = 0u; i < ADP_STORAGE_HOST_MAX_VALUES; ++i) {
        adp_storage_host_value_t *v = &s->values[i];
        if (strcmp(v->key, key) == 0) {
            return v;
        }
        if (free_one == NULL && v->key[0] == '\0') {
            free_one = v;
        }
    }
    return or_free ? free_one : NULL;
}

static hal_status_t kv_get(port_storage_t *port, const char *key, void *data, size_t size)
{
    if (!port_storage_key_ok(key) || data == NULL || !port_storage_value_size_ok(size)) {
        return HAL_ERR_INVALID_ARG;
    }
    const adp_storage_host_value_t *v = find(self_of(port), key, false);
    if (v == NULL || v->size != size) {
        return HAL_ERR_NOT_FOUND;
    }
    memcpy(data, v->data, size);
    return HAL_OK;
}

static hal_status_t kv_set(port_storage_t *port, const char *key, const void *data, size_t size)
{
    adp_storage_host_t *s = self_of(port);
    if (!port_storage_key_ok(key) || data == NULL || !port_storage_value_size_ok(size)) {
        return HAL_ERR_INVALID_ARG;
    }
    adp_storage_host_value_t *v = find(s, key, true);
    if (v == NULL) {
        return HAL_ERR_NO_MEM;
    }
    const adp_storage_host_value_t before = *v;
    memset(v, 0, sizeof(*v));
    strcpy(v->key, key);
    v->size = (uint32_t)size;
    memcpy(v->data, data, size);
    const hal_status_t status = write_file(s);
    if (status != HAL_OK) {
        *v = before;
    }
    return status;
}

// --- the retained block ----------------------------------------------------------------

static hal_status_t retained_get(port_storage_t *port, void *data, size_t size)
{
    const adp_storage_host_t *s = self_of(port);
    if (data == NULL || !port_storage_retained_size_ok(size)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (s->retained_size != size) {
        return HAL_ERR_NOT_FOUND;
    }
    memcpy(data, s->retained, size);
    return HAL_OK;
}

static hal_status_t retained_set(port_storage_t *port, const void *data, size_t size)
{
    adp_storage_host_t *s = self_of(port);
    if (data == NULL || !port_storage_retained_size_ok(size)) {
        return HAL_ERR_INVALID_ARG;
    }
    memcpy(s->retained, data, size);
    s->retained_size = size;
    return HAL_OK;
}

void adp_storage_host_lose_retained(adp_storage_host_t *s)
{
    s->retained_size = 0u;
}

hal_status_t adp_storage_host_init(adp_storage_host_t *s, const char *path)
{
    memset(s, 0, sizeof(*s));
    s->port.kv_get = kv_get;
    s->port.kv_set = kv_set;
    s->port.retained_get = retained_get;
    s->port.retained_set = retained_set;
    s->port.impl = s;
    if (path == NULL) {
        return HAL_OK;
    }
    if (strlen(path) >= sizeof(s->path)) {
        return HAL_ERR_INVALID_ARG;
    }
    strcpy(s->path, path);
    return read_file(s);
}

port_storage_t *adp_storage_host_port(adp_storage_host_t *s)
{
    return &s->port;
}
