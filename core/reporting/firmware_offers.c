// SPDX-License-Identifier: Apache-2.0

#include "reporting/firmware_offers.h"

#include <string.h>

#include "text/text_append.h"

#define SIGNED_PURPOSE "firmware "
#define URL_SCHEME "http://"

_Static_assert(FIRMWARE_SIGNED_TEXT_MAX >= sizeof(SIGNED_PURPOSE) + (FIRMWARE_VERSION_MAX - 1u) +
                                               1u + FIRMWARE_OFFER_LENGTH_DIGITS + 1u +
                                               2u * FIRMWARE_SHA256_BYTES,
               "the longest text that is signed must fit");

// --- an offer's text -----------------------------------------------------------------

// What is left to read of it.
typedef struct {
    const char *at;
    size_t left;
} text_t;

typedef struct {
    const char *at;
    size_t len;
} word_text_t;

// The characters up to the next space or the end, and past that space.
static word_text_t take_word(text_t *t)
{
    size_t n = 0u;
    while (n < t->left && t->at[n] != ' ') {
        ++n;
    }
    const word_text_t w = {.at = t->at, .len = n};
    const size_t past = (n < t->left) ? n + 1u : n;
    t->at += past;
    t->left -= past;
    return w;
}

// Copies a word as a terminated text; false if it does not fit.
static bool copy_word(char *dst, size_t cap, word_text_t w)
{
    if (w.len >= cap) {
        return false;
    }
    memcpy(dst, w.at, w.len);
    dst[w.len] = '\0';
    return strlen(dst) == w.len;  // no NUL within it
}

static bool read_length(uint32_t *out, word_text_t w)
{
    if (w.len == 0u || w.len > FIRMWARE_OFFER_LENGTH_DIGITS || w.at[0] == '0') {
        return false;
    }
    uint64_t n = 0u;
    for (size_t i = 0u; i < w.len; ++i) {
        if (w.at[i] < '0' || w.at[i] > '9') {
            return false;
        }
        n = n * 10u + (uint64_t)(w.at[i] - '0');
    }
    *out = (uint32_t)n;
    return n <= UINT32_MAX;
}

// A hex digit's value; 16 for anything else.
static uint8_t hex_value(char c)
{
    if (c >= '0' && c <= '9') {
        return (uint8_t)(c - '0');
    }
    return (c >= 'a' && c <= 'f') ? (uint8_t)(c - 'a' + 10) : 16u;
}

static bool read_hex(uint8_t *dst, size_t bytes, word_text_t w)
{
    if (w.len != 2u * bytes) {
        return false;
    }
    for (size_t i = 0u; i < bytes; ++i) {
        const uint8_t high = hex_value(w.at[2u * i]);
        const uint8_t low = hex_value(w.at[2u * i + 1u]);
        if (high > 15u || low > 15u) {
            return false;
        }
        dst[i] = (uint8_t)((unsigned)high << 4u | low);
    }
    return true;
}

// "http://", a host, and no character that an address does not have.
static bool is_address(const char *url)
{
    const size_t scheme = sizeof(URL_SCHEME) - 1u;
    if (strncmp(url, URL_SCHEME, scheme) != 0 || url[scheme] == '\0' || url[scheme] == '/' ||
        url[scheme] == ':') {
        return false;
    }
    for (const char *p = url; *p != '\0'; ++p) {
        if (*p <= ' ' || *p > '~') {
            return false;
        }
    }
    return true;
}

bool firmware_offer_parse(firmware_offer_t *out, const char *text, size_t len)
{
    memset(out, 0, sizeof(*out));
    text_t t = {.at = text, .left = len};
    const word_text_t version = take_word(&t);
    const word_text_t bytes = take_word(&t);
    const word_text_t sha256 = take_word(&t);
    const word_text_t signature = take_word(&t);
    const word_text_t url = {.at = t.at, .len = t.left};  // a space in it is refused with it
    if (copy_word(out->version, sizeof(out->version), version) &&
        firmware_version_is_release(out->version) && read_length(&out->bytes, bytes) &&
        read_hex(out->sha256, sizeof(out->sha256), sha256) &&
        read_hex(out->signature, sizeof(out->signature), signature) &&
        copy_word(out->url, sizeof(out->url), url) && is_address(out->url)) {
        return true;
    }
    memset(out, 0, sizeof(*out));
    return false;
}

size_t firmware_offer_signed_text(char *dst, size_t cap, const firmware_offer_t *offer)
{
    static const char digits[] = "0123456789abcdef";
    size_t len = text_append_str(dst, cap, 0u, SIGNED_PURPOSE);
    len = text_append_str(dst, cap, len, offer->version);
    len = text_append_char(dst, cap, len, ' ');
    len = text_append_u64(dst, cap, len, offer->bytes, 0u);
    len = text_append_char(dst, cap, len, ' ');
    for (size_t i = 0u; i < sizeof(offer->sha256); ++i) {
        len = text_append_char(dst, cap, len, digits[offer->sha256[i] >> 4u]);
        len = text_append_char(dst, cap, len, digits[offer->sha256[i] & 0x0Fu]);
    }
    return len;
}

// --- which one stands ----------------------------------------------------------------

void firmware_offers_init(firmware_offers_t *f, const char *running)
{
    memset(f, 0, sizeof(*f));
    f->running = running;
}

void firmware_offers_begin(firmware_offers_t *f)
{
    f->heard = false;
}

const firmware_offer_t *firmware_offers_standing(const firmware_offers_t *f)
{
    return (f->offer.version[0] != '\0') ? &f->offer : NULL;
}

firmware_heard_t firmware_offers_hear(firmware_offers_t *f, const char *text, size_t len)
{
    firmware_offer_t now;
    const bool readable = firmware_offer_parse(&now, text, len);
    if (readable && !firmware_version_is_newer(now.version, f->running)) {
        memset(&now, 0, sizeof(now));
    }
    f->heard = true;
    const bool same = memcmp(&now, &f->offer, sizeof(now)) == 0;
    f->offer = now;
    if (!readable && len > 0u) {
        return FIRMWARE_HEARD_NONSENSE;
    }
    if (same) {
        return FIRMWARE_HEARD_SAME;
    }
    return (now.version[0] != '\0') ? FIRMWARE_HEARD_OFFER : FIRMWARE_HEARD_GONE;
}

bool firmware_offers_heard_out(firmware_offers_t *f)
{
    const bool gone = !f->heard && firmware_offers_standing(f) != NULL;
    if (gone) {
        memset(&f->offer, 0, sizeof(f->offer));
    }
    const bool first = !f->known;
    f->known = true;
    f->heard = true;
    return gone || first;
}
