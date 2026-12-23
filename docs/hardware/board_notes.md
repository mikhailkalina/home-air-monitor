# Board notes — LILYGO T5 4.7" e-Paper (S3, touch)

Source of truth for `platform/esp32_t5s3/board_config.h`. Update this file
first when something about the physical board is discovered or corrected;
`board_config.h` should cite it in comments rather than duplicate the reasoning.

**What holds now is here. How it was found is in `board_log.md`** beside this file:
an entry for each question or change, with every run on the board. `CLAUDE.md` does
not load it; read the entry of whatever you are about to change. What is still open
is the last section here. The ADRs and older notes cite "open items" of this file
that are entries there now.

## Identification

- Product: LILYGO T5 4.7-inch e-Paper, ESP32-S3, touch version (vendor SKU H716)
- Revision printed on the board: **Screen-4.7-S3 v2.4, 2024-12-03**
- Purchase page: https://lilygo.cc/en-us/products/t5-4-7-inch-e-paper-v2-3
- Confirmed working: the vendor's stock Arduino example runs on this unit as received.

Note: LilyGO revises this board without always changing the product page. The
silkscreen revision above is the authority, not the page. If a second unit is
ever purchased, re-check the silkscreen before assuming it matches.

**Parts read off this unit**, from the owner's close-up photographs of
2026-11-22. The silkscreen prints no designators, so a part is named here only
where its marking or its place leaves no doubt:

- The module: `MCN16R8`, an ESP32-S3-WROOM-1-N16R8, as the table below says.
- The RTC beside the backup cell: **`BM8563`** (`2615CD`), Shanghai Belling's
  PCF8563-compatible part, not an NXP PCF8563 ("The RTC" below).
