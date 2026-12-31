// SPDX-License-Identifier: Apache-2.0
//
// mbed TLS's SHA-256 as far as the firmware's fw_update.c uses it, and a real one
// (fake_sha256.c, by FIPS 180-4): what an image comes to on the host is what it comes to on the
// board.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_MBEDTLS_SHA256_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_MBEDTLS_SHA256_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t state[8];
    uint64_t bytes;
    uint8_t block[64];
} mbedtls_sha256_context;

void mbedtls_sha256_init(mbedtls_sha256_context *ctx);
void mbedtls_sha256_free(mbedtls_sha256_context *ctx);
int mbedtls_sha256_starts(mbedtls_sha256_context *ctx, int is224);
int mbedtls_sha256_update(mbedtls_sha256_context *ctx, const unsigned char *input, size_t ilen);
int mbedtls_sha256_finish(mbedtls_sha256_context *ctx, unsigned char *output);

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_MBEDTLS_SHA256_H
