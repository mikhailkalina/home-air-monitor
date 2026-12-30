// SPDX-License-Identifier: Apache-2.0
//
// apps/firmware_esp32/main/setup_server.c over a stand-in for ESP-IDF's server, which is here: the
// test is the phone, and answers for the event loop, which keeps what is asked. What the page looks
// like is test_setup_form.c's, what may be typed test_setup_request.c's.

#include "setup_server.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "config/look.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "fake_clock.h"
#include "fake_rtos.h"
#include "hac_test.h"
#include "net_settings_writer.h"
#include "ui/language.h"

#define HOME "http://192.168.4.1/"
#define GOOD "ssid=Home&password=house-password&broker=h&user=u&broker_password=broker-secret"

static fake_clock_t g_clock;

// --- ESP-IDF's server --------------------------------------------------------------

#define HANDLERS_MAX 4u

static struct {
    bool runs;
    esp_err_t start_answer;
    unsigned handlers_until_refusal;
    httpd_config_t config;
    httpd_uri_t handlers[HANDLERS_MAX];
    size_t handler_count;
    unsigned stops;
    // The request.
    const char *body;
    size_t taken;
    size_t at_a_time;   // what one receive gives
    size_t goes_after;  // the phone says no more after so much
    // The answer.
    char status[32];
    char location[64];
    char page[SETUP_FORM_PAGE_MAX];
    int error;
} g_http;

esp_err_t httpd_start(httpd_handle_t *handle, const httpd_config_t *config)
{
    if (g_http.start_answer != ESP_OK) {
        return g_http.start_answer;
    }
    HAC_CHECK(!g_http.runs);
    g_http.runs = true;
    g_http.config = *config;
    g_http.handler_count = 0u;
    *handle = &g_http;
    return ESP_OK;
}

esp_err_t httpd_stop(httpd_handle_t handle)
{
    HAC_CHECK(handle == &g_http && g_http.runs);
    g_http.runs = false;
    g_http.stops++;
    return ESP_OK;
}

esp_err_t httpd_register_uri_handler(httpd_handle_t handle, const httpd_uri_t *uri_handler)
{
    HAC_CHECK(handle == &g_http);
    if (g_http.handler_count >= g_http.handlers_until_refusal) {
        return ESP_ERR_NO_MEM;
    }
    g_http.handlers[g_http.handler_count++] = *uri_handler;
    return ESP_OK;
}

bool httpd_uri_match_wildcard(const char *uri_template, const char *uri, size_t len)
{
    const size_t n = strlen(uri_template);
    if (n > 0u && uri_template[n - 1u] == '*') {
        return len >= n - 1u && strncmp(uri_template, uri, n - 1u) == 0;
    }
    return n == len && strncmp(uri_template, uri, n) == 0;
}

int httpd_req_recv(httpd_req_t *req, char *buf, size_t buf_len)
{
    size_t n = req->content_len - g_http.taken;
    n = (n < buf_len) ? n : buf_len;
    n = (n < g_http.at_a_time) ? n : g_http.at_a_time;
    if (g_http.taken + n > g_http.goes_after) {
        return HTTPD_SOCK_ERR_TIMEOUT;
    }
    memcpy(buf, g_http.body + g_http.taken, n);
    g_http.taken += n;
    return (int)n;
}

esp_err_t httpd_resp_set_type(httpd_req_t *req, const char *type)
{
    (void)req;
    HAC_CHECK(strcmp(type, "text/html; charset=utf-8") == 0);
    return ESP_OK;
}

esp_err_t httpd_resp_set_hdr(httpd_req_t *req, const char *field, const char *value)
{
    (void)req;
    if (strcmp(field, "Location") == 0) {
        strcpy(g_http.location, value);
    } else {
        HAC_CHECK(strcmp(field, "Cache-Control") == 0 && strcmp(value, "no-store") == 0);
    }
    return ESP_OK;
}

