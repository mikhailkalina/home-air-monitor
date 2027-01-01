# Board notes — LILYGO T5 4.7" e-Paper (S3, touch)

Source of truth for anything physical: the board, its pins and rails, the panel,
the parts on the bus, what they draw, the memory. Update this file first when
something about the board is discovered or corrected;
`platform/esp32_t5s3/board_config.h` cites it in comments rather than
duplicating the reasoning.

**What holds now is here. How it was found is in `board_log.md`** beside this
file: an entry for each question or change, with every run on the board.
`CLAUDE.md` does not load it; read the entry of whatever you are about to
change. What is still open is the last section here. The ADRs and older notes
cite "open items" of this file that are entries there now.

## Identification

- Product: LILYGO T5 4.7-inch e-Paper, ESP32-S3, touch version (vendor SKU H716)
- Revision printed on the board: **Screen-4.7-S3 v2.4, 2024-12-03**
- Purchase page: https://lilygo.cc/en-us/products/t5-4-7-inch-e-paper-v2-3

LilyGO revises this board without always changing the product page. The
silkscreen revision above is the authority, not the page: re-check it on a
second unit before assuming that it matches.

**This unit's modifications**, which another v2.4 does not have.
`board_config.h` states them for the firmware:

- **G1, the USB sense** (soldered 2026-12-19, `BOARD_USB_SENSE_FITTED`): `P8`
  pin 2 (`VBUS`) - 10 kOhm - pin 19 (IO10) - 12 kOhm - pin 20 (GND). IO10 sits
  at 2.73 V with USB at 5 V and reads high from 4.54 V of `VBUS` ("The battery
  path").
- **`VDD3V3` reinforced and the sensors moved to it** (2026-12-22,
  `BOARD_SENSORS_ON_VDD3V3`): two 100 uF/10 V electrolytics across `C2`, and the
  sensors' `V` wire on the same node instead of `P5` pin 1. With both, the
  switched rail can go down and come back without a reset, and the sensors do
  not follow it ("Capacitance on the 3.3 V rails").

**Parts read off this unit**, from the owner's close-up photographs of
2026-11-22. The silkscreen prints no designators, so a part is named here only
where its marking or its place leaves no doubt:

- The module: `MCN16R8`, an ESP32-S3-WROOM-1-N16R8, as the table below says.
- The RTC beside the backup cell: **`BM8563`** (`2615CD`), Shanghai Belling's
  PCF8563-compatible part, not an NXP PCF8563 ("The RTC" below).
- The panel's shift register: **`74HC4094D`** (`C6Z00113 TXD2610C`), HC, not the
  HCT the vendor's pin list names. At `VDD3V3` HC is the family specified for it
  (HCT's are for 4.5-5.5 V), so nothing follows for the firmware.
- The high-voltage corner as the schematic draws it: `CJ 78L15` and `CJ 79L15`,
  a TI `LM358`, an MSOP-10 with Linear's logo marked `LTTS` where the LT1945
  sits, two 100 kOhm (`104`) beside it, and the +22 V divider's 2.00 MOhm
  (`30E`, EIA-96) and 120 kOhm (`124`).
- SOD-123 diodes marked `T4` -- a 1N4148W's code -- beside the RTC, where `D3`
  is, and beside an SOT-23 marked `1AM` (an MMBT3904's code), likely `D6` and
  the NPN `Q2`. An SOT-23 marked `N1WAB` near them is probably one of the
  P-MOSFETs; which of `Q3`-`Q5`, and `U13`, the photographs do not show.
- `P4` fitted beside `P5`, with `R23` and `R26` (0 Ohm, continuity checked)
  above it; the pads above `P5` empty ("Connectors" below).

## Reference firmware

`Xinyuan-LilyGO/LilyGo-EPD47` (https://github.com/Xinyuan-LilyGO/LilyGo-EPD47),
branch `esp32s3`, commit `391b0e25d7a39897e3a00af34053250df031d699` (2026-08-19)
unless another is named.

- It is **GPL-3.0**: a source of hardware facts, never a dependency (ADR 0007).
- Its pins are in `src/utilities.h`, the S3 block, lines 27-49. The ESP32 block
  above it is another board's, and gives the wrong pins if copied by mistake.

## Specifications (vendor-confirmed)

| | |
|---|---|
| MCU | ESP32-S3-WROOM-1-N16R8 |
| Flash | 16 MB |
| PSRAM | 8 MB (octal) |
| Wireless | Wi-Fi, Bluetooth 5.0 |
| Display driver IC | ED047TC1 |
| Resolution | **960 × 540 px, landscape** in firmware terms — see “Display orientation” below. The vendor listing quotes 540 × 960, which is the glass orientation, not the one the driver presents |
| Gray levels | 16 (4 bpp, matches `PIXFMT_GRAY4`), of which the lower seven look black or nearly ("What the panel shows") |
| RTC | PCF8563 by the schematic; on this unit a **BM8563**, its compatible, on I²C at `0x51`, with a rechargeable backup cell -- see "The RTC" below |
| Battery | charger HX6610S (`U9`, schematic v2.4), with a red "charging" and a green "full" LED of its own; no gauge IC -- the level is a plain divider on GPIO14 (see "Pin assignments" and "The battery path" below) |
| Touch | present on this unit (H716 variant) — a GT911 at I²C `0x5D` or `0x14` (see "The touch controller" below) |

## Display orientation

**960×540 landscape**, in the core, the simulator and the firmware, matching
`EPD_WIDTH` / `EPD_HEIGHT` in the reference's `src/epd_driver.h` (lines 28 and
33). Three findings make this the panel's physical scan orientation, not a
software convention that could just as easily be flipped:

- **No rotation concept exists anywhere in the reference.** Grepping its driver
  sources (`epd_driver.c/h`, `ed047tc1.c/h`, `utilities.h`, `touch.cpp/h`) for
  `rotat` returns nothing — no rotation enum, no `set_rotation()`, no
  transposing blit.
- **The framebuffer is indexed row-major with x advancing fastest across 960.**
  `src/epd_driver.c:338` indexes it as `framebuffer[y * EPD_WIDTH / 2 + x / 2]`.
- **The panel is clocked out in 960-pixel lines.** `src/epd_driver.c:161` calls
  `epd_base_init(EPD_WIDTH)`, and the I²S row buffers are sized in units of
  `EPD_WIDTH` throughout.

The vendor's "540 × 960" is the glass's datasheet orientation, not the one the
driver presents.

## Buffer layout

Nothing in `core/`, `ports/` or `drivers/` knows the panel's size:
`framebuffer_init()` takes `width` and `height`, and the core reads them from
`port_display`. `board_config.h` has them for the board, each PC application for
the panel it emulates.

- **Stride.** At width 960 a GRAY4 row is 480 bytes (`ceil(960 / 2)`), exactly
  `EPD_WIDTH / 2`: no row padding.
- **Nibble order.** The odd pixel is in the high nibble, the even one in the
  low, as in the reference and in EPDiy, so the core draws straight into EPDiy's
  front buffer. See `docs/adr/0003-gray4-nibble-order.md` for the two options
  considered and why matching the reference won.

## Pin assignments

A pin with a line of the reference repository beside it is corroborated by a
second place there, the vendor's own "GPIO List" table in `README.MD` (written
by LilyGO, not reverse-engineered); the two never disagree. All are named
constants in `platform/esp32_t5s3/board_config.h`.

| Function | GPIO | Source |
|---|---|---|
| EPD `CFG_DATA` / `CFG_CLK` / `CFG_STR` (74HCT4094D shift register, sch. QP5) | 13 / 12 / **0** | `src/ed047tc1.h:48-50` (S3 block) |
| EPD `CKV` / `STH` / `CKH` | 38 / 40 / 41 | `src/ed047tc1.h:53,54,57` |
| EPD data bus `D0..D7` | 8, 1, 2, 3, 4, 5, 6, 7 | `src/ed047tc1.h:60-67` |
| I2C `SDA` / `SCL` (shared: RTC + touch + our sensors) | 18 / 17 | `src/utilities.h:39-40` |
| Touch IRQ | 47 | `src/utilities.h:41` |
| RTC INT | 9 | the v2.4 schematic; seen working ("The RTC") |
| Button | 21 -- the USB disk's: held 2 s asks for it, pressed ends it (ADR 0036) | `src/utilities.h:30` |
| USB `D-` / `D+` (the USB-C) | 19 / 20 -- the S3's own USB pins, no bridge ("USB") | ESP32-S3 datasheet |
| Battery ADC | 14 | `src/utilities.h:32` |
| microSD `MISO`/`MOSI`/`SCLK`/`CS` | 16 / 15 / 11 / 42 | `src/utilities.h:34-37` |
| Free as the board is sold | 45, 10 (analog-in only), 48, 39 | `README.MD` "GPIO List" |
| ... of them on the 40-pin header | 10 (pin 19, `MOSI`), 39 (pin 24, `CS`); on this unit 48 and 45 too, through `R23` and `R26` | the v2.4 schematic ("Connectors") |
| ... taken since | 10: G1, the USB sense's divider, fitted on this unit (ADR 0043). 39 and 48, with UART0's 44 and 43: the bench image's marker lines, only while a probe runs (ADR 0042) | `BOARD_USB_SENSE_GPIO`, `BOARD_MARKER_D0_GPIO` to `_D3_GPIO` |

What the table does not say:

- **`CFG_STR` is GPIO0**, the boot-mode strapping pin. Driving it is safe once
  the system has booted.
- **There is no battery gauge IC.** GPIO14 reads a plain divider, `R29`/`R32`,
  100 kOhm 1 % each, from the battery to ground with 10 nF on the tap: twice the
  pin's voltage, within a meter's 10 mV at 4.23 V (2026-11-22) and 4 at 3.41 (2026-12-25). Nothing switches
  it, whatever the vendor's demo says of an earlier board
  (`examples/demo/demo.ino:327-330`): it reads with `PWR_EN` low too, and draws
  about 20 uA from the battery all the time.
- **GPIO14 is an ADC2 input, which Wi-Fi shares, and it reads beside Wi-Fi all
  the same**: 57,392 samples in six weeks with the link in use, not one refused.
- **Pin 13 of the 74HCT4094 is `PWR_EN`**, which switches the `3V3` rail: the
  white 4-pin connectors, the blue LED and the panel's high-voltage boost, not
  "panel power" alone ("Power rails and connectors").
- **The board has three LEDs**: the blue one on that rail, the only one firmware
  influences, and the charger's red and green.

## Power rails and connectors

Read from the schematic, and measured on this unit where the text says so.
Sources:

- The schematic `schematic/Screen-4.7-S3-V2.4 24-12-03.pdf` in
  `Xinyuan-LilyGO/LilyGo-EPD47`, branch `esp32s3`, last changed by commit
  `e3c0a1aab2575d0f6bc6dcf15b0649b410a4f25d` (2025-12-12), SHA-256
  `dc38d925ff17...`; its revision matches this unit's silkscreen. It was read
  from a rendering, not a netlist: designators and values are as printed, and
  the few that are hard to read say so.
- LilyGO's board pinmap for the capacitive-touch V2.4,
  `https://wiki.lilygo.cc/products/t5-series/t5-e-paper/index/image/t5-e-paper-pin-en.jpg`
  (2025-02-27 in its metadata), which photographs the connectors with their
  silkscreen.

### Rails

| Net | Source | Present | Feeds |
|---|---|---|---|
| `VBUS` | USB-C, before the Schottky `D8` | only with USB plugged in | the charger; pins 2 and 4 of the 40-pin header |
| `5V` | `VBUS` through `D8`, or the battery through P-MOSFET `Q5` while `VBUS` is absent (3.7-4.2 V then) | whenever the board is powered | the LDO, through a 750 mA fuse |
| `VDD3V3` | LDO `U13` (printed "ME6217-3V3/RT9080-3V3") from `5V`, its enable tied to its input | whenever the board is powered | the ESP32-S3 module, the RTC (through `D3`, as `VCC_RTC` -- "The RTC" below), the 74HCT4094 (`VCC` and `OE`), the touch connector `P2`, the I2C pull-ups, the microSD slot, the button's pull-up; on this unit the sensors |
| `3V3` | `VDD3V3` through P-MOSFET `Q4`, switched by `PWR_EN` (NPN `Q2` pulls the gate) | while `PWR_EN` is high | pin 1 ("V") of the 4-pin connectors `P4`/`P5`, the blue LED `LED7` (through 2 kOhm), the panel's logic (`VDD` and `TEST/VDD+` on `P1`/`P7`), and the boost `U2` (LT1945): its `VIN`, and `SHDN1`/`SHDN2` through 100 kOhm |
| +22 V, -20 V | boost `U2` | while `3V3` is up -- see below | the panel; ±15 V derived from them by `U1`/`U6` (78L15/79L15), which also feed `U5` (LM358), the panel's `VCOM` |

`VBUS` is never a sensor supply: it is 5 V, absent on battery, and a sensor
module's pull-ups would put 5 V on the ESP32's I2C pins.

### Capacitance on the 3.3 V rails

Nominal values, read from the schematic at 600 dpi; a ceramic under 3.3 V of
bias holds less, by its package, which the schematic does not give.

| Rail | Part | Where |
|---|---|---|
| `VDD3V3` | `C45` 10 uF/10 V, `C46` 100 nF | `U13`'s output |
| | `C27`, `C28` 22 uF/10 V each | the module's `3V3`, pin 2 |
| | `C2` 4.7 uF/6.3 V, `C4` 100 nF | `U3`'s `VCC`, pin 16: the two beside it |
| | `C34` 100 nF | the microSD slot's `VDD` |
| | about 59 uF in all | (`C10`, 1 uF, is behind `D3`, on `VCC_RTC`; `C22` and `C13`, 4.7 uF, behind 100 kOhm on `CHIP_PU` and IO21) |
| | **on this unit 200 uF more**, across `C2` | "Identification" |
| `3V3`, switched | `C7` 22 uF/10 V, `C6` 100 nF | the LT1945's `VIN` |
| | `C23` 10 uF/6.3 V, `C24` 100 nF | the panel's `VDD` |
| | about 32 uF, and the sensor modules' own on a board as sold | `LED7` through 2 kOhm, `P4`/`P5` pin 1 |
| +15 V, -15 V | `C36` 33 uF/25 V (polarised) and `C53` 10 uF/25 V; `C56` 10 uF/25 V | behind the 78L15 and 79L15 |
| +22 V, -20 V | `C15`, `C5` 1 uF/35 V | the boost's outputs |
| `U13`'s input | `C41` 10 uF/10 V, `C42` 100 nF | behind the fuse |
| the battery's node | `C58`, `C43` 10 uF each, 100 nF beside each | `PY2` pin 1 |

**Why it matters: a rise of the switched rail can reset the chip.** `Q4` joins
the rail's 32 uF, at 0 V, to `VDD3V3`'s 59, and before `U13` can answer the two
share their charge: by the nominal values `VDD3V3` falls to about 2.1 V (an
ESTIMATE), under the brownout detector's 2.44 V. Then the boost charges its
outputs and the ±15 V capacitors, 0.4-0.5 A at the cell for about 10 ms.
Measured:

- **A board as sold does not survive it**: 11 resets in 12 rises of the rail
  really down (2026-12-21).
- **This unit does, since its rework**: 30 rises in 30 (2026-12-22), and every
  redraw's since phase 5a.

So firmware that lowers the rail must know which board it runs on:
`BOARD_SENSORS_ON_VDD3V3`. `Q4`'s gate is pulled down through `R24`, 1 kOhm, so
the rail rises fast; its gate net is also `Q3`'s. Which LDO is fitted (RT9080:
600 mA; ME6217: 800 mA) is not read.

**Under about 3.3 V at the battery the board draws 1.3 mA more, asleep too** (2026-12-25): none of it at 3.35 V,
0.7 on average some 50 mV lower, then all of it. Most likely the LDO, whose input is no longer above its
3.3 V output. ("The cut-off on a bench supply" in the log)

### The battery path

**Read from the v2.4 schematic**, rendered at 900 dpi; measured where it says
so:

- **`Q5`** (SI2301) joins the battery to `5V` while `VBUS` is absent: its gate
  is `VBUS`, held at ground by `R36` (100 kOhm) when USB is unplugged. With USB
  plugged in it is off, and `5V` is `VBUS` through `D8` (1N5819).
- **`Q3`** (SI2301) by the schematic also joins the battery to the LDO's input,
  behind the fuse, whenever `PWR_EN` is high, USB or not: its gate is `Q4`'s,
  which `R28` (100 kOhm) holds at the LDO's input until the NPN `Q2` pulls it
  low through `R24` (`PWR_EN` drives `Q2` through `D6` and `R22`, 10 kOhm;
  `R25`, 100 kOhm, holds its base low); its source is the LDO's input, its drain
  the battery, its body diode pointing from the battery to the LDO. **Measured,
  it puts no `VBUS` on the battery**: with USB and no cell the node reads 4.23
  V, the charger's float, with `PWR_EN` high and low alike (2026-11-22), not
  `VBUS` less `D8`'s drop. What it does on this unit, or whether it is fitted,
  is not known.
- **With USB in, the battery's node reads the charger, not the cell**: its
  float, 4.22 V, with a full cell and with none, and up to that while one
  charges. No voltage limit tells them apart. G1 says that USB is in, and the
  bar then shows no percentage. The voltage creeps up as a cell fills, which is where the bar's quarters
  on USB come from (`board_battery_charging_mv`, ADR 0057).
- **As sold, nothing tells the ESP32 where its power comes from.** The charger's
  `CHRG` and `STDBY` drive only `LED1` and `LED2`, `VBUS` reaches no module pin,
  and USB-Serial-JTAG sees a host, never a charger. On this unit G1 brings
  `VBUS` to IO10, an ADC1 channel and an RTC GPIO.
- **Nothing on the board protects a cell from over-discharge.** Between `PY2`
  and the load there are only `Q5`, `Q3` and the fuse; the HX6610S charges and
  does nothing else, and there is no protection IC. As a cell runs down the LDO
  drops out, the ESP32's brownout detector (`CONFIG_ESP_BROWNOUT_DET_LVL` 7,
  about 2.44 V on `VDD3V3`) resets it and it boots again, and nothing ever
  disconnects the cell. The only limit is a protection circuit in the cell's own
  pack, and **the owner's cells have none**: bare 18650s, SINC ISR18650, about
  2,500 mAh each. Only the firmware's cut-off and the owner remain: at 3.5 V the board
  sleeps until USB comes, the SCD41 with it (ADR 0054), and goes on drawing 0.27 mA of the cell, 6.4 mAh a
  day, and under about 3.3 V 1.6 mA, 38 mAh a day ("Capacitance on the 3.3 V rails", at its end).
