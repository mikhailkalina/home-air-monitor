// SPDX-License-Identifier: Apache-2.0
//
// The board in deep sleep between a battery's wakes (docs/adr/0053), and why it woke.
//
// Deep sleep takes the power from the CPUs, the RAM and the PSRAM; what is left on is
// VDD3V3, and with it the sensors, the touch controller, the RTC and the card. What the
// chip's pins do meanwhile decides what the rest draws, so they are held: the 74HCT4094's
// lines still, which keeps PWR_EN and the switched rail down; the panel's lines low, which
// would back-feed that rail; the touch controller's INT low, whose edge would wake it. The
// sequence is the power probe's third program, 0.81 mA at the cell (docs/hardware/
// board_notes.md, "What it draws").
//
// The held pads stay as they are through the boot that follows, too, and through any later
// reset but the RST button's, until whoever needs one lets it go: a wake that shows nothing
// leaves the panel's alone. The same pads held are what lets such a wake wait for its
// sensors in light sleep (board_sleep_lightly()).
//
// A plain function and not a port: one platform's (docs/adr/0051).

#ifndef HAC_PLATFORM_ESP32_T5S3_BOARD_SLEEP_H
#define HAC_PLATFORM_ESP32_T5S3_BOARD_SLEEP_H

#include <stdbool.h>
#include <stdint.h>

#include "hal_status.h"
#include "port_log.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BOARD_WAKE_NONE = 0,  // this boot is no wake from deep sleep
    BOARD_WAKE_TIMER,     // the time asked for has come
    BOARD_WAKE_BUTTON,    // the button was pressed
    BOARD_WAKE_USB,       // USB was plugged in
} board_wake_t;

// Why this boot; the same answer however often it is asked.
board_wake_t board_sleep_wake(void);

// "none", "timer", "button", "usb"; never NULL.
const char *board_wake_name(board_wake_t wake);

// Not woken by the timer: only the button and USB do.
#define BOARD_SLEEP_NO_TIMER UINT64_MAX

// Into deep sleep for `ms`, and does not return: the wake is a boot. The caller has
// brought to rest what does not stand the power taken away: the radio off, the card's
// files closed, the switched rail down, the touch controller asleep.
//
// USB plugged in wakes the board at any time, and so does the button -- unless it is held
// down as the sleep begins, since it would wake the board at once.
void board_sleep_for(uint64_t ms, const port_log_t *log) __attribute__((noreturn));

// Light sleep for `ms`: both CPUs stopped, the RAM kept, and back. Every task stands still
// with the caller, so only while none has work: in the seconds a wake waits for its
// sensors, the panel's lines still held from the deep sleep, no radio and no card. HAL_OK
// once it is over; HAL_ERR_NOT_READY, at once, once the panel's lines were given back;
// HAL_ERR_IO if the chip refused.
hal_status_t board_sleep_lightly(uint32_t ms);

// The held pads, given back by whoever is about to drive them: a held pad ignores its
// pin's level. Both do nothing when none is held. (The wake sources' own pins are given back
// by the gpio_config() of whoever reads them.)
void board_sleep_give_back_panel(void);  // the 74HCT4094's lines and the panel's: at 0
void board_sleep_give_back_touch(void);  // the touch controller's INT

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_ESP32_T5S3_BOARD_SLEEP_H