esp_err_t httpd_resp_set_status(httpd_req_t *req, const char *status)
{
    (void)req;
    strcpy(g_http.status, status);
    return ESP_OK;
}

esp_err_t httpd_resp_send(httpd_req_t *req, const char *buf, ssize_t buf_len)
{
    (void)req;
    const size_t len = (buf_len == HTTPD_RESP_USE_STRLEN) ? strlen(buf) : (size_t)buf_len;
    HAC_CHECK(len > 0u && len < sizeof(g_http.page));
    memcpy(g_http.page, buf, len);
    g_http.page[len] = '\0';
    return ESP_OK;
}

esp_err_t httpd_resp_send_err(httpd_req_t *req, httpd_err_code_t error, const char *msg)
{
    (void)req;
    (void)msg;
    g_http.error = (int)error;
    return ESP_OK;
}

// --- the event loop, and what follows ------------------------------------------------

static hal_status_t g_wifi_answer;
static hal_status_t g_mqtt_answer;
static net_settings_wifi_t g_wifi;
static net_settings_mqtt_t g_mqtt;
static unsigned g_wifi_kept;
static unsigned g_mqtt_kept;
static unsigned g_told;
static char g_page_when_told[SETUP_FORM_PAGE_MAX];

hal_status_t net_settings_writer_wifi(const net_settings_wifi_t *wifi, uint32_t timeout_ms)
{
    HAC_CHECK_EQ_U64(timeout_ms, NET_SETTINGS_WRITER_PATIENCE_MS);
    g_wifi = *wifi;
    g_wifi_kept++;
    return g_wifi_answer;
}

hal_status_t net_settings_writer_mqtt(const net_settings_mqtt_t *mqtt, uint32_t timeout_ms)
{
    HAC_CHECK_EQ_U64(timeout_ms, NET_SETTINGS_WRITER_PATIENCE_MS);
    g_mqtt = *mqtt;
    g_mqtt_kept++;
    return g_mqtt_answer;
}

static void on_kept(void *ctx)
{
    HAC_CHECK(ctx == &g_told);
    g_told++;
    strcpy(g_page_when_told, g_http.page);
}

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
            strcat(g_said, fields[i].v.str);
        }
    }
}

static const port_log_t LOG = {.write = log_write};

// --- the phone -----------------------------------------------------------------------

static hal_status_t start_with(const setup_settings_t *kept)
{
    static const uint8_t address[] = {192u, 168u, 4u, 1u};
    const look_t look = look_default();
    const setup_server_config_t cfg = {
        .log = &LOG,
        .language = language_of(&look),
        .device = "HomeAir-5CF8",
        .address = address,
        .kept = kept,
        .on_kept = on_kept,
        .ctx = &g_told,
    };
    return setup_server_start(&cfg);
}

static void begin(void)
{
    fake_clock_init(&g_clock);
    fake_rtos_start(&g_clock);
    memset(&g_http, 0, sizeof(g_http));
    g_http.handlers_until_refusal = HANDLERS_MAX;
    g_wifi_answer = HAL_OK;
    g_mqtt_answer = HAL_OK;
    g_wifi_kept = 0u;
    g_mqtt_kept = 0u;
    g_told = 0u;
    g_said[0] = '\0';
}

static void start(void)
{
    begin();
    static setup_settings_t kept;
    memset(&kept, 0, sizeof(kept));
    HAC_CHECK(net_settings_make_wifi(&kept.wifi, "Old", "old-password") == NULL);
    HAC_CHECK_EQ_INT(start_with(&kept), HAL_OK);
    memset(&kept, 0xEE, sizeof(kept));  // copied
}

static void stop(void)
{
    setup_server_stop();
    HAC_CHECK(!g_http.runs);
    fake_rtos_stop();
}

