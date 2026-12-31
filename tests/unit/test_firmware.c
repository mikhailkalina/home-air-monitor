// SPDX-License-Identifier: Apache-2.0
//
// core/domain/firmware.h: what is a release's name, and which of two firmwares is the newer one --
// a release beside another, beside an image built after one, and beside one from nowhere.

#include "domain/firmware.h"

#include <stddef.h>

#include "hac_test.h"

static void a_release_is_v_and_three_numbers(void)
{
    static const char *const RELEASES[] = {"v0.6.1", "v0.0.0", "v10.20.30", "v65535.65535.65535"};
    for (size_t i = 0u; i < sizeof(RELEASES) / sizeof(RELEASES[0]); ++i) {
        hac_test_check(firmware_version_is_release(RELEASES[i]), RELEASES[i], __FILE__, __LINE__);
    }
    static const char *const OTHERS[] = {"",           "v",        "0.6.1",        "V0.6.1",
                                         "v0.6",       "v0.6.1.2", "v0.6.",        "v.6.1",
                                         "v0..1",      "v0.6.1 ",  " v0.6.1",      "v0.06.1",
                                         "v0.6.01",    "v0.6.1a",  "v0.6.1-dirty", "v0.6.1-2-gabcd",
                                         "v65536.0.0", "v-1.0.0",  "v0.6.1\n",     "v1000000.0.0"};
    for (size_t i = 0u; i < sizeof(OTHERS) / sizeof(OTHERS[0]); ++i) {
        hac_test_check(!firmware_version_is_release(OTHERS[i]), OTHERS[i], __FILE__, __LINE__);
    }
    HAC_CHECK(!firmware_version_is_release(NULL));
}

static void newer_is_by_number_not_by_letter(void)
{
    static const struct {
        const char *offered;
        const char *running;
        bool newer;
    } PAIRS[] = {
        {"v0.6.2", "v0.6.1", true},
        {"v0.6.10", "v0.6.9", true},
        {"v0.7.0", "v0.6.99", true},
        {"v1.0.0", "v0.99.99", true},
        {"v0.6.1", "v0.6.1", false},
        {"v0.6.1", "v0.6.2", false},
        {"v0.6.9", "v0.6.10", false},
        {"v0.9.9", "v1.0.0", false},
        // Built after a release, or with changes: that release, and what comes next is newer.
        {"v0.6.2", "v0.6.1-2-g1a2b3c4", true},
        {"v0.6.1", "v0.6.1-2-g1a2b3c4-dirty", false},
        {"v0.6.1", "v0.6.1-dirty", false},
        {"v0.6.1", "v0.6.2-1-g1a2b3c4", false},
        // From no release: whatever is one is newer.
        {"v0.6.1", "1a2b3c4", true},
        {"v0.6.1", "", true},
        {"v0.6.1", NULL, true},
        {"v0.6.1", "v0.7.0beta", true},
        // Nothing but a release is offered.
        {"v0.6.2-1-g1a2b3c4", "v0.6.1", false},
        {"", "v0.6.1", false},
        {NULL, "v0.6.1", false},
    };
    for (size_t i = 0u; i < sizeof(PAIRS) / sizeof(PAIRS[0]); ++i) {
        hac_test_check(firmware_version_is_newer(PAIRS[i].offered, PAIRS[i].running) ==
                           PAIRS[i].newer,
                       (PAIRS[i].offered != NULL) ? PAIRS[i].offered : "NULL", __FILE__, (int)i);
    }
}

int main(void)
{
    HAC_RUN(a_release_is_v_and_three_numbers);
    HAC_RUN(newer_is_by_number_not_by_letter);
    return hac_test_summary();
}
