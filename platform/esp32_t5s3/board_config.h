// SPDX-License-Identifier: Apache-2.0
//
// Every constant specific to this board, in one place, each citing where it
// came from. Nothing else in the codebase may hardcode a pin, a panel
// dimension or an I2C address for this board -- ./scripts/check_sources.sh
// enforces that a GPIO_NUM_ or BOARD_*_GPIO literal appears only here.
//
// Board identity (docs/hardware/board_notes.md is the source of truth for
// anything physical -- update it first, then cite the update here):
//
//   Product:  LILYGO T5 4.7-inch e-Paper, ESP32-S3, touch version (SKU H716)
//   Revision: Screen-4.7-S3 v2.4, 2024-12-03 (silkscreen -- the authority;
//             the vendor product page is not always current, see
//             docs/hardware/board_notes.md "Identification")
//   MCU:      ESP32-S3-WROOM-1-N16R8 (16 MB flash, 8 MB octal PSRAM)
//   Panel:    ED047TC1, 960x540 landscape as the driver presents it (the
//             vendor's "540x960" is the glass datasheet orientation, not
//             this one -- docs/hardware/board_notes.md "Display orientation")
//
// A second unit, or a later silkscreen revision, is not guaranteed to share
// any of this: re-verify against docs/hardware/board_notes.md before reusing
// this file for different hardware.
//
// Pin and bus sources: Xinyuan-LilyGO/LilyGo-EPD47, branch esp32s3, commit
// 391b0e25d7a39897e3a00af34053250df031d699 (2026-08-19) -- the same commit
// docs/hardware/board_notes.md cites for the panel orientation. Every pin
// below is cross-checked against two independent places in that repository:
// a driver header (giving line numbers) and the vendor's own "GPIO List"
// table in README.MD (giving no lines, but written by LilyGO, not
// reverse-engineered), and the two never disagree. See
// docs/hardware/board_notes.md "Pin assignments" for the full table and the
// reasoning; this file only carries the constants forward.

#ifndef HAC_PLATFORM_ESP32_T5S3_BOARD_CONFIG_H
#define HAC_PLATFORM_ESP32_T5S3_BOARD_CONFIG_H

#include <stdint.h>

// --- board identity ---------------------------------------------------------

#define BOARD_SILKSCREEN_REVISION "Screen-4.7-S3 v2.4, 2024-12-03"

// --- panel geometry -----------------------------------------------------
//
// docs/hardware/board_notes.md "Display orientation": matches EPD_WIDTH /
// EPD_HEIGHT in src/epd_driver.h:28,33 on the reference branch. GRAY4 is the
// only format this panel supports (16 grey levels).

#define BOARD_EPD_WIDTH 960u
#define BOARD_EPD_HEIGHT 540u

// The two panel limits port_display reports to core/app/update_policy.c.
// They must equal platform/host/epd_emulation.h's
// EPD_SIM_MAX_PARTIAL_REFRESHES_BEFORE_FULL and
// EPD_SIM_MIN_FULL_REFRESH_INTERVAL_MS, or the device and the simulator run
// different policies; tests/unit/test_panel_limits_agree.c fails the host
// build when they do not. The reasoning lives in epd_emulation.h and
// docs/adr/0008-panel-timing.md, not here.
//
// THE OWNER'S CHOICE (2026-12-22, docs/adr/0019-partials-past-the-budget.md,
// amendment), within what was OBSERVED (phase 2c, ADR 0008): ten partial
// refreshes, one below the 11th, from which faint outlines of earlier digits
// appeared close up in the worst pattern. It was 20 from 2026-10-16, for fewer
// flashing full refreshes, until the owner saw the artifacts in ordinary use.
// While a full refresh waits for the interval below, partial ones go on to
// twice this, 20 (UPDATE_POLICY_MOST_PARTIALS_PER_BUDGET).
#define BOARD_EPD_MAX_PARTIAL_REFRESHES_BEFORE_FULL 10u

// A GUARD, NOT A MEASUREMENT: a rate limit on the 3.7 s flashing refresh. No
// stopwatch measures how often a panel "tolerates" a full refresh, the vendor
// gives no figure, and no phase is scheduled to replace it.
#define BOARD_EPD_MIN_FULL_REFRESH_INTERVAL_MS 60000u