- **The charger, by its datasheet** (LCSC C296208; read in extracted text, the
  original is Chinese): charge current 1200 V / `R19`, so 2.4 kOhm is **0.5 A**,
  which wants a cell of 500 mAh or more for 1 C; float 4.22 V with `VPROG` open,
  as it is here (`RT` and `R18` printed NC); `CHRG` and `STDBY` open-drain,
  `LED2` and `LED1` on the schematic, the red and the green of LilyGO's pinmap.
  It shuts down on a reversed cell; the rest of the board makes no such promise.
- **The connector**: the schematic prints `PY2` "2P-1.27MM", LilyGO's pinmap
  says JST-PH 2.0 mm and its photograph looks like one. Not checked on this
  unit. Pin 1 is the battery, silkscreen `BAT+`.
- **What the battery always feeds**, whatever the firmware does: `R35`, 100 kOhm
  from the battery to ground beside `Q5`, and the divider `R29`/`R32` (2 x 100
  kOhm, 1 %) -- about 63 uA at 4.2 V, 1.5 mAh a day.
- **The LDO** has its enable tied to its input through `R30` (100 kOhm):
  `VDD3V3` is up whenever there is power, and nothing switches it.
- **The user button `S4`** is IO21 (net `SENSOP_VN`), pulled up by `R8` (100
  kOhm) to `VDD3V3`, `C13` (4.7 uF) to ground, low while pressed: an RTC GPIO
  pulled up on the always-on rail, so a deep-sleep wake source. **But the pad's
  RTC side has a pull-down that is on by default** and reads as pressed against
  `R8`: `board_button_pull_up_asleep()` before a sleep, or it ends at once
  (seen 2026-12-24). The 0.47 s time constant makes its release slow.

