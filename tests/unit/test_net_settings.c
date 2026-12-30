// SPDX-License-Identifier: Apache-2.0
//
// platform/esp32_t5s3/net_settings.c, compiled on the host from where the firmware compiles
// it: what may be kept, what comes back from the storage, and what is taken for none.

#include "net_settings.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "adp_storage_host.h"
#include "hac_test.h"

// What a board in use holds, byte for byte: these never change.
#define WIFI_KEY "net_wifi"
#define WIFI_BYTES 98u
#define WIFI_PASSWORD_AT 33u
#define MQTT_KEY "net_mqtt"
#define MQTT_BYTES 208u
#define MQTT_USER_AT 78u
#define MQTT_PASSWORD_AT 143u

static adp_storage_host_t g_storage;
static net_settings_wifi_t g_wifi;
static net_settings_mqtt_t g_mqtt;

static port_storage_t *empty_storage(void)
{
    HAC_CHECK_EQ_INT(adp_storage_host_init(&g_storage, NULL), HAL_OK);
    return adp_storage_host_port(&g_storage);
}

static bool all_zero(const void *data, size_t size)
{
    const uint8_t *p = data;
    for (size_t i = 0u; i < size; ++i) {
        if (p[i] != 0u) {
            return false;
        }
    }
    return true;
}

// `n` letters, from a buffer that is written over by the next call.
static const char *letters(size_t n)
{
    static char text[100];
    memset(text, 'a', n);
    text[n] = '\0';
    return text;
}

static void nothing_kept_is_no_network(void)
{
    port_storage_t *storage = empty_storage();
    HAC_CHECK_EQ_INT(net_settings_load_wifi(storage, &g_wifi), HAL_ERR_NOT_FOUND);
    HAC_CHECK(all_zero(&g_wifi, sizeof(g_wifi)));
    HAC_CHECK_EQ_INT(net_settings_load_mqtt(storage, &g_mqtt), HAL_ERR_NOT_FOUND);
    HAC_CHECK(all_zero(&g_mqtt, sizeof(g_mqtt)));
}

static void what_is_kept_comes_back(void)
{
    port_storage_t *storage = empty_storage();
    HAC_CHECK(net_settings_make_wifi(&g_wifi, "My Home", "12345678") == NULL);
    HAC_CHECK_EQ_INT(net_settings_keep_wifi(storage, &g_wifi), HAL_OK);
    HAC_CHECK(net_settings_make_mqtt(&g_mqtt, "mqtt://broker.lan:1884", "board", "s \"'\\ t") ==
              NULL);
    HAC_CHECK_EQ_INT(net_settings_keep_mqtt(storage, &g_mqtt), HAL_OK);

    net_settings_wifi_t wifi;
    HAC_CHECK_EQ_INT(net_settings_load_wifi(storage, &wifi), HAL_OK);
    HAC_CHECK(strcmp(wifi.ssid, "My Home") == 0);
    HAC_CHECK(strcmp(wifi.password, "12345678") == 0);
    net_settings_mqtt_t mqtt;
    HAC_CHECK_EQ_INT(net_settings_load_mqtt(storage, &mqtt), HAL_OK);
    HAC_CHECK(strcmp(mqtt.uri, "mqtt://broker.lan:1884") == 0);
    HAC_CHECK(strcmp(mqtt.username, "board") == 0);
    HAC_CHECK(strcmp(mqtt.password, "s \"'\\ t") == 0);
}

// An open network, a broker without a user.
static void a_password_is_not_a_must(void)
{
    port_storage_t *storage = empty_storage();
    HAC_CHECK(net_settings_make_wifi(&g_wifi, "cafe", "") == NULL);
    HAC_CHECK_EQ_INT(net_settings_keep_wifi(storage, &g_wifi), HAL_OK);
    HAC_CHECK_EQ_INT(net_settings_load_wifi(storage, &g_wifi), HAL_OK);
    HAC_CHECK(strcmp(g_wifi.ssid, "cafe") == 0 && g_wifi.password[0] == '\0');
    HAC_CHECK(net_settings_make_mqtt(&g_mqtt, "mqtt://h", NULL, NULL) == NULL);
    HAC_CHECK_EQ_INT(net_settings_keep_mqtt(storage, &g_mqtt), HAL_OK);
    HAC_CHECK_EQ_INT(net_settings_load_mqtt(storage, &g_mqtt), HAL_OK);
    HAC_CHECK(strcmp(g_mqtt.uri, "mqtt://h") == 0 && g_mqtt.username[0] == '\0');
}

