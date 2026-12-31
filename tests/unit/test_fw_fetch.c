// SPDX-License-Identifier: Apache-2.0
//
// Firmware over the network, apps/firmware_esp32/main/fw_fetch.c
// (docs/adr/0067-firmware-over-the-network.md), on its task of a fake FreeRTOS. The test is the
// network, the server, the check of a signature and the installer behind it (fw_update.h), which
// takes the source's calls in the order that it promises: what fw_update.c does with them is
// test_fw_update.c's.

#include "fw_fetch.h"

#include <stdint.h>
#include <string.h>

#include "esp_http_client.h"
#include "fake_clock.h"
#include "fake_rtos.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hac_test.h"
#include "image_signature.h"

#define URL "http://192.168.1.10:8070/v0.6.2.bin"
#define IMAGE_BYTES 90000u
#define PIECE_BYTES 1000u
#define CHUNK_BYTES 4096u

// --- what the board is made of -----------------------------------------------------------------

static struct {
    fake_clock_t clock;
    port_net_t net;
    uint64_t up_at_ms;  // the network is there from then on
    port_log_t log;
    uint32_t errors;  // lines at ERROR

    uint8_t key[IMAGE_SIGNATURE_KEY_BYTES];
    bool forged;
    uint32_t signatures;

    int status;
    int64_t length;     // of the answer, as its headers have it; less than 0: they never come
    esp_err_t refuses;  // the connection
    bool no_client;
    uint32_t served;
    uint32_t breaks_at;  // the server goes away there; 0 for never
    uint32_t silent_at;  // or says nothing more
    uint32_t piece_ms;   // each PIECE_BYTES take as long
    uint32_t clients;    // open
    uint32_t requests;

    bool claimed;
    uint8_t got[IMAGE_BYTES + 1u];
    uint32_t installs;
    uint32_t written_beside_the_network;  // reads of the installer's before the image was here
    fw_update_result_t result;
    esp_err_t err;
    uint32_t restarts;

    uint32_t drawing_ms;   // each frame of the fetching takes as long
    uint64_t drawn_ms;     // the last one was over
    uint64_t shortest_ms;  // between one's end and the next one's beginning
    uint64_t shown_bytes;
    uint32_t steps;
} g;

struct esp_http_client {
    int nothing;
};
static struct esp_http_client s_client;

static net_state_t net_state(const port_net_t *self)
{
    HAC_CHECK(self == &g.net);
    return (g.clock.now_ms >= g.up_at_ms) ? NET_UP : NET_CONNECTING;
}

static void log_write(const port_log_t *self, log_level_t level, const char *tag, const char *msg,
                      const log_field_t *fields, size_t field_count)
{
    (void)self;
    (void)tag;
    (void)msg;
    (void)fields;
    (void)field_count;
    g.errors += (level == LOG_LEVEL_ERROR) ? 1u : 0u;
}

static uint8_t byte_at(uint32_t i)
{
    return (uint8_t)(i * 31u + i / 256u);
}

static firmware_offer_t an_offer(void)
{
    firmware_offer_t offer;
    memset(&offer, 0, sizeof(offer));
    memcpy(offer.version, "v0.6.2", 7u);
    offer.bytes = IMAGE_BYTES;
    memset(offer.sha256, 0xAB, sizeof(offer.sha256));
    memset(offer.signature, 0x5A, sizeof(offer.signature));
    memcpy(offer.url, URL, sizeof(URL));
    return offer;
}

bool image_signature_ok(const uint8_t key[IMAGE_SIGNATURE_KEY_BYTES], const char *text, size_t len,
                        const uint8_t signature[FIRMWARE_SIGNATURE_BYTES])
{
    static const char k_text[] = "firmware v0.6.2 90000 "
                                 "abababababababababababababababab"
                                 "abababababababababababababababab";
    HAC_CHECK(key == g.key);
    HAC_CHECK_EQ_U64(len, sizeof(k_text) - 1u);
    HAC_CHECK(memcmp(text, k_text, len) == 0);
    HAC_CHECK(signature[0] == 0x5Au && signature[FIRMWARE_SIGNATURE_BYTES - 1u] == 0x5Au);
    g.signatures++;
    return !g.forged;
}