### The 74HCT4094 (`U3`)

Fitted on this unit: a **74HC4094D** ("Parts read off this unit"); the name the
vendor's pin list and this file use is kept.

Matched against the order `epd_board_set_ctrl()` shifts the bits out in EPDiy's
`src/board/epd_board_lilygo_t5_47_s3.c` (the first bit pushed ends in `QP7`):

| Output (pin) | Net | Through | EPDiy bit |
|---|---|---|---|
| `QP0` (4) | `EP_LE` | 0 Ohm | `ep_latch_enable` |
| `QP1` (5) | `SMPS_CTRL` | resistor marked **NC** | `power_disable` |
| `QP2` (6) | `POS_CTRL` | resistor marked **NC** | `pos_power_enable` |
| `QP3` (7) | `NEG_CTRL` | resistor marked **NC** | `neg_power_enable` |
| `QP4` (14) | `EP_STV` | `R33`, 0 Ohm | `ep_stv` |
| `QP5` (13) | `PWR_EN` | direct | `ep_scan_direction` |
| `QP6` (12) | `EP_MODE` | direct | `ep_mode` |
| `QP7` (11) | `EP_OE` | direct | `ep_output_enable` |

The three resistors on `QP1`-`QP3` are `R6`, `R7` and `R21`, all printed NC;
which designator sits on which output is not legible, and does not matter. Three
consequences:

- **`PWR_EN` is the bit EPDiy calls `ep_scan_direction`**, which its board file
  describes as "repurposed as power enable of the touch controller / display
  supply. Kept set, as in LILYGO's driver": set at init, left set by
  `epd_poweroff()`. This is pin 13 of LilyGO's `README.MD` FAQ 1.
- **`power_disable`, `pos_power_enable` and `neg_power_enable` drive nothing on
  this revision.** `SMPS_CTRL`, `POS_CTRL` and `NEG_CTRL` run only to the 40-pin
  header, and the boost's shutdown pins are pulled up to `3V3`. So the panel's
  high-voltage rails are up whenever `3V3` is, and `epd_poweron()` and
  `epd_poweroff()` do not switch them.
- **`OE` is tied to `VDD3V3`**, so the outputs are always driven, and after
  power-up they hold whatever the register happens to contain until the first
  latch.

**Its strobe**: `STR` is the net `STR_IO0`, which the schematic puts on module
pins 27 *and* 16 -- IO0 and IO46, both strapping pins -- with `R46` (100 kOhm)
pulling it up to `VDD3V3` and the Boot button `S6` pulling it to ground.
Undriven, the strobe is high and the storage register transparent: the outputs
follow the shift register, which moves only on a `CP` (IO12) edge. So what keeps
`PWR_EN` as it was through a reset or a deep sleep is `CP` held still -- IO12
and IO13 are RTC GPIOs -- not GPIO0, which need not be driven at all.

The schematic also carries an unfitted option, in dashed boxes, that drives
`EP_LE` and `EP_STV` straight from IO48 and IO45 through resistors marked NC.
LilyGO's pinmap labels "STV IO45" and "LE IO48" describe that option; on this
unit EPDiy drives both through the register, and IO45 and IO48 stay free, as the
pin table above says.

### Connectors