static void the_longest_of_each_fits(void)
{
    port_storage_t *storage = empty_storage();
    char ssid[PORT_NET_SSID_MAX + 1u] = "";
    memcpy(ssid, letters(PORT_NET_SSID_MAX), sizeof(ssid));
    HAC_CHECK(net_settings_make_wifi(&g_wifi, ssid, letters(ADP_NET_PASSWORD_MAX)) == NULL);
    HAC_CHECK_EQ_INT(net_settings_keep_wifi(storage, &g_wifi), HAL_OK);
    HAC_CHECK_EQ_INT(net_settings_load_wifi(storage, &g_wifi), HAL_OK);
    HAC_CHECK_EQ_U64(strlen(g_wifi.ssid), PORT_NET_SSID_MAX);
    HAC_CHECK_EQ_U64(strlen(g_wifi.password), ADP_NET_PASSWORD_MAX);

    char uri[NET_SETTINGS_URI_MAX + 1u] = "mqtt://";
    strcat(uri, letters(ADP_MQTT_HOST_MAX));
    strcat(uri, ":65535");
    HAC_CHECK_EQ_U64(strlen(uri), NET_SETTINGS_URI_MAX);
    char user[NET_SETTINGS_BROKER_USER_MAX + 1u] = "";
    memcpy(user, letters(NET_SETTINGS_BROKER_USER_MAX), sizeof(user));
    HAC_CHECK(net_settings_make_mqtt(&g_mqtt, uri, user,
                                     letters(NET_SETTINGS_BROKER_PASSWORD_MAX)) == NULL);
    HAC_CHECK_EQ_INT(net_settings_keep_mqtt(storage, &g_mqtt), HAL_OK);
    HAC_CHECK_EQ_INT(net_settings_load_mqtt(storage, &g_mqtt), HAL_OK);
    HAC_CHECK(strcmp(g_mqtt.uri, uri) == 0);
    HAC_CHECK_EQ_U64(strlen(g_mqtt.username), NET_SETTINGS_BROKER_USER_MAX);
    HAC_CHECK_EQ_U64(strlen(g_mqtt.password), NET_SETTINGS_BROKER_PASSWORD_MAX);
}

static void a_brokers_address_is_said_without_its_scheme(void)
{
    HAC_CHECK(net_settings_make_mqtt(&g_mqtt, "mqtt://192.168.1.10:1884", "u", "p") == NULL);
    HAC_CHECK(strcmp(net_settings_broker_address(&g_mqtt), "192.168.1.10:1884") == 0);
    const net_settings_mqtt_t none = {.uri = ""};
    HAC_CHECK(strcmp(net_settings_broker_address(&none), "") == 0);
}

static void what_cannot_be_used_is_not_made(void)
{
    HAC_CHECK(net_settings_make_wifi(&g_wifi, "", "12345678") != NULL);
    HAC_CHECK(net_settings_make_wifi(&g_wifi, "net", "1234567") != NULL);
    HAC_CHECK(all_zero(&g_wifi, sizeof(g_wifi)));
    HAC_CHECK(net_settings_make_mqtt(&g_mqtt, "broker.lan", "u", "p") != NULL);
    HAC_CHECK(all_zero(&g_mqtt, sizeof(g_mqtt)));
    HAC_CHECK(net_settings_make_mqtt(&g_mqtt, "mqtt://h", "", "p") != NULL);
    HAC_CHECK(all_zero(&g_mqtt, sizeof(g_mqtt)));
    HAC_CHECK(net_settings_make_mqtt(&g_mqtt, "mqtt://h",
                                     letters(NET_SETTINGS_BROKER_USER_MAX + 1u), "p") != NULL);
    HAC_CHECK(all_zero(&g_mqtt, sizeof(g_mqtt)));
    HAC_CHECK(net_settings_make_mqtt(&g_mqtt, "mqtt://h", "u",
                                     letters(NET_SETTINGS_BROKER_PASSWORD_MAX + 1u)) != NULL);
    HAC_CHECK(all_zero(&g_mqtt, sizeof(g_mqtt)));  // the user's name with it
}

