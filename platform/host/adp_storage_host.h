// SPDX-License-Identifier: Apache-2.0
//
// port_storage on a PC, for the simulator and the tests. Both kinds of value are
// in this struct, which stands for the board's flash and its RTC memory: a cold
// boot of the simulated device leaves it alone. With a file, the values by key
// are written to it at every kv_set() and read back by the next run; the retained
// block never is, since the end of a process is a loss of power.

#ifndef HAC_PLATFORM_HOST_ADP_STORAGE_HOST_H
#define HAC_PLATFORM_HOST_ADP_STORAGE_HOST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hal_status.h"
#include "port_storage.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ADP_STORAGE_HOST_MAX_VALUES 8u
#define ADP_STORAGE_HOST_PATH_MAX 512u

typedef struct {
    char key[PORT_STORAGE_KEY_MAX + 1u];  // "" for a free one
    uint32_t size;
    uint8_t data[PORT_STORAGE_VALUE_MAX_BYTES];
} adp_storage_host_value_t;

typedef struct {
    port_storage_t port;
    char path[ADP_STORAGE_HOST_PATH_MAX];  // "": nothing outlives the process
    adp_storage_host_value_t values[ADP_STORAGE_HOST_MAX_VALUES];
    uint8_t retained[PORT_STORAGE_RETAINED_MAX_BYTES];
    size_t retained_size;  // 0: no block
} adp_storage_host_t;

// `path` is the file, or NULL for none. One that is not there yet is made by the
// first kv_set(). HAL_ERR_IO for a file that this adapter did not write, which is
// then left as it is; HAL_ERR_INVALID_ARG for a path too long.
hal_status_t adp_storage_host_init(adp_storage_host_t *s, const char *path);

port_storage_t *adp_storage_host_port(adp_storage_host_t *s);

// The retained block gone, as after any reset of the board but a wake from deep
// sleep. The values by key stay.
void adp_storage_host_lose_retained(adp_storage_host_t *s);

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_HOST_ADP_STORAGE_HOST_H
