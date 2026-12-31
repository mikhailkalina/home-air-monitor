// SPDX-License-Identifier: Apache-2.0
//
// core/reporting/firmware_offers.h: the line that scripts/offer_firmware.py writes is read whole or
// not at all; what of it is signed; and which offer stands after what a broker says and does not
// say.

#include "reporting/firmware_offers.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hac_test.h"

#define SHA "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff"
#define SIG SHA "f" SHA_BUT_ONE
#define SHA_BUT_ONE "0112233445566778899aabbccddeeff00112233445566778899aabbccddeeff"
#define URL "http://192.168.1.10:8070/v0.6.2.bin"
#define OFFER "v0.6.2 1748336 " SHA " " SIG " " URL

static bool parses(const char *text)
{
    firmware_offer_t offer;
    memset(&offer, 0xA5, sizeof(offer));
    const bool ok = firmware_offer_parse(&offer, text, strlen(text));
    if (!ok) {
        firmware_offer_t none;
        memset(&none, 0, sizeof(none));
        HAC_CHECK(memcmp(&offer, &none, sizeof(none)) == 0);
    }
    return ok;
}

static void an_offer_is_read_word_by_word(void)
{
    firmware_offer_t offer;
    HAC_CHECK(firmware_offer_parse(&offer, OFFER, strlen(OFFER)));
    HAC_CHECK(strcmp(offer.version, "v0.6.2") == 0);
    HAC_CHECK_EQ_U64(offer.bytes, 1748336u);
    HAC_CHECK(offer.sha256[0] == 0x00u && offer.sha256[1] == 0x11u && offer.sha256[31] == 0xFFu);
    HAC_CHECK(offer.signature[0] == 0x00u && offer.signature[32] == 0xF0u &&
              offer.signature[63] == 0xFFu);
    HAC_CHECK(strcmp(offer.url, URL) == 0);
}

static void anything_else_is_no_offer(void)
{
    static const char *const OTHERS[] = {
        "",
        " ",
        "v0.6.2",
        "v0.6.2 1748336 " SHA " " SIG,
        "v0.6.2 1748336 " SHA " " SIG " ",
        " " OFFER,
        OFFER " ",
        OFFER " v0.6.3",
        OFFER "\n",
        "v0.6.2  1748336 " SHA " " SIG " " URL,
        "v0.6.2-1-g1a2b3c4 1748336 " SHA " " SIG " " URL,
        "v0.6.2 0 " SHA " " SIG " " URL,
        "v0.6.2 01748336 " SHA " " SIG " " URL,
        "v0.6.2 -1 " SHA " " SIG " " URL,
        "v0.6.2 1e6 " SHA " " SIG " " URL,
        "v0.6.2 4294967296 " SHA " " SIG " " URL,
        "v0.6.2 17483361748336 " SHA " " SIG " " URL,
        "v0.6.2 1748336 " SHA "0 " SIG " " URL,
        "v0.6.2 1748336 " SHA_BUT_ONE " " SIG " " URL,
        "v0.6.2 1748336 g" SHA_BUT_ONE " " SIG " " URL,
        "v0.6.2 1748336 F" SHA_BUT_ONE " " SIG " " URL,
        "v0.6.2 1748336 " SHA " " SHA " " URL,
        "v0.6.2 1748336 " SHA " " SIG " https://192.168.1.10/v0.6.2.bin",
        "v0.6.2 1748336 " SHA " " SIG " 192.168.1.10/v0.6.2.bin",
        "v0.6.2 1748336 " SHA " " SIG " http://",
        "v0.6.2 1748336 " SHA " " SIG " http:///v0.6.2.bin",
        "v0.6.2 1748336 " SHA " " SIG " http://:8070/v0.6.2.bin",
        "v0.6.2 1748336 " SHA " " SIG " http://pi/\xC3\xA9.bin",
    };
    HAC_CHECK(parses(OFFER));
    for (size_t i = 0u; i < sizeof(OTHERS) / sizeof(OTHERS[0]); ++i) {
        hac_test_check(!parses(OTHERS[i]), OTHERS[i], __FILE__, (int)i);
    }
    firmware_offer_t offer;
    HAC_CHECK(!firmware_offer_parse(&offer, OFFER, strlen(OFFER) - strlen(URL)));
    // A NUL is a character like another, and no address has it.
    char with_nul[sizeof(OFFER)];
    memcpy(with_nul, OFFER, sizeof(OFFER));
    with_nul[sizeof(OFFER) - 5u] = '\0';
    HAC_CHECK(!firmware_offer_parse(&offer, with_nul, sizeof(OFFER) - 1u));
}

// Each beginning of an offer in a block that ends with it: under the address sanitizer a look
// past its end is found.
static void an_offer_cut_anywhere_is_none_and_is_not_read_past(void)
{
    const size_t up_to_the_host = strlen(OFFER) - strlen(URL) + strlen("http://");
    for (size_t len = 1u; len <= up_to_the_host; ++len) {
        char *cut = malloc(len);
        if (cut == NULL) {
            HAC_CHECK(false);
            return;
        }
        memcpy(cut, OFFER, len);
        firmware_offer_t offer;
        HAC_CHECK(!firmware_offer_parse(&offer, cut, len));
        free(cut);
    }
}