| Ref | What it is | Pins |
|---|---|---|
| `P2` | 6-pin 0.5 mm FPC socket beside the RST button: **the touch panel's**, occupied by its flex | 1 GND, 2 INT (IO47), 3 SCL (IO17), 4 SDA (IO18), 5 `VDD3V3`, 6 NC. The only connector carrying `VDD3V3`. The bus's pull-ups are beside it ("Sensors on the bus"); INT has none, `N5` is printed NC |
| `P6` | 8-pin FPC footprint with a `T_RST` line, in a dashed option box | not fitted on this revision (absent from LilyGO's photographs) |
| `P5` | the white 4-pin connector, fitted | 1 `3V3` (switched), 2 IO15, 3 IO16, 4 GND -- LilyGO's "G 16 15 V". IO15/IO16 are **the microSD card's** MOSI and MISO: nothing may be connected to pins 2 and 3. The two resistor pads above it are empty on this unit; what they would join is not read, so pins 2 and 3 may reach nothing here |
| `P4` | a second white 4-pin connector beside `P5`: **fitted on this unit**, between `P5` and the microSD slot (LilyGO's photographs show the footprint empty) | 1 `3V3` (switched), 2 IO48 (net `MSIO`, through `R23`), 3 IO45 (net `SCLK`, through `R26`), 4 GND; `R23` and `R26` are 0 Ohm in a dashed option box, **both fitted on this unit** (by eye, and by continuity from `P8` pin 21 to the module's pad 25 and pin 23 to pad 26), so `P8` pins 21 and 23 carry IO48 and IO45 too; LilyGO's pinmap swaps the two names, not the GPIOs. **IO45 is a strapping pin** (it selects the flash supply voltage at reset): never put a pull-up on it, nor anything that might hold it high at reset |
| `P8` | the 40-pin header, "Raspberry Pi compatible" (`P3` is a second footprint for the same signals) | 1 NC; 2, 4 `VBUS`; 3 IO18 (SDA); 5 IO17 (SCL); 6, 9 GND; 7 IO47; 8, 10 UART0 RX/TX; 19, 21, 23, 24 MOSI/MISO/SCLK/CS -- `MOSI` is IO10 and `CS` IO39 (module pins 18 and 32), `MSIO` and `SCLK` are `P4`'s pins 2 and 3, so IO48 and IO45 on this unit: pin 23 is a strapping pin; 33, 35, 37 `NEG_CTRL`/`POS_CTRL`/`SMPS_CTRL` (undriven, above); the rest NC or GND. **No 3.3 V pin** |

**Two traps on the 40-pin header.** LilyGO's pinmap labels pin 3 "SCL(17)" and
pin 5 "SDA(18)": the schematic puts IO18 on pin 3 and IO17 on pin 5 (through
`R17`/`R20`, 0 Ohm), and so does the board's own silkscreen, "18" beside pin 3
and "17" beside pin 5. The schematic and the silkscreen are right; the sensors
run on them. And **pin 23 is printed `SCL`**: it is the `SCLK` net, IO45, not
the bus's SCL, which is pin 5. The rest of the silkscreen agrees with the table
pin for pin.

### Measured: the switched `3V3`

- **It rises with EPDiy's first write of the register, the blue LED with it.**
  EPDiy never lowers it. This firmware does, on this unit, after every drive of
  the panel (ADR 0043): the LED is lit only while the panel is driven.
- **The high-voltage boost runs whenever the rail is up**: +22 V and -20 V
  regulated, and the ±15 V from them, whether the panel is being refreshed or
  not (on the LT1945, `NFB1` -1.23 V and `FB2` +1.21 V). It is most of what the
  rail costs: 58 mA at the cell with the CPU awake, 64 with it asleep.
- **With the rail down, CKV, STH and CKH must be driven low.** Left as EPDiy
  leaves them they back-feed the rail's domain with 32.5 mA; the data bus feeds
  nothing.
- **Pressing RST lowers it**, until the firmware writes the register again. The
  likely mechanism, not verified: the strobe idles high, so the register is
  transparent, and in reset `CFG_CLK`/`CFG_DATA` (IO12/IO13) float.
- **A software reset does not**: the LED stays lit through `esp_restart()`
  (seen), which resets the CPUs and not the GPIOs. A panic's and the task
  watchdog's restart take the same path (read in ESP-IDF 5.5); there was no
  brownout at any of the four boots of the hangs tried on purpose.
- **PSRAM is left alone for the first 15 ms of a rise**
  (`BOARD_SWITCHED_3V3_INRUSH_MS`): the log's ring is held off it, and a redraw
  renders only then. Before this unit's rework the chip hung at a rise, until
  the interrupt watchdog reset it, while a log line was being written there;
  that PSRAM did not ride out the dip is how it reads, not proven.

### The sensor wiring this implies

The bus from the 40-pin header's pin 3 (SDA), pin 5 (SCL) and a GND pin. The
power:

- **On this unit from `VDD3V3`, at `C2`.** The sensors keep it through every
  reset and with the switched rail down. So after a reset of the ESP32 an SCD41
  that was measuring still is, and a BME680 keeps its configuration.
- **On a board as sold from `P5` pins 1 and 4**, since the touch panel occupies
  `P2`, the only connector with `VDD3V3`. The sensors then follow `PWR_EN`: off
  until EPDiy's init, power-cycled by RST and not by `esp_restart()`, and
  **while the rail is down they clamp SDA and SCL low and take the whole bus
  with them**, at some 0.13 mA a line through the pull-ups, by the values
  printed.

The firmware serves both: the display adapter comes first -- or, in a
`CONFIG_HAC_DISPLAY_NULL` build and the test app,
`board_power_switched_3v3_on()`, which writes the register without EPDiy -- then
the bus 50 ms later (`BOARD_SWITCHED_3V3_SETTLE_MS`), and each driver starts its
part over whatever state it finds ("Sensors on the bus").

### The sensor modules

- **BME680** (`chip_id=0x61`, `variant_id=0x00`): a purple T-shaped breakout
  with pads VCC, GND, SCL, SDA, SDO and CS and a level converter, matching
  TinyTronics SKU 003658 (BME680LVLCNV, the CJMCU-680 outline). It straps SDO
  high. Its calibration is the host model's (`BME680_MODEL_BOARD_CALIBRATION`).
- **SCD41**, read back from the sensor: a blue breakout marked "SCD41 CO2 IIC",
  Banggood product 2038457, option 6334266, with pads GND, VDD, SCL and SDA. The
  same listing sells a purple SCD40, which has no single-shot mode and a
  narrower range.

The enclosure research notes behind them are kept outside this repository
(`mechanical/common/research/sensors.md`, 2026-09-17).

### The RTC

- **The part is a BM8563** (marking `BM8563 2615CD`): Shanghai Belling's
  PCF8563-compatible chip, at the same address, `0x51`
  (`BOARD_RTC_I2C_ADDRESS`), with the same registers; the driver is written from
  NXP's datasheet. One difference is known: **its first tick comes a whole
  second after a start** (986-1,000 ms by its INT), where NXP's datasheet gives
  0.508 s. Its own datasheet is still to read.
- **Supply**: `VCC_RTC`, which is `VDD3V3` through `D3`, a 1N4148, with an
  MS412FE rechargeable lithium cell on the RTC's side of the diode. So the RTC
  runs whenever the board is powered and is not on `PWR_EN`: no reset and no
  deep sleep stops it.
- **The cell carries it through a power cut.** It read 2.98 V right after USB
  was removed, 2.83 V two hours later and 2.57 V after four days unpowered
  (2026-11-22 to 29), far above the 1 V or so the oscillator needs. Of nineteen
  cuts of up to 45 hours, seventeen cost the clock 0.9 s at most beyond its
  drift. **Two cost some 24 minutes, and the chip reported its time as valid**
  (VL clear); why is open.
- **It loses 20.85 ppm**, 1.8 s a day: the mean of 387 hourly comparisons with
  SNTP from 2026-10-21 to 11-08, steady over the days and the room's 22-25 C.
- **INT** goes to IO9 with a 10 kOhm pull-up to `VDD3V3` (`BOARD_RTC_INT_GPIO`):
  the open-drain alarm and timer interrupt. The alarm marks the RTC's tick on
  it, each falling edge stamped in an interrupt
  (`platform/esp32_t5s3/board_rtc_int.c`). IO9 is an RTC GPIO: a wake source for
  deep sleep.
- **CLKOUT** ends at `R38`, 10 kOhm to `VDD3V3`, and a test point. By default
  the chip puts 32.768 kHz out from power-on, some 165 uA into that pull-up
  whenever the board is powered, deep sleep included; the firmware switches it
  off at every boot (`boot_clock.c`).

The firmware keeps **UTC** in it, never local time, and takes its time at boot
only when it answers, VL is clear, the clock runs, the date decodes and is no
earlier than 2026. The network writes it every hour to the start of a second,
stopped and started so that its first tick falls on that second's end, and
measures its drift before and the landing after (ADR 0023).

### The microSD slot

- **SPI mode only.** The slot's DAT1 and DAT2 are not connected, so the card's
  4-bit SD mode is out of reach. CS is IO42, MOSI/CMD IO15, CLK IO11, MISO/DAT0
  IO16 (`BOARD_SD_*`).
- **Supply**: the card's VDD is `VDD3V3`, so it is powered whenever the board
  is, not switched by `PWR_EN`, and no reset power-cycles it.
- **Pull-ups**: 10 kOhm on three of the four lines; the one on MISO, `R14`, is
  printed NC. `platform/esp32_t5s3/adp_sd.c` enables the S3's internal pull-up
  (~45 kOhm) on IO16 instead, so MISO does not float with no card driving it.
- **Card-detect** (CD#) goes only to test pad `TP72`: nothing the firmware can
  read. A card's arrival or removal is not seen; the firmware tries to mount at
  boot, every minute while none is mounted, and at the console's `sd_mount`, and
  finds a card pulled out at its next access.
- **IO15 and IO16 are also `P5`'s pins 2 and 3** ("Connectors" above), and the
  card's.

The controller is SPI2 (`BOARD_SD_SPI_HOST`; SPI0/1 run the flash and the PSRAM,
the panel is on LCD_CAM), at 20 MHz (`BOARD_SD_SPI_MAX_KHZ`, ESP-IDF's default
for SD over SPI, a choice). A flush has taken up to 395 ms in two months, so
only the card's own task waits for the card. Idle it draws some 30 uA: an
inference, the probe having measured it together with the RTC's CLKOUT. The
filesystem is FAT12/16/32: ESP-IDF builds FatFs without exFAT, so a card sold
exFAT-formatted -- every SDXC, 64 GB and up -- must be formatted FAT32 on a PC
first. The firmware never formats a card.

## USB

The USB-C is the S3's own USB, with no bridge: one internal PHY that serves
USB-Serial-JTAG -- the console, the log, esptool -- or USB-OTG, which lends the
card to a PC as a disk (ADR 0036), never both.

- **A PC's terminal resets the board when it opens the port**, also when it
  reopens it by itself after the USB disk, or after the cable was out: `previous
  reset reason=usb`. The S3 has no bit to refuse this. Close the terminal before
  lending the card or pulling the cable. `scripts/board.sh monitor --no-reset`
  opens the port of a running board and leaves it running ("The board from WSL"
  in the log).
- **USB-Serial-JTAG does not run in light sleep**: a firmware that sleeps must
  stay awake while a host holds the console.

## The touch controller

A **GT911**: product ID `911`, firmware 0x1060, configuration version 0x42 for
540 x 960, portrait, two touch points, INT on a falling edge. It is on the
shared bus and on `VDD3V3`, through the flex at `P2`.

- **Its address is `0x5D` or `0x14`.** It takes one or the other from INT's
  level at its own power-up, while GPIO47 floats, and an ESP32 reset does not
  reach that latch. Both come up on this unit, `0x5D` in some four boots of
  five, so the driver looks at both, with address-only probes.
- **Its frame**: X and Y swapped, then Y mirrored (`BOARD_TOUCH_*`), confirmed
  by a finger at each corner.
- **Asleep it refuses its address**, and an ESP32 reset does not wake it. A
  pulse on INT does; it answers within the 50 ms the driver waits.
- **Awake it draws 5.0 mA.**
- **GPIO47 is not an RTC GPIO**: a touch can wake the chip from light sleep,
  never from deep sleep.

## Sensors on the bus

| Device | Address | Where it comes from |
|---|---|---|
| SCD41 | `0x62` | the part's only address (Sensirion SCD4x datasheet v1.7, Table 8); nothing on a module changes it |
| BME680 | `0x77` | SDO high, as this module straps it (Bosch BME680 datasheet, "I2C interface"). `0x76`, SDO low, stays named, for a module strapped the other way |
| RTC | `0x51` | "The RTC" |
| GT911 | `0x5D` or `0x14` | "The touch controller" |

Every boot scans the bus and logs what answers beside what `board_config.h`
expects (`I2C_SCAN` lines, `i2c_scan` at the console). An address does not name
a part: the drivers read the parts' own identities back.

**An SCD41 sent `power_down` is woken by any command**: it refuses that one and
answers within 2 ms, with no `wake_up`, which its datasheet does not say. The other
devices' traffic leaves it asleep, and so does a scan, whose probe it acknowledges.
("What the SCD41 does where its datasheet is silent" in the log)

**The bus runs at 100 kHz.** Nothing needs more: the SCD4x moves about a dozen
bytes every 5 s. And nothing shows that it could take fast mode's 300 ns rise
time. The board's pull-ups, `N6` and `N7`, are 10 kOhm each from SCL and SDA to
a node fed from `VDD3V3` through `N8`, printed 10 kOhm: about 20 kOhm a line by
the schematic, not confirmed on the board. Each sensor module adds its own, and
the sensors hang on wires from the 40-pin header. An estimate, not a
measurement: 20 kOhm in parallel with a module's 10 kOhm (a common value,
unconfirmed here) and 100 pF of wiring rise in about 0.6 us -- inside standard
mode's 1000 ns, twice fast mode's limit. Raise the rate only with the pull-ups
read off the modules and the rise time seen on a scope.

**After a start the SCD41's temperature and humidity are wrong for minutes**, its CO2
is not: 1.1 C low and 3 % RH high after twelve minutes or more without power, 1 C
high after a shorter cut. The driver withholds the two for 4 minutes, CO2 for one, so
the screen's number moves with them from the BME680's second reading, five minutes in; what is
left then is 0.3-0.4 C. A sensor that a reset left measuring, as
every reset but a loss of power does here, goes on and owes only what is left of the 4 minutes,
which count from the start of its measurement and not from its power's. ("The SCD41's
warm-up" and "Ten minutes of one temperature" in the log)

**In single shots the SCD41 reads 4.0-4.4 C less and some 9 % RH more** than the BME680 beside it, where
its periodic measurement is within 0.3 C and 1 %: its own offset of 4 C stands for a warmth that a shot in
minutes does not bring about. So its readings of the two modes are never set against each other (ADR
0049). ("The SCD41's single shots" in the log)

**CO2 is rougher on a battery than on USB**: a single shot scatters by some 30 ppm about the room's course, and the periodic mode, whose value the sensor smooths, by 6 to 9. No other reading is.
("CO2 on a battery, and why it is less smooth" in the log)

**BSEC's first reading after a start would be wrong too**: 0.5 C low, 2.5 % RH high, IAQ far too
good, by the burst that conditions the heater 3 s before it. The driver takes temperature and
humidity from the measurement before the burst, and withholds gas resistance and IAQ until the
second reading, five minutes later. ("BSEC's first reading after a start" in the log)
**Two starts within seconds defeat that**: the second measures a sensor the first one's burst has
just heated, and shows some 2.6 C too much for five minutes. So after a flash, which resets the
board, no reset at once for the log's sake.

**Each driver starts its part over at `init()`**, whatever the reset was, but for
an SCD4x found measuring by the first one, and waits its power-up time before the
first transfer. The SCD4x's (30 ms: its datasheet v1.7, Table 7, maximum) stops the
periodic measurement and reinitialises; it logs the serial number, the variant,
whether the sensor was still measuring (`found_measuring`) and whether it was left to
(`goes_on`; then without the first two, which it does not tell). The BME68x's (2 ms: BME680 datasheet, Table
1, `t_startup`) resets the sensor through Bosch's `bme68x_init()`; it logs the
chip, the variant and the calibration (ADR 0015, 0016).