// --- the server ----------------------------------------------------------------------------------

esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *config)
{
    HAC_CHECK(strcmp(config->url, URL) == 0);
    HAC_CHECK_EQ_INT(config->timeout_ms, (int)FW_FETCH_SILENCE_MS);
    if (g.no_client) {
        return NULL;
    }
    g.clients++;
    return &s_client;
}

esp_err_t esp_http_client_open(esp_http_client_handle_t client, int write_len)
{
    HAC_CHECK(client == &s_client);
    HAC_CHECK_EQ_INT(write_len, 0);
    HAC_CHECK(g.net.state(&g.net) == NET_UP);
    HAC_CHECK_EQ_U64(g.signatures, 1u);
    g.requests++;
    return g.refuses;
}

int64_t esp_http_client_fetch_headers(esp_http_client_handle_t client)
{
    HAC_CHECK(client == &s_client);
    return g.length;
}

int esp_http_client_get_status_code(esp_http_client_handle_t client)
{
    HAC_CHECK(client == &s_client);
    return g.status;
}

// As ESP-IDF 5.5's: it comes back with all of `len`, and with less only once the server has broken
// off or said nothing for the client's timeout; with nothing at all, that is an error.
int esp_http_client_read(esp_http_client_handle_t client, char *buffer, int len)
{
    HAC_CHECK(client == &s_client);
    HAC_CHECK(len > 0);
    int n = 0;
    while (n < len && g.served < IMAGE_BYTES) {
        if (g.silent_at > 0u && g.served >= g.silent_at) {
            vTaskDelay(pdMS_TO_TICKS(FW_FETCH_SILENCE_MS));
            return (n > 0) ? n : -ESP_ERR_HTTP_EAGAIN;
        }
        if (g.breaks_at > 0u && g.served >= g.breaks_at) {
            return n;
        }
        if (g.piece_ms > 0u && g.served % PIECE_BYTES == 0u) {
            vTaskDelay(pdMS_TO_TICKS(g.piece_ms));
        }
        buffer[n++] = (char)byte_at(g.served++);
    }
    return n;
}

esp_err_t esp_http_client_cleanup(esp_http_client_handle_t client)
{
    HAC_CHECK(client == &s_client);
    HAC_CHECK(g.clients > 0u);
    g.clients--;
    return ESP_OK;
}

// --- the installer -----------------------------------------------------------------------------

bool fw_update_claim(void)
{
    const bool mine = !g.claimed;
    g.claimed = true;
    return mine;
}

void fw_update_release(void)
{
    HAC_CHECK(g.claimed);
    g.claimed = false;
}

static fw_update_result_t read_it_all(const fw_source_t *s)
{
    uint64_t at = 0u;
    for (;;) {
        const size_t left = sizeof(g.got) - at;
        const int n =
            s->read(s->ctx, g.got + at, (left < CHUNK_BYTES) ? left : CHUNK_BYTES, &g.err);
        if (n < 0) {
            return FW_UPDATE_RESULT_FAILED;
        }
        g.written_beside_the_network += (g.served < IMAGE_BYTES || g.clients > 0u) ? 1u : 0u;
        if (n == 0) {
            break;
        }
        at += (uint64_t)n;
    }
    HAC_CHECK_EQ_U64(at, s->bytes);
    return FW_UPDATE_RESULT_INSTALLED;
}

