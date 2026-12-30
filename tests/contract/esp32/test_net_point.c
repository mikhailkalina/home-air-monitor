// SPDX-License-Identifier: Apache-2.0
//
// The board's own access point (platform/esp32_t5s3/adp_net.h,
// docs/adr/0066-the-network-set-up-from-a-phone.md) on the board: what the machine under it, which
// the host tests, takes from ESP-IDF's driver on trust. The point comes up and is served, the
// station's link is gone meanwhile and comes back by itself, with the name and the password the
// driver was given before; and doing it again costs no memory. No phone joins here.
//
//   cd apps/firmware_esp32/test_app && idf.py -T hac_platform build

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "esp_heap_caps.h"

#include "unity.h"

#include "adp_net.h"
#include "test_station.h"

#define POLL_MS 100u
#define POINT_WITHIN_MS 5000u
#define LINK_WITHIN_MS 45000u  // an attempt that fails and the next one

#define TIMES 4u

// CHOICE: what may be missing after the first time without being called a leak.
#define SLACK_BYTES 256u

static unsigned s_begun;
static unsigned s_ended;
static uint8_t s_address[PORT_NET_IPV4_LEN];

static bool serve(void *ctx, const uint8_t *address)
{
    (void)ctx;
    if (address == NULL) {
        s_ended++;
        return true;
    }
    s_begun++;
    for (size_t i = 0u; i < sizeof(s_address); ++i) {
        s_address[i] = address[i];
    }
    return true;
}

static bool wait_for_point(const test_station_t *st, adp_net_point_t wanted)
{
    adp_net_status_t status;
    for (uint32_t waited = 0u; waited < POINT_WITHIN_MS; waited += POLL_MS) {
        adp_net_status(st->net, &status);
        if (status.point == wanted) {
            return true;
        }
        st->clock->delay_ms(st->clock, POLL_MS);
    }
    return false;
}

static bool wait_for_link(const test_station_t *st)
{
    const port_net_t *net = adp_net_port(st->net);
    for (uint32_t waited = 0u; waited < LINK_WITHIN_MS; waited += POLL_MS) {
        if (net->state(net) == NET_UP) {
            return true;
        }
        st->clock->delay_ms(st->clock, POLL_MS);
    }
    return false;
}

static void open_and_close(const test_station_t *st, bool with_link)
{
    static const adp_net_point_config_t cfg = {
        .name = "HomeAir-TEST", .password = "12345678", .serve = serve};
    const port_net_t *net = adp_net_port(st->net);
    const unsigned begun = s_begun;
    TEST_ASSERT_EQUAL_INT(HAL_OK, adp_net_point_open(st->net, &cfg));
    TEST_ASSERT_TRUE(wait_for_point(st, ADP_NET_POINT_UP));
    TEST_ASSERT_EQUAL_UINT(begun + 1u, s_begun);
    TEST_ASSERT_NOT_EQUAL_UINT8(0u, s_address[0]);
    TEST_ASSERT_NOT_EQUAL_INT(NET_UP, net->state(net));
    TEST_ASSERT_FALSE(adp_net_radio_off(st->net));

    adp_net_point_close(st->net);
    TEST_ASSERT_TRUE(wait_for_point(st, ADP_NET_POINT_OFF));
    TEST_ASSERT_EQUAL_UINT(s_begun, s_ended);
    if (with_link) {
        TEST_ASSERT_TRUE(wait_for_link(st));
    } else {
        TEST_ASSERT_TRUE(adp_net_radio_off(st->net));
    }
}

TEST_CASE("adp_net's access point comes and goes, and the station after it", "[net_point]")
{
    const test_station_t *st = test_station();
    if (st->status == HAL_ERR_NOT_FOUND) {
        TEST_IGNORE_MESSAGE("no network on this board: the access point was not tried");
    }
    TEST_ASSERT_EQUAL_INT(HAL_OK, st->status);

    TEST_ASSERT_TRUE(test_station_up(st, LINK_WITHIN_MS));
    size_t after_first = 0u;
    for (unsigned i = 0u; i < TIMES; ++i) {
        const uint64_t start = st->clock->now_ms(st->clock);
        open_and_close(st, true);
        const size_t free_bytes = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
        printf("access point %u of %u: %lu ms until the link was back, %u bytes of internal RAM "
               "free\n",
               i + 1u, TIMES, (unsigned long)(st->clock->now_ms(st->clock) - start),
               (unsigned)free_bytes);
        if (i == 0u) {
            after_first = free_bytes;
        }
    }
    TEST_ASSERT_GREATER_OR_EQUAL_UINT(after_first - SLACK_BYTES,
                                      heap_caps_get_free_size(MALLOC_CAP_INTERNAL));

    // With the link not asked for, as on a battery: the radio is off again after it.
    port_net_t *net = adp_net_port(st->net);
    (void)net->down(net);
    st->clock->delay_ms(st->clock, 1000u);
    open_and_close(st, false);

    adp_net_status_t status;
    adp_net_status(st->net, &status);
    printf("the station's task: %lu bytes of its stack free at least\n",
           (unsigned long)status.stack_free_min_bytes);
}