## Per-row signal sequence (STH, CKH, CKV, LE)

A wiring fact in the same category as the pin table, the GRAY4 nibble order and
the pixel clock: what the panel requires, not how anyone's code is arranged. The
vendor's prebuilt demo (`firmware/T5-ePaper-S3_demo_250901.bin` in
`Xinyuan-LilyGO/LilyGo-EPD47`) renders correctly on this panel, which makes the
sequence its driver produces a known-good reference for this glass: any driver
for this board has to reproduce it. EPDiy does, in hardware: the line start and
the latch through the LCD_CAM peripheral, CKV through RMT (ADR 0007).

**STH is a per-line start pulse generated by the LCD_CAM peripheral, not by
software.** The reference reaches this by routing STH to the ESP-IDF i80 bus's
**D/C** pin (`esp_lcd_i80_bus_config_t.dc_gpio_num = STH`) and issuing each row
as a transaction *with* a command phase — `lcd_cmd_bits = 10`, `dc_levels = {
idle 0, cmd 1, dummy 0, data 0 }`, and a transmit call that passes a real
command value rather than "no command". Per row, on the wire, that produces:

1. **STH high** for one 10-bit command phase — ten CKH clocks, ≈1 µs at the 10
   MHz pixel clock.
2. **STH low** for the entire pixel-data phase that immediately follows, clocked
   out on the same CKH train with no gap.
3. **STH low** at idle between transactions.

The load-bearing part is not STH's polarity during the data — it is that STH's
falling edge sits a fixed, hardware-generated ≈1 µs ahead of the first data
clock, on the same clock train, with no software scheduling in between.

**CKH** is the i80 bus's write strobe (`wr_gpio_num`) and carries both the
command and the data phases continuously.

**CKV** is pulsed *between* the row latch and the data transfer, and is low
while the pixel data is clocked in. **LE** (latch enable) pulses through the
74HCT4094 config register after the previous row's data transfer has completed
and before CKV advances the gate — the order per row being: wait for the
previous transfer to finish, pulse LE, pulse CKV, then start the next row's
transfer.

So a driver that keeps STH under software control cannot reproduce step 1,
whatever its settings: its falling edge comes before the data by a
software-scheduling interval of unknown and variable length, not by ≈1 µs of
clocked command phase. Whether the panel would tolerate that is not established;
every attempt to drive it so left the glass blank. And one that holds CKV high
across the data transfer is inverted against this sequence.

## What the panel shows

- **The vendor's warning**: the panel must not be partially refreshed for an
  extended period. Doing so leaves residual ghosting and causes irreversible
  damage. `max_partial_refreshes_before_full` in `ports/port_display.h` carries
  it: **10** here, the owner's choice within what was seen (ADR 0019). Nothing
  shows from 50 cm through 40 partial refreshes; close up, light outlines of
  earlier digits appear from the 11th in the worst realistic pattern (ADR 0008).
  While a full refresh waits for the panel's minimum interval, partial ones go
  on, to 20 at most; the diagnostics screen's own redraws are not counted while
  it is up (ADR 0038).
- **From page to page of the menu nothing counts them** (ADR 0034, amended). Traces of the pages before stay, most of all stripes on the graphs, from the vertical marks and the curve; by the
  owner's eye they do not hinder the reading (2027-01-01), after visits of up to 85 in a row. Home clears them with a full one.
- **A partial refresh costs by its rows, never by its area**: about 0.24 s and
  1.8 ms a row. A full one takes about 1.8 s: the vendor's clear, 1.21 s, a
  difference pass of 0.11 and a draw from white of 0.43-0.46 (ADR 0035).
  `platform/host/epd_emulation.h` has the figures, and the simulator plays them.
- **Sixteen levels, and the lower seven black or nearly**: 1 to 6 are within 5 % of
  the way from black to white, 7 at 6 %, 8 at 9, 9 at 13, 10 at 24, 11 at 43, 12 at
  59, 13 at 75, 14 at 95 (RAW photographs, 2026-12-28; ADR 0013, amended). So a
  grey that is to be seen as one is 8 or lighter. **On a white screen the middle ones are
  lighter still**, 10 at 35 to 48 %, and thin signs fade first. Photographs are prepared
  for the nominal greys.