static void the_longest_offer_is_as_long_as_the_header_says(void)
{
    char url[FIRMWARE_URL_MAX + 1u];
    memset(url, 'a', sizeof(url));
    memcpy(url, "http://", 7u);
    url[FIRMWARE_URL_MAX - 1u] = '\0';
    char text[FIRMWARE_OFFER_TEXT_MAX + 8u];
    int len = snprintf(text, sizeof(text), "v65535.65535.65535 4294967295 " SHA " " SIG " %s", url);
    HAC_CHECK(len > 0 && (size_t)len <= FIRMWARE_OFFER_TEXT_MAX);
    firmware_offer_t offer;
    HAC_CHECK(firmware_offer_parse(&offer, text, (size_t)len));
    HAC_CHECK_EQ_U64(offer.bytes, UINT32_MAX);

    char signed_text[FIRMWARE_SIGNED_TEXT_MAX];
    HAC_CHECK(firmware_offer_signed_text(signed_text, sizeof(signed_text), &offer) <
              sizeof(signed_text));

    // An address one character longer.
    url[FIRMWARE_URL_MAX - 1u] = 'a';
    url[FIRMWARE_URL_MAX] = '\0';
    len = snprintf(text, sizeof(text), "v0.6.2 1748336 " SHA " " SIG " %s", url);
    HAC_CHECK(!firmware_offer_parse(&offer, text, (size_t)len));
}

// tests/cli/offer_firmware.py holds the script to the same text.
static void what_is_signed_is_the_version_the_length_and_the_hash(void)
{
    firmware_offer_t offer;
    HAC_CHECK(firmware_offer_parse(&offer, OFFER, strlen(OFFER)));
    char text[FIRMWARE_SIGNED_TEXT_MAX];
    const char *expected = "firmware v0.6.2 1748336 " SHA;
    HAC_CHECK_EQ_U64(firmware_offer_signed_text(text, sizeof(text), &offer), strlen(expected));
    HAC_CHECK(strcmp(text, expected) == 0);
}

static firmware_heard_t hear(firmware_offers_t *f, const char *text)
{
    return firmware_offers_hear(f, text, strlen(text));
}

static void what_the_broker_says_last_stands(void)
{
    firmware_offers_t f;
    firmware_offers_init(&f, "v0.6.1");
    firmware_offers_begin(&f);
    HAC_CHECK(firmware_offers_standing(&f) == NULL && !f.known);
    HAC_CHECK_EQ_INT(hear(&f, OFFER), FIRMWARE_HEARD_OFFER);
    HAC_CHECK(strcmp(firmware_offers_standing(&f)->version, "v0.6.2") == 0);
    HAC_CHECK_EQ_INT(hear(&f, OFFER), FIRMWARE_HEARD_SAME);
    // The same version from elsewhere is another offer.
    HAC_CHECK_EQ_INT(hear(&f, "v0.6.2 1748336 " SHA " " SIG " http://pi/v0.6.2.bin"),
                     FIRMWARE_HEARD_OFFER);
    HAC_CHECK(strcmp(firmware_offers_standing(&f)->url, "http://pi/v0.6.2.bin") == 0);
    HAC_CHECK_EQ_INT(hear(&f, ""), FIRMWARE_HEARD_GONE);
    HAC_CHECK(firmware_offers_standing(&f) == NULL);
    HAC_CHECK_EQ_INT(hear(&f, ""), FIRMWARE_HEARD_SAME);

    // What it cannot read takes the offer that stood with it.
    HAC_CHECK_EQ_INT(hear(&f, OFFER), FIRMWARE_HEARD_OFFER);
    HAC_CHECK_EQ_INT(hear(&f, "v0.6.3 please"), FIRMWARE_HEARD_NONSENSE);
    HAC_CHECK(firmware_offers_standing(&f) == NULL);
}

static void what_is_not_newer_is_not_offered(void)
{
    firmware_offers_t f;
    firmware_offers_init(&f, "v0.6.2");  // the offer, installed
    firmware_offers_begin(&f);
    HAC_CHECK_EQ_INT(hear(&f, OFFER), FIRMWARE_HEARD_SAME);
    HAC_CHECK(firmware_offers_standing(&f) == NULL);
    firmware_offers_init(&f, "v0.7.0");
    HAC_CHECK_EQ_INT(hear(&f, OFFER), FIRMWARE_HEARD_SAME);
    HAC_CHECK(firmware_offers_standing(&f) == NULL);
}

// An offer taken back while the device was away sends nothing: the broker has none to send.
static void what_the_broker_no_longer_keeps_is_gone(void)
{
    firmware_offers_t f;
    firmware_offers_init(&f, "v0.6.1");
    firmware_offers_begin(&f);
    HAC_CHECK(firmware_offers_heard_out(&f));  // that there is none is news, once
    HAC_CHECK(f.known);
    firmware_offers_begin(&f);
    HAC_CHECK(!firmware_offers_heard_out(&f));

    firmware_offers_begin(&f);
    HAC_CHECK_EQ_INT(hear(&f, OFFER), FIRMWARE_HEARD_OFFER);
    HAC_CHECK(!firmware_offers_heard_out(&f));
    HAC_CHECK(firmware_offers_standing(&f) != NULL);

    firmware_offers_begin(&f);
    HAC_CHECK(firmware_offers_standing(&f) != NULL);  // until it is known
    HAC_CHECK(firmware_offers_heard_out(&f));
    HAC_CHECK(firmware_offers_standing(&f) == NULL);
}

int main(void)
{
    HAC_RUN(an_offer_is_read_word_by_word);
    HAC_RUN(anything_else_is_no_offer);
    HAC_RUN(an_offer_cut_anywhere_is_none_and_is_not_read_past);
    HAC_RUN(the_longest_offer_is_as_long_as_the_header_says);
    HAC_RUN(what_is_signed_is_the_version_the_length_and_the_hash);
    HAC_RUN(what_the_broker_says_last_stands);
    HAC_RUN(what_is_not_newer_is_not_offered);
    HAC_RUN(what_the_broker_no_longer_keeps_is_gone);
    return hac_test_summary();
}
