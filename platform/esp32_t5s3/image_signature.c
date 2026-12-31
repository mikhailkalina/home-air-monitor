// SPDX-License-Identifier: Apache-2.0

#include "image_signature.h"

#include <string.h>

#include "mbedtls/bignum.h"
#include "mbedtls/ecdsa.h"
#include "mbedtls/ecp.h"
#include "mbedtls/sha256.h"

#define NUMBER_BYTES (FIRMWARE_SIGNATURE_BYTES / 2u)
#define UNCOMPRESSED 0x04u  // what a point begins with that has both its numbers (SEC 1, 2.3.3)

typedef struct {
    mbedtls_ecp_group curve;
    mbedtls_ecp_point key;
    mbedtls_mpi r;
    mbedtls_mpi s;
} numbers_t;

static bool read_numbers(numbers_t *n, const uint8_t *key, const uint8_t *signature)
{
    uint8_t point[1u + IMAGE_SIGNATURE_KEY_BYTES] = {UNCOMPRESSED};
    memcpy(&point[1], key, IMAGE_SIGNATURE_KEY_BYTES);
    return mbedtls_ecp_group_load(&n->curve, MBEDTLS_ECP_DP_SECP256R1) == 0 &&
           mbedtls_ecp_point_read_binary(&n->curve, &n->key, point, sizeof(point)) == 0 &&
           mbedtls_ecp_check_pubkey(&n->curve, &n->key) == 0 &&
           mbedtls_mpi_read_binary(&n->r, signature, NUMBER_BYTES) == 0 &&
           mbedtls_mpi_read_binary(&n->s, signature + NUMBER_BYTES, NUMBER_BYTES) == 0;
}

bool image_signature_ok(const uint8_t key[IMAGE_SIGNATURE_KEY_BYTES], const char *text, size_t len,
                        const uint8_t signature[FIRMWARE_SIGNATURE_BYTES])
{
    uint8_t hash[FIRMWARE_SHA256_BYTES];
    if (mbedtls_sha256((const unsigned char *)text, len, hash, 0) != 0) {
        return false;
    }
    numbers_t n;
    mbedtls_ecp_group_init(&n.curve);
    mbedtls_ecp_point_init(&n.key);
    mbedtls_mpi_init(&n.r);
    mbedtls_mpi_init(&n.s);
    const bool ok = read_numbers(&n, key, signature) &&
                    mbedtls_ecdsa_verify(&n.curve, hash, sizeof(hash), &n.key, &n.r, &n.s) == 0;
    mbedtls_mpi_free(&n.s);
    mbedtls_mpi_free(&n.r);
    mbedtls_ecp_point_free(&n.key);
    mbedtls_ecp_group_free(&n.curve);
    return ok;
}
