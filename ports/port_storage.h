// SPDX-License-Identifier: Apache-2.0
//
// Small values that outlive the RAM (docs/adr/0051-what-survives-a-deep-sleep.md),
// of two kinds:
//
//   * kv_*: values by key, in flash. Through every restart, a loss of power and
//     an update of the firmware: NVS on the board, a file on a PC. What a person
//     has set, and what a sensor has learnt.
//   * retained_*: one block, in memory that stays powered while the chip is in
//     deep sleep, and is lost with everything else: RTC slow memory on the board.
//     A wake from deep sleep finds the block as it was left; a power-on, a crash,
//     the RST button and an update find none. It costs no flash to write, and so
//     may be written at every sleep.
//
// Streams of rows on a card that can be pulled out are port_files.
//
// A call takes as long as its medium: nothing for the retained block, some tens
// of milliseconds for kv_set() when the flash has a sector to erase -- and on the
// board everything that runs from the flash stands still meanwhile, a panel being
// driven too. Whoever draws the screen calls it, never a task beside it.

#ifndef HAC_PORTS_PORT_STORAGE_H
#define HAC_PORTS_PORT_STORAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hal_status.h"

#ifdef __cplusplus
extern "C" {
#endif

// A key is 1 to 15 characters, each a small letter, a digit or '_'. DATASHEET:
// ESP-IDF's NVS_KEY_NAME_MAX_SIZE is 16 with the terminator.
#define PORT_STORAGE_KEY_MAX 15u

// CHOICE: the longest value. Four times the longest there is, a sensor's learnt
// state, and far from what a partition of 24 KB gives a blob.
#define PORT_STORAGE_VALUE_MAX_BYTES 1024u

// CHOICE: room for the retained block, of the ESP32-S3's 8 KB of RTC slow memory,
// of which ESP-IDF takes some dozens of bytes for itself.
#define PORT_STORAGE_RETAINED_MAX_BYTES 6144u

typedef struct port_storage_s port_storage_t;

struct port_storage_s {
    // The value last set under `key`. HAL_ERR_NOT_FOUND if there is none of
    // exactly `size` bytes: a value of another size is another firmware's.
    // HAL_ERR_INVALID_ARG for a key or a size that cannot be; HAL_ERR_IO if the
    // medium cannot be read. `data` holds nothing of use unless HAL_OK.
    hal_status_t (*kv_get)(port_storage_t *self, const char *key, void *data, size_t size);

    // Once HAL_OK, kv_get() gives this value, a loss of power later too; until
    // then, and after any other answer, the one before. HAL_ERR_NO_MEM when the
    // medium is full, HAL_ERR_INVALID_ARG and HAL_ERR_IO as above.
    hal_status_t (*kv_set)(port_storage_t *self, const char *key, const void *data, size_t size);

    // The retained block. HAL_ERR_NOT_FOUND if none of exactly `size` bytes was
    // set since the memory last lost its power. Whether it is whole is for the
    // caller to check: the memory is only as sound as its supply.
    hal_status_t (*retained_get)(port_storage_t *self, void *data, size_t size);

    // Replaces the block. HAL_ERR_INVALID_ARG, and the one before stays, for no
    // bytes or more than PORT_STORAGE_RETAINED_MAX_BYTES.
    hal_status_t (*retained_set)(port_storage_t *self, const void *data, size_t size);

    void *impl;
};

// Whether `key` may be one, for an implementation to refuse the rest: the same
// keys everywhere, or what works on a PC fails on the board.
static inline bool port_storage_key_ok(const char *key)
{
    if (key == NULL || key[0] == '\0') {
        return false;
    }
    for (size_t i = 0u; key[i] != '\0'; ++i) {
        const char c = key[i];
        const bool allowed = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
        if (!allowed || i >= PORT_STORAGE_KEY_MAX) {
            return false;
        }
    }
    return true;
}

static inline bool port_storage_value_size_ok(size_t size)
{
    return size > 0u && size <= PORT_STORAGE_VALUE_MAX_BYTES;
}

static inline bool port_storage_retained_size_ok(size_t size)
{
    return size > 0u && size <= PORT_STORAGE_RETAINED_MAX_BYTES;
}

#ifdef __cplusplus
}
#endif

#endif  // HAC_PORTS_PORT_STORAGE_H
