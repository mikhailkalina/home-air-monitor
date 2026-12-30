// SPDX-License-Identifier: Apache-2.0

#include "ui/qr_code.h"

#include <stddef.h>
#include <string.h>

#define N QR_CODE_MODULES

// Version 3-M: one block (ISO/IEC 18004, tables 7 and 9).
#define DATA_BYTES 44u
#define CHECK_BYTES 26u
#define ALL_BYTES (DATA_BYTES + CHECK_BYTES)

#define MODE_BYTES 0x4u  // four bits, and then the length in eight
#define PAD_FIRST 0xECu
#define PAD_SECOND 0x11u

#define FINDER_SIDE 7
#define ALIGNMENT_MIDDLE 22  // of the one that version 3 has
#define TIMING_LINE 6

#define MASKS 8u

_Static_assert(QR_CODE_TEXT_MAX + 2u == DATA_BYTES, "the mode and the length take 12 bits");

// --- the bytes -----------------------------------------------------------------------------

// In the field of 256 by x^8 + x^4 + x^3 + x^2 + 1.
static uint8_t times(uint8_t a, uint8_t b)
{
    uint32_t product = 0u;
    for (uint32_t i = 8u; i-- > 0u;) {
        product = (product << 1u) ^ (((product >> 7u) & 1u) * 0x11Du);
        product ^= (((uint32_t)b >> i) & 1u) * (uint32_t)a;
    }
    return (uint8_t)product;
}

static void fill_data(uint8_t bytes[DATA_BYTES], const char *text, size_t len)
{
    // Four bits of the mode put every byte of the text across two.
    bytes[0] = (uint8_t)((MODE_BYTES << 4u) | (len >> 4u));
    bytes[1] = (uint8_t)(len << 4u);
    for (size_t i = 0u; i < len; ++i) {
        const uint8_t c = (uint8_t)text[i];
        bytes[i + 1u] = (uint8_t)(bytes[i + 1u] | (c >> 4u));
        bytes[i + 2u] = (uint8_t)(c << 4u);
    }
    // The end's four bits of nought are there already.
    for (size_t i = len + 2u, n = 0u; i < DATA_BYTES; ++i, ++n) {
        bytes[i] = (n % 2u == 0u) ? PAD_FIRST : PAD_SECOND;
    }
}

// Reed and Solomon's, what is left of the data divided by the product of (x - 2^i).
static void fill_check(uint8_t bytes[ALL_BYTES])
{
    uint8_t divisor[CHECK_BYTES] = {0};
    divisor[CHECK_BYTES - 1u] = 1u;
    uint8_t root = 1u;
    for (size_t i = 0u; i < CHECK_BYTES; ++i) {
        for (size_t j = 0u; j < CHECK_BYTES; ++j) {
            const uint8_t next = (j + 1u < CHECK_BYTES) ? divisor[j + 1u] : 0u;
            divisor[j] = times(divisor[j], root) ^ next;
        }
        root = times(root, 2u);
    }
    uint8_t *left = &bytes[DATA_BYTES];
    memset(left, 0, CHECK_BYTES);
    for (size_t i = 0u; i < DATA_BYTES; ++i) {
        const uint8_t factor = bytes[i] ^ left[0];
        memmove(left, left + 1u, CHECK_BYTES - 1u);
        left[CHECK_BYTES - 1u] = 0u;
        for (size_t j = 0u; j < CHECK_BYTES; ++j) {
            left[j] ^= times(divisor[j], factor);
        }
    }
}

// --- the modules ---------------------------------------------------------------------------

static void set(qr_code_t *qr, int32_t x, int32_t y, bool dark)
{
    const uint32_t bit = 1u << (uint32_t)x;
    qr->rows[y] = dark ? (qr->rows[y] | bit) : (qr->rows[y] & ~bit);
}

static int32_t apart(int32_t a, int32_t b)
{
    return (a > b) ? a - b : b - a;
}

// Rings about (cx, cy), the eye in the middle of them `eye` wide on each side.
static bool in_rings(int32_t cx, int32_t cy, int32_t eye, int32_t x, int32_t y)
{
    const int32_t dx = apart(cx, x);
    const int32_t dy = apart(cy, y);
    const int32_t ring = (dx > dy) ? dx : dy;
    return ring != eye + 1;
}