static esp_err_t request(httpd_method_t method, const char *uri, const char *body, size_t len)
{
    g_http.body = body;
    g_http.taken = 0u;
    g_http.at_a_time = 7u;
    g_http.status[0] = '\0';
    g_http.location[0] = '\0';
    g_http.page[0] = '\0';
    g_http.error = 0;
    for (size_t i = 0u; i < g_http.handler_count; ++i) {
        const httpd_uri_t *h = &g_http.handlers[i];
        if (h->method == method && g_http.config.uri_match_fn(h->uri, uri, strlen(uri))) {
            httpd_req_t req = {
                .method = (int)method, .uri = uri, .content_len = len, .user_ctx = h->user_ctx};
            return h->handler(&req);
        }
    }
    HAC_CHECK(false);  // nobody answers
    return ESP_FAIL;
}

static void get(const char *uri)
{
    HAC_CHECK_EQ_INT(request(HTTP_GET, uri, "", 0u), ESP_OK);
}

static esp_err_t post(const char *body)
{
    g_http.goes_after = SIZE_MAX;
    return request(HTTP_POST, "/", body, strlen(body));
}

static bool shows(const char *text)
{
    return strstr(g_http.page, text) != NULL;
}

static void the_page_has_what_is_kept_and_no_password(void)
{
    start();
    get("/");
    HAC_CHECK(g_http.status[0] == '\0');  // 200
    HAC_CHECK(shows("<form") && shows("HomeAir-5CF8") && shows("value=\"Old\""));
    HAC_CHECK(!shows("old-password"));
    HAC_CHECK(strstr(g_said, "a phone asked for the page") != NULL);
    HAC_CHECK((g_http.config.task_caps & MALLOC_CAP_SPIRAM) != 0u);
    stop();
}

// What phones look for to find out whether a network leads anywhere.
static void every_other_address_leads_to_the_page(void)
{
    static const char *const k_probes[] = {"/generate_204", "/hotspot-detect.html",
                                           "/connecttest.txt", "/?x", "/favicon.ico"};
    start();
    for (size_t i = 0u; i < sizeof(k_probes) / sizeof(k_probes[0]); ++i) {
        get(k_probes[i]);
        HAC_CHECK(strcmp(g_http.status, "302 Found") == 0);
        HAC_CHECK(strcmp(g_http.location, HOME) == 0);
        HAC_CHECK(g_http.page[0] != '\0');  // iOS wants a body
    }
    stop();
}

static void what_comes_is_kept_and_said_so(void)
{
    start();
    HAC_CHECK_EQ_INT(post(GOOD), ESP_OK);
    HAC_CHECK(strcmp(g_wifi.ssid, "Home") == 0 && strcmp(g_wifi.password, "house-password") == 0);
    HAC_CHECK(strcmp(g_mqtt.uri, "mqtt://h") == 0 && strcmp(g_mqtt.password, "broker-secret") == 0);
    HAC_CHECK_EQ_U64(g_told, 1u);
    HAC_CHECK(strstr(g_page_when_told, "Saved.") != NULL);  // the phone has it by then
    HAC_CHECK(!shows("<form"));

    // Nothing is asked twice, by whichever way it is come back to.
    get("/");
    HAC_CHECK(shows("Saved.") && !shows("<form"));
    HAC_CHECK_EQ_INT(post(GOOD), ESP_OK);
    HAC_CHECK(shows("Saved."));
    HAC_CHECK_EQ_U64(g_wifi_kept, 1u);
    HAC_CHECK_EQ_U64(g_told, 1u);
    HAC_CHECK(strstr(g_said, "house-password") == NULL && strstr(g_said, "broker-secret") == NULL);
    stop();
}

static void what_is_wrong_is_asked_again(void)
{
    start();
    HAC_CHECK_EQ_INT(post("ssid=Home&password=short&broker=h"), ESP_OK);
    HAC_CHECK(shows("<form") && shows("value=\"Home\"") && shows("class=\"fault\""));
    HAC_CHECK(!shows("short"));
    HAC_CHECK_EQ_U64(g_wifi_kept + g_mqtt_kept + g_told, 0u);
    get("/");  // from the beginning
    HAC_CHECK(shows("value=\"Old\"") && !shows("class=\"fault\""));
    stop();
}

