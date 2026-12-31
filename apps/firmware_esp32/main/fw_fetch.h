// SPDX-License-Identifier: Apache-2.0
//
// Firmware over the network (docs/adr/0067-firmware-over-the-network.md): the image that an offer
// names (core/reporting/firmware_offers.h) fetched over HTTP into PSRAM, whole, installed from
// there by fw_update.h, and the restart into it.
//
// Before the first byte is fetched the offer's signature is checked, with the public key of the
// board's owner; before the image is made the one to boot, its bytes are held against the hash that
// was signed. So neither the broker, which carries the offer, nor the server, which has the image,
// nor whoever stands between has to be trusted, and plain HTTP will do.
//
// It is done on a task of its own, which lives as long as an installation takes: every wait in it
// ends, and a failure is not tried again by itself -- the screen says it, and the offer stands.
//
// Tested on the host over a fake FreeRTOS: tests/unit/test_fw_fetch.c.

#ifndef HAC_APPS_FIRMWARE_ESP32_FW_FETCH_H
#define HAC_APPS_FIRMWARE_ESP32_FW_FETCH_H

#include <stdbool.h>
#include <stdint.h>

#include "domain/firmware.h"
#include "fw_update.h"
#include "port_clock.h"
#include "port_log.h"
#include "port_net.h"

#ifdef __cplusplus
extern "C" {
#endif

// CHOICE: how long the network may take to be there. Whoever asks for it at the button of a
// battery's board has it join first, which takes some 7 s.
#define FW_FETCH_NETWORK_WAIT_MS 30000u

// CHOICE: how long the server may be silent, at its first answer or in the middle of the image.
#define FW_FETCH_SILENCE_MS 10000u

// CHOICE: and how long all of the image may take, while somebody looks at the screen. MEASURED,
// five seconds at -66 dBm (2026-12-31).
#define FW_FETCH_LONGEST_MS 120000u

typedef struct {
    const port_clock_t *clock;
    const port_net_t *net;
    const port_log_t *log;
    const uint8_t *owner_key;  // image_signature.h's
    void *ctx;                 // of the two below
    fw_update_progress_fn progress;
    void (*restart)(void *ctx);  // on the task, once the image is the one to boot
    uint32_t task_stack_bytes;   // internal RAM, for as long as the task lives
    int task_priority;
    int task_core;
} fw_fetch_config_t;

// `cfg` is copied, what it points to borrowed.
void fw_fetch_init(const fw_fetch_config_t *cfg);

// Begins to fetch and install `offer`, which is copied. False if it cannot: something else is
// being installed (fw_update_claimed()), or there is no memory for the task. Never waits.
bool fw_fetch_begin(const firmware_offer_t *offer);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_FW_FETCH_H
