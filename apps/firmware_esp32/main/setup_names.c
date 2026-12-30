// SPDX-License-Identifier: Apache-2.0

#include "setup_names.h"

#include <stddef.h>
#include <string.h>

#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_netif.h"
#include "lwip/err.h"
#include "lwip/ip_addr.h"
#include "lwip/pbuf.h"
#include "lwip/udp.h"

// DATASHEET (RFC 1035, 4.2): where names are asked for.
#define DNS_PORT 53u

// lwIP's task's alone while it is there. Questions are short: one that is not is cut, and then gets
// no answer.
typedef struct {
    struct udp_pcb *pcb;
    uint8_t address[SETUP_DNS_ADDRESS_LEN];
    uint8_t query[SETUP_DNS_MESSAGE_MAX];
    uint8_t answer[SETUP_DNS_MESSAGE_MAX];
} names_t;

static names_t *s_names;  // whoever starts and stops them

static void on_query(void *arg, struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *from,
                     u16_t port)
{
    names_t *n = arg;
    const size_t len = pbuf_copy_partial(p, n->query, sizeof(n->query), 0u);
    (void)pbuf_free(p);
    const size_t answer_len =
        setup_dns_answer(n->query, len, n->address, n->answer, sizeof(n->answer));
    if (answer_len == 0u) {
        return;
    }
    struct pbuf *out = pbuf_alloc(PBUF_TRANSPORT, (u16_t)answer_len, PBUF_RAM);
    if (out == NULL) {
        return;  // it will ask again
    }
    (void)pbuf_take(out, n->answer, (u16_t)answer_len);
    (void)udp_sendto(pcb, out, from, port);
    (void)pbuf_free(out);
}

// On lwIP's task, as what follows.
static esp_err_t start(void *ctx)
{
    names_t *n = ctx;
    n->pcb = udp_new();
    if (n->pcb == NULL) {
        return ESP_ERR_NO_MEM;
    }
    if (udp_bind(n->pcb, IP4_ADDR_ANY, DNS_PORT) != ERR_OK) {
        udp_remove(n->pcb);
        return ESP_FAIL;
    }
    udp_recv(n->pcb, on_query, n);
    return ESP_OK;
}

static esp_err_t stop(void *ctx)
{
    names_t *n = ctx;
    udp_remove(n->pcb);
    return ESP_OK;
}

hal_status_t setup_names_start(const uint8_t address[SETUP_DNS_ADDRESS_LEN])
{
    if (s_names != NULL) {
        return HAL_ERR_BUSY;
    }
    names_t *n = heap_caps_malloc(sizeof(*n), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (n == NULL) {
        return HAL_ERR_NO_MEM;
    }
    memcpy(n->address, address, sizeof(n->address));
    const esp_err_t err = esp_netif_tcpip_exec(start, n);
    if (err != ESP_OK) {
        heap_caps_free(n);
        return (err == ESP_ERR_NO_MEM) ? HAL_ERR_NO_MEM : HAL_ERR_IO;
    }
    s_names = n;
    return HAL_OK;
}

void setup_names_stop(void)
{
    names_t *n = s_names;
    if (n != NULL) {
        s_names = NULL;
        (void)esp_netif_tcpip_exec(stop, n);
        heap_caps_free(n);
    }
}