- **Residue follows edges, and shows only in greys.** Under the full refresh
  before ADR 0035, fine patterns and moving digits stayed legible on a mid-grey
  drawn over them through several full refreshes, never on black or white, and
  faded in time. Under the present one the owner has seen no trace of the screen
  before; the greys are still to be looked at.

## What it draws

At the cell, by a Power Profiler Kit II on this unit, 2026-12-19 to 24 ("The
power probe on the board" in the log; `docs/phase-5-plan.md` has the energy
model made of these).

| State | mA |
|---|---|
| The firmware on a battery as it is: awake, Wi-Fi associated, the rail down between flushes | 78.5 -- some 32 hours on 2,500 mAh |
| ... of which the CPU awake | 36 |
| ... the SCD41's periodic measurement | 13.4 |
| ... Wi-Fi in modem sleep | 10.6 |
| ... the touch controller awake | 5.0 |
| ... BSEC's heater every 3 s, as it was then; every 300 s since (ADR 0049), not measured | 1.7 |
| The switched rail up, on top of anything | 58 awake, 64 asleep |
| Automatic light sleep while awake | 35 less |
| Light sleep, the rail down | 2.9-3.1 |
| Deep sleep, the rail down, CLKOUT off | 0.39-0.42 (2026-12-24); 0.81 on 2026-12-22, likely with the RTC's INT held low, which is 0.33 |
| ... the SCD41 sent `power_down` | 0.13 less: 0.267-0.270 (2026-12-25, 3.35 to 3.9 V) |
| ... the battery under about 3.3 V | 1.3 more |

| Action | Charge |
|---|---|
| A wake from deep sleep, before the firmware does anything | 4.7 mC in 0.11 s |
| ... with a look at the SCD41's temperature and humidity | 7.1 mC in 0.18 s |
| A full refresh | 49-70 mC |
| A partial refresh of a number | 12 mC |
| A rise of the rail | 5 mC, 0.8 A at its peak |
| Both sensors measured from a battery wake, the rail down | 93 mC in 5.7 s, some 57 of it the SCD41's single shot |
| A report from cold: radio up, join, an MQTT session, a state, radio off | 325 mC in 7 s |
| The battery firmware's wakes, boot and all (2026-12-24, "The battery mode on the board"): a look | 20 mC in 0.4 s |
| ... CO2 measured; with the BME680 | 116 mC in 5.6 s; 160 in 5.8 |
| ... on top, a partial redraw of the readings; a full one; a report | 114-130 mC; 253; 420-530 |
| A write to the card | 3 mC, 11 from cold |

## The broker's ACL

The Pi's `/etc/mosquitto/acl` gives the boards' user, `hac-board`, `pattern
readwrite homeair/%c/#` and `homeassistant/+/%c/#`, `%c` being the client id,
which is the device id. The firmware needs all of the second since 2026-12-31: its own entity in Home
Assistant is an `update`, no sensor (ADR 0067). Whoever offers it a firmware needs a user of their own, `topic write
homeair/+/firmware/offer` (`scripts/offer_firmware.py`). Home Assistant's own writes `homeair/+/firmware/install`, which this ACL lets it (seen 2026-12-31). **A config outside the ACL is lost in silence**: mosquitto drops it and
acknowledges it all the same (seen 2026-12-27). **So a new board needs nothing at the broker**: the same
image, the same user, topics of its own. mosquitto applies a `pattern` to every
user, so any of them could write a board's topics by connecting with its id.
Left so on purpose, the owner's decision of 2026-12-26: lines naming each board
would close that, and a board whose lines were forgotten would say `online` with
nothing in Home Assistant. ("MQTT on the board" in the log)

## Memory budget

The firmware with BSEC, Wi-Fi and MQTT, 2026-12-23 (ELF `1e32848a7...`), from
its own log lines. The image is 1.46 MB of the 4 MB app partition.

| At | Internal RAM free | PSRAM free |
|---|---|---|
| `app_main()`'s start | 285,611 | 8,058,508 |
| EPDiy up | 143,635 | 7,021,416 |
| the station and MQTT set up, the radio off | 73,667 | |
| the card mounted, every task made | 53,863 | 6,683,376 |
| an MQTT session up | 42,215 | 6,682,236 |
| the least until then, over that day's boots | 32,343; 22,627 in one that was installing an update | |

- **Internal RAM is the scarce one.** EPDiy takes 142 KB of it, Wi-Fi about 34
  KB static and 68 at run time, an MQTT session about 10. So whatever is large
  goes to PSRAM explicitly (`MALLOC_CAP_SPIRAM`), above all the 253 KB frames:
  the display adapter logs which heap its framebuffer came from. An allocation
  that lands in internal RAM by accident works until Wi-Fi claims its share, and
  then fails far from its cause.
- **A week later it is scarcer**: with a session 31,303 bytes were free on 2026-12-30, and 27,831 at the least, of
  275,079 at the start. The history of the readings is none of it: the evening before it was the same.
- **The dump of a crash costs 4 KB of it** (ADR 0063), since 2026-12-30: 27,483 bytes free with a session, 23,295 at the least.
  With the card on the screen (ADR 0064) it was 26,687 and 22,755 the same day, and with the network's settings kept on the board (ADR 0065)
  24,923 and 21,427.
- **Since 2026-12-31 the Wi-Fi driver has the fewest buffers** that Espressif names for this chip (ADR 0032, amended; ADR 0066), and a session leaves 35,227 bytes
  free, 31,135 at the least. The least of all is beside a phone on the board's own access point, while it is sent a page: 11,827. Under the buffers of before it was 267, and the card could
  not be written.
- **Firmware over the network** (ADR 0067) costs 1.4 KB of it for good: 33,823 bytes free with a session, 29,955 at the least. While an image comes in
  8,731 are left at the least, some 21 KB less: 6 for the task's stack, the rest the connection's and the radio's. The image itself lies in PSRAM meanwhile, 1.8 MB of 6.6 free.
- **A flash that is written and a radio that receives do not go together**: no packet is taken while a sector is erased, some 50 ms, and TCP's waits grow over what is lost. 1.7 MB came at 6 to 22 KB/s beside the
  writing and at 330 to 366 without it (2026-12-31). What is large is fetched into PSRAM first.
- **The menu in tiles** (ADR 0058, amended 2026-12-31) takes 1 KB more of it for good: 32,847 bytes are free with a session, 28,787 at the least (2026-12-31).
- **"IRAM 100 % used" in `idf.py size` is not a shortage.** IRAM and DRAM are
  two views onto the same DIRAM pool on the ESP32-S3: whatever IRAM does not
  claim becomes ordinary heap. The DIRAM left free is the number to watch.
- **The stacks**: the least that each has had left stands beside its size, in
  `apps/firmware_esp32/main/main.c` and, for esp-mqtt's, in
  `platform/esp32_t5s3/adp_mqtt_limits.h`; `app_main`'s, 2,992 bytes of 6,144, only
  here. The scarcest is the card's task's, 1,304 of 6,144, while refusing an
  update in October. Every task logs its own as it falls (`stack low-water mark`).

Matter will claim its share of both: measure again when it lands (phase 7).

**The flash**, 16 MB (`apps/firmware_esp32/partitions.csv`): two app slots of 4 MB; then, since 2026-12-30, 1 MB of the readings' history,
1 MB for a crash's dump, of which one takes 30 KB (ADR 0063), and 5.9 MB unused. A table comes over USB alone, never with an
update (ADR 0062). This board has the present one.

## Open items

What the board has still to show, and what is the owner's to decide. In
brackets, the entries of `board_log.md` that say more. A settled item leaves
this list: its result goes into the sections above, and how it was found into
its entry.

**The sensors**

- **Temperature and humidity against a reference beside the device, for days.**
  It gives `HAC_BSEC_DEVICE_HEAT_C` its value, 0 until then, and says whether
  the SCD41's own 4 C offset suits this board, and what lowering the rail did to
  the air around the sensors (requirements 12). Days, not an hour: the two
  sensors' own difference wanders between -0.1 and 1.0 C. ("BSEC on the board",
  "Phase 3c's measurements", "USB sensed and the rail down")