// What a reader finds the code by, and the place of the format, are not the text's.
static bool is_a_pattern(int32_t x, int32_t y)
{
    const bool finder = (x <= FINDER_SIDE + 1 && y <= FINDER_SIDE + 1) ||
                        (x >= N - FINDER_SIDE - 1 && y <= FINDER_SIDE + 1) ||
                        (x <= FINDER_SIDE + 1 && y >= N - FINDER_SIDE - 1);
    const bool alignment = apart(x, ALIGNMENT_MIDDLE) <= 2 && apart(y, ALIGNMENT_MIDDLE) <= 2;
    return finder || alignment || x == TIMING_LINE || y == TIMING_LINE;
}

static void draw_finder(qr_code_t *qr, int32_t left, int32_t top)
{
    const int32_t middle = FINDER_SIDE / 2;
    for (int32_t y = 0; y < FINDER_SIDE; ++y) {
        for (int32_t x = 0; x < FINDER_SIDE; ++x) {
            set(qr, left + x, top + y, in_rings(middle, middle, 1, x, y));
        }
    }
}

static void draw_patterns(qr_code_t *qr)
{
    for (int32_t i = FINDER_SIDE + 1; i < N - FINDER_SIDE - 1; ++i) {
        set(qr, i, TIMING_LINE, i % 2 == 0);
        set(qr, TIMING_LINE, i, i % 2 == 0);
    }
    draw_finder(qr, 0, 0);
    draw_finder(qr, N - FINDER_SIDE, 0);
    draw_finder(qr, 0, N - FINDER_SIDE);
    for (int32_t y = -2; y <= 2; ++y) {
        for (int32_t x = -2; x <= 2; ++x) {
            set(qr, ALIGNMENT_MIDDLE + x, ALIGNMENT_MIDDLE + y, in_rings(0, 0, 0, x, y));
        }
    }
    set(qr, FINDER_SIDE + 1, N - FINDER_SIDE - 1, true);  // dark in every code
}

// Level M and the mask, with the ten bits that protect the two, along two of the finders and
// split between the other two.
static void draw_format(qr_code_t *qr, uint32_t mask)
{
    uint32_t left = mask;  // M is 00
    for (uint32_t i = 0u; i < 10u; ++i) {
        left = (left << 1u) ^ ((left >> 9u) * 0x537u);
    }
    const uint32_t bits = ((mask << 10u) | left) ^ 0x5412u;
    const int32_t at = FINDER_SIDE + 1;
    for (int32_t i = 0; i < 15; ++i) {
        const bool dark = ((bits >> (uint32_t)i) & 1u) != 0u;
        // About the first finder: down beside it, past the timing line, and then under it.
        const int32_t down = (i < TIMING_LINE) ? i : i + 1;
        const int32_t across = (i < 9) ? FINDER_SIDE : 14 - i;
        if (i < 8) {
            set(qr, at, down, dark);
            set(qr, N - 1 - i, at, dark);
        } else {
            set(qr, across, at, dark);
            set(qr, at, N - 15 + i, dark);
        }
    }
}

static bool masked(uint32_t mask, int32_t x, int32_t y)
{
    switch (mask) {
        case 0u:
            return (x + y) % 2 == 0;
        case 1u:
            return y % 2 == 0;
        case 2u:
            return x % 3 == 0;
        case 3u:
            return (x + y) % 3 == 0;
        case 4u:
            return (x / 3 + y / 2) % 2 == 0;
        case 5u:
            return x * y % 2 + x * y % 3 == 0;
        case 6u:
            return (x * y % 2 + x * y % 3) % 2 == 0;
        default:
            return ((x + y) % 2 + x * y % 3) % 2 == 0;
    }
}

