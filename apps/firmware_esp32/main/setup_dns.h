// SPDX-License-Identifier: Apache-2.0
//
// The answer to a phone that has joined the device's own network and asks where some name is:
// here, whatever the name (docs/adr/0066-the-network-set-up-from-a-phone.md). A phone looks whether
// a network leads anywhere by asking its maker's server for a page, is shown another by
// setup_server.c instead, and opens it for its owner.
//
// One question in, one answer out (RFC 1035). Only an IPv4 address is known: a question for
// anything else is answered by "there is none", so that nobody waits for it.
//
// Pure, and tested on the host: tests/unit/test_setup_dns.c.

#ifndef HAC_APPS_FIRMWARE_ESP32_SETUP_DNS_H
#define HAC_APPS_FIRMWARE_ESP32_SETUP_DNS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// DATASHEET (RFC 1035, 4.2.1): the longest message over UDP.
#define SETUP_DNS_MESSAGE_MAX 512u

#define SETUP_DNS_ADDRESS_LEN 4u

// The answer to the message `query` into `out`, which may not be `query`: its length, or 0 for one
// that gets none -- no question of one name, or longer than `cap` allows.
size_t setup_dns_answer(const uint8_t *query, size_t len,
                        const uint8_t address[SETUP_DNS_ADDRESS_LEN], uint8_t *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_SETUP_DNS_H
