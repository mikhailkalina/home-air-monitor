// SPDX-License-Identifier: Apache-2.0
//
// A QR code of one size, as ISO/IEC 18004 has it: version 3, 29 modules a side, with error
// correction M, which reads it with up to 15 % of it spoilt; the text in bytes. That is the size
// which joins a phone to the device's own network (ui/network_view.h), and no other is needed
// (docs/adr/0066-the-network-set-up-from-a-phone.md).
//
// tests/unit/test_qr_code.c holds it to another encoder's codes.

#ifndef HAC_CORE_UI_QR_CODE_H
#define HAC_CORE_UI_QR_CODE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define QR_CODE_MODULES 29
// The white that a reader needs on every side of it.
#define QR_CODE_QUIET_MODULES 4
#define QR_CODE_TEXT_MAX 42u  // bytes

typedef struct {
    uint32_t rows[QR_CODE_MODULES];  // from the top; bit x is the module x from the left
} qr_code_t;

// False, and nothing dark, for a text that is too long.
bool qr_code_make(qr_code_t *qr, const char *text);

static inline bool qr_code_dark(const qr_code_t *qr, int32_t x, int32_t y)
{
    return ((qr->rows[y] >> (uint32_t)x) & 1u) != 0u;
}

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_UI_QR_CODE_H