// The refresh timings themselves are not here: nothing on the device consumes
// them. They are measured, and they live where they are used --
// platform/host/epd_emulation.h -- with the raw figures in
// docs/adr/0008-panel-timing.md.

// --- e-paper control: 74HCT4094D shift register --------------------------
//
// src/ed047tc1.h:48-50 (CONFIG_IDF_TARGET_ESP32S3 block). Its pin 13 (QP5,
// PWR_EN) also switches the 3V3 rail behind the white 4-pin connector, the
// blue LED and the panel's high-voltage boost. EPDiy keeps it set, and a
// hardware reset clears it: docs/hardware/board_notes.md "Power rails and
// connectors". adp_display.c lowers it between panel drives where
// BOARD_SENSORS_ON_VDD3V3 allows (below).
//
// CFG_STR is GPIO0, the boot-mode strapping pin: driving it is safe once the
// system has booted.
#define BOARD_EPD_CFG_DATA_GPIO 13
#define BOARD_EPD_CFG_CLK_GPIO 12
#define BOARD_EPD_CFG_STR_GPIO 0

// --- e-paper control lines -------------------------------------------------
// src/ed047tc1.h:53,54,57 (CONFIG_IDF_TARGET_ESP32S3 block).
#define BOARD_EPD_CKV_GPIO 38
#define BOARD_EPD_STH_GPIO 40
#define BOARD_EPD_CKH_GPIO 41

// --- e-paper 8-bit parallel data bus ---------------------------------------
// src/ed047tc1.h:60-67 (CONFIG_IDF_TARGET_ESP32S3 block).
#define BOARD_EPD_D0_GPIO 8
#define BOARD_EPD_D1_GPIO 1
#define BOARD_EPD_D2_GPIO 2
#define BOARD_EPD_D3_GPIO 3
#define BOARD_EPD_D4_GPIO 4
#define BOARD_EPD_D5_GPIO 5
#define BOARD_EPD_D6_GPIO 6
#define BOARD_EPD_D7_GPIO 7

// --- shared I2C bus: RTC (PCF8563) + touch + our sensors -------------------
// src/utilities.h:39-40 (CONFIG_IDF_TARGET_ESP32S3 block), matching
// README.MD's "RTC (Touchscreen) SDA/SCL" row exactly.
#define BOARD_I2C_SDA_GPIO 18
#define BOARD_I2C_SCL_GPIO 17

// A CHOICE, not a measurement: standard mode, 100 kHz. It is what the
// vendor's S3 examples run the bus at -- examples/demo/demo.ino:219 calls
// Wire.begin() and nothing anywhere calls setClock(), so Arduino's default
// applies -- and every device on the bus supports it.
//
// Nothing needs more speed: the SCD4x moves about a dozen bytes every 5 s. And
// nothing shows the bus could take 400 kHz: the board's own pull-ups come to about
// 20 kOhm per line (unconfirmed), the modules add theirs, of unknown value,
// and the sensors hang on wires from the 40-pin header -- fast mode's 300 ns
// rise time is not something to assume from that
// (docs/hardware/board_notes.md, "Sensors on the bus"). Raise it only with
// the pull-ups known and the rise time measured.
#define BOARD_I2C_SCL_HZ 100000u

// How long one address-only probe of a bus scan may take. A probe is ~0.1 ms
// of bus time at 100 kHz; 20 ms is two 10 ms scheduler ticks of margin, so a
// scan of the 112 usable addresses costs well under a second even on a bus
// where nothing answers.
#define BOARD_I2C_PROBE_TIMEOUT_MS 20u

// --- RTC ----------------------------------------------------------------------
// PCF8563 by the schematic, a BM8563 with the same address and registers on
// this unit; address 0x51 (NXP PCF8563 datasheet: slave address A2h write /
// A3h read). It is also the on-target port_i2c contract's known-present slave.
#define BOARD_RTC_I2C_ADDRESS 0x51u

