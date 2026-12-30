// SPDX-License-Identifier: Apache-2.0
//
// Who answers the names that a phone on the device's own network asks for: setup_dns.h, over lwIP's
// UDP, on its task. No task and no socket of its own.

#ifndef HAC_APPS_FIRMWARE_ESP32_SETUP_NAMES_H
#define HAC_APPS_FIRMWARE_ESP32_SETUP_NAMES_H

#include <stdint.h>

#include "hal_status.h"
#include "setup_dns.h"

#ifdef __cplusplus
extern "C" {
#endif

// Every name is at `address` from now on, for whoever asks this board. Without it the page has to
// be opened by its address, which stands on the screen. HAL_ERR_NO_MEM, HAL_ERR_IO: nobody answers.
// HAL_ERR_BUSY: somebody does already. For one task, with what follows.
hal_status_t setup_names_start(const uint8_t address[SETUP_DNS_ADDRESS_LEN]);

// Nothing if it does not run.
void setup_names_stop(void);

#ifdef __cplusplus
}
#endif

#endif  // HAC_APPS_FIRMWARE_ESP32_SETUP_NAMES_H
