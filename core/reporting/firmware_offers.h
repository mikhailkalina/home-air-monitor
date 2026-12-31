// SPDX-License-Identifier: Apache-2.0
//
// The offers of a newer firmware that come over the broker
// (docs/adr/0067-firmware-over-the-network.md): what the text of one says, and which one stands.
//
// An offer is one line, which scripts/offer_firmware.py writes, five words with a space between:
//
//   v0.6.2 1748336 <SHA-256 of the image> <signature> http://192.168.1.10:8070/v0.6.2.bin
//
// the hash as 64 hex digits, lowercase, and the signature as 128. What is signed is the text that
// firmware_offer_signed_text() gives: the version, the length and the hash, and not where the image
// is, which its owner may move. Nobody here checks the signature: whoever installs an offer does,
// before the first byte is fetched (apps/firmware_esp32/main/fw_fetch.h).
//
// The broker keeps the last offer, and hands it over in every session anew; an empty message takes
// it back. It stands while it is newer than the firmware that runs. A text that is no offer counts
// as none: a device that shows an old offer beside one it could not read would install the old one.

#ifndef HAC_CORE_REPORTING_FIRMWARE_OFFERS_H
#define HAC_CORE_REPORTING_FIRMWARE_OFFERS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "domain/firmware.h"

#ifdef __cplusplus
extern "C" {
#endif

// The longest offer, and the longest text that is signed with its terminator.
#define FIRMWARE_OFFER_LENGTH_DIGITS 10u
#define FIRMWARE_OFFER_TEXT_MAX                                                                \
    ((FIRMWARE_VERSION_MAX - 1u) + FIRMWARE_OFFER_LENGTH_DIGITS + 2u * FIRMWARE_SHA256_BYTES + \
     2u * FIRMWARE_SIGNATURE_BYTES + (FIRMWARE_URL_MAX - 1u) + 4u)
#define FIRMWARE_SIGNED_TEXT_MAX 105u

// Reads `len` characters of `text`. False, and `out` is no offer, for anything but the above: the
// version a release's, the length one that is not 0, the address an "http://" with a host.
bool firmware_offer_parse(firmware_offer_t *out, const char *text, size_t len);

// "firmware v0.6.2 1748336 <SHA-256 as 64 hex digits>" into `dst`, terminated; its length
// (core/text/text_append.h's conventions).
size_t firmware_offer_signed_text(char *dst, size_t cap, const firmware_offer_t *offer);

typedef struct {
    const char *running;     // the version that runs
    firmware_offer_t offer;  // the one that stands; its version "" for none
    bool known;              // a broker has said what there is, in this session or an earlier one
    bool heard;              // ... in this one
} firmware_offers_t;

// What a message of the offers' topic came to.
typedef enum {
    FIRMWARE_HEARD_SAME = 0,  // what stood stands
    FIRMWARE_HEARD_OFFER,     // another one stands now
    FIRMWARE_HEARD_GONE,      // the one that stood is taken back, or is newer no longer
    FIRMWARE_HEARD_NONSENSE,  // it is no offer, and none stands
} firmware_heard_t;

// `running` is borrowed.
void firmware_offers_init(firmware_offers_t *f, const char *running);

// A session begins, in which the broker says anew what it has.
void firmware_offers_begin(firmware_offers_t *f);

firmware_heard_t firmware_offers_hear(firmware_offers_t *f, const char *text, size_t len);

// The broker has said in this session all that it had kept: without an offer among it none stands.
// True if that is news.
bool firmware_offers_heard_out(firmware_offers_t *f);

// The one that stands, or NULL.
const firmware_offer_t *firmware_offers_standing(const firmware_offers_t *f);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_REPORTING_FIRMWARE_OFFERS_H
