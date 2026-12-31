// SPDX-License-Identifier: Apache-2.0

#include "sim_firmware.h"

#include <stdio.h>
#include <string.h>

#include "hal_status.h"
#include "port_telemetry.h"
#include "reporting/topics.h"
#include "ui/screen_firmware_update.h"

// CHOICE: newer than whatever runs; the length is the board's image of 2026-12-31. The hash and the
// signature are of nothing, as nobody here looks at them.
#define OFFERED_VERSION "v9.9.9"
#define SIXTEEN_ZEROS "0000000000000000"
#define HASH_OF_NOTHING SIXTEEN_ZEROS SIXTEEN_ZEROS SIXTEEN_ZEROS SIXTEEN_ZEROS
#define OFFER_LINE                                                                      \
    OFFERED_VERSION " 1748336 " HASH_OF_NOTHING " " HASH_OF_NOTHING HASH_OF_NOTHING " " \
                    "http://192.168.1.10:8070/" OFFERED_VERSION ".bin"

#define OTHER_CLIENT_ID "owner"
#define OTHER_KEEPALIVE_S 60u

// MEASURED on the board, 2026-12-31 (docs/hardware/board_log.md, "Firmware over the network"): the
// screen's first frame and the signature; written; read back. ESTIMATE: 1.7 MB fetched, which took
// 6 s before the screen said how far it is, and is to be measured with it.
#define FIRST_FRAME_MS 2000u
#define FETCHING_MS 8000u
#define WRITING_MS 28000u
#define VERIFYING_MS 1000u

// Room for what --firmware-script can say is wrong.
#define SCRIPT_ERROR_MAX 256u

enum { SCRIPT_OFFER = 0, SCRIPT_WITHDRAW, SCRIPT_INSTALL, SCRIPT_BROKEN, SCRIPT_MENDED };
static const char *const k_words[] = {
    [SCRIPT_OFFER] = "offer",   [SCRIPT_WITHDRAW] = "withdraw", [SCRIPT_INSTALL] = "install",
    [SCRIPT_BROKEN] = "broken", [SCRIPT_MENDED] = "mended",
};

// --- the script ----------------------------------------------------------------------------

bool sim_firmware_start(sim_firmware_t *f, const sim_args_t *args, sim_telemetry_t *t)
{
    memset(f, 0, sizeof(*f));
    if (args->firmware_script == NULL) {
        return true;
    }
    f->telemetry = t;
    (void)adp_telemetry_loopback_init(&f->other, &t->broker);
    const host_script_words_t words = {k_words, sizeof(k_words) / sizeof(k_words[0])};
    char err[SCRIPT_ERROR_MAX];
    if (host_script_parse(args->firmware_script, &words, f->events, SIM_FIRMWARE_MAX_EVENTS,
                          &f->event_count, err, sizeof(err)) != HAL_OK) {
        fprintf(stderr, "--firmware-script: %s\n", err);
        return false;
    }
    return true;
}

// Kept by the broker, in a session of its own, for the device's topic `member`.
static void put_out(sim_firmware_t *f, const char *member, const char *text)
{
    char topic[MQTT_TOPIC_MAX];
    (void)mqtt_topics_member(&f->telemetry->topics, member, topic, sizeof(topic));
    port_telemetry_t *t = adp_telemetry_loopback_port(&f->other);
    const telemetry_session_t session = {.client_id = OTHER_CLIENT_ID,
                                         .keepalive_s = OTHER_KEEPALIVE_S};
    (void)t->connect(t, &session);
    (void)t->publish(t, topic, (const uint8_t *)text, strlen(text), 1u, true);
    (void)t->disconnect(t);
}

static void follow(sim_firmware_t *f, size_t word, uint64_t now_ms)
{
    printf("[firmware] script: %s now_ms=%llu\n", k_words[word], (unsigned long long)now_ms);
    switch (word) {
        case SCRIPT_OFFER:
            put_out(f, MQTT_TOPIC_FIRMWARE_OFFER, OFFER_LINE);
            break;
        case SCRIPT_WITHDRAW:
            put_out(f, MQTT_TOPIC_FIRMWARE_OFFER, "");
            break;
        case SCRIPT_INSTALL:
            put_out(f, MQTT_TOPIC_FIRMWARE_INSTALL, MQTT_FIRMWARE_INSTALL_WORD);
            break;
        case SCRIPT_BROKEN:
        case SCRIPT_MENDED:
        default:
            f->broken = (word == SCRIPT_BROKEN);
            break;
    }
}