// In pairs of columns from the right, up the first and down the next, past the timing line.
static void draw_bytes(qr_code_t *qr, const uint8_t bytes[ALL_BYTES], uint32_t mask)
{
    size_t bit = 0u;
    bool up = true;
    for (int32_t right = N - 1; right > 0; right -= 2) {
        if (right == TIMING_LINE) {
            right--;
        }
        for (int32_t i = 0; i < N; ++i) {
            const int32_t y = up ? N - 1 - i : i;
            for (int32_t x = right; x > right - 2; --x) {
                if (is_a_pattern(x, y)) {
                    continue;
                }
                // The last seven modules are nobody's, and masked as the others.
                const bool one = bit < ALL_BYTES * 8u &&
                                 ((uint32_t)(bytes[bit / 8u] >> (7u - bit % 8u)) & 1u) != 0u;
                set(qr, x, y, one != masked(mask, x, y));
                bit++;
            }
        }
        up = !up;
    }
}

// --- the mask ------------------------------------------------------------------------------
//
// Of the eight the one with the lowest score is to be taken (ISO/IEC 18004, 7.8.3): the one with
// the least of what a reader mistakes for something else.

#define RUN_LEAST 5u  // of one colour
#define SCORE_RUN 3u
#define SCORE_BOX 3u      // two by two of one colour
#define SCORE_FINDER 40u  // what looks like the middle of one, with white beside it
#define SCORE_UNEVEN 10u  // for each 5 % that the dark ones are away from half

static uint32_t turned(const qr_code_t *qr, int32_t x)
{
    uint32_t column = 0u;
    for (int32_t y = 0; y < N; ++y) {
        column |= (uint32_t)qr_code_dark(qr, x, y) << (uint32_t)y;
    }
    return column;
}

// Of one row, or one column.
static uint32_t score_of_line(uint32_t line)
{
    static const uint32_t looks_like_one[] = {0x05Du, 0x5D0u};  // 1011101 beside 0000
    uint32_t score = 0u;
    uint32_t run = 1u;
    for (uint32_t i = 1u; i <= (uint32_t)N; ++i) {
        if (i < (uint32_t)N && ((line >> i) & 1u) == ((line >> (i - 1u)) & 1u)) {
            run++;
            continue;
        }
        score += (run >= RUN_LEAST) ? SCORE_RUN + run - RUN_LEAST : 0u;
        run = 1u;
    }
    for (uint32_t i = 0u; i + 11u <= (uint32_t)N; ++i) {
        const uint32_t part = (line >> i) & 0x7FFu;
        score += (part == looks_like_one[0] || part == looks_like_one[1]) ? SCORE_FINDER : 0u;
    }
    return score;
}

static uint32_t ones(uint32_t bits)
{
    uint32_t n = 0u;
    for (; bits != 0u; bits &= bits - 1u) {
        n++;
    }
    return n;
}

static uint32_t score_of(const qr_code_t *qr)
{
    const uint32_t beside = (1u << (uint32_t)(N - 1)) - 1u;
    uint32_t score = 0u;
    uint32_t dark = 0u;
    for (int32_t i = 0; i < N; ++i) {
        const uint32_t row = qr->rows[i];
        score += score_of_line(row) + score_of_line(turned(qr, i));
        dark += ones(row);
        if (i + 1 < N) {
            const uint32_t below = qr->rows[i + 1];
            const uint32_t all = row & below;
            const uint32_t none = ~(row | below);
            const uint32_t boxes = ((all & (all >> 1u)) | (none & (none >> 1u))) & beside;
            score += SCORE_BOX * ones(boxes);
        }
    }
    const uint32_t modules = (uint32_t)(N * N);
    const uint32_t away = (2u * dark > modules) ? 2u * dark - modules : modules - 2u * dark;
    return score + SCORE_UNEVEN * (away * 10u / modules);
}

// --- the code ------------------------------------------------------------------------------

bool qr_code_make(qr_code_t *qr, const char *text)
{
    memset(qr, 0, sizeof(*qr));
    const size_t len = strlen(text);
    if (len > QR_CODE_TEXT_MAX) {
        return false;
    }
    uint8_t bytes[ALL_BYTES] = {0};
    fill_data(bytes, text, len);
    fill_check(bytes);

    uint32_t best = UINT32_MAX;
    for (uint32_t mask = 0u; mask < MASKS; ++mask) {
        qr_code_t tried = {{0}};
        draw_patterns(&tried);
        draw_bytes(&tried, bytes, mask);
        draw_format(&tried, mask);
        const uint32_t score = score_of(&tried);
        if (score < best) {
            best = score;
            *qr = tried;
        }
    }
    return true;
}
