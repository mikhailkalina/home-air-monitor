// SPDX-License-Identifier: Apache-2.0
//
// Whether a text was signed by the holder of a key: ECDSA over the curve P-256 and SHA-256, by
// ESP-IDF's mbed TLS and the chip's own arithmetic. What is signed and by whom is the caller's
// (apps/firmware_esp32/main/fw_fetch.h).
//
// Tested on the board, in the test app, against signatures that OpenSSL made.

#ifndef HAC_PLATFORM_ESP32_T5S3_IMAGE_SIGNATURE_H
#define HAC_PLATFORM_ESP32_T5S3_IMAGE_SIGNATURE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "domain/firmware.h"

#ifdef __cplusplus
extern "C" {
#endif

// A point of the curve: x and y, 32 bytes each, the highest first.
#define IMAGE_SIGNATURE_KEY_BYTES 64u

// False for anything else, for a key that is no point of the curve and without the memory for it
// too. MEASURED on the board, 2026-12-31: 306 ms, and under 3.4 KB of a task's stack.
bool image_signature_ok(const uint8_t key[IMAGE_SIGNATURE_KEY_BYTES], const char *text, size_t len,
                        const uint8_t signature[FIRMWARE_SIGNATURE_BYTES]);

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_ESP32_T5S3_IMAGE_SIGNATURE_H