void sim_firmware_script(sim_firmware_t *f, uint64_t now_ms)
{
    while (f->next_event < f->event_count && f->events[f->next_event].at_ms <= now_ms) {
        follow(f, f->events[f->next_event++].word, now_ms);
    }
}

// --- an installation -----------------------------------------------------------------------

typedef struct {
    firmware_update_stage_t stage;
    uint32_t after_ms;  // from the beginning
    uint32_t percent;   // of it
} stage_t;

#define FETCHED(tenths) \
    {FIRMWARE_UPDATE_FETCHING, FIRST_FRAME_MS + (tenths) * (FETCHING_MS / 10u), (tenths) * 10u}
#define FETCHED_MS (FIRST_FRAME_MS + FETCHING_MS)
#define WRITTEN(tenths) \
    {FIRMWARE_UPDATE_WRITING, FETCHED_MS + (tenths) * (WRITING_MS / 10u), (tenths) * 10u}

// The board tells of each tenth written and, a second apart, of the tenths fetched
// (apps/firmware_esp32/main/fw_update.c, fw_fetch.c). That it fetches the core shows by itself.
static const stage_t k_stages[] = {
    FETCHED(2u),
    FETCHED(4u),
    FETCHED(6u),
    FETCHED(8u),
    WRITTEN(0u),
    WRITTEN(1u),
    WRITTEN(2u),
    WRITTEN(3u),
    WRITTEN(4u),
    WRITTEN(5u),
    WRITTEN(6u),
    WRITTEN(7u),
    WRITTEN(8u),
    WRITTEN(9u),
    {FIRMWARE_UPDATE_VERIFYING, FETCHED_MS + WRITING_MS, 100u},
    {FIRMWARE_UPDATE_RESTARTING, FETCHED_MS + WRITING_MS + VERIFYING_MS, 100u},
};

static void say(const sim_firmware_t *f, const char *what, uint64_t now_ms)
{
    printf("[firmware] %s %s now_ms=%llu\n", f->offer.version, what, (unsigned long long)now_ms);
}

bool sim_firmware_install(sim_firmware_t *f, const firmware_offer_t *offer, uint64_t now_ms)
{
    f->offer = *offer;
    f->installing = true;
    f->stage = 0u;
    f->began_ms = now_ms;
    say(f, "installing: nothing is fetched or checked here", now_ms);
    return true;
}

void sim_firmware_at(sim_firmware_t *f, app_core_t *core, uint64_t now_ms)
{
    if (now_ms < sim_firmware_next_stage_ms(f)) {
        return;
    }
    const stage_t *s = &k_stages[f->stage++];
    firmware_update_progress_t p = {
        .stage = s->stage,
        .done_bytes = (uint64_t)f->offer.bytes * s->percent / 100u,
        .total_bytes = f->offer.bytes,
    };
    if (f->broken) {  // at the first of them, before a byte is written
        p.stage = FIRMWARE_UPDATE_FAILED;
        p.done_bytes = 0u;
        say(f, "failed: its server broke off", now_ms);
    }
    f->restarts = (p.stage == FIRMWARE_UPDATE_RESTARTING);
    f->installing = firmware_update_active(&p) && !f->restarts;
    if (f->restarts) {
        say(f, "installed: the board would restart into it, and the run ends", now_ms);
    }
    app_core_firmware_update(core, &p);
}

uint64_t sim_firmware_next_stage_ms(const sim_firmware_t *f)
{
    return f->installing ? f->began_ms + k_stages[f->stage].after_ms : UINT64_MAX;
}

uint64_t sim_firmware_next_ms(const sim_firmware_t *f)
{
    const uint64_t scripted =
        (f->next_event < f->event_count) ? f->events[f->next_event].at_ms : UINT64_MAX;
    const uint64_t staged = sim_firmware_next_stage_ms(f);
    return (scripted < staged) ? scripted : staged;
}

bool sim_firmware_restarts(const sim_firmware_t *f)
{
    return f->restarts;
}