- **The SCD41 in outdoor air, and its CO2's warm-up**: `SCD4X_CO2_WARMUP_MS` is an
  ESTIMATE until a run with it at 0. ("Phase 3c's measurements", "The SCD41's
  warm-up")
- **The supply at the BME680 itself**, behind its module's regulator: BSEC's
  configuration assumes 3.3 V, and near 1.8 V would call for another. ("BSEC on
  the board")
- **Whether 50 is the right boundary** between IAQ's "Excellent" and "Good" in a
  room that rests at 51-53. The owner's (ADR 0021). ("BSEC on the board")
- **IAQ's scale after a restart**: one moved it by some 20 points, and fourteen hours did not bring
  it back; how long it takes is not known. To try on the host: a start's two measurements kept from
  what BSEC learns by. ("BSEC's first reading after a start")
- **IAQ after an airing**: its first reading was worse six times in seven, by up to 49 points, in fresher and
  drier air, and the next one better than before the airing. Whether to withhold it is the owner's. ("The
  battery mode on the board")
- **IAQ's accuracy fell from `high` to `low` for eight hours** of an ordinary day, and only bad air brought it
  back: how often it does. ("The battery mode on the board")
- **Days of BSEC every 300 s**: its accuracy kept through a power cut as it was through
  restarts and an update; no call late at a full redraw.
  ("BSEC every 300 s, its state kept")
- **What the SCD41 refuses while it is busy**, its address or the command byte:
  `adp_i2c`'s log at DEBUG tells. ("What the SCD41 does where its datasheet is
  silent")
- **The test app right after the firmware**: the SCD41 is still measuring then, and `port_sensor`'s contract gives up on it after
  2 s, where its next reading may be 5 s away. The suite's to mend, not the driver's. ("The history of the readings")
- **The bus's pull-ups as fitted, and its rise time.** 100 kHz until they are
  known. ("Whether the I2C bus has external pull-ups")
- **An address-only probe that one time in 2,500 finds a device where there is none.** ("Addresses that a scan
  of the bus finds and nobody has")
- **The BME68x's other estimates**, which matter only to a build without BSEC.
  ("The BME68x's estimates")

**The clock**

- **What stops the RTC in some power cuts**: two of nineteen cost it some 24
  minutes, and it reported its time valid. Every boot after a cut logs its
  comparison with SNTP by itself. ("Time from the network on the board")
- **Whether this chip's first tick, a second after a start, should be the
  default** instead of the datasheet's 0.508 s, so that a boot's first write
  lands too. The owner's (ADR 0023). ("Time from the network on the board")
- **A boot with nothing in the RTC**: `rtc_stop`, then all power off, and no
  `time_set` after. ("The RTC on the board", "Time from the network on the
  board")
- **`now_ms()` across a deep sleep** in a cold room and a warm one: at 21-24 C it runs 0.2 % fast, 0.6 s in
  BSEC's 300, of the 18.75 that it allows (2026-12-24, 28). ("The battery mode on the board")
- **The RTC alone on a battery**, 1.8 s a day behind until SNTP is asked again: 2.3 s after 30 hours, seen.

**The panel**

- **Ordinary days with the budget of 10**, by eye: outlines, residue in greys,
  stripes in white. And how many full refreshes they take: 40 a day by an
  ESTIMATE, against 21 under a budget of 20 partials; a quiet night and morning
  had 4 in 14 hours. ("BSEC's first reading after a start", "The vendor's full
  refresh", "Residue that survives full refreshes", "Vertical stripes in white
  after a full refresh")
- **Photographs prepared for the greys as measured now**, `image_gen.py prepare`'s
  default again, beside the nominal greys that the photo frame has: which look
  better is the owner's. ("How light each grey level really is")
- **Level 4 on the menu and the other screens** (`INK_SECONDARY`), meant as a grey
  and black to the eye since ADR 0035: whether anybody misses it.

**Power**

- **The gauge's table**, an ESTIMATE until a cell is run down with the finished
  firmware: phase 5g. Its 0 % belongs at the cut-off, where today's has 3. ("The battery gauge on the board")
- **What the owner's cells really hold.** One was empty after three hours in November, four times, so
  some 0.4 Ah by an ESTIMATE; every figure in days here is for 2,500 mAh. ("The battery gauge on the board")
- **Whether the 15 ms without PSRAM after a rise of the rail** are still needed
  since the rework (`BOARD_SWITCHED_3V3_INRUSH_MS`): nothing has run without
  them. ("A reboot loop when the switched `3V3` comes up")
- **What a battery redraws and reports for**: in a day with people about 273 redraws and 112 reports, where the
  recorded days had 115 and 85, and by the charges known 2.3 mA and 37 days of a cell, an ESTIMATE. The
  redraws' deltas for CO2 and IAQ twice as wide, as the reports' are, would save some 0.15 mA. Ten minutes between
  two reports, not four (`REPORT_BATTERY_MIN_INTERVAL_MS`, an ESTIMATE), would save 0.2 and hide short airings
  from Home Assistant. Left as they are for now, the owner's, 2026-12-26; a cell run down will say what a
  day really costs. ("The battery mode on the board")
- **The SCD41's temperature offset in single shots**: 4 C too much there, so that with the BME680 failed a
  battery's device shows its temperature four degrees low. Whether to set it for each mode is the owner's.
  ("The SCD41's single shots")
- **A look that takes the sensor's own warmth for a change**, 2 of the first hour's 3 and at the most 8 of a day's
  85: a shot soon after another reads 0.1 C high. What counts as moved there is the owner's. ("The battery mode on
  the board")
- **The deep sleep's parts still to see in the firmware** (ADR 0051): BSEC's record found after the update
  to it, now read by `adp_storage.c` under the same name; `assume_shown()` on the glass, a partial
  refresh over a frame drawn again.
- **The battery mode's own parts** (ADR 0053), after its first hour, a night and a day, 1,377 wakes:
  - the panel driven as before after a crash in a wake;
  - from which length light sleep pays (`BATTERY_REST_SHORTEST_LIGHT_MS`, an ESTIMATE);
  - what a wake does in the 0.15 s after `to deep sleep`, a third of a look's length, and the card's
    listing of `data/` with a year's files;
  - what of a report's 420-530 mC is DHCP's 3.2 s;
  - USB plugged in during a lean wake, which restarts;
  - the owner's: CO2 with the stale mark for the first 5 s after USB is plugged in, its last reading judged by
    USB's 30 s and not by the battery's pace it was taken at. ("The SCD41's start that failed at a USB plug")
  - the sign that touch works (ADR 0025): black on USB from the first seconds, grey with `touch_sleep`,
    black at once after a press of the button and grey before the sleep. The line across it, for a controller that does
    not answer, is seen on the host alone, and the flex is not to be pulled out for it.
- **A panel that fails on a battery** (ADR 0044 and 0053, amended): tries an hour apart, and an update that sleeps
  unconfirmed. On the host alone, and not to be brought about on purpose. ("The battery mode on the board")
- **A wake that has drawn and waits for a measurement due within 20 s stays awake for it**, without light sleep: 15 s
  and some 0.5 C, twice in 1,877 wakes. A button held then waits as long for its sign. Left as it is while it is that
  rare. ("The battery mode on the board")
- **The cut-off on a cell run down** (ADR 0054): the last frame at 3.5 V for ten minutes, `power mode
  mode=critical`, `source powered down source=scd4x status=ok` and `to deep sleep timer=false` in the card's
  log, how far the last reports and redraws sag the cell, and what the board draws then; the button, which
  must change nothing; and the next USB plug: the home screen and the network back, `sensor ready ...
  woken=true`, and CO2 a minute later. 5g's discharge can be the run. From a bench supply
  all of it came as it should, with the new limit too, but for the USB plug and the sag, which take a cell. ("The
  cut-off on a bench supply")
- **A boot after a brownout on a battery that reads low**, taken for an empty cell at once, against a worn
  cell's reboots (ADR 0054): the owner waits for the run on a cell, which shows how far it sags.
- **A connection that the broker's host refuses at once still costs both attempts their 6 s**, 12 s of radio and some
  1.2 C by an ESTIMATE: `port_telemetry` says only that there is no session yet, not that an attempt is over. Whether
  that is worth a word more in the port is the owner's. ("The battery mode on the board")
- **A battery's reports with the CO2 of the same wake** (ADR 0052, amended), but the first after USB: 46 of 46 so
  far, two nights among them; over a day with people about, none later than 15 s after a measurement of it. ("The battery
  mode on the board")
- **Two or three shots in a row where a battery takes one** (Sensirion, datasheet v1.7, 3.11), for a smoother CO2 without a delay: 30 ppm of scatter would be 21 or 17, for some 0.11 or 0.28 mA of 2.5, ESTIMATES,
  and the self-calibration's periods doubled or tripled. A mean over several wakes is refused, for it would be late. Nothing is wrong without either; whether it is worth it is the
  owner's. ("CO2 on a battery, and why it is less smooth")
- **The battery's policy** (ADR 0052):
  - the first week's lowest CO2, which should be fresh air's
    (ADR 0053): 345 ppm once in the first two days, 425 and more in every later airing. Whether its looks count as
    shots is Sensirion's to say;
  - whether 4 minutes are enough after USB is pulled out (`SCD4X_RHT_WARMUP_MS`): the one first shot seen, at
    4.5, was some 0.5 C warmer than those at rest, in a room about to be aired;
  - a battery's session at the broker: every message there before the goodbye. No will is published after
    the radio is off, by a day in Home Assistant.

**The network**

- **Home Assistant's long-term statistics over unattended days**, for every
  measurement and without an issue: the acceptance of requirements 16, "Phase
  3". It takes a Home Assistant that is awake for them: the owner's runs on a PC that sleeps, and has nothing of
  the hours it slept. ("MQTT on the board", "The battery mode on the board")
- **Wi-Fi gone for an hour**; and whether an attempt the access point refused
  should reset the backoff, since the point is there. The second is the owner's.
  ("Wi-Fi on the board", "MQTT on the board")
- **The network and the broker kept on the board** (ADR 0065), given at its console on 2026-12-30 by the script: a password typed by hand. ("The
  network's settings on the board")
- **The network set up from a phone** (ADR 0066), accepted by the owner on 2026-12-31 with their Android; still to be seen: an iPhone, a phone without WPA3, two at once,
  on a battery, on a board without a network, and what the web server's task leaves of its stack after a form. ("The network set up from a phone")
- **A session that drops young**, and the growing waits after it. ("The
  reliability fixes on the board")

**The card, USB and updates**

- **The USB disk's other endings** -- the PC asleep, a charger, the cable pulled
  on a battery --, its throughput, and a second session in one boot. ("The card
  as a USB disk on the board")
- **A crash's report** (ADR 0063): a board whose partition table is older, and one that nobody provoked. ("The report of a crash")
- **Firmware over the network** (ADR 0067): an image fetched, installed and confirmed, 39 s from a tap and 41 from Home Assistant's button, a forged signature, a wrong hash, a server that breaks off and one that does not answer are seen; and so are four releases from
  the Pi, `v0.6.2` to `v0.6.5`, the last from the menu's tile; still to be seen is one on a battery, from a lean wake. ("Firmware over the network")
- **A second board**, the owner's, not assembled yet: the image is built for this unit's two modifications ("Identification"), and `scripts/offer_firmware.py`
  offers it to every board that the broker knows. A board as sold would reset as its switched rail rises and take a floating IO10 for the USB sense. So
  either it gets both modifications before it gets this firmware, or the two facts become the board's own instead of the image's; until then `--board` names who is offered one.
- **Firmware from the card**: an older image back, and the version in Home
  Assistant after it. ("Firmware from the card on the board")

**The screens and the loop**

- **The home screen in icons** (ADR 0057), accepted by eye on 2026-12-27; what an evening does not show ("The home
  screen in icons" in the log):
  - the trace that a changed digit leaves, barely to be seen on that evening: whether it grows over the ten partial
    refreshes of the budget, and is gone after the full one;
  - a stale number's grey beside the names', and what it leaves behind at the next partial refresh;
  - USB's trident for hours on a PC's cable, `APP_CORE_PC_GONE_AFTER_MS`, 3 s, being a CHOICE;
  - on USB: an empty battery for the first minute after a boot, then about how full the cell is, and never fewer while USB
    stays in. `board_battery_charging_mv` is an ESTIMATE from one tired cell;
  - on a battery: a grey cloud in the first frame after a power-on, a tick after the first report, and "!" after
    one that failed, with Wi-Fi crossed out if that was why;
  - on a battery: how many redraws a day bring the tick back with no number changed: 15 by the recorded days, an
    ESTIMATE, 2 in a night of six hours and 5 in one of eight;
  - on a battery: whether three dots still say something when they stand most of the time, 71 % of that night. The
    owner's;
  - from -67, -75 and -82 dBm the Wi-Fi's arcs, a CHOICE: whether they say what the rooms of this house do. Where the
    board has been so far it has -52 to -74 dBm, -60 in the middle, so three arcs nineteen times in twenty.
- **The three styles** (ADR 0060), accepted by the owner on 2026-12-28 ("The three styles on the board" in the log); what
  an afternoon does not show:
  - the cards by themselves, for they are the default: whether days of partial refreshes beside the grey ground, or a full
    one over it, leave a trace;
  - a grey after a partial refresh, for what was photographed was a full one. The bar's above all, level 11: what is off
    or out of reach there turns grey and black again by partial refreshes alone (ADR 0057, amended 2026-12-29);
  - the bar as the owner drew it (`docs/status-bar/`): the trident told from the memory stick at a glance, the white
    around a full battery's charge, and its round corners at 23, 50 and 87 %;
  - a stale number at 10, as nothing was stale that day;
  - a choice of layout, style and unit after a restart, an update and a deep sleep: the log does not name what a boot has
    read, so it is the owner's to see.
- **The history of the readings** (ADR 0062), recorded since 2026-12-30, its graphs accepted by the owner that day ("The history of the
  readings" in the log); still to be seen:
  - how long the glass takes from a tap: 1.3 s for a graph that opens from the page "Sensors" and 1.9 from home, with a day of records (2026-12-31); a week's, which is 160 KB of flash, once there is a week, a month's, 690 KB, and a stretch far back, up to a megabyte;
  - a finger between two readings, and whether anybody finds without being told that a reading answers;
  - on a battery: a record for each wake that measured, and the ring's end after a sleep;
  - a sector's erasure, every four hours on USB: whether anything shows of the some tens of milliseconds.
- **The languages** (ADR 0061), on the board since 2026-12-29 and working, by the owner ("The languages on the board"); one by one
  still to be seen:
  - the page of them: a tap on each, and the menu's globe told for what it is by whoever cannot read the word;
  - the pictures on the menu's tiles (ADR 0058, amended), accepted by the owner while they stood before its lines, but not yet asked of anybody who has
    to guess them;
  - the diagnostics as one table (ADR 0041, amended): its columns, the lines of the card and of the power, the clock at the end
    of the power's, "ejected" and "lent to a PC" in the card's;
  - letters with uprights of one thickness, and the small rings of the percent and the degree (ADR 0057), by whoever saw them uneven;
  - the icons drawn for each of their sizes and the service screens in Roboto (ADR 0057 and 0060, amended 2026-12-29), on the board
    since that evening: whether the white between the gauge's marks, the thermometer's walls, a face's eyes and the drop's light
    stays open, on white and knocked out of black; the palette, told for one; the bolt with two bars; the thin lines of the diagnostics' values, 30/440 in the grey of 4, beside their
    names; the round corners of the large battery and of the update's bar; and what a partial refresh leaves of them, the update's
    percentage above all, whose digits change in place;
  - the comma of the large numbers, raised by a twenty-fourth of their size, at a glance and close up;
  - Cyrillic and Lithuanian letters at the sizes of names and words, "ў", "ї" and "ė" above all, whose marks are thin;
  - the choice after a restart, an update and a deep sleep.
- **The menu in tiles** (ADR 0058 and 0062, amended 2026-12-31), on the board since that day ("The menu in tiles" in the log); to be seen:
  - quick taps, a second one before the first page stands: it goes by what the glass showed;
  - whether a button that is off is told from one that is not at a glance, a grey frame from a dark one: the arrow at the last page, the stripes at home while touch is asleep;
  - whether the way in the header is taken for one, and "Menu" tapped to go back; whether anybody taps the page's own name, which does nothing;
  - whether the second page is found, and with it an offer on the firmware's tile, which looks right, by the owner on 2027-01-01, and which nobody sees who does not turn to it. The home screen says nothing of an offer;
  - the diagnostics' count over days: that it is "No errors" on an ordinary one and not a number that everybody learns to pass over;
  - the six pictures, 156 px wide, and the stroke of the graph's three signs;
  - the first tap after a boot on USB, which counts once the glass has the sign that touch works;
  - the internal RAM left beside a phone; while an image is fetched it is 10,995 bytes at the least (2027-01-01).
- **The date, the seconds and the card** (ADR 0023, 0057 and 0064), on the board since 2026-12-30, the card's page accepted by the owner that day
  ("The card on the screen" in the log); still to be seen:
  - by eye: the open arrow, whose lines are 4 px; the grey seconds at 28 px, which change with every redraw, and what they leave when USB goes; the card's
    signs told from one another at a glance, "!" in a card filled with black, and the grey of one that is out;
  - the card pulled out without a question, which its page is to say within some 10 s, and put back, found within a minute or at once by "Check again";
  - the page while the card is a USB disk, whose sign the owner has seen and accepted, and both after it;
  - on a battery: an ejected card that stays out through the wakes and a boot by the button, and a sign drawn in a wake before the card is looked at;
  - an ejection that fails, a card that is full, one that refuses what is written: on the host alone, and the last two not to be brought about on purpose.
- **Why a grey is lighter on a white screen than on a chart** (ADR 0013, amended): by how many rows are driven it is not.
  It matters when greys are chosen, or a photograph is prepared, by the table alone. ("How light each grey level really
  is")
- **The diagnostics screen's device lines** by eye: `asleep` after
  `touch_sleep`, `no time` after `rtc_stop`. ("Touch, RTC and battery on the
  diagnostics screen")
- **A redraw that draws the same picture, and a flush that fails**: neither has
  come yet. ("How a redraw ends")
- **A whole day of the card's log with the loop in the core**: redraws, late
  BSEC calls and the RTC's landings as in the days before, no resets from the
  rail or the watchdog. ("The core's loop on the board", "A hung firmware
  restarts", "USB sensed and the rail down")