// The RTC's own wiring, read from the v2.4 schematic (docs/hardware/
// board_notes.md, "The RTC"): its VDD is VCC_RTC -- VDD3V3 through a 1N4148
// (D3), with an MS412FE rechargeable cell behind it, fitted on this unit -- so
// it is not on PWR_EN, no reset stops it, and the cell carries it through a power
// cut: 45 hours of one, though two in nineteen cost it some 24 minutes, which it
// does not report. Its open-drain INT goes to IO9, pulled up to VDD3V3 through
// 10 kOhm: the alarm marks the RTC's tick there, stamped in an interrupt
// (board_rtc_int.c). An RTC GPIO, so a wake source from deep sleep too.
// CLKOUT goes nowhere this firmware uses, and into a 10 kOhm pull-up that costs
// 165 uA while it runs: switched off at every boot (boot_clock.c).
#define BOARD_RTC_INT_GPIO 9

// An address nothing on this board answers to, for the on-target port_i2c
// contract's "absent device" checks. 0x08 is the SMBus host address, which no
// slave on this board uses.
#define BOARD_I2C_ABSENT_TEST_ADDRESS 0x08u

// --- touch panel ------------------------------------------------------------
// IRQ: src/utilities.h:41.
//
// A GT911, by its product ID ("911", 2026-10-17; docs/hardware/board_log.md,
// "The touch panel on the board"). Not the 0x5A of the reference repository's
// src/touch.h:10, a header nothing there uses.
//
// It takes 0x5D or 0x14 from its INT line's level as its reset rises, and on
// this board reset is a hardware pull-up, so the latch happens at its own
// power-up, which the ESP32 never sees. Both come up on this unit: 0x5D in
// some four boots of five, 0x14 in the rest (the card's logs, 2026-10-20 to
// 12-23). The driver probes both, and so do the vendor's examples
// (touch.ino:109,113; demo.ino:239,243).
#define BOARD_TOUCH_IRQ_GPIO 47
#define BOARD_TOUCH_I2C_ADDRESS 0x5Du      // GT911, INT low at reset
#define BOARD_TOUCH_ALT_I2C_ADDRESS 0x14u  // GT911, INT high at reset

// How the controller's frame lies on the panel's 960x540
// (drivers/gt911/gt911_touch.h: swapped first, then scaled from the
// controller's configured resolution, then mirrored).
//
// The vendor's: its S3 touch example sets the maximum coordinates to EPD_WIDTH
// x EPD_HEIGHT, swaps X and Y and mirrors Y alone (examples/touch/touch.ino,
// setSwapXY(true), setMirrorXY(false, true) -- read for that fact only: the
// repository is GPL-3.0, docs/adr/0007). CONFIRMED on this unit 2026-10-19 by a
// finger at each corner; the console's `touch` prints each event raw and mapped.
#define BOARD_TOUCH_SWAP_XY 1
#define BOARD_TOUCH_MIRROR_X 0
#define BOARD_TOUCH_MIRROR_Y 1

// A CHOICE: the drive strength of the GT911 wake pulse on INT. The pulse is
// sent at every init(), and a controller that was awake drives INT itself:
// for the pulse's 3 ms the two outputs meet, and the weakest of the S3's four
// drive strengths (about 5 mA) bounds what flows. A name ESP-IDF's
// driver/gpio.h defines, expanded only where that is included.
#define BOARD_TOUCH_INT_WAKE_DRIVE GPIO_DRIVE_CAP_0

// --- sensors ------------------------------------------------------------------
// On the bus through the 40-pin header, powered from VDD3V3 on this unit
// (BOARD_SENSORS_ON_VDD3V3 below), from the white 4-pin connector's switched
// 3V3 on one not reworked (docs/hardware/board_notes.md, "Power rails and
// connectors" and "Sensors on the bus").
//
// OBSERVED 2026-10-16 (boot scan, ELF SHA256 c59289da4...): both answer --
// 0x62 and 0x77 found, 0x76 silent, nothing unexpected.
//
// SCD4x: 0x62 is also the only address the part has (Sensirion SCD4x
// datasheet v1.7, Table 8); nothing on a module can change it.
#define BOARD_SCD4X_I2C_ADDRESS 0x62u

