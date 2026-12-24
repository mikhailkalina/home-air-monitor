// SPDX-License-Identifier: Apache-2.0

#include "port_storage_contract.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// The keys, and one as long as a key may be.
#define KEY_NEVER "ct_never"
#define KEY_A "ct_a"
#define KEY_B "ct_b"
#define KEY_LONGEST "ct_fifteen_char"

// As long as what is kept of BSEC: NVS stores a value in entries of 32 bytes, and
// one that takes several is what is to be seen on the board.
#define VALUE_BYTES 232u

_Static_assert(sizeof(KEY_LONGEST) == PORT_STORAGE_KEY_MAX + 1u, "the longest key there may be");

// Both halves of a comparison, and a byte past the longest for a size refused.
// Static: more than a small stack holds.
static uint8_t s_in[PORT_STORAGE_RETAINED_MAX_BYTES + 1u];
static uint8_t s_out[PORT_STORAGE_RETAINED_MAX_BYTES + 1u];

typedef struct {
    port_storage_t *s;
    contract_report_fn report;
    void *report_ctx;
    unsigned failures;
} run_t;

static void check(run_t *r, const char *name, bool ok)
{
    r->report(r->report_ctx, name, ok);
    if (!ok) {
        r->failures++;
    }
}

static void fill(uint8_t seed)
{
    for (size_t i = 0u; i < sizeof(s_in); ++i) {
        s_in[i] = (uint8_t)(seed + i * 7u);
    }
}

static hal_status_t set(run_t *r, const char *key, uint8_t seed, size_t size)
{
    fill(seed);
    return r->s->kv_set(r->s, key, s_in, size);
}

// Whether `key` holds what set() with `seed` and `size` gave it.
static bool holds(run_t *r, const char *key, uint8_t seed, size_t size)
{
    fill(seed);
    memset(s_out, 0, sizeof(s_out));
    return r->s->kv_get(r->s, key, s_out, size) == HAL_OK && memcmp(s_in, s_out, size) == 0;
}

static hal_status_t retain(run_t *r, uint8_t seed, size_t size)
{
    fill(seed);
    return r->s->retained_set(r->s, s_in, size);
}

static bool retained(run_t *r, uint8_t seed, size_t size)
{
    fill(seed);
    memset(s_out, 0, sizeof(s_out));
    return r->s->retained_get(r->s, s_out, size) == HAL_OK && memcmp(s_in, s_out, size) == 0;
}

static void values_by_key(run_t *r)
{
    check(r, "kv_get() of a key never set is HAL_ERR_NOT_FOUND",
          r->s->kv_get(r->s, KEY_NEVER, s_out, VALUE_BYTES) == HAL_ERR_NOT_FOUND);

    bool each = true;
    for (uint8_t seed = 1u; seed <= 3u; ++seed) {
        each = each && set(r, KEY_A, seed, VALUE_BYTES) == HAL_OK &&
               holds(r, KEY_A, seed, VALUE_BYTES);
    }
    check(r, "kv_get() gives what kv_set() last set", each);

    check(r, "a value of another size is none: HAL_ERR_NOT_FOUND",
          r->s->kv_get(r->s, KEY_A, s_out, VALUE_BYTES + 1u) == HAL_ERR_NOT_FOUND &&
              r->s->kv_get(r->s, KEY_A, s_out, VALUE_BYTES - 1u) == HAL_ERR_NOT_FOUND);

    check(r, "one key's value leaves another's alone",
          set(r, KEY_B, 9u, 8u) == HAL_OK && holds(r, KEY_A, 3u, VALUE_BYTES) &&
              holds(r, KEY_B, 9u, 8u));

    check(r, "a value may be from 1 byte to PORT_STORAGE_VALUE_MAX_BYTES, and is replaced whole",
          set(r, KEY_A, 4u, PORT_STORAGE_VALUE_MAX_BYTES) == HAL_OK &&
              holds(r, KEY_A, 4u, PORT_STORAGE_VALUE_MAX_BYTES) &&
              set(r, KEY_A, 5u, 1u) == HAL_OK && holds(r, KEY_A, 5u, 1u));

    check(r, "a size that cannot be is HAL_ERR_INVALID_ARG, and the value stays",
          set(r, KEY_A, 6u, 0u) == HAL_ERR_INVALID_ARG &&
              set(r, KEY_A, 6u, PORT_STORAGE_VALUE_MAX_BYTES + 1u) == HAL_ERR_INVALID_ARG &&
              holds(r, KEY_A, 5u, 1u));
}

