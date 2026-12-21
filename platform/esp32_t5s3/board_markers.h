// SPDX-License-Identifier: Apache-2.0
//
// Four bench marker lines for a Power Profiler Kit II's logic port (the power
// probe, docs/adr/0042; the pins in board_config.h).
//
// The probe owns the window and step lines; the display, Wi-Fi and MQTT
// adapters raise the panel and radio lines around what they do, so that a
// current trace shows which of them was drawing at each moment. Until
// board_markers_init() has run -- every image but the probe's -- every call
// here does nothing: the adapters' calls cost a load and a branch.
//
// Several callers may want one line high for reasons of their own -- the
// station joining while an MQTT session starts -- so each call names its
// reason, and a line is high while any reason holds it.

#ifndef HAC_PLATFORM_ESP32_T5S3_BOARD_MARKERS_H
#define HAC_PLATFORM_ESP32_T5S3_BOARD_MARKERS_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BOARD_MARKER_WINDOW = 0,  // D0: a probe step's measured window
    BOARD_MARKER_STEP,        // D1: pulses at a step's start, its number
    BOARD_MARKER_PANEL,       // D2: the panel driven
    BOARD_MARKER_RADIO,       // D3: the radio busy on purpose
    BOARD_MARKER_COUNT,
} board_marker_t;

// The reasons a line may be held high by.
#define BOARD_MARKER_BY_PROBE 0x01u
#define BOARD_MARKER_BY_DISPLAY 0x02u
#define BOARD_MARKER_BY_NET 0x04u
#define BOARD_MARKER_BY_MQTT 0x08u

// A pulse of BOARD_MARKER_STEP: high and low this long each. 2 ms is twenty
// samples at the PPK2's 10 kHz and 200 at its 100 kHz.
#define BOARD_MARKER_PULSE_US 2000u

// The four pins as outputs, low, kept as they are through a light sleep.
esp_err_t board_markers_init(void);

// Whether board_markers_init() has run and succeeded.
bool board_markers_enabled(void);

// Holds or releases one reason on a line. Any task; never from an interrupt.
void board_marker(board_marker_t line, uint32_t by, bool on);

// `count` pulses on a line, BOARD_MARKER_PULSE_US high and low each; the
// caller's task waits for them (busy, a few milliseconds).
void board_marker_pulses(board_marker_t line, unsigned count);

// Every marker pad kept as it is through a sleep -- deep sleep too, with
// gpio_deep_sleep_hold_en() -- or let go again.
void board_markers_hold(bool hold);

#ifdef __cplusplus
}
#endif

#endif  // HAC_PLATFORM_ESP32_T5S3_BOARD_MARKERS_H
