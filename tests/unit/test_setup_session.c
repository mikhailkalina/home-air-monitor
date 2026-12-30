// SPDX-License-Identifier: Apache-2.0
//
// apps/firmware_esp32/main/setup_session.c, compiled from where the firmware compiles it: the
// access point under the board's name and a new password each time, how far it is for the screen,
// and the restart that comes some seconds after something was kept, whatever happens in between.

#include "setup_session.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "hac_test.h"
#include "hal_status.h"

#define T0 5000u

static setup_session_t g_s;

// The access point under it.
static hal_status_t g_answer;
static adp_net_point_t g_point;
static unsigned g_opened;
static unsigned g_closed;
static char g_name[33];
static char g_password[65];
static uint32_t g_drawn;
static unsigned g_restarts;
static char g_said[1024];

static void log_write(const port_log_t *self, log_level_t level, const char *tag, const char *msg,
                      const log_field_t *fields, size_t field_count)
{
    (void)self;
    (void)level;
    (void)tag;
    strcat(g_said, msg);
    for (size_t i = 0u; i < field_count; ++i) {
        if (fields[i].kind == LOG_FIELD_STR) {
            strcat(strcat(g_said, " "), fields[i].v.str);
        }
    }
    strcat(g_said, "\n");
}

static const port_log_t LOG = {.write = log_write};

static hal_status_t open_point(void *ctx, const char *name, const char *password)
{
    HAC_CHECK(ctx == &g_point);
    g_opened++;
    strcpy(g_name, name);
    strcpy(g_password, password);
    if (g_answer == HAL_OK) {
        g_point = ADP_NET_POINT_STARTING;
    }
    return g_answer;
}

static void close_point(void *ctx)
{
    HAC_CHECK(ctx == &g_point);
    g_closed++;
    g_point = ADP_NET_POINT_OFF;
}

static adp_net_point_t point(void *ctx, uint8_t address[PORT_NET_IPV4_LEN])
{
    HAC_CHECK(ctx == &g_point);
    static const uint8_t own[PORT_NET_IPV4_LEN] = {192u, 168u, 4u, 1u};
    memcpy(address, own, sizeof(own));
    return g_point;
}

static uint32_t drawn(void)
{
    return g_drawn;
}

static void restart(void *ctx)
{
    HAC_CHECK(ctx == &g_point);
    g_restarts++;
}

static void start(const char *device_id)
{
    const setup_session_deps_t deps = {
        .log = &LOG,
        .device_id = device_id,
        .ctx = &g_point,
        .open_point = open_point,
        .close_point = close_point,
        .point = point,
        .random = drawn,
        .restart = restart,
    };
    g_answer = HAL_OK;
    g_point = ADP_NET_POINT_OFF;
    g_opened = 0u;
    g_closed = 0u;
    g_drawn = 1234567890u;
    g_restarts = 0u;
    g_said[0] = '\0';
    setup_session_init(&g_s, &deps);
}

static network_setup_state_t state(void)
{
    return setup_session_facts(&g_s).state;
}

static void nothing_is_there_before_it_is_asked_for(void)
{
    start("hac-aabbcc005cf8");
    HAC_CHECK_EQ_INT(state(), NETWORK_SETUP_CLOSED);
    HAC_CHECK(!setup_session_busy(&g_s));
    HAC_CHECK_EQ_U64(setup_session_step(&g_s, T0), SETUP_SESSION_NO_DEADLINE);
    setup_session_ask(&g_s, false);
    HAC_CHECK_EQ_U64(g_opened + g_closed, 0u);
}

static void it_opens_under_the_boards_name(void)
{
    start("hac-aabbcc005cf8");
    setup_session_ask(&g_s, true);
    HAC_CHECK(strcmp(g_name, "HomeAir-5CF8") == 0);
    HAC_CHECK(strcmp(g_password, "34567890") == 0);
    HAC_CHECK(setup_session_busy(&g_s));
    HAC_CHECK_EQ_INT(state(), NETWORK_SETUP_OPENING);
    HAC_CHECK(setup_session_facts(&g_s).password == NULL);  // nobody could join it yet

    g_point = ADP_NET_POINT_UP;
    const network_setup_t facts = setup_session_facts(&g_s);
    HAC_CHECK_EQ_INT(facts.state, NETWORK_SETUP_OPEN);
    HAC_CHECK(strcmp(facts.name, "HomeAir-5CF8") == 0);
    HAC_CHECK(strcmp(facts.password, "34567890") == 0);
    HAC_CHECK(strcmp(facts.address, "192.168.4.1") == 0);
    setup_session_ask(&g_s, true);  // as it is already
    HAC_CHECK_EQ_U64(g_opened, 1u);

    setup_session_ask(&g_s, false);
    HAC_CHECK_EQ_U64(g_closed, 1u);
    HAC_CHECK_EQ_INT(state(), NETWORK_SETUP_CLOSED);
    HAC_CHECK(!setup_session_busy(&g_s));
    HAC_CHECK_EQ_U64(setup_session_step(&g_s, T0), SETUP_SESSION_NO_DEADLINE);
}