fw_update_result_t fw_update_install(const fw_source_t *source, fw_update_progress_fn progress,
                                     void *progress_ctx)
{
    HAC_CHECK(g.claimed);
    HAC_CHECK(strcmp(source->name, "network") == 0);
    HAC_CHECK_EQ_U64(source->bytes, IMAGE_BYTES);
    HAC_CHECK(source->sha256 != NULL && source->sha256[0] == 0xABu);
    HAC_CHECK(source->spent == NULL);
    const firmware_update_progress_t p = {.stage = source->first_stage};
    progress(progress_ctx, &p);
    g.installs++;
    g.result = FW_UPDATE_RESULT_REFUSED;
    if (source->allowed(source->ctx) == FW_UPDATE_INSTALL) {
        g.err = source->open(source->ctx);
        g.result = (g.err == ESP_OK) ? read_it_all(source) : FW_UPDATE_RESULT_FAILED;
        source->close(source->ctx);
    }
    return g.result;
}

// --- a run
// -----------------------------------------------------------------------------------------

static uint32_t s_shown;

static void show(void *ctx, const firmware_update_progress_t *progress)
{
    HAC_CHECK(ctx == &s_shown);
    HAC_CHECK_EQ_INT(progress->stage, FIRMWARE_UPDATE_FETCHING);
    if (progress->done_bytes == 0u) {
        s_shown++;
        return;
    }
    HAC_CHECK(progress->done_bytes == g.served && g.served < IMAGE_BYTES);
    HAC_CHECK_EQ_U64(progress->total_bytes, IMAGE_BYTES);
    HAC_CHECK(firmware_update_percent(progress) / 10u > g.shown_bytes * 10u / IMAGE_BYTES);
    const uint64_t since_ms = g.clock.now_ms - g.drawn_ms;
    g.shortest_ms = (g.steps == 0u || since_ms < g.shortest_ms) ? since_ms : g.shortest_ms;
    vTaskDelay(pdMS_TO_TICKS(g.drawing_ms));
    g.drawn_ms = g.clock.now_ms;
    g.shown_bytes = progress->done_bytes;
    g.steps++;
}

static void restart(void *ctx)
{
    HAC_CHECK(ctx == &s_shown);
    HAC_CHECK(g.claimed);
    HAC_CHECK_EQ_U64(g.clients, 0u);
    g.restarts++;
}

static void fresh(void)
{
    memset(&g, 0, sizeof(g));
    s_shown = 0u;
    fake_clock_init(&g.clock);
    g.net.state = net_state;
    g.log.write = log_write;
    g.status = 200;
    g.length = (int64_t)IMAGE_BYTES;
    fake_rtos_start(&g.clock);
    const fw_fetch_config_t cfg = {
        .clock = &g.clock.port,
        .net = &g.net,
        .log = &g.log,
        .owner_key = g.key,
        .ctx = &s_shown,
        .progress = show,
        .restart = restart,
        .task_stack_bytes = 8192u,
        .task_priority = 3,
        .task_core = 0,
    };
    fw_fetch_init(&cfg);
}

// To its end, which comes by `within_ms`.
static void fetch(uint64_t within_ms, fw_update_result_t expected)
{
    const firmware_offer_t offer = an_offer();
    const uint64_t until_ms = g.clock.now_ms + within_ms;
    HAC_CHECK(fw_fetch_begin(&offer));
    HAC_CHECK(g.claimed);
    HAC_CHECK(!fw_fetch_begin(&offer));
    fake_rtos_run_until(until_ms);
    HAC_CHECK(!fake_rtos_has_task());
    HAC_CHECK_EQ_INT(g.result, expected);
    HAC_CHECK(!g.claimed);
    HAC_CHECK_EQ_U64(g.clients, 0u);
    HAC_CHECK_EQ_U64(g.restarts, (expected == FW_UPDATE_RESULT_INSTALLED) ? 1u : 0u);
    HAC_CHECK_EQ_U64(g.installs, 1u);
    HAC_CHECK_EQ_U64(s_shown, 1u);
}

// --- the tests
// ------------------------------------------------------------------------------------

