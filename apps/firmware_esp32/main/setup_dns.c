// SPDX-License-Identifier: Apache-2.0

#include "setup_dns.h"

#include <stdbool.h>
#include <string.h>

// DATASHEET (RFC 1035, 4.1): the header is six numbers of two octets.
#define HEADER_LEN 12u
#define FLAGS_AT 2u
#define QUESTIONS_AT 4u
#define ANSWERS_AT 6u
// The flags' first octet: an answer; the kind of the question; whether recursion is wanted.
#define FLAG_ANSWER 0x80u
#define KIND_MASK 0x78u
#define FLAG_AUTHORITY 0x04u
#define FLAG_RECURSION_WANTED 0x01u
#define FLAG_RECURSION_AVAILABLE 0x80u  // the second octet's

#define LABEL_MAX 63u  // more is a pointer to another place, which no question needs
#define TYPE_AND_CLASS_LEN 4u
#define TYPE_A 1u
#define CLASS_IN 1u

// CHOICE: a second, so that a phone does not look for the names here once it is elsewhere.
#define TTL_S 1u

static uint16_t number(const uint8_t *at)
{
    return (uint16_t)((unsigned)at[0] << 8u | at[1]);
}

// Where the question, which begins behind the header, ends; 0 for none.
static size_t question_end(const uint8_t *query, size_t len)
{
    size_t at = HEADER_LEN;
    while (at < len && query[at] != 0u) {
        if (query[at] > LABEL_MAX) {
            return 0u;
        }
        at += 1u + query[at];
    }
    at += 1u + TYPE_AND_CLASS_LEN;
    return (at <= len) ? at : 0u;
}

size_t setup_dns_answer(const uint8_t *query, size_t len,
                        const uint8_t address[SETUP_DNS_ADDRESS_LEN], uint8_t *out, size_t cap)
{
    if (len < HEADER_LEN || (query[FLAGS_AT] & (FLAG_ANSWER | KIND_MASK)) != 0u ||
        number(query + QUESTIONS_AT) != 1u) {
        return 0u;
    }
    const size_t end = question_end(query, len);
    const uint8_t record[] = {
        0xC0u, HEADER_LEN,  // the name: the question's
        0u,    TYPE_A,      //
        0u,    CLASS_IN,    //
        0u,    0u,
        0u,    TTL_S,  //
        0u,    SETUP_DNS_ADDRESS_LEN,
    };
    const size_t answer_len = end + sizeof(record) + SETUP_DNS_ADDRESS_LEN;
    if (end == 0u || answer_len > cap) {
        return 0u;
    }
    const uint8_t *type = query + end - TYPE_AND_CLASS_LEN;
    const bool known = number(type) == TYPE_A && number(type + 2u) == CLASS_IN;

    memcpy(out, query, end);
    memset(out + ANSWERS_AT, 0, HEADER_LEN - ANSWERS_AT);
    out[FLAGS_AT] =
        (uint8_t)(FLAG_ANSWER | FLAG_AUTHORITY | (query[FLAGS_AT] & FLAG_RECURSION_WANTED));
    out[FLAGS_AT + 1u] = FLAG_RECURSION_AVAILABLE;
    if (!known) {
        return end;
    }
    out[ANSWERS_AT + 1u] = 1u;
    memcpy(out + end, record, sizeof(record));
    memcpy(out + end + sizeof(record), address, SETUP_DNS_ADDRESS_LEN);
    return answer_len;
}