- The panel's shift register: **`74HC4094D`** (`C6Z00113 TXD2610C`), HC, not
  the HCT the vendor's pin list names. At `VDD3V3` HC is the family specified
  for it (HCT's are for 4.5-5.5 V), so nothing follows for the firmware.
- The high-voltage corner as the schematic draws it: `CJ 78L15` and `CJ
  79L15`, a TI `LM358`, an MSOP-10 with Linear's logo marked `LTTS` where the
  LT1945 sits, two 100 kOhm (`104`) beside it, and the +22 V divider's 2.00
  MOhm (`30E`, EIA-96) and 120 kOhm (`124`).
- SOD-123 diodes marked `T4` -- a 1N4148W's code -- beside the RTC, where
  `D3` is, and beside an SOT-23 marked `1AM` (an MMBT3904's code), likely `D6`
  and the NPN `Q2`. An SOT-23 marked `N1WAB` near them is probably one of the
  P-MOSFETs; which of `Q3`-`Q5`, and `U13`, the photographs do not show.
- `P4` fitted beside `P5`, with `R23` and `R26` (0 Ohm, continuity checked) above it; the pads
  above `P5` empty ("Connectors" below).

## Reference firmware

- Repository: https://github.com/Xinyuan-LilyGO/LilyGo-EPD47
- Branch: `esp32s3` — **this is an ESP-IDF component, not only an Arduino
  sketch**, which makes it a directly usable reference (or dependency) for
  `platform/esp32_t5s3/adp_display.c`, not just something to reimplement from
  scratch.
- Pin definitions live in `src/utilities.h`, **not** `src/config.h` (an
  earlier, incorrect guess in this file). The header covers several boards in
  one file, split by `CONFIG_IDF_TARGET_ESP32` vs `CONFIG_IDF_TARGET_ESP32S3`
  — read the **S3 block, lines 27–49**; the ESP32 (non-S3) block above it is
  for a different board and will give the wrong pins if copied by mistake.
  The full pin audit is still an open item below — this only records where to
  look.

## Specifications (vendor-confirmed)

| | |
|---|---|
| MCU | ESP32-S3-WROOM-1-N16R8 |
| Flash | 16 MB |
| PSRAM | 8 MB (octal) |
| Wireless | Wi-Fi, Bluetooth 5.0 |
| Display driver IC | ED047TC1 |
| Resolution | **960 × 540 px, landscape** in firmware terms — see “Display orientation” below. The vendor listing quotes 540 × 960, which is the glass orientation, not the one the driver presents |
| Gray levels | 16 (4 bpp, matches `PIXFMT_GRAY4`) |
| RTC | PCF8563 by the schematic; on this unit a **BM8563**, its compatible (marking read 2026-11-22), on I²C at `0x51`, with a rechargeable backup cell -- see "The RTC" below |
| Battery | charger HX6610S (`U9`, schematic v2.4), with a red "charging" and a green "full" LED of its own; no gauge IC -- the level is a plain divider on GPIO14 (see "Pin assignments" and "Power rails and connectors" below) |
| Touch | present on this unit (H716 variant) — a GT911 at I²C `0x5D` (INT low at reset): seen by the phase 2d bus scan, 2026-10-13, and named by its product ID, `911`, firmware 0x1060, on 2026-10-17 (phase 3g) |

## Display orientation

**Resolved 2026-09-05.** The core and the simulator use **960×540 landscape**,
matching `EPD_WIDTH` / `EPD_HEIGHT` in `src/epd_driver.h` on the `esp32s3`
branch of `Xinyuan-LilyGO/LilyGo-EPD47`, commit `391b0e2` (2026-08-19):

- `src/epd_driver.h:28` — `#define EPD_WIDTH 960`
- `src/epd_driver.h:33` — `#define EPD_HEIGHT 540`

Three findings establish this as the panel's physical scan orientation, not a
software convention that could just as easily be flipped:

- **No rotation concept exists anywhere in the reference.** Grepping the
  driver sources (`epd_driver.c/h`, `ed047tc1.c/h`, `utilities.h`,
  `touch.cpp/h`) for `rotat` returns nothing — no rotation enum, no
  `set_rotation()`, no transposing blit.
- **The framebuffer is indexed row-major with x advancing fastest across
  960.** `src/epd_driver.c:338` indexes it as
  `framebuffer[y * EPD_WIDTH / 2 + x / 2]`.
- **The panel is clocked out in 960-pixel lines.** `src/epd_driver.c:161`
  calls `epd_base_init(EPD_WIDTH)`, and the I²S row buffers are sized in units
  of `EPD_WIDTH` throughout.

The vendor's "540 × 960" is the glass's datasheet orientation, not the one the
driver presents — a future reader should not mistake our 960×540 for an error
against that listing. `docs/architecture.md` §5.5 (960×540) is correct as
written and needs no change.

## Buffer layout

`core/frame/framebuffer.c` is dimension-agnostic: `framebuffer_init()` takes
`width` and `height` as runtime arguments, and no panel size is hard-coded
anywhere in `core/`, `ports/`, `drivers/`, `platform/`, `apps/` or `tests/`.
Orientation was never a risk to phase 1a for this reason — it lands in
`board_config.h` in phase 2b and nowhere else.

Two things were checked against the reference and now line up:

- **Stride.** At width 960, our GRAY4 stride is 480 bytes
  (`ceil(960 / 2)`), exactly `EPD_WIDTH / 2`. The adapter needs no row
  padding to reconcile between the two buffers.
- **Nibble order.** The GRAY4 packing now matches the reference (odd pixel in
  the high nibble, even in the low), so `adp_display.c` can `memcpy` a
  `framebuffer_t` straight into the EPDiy buffer instead of converting on
  every flush. See `docs/adr/0003-gray4-nibble-order.md` for the two options
  considered and why matching the reference won.

## Pin assignments

**Resolved 2026-09-06, phase 2a.** Sources: `Xinyuan-LilyGO/LilyGo-EPD47`,
branch `esp32s3`, commit `391b0e25d7a39897e3a00af34053250df031d699`
(2026-08-19) -- the same commit already cited above for the panel
orientation. Every pin is corroborated by two independent places in that
repository: a driver header (with line numbers) and the vendor's own "GPIO
List" table in `README.MD` (written by LilyGO, not reverse-engineered). The
two never disagree. Carried forward as named constants in
`platform/esp32_t5s3/board_config.h`, which cites the same lines.

| Function | GPIO | Source |
|---|---|---|
| EPD `CFG_DATA` / `CFG_CLK` / `CFG_STR` (74HCT4094D shift register, sch. QP5) | 13 / 12 / **0** | `src/ed047tc1.h:48-50` (S3 block) |
| EPD `CKV` / `STH` / `CKH` | 38 / 40 / 41 | `src/ed047tc1.h:53,54,57` |
| EPD data bus `D0..D7` | 8, 1, 2, 3, 4, 5, 6, 7 | `src/ed047tc1.h:60-67` |
| I2C `SDA` / `SCL` (shared: RTC + touch + our sensors) | 18 / 17 | `src/utilities.h:39-40` |
| Touch IRQ | 47 | `src/utilities.h:41` |
| Touch I2C address | **`0x5D`** (GT911; `0x14` is its other latch address) | observed by the phase-2d bus scan; `examples/touch/touch.ino:109,113` |
| Button | 21 -- since ADR 0036 the USB disk's: held 2 s asks for it, pressed ends it | `src/utilities.h:30` |
| USB `D-` / `D+` (the USB-C) | 19 / 20 -- the S3's own USB pins, no bridge: USB-Serial-JTAG (the console, COM17) or USB-OTG (the USB disk, ADR 0036) on its one internal PHY, never both | ESP32-S3 datasheet; every console session since phase 2a |
| Battery ADC | 14 | `src/utilities.h:32` |
| microSD `MISO`/`MOSI`/`SCLK`/`CS` -- the card's since phase 3f ("The microSD slot") | 16 / 15 / 11 / 42 | `src/utilities.h:34-37` |
| Free as the board is sold | 45, 10 (analog-in only), 48, 39 | `README.MD` "GPIO List" |
| ... of them on the 40-pin header | 10 (pin 19, `MOSI`), 39 (pin 24, `CS`) | the v2.4 schematic, read 2026-10-22 ("Connectors") |
| ... taken since | 10: G1, the USB sense's divider, fitted on this unit (ADR 0043). 39 and 48, with UART0's 44 and 43: the bench image's marker lines, only while a probe runs (ADR 0042) | `BOARD_USB_SENSE_GPIO`, `BOARD_MARKER_D0_GPIO` to `_D3_GPIO` |

Four findings worth carrying forward, because each one corrects or narrows an
assumption made elsewhere in this repository:

- **`CFG_STR` is GPIO0**, the boot-mode strapping pin. Driving it is safe
  once the system has finished booting, but it is a reason to be deliberate
  in phase 2b about exactly when the EPD control code first touches it.
- **~~The touch controller is not a GT911~~ -- corrected 2026-10-13 (phase
  2d): it answers where a GT911 does.** This finding first read: "which
  `docs/architecture.md` §6.2 and `docs/requirements.md` §6.2 both assume.
  `src/touch.h:10` sets `TOUCH_SLAVE_ADDRESS 0x5A`, and `src/touch.cpp`
  reads it through a `0xD0`/`0xD1` register protocol". That header is real,
  but nothing in the reference repository at this commit uses it; the
  vendor's S3 examples drive a GT911 at `0x5D` or `0x14`, and the phase-2d
  bus scan found a device at `0x5D` and nothing at `0x5A`. The architecture
  and requirements documents' GT911 assumption was right after all. See
  "Touch controller" in the open items for what is and is not established.
- **There is no battery gauge IC on this board.** `BOARD_BATTERY_ADC_GPIO`
  (14) is a plain resistor divider read directly by the ADC
  (`examples/demo/demo.ino:331`:
  `battery_voltage = (v / 4095.0) * 2.0 * 3.3 * (vref / 1000.0)`), and the
  divider only carries a valid reading while EPD power is on, because it
  hangs off the same 74HCT4094 rail (`demo.ino:327-330`, "When reading the
  battery voltage, POWER_EN must be turned on"). GPIO14 is an ADC2 pin on the
  S3, and ADC2 is documented as unreliable while Wi-Fi is active -- a real
  constraint for whichever phase reads battery level over Wi-Fi.
  **Narrowed 2026-10-13 by the v2.4 schematic, not measured:** the divider is
  `R29`/`R32`, 100 kOhm 1 % each, from the battery straight to ground with
  10 nF on the tap. Nothing switched sits in it, so on this revision it
  should read correctly with `PWR_EN` low too -- the demo's comment may
  describe an earlier board -- and it draws about 20 uA from the battery all
  the time. Confirm when the battery adapter lands (phase 5).
- **~~`epd_poweroff()` also cuts power to the Molex connector~~ -- corrected
  2026-10-13 (phase 3a).** Pin 13 of the 74HCT4094 is `PWR_EN` on the
  schematic: it switches the `3V3` rail that feeds the white 4-pin
  connectors, the blue LED and the panel's high-voltage boost, not "panel
  power" alone, and EPDiy keeps it set through `epd_poweroff()` -- on this
  board the rail stays up between refreshes. See "Power rails and
  connectors" below. This finding first read: "Panel power is not a GPIO. It
  is pin 13 of the 74HCT4094 shift register, reached only through
  `CFG_DATA`/`CFG_CLK`/`CFG_STR` (`README.MD` FAQ 1: 'software must call
  `epd_poweron()` to enable it'). `epd_poweroff()` also cuts power to the
  Molex connector, since they share a rail. There is no separate status-LED
  GPIO either -- the board's one LED is on the same register (`README.MD`
  FAQ 4 mentions it only as something `epd_poweroff()` cannot turn off by
  itself)." The board has three LEDs, in fact: the blue one on that rail,
  the only one firmware influences, and the charger's red and green ones.

## Power rails and connectors

**Read from the schematic and measured 2026-10-13, phase 3a**, to decide
where the sensors take their power. Sources:

- The schematic `schematic/Screen-4.7-S3-V2.4 24-12-03.pdf` in
  `Xinyuan-LilyGO/LilyGo-EPD47`, branch `esp32s3`, last changed by commit
  `e3c0a1aab2575d0f6bc6dcf15b0649b410a4f25d` (2025-12-12), SHA-256
  `dc38d925ff17...`; its revision matches this unit's silkscreen. It was
  read from a rendering, not a netlist: designators and values are as
  printed, and the few that are hard to read say so.
- LilyGO's board pinmap for the capacitive-touch V2.4,
  `https://wiki.lilygo.cc/products/t5-series/t5-e-paper/index/image/t5-e-paper-pin-en.jpg`
  (2025-02-27 in its metadata), which photographs the connectors with their
  silkscreen.
- Measurements on this unit with this project's EPDiy firmware, by eye and
  with a multimeter.

### Rails

| Net | Source | Present | Feeds |
|---|---|---|---|
| `VBUS` | USB-C, before the Schottky `D8` | only with USB plugged in | the charger; pins 2 and 4 of the 40-pin header |
| `5V` | `VBUS` through `D8`, or the battery through P-MOSFET `Q5` while `VBUS` is absent (3.7-4.2 V then) | whenever the board is powered | the LDO, through a 750 mA fuse -- and behind the fuse the battery joins it through `Q3` while `PWR_EN` is high ("The battery path" below) |
| `VDD3V3` | LDO `U13` (printed "ME6217-3V3/RT9080-3V3") from `5V`, its enable tied to its input | whenever the board is powered | the ESP32-S3 module, the RTC (through `D3`, as `VCC_RTC` -- "The RTC" below), the 74HCT4094 (`VCC` and `OE`), the touch connector `P2`, the I2C pull-ups, the microSD slot, the button's pull-up |
| `3V3` | `VDD3V3` through P-MOSFET `Q4`, switched by `PWR_EN` (NPN `Q2` pulls the gate) | while `PWR_EN` is high | pin 1 ("V") of the 4-pin connectors `P4`/`P5`, the blue LED `LED7` (through 2 kOhm), the panel's logic (`VDD` and `TEST/VDD+` on `P1`/`P7`), and the boost `U2` (LT1945): its `VIN`, and `SHDN1`/`SHDN2` through 100 kOhm |
| +22 V, -20 V | boost `U2` | while `3V3` is up -- see below | the panel; ±15 V derived from them by `U1`/`U6` (78L15/79L15), which also feed `U5` (LM358), the panel's `VCOM` |

A second P-MOSFET on `PWR_EN`'s gate net, `Q3`, connects the battery to the
LDO input; its role was not traced further. **Traced 2026-10-22**: "The
battery path" below.

`VBUS` is never a sensor supply: it is 5 V, absent on battery, and a sensor
module's pull-ups would put 5 V on the ESP32's I2C pins.

### Capacitance on the 3.3 V rails

**Read from the schematic at 600 dpi 2026-12-22** (the same PDF), for the resets
at the switched rail's rise (open item "The power probe on the board", second
run). Nominal values; a ceramic under 3.3 V of bias holds less, by its package,
which the schematic does not give.

| Rail | Part | Where |
|---|---|---|
| `VDD3V3` | `C45` 10 uF/10 V, `C46` 100 nF | `U13`'s output |
| | `C27`, `C28` 22 uF/10 V each | the module's `3V3`, pin 2 |
| | `C2` 4.7 uF/6.3 V, `C4` 100 nF | `U3`'s `VCC`, pin 16: the two beside it |
| | `C34` 100 nF | the microSD slot's `VDD` |
| | about 59 uF in all | (`C10`, 1 uF, is behind `D3`, on `VCC_RTC`; `C22` and `C13`, 4.7 uF, behind 100 kOhm on `CHIP_PU` and IO21) |
| `3V3`, switched | `C7` 22 uF/10 V, `C6` 100 nF | the LT1945's `VIN` |
| | `C23` 10 uF/6.3 V, `C24` 100 nF | the panel's `VDD` |
| | about 32 uF, and the sensor modules' own | `LED7` through 2 kOhm, `P4`/`P5` pin 1 |
| +15 V, -15 V | `C36` 33 uF/25 V (polarised) and `C53` 10 uF/25 V; `C56` 10 uF/25 V | behind the 78L15 and 79L15 |
| +22 V, -20 V | `C15`, `C5` 1 uF/35 V | the boost's outputs |
| `U13`'s input | `C41` 10 uF/10 V, `C42` 100 nF | behind the fuse |

**Changed on this unit 2026-12-22** (the owner): two 100 uF/10 V general-purpose
electrolytics soldered across `C2`, on `VDD3V3` -- about 260 uF there in all -- and
the sensors' `V` wire moved from `P5` pin 1 to the same node, so the sensors no
longer follow `PWR_EN`. A board without both changes resets at a rise of the rail
really down (the probe's second run); firmware that lowers the rail must know which
board it runs on (`docs/phase-5-plan.md`).

What follows, an ESTIMATE from nominal values: `Q4` joins about 32 uF at 0 V to
about 59 uF at 3.3 V, and before `U13` can answer the two share their charge:
`VDD3V3` falls by some 3.3 x 32 / 91, about 1.2 V, to about 2.1 V -- under the
brownout detector's 2.44 V. Charged by the back-feed to 2.5 V first, the step is
about 0.3 V, which is what the survey's clean rises had. Then the boost charges
its outputs and the +-15 V capacitors, some 50 uF to 15 V: the recording's
plateau of 0.4-0.5 A for about 10 ms, 7.7 mC after a minute fully down against
3.4 when the back-feed had kept them partly charged. 470 uF more on `VDD3V3`
would make the first step about 0.2 V; the plateau stays `U13`'s to supply
(RT9080: 600 mA; ME6217: 800 mA; which is fitted is not read). `Q4`'s gate is
pulled down through `R24`, 1 kOhm, so the rail rises fast; its gate net is also
`Q3`'s.

### The battery path

**Read from the v2.4 schematic 2026-10-22** (the same PDF, rendered at 900
dpi, for phase 5's power work); not measured:

- **`Q5`** (SI2301) joins the battery to `5V` while `VBUS` is absent: its
  gate is `VBUS`, held at ground by `R36` (100 kOhm) when USB is unplugged.
  With USB plugged in it is off, and `5V` is `VBUS` through `D8` (1N5819).
- **`Q3`** (SI2301) joins the battery to the LDO's input, behind the fuse,
  **whenever `PWR_EN` is high -- USB or not**. `PWR_EN` drives the NPN `Q2`
  through `D6` (1N4148) and `R22` (10 kOhm; `R25`, 100 kOhm, holds the base
  low); `Q2` pulls the shared gate net low through `R24` (1 kOhm), which
  `R28` (100 kOhm) otherwise holds at the LDO's input. The same net switches
  `Q4`, the switched `3V3`. `Q3`'s source is the LDO's input, its drain the
  battery, its body diode pointing from the battery to the LDO.
- So, read and not measured: **on USB, while `PWR_EN` is high -- all the
  time the firmware runs -- the battery hangs on `VBUS` less `D8`'s drop,
  beside the charger `U9` (HX6610S), not behind it.** Where that is above
  the cell's voltage, current flows into the cell outside the charger's
  regulation, bounded by the source, `D8` and the fuse; above 4.2 V, it holds
  the cell above its float voltage. Open item "Does `Q3` charge the battery
  past the charger?".
- **With no battery**, `Q3` switching on joins the LDO's input to the
  battery node's capacitors (`C58` and `C43`, 10 uF each, a 100 nF beside
  each) at whatever voltage the charger left them: a step load at the
  instant `PWR_EN` rises, beside the switched rail's own inrush. A candidate
  for the brownouts at that instant on USB alone (open item "A reboot loop
  when the switched 3V3 comes up"), not established; a battery fitted turns
  the same switch into a stiff supply, which fits the 2026-10-15
  observation that the battery stopped the loop.
- **Nothing tells the ESP32 where its power comes from.** The charger's
  `CHRG` and `STDBY` drive only `LED1` and `LED2`, and `VBUS` reaches no
  module pin: only the 40-pin header's pins 2 and 4 and `Q5`'s gate.
  USB-Serial-JTAG sees a host, never a charger. The header does carry IO10
  (pin 19, net `MOSI`), an ADC1 channel and an RTC GPIO ("Connectors"
  below): a divider from pin 2 to pin 19 would give the firmware `VBUS`.
- **Nothing on the board protects a cell from over-discharge.** Between `PY2`
  and the load there are only `Q5`, `Q3` and the fuse; the HX6610S charges and
  does nothing else, and there is no protection IC. As a cell runs down the LDO
  drops out, the ESP32's brownout detector (`CONFIG_ESP_BROWNOUT_DET_LVL` 7, about
  2.44 V on `VDD3V3`) resets it and it boots again, and nothing ever disconnects
  the cell. The only limit is a protection circuit in the cell's own pack, if it
  has one -- and **the owner's cells have none** (2026-11-22): bare 18650s, SINC
  ISR18650, about 2,500 mAh each. Only the firmware's cut-off and the owner remain.
- **The charger, by its datasheet** (LCSC C296208; read in extracted text, the
  original is Chinese): charge current 1200 V / `R19`, so 2.4 kOhm is **0.5 A**,
  which wants a cell of 500 mAh or more for 1 C; float 4.22 V with `VPROG` open, as
  it is here (`RT` and `R18` printed NC); `CHRG` and `STDBY` open-drain, `LED2`
  and `LED1` on the schematic, the red and the green of LilyGO's pinmap. It shuts
  down on a reversed cell; the rest of the board makes no such promise.
- **The connector**: the schematic prints `PY2` "2P-1.27MM", LilyGO's pinmap says
  JST-PH 2.0 mm and its photograph looks like one. Not checked on this unit. Pin 1
  is the battery, silkscreen `BAT+`.
- **What the battery always feeds**, whatever the firmware does: `R35`,
  100 kOhm from the battery to ground beside `Q5`, and the divider
  `R29`/`R32` (2 x 100 kOhm, 1 %) -- about 63 uA at 4.2 V, 1.5 mAh a day.
- **The LDO** has its enable tied to its input through `R30` (100 kOhm):
  `VDD3V3` is up whenever there is power, and nothing switches it. `U13` is
  printed "ME6217-3V3/RT9080-3V3", so either part may be fitted; the marking
  says which, and with it the LDO's own quiescent current (RT9080's
  datasheet gives about 2 uA; ME6217's is to be read).
- **The user button `S4`** is IO21 (net `SENSOP_VN`), pulled up by `R8`
  (100 kOhm) to `VDD3V3`, `C13` (4.7 uF) to ground, low while pressed: an
  RTC GPIO pulled up on the always-on rail, so a deep-sleep wake source
  with no RTC pull-up to configure. The 0.47 s time constant makes its
  release slow.
- **The I2C pull-ups while `PWR_EN` is low**: `N6`/`N7` pull SDA and SCL
  towards `VDD3V3` (through `N8`), and the sensors, on the switched rail and
  unpowered, clamp both lines low -- what took the bus down on 2026-10-15.
  By the values printed, some 0.13 mA a line for as long as the rail is off:
  a deep sleep with `PWR_EN` low pays it throughout.

### The 74HCT4094 (`U3`)

Fitted on this unit: a **74HC4094D**, photographed 2026-11-22 ("Parts read
off this unit"); the name the vendor's pin list and this file use is kept.

Matched against the order `epd_board_set_ctrl()` shifts the bits out in
EPDiy's `src/board/epd_board_lilygo_t5_47_s3.c` (the first bit pushed ends
in `QP7`):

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
which designator sits on which output is not legible, and does not matter.
Three consequences:

- **`PWR_EN` is the bit EPDiy calls `ep_scan_direction`**, which its board
  file describes as "repurposed as power enable of the touch controller /
  display supply. Kept set, as in LILYGO's driver": set at init, left set by
  `epd_poweroff()`. This is pin 13 of LilyGO's `README.MD` FAQ 1.
- **`power_disable`, `pos_power_enable` and `neg_power_enable` drive
  nothing on this revision.** `SMPS_CTRL`, `POS_CTRL` and `NEG_CTRL` run only
  to the 40-pin header, and the boost's shutdown pins are pulled up to `3V3`.
  So the panel's high-voltage rails are up whenever `3V3` is, and EPDiy's
  power sequencing does not switch them -- which is the open item "Panel
  power" below, explained. Read from the schematic, then measured on the
  LT1945 2026-10-15 ("Measured" below).
- **`OE` is tied to `VDD3V3`**, so the outputs are always driven, and after
  power-up they hold whatever the register happens to contain until the
  first latch.

**Its strobe, read 2026-10-22**: `STR` is the net `STR_IO0`, which the
schematic puts on module pins 27 *and* 16 -- IO0 and IO46, both strapping
pins -- with `R46` (100 kOhm) pulling it up to `VDD3V3` and the Boot button
`S6` pulling it to ground. Undriven, the strobe is high and the storage
register transparent: the outputs follow the shift register, which moves
only on a `CP` (IO12) edge. So what keeps `PWR_EN` as it was through a
reset or a deep sleep is `CP` held still -- IO12 and IO13 are RTC GPIOs --
not GPIO0, which need not be driven at all.

The schematic also carries an unfitted option, in dashed boxes, that drives
`EP_LE` and `EP_STV` straight from IO48 and IO45 through resistors marked
NC. LilyGO's pinmap labels "STV IO45" and "LE IO48" describe that option;
on this unit EPDiy drives both through the register, and IO45 and IO48 stay
free, as the pin table above says.

### Connectors

| Ref | What it is | Pins |
|---|---|---|
| `P2` | 6-pin 0.5 mm FPC socket beside the RST button: **the touch panel's**, occupied by its flex | 1 GND, 2 INT (IO47), 3 SCL (IO17), 4 SDA (IO18), 5 `VDD3V3`, 6 NC. The only connector carrying `VDD3V3`. Pull-ups beside it: see the open item on pull-ups |
| `P6` | 8-pin FPC footprint with a `T_RST` line, in a dashed option box | not fitted on this revision (absent from LilyGO's photographs) |
| `P5` | the white 4-pin connector, fitted | 1 `3V3` (switched), 2 IO15, 3 IO16, 4 GND -- LilyGO's "G 16 15 V". IO15/IO16 are the microSD card's MOSI/MISO, and **from phase 3f the card's**: the sensors use only pins 1 and 4 ("The microSD slot"). The two resistor pads above it are empty on this unit (the owner's look, 2026-11-22); what they would join is not read, so pins 2 and 3 may reach nothing here |
| `P4` | a second white 4-pin connector beside `P5`: **fitted on this unit**, between `P5` and the microSD slot (photographed 2026-11-22; LilyGO's photographs show the footprint empty) | 1 `3V3` (switched), 2 IO48 (net `MSIO`, through `R23`), 3 IO45 (net `SCLK`, through `R26`), 4 GND; `R23` and `R26` are 0 Ohm in a dashed option box, **both fitted on this unit** (the owner's look, 2026-11-22: two 0 Ohm parts above `P4`; and by continuity the same day, `P8` pin 21 to the module's pad 25 and pin 23 to pad 26, about 0 Ohm each), so `P8` pins 21 and 23 carry IO48 and IO45 too; LilyGO's pinmap swaps the two names, not the GPIOs. **IO45 is a strapping pin** (it selects the flash supply voltage at reset): never put a pull-up on it, nor anything that might hold it high at reset |
| `P8` | the 40-pin header, "Raspberry Pi compatible" (`P3` is a second footprint for the same signals) | 1 NC; 2, 4 `VBUS`; 3 IO18 (SDA); 5 IO17 (SCL); 6, 9 GND; 7 IO47; 8, 10 UART0 RX/TX; 19, 21, 23, 24 MOSI/MISO/SCLK/CS -- `MOSI` is IO10 and `CS` IO39 (module pins 18 and 32), `MSIO` and `SCLK` are `P4`'s pins 2 and 3, so IO48 and IO45 if `R23` and `R26` are fitted (`P4` below, read 2026-10-31): pin 23 may be a strapping pin; 33, 35, 37 `NEG_CTRL`/`POS_CTRL`/`SMPS_CTRL` (undriven, above); the rest NC or GND. **No 3.3 V pin** |

**Discrepancy on the 40-pin header.** LilyGO's pinmap labels pin 3
"SCL(17)" and pin 5 "SDA(18)". The schematic puts IO18 on pin 3 and IO17 on
pin 5 (through `R17`/`R20`, 0 Ohm), and so does the board's own silkscreen,
legible in the same pinmap's close-up ("18" beside pin 3, "17" beside pin
5). The schematic and silkscreen win. A swap is harmless to test: a bus
scan simply finds nothing.

**The header's other silkscreen, photographed 2026-11-22**, agrees with the
table above pin for pin -- `18` and `17` on pins 3 and 5, `RX` and `TX` on 8
and 10, `MOSI`, `MSIO`, `CS` on 19, 21, 24, `SMPS_CTRL`, `POS_CTRL`,
`NEG_CTRL` on 37, 35, 33 -- with one trap: **pin 23 is printed `SCL`**. It is
the `SCLK` net, IO45 through `R26` if fitted, not the bus's SCL, which is pin
5.

### Measured: the switched `3V3`

- **It comes up together with the blue LED and stays up** -- between
  refreshes as during them -- on `P5` pin 1, with this project's EPDiy
  firmware. Measured 2026-10-13.
- **Pressing RST turns the blue LED off**, so the rail drops with an ESP32
  reset, and comes back when the firmware's EPDiy init writes the register
  again. The likely mechanism, not verified: `epd_board_set_ctrl()` leaves
  `CFG_STR` (GPIO0) high, so the 74HCT4094's storage register is transparent,
  and in reset `CFG_CLK`/`CFG_DATA` (GPIO12/13) float. What a software reset
  (panic, watchdog, `esp_restart()`) does is an open item below.
- **The high-voltage boost runs whenever the rail is up.** On the LT1945
  (`U2`), pins 1, 2, 4 and 5 read -1.23, 2.78, 2.78 and +1.21 V; they appear
  together with the blue LED and do not change between refreshes. The far
  ends of the 100 kOhm resistors on pins 2 and 4 read 3.2 V -- the switched
  `3V3` itself. Pins 1 (`NFB1`) and 5 (`FB2`) sit at the converters'
  feedback reference, so both regulate: +22 V and -20 V, and the ±15 V
  derived from them, are present from the first register write to the next
  reset, refreshing or idle. The 0.4 V across each 100 kOhm is about 4 uA
  into each `SHDN` pin, which still leaves them at a firm logic high.
  Measured 2026-10-15.

### The sensor wiring this implies

Phase 3's sensors take power from `P5` ("V" and "G") and the bus from the
40-pin header's pin 3 (SDA), pin 5 (SCL) and a GND pin. `P2` is the only
connector with `VDD3V3`, and the touch panel occupies it. What follows for
the firmware:

- **Sensor power follows `PWR_EN`.** It is undefined from power-up until
  EPDiy's init first writes the register, so the sensors are initialised
  after the display adapter, allowing each sensor's power-up time after
  that. A `CONFIG_HAC_DISPLAY_NULL` build, and the on-target test app, never
  run EPDiy's init; since phase 3c they write the register themselves
  (`platform/esp32_t5s3/board_power.c`: the bits `epd_poweroff()` leaves,
  `PWR_EN` set, output enable and start pulse low) before anything touches
  the bus.
- **A hardware reset power-cycles the sensors**: every such boot starts the
  SCD41 from idle, warm-up included, and the BME68x unconfigured. A software
  reset may or may not do the same, so the SCD4x driver must not assume
  either -- it stops periodic measurement first.
- **Phase 5**: clearing `PWR_EN` switches off the sensors, the panel's
  high-voltage rails and the blue LED together, and deep sleep that does not
  hold GPIO0/12/13 probably drops the rail as a reset does. (Since
  2026-10-22: the strobe has a pull-up of its own, so IO12 held still is the
  part that matters -- "The 74HCT4094"; and clearing `PWR_EN` also takes the
  battery off the LDO's input through `Q3` -- "The battery path".)

### The sensor modules

From the enclosure research notes, kept outside this repository
(`mechanical/common/research/sensors.md`, 2026-09-17), which identify the
modules from the seller's photographs:

- **BME68x**: a purple T-shaped breakout with pads VCC, GND, SCL, SDA, SDO
  and CS and a level converter, matching TinyTronics SKU 003658
  (BME680LVLCNV, the CJMCU-680 outline). Its address, `0x76` or `0x77`,
  depends on how SDO is strapped: a wiring fact the bus scan settles.
  Whether the chip is a BME680 or a BME688 is not established -- see the
  open items.
- **SCD4x**: a blue breakout marked "SCD41 CO2 IIC", Banggood product
  2038457, option 6334266, with pads GND, VDD, SCL and SDA. The same listing
  sells a purple SCD40, which has no single-shot mode and a narrower range,
  so the variant is read back from the sensor rather than assumed.

### The RTC

**From the v2.4 schematic, the owner's reading of it, 2026-10-16** (phase
3e, `docs/adr/0023-wall-clock-and-the-time-of-the-last-update.md`); not
measured:

- **The part is a BM8563** (marking `BM8563 2615CD`, photographed
  2026-11-22): Shanghai Belling's PCF8563-compatible chip, at the same
  address with the same registers -- the driver, written from NXP's
  datasheet, has run on it since phase 3e. Its first tick comes a whole
  second after a start (986-1,000 ms, measured by its INT in phase 4f), where
  NXP's datasheet gives 0.508 s; that this is the BM8563's documented
  behaviour is not established: its own datasheet is still to read.
- **Supply**: the PCF8563's `VDD` is `VCC_RTC`, which is `VDD3V3` through
  `D3`, a 1N4148, with an MS412FE rechargeable lithium cell behind it on the
  RTC's side of the diode. So the RTC runs whenever the board is powered, is
  **not on `PWR_EN`** -- no reset, software or hardware, stops it, and
  clearing `PWR_EN` for deep sleep would not either -- and the cell should
  keep it running with the board unpowered, charged through the diode while
  it is powered. **Seen since 2026-10-16**: on this unit the cell is fitted and
  keeps VL clear through cuts of up to 45 hours; two of nineteen cost the clock
  some 24 minutes all the same (open item "Time from the network on the board").
- **The backup cell, measured** (the owner, a meter at the cell, 2026-11-22 to
  29): **2.98 V** right after USB was removed, after long on USB; **2.83 V** two
  hours later; **2.57 V** after four days unpowered. Above the "about 2.7 V at
  most" read off the diode: at the microamps the cell takes, a 1N4148 drops some
  0.3 V, not 0.6. MS412FE: a 3 V manganese-silicon lithium cell, about 1 mAh --
  its datasheet still to read for the curve. Four days took it about 0.26 V
  down, and it stays far above the 1 V or so the RTC's oscillator needs: the 23
  minutes lost across the 7-hour cut of 2026-10-28, with VL clear, were not a
  flat cell.
- **INT** goes to IO9 with a 10 kOhm pull-up to `VDD3V3`
  (`BOARD_RTC_INT_GPIO`): the open-drain alarm and timer interrupt. Since
  phase 4f the alarm marks the RTC's tick on it, each falling edge stamped in
  an interrupt (`platform/esp32_t5s3/board_rtc_int.c`) -- read from the
  schematic, **seen working 2026-10-22**: the pin high at boot, both of a
  sync's edges stamped (open item "Time from the network on the board"). IO9
  is an RTC GPIO: a wake source for phase 5's deep sleep.
- **CLKOUT** is pulled up and goes nowhere the firmware uses. **It runs**: the
  driver never writes `CLKOUT_control` (register `0x0D`), whose power-on value
  enables a 32.768 kHz square wave (NXP's datasheet; the BM8563 is read as the
  same), so the open-drain pin sinks its pull-up's current half of every cycle.
  **The pull-up is `R38`, 10 kOhm to `VDD3V3`** (the schematic, read at 600 dpi
  2026-12-22; `RTC_CLKOUT1` a test point on the same node), so it costs about
  165 uA whenever the board is powered, deep sleep included -- 0.33 mA half of
  each cycle. The second recording measured CLKOUT and the card's idle current
  together at 0.19 mA in deep sleep, which leaves the card some 30 uA (an
  inference, not a measurement). Switching it off at boot is one register write.
- The bus: the shared I2C at `0x51` (`BOARD_RTC_I2C_ADDRESS`), found by
  every boot scan since phase 2d.

The firmware keeps **UTC** in it, never local time, reads it once at boot
after the bus is up, and sets the system time from it when it is valid --
answering, VL clear, running, decodable, and no earlier than 2026
(`apps/firmware_esp32/main/wall_clock.c`, ADR 0023). The console's `time`
says what it holds; `time_set` writes it. Since phase 4f an image with a
network writes it from each SNTP answer, an hour apart, to the start of a
second: stopped, the second written, started so that its first tick falls on
that second's end -- a write without STOP leaves the prescaler's phase, up to
a second off (datasheet Rev. 11.1, 8.10). Before each write, and after it, it
finds the chip's own tick by its alarm on INT, stamped on IO9 in an
interrupt: how far it had drifted, and where the write landed. The delay from
a start to the first tick is measured and learned, since this chip's is not
the datasheet's 0.508 s but a whole second: 1,000 ms by its INT on
2026-10-22, about 989 by polling the day before (ADR 0023, "Amendment (phase
4f)"; open item "Time from the network on the board").

### The microSD slot

**From the v2.4 schematic, the owner's reading of it, 2026-10-16** (phase
3f, `docs/adr/0024-sd-card-recordings-and-debug-log.md`); not measured:

- **SPI mode only.** The slot's DAT1 and DAT2 are not connected, so the
  card's 4-bit SD mode is out of reach; it runs over SPI. CS is IO42,
  MOSI/CMD IO15, CLK IO11, MISO/DAT0 IO16 -- the `BOARD_SD_*` constants, as
  recorded since phase 2a, unchanged.
- **Supply**: the card's VDD is `VDD3V3`, so it is powered whenever the
  board is -- **not switched by `PWR_EN`**. The card can be mounted before
  EPDiy's init, a reset does not power-cycle it, and phase 5's clearing of
  `PWR_EN` would not either.
- **Pull-ups**: 10 kOhm on three of the four lines; the one on MISO, `R14`,
  is printed NC. `platform/esp32_t5s3/adp_sd.c` enables the S3's internal
  pull-up (~45 kOhm) on IO16 instead, so MISO does not float with no card
  driving it.
- **Card-detect** (CD#) goes only to test pad `TP72`: nothing the firmware
  can read. A card's arrival or removal is not seen; the firmware tries to
  mount at boot, every minute while none is mounted, and at the console's
  `sd_mount`, and finds a card pulled out at its next access.
- **IO15 and IO16 are also `P5`'s pins 2 and 3** ("Connectors" above).
  From phase 3f they belong to the card; the sensors take only `P5`'s V and
  G, as they always have.

The controller is SPI2 (`BOARD_SD_SPI_HOST`; SPI0/1 run the flash and the
PSRAM, the panel is on LCD_CAM), at 20 MHz (`BOARD_SD_SPI_MAX_KHZ`, ESP-IDF's
default for SD over SPI, a choice). The filesystem is FAT12/16/32: ESP-IDF
builds FatFs without exFAT, so a card sold exFAT-formatted -- every SDXC, 64
GB and up -- must be formatted FAT32 on a PC first. The firmware never
formats a card.

## Sensors on the bus

**Seen on the board 2026-10-16** (boot scan, phase 3a, ELF SHA256
`c59289da4...`, the sensors wired to `P5` and the 40-pin header):

```
I2C_SCAN bus sda_gpio=18 scl_gpio=17 scl_hz=100000, idle lines sda=high scl=high
I2C_SCAN 0x14 absent      touch: GT911, if INT was high at reset (BOARD_TOUCH_ALT_I2C_ADDRESS)
I2C_SCAN 0x51 found       rtc: PCF8563 (BOARD_RTC_I2C_ADDRESS)
I2C_SCAN 0x5D found       touch: GT911, INT low at reset (BOARD_TOUCH_I2C_ADDRESS)
I2C_SCAN 0x62 found       co2: SCD4x, its only address (BOARD_SCD4X_I2C_ADDRESS)
I2C_SCAN 0x76 absent      env: BME68x, if SDO is low (BOARD_BME68X_ALT_I2C_ADDRESS)
I2C_SCAN 0x77 found       env: BME68x, SDO high (BOARD_BME68X_I2C_ADDRESS)
I2C_SCAN_RESULT answered=4 missing=0 unexpected=0 scan=complete scan_ms=27
```

| Device | Address | Where it comes from | Seen |
|---|---|---|---|
| SCD4x | `0x62` | the part's only address (Sensirion SCD4x datasheet v1.7, Table 8); nothing on a module changes it | found |
| BME68x, SDO high | `0x77` | Bosch BME680 datasheet, "I2C interface" | found: this module straps SDO high |
| BME68x, SDO low | `0x76` | the same; kept named, as the GT911's second address is | absent |

That boot ran on USB power alone. A scan sees the sensors only once
`PWR_EN` is up: before it, they sit on the bus unpowered and hold both
lines low (open item "A reboot loop when the switched `3V3` comes up"), so
the firmware brings the bus up and scans after the display adapter. The
address answers but does not name the parts: the SCD4x driver reads its
variant back, the BME68x driver its `variant_id` (open item "Which sensor
variants are fitted").

**Bus speed: 100 kHz stays** (decided in phase 3a, the decision
`BOARD_I2C_SCL_HZ`'s comment used to defer). Nothing needs more: the SCD4x
moves about a dozen bytes every 5 s. And nothing yet shows the bus could take
fast mode's 300 ns rise time: the board's pull-ups come to about 20 kOhm per
line (the open item on pull-ups below, unconfirmed), each module adds its own
to the switched `3V3`, and the sensors hang on wires from the 40-pin header.
An estimate, not a measurement: 20 kOhm in parallel with a module's 10 kOhm
(a common value, unconfirmed here) and 100 pF of wiring rise in about
0.6 us -- inside standard mode's 1000 ns, twice fast mode's limit. Raise the
rate only with the pull-ups read off the modules and the rise time seen on a
scope.

**How the SCD4x driver starts, given the power facts above**
(`drivers/scd4x/scd4x_source.h`, `docs/adr/0015-scd4x-driver.md`): it waits
the sensor's 30 ms power-up time first, because the switched `3V3` may have
risen only when EPDiy's init wrote the register; it stops periodic
measurement and reinitialises whatever the reset was; and it logs the serial
number, the variant and `found_measuring` -- whether the sensor was still
measuring, which after a reset that dropped `PWR_EN` it cannot be. Since
phase 3c the firmware runs it, under the sensor manager
(`docs/adr/0017-sensor-manager.md`).

**How the BME68x driver starts** (`drivers/bme68x/bme68x_source.h`,
`docs/adr/0016-bme68x-driver.md`, phase 3b): it waits the sensor's 2 ms
start-up time first, for the same reason; Bosch's `bme68x_init()` then
soft-resets the sensor whatever the reset was, so one a software reset left
configured or measuring starts from its power-on state; it checks the sensor
is asleep before anything goes through Bosch's unbounded wait for sleep mode;
and it logs the chip id, the variant (`BME680`, `BME688` or `unknown`, from
register `0xF0`) and the measurement time, 143 ms by Bosch's estimate with
the 100 ms heater; the first init() also logs the calibration NVM, in five
`calibration (n/5)` lines. Since phase 3c the firmware runs it too.

**The order the firmware brings them up in** (phase 3c,
`apps/firmware_esp32/main/main.c`): the display adapter -- EPDiy's init
raises `PWR_EN` and the blue LED lights -- or, in a
`CONFIG_HAC_DISPLAY_NULL` build, `board_power_switched_3v3_on()`; then
`BOARD_SWITCHED_3V3_SETTLE_MS` (50 ms); then the bus and the boot scan; then
the event loop, whose first poll initialises each sensor, each driver
waiting its own power-up time once more before its first transfer: 30 ms
for the SCD4x (its datasheet v1.7, Table 7, "power-up time", maximum),
2 ms for the BME68x (BME680 datasheet, Table 1, `t_startup`). Nothing
touches the bus while `PWR_EN` is low.

## Per-row signal sequence (STH, CKH, CKV, LE)

**Established 2026-09-07, phase 2b.** Recorded here as a wiring fact in the
same category as the pin table, the GRAY4 nibble order and the pixel clock:
what the panel requires, not how anyone's code is arranged.

The vendor's prebuilt demo (`firmware/T5-ePaper-S3_demo_250901.bin` in
`Xinyuan-LilyGO/LilyGo-EPD47`, flashed to this unit on 2026-09-07) renders
correctly on this panel, which makes the sequence its driver produces a
known-good reference for this glass. The sequence below is what that driver
emits; it is the target any other driver for this board has to reproduce.

**STH is a per-line start pulse generated by the LCD_CAM peripheral, not by
software.** The reference reaches this by routing STH to the ESP-IDF i80
bus's **D/C** pin (`esp_lcd_i80_bus_config_t.dc_gpio_num = STH`) and issuing
each row as a transaction *with* a command phase — `lcd_cmd_bits = 10`,
`dc_levels = { idle 0, cmd 1, dummy 0, data 0 }`, and a transmit call that
passes a real command value rather than "no command". Per row, on the wire,
that produces:

1. **STH high** for one 10-bit command phase — ten CKH clocks, ≈1 µs at the
   10 MHz pixel clock.
2. **STH low** for the entire pixel-data phase that immediately follows,
   clocked out on the same CKH train with no gap.
3. **STH low** at idle between transactions.

The load-bearing part is not STH's polarity during the data — it is that
STH's falling edge sits a fixed, hardware-generated ≈1 µs ahead of the first
data clock, on the same clock train, with no software scheduling in between.

**CKH** is the i80 bus's write strobe (`wr_gpio_num`) and carries both the
command and the data phases continuously.

**CKV** is pulsed *between* the row latch and the data transfer, and is low
while the pixel data is clocked in. **LE** (latch enable) pulses through the
74HCT4094 config register after the previous row's data transfer has
completed and before CKV advances the gate — the order per row being: wait
for the previous transfer to finish, pulse LE, pulse CKV, then start the next
row's transfer.

Two consequences worth carrying forward:

- A driver that leaves STH under software control cannot reproduce step 1.
  Toggling STH with `gpio_set_level()` around the transfer yields a falling
  edge before the data, but its distance from the first data clock is a
  software-scheduling interval of unknown and variable length, not ≈1 µs of
  hardware-clocked command phase. Whether this panel tolerates that is
  **not** established by anything here — what is established is that the
  working driver does not do it that way.
- A driver that holds CKV high across the data transfer is inverted with
  respect to this sequence, which holds CKV low during data and pulses it
  before the transfer.

## Memory budget

**Measured 2026-09-06, phase 2a**, from `idf.py size` and `idf.py
size-components` on the phase 2a bring-up build: `adp_clock`, `adp_log`, the
null display adapter and the FreeRTOS pump, with no Wi-Fi, no MQTT, no
sensors and no real display driver linked in yet. These numbers describe
that build only — they are a baseline, not a steady-state budget.

- **App binary:** 261,197 bytes of the 4 MB app partition — 94% free.
- **DIRAM:** 61,171 of 341,760 bytes used, **280,589 free**.
- **IRAM: reported as 100% used — this figure is misleading and worth
  explaining rather than quoting on its own.** IRAM and DRAM are two views
  onto the same DIRAM pool on the ESP32-S3: whatever IRAM does not claim
  becomes ordinary data heap, so "IRAM 100%" does not mean the chip is out of
  usable RAM, only that nothing more is available for *code that must run
  from IRAM specifically*. The occupants are all ESP-IDF system components
  that are required to live there, not application code: `esp_system`
  (3,882 bytes), `esp_hw_support` (2,254), `xtensa` (2,031, including a
  427-byte vector table), `heap` (1,591), `spi_flash` (1,438). `libhac_core`
  contributes zero bytes of IRAM. **DIRAM free is the number to watch here,
  not the IRAM percentage.**

**Consequence for phase 2b.** The 960×540 GRAY4 framebuffer is 253 KB.
Against 280 KB of free internal DIRAM, that is nearly the entire remaining
budget — which is why `adp_display.c` must allocate it in PSRAM via
`heap_caps_malloc(..., MALLOC_CAP_SPIRAM)`, not from the default heap. An
accidental internal allocation would work fine at first and only fail later,
once Wi-Fi claims its share of DIRAM — the worst possible failure shape,
because the crash site does not point at its cause. Phase 2b should log
which heap the framebuffer actually came from at allocation time, so this is
something observed at boot rather than assumed from this budget.

Free PSRAM is a runtime-only figure (`heap_caps_get_free_size`), not
something `idf.py size` reports. It was measured at runtime in phase 2b --
see "Free PSRAM at runtime" in the open items below.

Re-run `idf.py size-components` when Wi-Fi lands in phase 4 and again when
Matter lands in phase 7: both claim their own share of IRAM and DIRAM, and
this bring-up baseline is what makes their actual cost visible. **Wi-Fi's, in
the build, 2026-10-21** (phase 4e, `docs/adr/0032-wifi-on-the-board.md`): an
image with a network against the same tree without one, +51,140 bytes of
static internal RAM -- 30,184 of it Wi-Fi code in IRAM (ESP-IDF's default
`CONFIG_ESP_WIFI_IRAM_OPT` and `_RX_IRAM_OPT`), 13,136 `.bss`, 7,820 `.data`
-- and +501 KB of image, 1,215,097 bytes in all, 29 % of the app partition. The
run-time share is the board's to measure (open item "Wi-Fi on the board").
Measured on the board the same day, 68 KB; with that, the IRAM optimisations
were turned off: static internal RAM 131,379 bytes with a network, Wi-Fi's
share 33,576.
**MQTT's, in the build, 2026-10-22** (phase 4g,
`docs/adr/0033-mqtt-on-the-board.md`): an image with the network and a broker
against the same tree with the network alone, +3,904 bytes of static internal
RAM (the reporter, the topics, the adapter's state) and +124,500 bytes of
image, 1,363,697 in all, 33 % of the app partition -- about 54 KB of it Mbed
TLS's TLS layer, which esp-tls links for the plain TCP transport and nothing
runs. The adapter's buffers, about 27 KB, are in PSRAM. Its run-time share --
two task stacks, esp-mqtt's client and buffers, the socket, the outbox -- is
an ESTIMATE of 20-25 KB of internal RAM (open item "MQTT on the board").

## Known constraints (vendor warning, verbatim intent)

The e-paper panel must not be partially refreshed for an extended period —
doing so leaves residual ghosting and causes irreversible damage. This is the
hardware fact behind `max_partial_refreshes_before_full` in
`ports/port_display.h`. **Set from observation in phase 2c: 10**
(`docs/adr/0008-panel-timing.md`, "Ghosting, and the budget"); **20 since
2026-10-16**, the owner's choice (`docs/adr/0019-partials-past-the-budget.md`),
accepting close-up outlines from the 11th for fewer full refreshes; **10
again since 2026-12-22**, the owner having seen them in ordinary use (the same
ADR's amendment). Partial refreshes may also go past it while a full refresh
waits for the minimum interval -- by one at the firmware's pace, which draws at
most once per 5 s sensor cycle (11 partials, 60 s between full refreshes, when
readings move in every cycle) -- and the next redraw after the interval is
full. Past it by the budget again at most, 20 in all, half of what this panel
has been driven through: a person tapping
between screens could otherwise have taken it further (ADR 0025) -- until a
change of screen became a full refresh, held by neither the budget nor the
minimum interval (ADR 0034).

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
- **The SCD41 in outdoor air, and its warm-up**: `SCD4X_WARMUP_MS` is an
  ESTIMATE until a run with it at 0. ("Phase 3c's measurements")
- **The supply at the BME680 itself**, behind its module's regulator: BSEC's
  configuration assumes 3.3 V, and near 1.8 V would call for another. ("BSEC on
  the board")
- **Whether 50 is the right boundary** between IAQ's "Excellent" and "Good" in a
  room that rests at 51-53. The owner's (ADR 0021). ("BSEC on the board")
- **BSEC's state across a reboot**: phase 5c. ("BSEC's state restarts at every
  boot")
- **What the SCD41 refuses while it is busy**, its address or the command byte:
  `adp_i2c`'s log at DEBUG tells. ("What the SCD41 does where its datasheet is
  silent")
- **The bus's pull-ups as fitted, and its rise time.** 100 kHz until they are
  known. ("Whether the I2C bus has external pull-ups")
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
- **`now_ms()` across a deep sleep**: phase 5c takes it from the RTC timer.
  ("`now_ms()` across a deep sleep", "`now_ms()` and `persisted_state_t`")

**The panel**

- **Ordinary days with the budget of 10**, by eye: outlines, residue in greys,
  stripes in white. And how many full refreshes they take: 40 a day by an
  ESTIMATE, against 21 under a budget of 20 partials. ("The vendor's full
  refresh", "Residue that survives full refreshes", "Vertical stripes in white
  after a full refresh")
- **The greys under ADR 0035's full refresh**, which darkens them from white
  where the measured table is of the old one: `06_level_match` again, and from
  it ADR 0013's table, the simulator's, `image_gen.py prepare`'s default and the
  interface's grey inks. ("How light each grey level really is")

**Power**

- **The gauge's table**, an ESTIMATE until a cell is run down with the finished
  firmware: phase 5g. ("The battery gauge on the board")
- **Whether the 15 ms without PSRAM after a rise of the rail** are still needed
  since the rework (`BOARD_SWITCHED_3V3_INRUSH_MS`): nothing has run without
  them. ("A reboot loop when the switched `3V3` comes up")

**The network**

- **Home Assistant's long-term statistics over unattended days**, for every
  measurement and without an issue: the acceptance of requirements 16, "Phase
  3". ("MQTT on the board")
- **Wi-Fi gone for an hour**; and whether an attempt the access point refused
  should reset the backoff, since the point is there. The second is the owner's.
  ("Wi-Fi on the board", "MQTT on the board")
- **A session that drops young**, and the growing waits after it. ("The
  reliability fixes on the board")
- **The broker's ACL**, whose `pattern` lines bind every user and not the
  board's alone: whether the file on the Pi has been corrected is not recorded.
  ("MQTT on the board")

**The card, USB and updates**

- **The USB disk's other endings** -- the PC asleep, a charger, the cable pulled
  on a battery --, its throughput, and a second session in one boot. ("The card
  as a USB disk on the board")
- **Firmware from the card**: a copy cut short, an older image back, the version
  in Home Assistant after it, and the card's task's stack, 1,304 bytes free at
  its lowest. ("Firmware from the card on the board")
- **The update screen when an image is refused.** ("Firmware update screen and
  touch lock")

**The screens and the loop**

- **The diagnostics screen's device lines** by eye: `asleep` after
  `touch_sleep`, `no time` after `rtc_stop`. ("Touch, RTC and battery on the
  diagnostics screen")
- **A redraw that draws the same picture, and a flush that fails**: neither has
  come yet. ("How a redraw ends")
- **A whole day of the card's log with the loop in the core**: redraws, late
  BSEC calls and the RTC's landings as in the days before, no resets from the
  rail or the watchdog. ("The core's loop on the board", "A hung firmware
  restarts", "USB sensed and the rail down")