// BME68x: 0x76 with SDO to GND, 0x77 with SDO to VDDIO (Bosch BME680
// datasheet, "I2C interface"), undefined with SDO left floating. This
// CJMCU-680-style module answers at 0x77, so it straps SDO high. 0x76 stays
// named, as the GT911's second address does: a module re-strapped, or a
// floating SDO on another unit, would show there in the scan.
#define BOARD_BME68X_I2C_ADDRESS 0x77u      // SDO high -- this module
#define BOARD_BME68X_ALT_I2C_ADDRESS 0x76u  // SDO low

// How long after EPDiy's init raises PWR_EN, and with it the switched 3V3,
// before the firmware touches the bus. Sensors that run from that rail hold
// both lines low until it is up, and touching the bus then ended in a reboot
// loop (2026-10-15, docs/hardware/board_log.md, "A reboot loop when the
// switched 3V3 comes up"). A CHOICE, seen to be enough: the longest power-up
// time of a part on the rail is the SCD4x's 30 ms (its datasheet, Table 7; the
// BME68x needs 2 ms), and every boot scan seen since 2026-10-16 found every
// sensor on the first try. The minimum is not measured; a scope on the rail
// would give it.
#define BOARD_SWITCHED_3V3_SETTLE_MS 50u

// ESTIMATE: the part of a rise of the switched rail that loads VDD3V3 -- the
// power probe's third run, on this unit with 260 uF on VDD3V3, saw about 0.9 A
// for 0.1 ms and 0.4-0.5 A for some 10 ms at the cell, tailing off by 50 ms.
// Since the rail rises as a redraw is decided (docs/adr/0043, amendment), the
// pump waits this before it renders into the framebuffer, in PSRAM, and the
// log's ring, also in PSRAM, is held off for as long. Before the rework the chip
// reset itself at the rise until the log was held off it: PSRAM not riding out
// the dip is how that reads, not proven (docs/hardware/board_log.md, "A reboot
// loop when the switched 3V3 comes up"). The rework may have made the wait
// unnecessary, and nothing has tested without. Other tasks are not held. To
// replace: a scope on VDD3V3 at the rise.
#define BOARD_SWITCHED_3V3_INRUSH_MS 15u

// --- button, battery -------------------------------------------------------
// src/utilities.h:30,32 (CONFIG_IDF_TARGET_ESP32S3 block).
//
// There is no battery gauge IC on this board: BOARD_BATTERY_ADC_GPIO is a
// plain resistor divider read through the ADC (examples/demo/demo.ino:331,
// "battery_voltage = (v / 4095.0) * 2.0 * 3.3 * (vref / 1000.0)"). The demo
// says the reading needs EPD power on (demo.ino:327-330); on this revision it
// does not, the divider being unswitched. GPIO14 is an ADC2 input on the S3,
// which ESP-IDF shares with Wi-Fi: no read has been refused on this board
// beside a link in use (docs/hardware/board_log.md, "The battery gauge on the
// board").
#define BOARD_BUTTON_GPIO 21
#define BOARD_BATTERY_ADC_GPIO 14
// The divider's ratio: R29/R32, 100 kOhm 1 % each, from the battery to ground
// with the tap on GPIO14 (v2.4 schematic): the battery is twice what the pin
// sees. Within a meter's 10 mV at 4.23 V (2026-11-22).
#define BOARD_BATTERY_DIVIDER_RATIO 2u
// ESTIMATES: what a single lithium cell's voltage can read here, outside which
// the node is not a cell (core/app/battery_gauge.h). The charger floats at 4.22 V
// (HX6610S datasheet, VPROG open), and 180 mV more leave room for the ADC and the
// divider's 1 %. USB alone was read off the schematic as VBUS less D8 through Q3,
// above it; measured 2026-11-22 it is 4,226 mV, the charger's float with nothing
// to charge, so the high limit never tells USB alone from a full cell on USB
// (docs/hardware/board_log.md, "The battery gauge on the board"). A running board
// cannot hold a cell under the low one: VDD3V3 is at the 2.44 V brownout level
// long before.
#define BOARD_BATTERY_HIGHEST_CELL_MV 4400u
#define BOARD_BATTERY_LOWEST_CELL_MV 2500u