static void what_is_offered_is_fetched_and_the_board_restarts(void)
{
    fresh();
    fetch(1000u, FW_UPDATE_RESULT_INSTALLED);
    HAC_CHECK_EQ_U64(g.signatures, 1u);
    HAC_CHECK_EQ_U64(g.requests, 1u);
    uint32_t wrong = 0u;
    for (uint32_t i = 0u; i < IMAGE_BYTES; ++i) {
        wrong += (g.got[i] != byte_at(i)) ? 1u : 0u;
    }
    HAC_CHECK_EQ_U64(wrong, 0u);
    HAC_CHECK_EQ_U64(g.written_beside_the_network, 0u);
    HAC_CHECK_EQ_U64(g.errors, 0u);
    fake_rtos_stop();
}

// Every tenth of a slow one, for whoever looks at it; of a fast one no more than it has time for.
static void the_screen_says_how_far_it_is(void)
{
    fresh();
    g.piece_ms = 500u;
    g.drawing_ms = 600u;
    fetch(60000u, FW_UPDATE_RESULT_INSTALLED);
    HAC_CHECK_EQ_U64(g.steps, 9u);
    fake_rtos_stop();

    fresh();
    g.piece_ms = 60u;  // 5.4 s for all of it, and the drawing on top
    g.drawing_ms = 600u;
    fetch(10000u, FW_UPDATE_RESULT_INSTALLED);
    HAC_CHECK(g.steps >= 4u && g.steps <= 5u);
    HAC_CHECK(g.shortest_ms >= 1000u);
    fake_rtos_stop();

    fresh();  // in no time
    fetch(1000u, FW_UPDATE_RESULT_INSTALLED);
    HAC_CHECK_EQ_U64(g.steps, 0u);
    fake_rtos_stop();
}

static void what_the_owner_has_not_signed_is_not_asked_for(void)
{
    fresh();
    g.forged = true;
    fetch(1000u, FW_UPDATE_RESULT_REFUSED);
    HAC_CHECK_EQ_U64(g.requests, 0u);
    fake_rtos_stop();
}

static void it_waits_for_the_network_but_not_for_ever(void)
{
    fresh();
    g.up_at_ms = 7000u;
    fetch(8000u, FW_UPDATE_RESULT_INSTALLED);
    fake_rtos_stop();

    fresh();
    g.up_at_ms = UINT64_MAX;
    fetch(FW_FETCH_NETWORK_WAIT_MS + 1000u, FW_UPDATE_RESULT_FAILED);
    HAC_CHECK_EQ_INT(g.err, ESP_ERR_TIMEOUT);
    HAC_CHECK_EQ_U64(g.requests, 0u);
    HAC_CHECK(g.clock.now_ms >= FW_FETCH_NETWORK_WAIT_MS);
    fake_rtos_stop();
}

static void check_failure(esp_err_t err)
{
    fetch(FW_FETCH_SILENCE_MS + 2000u, FW_UPDATE_RESULT_FAILED);
    HAC_CHECK_EQ_INT(g.err, err);
    fake_rtos_stop();
}

static void a_server_without_the_image_is_a_failure(void)
{
    fresh();
    g.refuses = ESP_ERR_HTTP_CONNECT;
    check_failure(ESP_ERR_HTTP_CONNECT);

    fresh();
    g.length = ESP_FAIL;
    check_failure(ESP_ERR_TIMEOUT);

    fresh();
    g.status = 404;
    check_failure(ESP_ERR_NOT_FOUND);
    HAC_CHECK_EQ_U64(g.errors, 1u);

    // Of another length, or of none that it says.
    fresh();
    g.length = (int64_t)IMAGE_BYTES + 1;
    check_failure(ESP_ERR_INVALID_SIZE);
    HAC_CHECK_EQ_U64(g.errors, 1u);
    fresh();
    g.length = 0;
    check_failure(ESP_ERR_INVALID_SIZE);

    fresh();
    g.no_client = true;
    check_failure(ESP_ERR_NO_MEM);
}

