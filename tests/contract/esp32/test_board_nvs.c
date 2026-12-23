// SPDX-License-Identifier: Apache-2.0
//
// platform/esp32_t5s3/board_nvs.c against the board's own NVS partition: a blob
// written is read back, replaced whole, and is none at another size. The key is
// this test's own, and its blob is left behind: some hundred bytes, overwritten by
// the next run. Beside the ports' contracts because it is built as they are, though
// NVS is behind no port.

#include <string.h>

#include "nvs.h"
#include "nvs_flash.h"
#include "unity.h"

#include "board_nvs.h"
#include "hal_status.h"

// As long as what is kept of BSEC (bme68x_bsec_record_t): NVS stores a blob in
// entries of 32 bytes, and one that takes several is what is to be seen here.
#define BLOB_BYTES 232u

static void fill(uint8_t *data, uint8_t seed)
{
    for (size_t i = 0u; i < BLOB_BYTES; ++i) {
        data[i] = (uint8_t)(seed + i);
    }
}

TEST_CASE("board_nvs keeps a blob", "[board_nvs]")
{
    static board_nvs_blob_t blob = {.key = "test_blob"};
    static board_nvs_blob_t never = {.key = "never_saved"};
    uint8_t in[BLOB_BYTES];
    uint8_t out[BLOB_BYTES + 1u];

    TEST_ASSERT_EQUAL(HAL_ERR_NOT_FOUND, board_nvs_load(&never, out, BLOB_BYTES));
    for (uint8_t seed = 1u; seed <= 3u; ++seed) {
        fill(in, seed);
        TEST_ASSERT_EQUAL(HAL_OK, board_nvs_save(&blob, in, BLOB_BYTES));
        memset(out, 0, sizeof out);
        TEST_ASSERT_EQUAL(HAL_OK, board_nvs_load(&blob, out, BLOB_BYTES));
        TEST_ASSERT_EQUAL_MEMORY(in, out, BLOB_BYTES);
    }
    TEST_ASSERT_EQUAL(HAL_ERR_NOT_FOUND, board_nvs_load(&blob, out, BLOB_BYTES + 1u));
    TEST_ASSERT_EQUAL(HAL_ERR_NOT_FOUND, board_nvs_load(&blob, out, BLOB_BYTES - 1u));
}