// --- microSD card slot -------------------------------------------------------
// Pins: src/utilities.h:34-37 (CONFIG_IDF_TARGET_ESP32S3 block). The slot's
// wiring, from the v2.4 schematic (docs/hardware/board_notes.md, "The
// microSD slot"): SPI mode only -- DAT1 and DAT2 go nowhere, so the 4-bit
// SDMMC mode is not available; VDD from VDD3V3, so the card is powered
// whenever the board is and not switched by PWR_EN; 10 kOhm pull-ups on CS,
// MOSI and CLK, none fitted on MISO (R14 is NC), so platform/esp32_t5s3/
// adp_sd.c enables the S3's internal one there; card-detect (CD#) reaches
// only test pad TP72, so firmware cannot see a card arrive or leave.
//
// IO15 and IO16 are also pins 2 and 3 of the white connector P5, where nothing
// may be connected: they are the card's.
#define BOARD_SD_MISO_GPIO 16
#define BOARD_SD_MOSI_GPIO 15
#define BOARD_SD_SCLK_GPIO 11
#define BOARD_SD_CS_GPIO 42

// The SPI controller the card is on: SPI2 (FSPI), the general-purpose one --
// SPI0/1 run the flash and the PSRAM, EPDiy drives the panel through LCD_CAM,
// and nothing else in this firmware uses SPI. A name ESP-IDF's
// driver/spi_common.h defines, so this expands only where that is included.
#define BOARD_SD_SPI_HOST SPI2_HOST

// A CHOICE, not a measurement: ESP-IDF's SD-over-SPI default, 20 MHz
// (SDMMC_FREQ_DEFAULT). The card is a few centimetres from the S3 on the
// board itself, and the recordings need some kilobytes a minute; nothing
// asks for more, and nothing has shown that less is needed.
#define BOARD_SD_SPI_MAX_KHZ 20000

// --- bench markers: the power probe (docs/adr/0042) ------------------------
// Four lines a Power Profiler Kit II's logic port samples beside the current
// (docs/hardware/phase-5-bench-plan.md), all on the 40-pin header. IO48
// reaches P8 pin 21 through R23, fitted on this unit (continuity, 2026-11-22;
// board_notes.md, "Connectors"). Not IO10, which the USB sense below takes,
// and never IO45 (pin 23): it straps the flash voltage at reset, and the
// PPK2's inputs pass through a translator whose hold on an undriven line is
// not known. IO43 and IO44 are UART0's TX and RX, which nothing here uses --
// the console is USB-Serial-JTAG -- except the ROM, which prints on IO43 at
// every boot: a burst on D3 there marks a boot.
#define BOARD_MARKER_D0_GPIO 39  // P8 pin 24, printed CS
#define BOARD_MARKER_D1_GPIO 48  // P8 pin 21, printed MSIO
#define BOARD_MARKER_D2_GPIO 44  // P8 pin 8, printed RX
#define BOARD_MARKER_D3_GPIO 43  // P8 pin 10, printed TX

// --- USB sense: G1 of the bench plan, once soldered ------------------------
// VBUS (P8 pin 2) - 10 kOhm - IO10 (P8 pin 19) - 12 kOhm - GND (P8 pin 20),
// or any pair of about 0.545 (82k/100k, 47k/56k, ...): 2.73 V with USB at
// 5.0 V, 0 without. The ratio serves both readings: a digital high (0.75 x
// VDD, 2.475 V) from 4.54 V, so across USB's 4.75-5.25 V; and ADC1 channel 9
// at 12 dB within its calibrated 2.9 V up to 5.3 V of VBUS -- the 100k/150k
// first proposed put 3.0 V on the pin at 5 V, past it. IO10 is an RTC GPIO,
// so USB arriving can wake the chip from deep sleep. The divider draws only
// from VBUS, nothing on a battery. Read by adp_power.c's source() and the power
// probe's boot line (docs/adr/0043); without the resistors it floats, which
// BOARD_USB_SENSE_FITTED says.
#define BOARD_USB_SENSE_GPIO 10

// --- this unit's modifications (board_notes.md) -----------------------------
// Facts of one board, not of the revision: another v2.4 has neither, and these
// say 0 for it.
//
// G1 above, soldered 2026-12-19: source() reads it. Without it source() says
// POWER_SOURCE_UNKNOWN and the bar shows the gauge alone, as before.
#define BOARD_USB_SENSE_FITTED 1
// Two 100 uF across C2 on VDD3V3 and the sensors' supply moved from the
// switched rail to VDD3V3 (2026-12-22, "Capacitance on the 3.3 V rails"). Only
// with both may the firmware lower the rail between panel drives: without the
// capacitance its rise resets the chip, and with the sensors on it they would
// lose their power (docs/adr/0043, the plan's P10).
#define BOARD_SENSORS_ON_VDD3V3 1