// Kept as none, with the other one left as it is.
static void a_network_can_be_forgotten(void)
{
    port_storage_t *storage = empty_storage();
    HAC_CHECK(net_settings_make_wifi(&g_wifi, "net", "12345678") == NULL);
    HAC_CHECK_EQ_INT(net_settings_keep_wifi(storage, &g_wifi), HAL_OK);
    HAC_CHECK(net_settings_make_mqtt(&g_mqtt, "mqtt://h", "u", "p") == NULL);
    HAC_CHECK_EQ_INT(net_settings_keep_mqtt(storage, &g_mqtt), HAL_OK);

    const net_settings_wifi_t no_network = {.ssid = ""};
    HAC_CHECK_EQ_INT(net_settings_keep_wifi(storage, &no_network), HAL_OK);
    HAC_CHECK_EQ_INT(net_settings_load_wifi(storage, &g_wifi), HAL_ERR_NOT_FOUND);
    HAC_CHECK(all_zero(&g_wifi, sizeof(g_wifi)));
    HAC_CHECK_EQ_INT(net_settings_load_mqtt(storage, &g_mqtt), HAL_OK);

    const net_settings_mqtt_t no_broker = {.uri = ""};
    HAC_CHECK_EQ_INT(net_settings_keep_mqtt(storage, &no_broker), HAL_OK);
    HAC_CHECK_EQ_INT(net_settings_load_mqtt(storage, &g_mqtt), HAL_ERR_NOT_FOUND);
}

static void the_bytes_are_those_of_the_boards_in_use(void)
{
    port_storage_t *storage = empty_storage();
    uint8_t wifi[WIFI_BYTES] = {0};
    memcpy(wifi, "net", 3u);
    memcpy(wifi + WIFI_PASSWORD_AT, "12345678", 8u);
    HAC_CHECK_EQ_INT(storage->kv_set(storage, WIFI_KEY, wifi, sizeof(wifi)), HAL_OK);
    HAC_CHECK_EQ_INT(net_settings_load_wifi(storage, &g_wifi), HAL_OK);
    HAC_CHECK(strcmp(g_wifi.ssid, "net") == 0 && strcmp(g_wifi.password, "12345678") == 0);

    uint8_t mqtt[MQTT_BYTES] = {0};
    memcpy(mqtt, "mqtt://h", 8u);
    memcpy(mqtt + MQTT_USER_AT, "u", 1u);
    memcpy(mqtt + MQTT_PASSWORD_AT, "p", 1u);
    HAC_CHECK_EQ_INT(storage->kv_set(storage, MQTT_KEY, mqtt, sizeof(mqtt)), HAL_OK);
    HAC_CHECK_EQ_INT(net_settings_load_mqtt(storage, &g_mqtt), HAL_OK);
    HAC_CHECK(strcmp(g_mqtt.uri, "mqtt://h") == 0 && strcmp(g_mqtt.username, "u") == 0 &&
              strcmp(g_mqtt.password, "p") == 0);
}

