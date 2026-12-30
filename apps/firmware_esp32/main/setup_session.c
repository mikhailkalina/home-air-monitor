// SPDX-License-Identifier: Apache-2.0

#include "setup_session.h"

#include <stddef.h>
#include <string.h>

#include "text/text_append.h"

#define TAG "setup"

#define PASSWORDS 100000000u  // of SETUP_SESSION_PASSWORD_DIGITS digits

void setup_session_init(setup_session_t *s, const setup_session_deps_t *deps)
{
    memset(s, 0, sizeof(*s));
    s->deps = *deps;
}

static char upper(char c)
{
    return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
}

static void make_name(setup_session_t *s)
{
    const char *id = s->deps.device_id;
    const size_t id_len = strlen(id);
    size_t len = text_append_str(s->name, sizeof(s->name), 0u, SETUP_SESSION_NAME_PREFIX);
    if (id_len < SETUP_SESSION_NAME_DIGITS) {
        return;
    }
    len = text_append_char(s->name, sizeof(s->name), len, '-');
    for (const char *c = id + id_len - SETUP_SESSION_NAME_DIGITS; *c != '\0'; ++c) {
        len = text_append_char(s->name, sizeof(s->name), len, upper(*c));
    }
}

// The hardware's numbers. With the radio off, as on a battery, they come from its second source of
// chance alone, a clock of its own that is not in step with the others: enough for what lives ten
// minutes.
static void draw_password(setup_session_t *s)
{
    (void)text_append_u64(s->password, sizeof(s->password), 0u, s->deps.random() % PASSWORDS,
                          SETUP_SESSION_PASSWORD_DIGITS);
}

// The name, never the password.
static void say(const setup_session_t *s, log_level_t level, const char *what, hal_status_t status)
{
    const log_field_t fields[] = {
        log_str("name", s->name),
        log_str("status", hal_status_name(status)),
    };
    port_log_write(s->deps.log, level, TAG, what, fields, sizeof(fields) / sizeof(fields[0]));
}

static void open_it(setup_session_t *s)
{
    make_name(s);
    draw_password(s);
    const hal_status_t status = s->deps.open_point(s->deps.ctx, s->name, s->password);
    s->refused = status != HAL_OK;
    say(s, s->refused ? LOG_LEVEL_ERROR : LOG_LEVEL_INFO,
        "the network's setup from a phone is asked for", status);
}

void setup_session_ask(setup_session_t *s, bool open)
{
    if (s->kept || open == s->open) {
        return;
    }
    s->open = open;
    if (open) {
        open_it(s);
    } else {
        s->deps.close_point(s->deps.ctx);
        say(s, LOG_LEVEL_INFO, "the network's setup from a phone is over, nothing kept", HAL_OK);
    }
}

void setup_session_kept(setup_session_t *s)
{
    s->kept = true;
}

uint64_t setup_session_step(setup_session_t *s, uint64_t now_ms)
{
    if (!s->kept) {
        return SETUP_SESSION_NO_DEADLINE;
    }
    if (s->restart_ms == 0u) {
        s->restart_ms = now_ms + SETUP_SESSION_LAST_WORDS_MS;
        say(s, LOG_LEVEL_INFO, "the network's settings came from a phone: restarting with them",
            HAL_OK);
    }
    if (now_ms >= s->restart_ms) {
        s->deps.restart(s->deps.ctx);
    }
    return s->restart_ms;
}

network_setup_t setup_session_facts(setup_session_t *s)
{
    network_setup_t facts = {.state = NETWORK_SETUP_CLOSED};
    if (s->kept) {
        facts.state = NETWORK_SETUP_KEPT;
        return facts;
    }
    if (!s->open) {
        return facts;
    }
    uint8_t address[PORT_NET_IPV4_LEN] = {0u};
    const adp_net_point_t point =
        s->refused ? ADP_NET_POINT_FAILED : s->deps.point(s->deps.ctx, address);
    switch (point) {
        case ADP_NET_POINT_UP:
            (void)text_append_ipv4(s->address, sizeof(s->address), 0u, address);
            facts.state = NETWORK_SETUP_OPEN;
            facts.name = s->name;
            facts.password = s->password;
            facts.address = s->address;
            break;
        case ADP_NET_POINT_FAILED:
            facts.state = NETWORK_SETUP_FAILED;
            break;
        case ADP_NET_POINT_OFF:
        case ADP_NET_POINT_STARTING:
        default:
            facts.state = NETWORK_SETUP_OPENING;
            break;
    }
    return facts;
}

bool setup_session_busy(const setup_session_t *s)
{
    return s->open || s->kept;
}
