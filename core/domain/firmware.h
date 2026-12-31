// SPDX-License-Identifier: Apache-2.0
//
// Which firmware runs, and a newer one that the owner has put out in the home network
// (docs/adr/0067-firmware-over-the-network.md): what an offer of one says, and when it is newer.
//
// A release is "v0.6.2", as its tag is, and nothing else is offered: what comes over the network
// installs at a tap, or from another room, and an image between two tags, or of files that nobody
// has committed, is for whoever builds it, by the card or the cable. What runs may be such an
// image, "v0.6.1-2-g1a2b3c4-dirty" by git describe, and counts as the release it began from.

#ifndef HAC_CORE_DOMAIN_FIRMWARE_H
#define HAC_CORE_DOMAIN_FIRMWARE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// A release's name, "v65535.65535.65535" at the longest, the terminator, and one more, with which
// an offer has no padding: two of them are compared as bytes.
#define FIRMWARE_VERSION_MAX 20u
#define FIRMWARE_SHA256_BYTES 32u
// ECDSA over the curve P-256: r and s, 32 bytes each, the highest first.
#define FIRMWARE_SIGNATURE_BYTES 64u
// CHOICE: a server's address and a file's name, with the terminator.
#define FIRMWARE_URL_MAX 128u

typedef struct {
    char version[FIRMWARE_VERSION_MAX];  // "" for no offer
    uint32_t bytes;                      // of the image
    uint8_t sha256[FIRMWARE_SHA256_BYTES];
    uint8_t signature[FIRMWARE_SIGNATURE_BYTES];  // checked by whoever installs it
    char url[FIRMWARE_URL_MAX];
} firmware_offer_t;

_Static_assert(sizeof(firmware_offer_t) == FIRMWARE_VERSION_MAX + sizeof(uint32_t) +
                                               FIRMWARE_SHA256_BYTES + FIRMWARE_SIGNATURE_BYTES +
                                               FIRMWARE_URL_MAX,
               "an offer has no padding");

// What is known of a newer one.
typedef enum {
    FIRMWARE_NEWS_UNKNOWN = 0,  // nobody has said yet, or there is nobody to say it
    FIRMWARE_NEWS_NONE,
    FIRMWARE_NEWS_OFFER,
} firmware_news_t;

// Whether `text` is a release's name: "v", and three numbers without a zero before them.
bool firmware_version_is_release(const char *text);

// Whether the release `offered` is newer than what runs. False for no release; true beside a
// running one that comes from no release at all.
bool firmware_version_is_newer(const char *offered, const char *running);

#ifdef __cplusplus
}
#endif

#endif  // HAC_CORE_DOMAIN_FIRMWARE_H