// Each field without its end, and one with an end that no adapter would take.
static void what_is_spoilt_is_refused_and_not_shown(void)
{
    port_storage_t *storage = empty_storage();
    static const size_t k_wifi_fields[][2] = {{0u, WIFI_PASSWORD_AT},
                                              {WIFI_PASSWORD_AT, WIFI_BYTES}};
    for (size_t i = 0u; i < 2u; ++i) {
        uint8_t wifi[WIFI_BYTES] = {0};
        memcpy(wifi, "net", 3u);
        memset(wifi + k_wifi_fields[i][0], 'x', k_wifi_fields[i][1] - k_wifi_fields[i][0]);
        HAC_CHECK_EQ_INT(storage->kv_set(storage, WIFI_KEY, wifi, sizeof(wifi)), HAL_OK);
        HAC_CHECK_EQ_INT(net_settings_load_wifi(storage, &g_wifi), HAL_ERR_INVALID_ARG);
        HAC_CHECK(all_zero(&g_wifi, sizeof(g_wifi)));
    }
    static const size_t k_mqtt_fields[][2] = {
        {0u, MQTT_USER_AT}, {MQTT_USER_AT, MQTT_PASSWORD_AT}, {MQTT_PASSWORD_AT, MQTT_BYTES}};
    for (size_t i = 0u; i < 3u; ++i) {
        uint8_t mqtt[MQTT_BYTES] = {0};
        memcpy(mqtt, "mqtt://h", 8u);
        memcpy(mqtt + MQTT_USER_AT, "u", 1u);
        memset(mqtt + k_mqtt_fields[i][0], 'x', k_mqtt_fields[i][1] - k_mqtt_fields[i][0]);
        HAC_CHECK_EQ_INT(storage->kv_set(storage, MQTT_KEY, mqtt, sizeof(mqtt)), HAL_OK);
        HAC_CHECK_EQ_INT(net_settings_load_mqtt(storage, &g_mqtt), HAL_ERR_INVALID_ARG);
        HAC_CHECK(all_zero(&g_mqtt, sizeof(g_mqtt)));
    }
    uint8_t short_password[WIFI_BYTES] = {0};
    memcpy(short_password, "net", 3u);
    memcpy(short_password + WIFI_PASSWORD_AT, "1234567", 7u);
    HAC_CHECK_EQ_INT(storage->kv_set(storage, WIFI_KEY, short_password, sizeof(short_password)),
                     HAL_OK);
    HAC_CHECK_EQ_INT(net_settings_load_wifi(storage, &g_wifi), HAL_ERR_INVALID_ARG);
    uint8_t no_scheme[MQTT_BYTES] = {0};
    memcpy(no_scheme, "h", 1u);
    HAC_CHECK_EQ_INT(storage->kv_set(storage, MQTT_KEY, no_scheme, sizeof(no_scheme)), HAL_OK);
    HAC_CHECK_EQ_INT(net_settings_load_mqtt(storage, &g_mqtt), HAL_ERR_INVALID_ARG);
}

static hal_status_t unreadable(port_storage_t *self, const char *key, void *data, size_t size)
{
    (void)self;
    (void)key;
    memset(data, 'x', size);
    return HAL_ERR_IO;
}

static void a_storage_that_cannot_be_read_is_told_from_none(void)
{
    port_storage_t broken = {.kv_get = unreadable};
    HAC_CHECK_EQ_INT(net_settings_load_wifi(&broken, &g_wifi), HAL_ERR_IO);
    HAC_CHECK(all_zero(&g_wifi, sizeof(g_wifi)));
    HAC_CHECK_EQ_INT(net_settings_load_mqtt(&broken, &g_mqtt), HAL_ERR_IO);
    HAC_CHECK(all_zero(&g_mqtt, sizeof(g_mqtt)));
}

int main(void)
{
    HAC_RUN(nothing_kept_is_no_network);
    HAC_RUN(what_is_kept_comes_back);
    HAC_RUN(a_password_is_not_a_must);
    HAC_RUN(the_longest_of_each_fits);
    HAC_RUN(a_brokers_address_is_said_without_its_scheme);
    HAC_RUN(what_cannot_be_used_is_not_made);
    HAC_RUN(a_network_can_be_forgotten);
    HAC_RUN(the_bytes_are_those_of_the_boards_in_use);
    HAC_RUN(what_is_spoilt_is_refused_and_not_shown);
    HAC_RUN(a_storage_that_cannot_be_read_is_told_from_none);
    return hac_test_summary();
}