// --- e-paper: EPDiy integration (docs/adr/0007-epaper-backend.md) ----------
//
// EPDiy owns the EPD pins while it drives the panel. Its board definition
// (`epd_board_lilygo_t5_47_s3`, in the pinned managed component -- see
// apps/firmware_esp32/components/hac_platform/idf_component.yml) carries its
// own CFG_DATA/CFG_CLK/CFG_STR, CKV/STH/CKH and D0..D7 defines, the
// 74HCT4094 push order, the power-on and power-off sequences, and the
// RMT-generated CKV gate clock.
//
// The EPD pin constants above are what the rest of this firmware drives those
// lines by: adp_display.c holds them low while the switched rail is down, and
// board_power.c writes the shift register without EPDiy. They are the
// cross-check too: every one of them was compared against EPDiy's board
// definition when the backend changed, and they agree exactly -- including the
// silkscreen revision its header names ("Screen-4.7-S3 V2.3/V2.4"). If a future
// pin bump makes them disagree, the disagreement is a finding about the
// hardware, not a merge conflict.

// The display temperature handed to EPDiy's update while no measured one is
// known. A PLACEHOLDER, not a measurement: EPDiy selects a waveform
// temperature range with it, and the ED047TC1 waveform it ships declares a
// single range (num_temp_ranges = 1), so today every value lands in the same
// range and the number cannot misbehave. It stops being free the moment a
// waveform with several ranges is used.
//
// The fallback alone: the composition hands the measured temperature -- the
// BME68x's, or the SCD41's when it is down -- to adp_display_set_temperature()
// after every poll, and this applies only before the first reading and while
// no source has a fresh one. EPDiy also offers epd_ambient_temperature() for
// boards with a sensor on the panel itself, which this one does not have.
#define BOARD_EPD_ASSUMED_TEMPERATURE_C 25

// --- the clear before a full refresh ----------------------------------------
//
// TAKEN FROM THE VENDOR'S DRIVER, not measured: LILYGO's epd_clear() in
// Xinyuan-LilyGO/LilyGo-EPD47, branch esp32s3, commit
// 50224221fb81a8fcf9068532374b775af84a38d4 (2026-09-07), src/epd_driver.c:218-
// 248 -- epd_clear_area_cycles(area, 4, 50), each cycle 4 whole-panel pushes
// towards black, then 4 towards white, every row driven for 50 us. The
// numbers only: that driver is GPL-3.0 and no line of it is here (ADR 0007).
// EPDiy's own epd_clear() is 3 cycles of 10 + 10 pushes and 2 neutral ones at
// 12 us a row: 66 pushes, 2.46 s on this panel (ADR 0008), seen as six slow
// flashes and leaving residue; the vendor's 32 pushes drive each row more than
// twice as long in all and were seen by the owner, 2026-10-22, as eight quick
// flashes, a whole full refresh in about 2 s, and no trace of the screen
// before (docs/adr/0035-the-vendors-full-refresh.md).
#define BOARD_EPD_CLEAR_CYCLES 4
#define BOARD_EPD_CLEAR_PUSHES_PER_PHASE 4
#define BOARD_EPD_CLEAR_ROW_US 50

// CHOICE: the longest a partial redraw waits for a sensor due meanwhile
// (core/app/redraw_hold.h, docs/adr/0043, second amendment).
// About what the screen takes to change: on this panel a partial redraw holds
// the event loop's task some 0.4 s for a digit and 0.9 s for a whole screen,
// 0.1 s of it before the panel is driven. Of the 24 BSEC calls that partial
// redraws made late in the card's log of 2026-12-22, 21 were due within this
// of the decision, the other three 0.52-0.70 s after it. Longer would hold
// more redraws for those few; a person watching would begin to see it.
#define BOARD_EPD_REDRAW_HOLD_MS 500u

#endif  // HAC_PLATFORM_ESP32_T5S3_BOARD_CONFIG_H
