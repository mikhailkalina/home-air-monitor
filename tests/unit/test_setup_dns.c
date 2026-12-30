// SPDX-License-Identifier: Apache-2.0
//
// apps/firmware_esp32/main/setup_dns.c, compiled from where the firmware compiles it: every name is
// at the device's address, and what is no question for a name gets no answer.

#include "setup_dns.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "hac_test.h"

static const uint8_t ADDRESS[SETUP_DNS_ADDRESS_LEN] = {192u, 168u, 4u, 1u};

// "a.gstatic.com", an IPv4 address, recursion wanted: as a phone asks.
static const uint8_t QUESTION[] = {0x12, 0x34, 0x01, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00,
                                   0x00, 1,    'a',  7,    'g',  's',  't',  'a',  't',  'i',  'c',
                                   3,    'c',  'o',  'm',  0,    0x00, 0x01, 0x00, 0x01};
#define TYPE_AT (sizeof(QUESTION) - 4u)

static uint8_t g_query[SETUP_DNS_MESSAGE_MAX + 1u];
static uint8_t g_out[SETUP_DNS_MESSAGE_MAX];

static size_t answer(size_t len)
{
    memset(g_out, 0xEE, sizeof(g_out));
    return setup_dns_answer(g_query, len, ADDRESS, g_out, sizeof(g_out));
}

static void ask_usual(void)
{
    memset(g_query, 0, sizeof(g_query));
    memcpy(g_query, QUESTION, sizeof(QUESTION));
}

static void any_name_is_here(void)
{
    static const uint8_t expected[] = {0x12, 0x34, 0x85, 0x80, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00,
                                       0x00, 0x00, 1,    'a',  7,    'g',  's',  't',  'a',  't',
                                       'i',  'c',  3,    'c',  'o',  'm',  0,    0x00, 0x01, 0x00,
                                       0x01, 0xC0, 0x0C, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00,
                                       0x01, 0x00, 0x04, 192,  168,  4,    1};
    ask_usual();
    HAC_CHECK_EQ_U64(answer(sizeof(QUESTION)), sizeof(expected));
    HAC_CHECK(memcmp(g_out, expected, sizeof(expected)) == 0);
}

// What newer phones add behind the question is not repeated, and not counted.
static void what_follows_the_question_is_left_out(void)
{
    static const uint8_t opt[] = {0, 0, 41, 0x10, 0, 0, 0, 0, 0, 0, 0};
    ask_usual();
    g_query[11] = 1u;
    memcpy(g_query + sizeof(QUESTION), opt, sizeof(opt));
    HAC_CHECK_EQ_U64(answer(sizeof(QUESTION) + sizeof(opt)), sizeof(QUESTION) + 16u);
    HAC_CHECK_EQ_U64(g_out[11], 0u);
}

// AAAA, HTTPS, and another class: no error, and nothing there.
static void another_kind_of_address_there_is_none(void)
{
    static const uint8_t k_others[][4] = {{0, 28, 0, 1}, {0, 65, 0, 1}, {0, 1, 0, 3}, {1, 1, 0, 1}};
    for (size_t i = 0u; i < 4u; ++i) {
        ask_usual();
        memcpy(g_query + TYPE_AT, k_others[i], 4u);
        HAC_CHECK_EQ_U64(answer(sizeof(QUESTION)), sizeof(QUESTION));
        HAC_CHECK_EQ_U64(g_out[2], 0x85u);
        HAC_CHECK_EQ_U64(g_out[3], 0x80u);
        HAC_CHECK_EQ_U64(g_out[7], 0u);
    }
}

static void what_is_no_question_gets_no_answer(void)
{
    ask_usual();
    // Cut anywhere.
    for (size_t len = 0u; len < sizeof(QUESTION); ++len) {
        HAC_CHECK_EQ_U64(answer(len), 0u);
    }
    static const struct {
        size_t at;
        uint8_t octet;
    } k_spoilt[] = {
        {2u, 0x81u},   // an answer
        {2u, 0x09u},   // a server's status is asked for
        {5u, 0u},      // no question
        {5u, 2u},      // two
        {4u, 1u},      // 257
        {12u, 0xC0u},  // a name that is elsewhere
        {12u, 64u},    // a label that cannot be
        {12u, 60u},    // ... one that goes on behind the end
    };
    for (size_t i = 0u; i < sizeof(k_spoilt) / sizeof(k_spoilt[0]); ++i) {
        ask_usual();
        g_query[k_spoilt[i].at] = k_spoilt[i].octet;
        HAC_CHECK_EQ_U64(answer(sizeof(QUESTION)), 0u);
    }
}

// 63 octets are the longest label there is; more stands for a place elsewhere in the message.
static void a_label_has_its_longest(void)
{
    for (size_t label = 63u; label <= 64u; ++label) {
        memset(g_query, 0, sizeof(g_query));
        memcpy(g_query, QUESTION, 12u);
        g_query[12] = (uint8_t)label;
        memset(g_query + 13u, 'a', label);
        g_query[12u + 1u + label + 2u] = 1u;
        g_query[12u + 1u + label + 4u] = 1u;
        const size_t len = 12u + 1u + label + 1u + 4u;
        HAC_CHECK_EQ_U64(answer(len), (label == 63u) ? len + 16u : 0u);
    }
}

static void an_answer_that_has_no_room_is_none(void)
{
    ask_usual();
    const size_t whole = sizeof(QUESTION) + 16u;
    HAC_CHECK_EQ_U64(setup_dns_answer(g_query, sizeof(QUESTION), ADDRESS, g_out, whole), whole);
    HAC_CHECK_EQ_U64(setup_dns_answer(g_query, sizeof(QUESTION), ADDRESS, g_out, whole - 1u), 0u);

    // A message full of labels, to its last octet.
    memset(g_query + 12u, 1, sizeof(g_query) - 12u);
    HAC_CHECK_EQ_U64(answer(SETUP_DNS_MESSAGE_MAX), 0u);
}

int main(void)
{
    HAC_RUN(any_name_is_here);
    HAC_RUN(what_follows_the_question_is_left_out);
    HAC_RUN(another_kind_of_address_there_is_none);
    HAC_RUN(what_is_no_question_gets_no_answer);
    HAC_RUN(a_label_has_its_longest);
    HAC_RUN(an_answer_that_has_no_room_is_none);
    return hac_test_summary();
}