static void a_server_that_breaks_off_is_a_failure(void)
{
    fresh();
    g.breaks_at = 5000u;
    check_failure(ESP_ERR_INVALID_SIZE);
    // Its silence is waited for once, wherever in the image it begins.
    fresh();
    g.silent_at = 5000u;
    check_failure(ESP_ERR_INVALID_SIZE);
    fresh();
    g.silent_at = CHUNK_BYTES;
    check_failure(ESP_ERR_TIMEOUT);
}

// Never silent for long, and never done: the whole has its limit too.
static void a_server_that_takes_too_long_is_given_up_on(void)
{
    fresh();
    g.piece_ms = 2000u;  // three minutes for all of it
    fetch(FW_FETCH_LONGEST_MS + 10000u, FW_UPDATE_RESULT_FAILED);
    HAC_CHECK_EQ_INT(g.err, ESP_ERR_TIMEOUT);
    fake_rtos_stop();
}

static void after_a_failure_it_can_be_tried_again(void)
{
    fresh();
    g.status = 503;
    fetch(1000u, FW_UPDATE_RESULT_FAILED);
    g.status = 200;
    g.installs = 0u;
    g.signatures = 0u;
    s_shown = 0u;
    g.piece_ms = 500u;
    fetch(60000u, FW_UPDATE_RESULT_INSTALLED);
    HAC_CHECK_EQ_U64(g.steps, 9u);
    fake_rtos_stop();

    // Broken off half way, and said from the beginning again.
    fresh();
    g.piece_ms = 500u;
    g.breaks_at = IMAGE_BYTES / 2u;
    fetch(60000u, FW_UPDATE_RESULT_FAILED);
    HAC_CHECK_EQ_U64(g.steps, 4u);
    g.breaks_at = 0u;
    g.served = 0u;
    g.installs = 0u;
    g.signatures = 0u;
    g.shown_bytes = 0u;
    g.steps = 0u;
    s_shown = 0u;
    fetch(60000u, FW_UPDATE_RESULT_INSTALLED);
    HAC_CHECK_EQ_U64(g.steps, 9u);
    fake_rtos_stop();
}

static void without_memory_nothing_begins(void)
{
    fresh();
    const firmware_offer_t offer = an_offer();
    fake_rtos_set_memory(false);
    HAC_CHECK(!fw_fetch_begin(&offer));
    HAC_CHECK(!g.claimed);
    HAC_CHECK_EQ_U64(g.errors, 1u);
    fake_rtos_set_memory(true);
    fetch(1000u, FW_UPDATE_RESULT_INSTALLED);
    fake_rtos_stop();
}

// The image's own, which is large, once the task is there.
static void without_room_for_the_image_it_fails(void)
{
    fresh();
    const firmware_offer_t offer = an_offer();
    HAC_CHECK(fw_fetch_begin(&offer));
    fake_rtos_set_memory(false);
    fake_rtos_run_until(1000u);
    fake_rtos_set_memory(true);
    HAC_CHECK_EQ_INT(g.result, FW_UPDATE_RESULT_FAILED);
    HAC_CHECK_EQ_INT(g.err, ESP_ERR_NO_MEM);
    HAC_CHECK_EQ_U64(g.requests, 0u);
    HAC_CHECK(!g.claimed);
    fake_rtos_stop();
}

int main(void)
{
    HAC_RUN(what_is_offered_is_fetched_and_the_board_restarts);
    HAC_RUN(the_screen_says_how_far_it_is);
    HAC_RUN(what_the_owner_has_not_signed_is_not_asked_for);
    HAC_RUN(it_waits_for_the_network_but_not_for_ever);
    HAC_RUN(a_server_without_the_image_is_a_failure);
    HAC_RUN(a_server_that_breaks_off_is_a_failure);
    HAC_RUN(a_server_that_takes_too_long_is_given_up_on);
    HAC_RUN(after_a_failure_it_can_be_tried_again);
    HAC_RUN(without_memory_nothing_begins);
    HAC_RUN(without_room_for_the_image_it_fails);
    return hac_test_summary();
}