static void each_time_has_a_password_of_its_own(void)
{
    static const struct {
        uint32_t drawn;
        const char *password;
    } k_passwords[] = {{0u, "00000000"}, {42u, "00000042"}, {UINT32_MAX, "94967295"}};
    start("hac-aabbcc005cf8");
    for (size_t i = 0u; i < 3u; ++i) {
        g_drawn = k_passwords[i].drawn;
        setup_session_ask(&g_s, true);
        HAC_CHECK(strcmp(g_password, k_passwords[i].password) == 0);
        setup_session_ask(&g_s, false);
    }
}

static void a_board_without_an_address_has_a_name_all_the_same(void)
{
    start("");
    setup_session_ask(&g_s, true);
    HAC_CHECK(strcmp(g_name, "HomeAir") == 0);
}

static void a_point_that_does_not_come_up_is_said(void)
{
    start("hac-aabbcc005cf8");
    setup_session_ask(&g_s, true);
    g_point = ADP_NET_POINT_FAILED;
    HAC_CHECK_EQ_INT(state(), NETWORK_SETUP_FAILED);
    setup_session_ask(&g_s, false);

    g_answer = HAL_ERR_NOT_READY;  // no driver
    setup_session_ask(&g_s, true);
    HAC_CHECK_EQ_INT(state(), NETWORK_SETUP_FAILED);
    setup_session_ask(&g_s, false);
    g_answer = HAL_OK;
    setup_session_ask(&g_s, true);  // and again
    HAC_CHECK_EQ_INT(state(), NETWORK_SETUP_OPENING);
}

static void what_was_kept_restarts_the_device_after_its_last_words(void)
{
    start("hac-aabbcc005cf8");
    setup_session_ask(&g_s, true);
    g_point = ADP_NET_POINT_UP;
    setup_session_kept(&g_s);
    HAC_CHECK_EQ_INT(state(), NETWORK_SETUP_KEPT);
    HAC_CHECK(setup_session_facts(&g_s).password == NULL);
    HAC_CHECK_EQ_U64(setup_session_step(&g_s, T0), T0 + SETUP_SESSION_LAST_WORDS_MS);

    // Whoever leaves the screen meanwhile changes nothing, and the phone still gets its page.
    setup_session_ask(&g_s, false);
    HAC_CHECK_EQ_U64(g_closed, 0u);
    HAC_CHECK(setup_session_busy(&g_s));
    setup_session_ask(&g_s, true);
    HAC_CHECK_EQ_U64(g_opened, 1u);
    HAC_CHECK_EQ_INT(state(), NETWORK_SETUP_KEPT);
    HAC_CHECK_EQ_U64(setup_session_step(&g_s, T0 + SETUP_SESSION_LAST_WORDS_MS - 1u),
                     T0 + SETUP_SESSION_LAST_WORDS_MS);
    HAC_CHECK_EQ_U64(g_restarts, 0u);
    (void)setup_session_step(&g_s, T0 + SETUP_SESSION_LAST_WORDS_MS);
    HAC_CHECK_EQ_U64(g_restarts, 1u);
}

// The page was sent just as somebody left the screen.
static void what_was_kept_after_the_end_counts_too(void)
{
    start("hac-aabbcc005cf8");
    setup_session_ask(&g_s, true);
    setup_session_ask(&g_s, false);
    setup_session_kept(&g_s);
    HAC_CHECK(setup_session_busy(&g_s));
    (void)setup_session_step(&g_s, T0);
    (void)setup_session_step(&g_s, T0 + SETUP_SESSION_LAST_WORDS_MS);
    HAC_CHECK_EQ_U64(g_restarts, 1u);
}

static void the_log_has_the_name_and_not_the_password(void)
{
    start("hac-aabbcc005cf8");
    setup_session_ask(&g_s, true);
    setup_session_ask(&g_s, false);
    g_answer = HAL_ERR_NOT_READY;
    setup_session_ask(&g_s, true);
    setup_session_kept(&g_s);
    (void)setup_session_step(&g_s, T0);
    HAC_CHECK(strstr(g_said, "HomeAir-5CF8") != NULL);
    HAC_CHECK(strstr(g_said, "34567890") == NULL);
    unsigned lines = 0u;
    for (const char *c = g_said; *c != '\0'; ++c) {
        lines += (*c == '\n') ? 1u : 0u;
    }
    HAC_CHECK_EQ_U64(lines, 4u);
}

int main(void)
{
    HAC_RUN(nothing_is_there_before_it_is_asked_for);
    HAC_RUN(it_opens_under_the_boards_name);
    HAC_RUN(each_time_has_a_password_of_its_own);
    HAC_RUN(a_board_without_an_address_has_a_name_all_the_same);
    HAC_RUN(a_point_that_does_not_come_up_is_said);
    HAC_RUN(what_was_kept_restarts_the_device_after_its_last_words);
    HAC_RUN(what_was_kept_after_the_end_counts_too);
    HAC_RUN(the_log_has_the_name_and_not_the_password);
    return hac_test_summary();
}