static void keys(run_t *r)
{
    check(r, "a key may have PORT_STORAGE_KEY_MAX characters",
          set(r, KEY_LONGEST, 1u, 1u) == HAL_OK && holds(r, KEY_LONGEST, 1u, 1u));

    static const char *const refused[] = {NULL,   "",     KEY_LONGEST "s", "ct_A",
                                          "ct a", "ct/a", "ct.a"};
    bool all = true;
    for (size_t i = 0u; i < sizeof(refused) / sizeof(refused[0]); ++i) {
        all = all && set(r, refused[i], 1u, 1u) == HAL_ERR_INVALID_ARG &&
              r->s->kv_get(r->s, refused[i], s_out, 1u) == HAL_ERR_INVALID_ARG;
    }
    check(r, "a key too long, empty or of other characters is HAL_ERR_INVALID_ARG", all);
}

static void the_retained_block(run_t *r)
{
    check(r, "retained_get() gives what retained_set() last set",
          retain(r, 1u, VALUE_BYTES) == HAL_OK && retained(r, 1u, VALUE_BYTES) &&
              retain(r, 2u, VALUE_BYTES) == HAL_OK && retained(r, 2u, VALUE_BYTES));

    check(r, "a retained block of another size is none: HAL_ERR_NOT_FOUND",
          r->s->retained_get(r->s, s_out, VALUE_BYTES + 1u) == HAL_ERR_NOT_FOUND &&
              r->s->retained_get(r->s, s_out, VALUE_BYTES - 1u) == HAL_ERR_NOT_FOUND);

    check(r, "a retained block's size that cannot be is HAL_ERR_INVALID_ARG, and the block stays",
          retain(r, 3u, 0u) == HAL_ERR_INVALID_ARG &&
              retain(r, 3u, PORT_STORAGE_RETAINED_MAX_BYTES + 1u) == HAL_ERR_INVALID_ARG &&
              retained(r, 2u, VALUE_BYTES));

    check(r, "a retained block may have PORT_STORAGE_RETAINED_MAX_BYTES",
          retain(r, 4u, PORT_STORAGE_RETAINED_MAX_BYTES) == HAL_OK &&
              retained(r, 4u, PORT_STORAGE_RETAINED_MAX_BYTES));

    check(r, "the retained block and the values by key leave each other alone",
          holds(r, KEY_B, 9u, 8u) && set(r, KEY_A, 7u, 8u) == HAL_OK &&
              retained(r, 4u, PORT_STORAGE_RETAINED_MAX_BYTES));
}

static void a_power_cut(run_t *r, const port_storage_contract_env_t *env)
{
    static const char NAME[] = "a power cut leaves the values by key, and no retained block";
    if (env->power_cut == NULL) {
        r->report(r->report_ctx, "a power cut: not exercised by this runner", true);
        return;
    }
    env->power_cut(env->ctx);
    check(r, NAME,
          holds(r, KEY_A, 7u, 8u) && holds(r, KEY_B, 9u, 8u) &&
              r->s->retained_get(r->s, s_out, PORT_STORAGE_RETAINED_MAX_BYTES) ==
                  HAL_ERR_NOT_FOUND);
}

unsigned port_storage_contract_run(port_storage_t *s, const port_storage_contract_env_t *env,
                                   contract_report_fn report, void *report_ctx)
{
    run_t r = {.s = s, .report = report, .report_ctx = report_ctx, .failures = 0u};
    values_by_key(&r);
    keys(&r);
    the_retained_block(&r);
    a_power_cut(&r, env);
    (void)set(&r, KEY_A, 0u, 1u);
    (void)set(&r, KEY_B, 0u, 1u);
    return r.failures;
}
