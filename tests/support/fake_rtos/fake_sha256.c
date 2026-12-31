// SPDX-License-Identifier: Apache-2.0
//
// SHA-256 by FIPS 180-4, sections 5 and 6.2.

#include <string.h>

#include "mbedtls/sha256.h"

#define BLOCK_BYTES 64u
#define LENGTH_AT 56u  // of the message, in the last block

static const uint32_t k_round[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

static uint32_t turned(uint32_t x, unsigned by)
{
    return (x >> by) | (x << (32u - by));
}

static void take_block(mbedtls_sha256_context *c)
{
    uint32_t w[64];
    for (size_t t = 0u; t < 16u; ++t) {
        const uint8_t *b = &c->block[4u * t];
        w[t] = (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
    }
    for (size_t t = 16u; t < 64u; ++t) {
        const uint32_t s0 = turned(w[t - 15u], 7u) ^ turned(w[t - 15u], 18u) ^ (w[t - 15u] >> 3);
        const uint32_t s1 = turned(w[t - 2u], 17u) ^ turned(w[t - 2u], 19u) ^ (w[t - 2u] >> 10);
        w[t] = s1 + w[t - 7u] + s0 + w[t - 16u];
    }
    uint32_t v[8];  // a to h
    memcpy(v, c->state, sizeof(v));
    for (size_t t = 0u; t < 64u; ++t) {
        const uint32_t s1 = turned(v[4], 6u) ^ turned(v[4], 11u) ^ turned(v[4], 25u);
        const uint32_t s0 = turned(v[0], 2u) ^ turned(v[0], 13u) ^ turned(v[0], 22u);
        const uint32_t chosen = (v[4] & v[5]) ^ (~v[4] & v[6]);
        const uint32_t most = (v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]);
        const uint32_t t1 = v[7] + s1 + chosen + k_round[t] + w[t];
        memmove(&v[1], &v[0], 7u * sizeof(v[0]));
        v[4] += t1;
        v[0] = t1 + s0 + most;
    }
    for (size_t i = 0u; i < 8u; ++i) {
        c->state[i] += v[i];
    }
}

void mbedtls_sha256_init(mbedtls_sha256_context *ctx)
{
    memset(ctx, 0, sizeof(*ctx));
}

void mbedtls_sha256_free(mbedtls_sha256_context *ctx)
{
    memset(ctx, 0, sizeof(*ctx));
}

int mbedtls_sha256_starts(mbedtls_sha256_context *ctx, int is224)
{
    static const uint32_t k_first[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    memcpy(ctx->state, k_first, sizeof(k_first));
    ctx->bytes = 0u;
    return is224;
}

int mbedtls_sha256_update(mbedtls_sha256_context *ctx, const unsigned char *input, size_t ilen)
{
    for (size_t i = 0u; i < ilen; ++i) {
        ctx->block[ctx->bytes++ % BLOCK_BYTES] = input[i];
        if (ctx->bytes % BLOCK_BYTES == 0u) {
            take_block(ctx);
        }
    }
    return 0;
}

int mbedtls_sha256_finish(mbedtls_sha256_context *ctx, unsigned char *output)
{
    const uint64_t bits = ctx->bytes * 8u;
    static const uint8_t k_one = 0x80u;
    static const uint8_t k_zero = 0u;
    (void)mbedtls_sha256_update(ctx, &k_one, 1u);
    while (ctx->bytes % BLOCK_BYTES != LENGTH_AT) {
        (void)mbedtls_sha256_update(ctx, &k_zero, 1u);
    }
    for (unsigned i = 0u; i < 8u; ++i) {
        const uint8_t b = (uint8_t)(bits >> (56u - 8u * i));
        (void)mbedtls_sha256_update(ctx, &b, 1u);
    }
    for (unsigned i = 0u; i < 32u; ++i) {
        output[i] = (uint8_t)(ctx->state[i / 4u] >> (24u - 8u * (i % 4u)));
    }
    return 0;
}