static void what_the_flash_refuses_is_said(void)
{
    for (unsigned second = 0u; second < 2u; ++second) {
        start();
        *(second == 0u ? &g_wifi_answer : &g_mqtt_answer) = HAL_ERR_TIMEOUT;
        HAC_CHECK_EQ_INT(post(GOOD), ESP_OK);
        HAC_CHECK(shows("could not be saved") && shows("<form"));
        HAC_CHECK_EQ_U64(g_mqtt_kept, second);
        HAC_CHECK_EQ_U64(g_told, 0u);
        g_wifi_answer = HAL_OK;
        g_mqtt_answer = HAL_OK;
        HAC_CHECK_EQ_INT(post(GOOD), ESP_OK);  // and again
        HAC_CHECK(shows("Saved."));
        HAC_CHECK_EQ_U64(g_told, 1u);
        stop();
    }
}

static void a_body_that_is_too_long_or_stops_is_not_read(void)
{
    start();
    HAC_CHECK_EQ_INT(request(HTTP_POST, "/", "", SETUP_REQUEST_BODY_MAX + 1u), ESP_FAIL);
    HAC_CHECK_EQ_INT(g_http.error, HTTPD_413_CONTENT_TOO_LARGE);
    HAC_CHECK_EQ_U64(g_http.taken, 0u);

    g_http.goes_after = 20u;
    HAC_CHECK_EQ_INT(request(HTTP_POST, "/", GOOD, strlen(GOOD)), ESP_FAIL);
    HAC_CHECK_EQ_INT(g_http.error, HTTPD_408_REQ_TIMEOUT);
    HAC_CHECK_EQ_U64(g_wifi_kept, 0u);
    HAC_CHECK(g_http.page[0] == '\0');
    stop();
}

static void there_is_one_at_a_time(void)
{
    start();
    const setup_settings_t none = {.wifi = {.ssid = ""}};
    HAC_CHECK_EQ_INT(start_with(&none), HAL_ERR_BUSY);
    get("/");
    HAC_CHECK(shows("value=\"Old\""));
    setup_server_stop();
    setup_server_stop();  // none: nothing
    HAC_CHECK_EQ_U64(g_http.stops, 1u);
    HAC_CHECK_EQ_INT(start_with(&none), HAL_OK);
    get("/");
    HAC_CHECK(shows("<form") && !shows("value=\"Old\""));
    stop();
}

static void one_that_does_not_start_leaves_nothing(void)
{
    begin();
    const setup_settings_t none = {.wifi = {.ssid = ""}};
    fake_rtos_set_memory(false);
    HAC_CHECK_EQ_INT(start_with(&none), HAL_ERR_NO_MEM);
    fake_rtos_set_memory(true);
    g_http.start_answer = ESP_FAIL;
    HAC_CHECK_EQ_INT(start_with(&none), HAL_ERR_IO);
    g_http.start_answer = ESP_OK;
    for (unsigned n = 0u; n < 2u; ++n) {
        g_http.handlers_until_refusal = n;
        HAC_CHECK_EQ_INT(start_with(&none), HAL_ERR_IO);
        HAC_CHECK(!g_http.runs);
    }
    g_http.handlers_until_refusal = HANDLERS_MAX;
    HAC_CHECK_EQ_INT(start_with(&none), HAL_OK);
    stop();
}

int main(void)
{
    HAC_RUN(the_page_has_what_is_kept_and_no_password);
    HAC_RUN(every_other_address_leads_to_the_page);
    HAC_RUN(what_comes_is_kept_and_said_so);
    HAC_RUN(what_is_wrong_is_asked_again);
    HAC_RUN(what_the_flash_refuses_is_said);
    HAC_RUN(a_body_that_is_too_long_or_stops_is_not_read);
    HAC_RUN(there_is_one_at_a_time);
    HAC_RUN(one_that_does_not_start_leaves_nothing);
    return hac_test_summary();
}
