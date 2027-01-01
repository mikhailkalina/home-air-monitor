# Board log

What was looked at on the board: when, with which image, and what it showed. An entry for each
question or change, roughly in the order they were opened. `board_notes.md` says what holds now; an
entry here says how that was found, and keeps a first reading that a later one corrected.

- `CLAUDE.md` does not load this file. `grep -n '^## ' docs/hardware/board_log.md` lists the
  entries; read the one of whatever you are about to change.
- A run adds a paragraph at the end of its entry: the date, the image's ELF hash, what was seen and
  what was not. What it settles goes into `board_notes.md`, and the question leaves the list at that
  file's end.
- Until 2026-12-23 the entries stood in `board_notes.md`, most of them as its "open items", and
  their text is as it was there: "open item", "above" and "still to see" are of their day. What is
  open now is that file's list, and nothing else.

## Ghosting observed in the simulator — a calibration starting point

**Superseded by the panel, 2026-10-13 (phase 2c).** What the glass actually
does is in `docs/adr/0008-panel-timing.md`, and it is not what this section's
simulator showed: nothing at all is visible from 50 cm through 40 partial
refreshes; close up, the artifact is light outlines of an earlier digit
*inside* the current dark one (undriven dark pixels drifting lighter), not
dark residue behind it, appearing after 11-25 partial refreshes in the worst
realistic pattern. The section below is kept as the record of what was
expected and why the probe watched the headline.

**Observed 2026-09-06, phase 1c**, running `co2_spike_meeting.csv` at
`--time-scale 60` in the windowed simulator, with the unmeasured emulation
constants in `platform/host/epd_emulation.h`.

Ghosting was clearly visible as grey residue of previous readings behind the
64px CO₂ headline — the digits of earlier values remained legible underneath
the current one. The rest of the screen stayed clean. That difference is the
useful part of the observation: artifacts concentrate in the small region that
actually changes between refreshes, because that is the only region receiving
repeated partial updates. Static chrome (labels, rules, the status bar) is
never redrawn and never ghosts.

What this tells us, and what it does not:

- **It does not tell us the real threshold.** The number of partial refreshes
  before artifacts appear is currently a guess in `epd_emulation.h`, and the
  visual severity is a guess on top of a guess. Nothing here should be treated
  as a measurement.
- **It does tell us where to look on the physical panel.** During phase 2c
  calibration, watch the CO₂ headline region specifically, not the screen as a
  whole. A whole-screen impression will understate the problem, because the
  damage-relevant region is a small fraction of the panel.
- **It suggests the current guessed threshold may be too permissive.** If real
  hardware ghosts similarly at the same partial-refresh count, the value
  wants lowering. Confirm against the panel rather than tuning the emulation
  to look better.

Also worth carrying into 2c: the refresh strategy determines the ghosting
region, so a layout change that enlarges or moves the frequently-updated area
changes the wear pattern. This is an argument for calibrating after the screen
layout settles, not before.

## The per-row signal sequence, and first light

**Status 2026-10-12, resolved by changing backend.** This section's two
consequences were chased through four rounds of FastEPD configuration --
routing STH to the i80 D/C pin, inverting its `dc_levels`, taking CKV away
from FastEPD and pulsing it from `ROW_STEP`, parking CKH low at idle,
correcting the data-bus order -- and every round moved the measured behaviour
while the panel stayed blank. The conclusion was that a backend issuing one
software-scheduled transaction per row cannot produce what this section
describes, whatever its settings.

The display backend is now EPDiy (`docs/adr/0007-epaper-backend.md`'s
"Decision reversed"), which generates the per-row structure in hardware: the
line start and latch through the LCD_CAM peripheral and CKV through RMT. This
section stays as the record of what the panel requires -- it is a wiring
fact, not a statement about anyone's code -- but `platform/esp32_t5s3/` no
longer has its own per-row signal code to compare against it.

**First light 2026-10-12.** EPDiy's sequence satisfies the panel: the
bring-up test pattern rendered solid black, `screen_home` rendered from the
same core code the simulator runs, and `update_policy`'s partial refreshes
updated the CO2 headline region in place over several minutes. That is the
phase 2b deliverable, observed on the build that drives the panel through
EPDiy's highlevel API -- see "Panel power" in the open items below for why
that build rendered without `epd_poweron()` (resolved 2026-10-15: the
panel's supply was already up). **Confirmed the same
day** on the reviewed build, which adds the `epd_poweron()`/`epd_poweroff()`
bracket EPDiy documents and an `epd_clear()` before every full refresh: same
image, same partial refreshes, longer full refreshes (below).

## The GPIO pins

Exact GPIO pin assignments for: EPD control/data bus, I²C (sensors +
RTC + touch), SD card if present, battery ADC, user button(s), any
status LED. Resolved 2026-09-06 (phase 2a) — see "Pin assignments"
above. There is no separate status-LED GPIO: the board's one LED is on
the same 74HCT4094 register as panel power.

## Battery gauge / charge-detection chip model

Resolved 2026-09-06
(phase 2a) — there is no gauge IC. Battery is a plain resistor divider
on `BOARD_BATTERY_ADC_GPIO`, valid only while EPD power is on; see "Pin
assignments" above.

## Touch controller: `0x5A`, or a GT911?

**Resolved 2026-10-13
(phase 2d) on the board: `0x5D`.** The boot scan
(`I2C_SCAN_RESULT answered=2 missing=1 unexpected=0 scan=complete`,
image ELF SHA256 `cd89f6e27...`) found the RTC at `0x51` and a device at
`0x5D`, and nothing at `0x5A` or `0x14` -- a GT911 that latched INT low
as it left reset. `BOARD_TOUCH_I2C_ADDRESS` is now `0x5D`;
`BOARD_TOUCH_ALT_I2C_ADDRESS` keeps `0x14`, which this unit has not
shown but which the latch could in principle produce at another
power-up, and which the vendor probes too. The history below is how
the question arose.

Reopened 2026-10-13 (phase 2d); it was marked resolved on 2026-09-06
as "`0x5A`, confirmed **not** a GT911". That came from `src/touch.h:10` in `Xinyuan-LilyGO/LilyGo-EPD47`
(branch `esp32s3`, commit `391b0e2`) -- but nothing in that repository
at that commit includes `src/touch.h` or uses its `TouchClass`. The
vendor's own S3 examples drive a **GT911** through SensorLib instead
(`examples/touch/touch.ino:31` and `examples/demo/demo.ino:32` include
`TouchDrvGT911.hpp`), and find it by probing `0x14` and `0x5D`
(`touch.ino:109,113`; `demo.ino:239,243`, inside the
`CONFIG_IDF_TARGET_ESP32S3` block at `:208`): a GT911 latches `0x5D` if
its INT line is low as it leaves reset and `0x14` if high, and on this
board its reset is a hardware pull-up, so the vendor scans for both.
`touch.ino` probes before `epd_poweron()`, so the touch is reachable
with the panel unpowered. The phase-2d boot scan (`I2C_SCAN` lines)
reports `0x5A` as required and both GT911 addresses as candidates;
correct `BOARD_TOUCH_I2C_ADDRESS` and the "Pin assignments" finding
above from what it shows. If no touch address answers at all, cut the
board's power completely and scan again before concluding anything: the
vendor examples drive INT high first "assuming that the previous touch
was in sleep state", and a GT911 a previous firmware put to sleep stays
asleep across a reset of the ESP32 alone.

## Touch controller part number

**Resolved 2026-10-17 on the board**
(phase 3g, ELF `f63cfdf60...`): `gt911: found address=93 (0x5D)
product_id=911 firmware=4192 (0x1060)` -- a GT911, and the
programming guide's register map confirmed by it. Its configuration:
version 0x42, X/Y maximum 540 x 960 (portrait, the frame the vendor's
swap implies), two touch points, `Module_Switch1` 0x05 (bits 1:0 = 01, a
falling edge; bit 2 set, its meaning not established), checksum
right. Now the host model's defaults. **The address latch is not
stable** (2026-10-20): `0x14` after a power glitch, `0x5D` again after
the next power cycle -- the firmware takes either (open item "The touch
panel on the board"). The history follows. Narrowed 2026-10-13 (phase 2d): it
answers at a GT911 address, and the vendor's S3 examples drive a GT911,
so it is very probably one -- but an address-only probe cannot name a
part. Reading the GT911's product ID (16-bit register `0x8140`, four
bytes, `"911"` and a NUL) closes it; that is the touch driver's first
transaction anyway, so it belongs to whichever phase writes
`adp_input.c`. Also open: whether the address latch is stable across
power-ups. One unit, one power-up seen so far. **Built in phase 3g**
(`docs/adr/0025-touch-input-gt911.md`): every boot's `gt911: found`
line names the product ID and firmware, `touch` at the console prints
them, and the test app's `port_input` case checks for `"911"` -- the
first run on the board closes this item (open item "The touch panel on
the board").

## Phase 2d on the board

**Confirmed 2026-10-13.** The boot scan:
the bus came up with both lines idle-high, the scan completed, the RTC
answered at `0x51` and the touch controller at `0x5D` (the item above),
and `app_main` returned normally on its 3,584-byte stack. The test app
(ELF SHA256 `5f61e780d...`), run twice: `3 Tests 0 Failures`, every
`contract port_i2c adp_i2c` check PASS. The forced hang was real (the
RTC acknowledged and held SDA low) and `recover()` freed it in two
clocks; a stalled SCL ended on the 100 ms software deadline after about
110-120 ms, never on the S3's hardware SCL timeout. Details, and a
transfer on the hung bus that the driver's own clear-bus rescued, in
`docs/adr/0011-i2c-bus-adapter.md`, "Consequences".

## Whether the I2C bus has external pull-ups

`adp_i2c.c` enables the
S3's internal ones (~45 kOhm) either way. Without external ones, rise
times at 100 kHz are marginal on a bus with several devices and a
cable to the sensors -- relevant in phase 3, when the sensors are
wired. The schematic answers it; an idle-line reading cannot.
**Answered by the schematic 2026-10-13, values unconfirmed:** beside
the touch connector `P2`, `N6` and `N7` (10 kOhm) pull SCL and SDA up
to a node fed from `VDD3V3` through `N8`, printed 10 kOhm; `N5` (on
INT) and `N9` (that node to the switched `3V3`) are NC. If `N8` really
is 10 kOhm in series, each line sees about 20 kOhm. With the board
unpowered, SDA to SCL (40-pin header pins 3 and 5) reads about 20 kOhm
if `N6` and `N7` are fitted. The sensor modules add their own
pull-ups, to the switched `3V3`. Phase 3a kept the bus at 100 kHz
until these values and a rise time are known ("Sensors on the bus").

## What a software reset does to `PWR_EN`

**Answered for
`esp_restart()` 2026-10-16:** the owner typed `restart` at the console
(ELF SHA256 `c59289da4...`) and the blue LED stayed lit -- by eye, so a
dip shorter than the eye can see is not ruled out, but the rail is not
switched off. A software reset keeps the sensors powered: an SCD41 that
was measuring is still measuring when the firmware comes back, and a
BME68x keeps whatever configuration it had. Both drivers must reset or
stop their part at init rather than assume a power-on state --
`scd4x_source` does (stop, reinit), and so does `bme68x_source` since
phase 3b (Bosch's soft reset, then a check that the sensor is asleep;
on the host only). It matches the reading below. Still only read,
not seen: the panic and task/interrupt-watchdog reboots, which go
through the same `esp_restart_noos()`; the RTC watchdog and brownout,
which reset the whole digital system.
The question as it stood: Pressing RST drops the
switched `3V3` and with it the sensors' power ("Power rails and
connectors", "Measured"). Whether a panic, the watchdog or
`esp_restart()` does the same is not observed, and it decides whether
the SCD41 is found idle or still measuring after such a reboot. A
console `restart` command and an eye on the blue LED answer it.
**The command exists since phase 3a** (`esp_restart()`, in
`apps/firmware_esp32/main/console.c`); "Sensors on the bus" says what
to watch. **Read from ESP-IDF 5.5, not observed:** `esp_restart()` --
and the reboot after a panic or a task/interrupt watchdog, which goes
through the same `esp_restart_noos()` -- resets the CPUs only
(`esp_rom_software_reset_cpu()`; reset reason 12, `RTC_SW_CPU_RST`),
plus a list of peripherals in
`components/esp_system/port/soc/esp32s3/system_internal.c` that does
not include GPIO. So GPIO0/12/13 may keep their levels across it, and
with them the 74HCT4094 and `PWR_EN`: the rail would stay up and the
SCD41 keep measuring -- unlike RST, a chip reset. A reset that reaches
the whole digital system (the RTC watchdog, brownout) is another case
again. Once a composition runs `scd4x_source`, its `found_measuring`
log field answers the same question from the sensor's side -- after a
`restart` with the source running, it should now read true. The driver
stops periodic measurement at init either way.

## A reboot loop when the switched `3V3` comes up

**Gone
2026-10-16, mechanism not established** -- see the last paragraph.
Seen 2026-10-15
with the phase-3a firmware (ELF SHA256 `52329ece6...`) and the sensors
wired to `P5` and the 40-pin header, on USB power alone. Every boot:
`adp_i2c: bus up ... sda_high=false scl_high=false` -- both lines
**low** at idle, where phase 2d saw both high -- then the scan stops at
its first address (`I2C_SCAN stopped at 0x08: timeout`), then
`epdiy-i80: i80 row output ready`, and the chip resets. That line is
the last thing EPDiy logs before it first writes the 74HCT4094, which
raises `PWR_EN` and with it the switched `3V3`. The reset reason did
not reach the log: the ROM prints it, but a chip reset drops the
USB-Serial-JTAG device and the terminal misses the line. The one that
arrived, `rst:0x15 (USB_UART_CHIP_RESET)`, is a reset from the USB host,
probably the terminal reopening the port. Since 2026-10-15 `app_main`
logs `previous reset reason=... rom_code=...` itself.
Reading, not yet confirmed: (1) the lines are low because the sensor
modules sit on the bus unpowered -- their pull-ups go to a dead rail,
and their chips clamp SDA and SCL through their protection diodes --
for as long as `PWR_EN` is low, which is the whole boot until EPDiy's
init; the RTC and the touch controller lose the bus with them. (2) The
reset is the modules' capacitance and inrush, or a part latched up by
that back-powering, pulling `VDD3V3` -- which `Q4` connects straight to
the switched rail -- below the 2.44 V brownout threshold. Checks, each
decisive: boot with the sensors' `V` wire off `P5`; flash the phase-2d
image with the wiring unchanged (a loop there too clears the firmware);
check that `V` and `G` are not swapped (LilyGO prints the connector
"G 16 15 V") and that `P5` pins 1 and 4 are not shorted with the board
unpowered. Whatever the cause, (1) means the boot scan, and anything
else on the bus, must wait until `PWR_EN` is up while the sensors take
their power from the switched rail.
**Narrowed the same day by the owner's checks:** `V` and `G` are not
swapped. With the battery connected as well as USB the board stops
rebooting, but the boot scan still finds nothing; with the sensors
disconnected it finds the RTC and the touch controller again. So (1)
holds: unpowered sensors take the whole bus down. And (2) is the
supply -- a short or a latched part would not care about the battery.
The likely reading, not measured: the battery, behind `Q5`, holds the
`5V` node up when the USB supply, through its cable and `D8`, sags under
the inrush -- the switched rail feeds the panel's boost as well as the
sensors, and both start at the same register write. (**Corrected
2026-10-22 by the schematic**, "The battery path": with USB plugged in
`Q5` is off; what joins the battery to the LDO's input is `Q3`, and
only once `PWR_EN` is high -- switched on by the same register write
that starts the inrush. Without a battery, the same switch joins the
LDO's input at that instant to the battery node's ~20 uF, at whatever
voltage the charger left them.) Not yet known:
which module draws the inrush, and the reset reason by name (the
`previous reset` line). **Firmware since 2026-10-15:** the bus comes up
and the boot scan runs after the display adapter, once EPDiy has raised
`PWR_EN`, `BOARD_SWITCHED_3V3_SETTLE_MS` later.
**And with that the loop is gone, on USB power alone** (2026-10-16,
ELF SHA256 `c59289da4...`; the owner's check, and the boot scan in
"Sensors on the bus"). So (2) was not the supply alone: the same rail
switching on, with the same modules on the same USB supply, no longer
resets the chip once nothing has touched the bus before it. What did
it is not established. Candidates: the state the ESP32's own I2C pins
were in when the rail rose -- the controller configured, its internal
pull-ups on, a probe just timed out against lines held low -- or the
extra current that put into the unpowered sensors' protection diodes.
The battery's margin hid it, which is why it looked like the supply.
**A brownout again, 2026-10-16** (ELF `a3fca4872...`, the BSEC
firmware): the boot of 16:48 reported `previous reset reason=BROWNOUT
rom_code=3`, once; that boot then ran 21 minutes. **USB power alone --
no battery** (the owner). What the board was doing when the supply
sagged -- starting, raising `PWR_EN`, a full refresh -- the log does
not show: it begins at the boot after. If it recurs, keep the terminal logging
across the reset: ESP-IDF prints "Brownout detector was triggered"
before it restarts.
**Caught, 2026-10-16** (ELF `dd1e81a7b...`, the phase-3e BSEC firmware,
the owner's log of 20:25 local, right after flashing): a boot that itself
reported `previous reset reason=BROWNOUT` ran to `epdiy-i80: i80 row
output ready` and then printed `BOD: Brownout detector was triggered`,
and the ROM restarted it (`rst:0x3 (RTC_SW_SYS_RST)`); the boot after
that ran normally. So at least two brownouts in a row, **each at the
same point as the 2026-10-15 loop**: after EPDiy's last log line before
it first writes the 74HCT4094 -- which raises `PWR_EN`, and with it the
switched `3V3` feeding the panel's boost and the sensors -- and before
its next one (`epd: Space used for waveform LUT`). The bus is not
involved: nothing touches it before that point since 2026-10-15. So
the log points back to reading (2) above for these resets -- the
switched rail's inrush pulling `VDD3V3` under the brownout threshold,
some boots and not others -- placed by the order of the log lines, not
measured. USB alone, no battery (the owner). **Again at 20:54 local**:
after a power cut, a boot reset by the terminal reopening the port
(`previous reset reason=usb`) browned out at the same line; the one
after it ran. Both runs began with a reset from the USB host --
esptool's after flashing, the terminal's after a power cut -- and
browned out in the boots right after it, but the terminal's reset at
20:36 was followed by a boot that ran: too few to call a pattern. What
would settle it: the 3.3 V rail on a scope at `PWR_EN`'s rise; the
cheap mitigations to weigh, in phase 5's power work at the latest: a
slower rise of the switched rail, or more bulk capacitance on
`VDD3V3`.
**Worse with the microSD card, 2026-10-16 22:36** (ELF `f19605034...`,
the first phase-3f BSEC image, the owner's YAT log, a 16 GB card in
the slot): six boots in a row reset themselves at the same point --
each after `epdiy-i80: i80 row output ready`, about 0.9 s later -- before
the seventh ran. Five were the interrupt watchdog (`rst:0x8
(TG1WDT_SYS_RST)`, "PRO/APP CPU has been reset by WDT", `previous reset
reason=interrupt_watchdog`) with no panic printed, the saved PC in
`panic_enable_cache` (`panic_handler.c:285`) or `xt_highint4`: the
watchdog's interrupt entered the panic handler, which then stalled
re-enabling the cache until the second stage reset the chip. One was a
brownout (`BOD: Brownout detector was triggered`, saved PC in
`rtc_brownout_isr_handler`). **On the battery as well as USB, the same**
(the owner): "a couple of resets, then it boots". What was new at that
point: the card's task, started at the top of `app_main()`, was
initialising the card and then reading its whole FAT to count the free
space -- `card mounted` came at 5,780 ms in the boot that ran -- across
the moment `PWR_EN` rose. The reading, not measured: the switched
rail's inrush through `Q4` dips `VDD3V3` itself, behind the LDO, which
is why the battery does not help; the card's current on the same rail
deepens the dip, sometimes past the brownout threshold and more often
to a level the octal PSRAM -- a 3 V part on `VDD3V3` -- does not ride
out, while the detector stays quiet: a CPU stalled on a cache access is
what the stuck PC shows. **Changed the same evening**: the card's task
starts only after `PWR_EN` is up, `BOARD_SWITCHED_3V3_SETTLE_MS` has
passed and the RTC has been read (`start_card()` in `main.c`), and a
mount no longer counts the free space (`sd` does, on demand). To see on
the board: several boots of the new image with the card in, and one
without -- and if the resets persist with no card at all, the card's
timing was not the cause.
**That was not it, 23:32 the same evening** (ELF `f2929013f...`, the
card started after the rail, battery and USB both connected, the card
in): the board never got through -- some twenty boots in under 40 s,
every one reset at the same point, interrupt watchdog (saved PC
`xt_highint4` each time) or brownout (four), and in none of them had
anything of the card run: the `adp_sd` line comes later in the boot. So
the card's mount was not the cause. What the two phase-3f images share,
and phase 3e did not, at that point: `log_tee.c`'s hook. EPDiy raises
`PWR_EN` in `epd_control_reg_init()` and logs `epd: Space used for
waveform LUT` in the next statement (`render.c:245-266` in the pinned
component); in phase 3e that line went to the USB console alone, its
LUT in internal RAM, while in 3f the hook writes it into the ring in the
octal PSRAM -- within microseconds of the rail switching on, in the
inrush. The reading, not measured: a PSRAM transaction in that dip
hangs the memory interface and the CPU with it, short of the brownout
detector's threshold; the brownouts are the same dip going deeper, as
in phase 3e. **Changed**: `main.c` holds the hook off PSRAM
(`log_tee_hold()`) from before the display adapter's init until the
rail has settled, after the bus comes up; the lines of that window go to
the console only, and the file says how many it missed. To see on the
board: boots with the card in, on USB alone and with the battery. If
the interrupt-watchdog resets go and only the occasional brownout of
phase 3e is left, the reading holds; if they stay, it does not, and a
scope on `VDD3V3` at `PWR_EN`'s rise is the next step. In any case the
octal PSRAM not riding out that dip is a hardware weakness firmware can
only step around: anything that touches PSRAM in the first moments
after `PWR_EN` rises is exposed (EPDiy's own framebuffers are
allocated some 20 ms later), and phase 5's raising of `PWR_EN` after a
deep sleep inherits the same rule.
**And with that the resets are gone, 23:45** (ELF `7acd662da...`, the
BSEC image, the card in): the boot after flashing ran through at the
first attempt -- `epd: Space used for waveform LUT` straight after
`epdiy-i80: i80 row output ready`, as in phase 3e -- and the owner saw
no reset since. One boot in the log; the reading holds for now, not
proven. The four lines held off the file in that window are counted in
`rec`'s `4 dropped`.
**Since Wi-Fi, from the card, 2026-10-20 to 22**: eight boots reported
`previous reset reason=BROWNOUT`, every one the boot after one the card
has nothing of -- the pattern of a brownout at `PWR_EN`'s rise, before the
card mounts, in the first boot of a freshly flashed image or after the
terminal's reset. One may be another kind: 13:56:30Z on 2026-10-22 followed
a `power_on` boot that had run 10 s, its last line on the card at 10.1 s,
the Wi-Fi associated and DHCP under way. Up to 10 s of lines never reach
the card before a reset (its flush interval), so whether the supply sagged
at run time -- the radio's current on `VDD3V3` -- or the terminal reopening
the port reset the chip into a brownout at the rail's rise, the card cannot
say. To see: a terminal attached through a cold boot, and `BOD:` after
`adp_net` lines rather than after `epdiy-i80: i80 row output ready`.
**None in sixteen days unattended, 2026-10-24 to 11-08** (the card's
`log/`): three power cuts and a USB host's reset, each boot clean. Two
more at the update of 2026-11-08: 07:57Z, in the boot after the
terminal's reset, and 08:08Z, after the image was copied to the card --
how, the card does not say: the last line before is 08:06:57, the rest
lost with the ring.
**What follows, until the mechanism is known:** nothing may drive the
bus while `PWR_EN` is low and the sensors are on the switched rail.
That binds phase 5 above all: clearing `PWR_EN` for deep sleep, or
waking with it low, must leave the I2C controller deinitialised until
the rail is back. Powering the sensors from the always-on `VDD3V3`
instead would remove the whole question, at the cost of switching
them off by command rather than by rail.

## The sensors' first checks on the board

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

That boot ran on USB power alone. A scan sees the sensors only once
`PWR_EN` is up: before it, they sit on the bus unpowered and hold both
lines low (open item "A reboot loop when the switched `3V3` comes up"), so
the firmware brings the bus up and scans after the display adapter. The
address answers but does not name the parts: the SCD4x driver reads its
variant back, the BME68x driver its `variant_id` (open item "Which sensor
variants are fitted").

1. ~~`restart` at the console, watching the blue LED.~~ Done 2026-10-16:
   it stays lit -- open item "What a software reset does to `PWR_EN`".
2. ~~Wire the sensors and scan.~~ Done 2026-10-16, above.
3. Run `scd4x_source` on the board -- the phase-3c firmware does: its first
   log line names the variant, and its first minutes of readings replace the
   warm-up estimate (`SCD4X_WARMUP_MS`).
4. Run `bme68x_source` beside it: its first log line names the variant
   (open item "Which sensor variants are fitted"); its first readings say
   whether the gas is valid and heater-stable with the 100 ms profile, and
   whether a measurement is ever later than Bosch's 143 ms; and its first
   hour of readings, beside the SCD41's temperature and a reference
   thermometer, gives the three estimates of the open item "The BME68x's
   estimates" their first measured values.
5. ~~The `port_sensor` contract in the test app.~~ **Done 2026-10-16**
   (`idf.py -T hac_platform build`, ELF SHA256 `6ab6ea91b...`):
   `6 Tests 0 Failures`, every `contract port_sensor` line PASS -- the SCD4x
   in periodic and single-shot mode and the BME68x, each through init, a
   measurement, `set_ambient()`, init again without deinit and a second
   measurement. What the log shows beyond PASS:
   - **`board_power_switched_3v3_on()` works**: with the sensors wired and
     EPDiy never run, every `adp_i2c: bus up` line read both lines high,
     and the `port_i2c` contract passed in full on the shared bus.
   - **The parts**: an SCD41 (serial `0x2103c5073b73`) and a BME680
     (`chip_id=0x61`, `variant_id=0x00`) -- open item "Which sensor
     variants are fitted".
   - **The SCD41 refuses `get_serial_number` while it measures**: the
     periodic suite's second init() met it measuring (`found_measuring=true`),
     and the one refused transfer cost three `i2c.master` lines. Whether the
     address or the command byte was refused, the log does not say -- see
     the open item "What the SCD41 does where its datasheet is silent".
   - **Single shots were done by 5 s on the board's clock**: both of them,
     read at the first attempt after 5000 ms, with no refused transfer.
   - **This BME680's first two measurements after init came back
     `gas_valid=true heat_stab=false`** -- the heater did not reach 300 C in
     the 100 ms profile, from cold. Whether it does once warm is the
     firmware run's to show (open item "The BME68x's estimates").
   - **This BME680's calibration**, now the host model's
     (`BME680_MODEL_BOARD_CALIBRATION`).
   - In passing: the `port_i2c` contract's forced hang took five clocks to
     free this time, two on 2026-10-13 -- the RTC's position in its byte
     when the injection stops differs between runs.
6. ~~On the running firmware, unplug the sensors.~~ **Done 2026-10-16**
   (ELF `ea261721f...`, the owner's log of 02:28-02:59; boot at about
   02:28:51 by the log's own clock): both sensors, on one connector, out at
   02:41:45 and back at 02:42:45. Within the poll after the unplug both
   failed (`scd4x ... step=read status=not_found`, `bme68x ... step=start
   status=not_found`), the panel showed `ERR` in every sensor field in the
   next partial refresh, and the display adapter went back to its assumed
   25 C. Three failures in a row each, then re-init attempts 5, 10, 20 and
   40 s apart; the one 25 s after the replug found both (`inits=5
   after_failure=true`), the SCD41 power-cycled by the unplug
   (`found_measuring=false`) and so warming up again, the BME680 burning in
   again. No reboot; the bus only ever refused addresses, never timed out.
   Each attempt cost 12 `i2c.master` lines for the two sensors, three per
   refused transfer. Not yet tried: one sensor alone, which this wiring
   cannot do without separating the connectors.
7. The measurements phase 3c owes (open item "Phase 3c's measurements";
   the first run's are recorded there).

## Phase 3c's measurements

The firmware logs what each needs. Each
replaces an estimate or sets a comparison point, and lands here and at
the estimate's definition. **First run 2026-10-16** (ELF
`ea261721f...`, 30 minutes from boot at about 02:28:51; the owner
warmed the BME680 by hand and breathed on both sensors in the first ten
minutes, unplugged both at 02:41:45-02:42:45 and aired the room
02:45-02:53; a reference sensor in the next room read 21.6 C, 48 %,
1006 hPa):
- *Event loop stack*: `stack_free_min_bytes=3476` at 4.6 s, and never
  lower through the unplug and the recovery: 4,716 bytes used of
  8,192. Kept at 8,192; 6,144 would leave 1.4 KB.
- *Internal RAM after EPD init*: 223,115 against 224,467 before the
  sensors: 1,352 bytes, the drivers' and the manager's static state.
  The event loop's stack, 2,048 bytes larger since phase 3c, comes out
  of the heap after that line.
- *The heater*: `heat_stab=false` at the first measurement after each
  init, and never again in 30 minutes -- the 300 C / 100 ms profile
  reaches stability once the plate has cycled.
- *Gas*: 12.0 kOhm at the first valid reading (300 s), 30.3 kOhm at
  12 minutes; after the replug's power cycle 45.7 kOhm at 6 minutes and
  57.8 kOhm at 16, still rising about 1 kOhm a minute. The 300 s
  burn-in is far short of where the reading settles; how far needs
  hours, without breath on the sensor.
- *Temperature*: over 02:45-02:59 the SCD41 read 0.23-0.54 C (about
  0.45) above the BME680 with its 0.3 C self-heating offset taken off;
  both 0.5-1.8 C above the reference -- but the reference was in
  another room, so neither offset is settled. Next: the reference
  beside the device.
- *Humidity*: BME680 46.3-48.1 %, SCD41 47.1-49.2 %, reference 48 %.
- *Pressure*: 1006.20-1006.30 hPa against the reference's 1006 --
  agreement within its resolution. Seen in the minute samples: a dip
  of 0.2 hPa each time the sensor was warmed by hand to about 30 C
  (02:31:52, 02:39:05) -- the die's temperature, not the air's
  pressure; flat at 1006.28-1006.30 (+-0.01) while the window was open;
  and 0.07 hPa (7 Pa) lower within a minute of closing it, which fits a
  room going from open to the outside to slightly depressurised. Nothing
  at the unplug. One-minute samples cannot resolve faster events.
- *CO2*: about 1,100 ppm in the closed room, 5,423 at the peak of
  breathing on the sensor; eight minutes of airing brought it from
  1,118 to 939, nowhere near outdoor air, so nothing about the
  calibration follows. The warm-up cannot be measured from these logs:
  a value in warm-up is withheld (`warmup`), so where the readings stop
  drifting after a cold start does not show.

**Second run 2026-10-16** (ELF `9c8d96f20...`, the larger type,
~6 minutes): the event loop's stack low-water mark 3,588 bytes free --
the 160px font did not deepen it; partial refreshes now draw for
~320-630 ms (larger glyphs, more rows) and a full one ~1,020 ms after
the clear, against 275-450 and 875 before; the gas's first valid
reading, at 6 minutes, was 78.8 kOhm against 12.0 the day before -- the
burn-in goes on across power cycles.
What each item needs:
- **Temperature and humidity, three ways**: the BME68x's and the
  SCD41's (`bme68x: sample ...` and `scd4x: sample ...`, once a
  minute each, the SCD41's logged even while the BME68x's is shown)
  beside a reference thermometer, after an hour of running. Gives
  `HAC_BME68X_SELF_HEATING_C` its first measured value
  (requirements 13.2), and says whether the SCD41's own offset
  (4 C by default, inside the sensor) suits this board.
- **Pressure** against a local weather report's sea-level pressure,
  corrected for this room's altitude.
- **CO2 after airing the room**: an open window brings it towards the
  outdoor ~420 ppm. With the warm-up seen from a cold start, it
  replaces `SCD4X_WARMUP_MS`; whether the reading moves with the
  pressure handed over (`sensor_manager: ambient handed over`) is a
  separate question, ADR 0018.
- ~~**This unit's BME68x calibration.**~~ **Done 2026-10-16**, from
  the test app's five `bme68x: calibration (n/5)` lines: the host
  model's default since then (`BME680_MODEL_BOARD_CALIBRATION`,
  `platform/host/i2c_models/bme680_model.c`), and the simulator's
  fake-i2c mode runs against it.
- **Free internal RAM after EPD init** (`adp_display: memory budget
  ... free_internal_after_epd_init=`) against 224,467 at the same
  line before the sensors (2026-10-13, "Free PSRAM at runtime").
- **The event loop's stack**: `event_loop: stack low-water mark
  stack_free_min_bytes=...` at its lowest after the drivers have run
  a while -- an init, failures and a recovery included, so the unplug
  test (checks, item 6) belongs in the same run. The task has
  8192 bytes since phase 3c.

## Which sensor variants are fitted

**Resolved 2026-10-16** on the
board (the test app's `port_sensor` contract, ELF `6ab6ea91b...`): an
**SCD41**, serial `0x2103c5073b73`, so single-shot mode is available;
and a **BME680**, `chip_id=0x61 variant_id=0x00` -- the part the host
model is, so the driver's gas path is the modelled one. The history
follows. BME680 or BME688 (the BME68x's
`variant_id` register), and SCD40 or SCD41 (the seller lists both;
read the variant back): the drivers log both, phase 3a/3b.
**SCD4x side done in phase 3a, on the host:** `scd4x_source`'s init
logs `variant=SCD40|SCD41|SCD43|unknown` and the serial number, and
refuses single-shot mode on an SCD40 (`docs/adr/0015-scd4x-driver.md`).
**BME68x side done in phase 3b, on the host:** `bme68x_source`'s init
logs `chip_id=0x61 variant=BME680|BME688|unknown variant_id=0x..`;
Bosch's code handles both parts, so the driver does not refuse either
(`docs/adr/0016-bme68x-driver.md`). The host's model is a BME680 only:
if the board says BME688, the driver's gas path (its own registers and
formula) has met no model, and its first readings are the check.

## The BME68x's estimates (phase 3c)

Five numbers in phase 3b's
driver and model are not measured, each marked at its definition:
the heater profile, 300 C for 100 ms (the datasheet's quick-start
example, `HAC_BME68X_HEATER_*`); the gas burn-in, 300 s of `warm`
(Pimoroni's example, `HAC_BME68X_GAS_BURN_IN_MS`); the self-heating
offset, 0.3 C (a back-of-envelope, `HAC_BME68X_SELF_HEATING_C`); the
heater's ambient temperature, 25 C (`HAC_BME68X_HEATER_AMBIENT_C`); and
the conversion time, which no datasheet gives and which the model
takes from Bosch's own estimate, so no host test can show it wrong.
The host model's calibration is this unit's since 2026-10-16 (the
test app's log). With BSEC linked, its own heater profile and heat
compensation replace the first and third. **First evidence on the
heater, 2026-10-16**: the two forced measurements the test app made
right after init both came back `gas_valid=true heat_stab=false` --
300 C was not reached in 100 ms from a cold plate. Whether it is once
the plate has cycled for a while, the firmware's minute-by-minute
`bme68x: sample ... gas_ohm=` shows: a number, or `error`.

## BSEC on the board (phase 3d)

Built 2026-10-16 with BSEC 2.6.1.0
(`docs/adr/0020-bsec-iaq.md`), verified on the host only. The firmware
with `sdkconfig.bsec` logs what each question needs; the first run
answers them:
- *It runs at all*: the banner says `BSEC2 IAQ`, and `bme68x_bsec:
  sensor ready ... bsec=2.6.1.0 config=bme680_iaq_33v_3s_4d
  state=fresh`; then `heater profile` lines -- on the host 380 C,
  150 C, 200 C for 1000 ms each, then 320 C for 197 ms -- and `iaq
  accuracy from=- to=unreliable`, then `to=low` within about a minute
  (17 measurements on the host) and `gas sensor status ...
  run_in_done=true`. A board that stays at `unreliable` is the timing
  question below, or the sensor.
- *How late the calls come*: every `BSEC called late late_ms=...
  late_calls=...` line. Expected: one per full refresh at least, and
  some partial refreshes'. BSEC tolerates 187 ms. The ADR's
  "Timing" section says what follows if IAQ never reaches `medium` or
  `high`, or flickers with the refreshes: the flush off the event
  loop's task.
- *Accuracy*: `medium` and `high` need BSEC to have seen the air both
  clean and polluted -- an open window, then breath or a marker pen
  near the sensor. Note how long each took, and that every reboot
  starts again from `unreliable` (the item below).
- *Temperature*: BSEC's heat-compensated temperature, in the
  `bme68x_bsec: sample` line once a minute, beside the SCD41's and a
  reference thermometer. The difference gives `HAC_BSEC_DEVICE_HEAT_C`
  (`drivers/bme68x/bme68x_bsec_limits.h`, an ESTIMATE of 0) its first
  value, as phase 3c's temperature item does for the forced-mode
  driver's offset.
- *The module's supply*: the configuration assumes 3.3 V at the chip.
  A meter on the module's VCC pad and, if its regulator's output is
  reachable, there: a reading near 1.8 V would call for the `18v`
  configuration (`cmake/bsec.cmake`).
- *Cost*: the `memory budget` line (BSEC adds 1,476 bytes of instance
  and state and a 4,096-byte work buffer, all static) and the event
  loop's `stack low-water mark`, now with BSEC's calls on that stack.
- *The test app*: `idf.py -T hac_platform -B build-bsec -D
  SDKCONFIG=build-bsec/sdkconfig -D HAC_BSEC=ON build` adds `contract
  port_sensor bme68x_bsec_source+BME68x` lines to the run.

**First run 2026-10-16** (ELF `6d984c914...`, 21 minutes from a USB
reset, the owner's log of 16:11, no reference thermometer, nothing done
to the air):
- *It runs*: banner and `sensor ready ... bsec=2.6.1.0
  config=bme680_iaq_33v_3s_4d state=fresh` as expected; the heater
  profiles at the same calls as on the host -- 380 C from the first,
  150 C at 13.9 s, 200 C at 16.9 s, 320 C for 197 ms from 22.9 s.
- *Run-in*: `run_in_done=true` and accuracy `low` together at the 66th
  measurement (197 s), against the 17th on the host's model: the real
  element took four times as long. Accuracy stayed `low` to the end of
  the log; `medium` and `high` were not tried for (no polluted air).
- *Late calls*: two in 21 minutes. 459 ms, the boot's first full
  refresh (3.4 s); 490 ms, a 588 ms partial refresh that started just
  before a call. No full refresh came after boot -- 14 partial ones,
  under the budget of 20 -- so the steady state's full refreshes are
  still to be seen.
- *IAQ at accuracy `low`*: 48-51 for five minutes after the run-in,
  then 55-81 for the next twelve, while the gas resistance went from
  153 kOhm to a 164.5 kOhm peak (8 min) and back to 158-162, humidity
  from 51 to 54 %, and CO2 fell from 790 to 734 ppm. An index scaled
  to the cleanest air BSEC has seen since boot, not an absolute one.
- *Gas resistance* with BSEC's 320 C / 197 ms: 153-165 kOhm, against
  46-79 kOhm on the forced-mode driver's 300 C / 100 ms in earlier runs
  -- a different heater profile, so not comparable.
- *Temperature*: once the SCD41 had warmed up (9 min on), BSEC's
  heat-compensated value read 0.2-0.35 C above the SCD41's, where the
  forced-mode driver with its 0.3 C offset read about 0.45 C below it.
  Which is nearer the air needs the reference. Humidity: BSEC
  51.4-54.5 %, SCD41 52.6-54.5 %.
- *Cost*: `free_internal_after_epd_init=217499`, 5,616 bytes under phase
  3c's 223,115 -- the 5,572 bytes of instance, state and work buffer,
  and a little code's data. The event loop's stack low-water mark did not
  move from 3,476 bytes free: BSEC's calls are shallower than the
  deepest path already there.

Still open from this list: `medium`/`high` (an open window, then
breath or a marker pen), a steady-state full refresh's lateness, the
reference thermometer, the module's supply, the test app.
**Since ADR 0021** (ELF `a3fca4872...`, same day, not yet flashed) the
screen shows it too: IAQ's band under the number, a question mark
beside it and "IAQ not calibrated" in the footer while the accuracy is
`low`, both gone at `medium`. That is the first thing to see on the
panel.
**Second run 2026-10-16** (ELF `a3fca4872...`, 21 minutes, the owner's
logs of 16:48 and 17:09 -- one boot, 38 s lost between the files; the
owner breathed on the sensors at about 4 and 9 minutes and aired the
room):
- *Accuracy reaches `high` despite late calls*: `low` at 120 s (the
  40th measurement), `medium` at 796 s, `high` at 955 s, then once
  back to `medium` and up again. Two breaths of polluted air and the
  clean air after them were enough -- not the half hour of each that
  Bosch's text suggests.
- *Late calls*: 17 in 21 minutes, 310-1,630 ms. Every full refresh
  made one (6, the boot's included, 0.47-1.63 s); the other 11 were
  partial refreshes that began within about 0.6 s of a call. This run
  redrew 112 times -- 60 for CO2, which the breaths moved by hundreds
  of ppm a cycle -- far more than a quiet room. That calibration got
  to `high` regardless answers ADR 0020's "Timing" question for this
  rate of lateness: nothing to change for BSEC's sake yet.
- *The screen (ADR 0021) as designed*: a status redraw when the
  number came (unreliable to low, 120 s) and when the question mark
  went (low to medium, 798 s); none for the medium/high back and
  forth. The IAQ followed the breaths: 200 at the first, 206 at the
  second, back to 50-60 within three or four minutes.
- *IAQ's band redraws too often*: 20 of the 112 redraws were for a
  change of band, several 6 s apart (419, 425, 431, 443 s; 1070,
  1082, 1094 s) while the index sat at 50-60. BSEC's resting value in
  clean air is exactly 50.000 -- seen in the minute samples and at
  every accuracy change -- and 50 is the boundary between "Excellent"
  and "Good", so the index crosses it back and forth. (**Corrected
  2026-10-20** by three days of 3 s samples: at rest the index sits at
  51-53 and dips to 50; exactly 50.00 in 1-2 % of samples -- ADR 0026.) (The log gives
  no IAQ at each redraw; the cadence and the minute samples make
  flapping the likely reading.) BSEC's other anchor, 200, is also a
  boundary. Not changed; a candidate is a hysteresis -- a band change
  redraws only once the index has also moved some points since the
  last frame. The owner's decision, 2026-10-16: not yet -- test longer
  first, with this as the thing to watch (ADR 0021).
- *Temperature*: in the quiet last eight minutes BSEC's read 0.3-0.65 C
  above the SCD41's (0.2-0.35 C in the first run), and the breaths
  warmed the BME68x by up to 1.5 C where the SCD41 moved 0.3 C -- the
  BME68x's module is the more exposed. Humidity: BSEC 1.5-3 % below
  the SCD41. Still no reference.
- *Gas*: 119-127 kOhm in clean air, against 153-165 kOhm in the first
  run on the same heater profile, at 2-3 % higher humidity.
- *Stack*: the low-water mark stayed at 3,476 bytes free.

**Third run 2026-10-16** (ELF `dd1e81a7b...`, phase 3e, 10 minutes,
the owner's log of 20:25 local): IAQ's band flapping at 50 again, and
more of it -- 13 of the first 19 redraws (98-238 s from boot) were
`reason=iaq` while the index sat at 50-58, so the partial-refresh budget
was spent in 5 minutes and the 21st redraw, at 325 s, came out full.
Still the owner's call (ADR 0021: watch it before adding a hysteresis).
**The flapping, narrowed 2026-10-20** (`docs/adr/0026-iaq-redraw-delta.md`):
three days unattended made it 96 % of all redraws (884 and 1,494 of
921 and 1,568 on 2026-10-18 and 19, 44 and 74 full refreshes, 167 and
292 late BSEC calls -- open item "The touch panel on the board", "In
passing"). IAQ no longer redraws when its band changes but, as the
other readings, when its number has moved by more than 5 points since
the frame on the glass -- the owner's choice, after a first image that
kept the band and added a delta of 10. The noise's excursions above 50
peaked at 51.5 (median), 56.6 (p90), 58 at most, the smallest real
event at 65; about three quarters stay within 5. Replayed through the
simulator, those two days' IAQ redraws fell from 544 and 959 to 215
and 253, the full refreshes from 28 and 49 to 11 and 14, and every move
past a band's boundary by more than 10 was on the glass within 1 s, as
before; the number on the glass was never more than 10 from the air
(it was for 11.6 % of the 18th). At the board's 3 s rate an estimated
280 and 243 IAQ redraws a day on such days. The band on the glass
disagrees with the reading's 4.5 % and 10.4 % of the time (2 % and 4 %
before) -- at rest, the word under the number says which side of 50
the last frame caught. Whether 50 is the right boundary for a room
whose index rests at 51-53 is the owner's (ADR 0021's bands).
**The first image on the board, band and delta 10, 2026-10-20** (ELF
`12ef228cf...`, 43 minutes from 21:09 local, the owner's YAT log, after
a boot that reported `previous reset reason=BROWNOUT`): 41 redraws,
none for IAQ -- 26 for CO2 through a breath at 21:14 (IAQ to 143, drawn
by the CO2 redraws), 6 temperature, 6 status; 2 full refreshes; 6 late
BSEC calls; IAQ at rest 49.5-51.9 in the minute samples.
Still to see on the board with the delta of 5, a day unattended with
the card in: from `log/`, `decision ... reason=iaq` lines, `decision
action=full` lines and `BSEC called late` lines per day, against
884-1,494, 44-74 and 167-292 before; and the redraws of ADR 0027 and
0028 on the same branch, `reason=pressure` (none in the replay) and
`reason=settle` (3-5 a day in the replay).
**The delta of 5 on the board, a night from the card** (ELF
`ec5d8a60f...`, one boot, 2026-10-21 22:04Z to 2026-10-22 07:27Z, 9.4
hours, the card's `log/` copied off by the owner): 73 redraws -- 53 for
IAQ (3 of them full), 9 temperature, 5 `settle`, 4 CO2, 2 status, none
for pressure -- and 5 late BSEC calls, 480-710 ms. Quiet until about 05Z:
11 redraws in the first seven hours, 51 in the two after, when the room
woke (CO2 to 865 ppm, IAQ to 176 at the power cut). Scaled to a day, about
190 redraws, 135 for IAQ, 8 full and 13 late calls, against 921-1,568,
884-1,494, 44-74 and 167-292 on 2026-10-18 and 19, and the replay's 243-280
IAQ redraws a day estimated for such days: the delta does on the board
what the replay said, or better. `settle` fired 5 times (the replay: 3-5
a day). A night, not yet a day with people in the room.
- *A brownout before this boot*: `previous reset reason=BROWNOUT
  rom_code=3` -- ESP-IDF's brownout handler resetting the chip -- after
  the image was flashed. The brownout itself is not in the logs. See the
  item "A reboot loop when the switched 3V3 comes up".

**Fifteen whole days unattended, 2026-10-24 to 11-07** (`b358b13`, the
card's `log/`, local days; 10-28 and 10-31 lost 7 and 8.6 hours to power
cuts): redraws 220-586 a day, **mean 392** -- IAQ 168-479 (mean 294, 75 %),
humidity 4-195 (50), CO2 22, temperature 17, status 4, taps 2.5, `settle`
0-5 (1.5), pressure none; **full refreshes 10-33 (21)**; **late BSEC calls
1-17 (7)**. Days with people in the room redraw twice what the night of
10-21 scaled to (190) and refresh fully 2.6 times as often (8), and are
still 2.4-4 times under 2026-10-18 and 19's 921-1,568 redraws, 44-74 full
refreshes and 167-292 late calls. IAQ remains three quarters of the
redraws.
**The two temperatures over two months** (2026-10-16 to 12-23, the card's
`log/`, 87,327 minutes, the first 20 of each boot left out): BSEC's minus
the SCD41's is 0.26 C in the median and -0.06 to 0.64 in 90 % of them. It
is no constant: a day's median has been anything from -0.12 to 0.70, and
for an hour or more it stood at 0.8-1.0 on five days of October and again
on 2026-12-23 (ELF `ac958fcba...`, 0.89 for 80 minutes). Why is not known.
So an hour beside a reference gives `HAC_BSEC_DEVICE_HEAT_C` to a few
tenths at best; it wants days.

## BSEC's state restarts at every boot

BSEC learns the room: its
IAQ accuracy rises from 0 as its background calibration sees the air
clean and polluted, and its state holds that. Since phase 3d the state
survives a re-init of a failing sensor -- the source keeps it in RAM --
but nothing keeps it across a reboot or a deep sleep: IAQ accuracy
starts from `unreliable` at every boot, and the scale from the
library's defaults. Keeping it is `persisted_state_t`'s (phase 5,
`docs/architecture.md` 4.2, 180 bytes for BSEC 2.6.1.0) and NVS's
(phase 6), not phase 3d's. Bosch's integration example saves it every
few hundred samples; the cost to weigh then is flash wear against
calibration lost. The configuration's four-day history
(`bme680_iaq_33v_3s_4d`) was chosen with this in mind; revisit it
when the state persists.

**Built 2026-12-23** (phase 5c, ADR 0050), four days kept: "BSEC every 300 s, its
state kept", at the end of this file.

## Which addresses the sensors answer at

**Resolved 2026-10-16**
by the boot scan: the SCD4x at `0x62`, the BME68x at `0x77` (SDO high
on this module), nothing at `0x76`, nothing unexpected ("Sensors on
the bus").

## What the SCD41 does where its datasheet is silent

The host model
(`platform/host/i2c_models/scd41_model.h`) assumes, and the driver relies
on, three behaviours the datasheet does not state: the address is
refused while a command executes; a command not allowed in the current
state is refused with a data NACK; a reading still buffered when
measurement stops is discarded. The first matters most -- it is how
`scd4x_source` tells "busy" from "gone". All three show in the first
logs of the driver on the board (and in the `i2c.master` driver's own
NACK lines); correct the model if the sensor disagrees.
**First evidence, 2026-10-16** (the test app, ELF `6ab6ea91b...`):
the second, refused: `get_serial_number` sent to a measuring SCD41 was
refused on the write (`i2c_master_multi_buffer_transmit ... I2C
transaction failed`), but whether at the address or at the command
byte the log does not say -- `adp_i2c` logs its classification at
`DEBUG` only. The first was not exercised: the driver never addresses
the sensor during a single shot, and both shots were ready by 5 s. The
third was not exercised. To settle the first two: raise the
`adp_i2c` tag to `DEBUG` (its `transfer failed ... status=` line names
`NOT_FOUND` for the address, `IO` for a data byte), or a scope.

**Asleep, it is woken by any command, without a `wake_up`** (2026-12-25, the test app). Its datasheet
(3.11.4) knows no way back but `wake_up`, and the driver took it at its word: a sensor that refuses its serial
number is asleep unless it answers `get_data_ready_status`, which one that measures does.

- *The first run* (ELF `ca442830a...`), the sensor's contract with the new `power_down()`: it refused the serial
  number, as one asleep should, and answered the next command within the same millisecond of the log, in both
  modes: `found_measuring=true woken=false`. In single shots the driver started it over all the same, and the
  measurement after it was good. In the periodic mode it left it "to go on", and no reading came:
  `sensor.read_after_power_down_ok FAIL`, 13 cases of 14 passed. In the firmware that would have been a USB
  plug after a cut-off, without CO2 until three stalls of 30 s had started the sensor over (by the code).
- *Fixed*: the driver asks for the serial number twice, 30 ms apart, and takes for measuring only what refuses
  both. The host's model wakes the same way, and showed the same fault before the fix, in the scenario of an
  empty cell too.
- *The second run* (ELF `5058244325...`): 15 cases of 15, `woken=true` in both modes, the second question
  answered each time, so no `wake_up` was sent. And a case of its own for what the button's boot does on an
  empty cell, `scd41 asleep slept_through_the_others=1 answers_after_us=1923 probe_refused=0
  awake_after_probe=0`: it sleeps through 100 reads of the RTC and the BME680; woken by a command it
  refused one more and answered 1.9 ms later; and it *acknowledges* an address-only probe asleep, and 100 ms
  after it is still asleep. So the boot's scan of the bus neither wakes it nor finds it missing.
- *Twice more* the same day, the second time with those answers as checks (ELF `07d0189aa...`): 15 cases of 15
  each time, the same three answers, 1.92 and 1.98 ms.
- That `power_down` does put it to sleep is known from the power probe, 0.13 mA less through a deep sleep of the
  board. Whether it refuses a command at the address or at the first byte is open here as well; the
  acknowledged probe speaks for the byte.

## Whether the RTC (PCF8563) is wired to survive deep sleep for real-time timestamps, or is only used for scheduling

**Answered by the
schematic 2026-10-16** ("The RTC"): it runs from `VCC_RTC`, not from
`PWR_EN`'s rail, with a backup cell, so deep sleep does not stop it;
since phase 3e it is the device's wall clock (ADR 0023). Whether the
cell holds it with the board unpowered is the item below.

## The RTC on the board (phase 3e)

Built 2026-10-16 (ELF
`e26c8ec48...`, and `dd1e81a7b...` with BSEC), verified on the host only
(`docs/adr/0023-wall-clock-and-the-time-of-the-last-update.md`).
The boot log's `main: wall clock source=... rtc=... rtc_unix_ms=...
kept_across_reset=...` line and the console's `time` answer each check:
- *What the RTC holds before anything here set it*: `time` at the first
  boot -- `rtc: VL set` and a 2000s date if the chip lost power since
  the vendor's firmware last wrote it, `rtc: implausible year` if it
  kept a time this firmware rejects, a valid time if the factory demo
  set one and the cell kept it. The footer shows that time or
  `updated --:--` accordingly.
- *Setting it*: `time_set <YYYY-MM-DDTHH:MM:SSZ>` in UTC, then `time`:
  `source="console"`, the RTC `valid` and within a second. The footer
  turns from `--:--` into the time at the next poll (a status change),
  follows the redraws after that, and nothing redraws while the
  readings hold still.
- *The backup cell*: remove all power -- USB and battery -- for some
  minutes, then boot. `rtc: valid` with the time right means the cell
  is fitted and holds; `rtc: VL set` means it is not, or is flat (it
  charges while the board is powered, so try again after a day on
  USB). Record either outcome here.
- *A software reset*: `restart` with the clock set; the next boot's line
  should read `kept_across_reset=true` (ESP-IDF keeps its system time in
  RTC registers a CPU reset does not clear -- read, not seen) and then
  `source=rtc`.
- *Drift*: an ESTIMATE of about a minute a month (a 32.768 kHz
  crystal's ±20 ppm) until phase 4's SNTP corrects it. `time` against a
  reference a week or two after `time_set` gives this unit's figure.
  **Since phase 4f** the network measures it every hour, with nobody
  watching: open item "Time from the network on the board". Its first
  answer, 2026-10-21, found the RTC 12.9 s behind: -29 ppm since the
  `time_set` of 2026-10-16 (±3, the hand-typed second), if nothing wrote
  it in between. **Measured by the network over a night, 2026-10-22:
  -20.8 ppm** (nine hourly samples, ±2.0 hour to hour), about 54 s a month
  -- the ESTIMATE holds; the -29 was its own assumptions'. A power cut of
  6.5 hours the same day cost 2.6 s more than that (open item "Time from
  the network on the board").
- *The autumn change*: 2026-10-25 at 01:00 UTC; if the device runs
  through it, its next redraw shows the hour step, 03:59 -> 03:00 in
  Vilnius.

**First run 2026-10-16** (ELF `dd1e81a7b...`, the BSEC image, the
owner's log of 20:25 local):
- *What the RTC held*: `rtc: VL set`, 2000-01-27T05:06:30Z at boot,
  registers `08 00 A5 07 05 27 05 01 00` -- VL set, Control_status_1
  at its power-on value (TESTC), nothing ever written. `wall clock
  source=none`, so the footer had no time. And it was **running**: a
  minute later `time` read 05:07:25. Read back, not established: a
  power-on of the chip on about **2026-09-20 at 12:19 UTC** -- 26 days
  5 h 6 min before this boot, if it started from 2000-01-01 00:00 with
  weekday 0 (the register's 5 is that plus 26 days; the calendar's
  2000-01-27 was a Thursday, 4) -- and the chip counting ever since.
  If the board was ever without USB and battery after that date, the
  backup cell carried it through; if it never was, nothing follows.
- *Setting it*: `time_set` with a bad argument was refused
  (`"2026-10-16T17:28:402>" is not YYYY-MM-DDTHH:MM:SSZ`); the next,
  `time_set 2026-10-16T17:35:40Z`, gave `rtc=ok system=ok`, local
  20:35:40 UTC+03:00, `source="console"`, and the registers `00 00 40
  35 17 16 05 10 26` -- VL and TESTC clear, weekday 5, a Friday. The
  footer's status redraw followed 1 s later (`reason=status`), its
  rectangle 381 rows tall, from the headline's top to the footer:
  EPDiy's difference pass took 75 ms, 196 us a row as
  `EPD_SIM_DIFF_PER_ROW_US` has it, and the whole flush 648 ms.
- *Quiet readings, no redraws*: none between 329 and 566 s of uptime,
  nor between the time_set's redraw and the next reset, 37 s later.
  No `reason=periodic` anywhere.
- *A short unplug*: the owner unplugged USB (the only supply; no
  battery) and plugged it back, within the 37 s after the time_set's
  redraw. The first boot in the log after it is **not the power-on
  one**: it reports `previous reset reason=usb rom_code=21`, a reset
  from the USB host -- the terminal reopening the port, as on
  2026-10-15 -- so the power-on boot before it ran unlogged, while the
  terminal was reconnecting. That boot read the RTC and set the system
  time, and the reset after it kept it (`kept_across_reset=true`, the
  system time in RTC-domain registers a digital-core reset does not
  clear, as read in ESP-IDF's source). Then `source=rtc rtc=rtc:
  valid`, 17:36:19Z; `time` a few seconds later: system and RTC
  17:36:25Z, agreeing to the second. (Read at first, wrongly, as an
  unplug that did not cut the power; the owner confirmed USB alone.)
  The SCD41 came back `found_measuring=false`.
- *Cost*: `free_internal_after_epd_init=217247`, 252 bytes under
  phase 3d's 217,499; the event loop's stack low-water mark unchanged at
  3,476 bytes free.
- *On the glass* (the owner, by eye): as expected -- "updated --:--"
  before time_set, the time after.

**Second run 2026-10-16, the backup cell** (same ELF, the owner's log
of 20:52 local): USB -- the only supply, no battery -- out for more
than a minute, then back. The log again starts after the power-on
boot: a boot reset by the terminal (`previous reset reason=usb`) that
browned out when `PWR_EN` rose ("A reboot loop ..." in the open items),
then one after the brownout that ran: `wall clock source=rtc rtc=rtc:
valid rtc_unix_ms=1792173275000 kept_across_reset=true`, 17:54:35Z.
**The RTC came through the power cut with VL clear**, so its supply
never fell below what its oscillator needs: the cell is fitted and
held it, for one to two minutes at least. Twice confirmed: the
unlogged power-on boot found it valid too, or nothing would have set
the system time that the later boots kept. Not shown by the log: that
it kept *counting* -- the RTC is the only clock across the gap. VL
clear makes a stopped oscillator unlikely; `time` against a reference
clock settles it, and is the drift's first data point. One reference
before the cut agrees: the log file's name, 20:52:05 local, against
17:52:06Z worked out for its first line from the RTC-set clock.
Still open: `time` against a reference (a stopped clock during the cut
would show as the outage's length behind; otherwise, the drift since
time_set); a longer outage -- hours -- for the cell's capacity; the
cell's charge after days unpowered; the autumn change. **`restart`
itself seen 2026-10-20** (phase 3g's image): `previous reset
reason=software`, then `wall clock source=rtc rtc=rtc: valid
kept_across_reset=true` -- the system time survived the CPU reset, as
read in ESP-IDF's source, and the RTC agreed. A tip for these: YAT's own time stamps on each line
give the log an outside clock.

## The microSD card on the board (phase 3f)

Built 2026-10-16,
verified on the host only (`docs/adr/0024-sd-card-recordings-and-debug-log.md`).
What each check is to show, and the lines that show it:
- *Boot without a card*: one `card_writer: no card: recording and the
  log file are off until one is mounted state=no_card` line, and
  nothing about the card after it -- no ESP-IDF `sdmmc_*` or
  `vfs_fat_sdmmc` lines, though a quiet mount is tried every minute.
  Everything else as before; `sd` says `SD no_card`, `rec` says
  `REC off (no_medium)` with rows dropped and counted.
- *Insert a card and `sd_mount`* (FAT32): `SD_MOUNT ok`, then `card
  mounted card=... capacity_mb=... spi_khz=... free_internal=...
  free_psram=...`; `recorder: recording
  path=data/<day>_scd4x.csv` and `..._bme68x.csv` at the next rows;
  `rec` shows both files growing. The log file gets the boot's lines,
  kept in the ring since boot, unless more than 1024 were logged
  meanwhile -- then a `log: N lines lost before this one` line. Without
  `sd_mount` the automatic attempt finds it within a minute.
- *The cost*, from the `card mounted` line and `adp_display: memory
  budget ... free_internal_after_epd_init=`: internal RAM against
  217,247 (phase 3e's BSEC image, the last measured) and PSRAM against
  7,347,640 after EPD init (phase 2d) minus the ring's 327,680 bytes;
  the event loop's stack low-water mark against 3,476 bytes free; the
  card's task's own (`card_writer: stack low-water mark`, of 6,144).
- *No stall on the loop*: `rec`'s `the longest post` (microseconds,
  expected tens) beside `slowest write` and `slowest flush` (the
  card's milliseconds the event loop did not wait); the hourly
  `recording stats` line carries both.
- *Hours unattended*: the bytes per day (`rec`, `sd`), for the caps
  (`RECORD_DATA_DIR_CAP_BYTES`, `RECORD_LOG_DIR_CAP_BYTES`, estimates)
  and the log's volume, which nothing has measured.
- *A power cut in the middle of a write*: the card mounts at the next
  boot, every file opens on a PC and in the simulator, and at most one
  flush interval (`RECORD_FLUSH_INTERVAL_MS`, 10 s, an estimate) is
  missing before the cut; the new boot writes the day's next file
  (`_2`).
- *A card pulled without `sd_eject`*: `the card stopped answering:
  unmounted, recording off state=lost`, and recording resumes when it
  is back and mounted.
- *On a PC*: a day's `data/<day>_scd4x.csv` opens in a spreadsheet,
  and `simulator --recording` with both of a day's files plays it,
  `[sim] recording ... plays source id 1` and `2`, the wall clock at
  the first row.
- *The supply*: an SD card draws tens of milliamps while it writes, on
  `VDD3V3` -- the rail behind the brownouts of the open item "A reboot
  loop when the switched 3V3 comes up". A brownout at a flush, or at
  boot with a card inserted, belongs there.
- *The test app*: `idf.py -T hac_platform build` with a card in the
  slot adds `contract port_files adp_sd` lines; without one the case
  is IGNORED and says why.

**First run 2026-10-16 22:36** (ELF `f19605034...`, the BSEC image,
a 16 GB card, `SD16G`, 14,772 MB, at 20 MHz): six boots reset
themselves when `PWR_EN` rose -- read first as the card's mount, then,
after a second image (23:32) that never booted at all, as the log's
hook writing PSRAM in the rail's inrush; the open item "A reboot loop
when the switched 3V3 comes up" has both and the change made for
each. The seventh ran: `card mounted` at
5,780 ms -- the mount had spent about 5 s counting the free space, a
whole-FAT scan, since dropped from the mount -- `free_internal=184043
free_psram=6711076`; both recordings opened at 6.9 s
(`data/2026-10-16_bme68x.csv`, `..._scd4x.csv`), the card's task's
stack low-water mark 2,664 bytes free of 6,144, the event loop's 3,412
(3,476 before this phase). `free_internal_after_epd_init=195983`,
21,264 under phase 3e's 217,247: the 12.8 KB of static RAM this phase
adds, the card's task's stack and queues -- then allocated before the
display -- and the SPI bus.
**Second run, 23:45** (ELF `7acd662da...`, the BSEC image with the
log held off PSRAM while the rail rises; no reset): `card mounted` at
973 ms, with no free-space count; `free_internal_after_epd_init=204327`,
12,920 under phase 3e's 217,247 -- the 12.8 KB of static RAM this phase
adds, as the build said -- and `free_psram_after_epd_init=7021416`;
after the mount `free_internal=184551 free_psram=6711432`, the event
loop's 8 KB stack and its 253 KB diff buffer included. The card's task's
stack low-water mark 2,688 bytes free of 6,144; the event loop's 3,412.
Recording into `data/2026-10-16_scd4x_5.csv` and `..._bme68x_5.csv` --
the day's fifth files, the boots before having each started their own,
as designed. `rec` after four minutes: 44 SCD41 rows, 2,316 bytes (53 a
row, about 0.9 MB a day at 5 s), 75 BSEC rows, 6,195 bytes (83 a row,
about 2.4 MB a day at 3 s), nothing dropped; the log 85 lines, 10,424
bytes, the 4 held lines its only loss; the ring 16 lines at most, never
full. **The event loop's longest post into the card's queue: 33 us;
the card's slowest write 102.6 ms and slowest flush 87.8 ms** -- what
the loop would have waited had it written itself. `sd`: 14,763 MB
free, answered within a quarter second (the card's FSINFO held the
count this time); `data/` 10 files, 122 KB, `log/` one file, 112 KB.
**Six days unattended, from the card copied off on 2026-10-22**
(`log/2026-10-16` to `-22`, `data/` alike, analysed locally): the night of
2026-10-21 to 22 recorded 17,260 rows with none dropped, the slowest flush
112 ms, the event loop's longest post 38 us. Two things seen for the first
time:
- *A power cut* (all power gone at about 07:27Z on 2026-10-22, open item
  "Time from the network on the board"): the card mounted at the next
  boot, every file of the day read, the last rows 07:27:03Z and 07:27:05Z
  -- within the 10 s flush interval of the cut -- and the boot wrote the
  day's next files, as designed.
- *A card pulled without `sd_eject`* (phase 4g's image, about 14:26Z):
  found at the next write, 14:27:22Z -- two `diskio_sdmmc: Check status
  failed (0x107)` lines, `recorder: recording stopped state=no_medium
  ... rows_dropped=37`, and `card_writer: no card ... state=no_card`, not
  the `state=lost` this item expected; `log: 28 lines lost while the card
  could not be written`; the card's task's stack low-water mark at its
  lowest yet, 2,048 bytes free of 6,144. The card back in, the minute's
  quiet mount found it at 14:29:57Z and recording went on in the day's
  tenth files. No reboot, nothing else held up.

**The slowest flush yet, 2026-10-22** (ELF `6c4244ce7...`, the owner's
YAT log, `card_writer: recording stats`): 270 ms in the second hour of a
boot, against 160 ms at most over the three days before; the event
loop's longest post 35 us all the same -- the card's task waited, nothing
else did.
**Two months of the card, 2026-10-17 to 12-18** (images of phase 3g to the
probe's, the card's `log/` and `data/`, analysed locally): 3.14 MB of
recordings a day over 48 whole days (3.03-3.20) and 0.73 MB of log a day
over 62 (0.36-1.29). So the caps, 1 GiB and 512 MiB, hold about 340 days
of recordings and 730 of the log; nothing has been removed by them yet,
and the estimates in `record_limits.h` are these figures now. The slowest
flush of the two months 395 ms.
Still to see: a day on a PC and in the simulator, the test app.

**Closed 2026-12-23.** What was left has been done on the way: the test app ran `port_files`
against the card (2026-10-20, none of its cases ignored), and whole days of the card's files have
been read on a PC and replayed through the simulator (ADR 0026).

**The free space `sd` prints is too high** (2026-12-23, version `6056317`): 14,553 MB free, 210 less
than on the freshly formatted card, while `data/` (403 files) and `log/` (68) hold 237 MB. The count
is the one in the card's FSINFO sector, which FatFs trusts. The reading, not proven: the PC writes
`home_air_monitor.bin` to the lent card without correcting that count, and FatFs adds the file's
clusters to it when the installed update is deleted; the card's logs name 21 installs of 1.4 MB, 29
MB in all. Left as it is: nothing but `sd` reads the count, FatFs refuses a write by it only at zero,
and `CONFIG_FATFS_DONT_TRUST_FREE_CLUSTER_CNT` would cost a scan of the FAT, some 5 s here.

*2026-12-29*: the diagnostics screen shows it too, to a tenth of a GB (ADR 0041, amended). With the card on the PC's cable Windows
had 14,495 MB free, and the board a minute later, an update installed from it, 14,545: 50 MB too high, 14.2 GB both.

## The touch panel on the board (phase 3g)

**Done 2026-10-20**:
every check below seen, the test app's included; one fault found and
fixed on the way (the controller's address, below). Built 2026-10-17,
verified on the host only (`docs/adr/0025-touch-input-gt911.md`): the
GT911 driver and `port_input` over it against a model written from
Goodix's documents, the firmware and the test app built. What each
check is to show, and the lines that show it:
- *The part*: the boot's `gt911: found address=... product_id=911
  firmware=... attempts=... trigger=... config_checksum_ok=` and
  `configuration (read, never written) ... x_max= y_max=
  touch_number= module_switch1=`; `touch` prints the same. Closes the
  open item "Touch controller part number" with the product ID and
  firmware. The register map these come from is the programming
  guide's, not checked against a legible copy: "911" read back is its
  proof. `attempts` above 1 says the 50 ms settle after the wake pulse
  (`GT911_WAKE_SETTLE_MS`, an ESTIMATE) was short.
- *The cost of init*: `adp_input: touch ready status=0 took_ms=` --
  about 90 ms with the controller awake, on the touch task since
  2026-10-20 (before that `main: touch status=0 took_ms=`, in front of
  the first frame).
- *The four corners*: a finger at each corner of the glass, then
  `touch`: its `TOUCH event` lines give each event raw and mapped. The
  mapped ones should be near (0,0), (959,0), (0,539), (959,539). If
  not, correct `BOARD_TOUCH_SWAP_XY` and `_MIRROR_X`/`_MIRROR_Y` in
  `board_config.h` -- now the vendor's choice, swap and Y mirrored --
  and record here what the raw corners were.
- *A tap*: the diagnostics screen comes up, `event_loop: tap next=
  diagnostics`, then `screen changed screen=diagnostics by=tap
  latency_ms=... action=partial`. The latency is the time from the
  finger's lift to the end of the flush; the panel model predicts
  about 1,080 ms for the change of screen. A second tap goes home; a
  minute untouched goes home too (`by=timeout`).
- *A finger during a full refresh*: tap while the panel flashes (the
  first frame, or a full refresh after the budget). The tap should
  still switch the screen once the refresh is done; its `latency_ms`
  then includes the wait. EPDiy's render tasks outrank the touch task
  on both cores while they drive the glass.
- *Sleep, a reset, and init waking it*: `touch_sleep`, then `touch`
  (`ASLEEP`), then `restart`; the next boot's `gt911: found` line
  should come with no error -- `init()` woke it -- and taps work. Then
  `touch_sleep` and `touch_wake` without a reset: `TOUCH_WAKE ok in
  ... ms`.
- *The bus shared*: while tapping and dragging, the sensors keep their
  once-a-minute `sample` lines and the sensor manager logs no new
  `source failed`; no new `i2c.master` error lines. `touch`'s counts:
  `failed` reads should stay 0, `lifts timed out` too -- a count there
  means the controller's report of a lift was not seen and the 250 ms
  timeout (`GT911_INPUT_LIFT_TIMEOUT_MS`, an ESTIMATE) lifted the
  finger.
- *The test app*: `idf.py -T hac_platform build` adds `contract
  port_input adp_input+GT911` lines -- the name, the configuration,
  the untouched checks, the finger checks marked not exercised -- and
  a sleep-and-wake case that prints `while asleep the address answers`
  or `is refused`: the host model assumes refused.
- *For phase 5*: GPIO47, the touch INT, is not one of the S3's RTC
  GPIOs (0-21), so it can wake the chip from light sleep only, not from
  deep sleep -- the vendor's example says the same ("The touch
  interrupt uses non-RTC-IO"). Read, not tried.

**First run 2026-10-17** (ELF `f63cfdf60...`, the BSEC image, the
owner's log of 08:06 local, two minutes, six taps):
- *The part*: as the item "Touch controller part number" records --
  a GT911, `attempts=1` (the 50 ms settle after the wake pulse was
  enough for a controller that was awake; a sleeping one is still to
  try), the interrupt on GPIO47 on the falling edge its configuration
  selects. Init took 86 ms (`main: touch status=0 took_ms=86`), against
  75 estimated.
- *Taps*: all six switched the screen, home and diagnostics in turn.
  Each reached the event loop 1-2 ms after the finger's lift (the
  decision's `now_ms` against the tap's `up_ms`), and the screen
  changed `latency_ms=1163` to `1173` after it: about 80 ms of
  rendering and diffing on the event loop, then EPDiy's 1,068 ms for
  the 920 x 500 partial refresh (draw 959, diff 99) -- the panel
  model's 1,080 within 1.1 %. The simulator's latency leaves out the
  80 ms of rendering.
- *The diagnostics screen* redrew once on its own while it was up, an
  88 x 24 px status word (281 ms): it redraws only what changed.
- *The budget*: each change a partial refresh, as designed -- six taps
  took the count from 5 to 12.
- *BSEC*: three of the six changes made its call late (430, 660 and
  290 ms against 187): the 1.07 s flush runs on the event loop's task,
  as ADR 0020's "Timing" expects of any long flush. Touch adds such
  flushes only while someone taps.
- *The bus shared*: no `i2c.master` lines, no `source failed`, the
  sensors' samples on time through the taps -- two minutes only.
- *The cost*: `free_internal_after_epd_init=201375`, 2,952 under phase
  3f's 204,327 (the static RAM); after the card's mount 176,143, 8,408
  under 3f's 184,551 (with the touch task's 4 KB stack and the queue);
  the event loop's stack low-water mark 3,384 bytes free (3,412 in 3f).
  **The touch task's own: 1,488 bytes free of 4,096**, reached within
  70 ms of boot, before any finger -- its low-water mark's own log line
  (an ESP_LOG with fields, through the log tee) is the deepest thing it
  does. Kept at 4 KB: 1.5 KB of margin.
- *Not explained yet*: the touch task ran once about 50 ms after its
  interrupt was enabled, before any finger. Read as an edge latched
  while the line was the driver's, an empty read; `touch`'s counts
  (`empty`) will say.
- *The coordinates*: the six taps landed at (939,81), (154,293),
  (223,259), (133,264), (190,201), (158,318) -- plausible, but where
  the finger was is not recorded: the corner check is still to do.

Still to see: the four corners with `touch`; a finger during a full
refresh; `touch_sleep`, `restart` and `init()` waking it;
`touch_sleep`/`touch_wake`; the diagnostics screen's timeout; the
test app; an hour of touches beside the sensors.
**Three days unattended, 2026-10-17 to 20** (the same image, from the
card's `log/` and `data/`, 2026-10-17 05:06Z to 2026-10-20 12:23Z, and
the owner's YAT log of 2026-10-20 15:33 local):
- *Seen working*: the corners -- four taps at (9,23), (948,6),
  (925,513), (53,502) in turn, top left, top right, bottom right,
  bottom left (2026-10-19 17:03Z): the vendor's swap and Y mirror are
  right, `BOARD_TOUCH_*` stay. A finger during a full refresh -- at boot,
  `up_ms=1083` inside the first frame's flush, the change on the glass
  `latency_ms=4440` after it; another inside a budget's full refresh,
  3,404 ms. `touch_sleep` then `touch_wake` 15 s later: `woken
  attempts=1`, taps working at once. The diagnostics screen's timeout,
  twice, 60.0 s after the tap. Taps faster than the screen changes: each
  change waits for the one before (1,395-2,309 ms), the 21st redraw
  after a full one comes out full (`action=full`, 3,402 ms); never
  past the budget. 45 taps in all.
- *The bus shared*: three days, no `i2c.master` line, no `source
  failed`, no timed-out lift.
- **A panic, and a boot loop, 2026-10-20 -- the firmware's fault,
  fixed.** The owner plugged a cable in (USB and battery connected,
  a connector or the touch flex disturbed). The touch controller, on
  `VDD3V3` through the flex at `P2`, came back from that with **the
  other address, 0x14** -- the latch at its power-up, which the ESP32
  never saw. The running image panicked (12:23:23Z, no terminal
  attached, no backtrace), and from then on every boot did: `gt911:
  found address=20 (0x14) ... attempts=36`, then a `LoadProhibited` in
  `gpio_install_isr_service()` -> `esp_intr_alloc()`, `EXCVADDR`
  0x00060c23 -- a saved PS register value where an interrupt
  descriptor's pointer should be -- three boots running, until a USB
  reset found it at 0x5D again. The cause: for a second the driver read
  the product ID at 0x5D, a data transfer each time, and ESP-IDF's I2C
  driver logged three error lines for every refusal from inside the
  call -- on app_main's stack, 3,584 bytes, through the log tee's
  `vsnprintf`. It overflowed into the heap, and the next allocation of
  an interrupt met the damage. **Confirmed** by the same image in the
  same state at 16:32 local the same day (the owner's YAT log): a loop
  of eleven boots, the controller still at 0x14 -- an ESP32 reset does
  not reach its latch -- each crashing in `esp_intr_alloc()` after the
  storm of `i2c.master` lines, and one of them stopped first by
  FreeRTOS's own check: `***ERROR*** A stack overflow in task main has
  been detected`. The first panic is most likely the same
  on the touch task's 4 KB (1,408 bytes left at its lowest from its own
  log lines), at the first failed read after the address changed; not
  proven. **Changed** (`docs/adr/0025-touch-input-gt911.md`, "The
  controller's address"): the controller is found by address-only
  probes of both addresses in turn -- a refused probe logs nothing; the
  first init runs on the touch task, not app_main, and the task has 6 KB;
  a failed read looks for the controller again at once, at both
  addresses, and every minute while it is nowhere. To see on the board:
  a boot with the controller at 0x14 (`found address=20`), and the
  touch task's low-water mark after a failed read (`touch`).
- *The address latch is not stable*: 0x5D at every boot before, 0x14
  after the glitch, 0x5D again after the next. The GT911 latches from
  INT's level as its reset rises, at its own power-up; GPIO47 floats
  then. An option not taken: the S3's pull-down on GPIO47 would make
  it 0x5D whenever the ESP32 is running, for about 70 uA while a
  falling-edge INT idles high. The firmware takes either address now.
- **The fix on the board, 2026-10-20 16:35 local** (ELF `6f8a91905...`,
  the owner's YAT logs of 16:35): the controller still at 0x14 from the
  glitch, and found there at the first attempt -- `gt911: found
  address=20 ... attempts=1`, `adp_input: touch ready status=0
  took_ms=79`, not one `i2c.master` line from the search, no panic, the
  first frame no longer behind it. Then `restart` (a software reset,
  `previous reset reason=software`): found at 0x14 again at once,
  `took_ms=89`. The touch task's low-water mark 2,288 bytes free of
  6,144 at boot. The one `i2c.master` NACK in the second boot is the
  SCD41's, by design: after a software reset it is still measuring
  (`found_measuring=true`) and refuses the serial number the driver asks
  for first.
- **Sleep, a reset, and `init()` waking it -- seen 2026-10-20 16:39
  local** (the same image, the owner's YAT log): two taps, 1,164 and
  1,177 ms to the glass; `touch_sleep` (`gt911: asleep: INT held low
  until woken`); `restart` 16 s later. The boot's scan found nothing at
  0x14 or 0x5D (`answered=3`): **asleep, the GT911 refuses its address**
  -- what the host model assumed -- and **an ESP32 reset does not wake
  it**. Then the touch task's init: the wake pulse, `gt911: found
  address=20 ... attempts=1` -- the 50 ms settle is enough after a real
  sleep too -- `touch ready took_ms=90`, and taps working at once.
- **The test app, 2026-10-20 16:43 local** (ELF `0192cce1e...`, the
  owner's YAT log): `9 Tests 0 Failures 0 Ignored`, twice, 246
  contract lines PASS and none FAIL. `port_input` against the real
  controller: it names itself `911`, nothing to poll while untouched,
  `poll()` never waits; the finger checks say they were not exercised.
  The sleep-and-wake case: `while asleep the address is refused (3)`
  (`HAL_ERR_NOT_FOUND`), the wake 61 ms, its address answering after.
  The first run met the controller at 0x14, the second -- after a
  reset from outside the log, a power cycle by the address -- at 0x5D:
  both paths pass. The touch task's low-water mark 2,508 bytes free of
  6,144.
- *In passing*, from the same days: IAQ's band changes were 2,378 of
  the 2,489 redraws of 2026-10-18 and 19 (96 %), the flapping at 50
  that ADR 0021 left to watch -- and with them most of those days' 44
  and 75 full refreshes (addressed by ADR 0026: open item "BSEC on the
  board"); BSEC's accuracy reached `high` and moved between `high` and
  `medium` 234 times; 640 late BSEC calls in 3.3 days. Recording:
  151,323 rows, none dropped, the slowest flush 160 ms, the event loop's
  longest post 38 us.

## Whether `BOARD_BATTERY_ADC_GPIO` (GPIO14, ADC2) gives usable readings while Wi-Fi is active

**It does**: 57,392 samples, one a minute from
2026-11-08 to 12-21 (the card's `log/`), under a firmware that keeps Wi-Fi
associated and an MQTT session up, and not one read refused; from one
minute to the next `burst_mv` moved by 4 mV in the median and 40 mV at the
99th percentile. The history follows. The ESP32-S3 TRM documents ADC2 as
unreliable under Wi-Fi; confirm on this board before phase 3/4 tries to read
battery level during a Wi-Fi window, rather than assuming the divider
alone is the whole story. **Readable since phase 4e**: the console's
`vbat` reads it 32 times through ESP-IDF's oneshot driver, which
arbitrates ADC2 with Wi-Fi and refuses what it cannot read -- the open
item "Wi-Fi on the board" says what to compare.

## `now_ms()` across a deep sleep

Whether `esp_timer`-backed `now_ms()` (`platform/esp32_t5s3/adp_clock.c`)
genuinely resets to 0 across this board's deep sleep, the way a plain
power-on reset would, or behaves some other way. `adp_clock.c` and
`core/app/update_policy.c` both already tolerate a reset to 0 either
way (see `adp_clock.h`'s header comment), so nothing is blocked on this
— it only matters for whichever phase first relies on elapsed time
*across* a sleep cycle rather than merely surviving one.

## `now_ms()` and `persisted_state_t`

Phase 5: confirm whether `now_ms()` survives deep sleep before trusting
`persisted_state_t`'s `last_display_update_ms` and `last_publish_ms`,
which are stored as absolute values on that clock — if the epoch resets
across a sleep cycle, those comparisons produce garbage and the first
wake would misjudge every threshold. The `port_clock` contract suite
has no assertion covering this today; phase 5 should add one.

## The `idf.py -T` test app of `docs/architecture.md` §9.2

**Resolved
2026-10-13, phase 2c** (`docs/adr/0009-on-target-test-app.md`):
`apps/firmware_esp32/test_app/`, `idf.py -T hac_platform build`; the
`port_clock` and `port_log` contract lines on the device diff identical
to the host's. Phase 2a runs
the `port_clock` / `port_log` contract suites once at device boot
instead (see `docs/adr/0005-contract-suites-run-at-boot.md`), because
there was no test-app scaffold and no `port_i2c` yet to justify
building one. Deferred to phase 2d, where `port_i2c` will need a real
on-target test runner regardless — recorded here so the boot-time
runner reads as a stated interim choice, not an unexamined shortcut.

## The memory budget, phase by phase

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

**The whole firmware, 2026-12-23** (ELF `1e32848a7...`), from its log lines:
the table in `board_notes.md`. The images that ran before it that day have the
same to within 400 bytes. The least free internal RAM until the MQTT session,
over the day's 19 boots that had one: 32,343-37,915 bytes in the 14 ordinary
ones, and 22,627, 29,511, 31,391, 33,203 and 33,295 in the five that were
installing an update from the card meanwhile. Why it differs so among those
five was not looked into.

## Free PSRAM at runtime

**Measured 2026-10-12, phase 2b**, at the top
of `app_main()` before the display adapter allocates: **8,386,192 bytes
free of the 8 MB pool, largest free block 8,257,536**, alongside
375,259 bytes free internal. Both 253 KB GRAY4 buffers were then
confirmed to land in PSRAM at runtime, not merely by intent
(`adp_display: memory budget our_framebuffer_in_psram=true
fastepd_buffer_in_psram=true`, 259,200 bytes each) -- which is what the
phase-2b consequence note under "Memory budget" above asked to be
observed rather than assumed. FastEPD allocates a third PSRAM buffer of
its own (`pTemp`, 126 KB) plus the grey lookup tables, so the figure to
re-measure in phase 3 and phase 4 is the one after
`fastepd_shim_init()`, not this one. **Superseded by the EPDiy
backend**: there is no separate adapter framebuffer any more (the core
draws into EPDiy's highlevel front buffer). **Measured 2026-10-12**:
`free_psram_after_epd_init=7349100` against 8,386,192 at the top of
`app_main()`, so EPDiy's init -- its 64 K LUT, line queues, and the
highlevel front, back and difference buffers -- costs **1,037,092
bytes** of PSRAM. Internal RAM after init: 232,019 bytes free. These
are the figures to re-measure in phases 3 and 4. **Re-measured
2026-10-13, phase 2d** (I2C bus and serial console added): internal RAM
free at the top of `app_main()` 366,451 (was 375,259), after EPD init
**218,039** (was 232,019); PSRAM after EPD init 7,347,640 (was
7,349,100). So the I2C driver, the `esp_console` REPL (its 4 KB task
stack, the USB-Serial-JTAG driver, linenoise) and this project's
adapter and scan cost about **14 KB of internal RAM**, some 9 KB of it
static. Not itemised further. **Mind the measuring point**: those
figures came from builds that started the console before the display.
It now starts last (ADR 0011), so the same log line reads 224,467
(2026-10-13, ELF `c56d499ce...`) -- the console's ~6.4 KB of runtime
allocations now land after it. The total is unchanged; compare phase 3
and 4 against 224,467 at that line.

## Refresh durations and ghosting, measured

Measured refresh durations for each `refresh_mode_t`, and the real
partial-refresh count at which ghosting becomes visible in the CO₂
headline region. **Resolved 2026-10-13, phase 2c** -- see
`docs/adr/0008-panel-timing.md` for the table, the conditions (this
unit, 21 C) and the fits. In short: clear 2,456 ms; full 3,325 ms
(`screen_home`) to 3,661 ms (solid content); partial and fast mono
cost by rows, never by area -- a difference pass over the
rectangle's rows plus a per-pass cost for the rows EPDiy writes
(changed rows, plus two per run of unchanged ones); every case
repeatable to 0.1 %, and the model within about 1 % of the product's
own refreshes. Ghosting:
nothing visible from 50 cm through 40 partial refreshes; close up,
light outlines of earlier digits after 11-25 in the worst realistic
pattern; budget set to 10. `epd_emulation.h` and `board_config.h` were
updated together, and `tests/unit/test_panel_limits_agree.c` now keeps
them so. The history below is how the figures were reached. These replace the estimates in
`platform/host/epd_emulation.h` and the matching guesses in
`platform/esp32_t5s3/board_config.h` — phase 2c must update both files
together, or the device and the simulator stop agreeing on what
`update_policy` should do. See the ghosting section above for where to
look and what the simulator suggests.
**Partial data, 2026-10-12**: with the drive sequence as it stands,
`REFRESH_CLEAR` takes 1.896 s over 44 render passes and `REFRESH_FULL`
1.152 s over 28, both from `fastepd_shim.c`'s own `elapsed_us` field,
at roughly 40 ms per pass (540 rows, so ~74 us per row against ~26 us
of actual pixel data at the 10 MHz clock -- the balance is `ROW_STEP`'s
two bit-banged shift-register writes). The pass counts also pin
FastEPD's waveform matrix at 10 passes: `CLEAR_SLOW` is 4x8 clear
passes + 2 neutral + 10, `CLEAR_FAST` is 2x8 + 2 + 10. **These are not
yet the numbers to copy into `platform/host/epd_emulation.h`**: they
time a sequence that does not yet put an image on the glass, so they
measure this driver rather than the panel. Re-measure once it
renders.
**Measured with EPDiy, 2026-10-12, on a panel that renders** (EPDiy's
own per-update timing line): a whole-panel `MODE_GC16` update takes
**1,084 ms to draw, 1,203 ms in total** (107 ms of that computing the
difference); a `MODE_GL16` partial over the CO2 headline region
(~244-262 x 228 px) takes **353-362 ms to draw, ~400-409 ms in
total**, and over a wider ~868 x 250 px region 396 ms / 447 ms. These
are real panel figures and can seed `platform/host/epd_emulation.h`.
The full-refresh figure above predates `REFRESH_FULL` running
`epd_clear()` first; **measured on the current build, 2026-10-12**:
`epd_clear()` (66 whole-panel pushes) takes **~2.3-2.5 s**, and the
whole `REFRESH_FULL` flush **3.20 s** for `screen_home` and **3.67 s**
for a solid black fill -- the GC16 draw after the clear depends on how
many pixels leave white (755 ms vs 1,086 ms). Seed the emulation with
the larger figure. Partial refreshes are unchanged by the power
bracket. The ghosting threshold is still unmeasured.

## FastEPD board-callback timing

**Retired 2026-10-12**: the constants
this tracked (`BOARD_EPD_PIXEL_CLOCK_HZ`, the eight
`BOARD_EPD_ROW_START_DELAY_*_US`, `BOARD_EPD_ROW_CKV_PULSE_US`,
`BOARD_EPD_LINE_PADDING_BYTES`, `BOARD_EPD_VCOM_MV`) are gone from
`board_config.h` along with FastEPD. EPDiy's board definition owns the
equivalents, and they are its own measured values for this board rather
than numbers this project copied across engines. The pin constants
remain in `board_config.h` as this project's record of the hardware and
as the cross-check against EPDiy's board definition, which they match
exactly.

## Whether EPDiy's `epdiy_ED047TC1` waveform produces correct grayscale on *this* unit

**Resolved by eye 2026-10-13, phase 2c**: on the
calibration run's 16-level ramp every neighbouring pair is
distinguishable except **levels 0 and 1**, which look identical; 14
and 15 are distinct. Fifteen usable greys, monotonic. Nothing in
`core/ui/view_model.h` uses level 1, and the simulator now renders 1 as
0 (`EPD_SIM_DARKEST_MERGED_LEVEL`; since 2026-10-14 through the
measured lightness table instead, ADR 0013). Not a photometric measurement --
"identical" means to the eye, in room light. **Narrowed 2026-10-12, not closed.** The concern used to be
that FastEPD's `u8FivePointTwoMatrix` was characterised for a different
panel entirely; EPDiy instead ships a waveform named for this panel's
driver IC, with five modes (`MODE_DU`, `MODE_GC16`, `MODE_GL16`, and the
two `MODE_EPDIY_*_TO_GL16`), of which `adp_display.c` uses `GC16` for
`REFRESH_FULL` and `GL16` for `REFRESH_PARTIAL`. That is a much better
starting point, but it is still not a measurement against this
individual unit: a mismatched waveform or VCOM shows up as washed-out or
over-dark greys, not an error. Check visually against `screen_home`'s
known grey levels once the panel renders, as phase 2c already plans for
the refresh timings.

## `partial_rect_for_fastepd()` and `swap_nibbles_into_fastepd()` have no unit test

**Retired 2026-10-12**: both functions are deleted. The
nibble swap is unnecessary because EPDiy's packing and stride are this
project's own (`docs/adr/0003`'s second amendment), and the rect
constraints are unnecessary because EPDiy crops honestly on both axes.
The underlying gap is unchanged and will return with the next pure
function that lands there: `platform/esp32_t5s3/` is built only by
`idf.py`, so there is nowhere on the host to put a test for it.

## Whether widening every `REFRESH_PARTIAL` to the panel's full width costs visible extra ghosting

**Retired 2026-10-12**: the widening existed
only to avoid FastEPD's broken 4bpp column mask and is gone. The dirty
rect now reaches the panel as the core computed it, so phase 2c watches
the CO2 headline region only, as it originally planned.

## Residue that survives full refreshes, in greys only -- and how fast it fades

*Since ADR 0035 the full refresh is the vendor's clear,
which drives each row twice as long in all, and a draw from white: the
owner saw no trace on the vendor's firmware. Whether this residue is
gone is that item's ("The vendor's full refresh").* Found 2026-10-13, phase 2c
(`docs/adr/0008-panel-timing.md`, "Residue that survives a full
refresh"). Forty partial refreshes that flipped the CO2 headline
between three and four digits left the "ppm" unit legible on mid-dark
greys through ten full refreshes and six extra clears; extra clears
made it fainter, not gone. A second identical run (30 whole-panel
drives, ~20 minutes, in all) left it visible only from a few
centimetres: **not permanent**. It is invisible at black and at white
-- it shows only when a grey is drawn over it -- so `screen_home`'s
black-on-white hides it, and grey inks drawn over the headline's rows
would not. `REFRESH_FULL` was left as is. Open: whether time or drives
erased it, and so whether one full refresh per ten partial ones keeps
pace in steady use. Next, with the images that exist: run the
`sdkconfig.calibration_ghost_shift` image to the end, power the board
off for some hours, then flash the `sdkconfig.calibration_residue`
image and judge its first, "baseline" ramp -- one full refresh after
the idle period -- against the phase-2c photographs.
**The unit no longer moves, 2026-10-16**
(`docs/adr/0021-measurement-accuracy-and-iaq-levels.md`): "ppm" and the
CO2 mark sit on the label's line, "CO2 ppm", where no reading puts ink,
so a partial refresh of the reading never drives their pixels. The
residue this item describes came from the unit moving with the
reading's width. Whether residue still gathers elsewhere in the
headline -- the digits drawn over each other -- is the board's to show.
**Without partial refreshes too, 2026-10-13**
(`docs/adr/0012-image-pipeline.md`, "Seen on the panel", "By eye"):
in the slideshow test app, which drives nothing but `REFRESH_FULL`
a minute apart, the 1-8 px checkerboards and lines of
`03_fine_detail` still showed as faint stripes and small squares on
the greys of the ramp and the dither bands three and four full
refreshes later, while the 60 px squares shown immediately before the
ramp left nothing visible. So residue is not only a partial-refresh
matter, and it seems to follow edges rather than area -- which bears
on text, and on dithered photographs.
**Seen again 2026-10-14, the other way round**: the level-match chart,
fine patterns everywhere, flashed straight after a run of dithered
photographs, showed local lighter and darker patches across its
mixes on its first refresh. Three reboots (three full refreshes of
the same chart) improved it markedly; ten changed nothing further
that the eye could see. Fine patterns show residue as readily as
greys do.

## How light each grey level really is

**Measured anew 2026-12-28, all of it, under ADR 0035's full refresh** (ADR 0013, amended; the table has it). The
slideshow's app, flashed at 08:23 UTC with the level-match chart and the home screen's mocks, a picture a minute. The
owner photographed the chart twice in dim light, a RAW file each, at 08:53. Each picture was straightened by the
panel's corners, and the light over it fitted as a smooth surface to the black and the white beside every row and to the
21 patches that each level has across the panel: the way that the attempt below ends with.

- *The two agree* within 0.7 points of a hundred at every level, and in all three colours.
- *Levels 1 to 6* came out at 1.5, 1.7, 2.2, 2.4, 3.4 and 4.5 % of the way from black to white; 7 at 5.7; 8 to 14 at 8.7,
  13.4, 24.4, 43.0, 58.8, 75.1 and 94.5.
- *Each patch against its own neighbours alone* spreads wider: level 3 from 1 to 4, 7 from 5 to 9, 9 from 11 to 16, 10
  from 21 to 28, 11 from 34 to 50, 12 from 51 to 62.
- *What it means*: the table of October had level 4 at 27 % and 7 at 50. The home screen's greys, 2, 3, 4, 7 and 12, had
  been chosen by it in the owner's mocks. A stale number at 4 would have looked as black as a fresh one, and so would the
  units.

**Again the same afternoon**: the chart from the slideshow at 12:45 UTC, two RAW photographs of it, and the home screen's
six looks, the menu and the sixteen greys in plain patches, photographed one by one in dim light, white four times as
light as black there.

- *The chart agrees with the table* within 3 points at every level: 8 at 10.4, 9 at 16.2, 10 at 27.1, 11 at 43.9, 12 at
  59.6, 13 at 76.3. All sixteen as patches that touch: 10, 12, 24, 41, 54 and 71. The table stays.
- *On the home screens the same levels are lighter*: 8 at 13 to 22, 9 at 23 to 29, 10 at 35 to 48, 11 at 48 to 65, 13 at 79
  to 82. Those are mostly white, the chart is not. Why is not known; by how many rows are driven it is not.
- *Thin signs fade first.* Of the ink that a black unit would have, one at level 8 carried 72 %, at 9 63, at 10 55, at 11
  42. A line of two pixels: 1.13 at 8, 1.12 at 9, 0.90 at 10, 0.62 at 11, 0.40 at 12, 0.19 at 13, in pixels of full
  black. So the units went from 9 to 8 and the lines from 11 to 10, which the owner had been in two minds about.

Not measured: a grey after a partial refresh, which goes the same way through white; other light; another panel.

What follows is of the old refresh, and of what the photo frame showed after it changed.

**Table in place
2026-10-14** (`docs/adr/0013-grey-level-lightness.md`): levels 1-10 as
measured below, 11-14 estimated; the simulator and `image_gen.py
prepare` both use it, and photographs dithered towards it at their
own tones were judged best on the panel. Open: measuring 11-14, and
the chart's own bias. **Measured under the old full refresh**: GC16
takes a grey through black and lightens it; since ADR 0035 a full
refresh darkens it from white (`MODE_EPDIY_WHITE_TO_GL16`), and the
slideshow and photo frame show nothing else. `06_level_match` again
under the new full refresh says whether the table still holds.
**It does not, by eye, 2026-10-22**: the photo frame's pictures,
dithered towards the table, came out very dark under the vendor's clear
and `WHITE_TO_GL16` -- the greys darkened from white are darker than
GC16's. Re-dithered towards the nominal greys (L x 17, level 1 as
black), about three levels lighter on average, they looked "much
better" (the owner), as did the slideshow's demo set. `prepare
--lightness nominal` does that; the photo frame is prepared so since.
The table itself -- the simulator's, and `prepare`'s default -- is not
changed yet: `06_level_match` under the new refresh is to be read
first, and the UI's grey inks chosen against it.
Found 2026-10-14 with the
photo frame (`docs/adr/0012-image-pipeline.md`, "The photo frame"):
its photographs look overexposed on the panel, though their files are
not bright -- mean level 6.7 of 15, about 4 % of pixels on levels 14
and 15, most of them on 2-10 -- and the simulator shows them as
intended. Both the simulator (`displayed_level()` in
`platform/host/adp_display_sdl.c`) and `image_gen.py prepare`
(`LEVEL_VALUE`) assume level L looks like 8-bit grey L x 17; the
panel evidently shows the middle levels much lighter than that. If
its levels were even in reflectance rather than in sRGB value, level
7 would reflect about 47 % against the 18 % assumed, which is the
size of effect seen. The dark end disagrees with any single curve:
levels 0 and 1 look identical (the waveform item above), and the
demo sphere's shadow merges into its black background. So a measured
table is needed, not a gamma: the relative lightness of each of the
sixteen levels, judged against dithered black-and-white mixes (which
blend at viewing distance) or read from a RAW photograph of the ramp.
It replaces `LEVEL_VALUE` and the simulator's `* 17` together.
**Measured by eye 2026-10-14** with `06_level_match` (the slideshow's
demo set, shown alone and static, in room light, from viewing
distance). The column where each level's patch vanished, converted
from the chart's labels to the white fraction the 8 x 8 Bayer pattern
really has (k/64): level 1: 0 %; 2: 4.7 %; 3: 15.6 %; 4: 27.3 %
("25-30"); 5: 34.4 %; 6: 43.0 % ("40-45"); 7: 50.0 %; 8: 54.7 %; 9:
59.4 %; 10: 65.6 %. Levels 4-10 lie within 3 points of L/15 -- the
panel is close to **even in reflectance** over the middle, so level 7
reflects about half way between its black and its white, where the
L x 17 assumption put it at 18 %. That is the photo frame's
overexposure, explained. The dark end is compressed (1 = 0, 2 = 4.7 %,
against 6.7 and 13.3 for even steps). **Levels 11-13 could not be
matched**: in the 70-95 % columns the mixes looked darker than they
should, even darker towards the right, so no cell matched; level 14
was matched only by the solid white of the 100 % column. The likely
cause is the method, not the levels: on e-paper the boundary between
a black and a white pixel renders grey, so a fine black-and-white mix
is pulled towards mid-grey, and sparse black dots on white look darker
than their share. The chart's mixes are trustworthy only where they
are dense in both colours. To close the light end: a mix of level 10
and 15 instead of 0 and 15 (lower-contrast boundaries), or a RAW
photograph of the solid ramp, which has no fine pattern at all.
**RAW attempt 2026-10-14: inconclusive.** Two pairs of Pixel DNGs
(linear: identity linearisation curve) of a solid-level chart -- four
rows of the sixteen levels, alternating direction, inside a black frame;
not kept, for the reason in (1) -- each with a shot of the all-white
panel for a flat field. Three things defeated it.
(1) Light falls off by 40-50 % from the panel's centre to its edges in
the raw data, and the chart's mirrored layout cannot cancel a
symmetric fall-off: a level's four places share one horizontal
distance from the centre, so the fall-off is indistinguishable from
the level itself. (2) Dividing by the white shot, registered to the
chart by the case around the panel, left the same level 10-17 points
apart across its four places and the white bars +-7 %. Likely why: an
all-white frame is the clear's white -- GC16 writes no row of it --
while the chart's whites go through GC16's white-to-white flash, the
"two slightly different whites" item below; and camera flare grows
with the brighter shot. (3) Averaged anyway, it puts level 7 at 72 %,
far above both the chart (50) and the photographs judged on the panel,
which would look overexposed at 72. Not adopted. What would work: every
grey patch measured against black and white patches beside it in the
same shot (local normalisation, no flat field, no second shot), with
the levels spread so each one sits at several distances from the
centre.

## Vertical stripes in white after a full refresh

*No cause left
since ADR 0035: the draw after the clear drives nothing that stays
white. To confirm by eye ("The vendor's full refresh").* Found 2026-10-13,
phase 2c. In `REFRESH_FULL`, GC16 after `epd_clear()` flashes
white-to-white pixels (15 passes dark, 15 light -- GL16 does nothing
for them), but only in columns that contain a changed pixel, because
EPDiy's column mask is global. White areas therefore come out in two
slightly different whites, split along content columns: on the grey
ramp, stripes at the edges of the "15" label running the full height
of its bar. Cosmetic, and nearly invisible on `screen_home`, whose
rules span almost every column. Candidate fix: draw the post-clear
image with `MODE_GL16`, after checking that its greys from white match
GC16's on this unit -- it changes every full refresh, so it gets its
own calibration run. **Caution, 2026-10-13
(`docs/adr/0010-regional-full-refresh.md`):** the white-to-white flash
this would remove is doing real cleaning. A full refresh of only part
of the panel, where the empty columns missed it, left them grey and
kept earlier digits' outlines; a GL16 redraw would take it from every
white pixel. Any GL16 trial must re-run the ghosting probe, not just
the grey ramp.

## Re-measure the clear from the product's task

*EPDiy's
`epd_clear()` is no longer run (ADR 0035); the vendor's clear logs its own
`took_ms` from wherever it runs, the event loop's task included.* The calibration ran
on `app_main`'s task (core 0); the product refreshes from the event
loop's task (core 1, priority 5), where the device run's log puts
`epd_clear()` at about 2,322 ms against the calibrated 2,456 ms. EPDiy
runs the clear's push loop in the calling task, so its context shows;
partial refreshes, rendered on EPDiy's own tasks, do not differ. The
simulator's full refresh is about 4 % slow for this reason alone
(`docs/adr/0008-panel-timing.md`, "Task context"). Fix by running
`epd_calibration_run()` on a task pinned like the event loop's, then
update `EPD_SIM_CLEAR_REFRESH_MS`. **Data point 2026-10-13**: the
slideshow test app, flushing from `app_main` (core 0) like the
calibration, measured the clear at 2,456-2,458 ms on five different
pictures (`docs/adr/0012-image-pipeline.md`, "Seen on the panel") --
the calibrated figure exactly, so the context, not the content, is
what moves it. Still open: the product's own task is not measured.

**Closed 2026-12-23.** The vendor's clear, timed from the event loop's task itself, takes 1,213 to
1,220 ms (24 clears, 2026-10-22), and that is the simulator's figure.

## A full refresh of part of the screen. Tried and rejected 2026-10-13

(`docs/adr/0010-regional-full-refresh.md`, branch
`experiment/regional-full-refresh`, not merged). It was fast -- 1.17 s
for the CO2 headline's band against 3.3 s for the whole panel, a
regional clear costing 502 ms + 3.607 ms per written row -- but the
refreshed area left grey patches in its empty columns and showed as a
whiter box against the rest of the screen. The notes below are what
motivated the attempt. Asked 2026-10-13, not pursued in phase 2c. EPDiy supports it -- `epd_clear_area()` masks
columns and skips rows outside the rectangle, and GC16 can follow over
the same rectangle -- and costs by rows, so the CO2 headline's band
would flash for well under a second instead of the whole panel for
3.3 s. Two things stand in the way, neither of them the driver: (1)
`update_policy` keeps one partial-refresh count for the whole panel,
and a regional full refresh would reset it while the rest of the
screen keeps accumulating, so the budget would need to become
per-region -- a core change and an ADR; (2) the rectangle's edge may
show, by the same mechanism as the white-on-white column stripes
above. A GC16 pass alone, without the clear, does **not** do the job:
in this waveform GC16's black-to-black transition is empty (only
white-to-white flashes), so the undriven dark pixels that make the
outline ghosting are left as they are. A calibration case timing and
photographing a headline-band clear would settle (2) cheaply.

## Panel power: why the first-light build rendered at all

**Resolved
2026-10-15 by measurement** ("Power rails and connectors",
"Measured"): the LT1945's feedback pins sit at its reference, -1.23 V
and +1.21 V, from the moment the blue LED lights and through every
idle gap. On this revision the high-voltage rails are not switched by
`power_disable`/`pos_power_enable`/`neg_power_enable` at all -- the
resistors that would carry them are not fitted -- but by `PWR_EN`,
which EPDiy sets at init and never clears. So the first-light build
rendered because the rails were already up, and on this revision
`epd_poweron()`/`epd_poweroff()` do not switch the panel's supply,
whatever else they set. What that means for panel health and idle current is a
phase-5 question, opened as its own item below. The history follows.
The build
that first put an image on this panel (ELF SHA256 `320dfba08...`)
called `epd_hl_update_area()` with no `epd_poweron()` anywhere in its
call path -- confirmed by the boot log's own strings and by its timing,
not just by reading the source -- and it rendered and updated
correctly for minutes. EPDiy's documentation says power must be enabled
first (`epd_highlevel.h`, "Prior to this, power to the display must be
enabled via `epd_poweron()`"), and nothing in the fork's source
explains how the high-voltage rails came up without it. The board's
`init` sets `power_disable = true` and both rail enables false;
`epd_renderer_init()` (`render.c`) pushes that register to the
74HCT4094 immediately afterwards via `epd_control_reg_init()`; and
every latch and frame-start push during rendering
(`output_i2s/render_i2s.c`) writes the same three bits again. So the
rails were commanded *off* on every register write of that build, from
init onwards -- which also rules out the 74HCT4094 simply holding what
an earlier firmware latched. (The data bus needs no power-on on this
variant -- `i2s_gpio_attach()` is a no-op, the bus is attached once at
init -- but that does not account for the rails.)
What remains is that, on this revision, the high-voltage supply is not
gated by `power_disable`/`pos_power_enable`/`neg_power_enable` the way
both EPDiy and LilyGo's own driver assume. If so, the corollary matters
more than the curiosity: **`epd_poweroff()` may not remove the rails
either**. The firmware now brackets every drive with
`epd_poweron()`/`epd_poweroff()` as EPDiy documents -- confirmed on
hardware to render identically -- so rendering no longer depends on
the answer, but panel health and the power budget do. A current measurement at the USB input during the 60 s idle gaps,
or a meter on VPOS/VNEG, settles it; the schematic's rail-enable
wiring explains it.
**Explained by the schematic 2026-10-13, not yet measured** ("Power
rails and connectors", "The 74HCT4094"): on v2.4 the resistors that
would carry `power_disable`/`pos_power_enable`/`neg_power_enable` to
the supply are not fitted, and the LT1945 boost's shutdown pins are
pulled up to the switched `3V3`, which `PWR_EN` -- EPDiy's
`ep_scan_direction`, never cleared -- holds up. So the rails come up
with the first register write and never go down while the firmware
runs. The measurement that confirms it, between refreshes, on the
LT1945's pins 1-5 only: pin 1 (`NFB1`) about -1.23 V and pin 5
(`FB2`) about +1.23 V while the converters regulate (dividers
560k/39k for -20 V and 2M/120k for +22 V), pins 2 and 4 (`SHDN1`/
`SHDN2`) about 3.3 V; all near 0 V when off. Keep off pins 6-10: two
are switch nodes, and `VIN` sits between the two `PGND` pins. Turning
the rails off between refreshes would mean clearing `PWR_EN`, which
also cuts the sensors -- a phase-5 decision, not a driver setting.

## The panel's high-voltage rails stay up between refreshes (phase 5)

Measured 2026-10-15 (item above): +22 V, -20 V and the ±15 V
derived from them run as long as `PWR_EN` is set, which with EPDiy is
from the first register write to the next reset. This is the vendor's
design too -- EPDiy keeps the bit set "as in LILYGO's driver" -- so it
is not something this firmware introduced. Two things are unknown:
what it costs in idle current (the LT1945 and the two linear
regulators run continuously; a current reading at the USB input with
and without `PWR_EN` answers it), and whether holding the supply and
VCOM up while the panel is not driven matters for its life. Switching
it off between refreshes means clearing `PWR_EN`, which also cuts the
sensors' `3V3`, so it is the same decision as the sensors' power in
deep sleep ("The sensor wiring this implies").

**Closed 2026-12-23.** The rail costs 58 mA at the cell with the CPU awake and 64 with it asleep, most
of it this supply ("The power probe on the board"). Since phase 5a the firmware lowers it between
flushes (ADR 0043), so on this unit the supply is up only while the panel is driven.

## Does `Q3` charge the battery past the charger?

Read from the
schematic 2026-10-22, not measured ("The battery path"): on USB, while
`PWR_EN` is high, `Q3` joins the cell to `VBUS` less `D8`'s drop,
beside the HX6610S rather than behind it. Phase 4e's `vbat` -- 4,224 mV
with USB and a cell both connected -- does not settle it, but it is the
charger's float voltage, 4.22 V, to the digit, which argues against the
reading above or for a `Q3` that does not conduct: to be measured. First,
with no cell at all: `vbat` on USB alone reads about 4.6 V if `Q3` joins
the node to the LDO's input, and whatever the charger leaves if it does
not. **Seen 2026-11-22, no cell, USB alone, the firmware running
(`PWR_EN` high)**: `PY2` 4.23 V by meter, `vbat` 4,226 mV (32 of 32,
raw 2,455-2,475) -- the charger's float, not 4.6 V. So `Q3` does not join
the node to the LDO's input while `PWR_EN` is high, or is not fitted, or
the schematic's reading of it is wrong. **The same with RST held**
(`PWR_EN` low), the same day: 4.23 V, unchanged. With no cell, `PWR_EN`
makes no difference at the node: whatever `Q3` is on this unit, it does
not join the battery to the LDO's input, and the bypass this item feared
is unlikely. B of the bench plan, with a cell, is to confirm it. Then, a cell connected and USB plugged in: a meter in series with the
cell (at `PY2`), current and its direction
with the firmware running (`PWR_EN` high) and with RST held down (the
blue LED off: `PWR_EN` low, "Measured: the switched `3V3`"); and the
cell's voltage at `PY2` beside the charger's LEDs. Current into a cell
the green `STDBY` LED calls full, a charge current with RST up that
RST held changes, or a cell above 4.2 V, each says the charger is
bypassed. Also to record: the cell's capacity, and whether it carries
a protection circuit of its own, which would then be the only limit.
**Recorded 2026-11-22**: 18650s of about 2,500 mAh, bare, no protection
circuit -- 0.5 A of charge is 0.2 C for them. This decides phase 5's
battery mode before anything else does.

**Closed 2026-12-23.** The readings without a cell stand: `PWR_EN` makes no difference at the node, so
`Q3` puts no `VBUS` on the cell. The bench plan dropped the measurement of the current into a cell on
their strength; it was never made.

## The battery gauge on the board (ADR 0040)

Built 2026-11-07, verified on
the host only. The steps to take with it, and what each decides, are in
`docs/hardware/phase-5-bench-plan.md`. What to see first:
- *USB alone, no cell*: the bar still says `Battery n/a`, the log `battery:
  sample state=not-a-cell percent=n/a median_mv=` about 4,600 -- what
  the 4,400 mV limit is an ESTIMATE of. `state=cell percent=100` here means
  the node reads lower than the schematic says, and the limit moves.
- *A cell alone*: `Battery N %` in the first frame, the same in the log with
  `state=cell`; `refused=` 0 or a few; `took_us=` about a millisecond or less.
- *The redraws*: `decision ... reason=battery` at most every 5 points or, by
  `settle`, some 15 minutes after 2.5 points; none on USB alone.
- *ADC2 under traffic*: `refused=` during MQTT's bursts, the open item on GPIO14.
- *app_main's stack*: `main: app_main: stack low-water mark
  stack_free_min_bytes=` at the end of the boot, of 3,584.

**The first image never ran, 2026-11-08** (ELF `641fd03df...`, installed
from the card twice, the owner's YAT log of 09:56): `***ERROR*** A stack
overflow in task main has been detected` right after `epd: Space used for
waveform LUT`, in EPDiy's init, before any of the gauge's code -- and the
bootloader rolled it back (open item "Firmware from the card on the
board"). The gauge's set-up, inline in `app_main()`, had grown its frame
from 496 to 624 bytes, on the main task's 3,584 (ESP-IDF's default, the
product's since phase 2a). So the boot had left less than 128 bytes of
that stack unused, and nothing logged it. Since then the set-up is
`start_battery()`, `app_main()`'s frame 496 bytes again in both builds,
and app_main logs its own low-water mark before it returns. If that
figure is a few hundred bytes or less, the main task's stack wants
raising (`CONFIG_ESP_MAIN_TASK_STACK_SIZE` in `sdkconfig.defaults`, every
build's sdkconfig regenerated): app_main returns within two seconds of
boot and frees it, before Wi-Fi's allocations.
**The second image on the board, 2026-11-08** (ELF `203add5f8...`, the BSEC
image, from the card's `log/`): installed from the card in 36.9 s and
confirmed at its first frame. **`app_main: stack low-water mark
stack_free_min_bytes=72`** of 3,584 -- so the main task's stack is 6,144
since (`sdkconfig.defaults`; `main.c` refuses an sdkconfig made before it),
**seen on the board 2026-11-09** (ELF `da378821b...` and `b07c2bef5...`, the
owner's YAT log of 00:09): `stack_free_min_bytes=2608 stack_bytes=6144` in
both boots. The gauge, the owner's cell connected:
- *The cell alone*, 08:09-09:03Z by the falling voltage: the first sample
  `state=cell percent=100 median_mv=4230` (the first frame's, one burst),
  then 4,174 mV (97 %), 4,110 (91 %), 4,088 (86 %) at 3 minutes, 4,042 (82
  %) at 6, 4,004 (78 %) at 13, 3,976 (74 %) at 25, 3,952 (71 %) at 49, 3,940
  (69 %) at 54: 290 mV in 54 minutes, 120 mV of it in the first 3 -- the
  cell leaving its charge voltage under load. The table's percentages are
  the ESTIMATE the discharge run replaces.
- *The redraws*: one `reason=battery` (100 to 91 %, at 2 minutes); the
  other redraws carried the number with them.
- *ADC2*: `refused=0` in all 56 samples, through the Wi-Fi's association,
  an MQTT session's first burst and its traffic after; `took_us=` 1,209-1,428.
- *USB plugged in with the cell* (09:03:25, a reset from the terminal
  opening the port): 4,124 mV, `percent=92`, against 3,940 mV a minute
  before -- with USB the node reads the charger's voltage, not the charge.
  The bar reads high while the cell charges; nothing on the board says
  when (`docs/hardware/phase-5-bench-plan.md`).
- Not yet seen: the screen by eye.

**USB with no cell, 2026-11-22** (the owner's YAT log of 20:46 and a
meter): the diagnostics screen's last line 4,224 mV, `vbat` 4,226 mV,
`PY2` 4.23 V by meter -- not the 4,600 expected, and not `not-a-cell`:
with nothing to charge, the HX6610S holds its output at its float
voltage, exactly a full cell's on USB. **No voltage limit can tell USB
alone from USB and a full cell**, so the bar on USB alone shows a
battery near 100 % that is not there; only knowing that USB is in -- G1
of the bench plan, decision 2 -- can say so. The gauge against the meter:
within the meter's 10 mV at 4.23 V.

**A cell emptied and charged four times, 2026-11-09 to 17**, read from the card's `log/` on
2026-12-27, a sample a minute:
- *Emptied*: from 4.23 V to 2.99, 3.51, 3.03 and 3.13 V in 3.1, 2.7, 2.9 and 2.8 hours, on the firmware
  of the time. At the 133.8 mA measured of a like one on 2026-12-19 that is **some 0.4 Ah, an ESTIMATE,
  and not the 2.5** that these notes take for a cell. Which of the owner's cells it was is not known.
  One read 2.74 V when USB came back, far below what a cell should see; the cut-off came with 5f.
- *Charged*: 4.19 V at the node after 13-17 minutes, then up to 4.220 V in some 45 to 60 more,
  never falling back by more than 4 mV. If the charger gives its 0.5 A up to 4.19 V and after it in
  proportion to what is missing to 4.222, the cell took 318-375 mAh, near what it had given. By that
  model it held 7-11 % at 4.000 V, 31-38 at 4.190, 53-59 at 4.200, 68-78 at 4.206 and 88-93 at 4.213.
  A better cell would stay under 4.19 V for longer. `docs/phase-6-ui.md` makes the bar's five steps of
  these.

## `charging` in `update_policy`'s status trigger

**Closed 2026-12-22** (`docs/adr/0043-usb-sensed-and-the-rail-down-when-idle.md`):
`charging` is gone; `power_source` replaces it and is drawn -- "USB" in
the bar's battery place -- and on USB the battery's percentage, which
the bar then does not draw, takes no part in the trigger. The item as it
stood:
`update_policy`'s status trigger can fire on `charging` alone, which
`screen_home` does not draw yet, making the empty-diff skip in
`event_loop.c`'s `redraw()` (`apps/firmware_esp32/main/event_loop.c`)
repeat every tick with no visible change -- wasteful, and **not quite
harmless** (found 2026-10-21, ADR 0031): each skip counts as a redraw
that made no progress, so the loop's backoff grows -- 1 s doubling to
60 s -- and `redraw_not_before_ms` holds every redraw meanwhile, a
tap's change of screen included. The diagnostics screen's first
network version hit exactly this in the simulator, which retries every
second without a backoff; on the board a tap would have waited up to a
minute. Whatever a screen redraws for, it must draw; an empty diff
that is not a failed flush might better be taken as the frame already
on the glass than as a failure. (**It is, since ADR 0044**: open item
"How a redraw ends".)
Unreachable until the battery adapter lands in phase 5, which should
draw it in the bar or take it out of the trigger. **`telemetry_connected`
is gone since phase 4d** (`docs/adr/0031-the-network-on-the-screen.md`):
the trigger fires on `air_reading_t.link`, the link the bar draws,
held a minute, and no longer on the state message's `net_connected`,
which nothing draws.

## The network on the screen (phase 4d)

Built 2026-10-21, verified on
the host only (`docs/adr/0031-the-network-on-the-screen.md`). Phase 4e
brings the Wi-Fi adapter, not yet the reporter: what follows waits for
the MQTT adapter too -- **there since phase 4g**, in an image with a
broker in `sdkconfig.credentials` (open item "MQTT on the board"). **What
the board shows without a broker**, with no reporter
composed: no word where the bar
said "offline", the battery text at the right margin instead; on the
diagnostics screen a smaller title and two network lines, `Wi-Fi off`
and `MQTT off` (the boot's full refresh draws the new layout, so the
battery's move leaves nothing behind). **What to see once the Wi-Fi and
MQTT adapters run**, and the lines that show it:
- *The first word*: nothing in the bar's place at boot, then `online`
  about a minute after the session came -- `event_loop: link on the
  screen shown=unknown` at the first poll, `shown=online` some 60 s
  after `reporter: session up`, and a `decision ... reason=status` (or
  a redraw for something else) within a sensor cycle of it.
- *An outage*: the access point switched off for two minutes -- `shown=
  no-wifi` 60 s after the Wi-Fi adapter's loss, `shown=online` 60 s after
  the next `session up`; for one of 30 s, no `link on the screen` line
  at all.
- *A broker gone* (Home Assistant's mosquitto add-on stopped): `shown=
  no-broker` a minute after `session lost ... why=dropped`, while the
  Wi-Fi stays up.
- *The hold's estimate* (`LINK_HOLD_DEFAULT_MS`, 60 s): from the card's
  `log/`, how long the board's own Wi-Fi drops and broker reconnections
  last, and how many `link on the screen` lines a day they make. Many
  drops just past a minute would argue for a longer hold; nothing but
  real outages, for the minute.
- *The diagnostics screen*: the SSID as configured, the signal, the
  address the router gave (`Wi-Fi up <ssid> -NN dBm a.b.c.d`), `MQTT
  online sent N refused 0 last HH:MM`; the counts as of the tap,
  unchanged while the screen stays up. **Since 2026-10-23** everything
  on the MQTT and Wi-Fi lines but the signal redraws as it changes, the
  screen up five minutes with partial content redraws (ADR 0038): an outage
  watched on it shows `joining` and `offline` at the loss, `up` and
  `online` at the return, a partial refresh each; `sent` and `last` a
  minute or so apart while a session is up. **Since 2026-11-08** the
  signal too, and every change at once, not held to a sensor cycle
  (ADR 0038's amendment).
- *The test app*: the `port_net` contract against the Wi-Fi adapter,
  `info()`'s checks included -- the name terminated and the same up and
  down, an address only while up -- with the cut and restore checks "not
  exercised".

**The Wi-Fi gone twice, 2026-10-23** (an image of `e44fbfc`, BSEC, from
the card's `log/`, the owner's test of 11:07-11:16Z; the access point came
back on another channel and gave new addresses, so it had restarted):
every change of the bar's word came a minute after the link's, to the
millisecond -- `no-wifi` 60.0 s after each loss (11:07:17, 11:12:31),
`no-broker` 60.0 s after the Wi-Fi's return (11:10:17) while the broker
refused every CONNECT, `online` 60.0 s after the session (11:14:59); six
`link on the screen` lines in all, the boot's two included. On the
diagnostics screen, where the owner kept tapping, the held link drew
nothing, as ADR 0034 has it; the next home screen showed it.

**Closed 2026-12-23.** The hold of a minute stands: of the nineteen sessions lost in two months, two
were away for longer ("MQTT on the board").

## Wi-Fi on the board (phase 4e)

Built 2026-10-21, verified on the
host only (`docs/adr/0032-wifi-on-the-board.md`): the station behind
`port_net` (`platform/esp32_t5s3/adp_net.c`), its decisions tested on
the host, the firmware and the test app built. **Needs credentials**:
copy `apps/firmware_esp32/sdkconfig.credentials.example` to
`sdkconfig.credentials`, fill in both lines, delete the build's sdkconfig
and reconfigure (the build refuses a stale one); `grep CONFIG_HAC_WIFI_SSID
sdkconfig` names the network. Without them the image is the firmware of
before -- `main: Wi-Fi off: no network in this image` -- and links no
Wi-Fi at all. Nothing uses the link yet, and the screen shows nothing of
it (no reporter composed: the bar stays empty, the diagnostics screen
says `Wi-Fi off`); the console's `wifi` is the view. What each check is
to show, and the lines that show it:
- *A boot*: `main: device device_id=hac-<12 hex digits>`; `adp_net:
  station ready, the radio off until up() ssid=... password_len=...
  took_ms=... free_internal=...` before the first frame; `event_loop:
  first frame over now_ms=...` after it, then `adp_net: asked up:
  starting the radio`, `radio started esp_err=0 took_ms=...` (the RF
  calibration; at the first boot of this image also the PHY data's flash
  write), `associated bssid=... channel=...`, `up address=... gateway=...
  rssi=... took_ms=...`, and once `memory with the link up
  free_internal=... min_free_internal=...`. The router's client list
  names the device `hac-...`.
- *Many boots on USB alone*: no `previous reset reason=BROWNOUT`, no
  `interrupt_watchdog`, through the radio's start in particular -- its
  RF calibration comes seconds after `PWR_EN`'s rise and between two
  panel drives by design. A reset there says the radio's current reaches
  `VDD3V3` as the rail's inrush did (open item "A reboot loop when the
  switched 3V3 comes up"): the levers then are the radio's transmit power
  and the supply, not the firmware's order. Also a few with the card in
  and the battery connected.
- *Recovery*: the access point rebooted -- `link lost: sought again at
  once reason=...`, `attempt failed reason=no_ap_found ...` while it is
  gone, `up ... failed_attempts=N took_ms=...` within about 30 s of its
  return (`ADP_NET_BACKOFF_MAX_MS`, a CHOICE). The access point gone for
  an hour: the same, with the backoff at its ceiling and the failures
  logged once (and again only when their reason changes); `wifi` shows
  the count and the next attempt. A wrong password, if tried: `attempt
  refused: is the password right?` from the second, never a give-up.
- *Memory*: `memory with the link up free_internal=` against phase 3g's
  176,143 after the card's mount (the build added 51,140 bytes of static
  internal RAM; the run-time share is an ESTIMATE of 40-60 KB more), the
  event loop's and the station task's `stack low-water mark` lines
  (`adp_net`, 6,144 bytes), and `idf.py size-components` of the image
  flashed (ADR 0032 has the build's).
- *The panel*: EPDiy's per-update timing lines with Wi-Fi up against
  ADR 0008's table -- a full refresh 3.2-3.7 s, a partial by its rows --
  and the glass by eye, greys especially: Wi-Fi's interrupts on core 0
  can delay the two completion interrupts EPDiy's row loop on core 1
  waits for, which stretches a frame, not a row's drive.
- *BSEC*: `BSEC called late` lines per day from the card's `log/`,
  against a day with the same image and no `sdkconfig.credentials`, the
  board otherwise alike.
- *Heating*: the BME68x's temperature against the SCD41's, from a day's
  recordings (`data/<day>_bme68x.csv`, `_scd4x.csv`) with Wi-Fi and a
  day without -- the heating requirements 12 warns of, and
  `HAC_BSEC_DEVICE_HEAT_C`'s first measured value (open item "BSEC on the
  board", *Temperature*).
- *GPIO14 with Wi-Fi on* (closes the open item on `BOARD_BATTERY_ADC_GPIO`):
  `vbat` at the console with Wi-Fi up and with an image without it --
  `VBAT ... N reads, N ok, 0 refused` and the battery's millivolts
  steady says ADC2 reads beside Wi-Fi; refusals or a wandering value say
  it does not. Battery connected, and with USB alone.
- *The test app*: with the overlay in place, `idf.py -T hac_platform
  build` from a fresh `test_app/sdkconfig` adds `contract port_net
  adp_net+ESP-IDF station` lines, every one PASS -- five of them "not
  exercised", which need the access point taken away -- and a summary
  line with the connections and the stack;
  without it the case is IGNORED and says why.

**First run 2026-10-21** (ELF `4734936f1...`, the BSEC image with the
owner's network, a WPA3-SAE access point on channel 11; the owner's YAT
logs of 20:19 and 20:43 local -- a boot after flashing, 24 minutes up,
then `restart` and a second boot):
- *Boots*: both ran through, no brownout, no interrupt watchdog --
  `previous reset reason=usb`, then `=software`. Two boots, not yet the
  many the item asks for.
- *The radio's start*: `first frame over` at 4.27 and 4.32 s, `radio
  started` 40-60 ms later (62 ms at the first boot, which calibrated in
  full -- `phy_init: failed to load RF calibration data`, then `Saving
  new calibration data` -- and 43 ms at the second, from the data NVS
  now held: the partition opens, and is used). The next panel drive came
  5 s after, as designed.
- *Joining*: `up` 6,867 and 6,699 ms after `asked up`, at the first
  attempt both times: the all-channel scan about 2.4 s, authentication
  and association 0.95 s, DHCP 3.3 s. RSSI -62 to -72 dBm. DHCP was
  told the hostname `hac-...`.
- *Memory*: `memory with the link up free_internal=56703` and `56711`,
  `min_free_internal=42691` and `44371`. Against phase 3g's 176,143
  after the card's mount: 119,440 bytes less -- the build's 51,140 of
  static RAM and **68 KB at run time**, above ADR 0032's estimate of
  40-60: about 54 KB of it taken by the station's set-up before the
  radio starts (`card mounted free_internal=70939` came after it at the
  second boot), 13 KB by the start, the least free 13 KB below that.
  `free_internal_after_epd_init=143935` (201,375 in 3g). The event loop's
  stack low-water mark unchanged (3,368 bytes free); the station task's
  2,644 bytes free of 6,144 at its lowest, the card's 2,560. Before
  MQTT is added, ADR 0032's levers are worth weighing: the Wi-Fi IRAM
  optimisation off (~30 KB back), fewer static receive buffers.
- *The panel*: EPDiy's draw times with the radio on are the old ones to
  the millisecond -- a 54-row partial 321-322 ms (322-323 before), a
  381-row one 564-566 (563-568), the 916 x 440 status redraw that ran
  during the association and DHCP 699 (699-701), the boot's full GC16
  draw at 25 C 911 (913) -- so Wi-Fi's interrupts do not measurably
  stretch the row output. The tap's 920 x 514 change of screen 1,136 ms,
  latency 1,231-1,244 ms. The glass by eye: not reported yet.
- *BSEC*: late calls 437-439 ms at the boot's full refresh, 600 at a
  status redraw, 790 at a change of screen -- the pattern of before; the
  per-day count is still to compare.
- *GPIO14*: `vbat` with Wi-Fi up (idle, modem sleep), the battery
  connected: 32 reads, 32 ok, none refused, raw 2,456-2,469, the pin
  2,106-2,117 mV, the battery 4,224 mV. ADC2 reads beside an idle link;
  under traffic, with Wi-Fi off, and on USB alone are still to see.
- *Restart*: `restart` stops Wi-Fi in ESP-IDF's shutdown handlers, so
  the last lines before the reset read `esp_wifi_connect refused ...
  esp_err=12290` (`ESP_ERR_WIFI_NOT_STARTED`) and `link lost: sought
  again at once reason=assoc_leave` -- the adapter seeking the link the
  shutdown took. Harmless, and misleading in a log.
- *The screen*: nothing of the link, as designed -- `Wi-Fi off` on the
  diagnostics screen while the station is up (ADR 0032).

Still to see: many boots, the access point rebooted and gone, the glass
by eye, a day's late BSEC calls and the heating against a day without
Wi-Fi, `vbat` under traffic and without Wi-Fi, the test app.
**The heating, a first comparison from the card** (2026-10-22): the
BME680's BSEC temperature minus the SCD41's, minute by minute in the
night's quiet hours up to 04:00Z (07:00 local), was 0.37 C (sd 0.12) from
the boot at 22:04Z on 2026-10-21, with Wi-Fi, and 0.51 and 0.52 C (sd
0.05) from 19:00Z on 2026-10-17 and 18, without: Wi-Fi does not warm the
BME680 relative to the SCD41. Both sit by the same board, so what it does
to both is the reference's to show.
**Changed the same day** (ADR 0032): the Wi-Fi IRAM optimisations off,
17,564 bytes of static internal RAM back by `idf.py size` -- the next
image's `memory with the link up` should read about 74 KB free and 60 KB
at the least, and the link come up as before (6-7 s; a slower driver
would show there first) -- and a `restart` that no longer logs a lost
link: the last line before the ROM's is `RESTART esp_restart() now`, or
ESP-IDF's own Wi-Fi lines, but no `adp_net` one.
**The test app, 2026-10-21** (ELF `93d6c0b1f...`, the BSEC variant with
the overlay, the owner's YAT log of 21:32): `11 Tests 1 Failures` -- every
other case PASS, and in the `port_net` contract every check but one.
`up() returns without waiting` FAILED on the first `up()`: the test task
(priority 1) shares core 0 with the station's task (4), which preempted
it the moment it was woken and started the radio -- `radio started
took_ms=39`, the RF calibration's CPU -- before `up()` returned; the second
`up()`, whose start took 5 ms, passed. The runner's fault, not the port's:
the firmware's caller is the event loop, above the station's task and on
the other core. The runner now runs the contract at the event loop's
priority (`tests/contract/esp32/test_port_net_contract.c`); the next run
is to show all PASS. Also seen: the first attempt refused (`auth_fail`,
202) and the second failed (`connection_fail`, 205) a minute after the
firmware's session ended with esptool's reset and no deauthentication --
the access point still holding the old association -- and the third
joined, 14.8 s after `up()`: the backoff at work, and the case for never
giving up on a refusal (ADR 0032). The stack: 2,664 bytes free of 6,144.
**Run again with the runner's fix** (the image built for it, `0ef8e316c...`
-- the log begins after the boot's hash line; the owner's YAT log of
21:37): `11 Tests 0 Failures 0 Ignored`, `HAC_TEST_APP_RESULT ... OK`;
every one of the 29 `contract port_net` lines PASS, five of them "not
exercised" -- `up() returns without waiting` now printed before the
station's `asked up`, the caller back before the task ran. Both joins at
the first attempt, 6,580 and 6,521 ms after `up()`; the radio's first
start 39 ms, the second 4; the station task's stack 3,016 bytes free at
its lowest. The test app's checks for Wi-Fi are done.
**The image with the IRAM optimisations off and the shutdown handler**
(ELF `8baab9290...`, the owner's YAT log of 21:41: a boot after flashing,
then two `restart`s): `memory with the link up free_internal=74419`,
`74231`, `74231`, `min_free_internal=62035`, `60159`, `60159` -- the
17.6 KB the build gave back, as predicted;
`free_internal_after_epd_init=161599` (143,935 before). The link up at
the first attempt in 6,786-6,866 ms, as with the optimisations on: the
slower driver does not show. Each `restart`: `RESTART esp_restart()
now`, ESP-IDF's own Wi-Fi lines, the ROM's -- no `adp_net` line. No
brownout, no watchdog in the three boots (five with Wi-Fi so far). EPDiy's
draw times as before (322-323, 699-700, 910 ms); `vbat` 32 of 32 again,
4,222-4,224 mV.
**The access point gone and back, twice, 2026-10-23** (an image of
`e44fbfc`, BSEC, from the card's `log/`, the owner's test, 11:07-11:15Z):
- *The loss*: `bcn_timeout`, ESP-IDF's probes for 2.5 s, then `link lost:
  sought again at once reason=beacon_timeout`; then `no_ap_found`, and the
  failures logged once while their reason held, as designed.
- *The return*: the first attempt that met the access point again was
  refused with **reason 49, `WIFI_REASON_INVALID_PMKID`** in ESP-IDF's
  enum (`attempt failed reason=other code=49`): the station offered the
  WPA3-SAE PMK it had cached, and the restarted access point knew it no
  more. The next attempt, 30 s later at the backoff's ceiling, failed as
  `connection_fail` with no signal reported; the one after joined, with a
  full SAE handshake. The same three steps both times: the link back 65 s
  after the access point first answered (11:09:08 -> 11:10:13, 11:13:49
  -> 11:14:55), against ADR 0032's "within about 30 s of its return";
  `up ... failed_attempts=9 took_ms=179478`, then `failed_attempts=8
  took_ms=147748`. A candidate, not made: an attempt that met the access
  point -- reason 49 among them -- resets the backoff to its first step,
  and `adp_net_pure.c` names 49 so the log says what it is. Whether it
  gains the 30 s is not established: the `connection_fail` between may be
  the access point's own start. The owner's to decide.
- *What else came back different*: the channel (11, then 6) and the
  address (`.140`, then `.109`, then `.113`) -- the restarted access
  point's DHCP had forgotten the lease. The broker's address is fixed in
  the image (ADR 0033); reserving addresses in the router for the board
  and the Pi would keep both.
- *Measuring went on*: the sensors' minute samples on time throughout,
  taps answered, no reset.

**Sixteen days unattended, 2026-10-24 to 11-08** (the card's `log/`): no
link lost -- the only `link lost` lines are the owner's test of 10-23.
Boots joined at the first attempt after a power cut of hours and a
software reset; after a USB host's reset, a brownout and a power cut of
under a minute, at the third, 15 s after `up()`: the access point still
held the old association, as on 2026-10-21.

## Time from the network on the board (phase 4f)

Built 2026-10-21
(`docs/adr/0023-wall-clock-and-the-time-of-the-last-update.md`,
"Amendment (phase 4f): time from the network"): SNTP from Wi-Fi's first
address, `CONFIG_HAC_SNTP_SERVER` (`pool.ntp.org`), an answer an hour;
each answer sets the system time, and the event loop then measures the
RTC by its alarm's tick on INT -- IO9, stamped in an interrupt
(`platform/esp32_t5s3/board_rtc_int.c`) -- logs its offset and drift,
writes it to a second's start and measures where it landed
(`apps/firmware_esp32/main/net_time.c`, `rtc_sync.c`). Needs an image with
a network (`sdkconfig.credentials`); without one the boot has no
`net_time` line and `time` says `TIME_SNTP off: no network in this
image`. What each check is to show, and the lines that show it:
- ~~*INT on IO9 at all*~~ -- **seen 2026-10-22**, below. The wiring is
  the schematic's, read, never measured: at boot `board_rtc_int: the RTC's INT interrupting on its
  falling edge gpio=9 level=high esp_err=0` (high: pulled up, no alarm
  due); within a minute of the first answer `rtc against sntp
  rtc_minus_sntp_ms=...`, not `rtc against sntp: nothing to compare
  why=no INT edge`. `time`'s first `TIME_SNTP` line counts the edges --
  two a sync. No edges at all says INT does not reach IO9: the RTC is
  still written, unmeasured, and the drift is not.
- *A boot*: `net_time: waiting for the network's first address
  server=pool.ntp.org interval_s=3600 rtc_alarm_off=0` before the first
  frame; after `adp_net: up address=...`, `net_time: sntp started ...
  esp_err=0`; within lwIP's random start delay (5 s at most,
  `CONFIG_LWIP_SNTP_MAXIMUM_STARTUP_DELAY`) and a DNS lookup, `synced
  utc=...Z system_minus_sntp_ms=... source_was=rtc syncs=1`; at the next
  minute boundary `rtc against sntp ... since_write_s=- drift_ppm=-`; a
  second or so later `rtc written utc=...Z first_tick_ms=508
  start_late_ms=0 stopped_ms=... rearms=0 start_window_ms=...`; at the
  minute boundary after, `rtc landed residual_ms=... uncertainty_ms=2
  first_tick_ms=... learned=true`. `time`: `source="sntp"`, the
  `TIME_SNTP` lines.
- *The first landing, and the delay learned*: with the datasheet's 508
  ms the first write after a boot lands `residual_ms` off by the
  difference between this chip's delay and the datasheet's -- -481 on
  2026-10-21, below -- and `first_tick_ms` says this chip's. The second
  sync's `rtc written` carries that `first_tick_ms`, and its `rtc landed`
  a residual within ±12 ms -- this chip's delay varies 986-1,000 ms from
  one start to the next (seen 2026-10-22, below). No learning
  (`learned=false`), or a residual far outside that, is the thing to
  report.
- ~~*The RTC chip itself*~~ -- **a BM8563**, its marking read off the
  board from a photograph on 2026-11-22 ("The RTC"). A PCF8563 first
  ticks 0.508 s after a start by its datasheet; this one takes a whole
  second (1,000 ms by its INT, 2026-10-22) -- a look-alike (BM8563,
  HYM8563 and their kin) would explain it, and is what is fitted. If the
  second holds, it can be the default instead of the datasheet's, so
  that a boot's first write lands too (ADR 0023's amendment, "Not
  decided here").
- *A cold boot with nothing in the RTC*: `rtc_stop` (`TIME_RTC_STOP
  ok`), then all power removed -- USB and battery -- and restored, with no
  `time_set` after. The boot: `main: wall clock source=none rtc=rtc:
  stopped`, the footer `updated --:--`; at the first answer `synced ...
  system_minus_sntp_ms=none source_was=none`, `rtc against sntp: nothing
  to compare why=rtc: stopped`, `rtc written ...`, `rtc landed ...`; the
  footer shows the right local time at the next poll, a `reason=status`
  redraw within a sensor cycle (ADR 0023, "One new trigger"). Then
  `restart`: `wall clock source=rtc rtc=rtc: valid`. The power-on boot
  itself is not in the terminal's log -- the terminal reopening the port
  resets the chip again (`reason=usb`), as in phase 3e -- and the logged
  boot after it shows the above only if that reset came before the first
  answer, some 15 to 25 s in; later, and the unlogged boot has already
  written the RTC, and the logged one says `source=rtc`. The card's
  `log/` has the unlogged boot's lines either way, with the card in.
- *A cold boot with the RTC set*: all power off for a while and back,
  nothing typed. The boot takes the RTC's time (`source=rtc`), and the
  first answer's `rtc_minus_sntp_ms` says whether the RTC counted through
  the cut: its drift since the last write if it did, the outage's length
  behind if its oscillator stopped. The cell's capacity for hours of it
  is the item "The RTC on the board"'s.
- *Every hour*: `synced` 3600 s apart, each followed a minute or so later
  by `rtc against sntp ... since_write_s=36xx drift_ppm=...
  drift_uncertainty_ppm=1.1`, then `rtc written` and `rtc landed`. From a
  day of the card's `log/` (`grep "rtc against sntp"`): the drift per
  hour, its mean and spread -- this unit's figure, replacing ADR 0023's
  ESTIMATE of ±20 ppm and closing the item "The RTC on the board"'s
  *Drift*. The spread beyond the ticks' 1 ppm is the network's: lwIP takes
  the server's time without a round-trip correction. `system_minus_sntp_ms`
  hour by hour is the ESP32's own clock's drift over an hour, a figure for
  phase 5. `rearms=0` and `start_late_ms` 0 or 1; a re-arm says the event
  loop was held -- a full refresh -- at the start's moment.
- *An outage*: the access point off for over an hour. No `synced` lines
  meanwhile; once the link is back the next answer comes within lwIP's
  retry ceiling, 150 s, with `since_write_s` the whole outage and the
  drift over it.
- *The cost*: `adp_net: memory with the link up free_internal=` against
  74,419 with the same network and no SNTP (ADR 0032) -- an ESTIMATE of
  about 2 KB less (lwIP's DNS client, `net_time`'s state); the event
  loop's `stack low-water mark` against 3,368 bytes free, now with the
  sync's steps and log lines on it.
- *The bus and BSEC*: no new `i2c.master` lines and no `source failed`
  around a sync, and no `BSEC called late` at the write -- its spin is 30
  ms at most.
- *The autumn change*, if the board runs through 2026-10-25 01:00 UTC:
  the footer's next redraw after it shows the hour step, 03:59 -> 03:00
  in Vilnius; the `synced` lines, in UTC, step nothing.
- Not provoked: `time refused` -- a server's time before 2026 or from
  2100 on -- which only a broken or unsynchronised server sends.

**The first version on the board, 2026-10-21** (ELF `9fb8fd2b5...`, the
BSEC image, the owner's YAT log of 23:41 local, 14 minutes; the version
with a task of its own that polled the RTC for its tick, replaced the
same night -- ADR 0023's amendment, "The first version"):
- *The boot*: one brownout first, after the USB reset that started the
  log, at the old place (`epdiy-i80: i80 row output ready`, then `BOD:
  Brownout detector was triggered`; open item "A reboot loop when the
  switched 3V3 comes up"); the next boot ran. Wi-Fi up at 20.2 s, at the
  third attempt (`failed_attempts=2 took_ms=15243`).
- *The answer*: `sntp started` at 20.2 s, `synced
  utc=2026-10-21T20:41:53.885Z` 4.4 s later, `system_minus_sntp_ms=-13148
  source_was=rtc`: the boot's time, from the RTC, was 13.1 s behind.
- *The RTC's drift since 2026-10-16*: `rtc_minus_sntp_ms=-12918
  uncertainty_ms=1` -- 12.9 s behind, the 0.23 s from the system time's
  figure the boot's truncation. Since `time_set 2026-10-16T17:35:40Z`
  (above, "The RTC on the board"), if nothing wrote it in between,
  443,175 s: **-29 ppm**, ±3 for the hand-typed second -- outside the ±20
  ppm ESTIMATE, some 105 ms an hour.
- *The landing*: `rtc written utc=2026-10-21T20:41:56.000Z
  residual_ms=-481 uncertainty_ms=2 stopped_ms=45 start_late_ms=0
  rearms=0` -- started on time, the first tick came about 0.989 s after
  the start, not the datasheet's 0.508. One sample; what made the design
  measure the landing and learn the delay.
- *The cost of the task*: `memory with the link up free_internal=66015
  min_free_internal=58711`, 8.4 KB under phase 4e's last image; its stack
  3,156 bytes used of 6,144. The task is gone.
- *Unchanged*: EPDiy's draw times; BSEC late 530 ms at a status redraw and
  200 ms at a change of screen, as before.

**The final version on the board, 2026-10-22** (ELF `59c002862...`, the
BSEC image, the owner's YAT log of 00:38 local, 2.5 minutes -- one sync):
- *The boot*: one brownout first, at the old place, as the evening
  before; the next boot ran. `board_rtc_int: the RTC's INT interrupting
  on its falling edge gpio=9 level=high esp_err=0` -- the pin pulled up,
  no alarm left armed (`rtc_alarm_off=0`).
- *INT on IO9 works*: `rtc against sntp rtc_minus_sntp_ms=-554
  uncertainty_ms=2` at the minute boundary after the answer, and `rtc
  landed` at the one after -- both edges stamped, so the wiring is as the
  schematic says.
- *The write*: `rtc written utc=2026-10-21T21:40:02.000Z first_tick_ms=508
  start_late_ms=0 stopped_ms=21 rearms=0 start_window_ms=0` -- on time,
  the clock stopped 21 ms.
- *The landing*: `rtc landed residual_ms=-492 uncertainty_ms=2
  first_tick_ms=1000 learned=true` -- this chip's first tick comes a whole
  second after a start, to the 2 ms the edges are read to; the 989 ms of
  the evening before was the polling version's, its start's stamp taken
  before the transfer's wait. Learned: the next sync's write is planned
  with 1,000 ms. Not yet seen: that sync, an hour later.
- *The drift over the hour between the two images*: the first version
  left the RTC 481 ms behind at 20:41:57.5Z; at 21:40:00.6Z it was 554
  behind -- 73 ms in 3,483 s, **-21 ppm** (±1.2), against the -29 ppm
  over the five days before. The temperature, or that estimate's
  assumptions (nothing writing the RTC, the hand-typed second); a day's
  hourly samples will tell.
- *The answer*: `synced ... system_minus_sntp_ms=-837 source_was=rtc` --
  the boot's time, from the RTC, 0.84 s behind: the RTC's 0.55 s and the
  boot's truncation.
- *Memory*: `memory with the link up free_internal=72503
  min_free_internal=63811`, 6.5 KB above the first version with its task,
  1.9 KB under phase 4e's last image -- as estimated.
- *One error line at every boot*, from the touch adapter: `E gpio:
  gpio_install_isr_service(526): GPIO isr service already installed` --
  the RTC's INT had installed the shared service first. Harmless, and
  removed after this log: the service is installed once, on app_main
  before either asks (`platform/esp32_t5s3/board_gpio_isr.c`); not yet seen
  on the board.
- *Unchanged*: EPDiy's draw times; BSEC late 449 ms at the boot's full
  refresh and 530 at a status redraw, none at the write.

**A night of hourly syncs, 2026-10-22** (ELF `ec5d8a60f...`, the BSEC
image with the GPIO ISR service installed once; the owner's YAT logs of
01:03 local -- the boot and its first sync -- and 01:10-07:52, 6.7 hours
of the same boot, syncs 2 to 7; syncs 8 to 10 from the card's `log/`,
which the owner copied off the card the same afternoon -- the boot ran
until the power went at 07:27Z):

| Sync (UTC) | `drift_ppm` (±1.13) | before the write | landed | first tick |
|---|---|---|---|---|
| 22:05 (boot) | -- | -494 ms | -479 ms | 987 ms |
| 23:05 | -21.19 | -554 | -8 | 994 |
| 00:05 | -20.90 | -82 | -5 | 999 |
| 01:05 | -18.08 | -69 | +8 | 991 |
| 02:05 | -23.16 | -74 | +3 | 987 |
| 03:05 | -20.90 | -71 | -9 | 995 |
| 04:05 | -20.62 | -82 | -5 | 1000 |
| 05:05 | -17.23 | -66 | +12 | 988 |
| 06:05 | -22.60 | -68 | -7 | 994 |
| 07:05 | -22.88 | -88 | +4 | 989 |

- **This unit's RTC loses 20.8 ppm** -- the mean of nine hours, spread
  ±2.0 ppm hour to hour (±0.7 on the mean): 75 ms an hour, 1.8 s a day,
  about 54 s in a 30-day month. ADR 0023's ESTIMATE of ±20 ppm holds; the
  -29 ppm over the five days before was that estimate's own assumptions
  (a hand-typed `time_set`, nothing writing the RTC since). One night,
  indoors, the room at 23-24 C; a day and other temperatures are still to
  see.
- **The learned delay lands every write within ±12 ms** of the second's
  start -- not the ±1-2 the design first claimed. The delay from a start
  to the first tick is not one figure: 987-1,000 ms over these ten
  writes (and 986-994 at the boots of the afternoon, below), so each
  write lands off by the difference between its delay and the one before.
  Every landing is measured, so the drift is unaffected.
- *On time throughout*: `rearms=0`, `start_late_ms` 0 or 1, the clock
  stopped 21-30 ms.
- *The ESP32's own clock*: `system_minus_sntp_ms` -2, -1, +8, -8, -1, -1
  ms an hour -- within ±2 ppm, and within SNTP's own noise.
- *Nothing else*: no warning, no error, no `BSEC called late` in the 6.7
  hours of the terminal's log (five in the card's 9.4 hours, all after
  05Z, when the room woke and the redraws came: open item "BSEC on the
  board"); 11 redraws, all partial; the touch interrupt on (`adp_input:
  interrupt on gpio=47 ... esp_err=0`) and **no `E gpio: ... GPIO isr
  service already installed` line**: the fix holds.

**Two boots of the afternoon, 2026-10-22** (ELF `6211314dd...`, phase 4g's
image; the owner's YAT logs of 16:57 and 17:01 local, the open item "MQTT
on the board" has their MQTT): each boot's first sync wrote with the
datasheet's 508 ms and landed half a second behind (`residual_ms=-485
first_tick_ms=993 learned=true` at 13:59Z) -- the learned delay lives in
RAM, as designed; no `E gpio` line in either boot; the one `i2c.master`
NACK after the `restart` is the SCD41's, still measuring. From that
landing to the next boot's `rtc_minus_sntp_ms=-508` 661 s later: -23 ms,
-35 ppm ±6 -- a span too short against SNTP's few milliseconds of noise
to say more than "about the same".
**A cold boot with the RTC set, from the card, 2026-10-22**: all power gone
from about 07:27Z -- the last rows on the card, flushed every 10 s -- to
13:56:11Z, 6 h 29 min (`previous reset reason=power_on`,
`kept_across_reset=false`: the system time lost with it). The boot read
`wall clock source=rtc rtc=rtc: valid` -- VL clear, the footer had a time
from the first frame -- and its first answer found the RTC
`rtc_minus_sntp_ms=-3127`, where the night's -20.8 ppm from the 07:05
write's +4 ms predicts about -510: **2.6 s lost beyond the drift** during
the outage, -112 ppm over it if spread evenly. Not established which: the
oscillator running slower on the backup cell, or stopping for a moment as
the supply changed over without the chip setting VL. One outage; a second,
of a known length, and `time` against a reference right after the power
returns would tell them apart. That boot's `rtc written` line is not on the
card -- esptool reset the chip within the card's 10 s flush interval to
flash phase 4g -- but the write happened: the next boot found the RTC
-484 ms behind, where a write with the datasheet's 508 ms lands on this
chip, not 3.1 s.
**An evening of noisier answers, 2026-10-22** (ELF `6c4244ce7...`, the
owner's YAT logs of 20:19 and 22:20 local): two hourly syncs read
`drift_ppm=-9.887` and `-34.180`, where the night's nine spread +-2.0;
their mean, -22, is the night's -20.8. The ESP32's own clock moved
`system_minus_sntp_ms=38` and `-48` between the same answers, against +-8
in the night: the server's answers, which lwIP takes without a round-trip
correction, were tens of milliseconds noisier, not the RTC. One hour
says little; a day's samples average it out.
**A second night, 2026-10-22 to 23** (an image of `8c73fdd`, BSEC, from
the card's `log/`, ten hourly syncs 22:37Z to 07:37Z): `drift_ppm` -17.2
to -23.4, **mean -20.6** -- the first night's -20.8 again; every write on
time (`rearms=0`), every landing within +-12 ms.
**Seventeen days, from the card, 2026-10-21 to 11-08** (images of phase 4g
to `b358b13`, the card's `log/`, analysed locally): 387 hourly drifts,
**mean -20.85 ppm**, median -20.83, the daily means -20.46 to -21.27 -- this
unit's figure, steady over the days and the room's 22-25 C; the spread of
single hours, sd 3.5 ppm (-59.9 to +13.6 at the extremes), is SNTP's
answers, not the chip. Landings: 387 within +-20 ms, 23 about half a second
behind -- each boot's first write, with the datasheet's 508 ms. The device
ran through the autumn change (2026-10-25 01:00Z) without a reboot; the
footer's hour step is not in a log, which keeps UTC. Three more outages,
each a `power_on` boot with the RTC `valid`, VL clear:
- 2026-10-31, **8 h 36 min**: the RTC -730 ms at the first comparison,
  where its drift since the last landing predicts -672: nothing lost.
- 2026-11-04, under a minute: -12 ms against -16: nothing lost.
- **2026-10-28, 7 h 4 min**, the power gone at 22:45Z with everything
  running as usual (the card's rows to 22:44:46, the last flush): the RTC
  **1,423.7 s behind** at the first comparison, where its drift predicts
  -0.6 s -- **23 min 43 s lost**, 5.6 % of the outage, with VL clear. The
  boot's lines carry the RTC's time until SNTP's answer 12 s in, which is
  why the log seems to stop from 05:25 to 05:49: the system time stepped.

With 2026-10-22's 2.6 s over 6.5 h, four outages: two cost nothing, one
seconds, one 24 minutes. Not a slower oscillator on the cell -- the 8.6
hours of 10-31 counted true -- but a stop, as the supply went or came
back, that the chip did not report: VL is the voltage-low detector's, and
the oscillator may stop above its threshold. Without a network, such a
boot shows a time minutes off as valid. To find out: the cell's voltage
(`VCC_RTC`, behind `D3`) after a day on USB -- charged through a 1N4148
from 3.3 V it sits at about 2.7 V at most -- and `time` against a
reference right after a cut of a known length, several times. **The
cell, measured 2026-11-22 to 29** ("The RTC"): 2.98 V off USB, 2.57 V
after four days unpowered -- not a flat cell. What stops the clock at a
cut stays open; the logs collect each cut's `rtc_minus_sntp_ms` without
anyone doing anything (the bench plan, "Other checks").
**Nineteen cuts, 2026-10-27 to 12-21** (the card's `log/`, analysed
locally; 10-28, 10-31 and 11-04 among them): seventeen cost at most 0.9 s
beyond the drift, those of 7 h 37 min, 8 h 36 min and 44 h 45 min too. The
other two cost nearly the same: the 23 min 43 s of 10-28, and **24 min 50
s in the 9 h 16 min from 2026-11-16 14:45Z**, whose boot again read the
RTC as `valid`. So the length of a cut does not decide it; what does is
not known.
Still to see: another temperature; the cold
boot after `rtc_stop`. The chip's marking: a BM8563 (2026-11-22). Whether the
measured delay, about 995 ms, should replace the datasheet's 508 as the
default, so that a boot's first write lands too, is the owner's (ADR
0023's amendment, "Not decided here").

## MQTT on the board (phase 4g)

Built 2026-10-22, verified on the
host only (`docs/adr/0033-mqtt-on-the-board.md`): esp-mqtt behind
`port_telemetry` (`platform/esp32_t5s3/adp_mqtt.c`, a task of its own,
the only caller of esp-mqtt), its decisions tested on the host, and the
reporter composed; the firmware and the test app built with a dummy
broker. **Needs a broker**: in `apps/firmware_esp32/sdkconfig.credentials`,
beside the network, `CONFIG_HAC_MQTT_BROKER_URI="mqtt://<address>:1883"`
and, for a broker with users, `CONFIG_HAC_MQTT_USER` and
`CONFIG_HAC_MQTT_PASSWORD` (`sdkconfig.credentials.example`); delete the
build's sdkconfig and reconfigure -- the build refuses a stale one -- and
`grep CONFIG_HAC_MQTT_BROKER_URI sdkconfig`. Without one the image is phase
4f's: `main: MQTT off: no broker in this image`. What each check is to
show, and the lines that show it:
- *A boot*: `adp_mqtt: client ready: plain MQTT, no TLS broker=... user=...
  password_len=... psram_bytes=...` and `main: MQTT: the reporter waits for
  the link topics=homeair/hac-<MAC> ...` before the first frame; after
  `adp_net: up`, `reporter: session up session=1`, `event_loop: published
  online=true discovery=9 session=1`, and once `adp_mqtt: memory with a
  session free_internal=... min_free_internal=... mqtt_stack_free_min=...`.
  About a minute later `event_loop: link on the screen shown=online`, and
  the bar says `online`.
- *In Home Assistant*: a device "Home Air Monitor", model "LILYGO T5 4.7"
  e-Paper S3", hardware version the silkscreen's, software version the
  image's `git describe`, beside the simulator's "Home Air Monitor
  (simulator)"; nine entities with the BSEC image, seven without it --
  IAQ and its accuracy removed; the values those of the screen at the same minute,
  `rssi` that of `wifi`. `mosquitto_sub -v -t 'homeair/#' -t
  'homeassistant/sensor/+/+/config'` shows the retained state and status.
- *The console's `mqtt`*: `MQTT CONNECTED`, the broker and the user;
  published and acknowledged growing a message a minute at least,
  refused 0, queued 0 between messages, esp-mqtt's outbox 0 between
  messages; **the event loop's longest call in microseconds** -- tens,
  like the card's longest post -- and which call.
- *A broker restart* (the add-on or the container restarted): `adp_mqtt:
  the session was lost`, `reporter: session lost why=dropped`, attempts
  until the broker is back -- `no connection to the broker why=...` once --
  then `session up session=2` and the configs again; the bar `no broker`
  only if the broker was gone more than a minute. The sensors' `sample`
  lines, the redraws and the card's rows go on through it.
- *A Home Assistant restart*: `reporter: home assistant started:
  discovery again`, nine configs, the entities back without a restart of
  the board.
- *Wi-Fi gone for an hour* (the access point off): `reporter: session lost
  why=network`, the will -- Home Assistant shows the device unavailable
  within 90 s -- the bar `no Wi-Fi` a minute after the loss; nothing
  queued meanwhile (`mqtt`: queued 0); after the access point's return,
  `adp_net: up`, `session up`, `online` and the state at once, the bar
  `online` a minute later. Measuring, the screen and the card unaffected
  throughout: the sensors' lines, `rec`'s rows and longest post, the
  `mqtt` longest call still microseconds.
- *Resources*: `memory with a session` against phase 4f's 72,503 free
  with the link up (an ESTIMATE of 20-25 KB less); `esp-mqtt's task:
  stack low-water mark` of 6,144 (`ADP_MQTT_TASK_STACK_BYTES`, an
  ESTIMATE); `adp_mqtt: stack low-water mark` of the adapter's 6,144;
  the event loop's own, now with the reporter's step on it.
- *A day unattended*, from the card's `log/`: `event_loop: published in
  the hour` -- 24 a day: state messages (ADR 0030's replay: 1,554-1,597 a
  day), heartbeats, discovery, sessions, lost, refused -- and `reporter:
  session lost` / `session up` for the reconnections; `BSEC called late`
  and `decision action=full` per day against earlier days' (open item "BSEC
  on the board"), to see whether MQTT's traffic moves either; and in Home
  Assistant, **long-term statistics for every measurement entity** --
  temperature, humidity, pressure, CO2, IAQ -- in Developer tools,
  Statistics, with no "unit changed" or "no state class" issues:
  requirements 16's acceptance for "Phase 3".
- *The test app*: with a broker in the overlay, `idf.py -T hac_platform
  build` from a fresh `test_app/sdkconfig` adds `contract port_telemetry
  adp_mqtt+esp-mqtt` lines, every one PASS -- the full queue's two "not
  exercised", the drop and its will exercised by taking the station
  down -- and a summary line with the longest call and both stacks;
  without a broker the case is IGNORED and says why.

**First run 2026-10-22** (ELF `6211314dd...`, the BSEC image, a mosquitto
2.0.21 on a Raspberry Pi Zero W, plain MQTT with a user; the owner's YAT
logs of 16:57 and 17:01 local, 12 minutes in all):
- *A boot*: `adp_mqtt: client ready ... password_len=9`, the Wi-Fi up at
  20.2 s (two failed attempts, the access point still holding the old
  association), `reporter: session up session=1 attempts=1`, `published
  online=true discovery=9`, and 60 s later `link on the screen
  shown=online`. `memory with a session free_internal=51799` against 61,823
  with the link up before it: **MQTT costs about 10 KB of internal RAM**,
  under the 20-25 KB ESTIMATE; the stacks: esp-mqtt's 4,700 free of 6,144,
  the adapter's 3,256 of 6,144.
- *The event loop's longest call into the port*: 138 us (`publish`) after
  3 minutes, 204 us after 7 -- microseconds, as the contract of "nothing
  waits" asks. esp-mqtt's outbox (4 KB) was full 7 and then 19 times at
  the sessions' starts: twelve messages in a burst, the rest waiting in the
  adapter's ring as designed; nothing refused (`refused 0`).
- *A broker restart* (17:05:48): `transport_read(): EOF`, `session lost
  why=dropped`; the first attempt a second later met a broker still
  starting (`Connection reset by peer`, esp-mqtt knew within 0.5 s); the
  reporter, which cannot be told, waited out its 10 s connect timeout, then
  its 5 s backoff -- `session up session=2` at 17:06:03, **15 s after the
  loss, 10 of them the port's missing "the attempt is over"** (ADR 0030's
  amendment saw the same with the simulator; ADR 0033 weighed the port
  change and did not make it -- this is its first board figure). The
  console's `mqtt` said "session 3" for the adapter's third attempt where the
  reporter's log said session 2, the second that worked: since then it
  says `attempt 3 (2 sessions)`.
- *A `restart`* (17:09:41): ESP-IDF's shutdown stopped Wi-Fi under the
  session (`tcp_read error, errno=Software caused connection abort`), the
  broker published the will -- `homeair/hac-d83bda706774/status` went
  `offline` -- and the new boot's `online` followed 12 s later.
- *A write that did not finish* (14:10:58Z, from the card's `log/`, the
  session after that `restart`): 66 s into it, `transport_base: Poll
  timeout or error, errno=Connection already in progress ...
  timeout_ms=5000` and `mqtt_client: Writing didn't complete in specified
  timeout: errno=119` -- esp-mqtt's socket would not take a write for 5 s
  -- then `session lost why=dropped`; the client's stop took 5.5 s (its
  ping met the same), and `session up session=2` came 5.6 s after the
  loss, the configs again. The Wi-Fi stayed up (no `adp_net` line). Why the
  socket stalled is not in the log: the Pi Zero W's broker, or the air.
  The event loop never waited for it. To count in the day unattended.

**Home Assistant and two hours, 2026-10-22** (ELF `6c4244ce7...`, branch
`ui-screen-change-full-refresh`, its MQTT code phase 4g's; the owner's
YAT logs of 20:19 and 22:20-22:26 local, uptime 2 h; the broker with its
ACL -- the board may write only `homeair/<its id>/#` and
`homeassistant/sensor/<its id>/#`, a simulator beside it under its own
user: the broker's configuration, not in the board's log):
- *A restart of Home Assistant* (22:25:52): `reporter: home assistant
  started: discovery again session=1`, then `published online=false
  discovery=9` 30 ms later -- the birth message answered with every
  config again, in the session that was up: no loss, no reconnection.
- *Two hours*, taps in the first four minutes only: `published in the
  hour state=77 heartbeats=51 discovery=9 sessions=1 lost=0 refused=0`,
  then `state=66 heartbeats=54 discovery=0 sessions=0 lost=0 refused=0`:
  66-77 an hour, 1,584-1,848 a day, against the 1,554-1,597 ADR 0030's
  replay of the owner's days predicted. Why the first hour sent 11 more,
  the log does not say: the session's first state and one change of
  BSEC's accuracy (`unreliable` to `low`, at 180 s) are two of them.
- *The ACL*: the state and status still arrive under `%c`, the client id
  being the device id. **The denial, seen 2026-10-22** on the broker:
  three publishes as `hac-board`, each `CONNACK (0)` and sent -- with
  client id `hac-board-probe` to `homeair/simulator/state`, with `probe1`
  to `homeair/probe1/x`, with `probe1` to `homeair/probe2/x` -- and a
  subscriber as `homeassistant` on `homeair/#` received only `homeair/probe1/x
  allowed-B`: the board's user can write under its own client id alone, and
  cannot touch the simulator's topics or another device's. Mosquitto drops
  a denied QoS 0 publish without telling the client, so the check is the
  receiver's.
- **The ACL's `pattern` lines bind every user, not only `hac-board`**
  (found 2026-12-19, the Pi's `/etc/mosquitto/acl` as the owner printed
  it): mosquitto.conf(5), "Pattern ACLs apply to all users even if the
  user keyword has previously been given". So `pattern readwrite
  homeair/%c/#` and `homeassistant/sensor/%c/#`, written under `user
  hac-board`, let any user write a device's topics by connecting with
  that device's id as client id. Shown on a local mosquitto 2.0.22 with
  the same ACL: `hac-sim` with client id `hac-d83bda706774` published to
  `homeair/hac-d83bda706774/state`, and a subscriber received it; with
  client id `simulator` the same publish was dropped. The test of
  2026-10-22 above checked `hac-board` alone. The fix, checked the same
  way: under `user hac-board`, `topic readwrite` lines naming this
  board's id instead of the two patterns -- `hac-sim` was then refused,
  the board allowed -- one pair of lines per board. No ACL in mosquitto's
  default plugin ties a client id to a user, so any user can still take
  the board's session over by connecting with its id (MQTT's takeover);
  the simulator refuses that form of id itself (ADR 0030's amendment).
  *Read again 2026-12-26*, the file as the owner printed it: the two
  patterns still there. Left so, the owner's decision, for the boards to come.
- *Not yet seen*: Wi-Fi gone for an hour (gone for three minutes, twice,
  2026-10-23, below); a full day's hourly lines and Home Assistant's
  long-term statistics.

**The test app, 2026-10-22** (the non-BSEC variant with the overlay, the
owner's YAT logs of 23:20 and 23:29 local):
- *The first run, one failure*: `connected within
  PORT_TELEMETRY_CONTRACT_CONNECT_MS FAIL`. The runner's fault: the
  `port_net` case before it ended with a `down()` the station's task had
  not yet acted on, the port showed `NET_UP` until it had (ADR 0032, "what
  the port shows"), `test_station_up()` returned at once, and esp-mqtt's
  one attempt met a radio being stopped (`esp-tls: connect() error: Host
  is unreachable`, 60 ms before `radio stopped`); the port never
  reconnects, so the contract's 10 s ended in a failure. `test_station_up()`
  now takes the link down and waits for the station's own phase to be idle
  before it asks for it again. Nothing in the adapter: the firmware calls
  `up()` once.
- *The run after the fix*: `11 Tests 0 Failures 0 Ignored`, `tests=11` (the
  BSEC variant has one case more); 45 `contract port_telemetry` lines
  PASS, the full queue's two "not exercised"; 47 s, 3 attempts, 3 sessions,
  one ended by the network -- the station taken down under the session and
  brought back -- and its will `gone` published, kept and cleared at the
  broker; 30 published, 37 forwarded (subscriptions included), 30
  acknowledged, 27 received; the longest call 136 us (`connect`); stacks 3,240
  free (the adapter's) and 3,980 (esp-mqtt's). The broker, watched with
  `mosquitto_sub -t 'hac-contract/#'`, saw the messages in the contract's
  order and nothing left over.

**The Wi-Fi gone twice, 2026-10-23** (an image of `e44fbfc`, BSEC, from
the card's `log/`; the item "Wi-Fi on the board" has the link's side):
- *The loss*: the socket's read failed at the beacon timeout
  (`tcp_read error, errno=Software caused connection abort`), so the
  reporter saw the session drop a moment before `port_net` the link:
  `session lost ... why=dropped`, not the `why=network` this item
  expected. The same outcome -- no session, nothing queued -- only the
  word differs.
- *The first return*: the link up at 11:10:17Z with a new address, and
  the broker at `192.168.1.141:1883` **reset every CONNECT for two
  minutes** (`no connection to the broker why=Connection reset by peer
  code=104`; attempts at 11:10:18, :34, :54, 11:11:24, 11:12:14, the
  reporter's backoff doubling) until the link went again. A reset is an
  answer: something at that address was up with nothing listening on
  1883 -- the Pi Zero W's mosquitto not yet back after its own
  reconnect, or another host on the address after the router's restart.
  The board's log cannot tell; the Pi's journal can.
- *The second return*: `session up session=2 attempts=8` 0.2 s after the
  link, `online` and nine configs.
- The will and Home Assistant's "unavailable" are not in the board's
  log: the broker's and Home Assistant's to show.

**Sixteen days unattended, 2026-10-24 to 11-08** (the card's `log/`, with
the hourly lines from 10-22):
- *Published*: 25,188 state messages and 20,220 heartbeats in 378 hours --
  66.6 states an hour, about 1,600 a day, ADR 0030's replay (1,554-1,597);
  837 discovery messages; refused 0.
- *Sessions*: 13 lost, every one `why=dropped` with the Wi-Fi up, each
  back within 0.5-68 s. Seven of them in 11 minutes on 10-26
  (13:53-14:05Z), the broker closing each new session within seconds
  (`the broker closed it, or the keepalive`); that once the bar said `no
  broker`, for 2.5 minutes. The other six, one at a time (`No PING_RESP`
  among them): the Pi Zero W's broker, by every sign -- its journal says.
- *Home Assistant's birth*: 0-13 a day (`home assistant started: discovery
  again`), each answered with nine configs in the session that was up.
  Home Assistant restarting, or its client reconnecting to the broker:
  Home Assistant's log says which.
- Still the owner's to see: Home Assistant's long-term statistics over
  these days (requirements 16's acceptance).

**Two months, 2026-10-22 to 12-18** (the card's `log/`, analysed locally):
19 sessions lost while the board ran, every one `why=dropped`, back after
5.6 s in the median; two were away for more than a minute, the longest 7.7
minutes. The Wi-Fi went only in the owner's test of 10-23. Over 44 whole
days 1,566 state messages a day (1,405-1,794) and 1,313 heartbeats.

## A change of screen as a full refresh (ADR 0034)

Built 2026-10-22,
verified on the host only: every change of screen -- a tap, and the
diagnostics screen's timeout -- is a full refresh, whatever the budget
and the panel's minimum interval; the diagnostics screen's title has no
link word. What to see:
- *Readability*: the new screen with no outline of the old one, by eye,
  both ways -- what the owner saw wrong with partial changes.
- *Latency*: `event_loop: screen changed ... latency_ms=... action=full
  partials=0`, the latency about 2,000 since ADR 0035 (the vendor's
  clear ~1.3 s and the draw from white ~0.6 s, both estimates, ~80 ms of
  rendering; 3,400 with EPDiy's clear and GC16), against 1,163-1,173 for
  a partial change; a tap during a full refresh handled after it.
- *Taps in a row*: home, diagnostics and home again within a few
  seconds -- each change full, none deferred (`deferred` would say the
  panel's interval held it), the budget at 0 after each.
- *BSEC*: a `BSEC called late` line at each change, as at every full
  refresh; whether IAQ's accuracy still reaches `high` on a day with a
  few visits to the diagnostics screen.
- *The title*: `Diagnostics` and `tap to return`, nothing between them;
  the MQTT line says `online` or `offline` as of the tap.

**Seen 2026-10-22**: with EPDiy's clear and GC16 (ELF `89905d8a5...`,
the owner's YAT log of 19:49 local) six changes of screen, every one
`action=full reason=request`, `latency_ms=3376` to `3411`, none deferred
though five came within the panel's minute of the last full refresh,
the budget at 0 after each; BSEC late 1.62-3.30 s at each. With the
vendor's full refresh (ADR 0035, the item "The vendor's full refresh")
1,842-1,901 ms. The title and the readability by eye: not reported yet.
**The diagnostics screen a developer's, 2026-10-23** (ADR 0038,
verified on the host): entering and returning home full, content redraws
partial without a count limit; up five minutes untouched; its network
lines live but for the signal. To see: `screen changed
screen=diagnostics by=tap ... action=full`; `screen changed screen=home ...
action=full`; `by=timeout` 300 s after the last touch; with the access
point switched off while it is up, a `decision action=partial
reason=status` within a sensor cycle of `adp_net: link lost`, none for
the attempts after it, one to three at the return; `sent` and `last`
following the session; content still redrawing partially beyond 40
refreshes during a visit extended by touches. **Owner confirmation,
2026-10-23**: the BSEC firmware works on the board after copying
`build-bsec/home_air_monitor.bin` to `C:\hac-flash`. No detailed log or
separate count of partial refreshes accompanied the confirmation.

**Closed 2026-12-23.** By the owner's eye, the same evening: no trace of the screen before it ("The
vendor's full refresh").

## The vendor's full refresh (ADR 0035)

Built 2026-10-22, verified on
the host only: `REFRESH_FULL` and `REFRESH_CLEAR` start with the
vendor's clear -- 4 cycles of 4 pushes towards black and 4 towards
white, rows driven 50 us (`BOARD_EPD_CLEAR_*`) -- and a full refresh then
draws with `MODE_EPDIY_WHITE_TO_GL16` instead of GC16. What to see:
- *The flashes*: eight quick ones, then the picture darkening in with
  no black phase -- as on the vendor's firmware the owner compared.
- *Timing*: `adp_display: panel cleared took_ms=` (ESTIMATE 1,280) and
  EPDiy's own timing line after it for the draw (ESTIMATE: the diff
  ~106 ms, then ~117 ms + 0.8 ms per non-white row, ~0.5 s for the home
  screen); the boot's first frame has both. Into
  `EPD_SIM_CLEAR_REFRESH_MS` and `EPD_SIM_FULL_DRAW_*`
  (`platform/host/epd_emulation.h`), or the calibration image's
  `clear`, `full_black`, `full_home`, `full_ramp`.
- *No trace*: after a change of screen, and after the twenty-first
  redraw's full refresh, no outline of what was there -- close up, and
  on the greys (the item "Residue that survives full refreshes").
- *No stripes in white*: the white columns beside text the same white
  as the rest (the item "Vertical stripes in white").
- *Greys, full against partial*: the footer's "updated HH:MM" after a
  full refresh and after a partial one that changed some of its digits
  -- the same grey in both, or two? Likewise a status word in grey
  (`warm`, `stale`) drawn by each. Two greys mean `MODE_GL16` after the
  same clear instead (ADR 0035, "Greys come by another path").
- *The slideshow*: `06_level_match` and the photographs, all full
  refreshes, against ADR 0013's judgement (the item "How light each grey
  level really is").
- *BSEC*: a late call at each full refresh as before, shorter by about
  1.5 s.

**Timed 2026-10-22** (ELF `6c4244ce7...`, the BSEC image, the owner's YAT
logs of 20:19 and 22:20 local, two hours): 24 clears, `took_ms=`
1,213-1,220 (1,214 the median, estimated 1,280 -- now the simulator's);
EPDiy's draw after them `draw: 432-456ms` with `diff: 107-120ms` (the
model's 448 for the diagnostics screen and 455 for the home screen); 22
changes of screen, `latency_ms=1842` to `1901`; the twentieth partial's
next redraw full as before (`forced_full=true`, 21:50). BSEC late at a
change of screen 0.24-1.73 s. No error or warning line besides those.
Still to report, by eye: the flashes, any trace, the stripes, the greys.
**By eye, the owner, the same evening**: no trace after a full refresh;
but after a partial one, lighter patches in static greys it had not
redrawn -- the rules beside a changed digit, the footer's "updated". GL16
re-drives an unchanged grey in every row and column it touches
(L -> L: towards black and back), and `WHITE_TO_GL16`'s greys were darker
than GL16's. Changed: GL16 after the vendor's clear (ADR 0035, amendment)
-- the draw ~900 ms, a full refresh ~2.2 s. To see on the next image: the
same patches gone; no stripes in white; a change of screen ~2,300 ms.
**Better, not cured** (the owner): still lighter patches. Changed again
(ADR 0035, second amendment): partial refreshes through white -- a
changed pixel whitened and darkened as the full refresh darkens it, an
unchanged one not driven at all -- and the full refresh the vendor's clear
and `WHITE_TO_GL16` again. To see: `adp_display: partial refreshes
through white, full ones darkened from white phases=30` at boot; no
patches in static greys after any partial refresh; a changed digit's old
strokes vanishing before the new ones appear; EPDiy's `draw:` for partial
refreshes as long as with GL16; and over a budget of twenty partials,
whether the greys they redrew drift, and whether close-up outlines
(ADR 0008's ghosting) come sooner than the 11th.
**Seen 2026-10-22 23:04 local** (ELF `216d55c04...`, five minutes;
against ELF `7c58fe323...`, GL16 after the clear, 22:49): the owner likes
it -- no serious artifact, only the expected trace around a black
element that went away, a digit. `phases=30` at boot; partial draws to
the millisecond GL16's (322 ms for 54 rows, 517 for 264, 567 for 381);
the full refresh's draw 432-456 ms (864-911 with GL16), a change of
screen 1,844-1,865 ms (2,277-2,309); the budget's full refresh after the
twentieth partial as before; nothing in the log but BSEC's late calls.
Still to see: a day of it -- greys a partial redraws often, the traces
around vanished digits against the budget of twenty, residue in greys.
**The owner, 2026-12-22**: with the budget of twenty, artifacts visible at
times and at other times not. The budget is 10 since (ADR 0019, amendment).
To see: whether they still show -- the time of day is enough, the card's
`decision ... partials=` gives the count -- and the full refreshes a day
against 21 in the mean before (an ESTIMATE of about 40).
**The budget of 10 on the board, the same evening** (ELF `7250da59b...`, the
owner's YAT log of 19:01 local, 3.2 hours from the boot, the home screen
only): 102 redraws, nine of them full for the budget, each the eleventh
since the last full one, none past the budget. Eight of the nine came in
the first 40 minutes, the room being aired by the readings (CO2 from 1,681
to 482 ppm); the ninth 1.8 hours after the eighth. One of them made a BSEC
call late, by 1,840 ms; none of the 92 partial ones did, 27 of which had
waited for a sensor (ADR 0043). Not seen: the glass by eye, a day.

## The card as a USB disk on the board (ADR 0036)

Built 2026-10-22,
verified on the host only (`docs/adr/0036-the-card-as-a-usb-disk.md`):
`usb_disk` at the console, or the button (IO21) held for two seconds,
lends the card to the PC -- the PHY taken from USB-Serial-JTAG for
TinyUSB's mass storage -- until the disk is ejected; then the PHY goes
back and the card is mounted again, without a reset. Nothing of the
switch has run on this board: that the PHY moves between the two
controllers at all, and back, is read in ESP-IDF 5.5's source. What each
check is to show, and the lines that show it (the session's own lines
reach the card's `log/` after it, not the terminal):
- *The switch*: `usb_disk` with a card in: `USB_DISK lent: in 300 ms
  this port goes`, COM17 gone, a removable disk "Home Air Monitor card"
  with the card's files in Explorer, and Windows' device manager naming
  it USB mass storage, VID 0x303A, PID 0x4002, serial the MAC. With no
  card: `USB_DISK refused`, nothing switched.
- *The way back*: Explorer's "Eject": the disk goes, COM17 comes back
  (the same number, by the serial), and `sd` shows the card mounted and
  `USB_DISK last of 1: ended ejected`; the card's log has `lending the
  card to USB`, `usb disk started`, `the card is back from USB
  why=ejected ...`, `card mounted`; `rec` shows new files, the day's
  next `_N`.
- *The other endings*: the button pressed (`why=button`); the cable
  pulled with the battery in (`why=host_gone`, about 3 s after);
  "Safely Remove Hardware" in the tray -- whether Windows sends the
  eject or only suspends the device (`why=ejected`, or `suspended` 10 s
  after); the PC put to sleep (`suspended`); a charger instead of a PC
  (`why=no_host` after 30 s). Each followed by the card mounted.
- *Throughput*: a 100 MB file copied each way, timed on the PC, beside
  `read_kb=`, `written_kb=`, `slowest_read_us=`, `slowest_write_us=` in
  the `back from USB` line. Full speed's ceiling is about 1 MB/s; a lot
  less says the 4 KB buffer (`USB_DISK_MSC_BUFFER_BYTES`) or the SD
  clock is the limit.
- *Nothing else held up*: through a session the sensors' `sample`
  lines, the redraws and MQTT go on; `rows_dropped` grows by the
  session's rows and no more; the card's task's `stack low-water mark`
  (of 6,144) with TinyUSB's callbacks and the SD driver on it; no
  `BSEC called late` beyond the usual.
- *Twice in a boot*: a second `usb_disk` after the first came back --
  the second session takes the PHY from the USB-Serial-JTAG handle the
  first one made.
- *A reboot while lent*: `restart` cannot be typed then, so a panic or
  the watchdog is the case; read, not seen: the next boot's early lines
  do not reach COM17, which returns once the console starts. RST always
  gives USB-Serial-JTAG back.
- *The cost*: `free_internal=` in the `card mounted` line after a
  session against before (the build: +5,536 bytes of static internal
  RAM, TinyUSB's 4,947 of them).

**First run 2026-10-23** (ELF `26000f158...`, the BSEC image, the
owner's YAT log of 11:07 local, three sessions of 21-74 s): each
`usb_disk` answered, the card was lent (`state=lent`), and the next
thing on COM17 was a new boot, `rst:0x15 (USB_UART_CHIP_RESET)` and
`previous reset reason=usb rom_code=21` -- a reset the USB host asked
for through USB-Serial-JTAG's CDC line state, not a panic or a watchdog
(none in the log). Each following boot mounted the card at once, so the
host left the filesystem readable. **The terminal, not the mode**
(confirmed the same day: no reboot with YAT closed, below): the
session's end gives COM17 back, YAT reopens it by itself, and opening
the port resets the chip -- as it does after a power cut (open item "The
RTC on the board", phase 3e) and, by the same log, at YAT's first open:
the file begins at the board's 3.9 s. The S3's USB-Serial-JTAG has no
bit to refuse that reset (ESP-IDF 5.5's `usb_serial_jtag_reg.h` for the
S3 has none; the C61's and later chips' `USB_UART_CHIP_RST_DIS` is
absent), and refusing it would cost esptool's reset anyway. Two of the
three resets were followed by a brownout at `PWR_EN`'s rise (open item
"A reboot loop when the switched 3V3 comes up"). So: close YAT, or turn
its automatic reopen off, before a session -- or accept a reboot after
it. Also seen: two
`sdspi_transaction: cmd=52 ... cmd=5, R1 response: command not
supported` lines at every lend -- `sdmmc_card_init()` probing for SDIO,
harmless.
**The card's log of the same morning** (`log/2026-10-23.log`, copied off
by the owner): the YAT sessions left nothing of themselves on the card --
their lines were in the ring, which a reset loses, and the `lending` line
comes after the files close -- and the boots after them read `previous
reset reason=BROWNOUT` three times (YAT's first open at 08:07:40Z, and
after the first two sessions) and `usb` once: a host reset, then a
brownout at `PWR_EN`'s rise in the boot it started, as before. One boot,
after a `usb` reset with no brownout, found the GT911 at `0x14` -- the
latch again (open item "The touch panel on the board"), taken as
designed. **Then a session with YAT closed, entered and ended by the
button** (08:16:09Z-08:16:17Z): `lending the card to USB ... by=button`,
`usb disk started ... status=0` 180 ms later, the PC configured the disk
once and read 2,832 KB -- Explorer opening it; no write -- `the card is
back from USB why=button lasted_ms=7232 io_errors=0 refused=0
slowest_read_us=94637`, `card mounted` 100 ms later, the day's sixth
files, **no reboot**; the log runs on as before. So both of the button's
uses work, the PHY goes to USB-OTG and back without a reset, and the
card mounts after the host. In passing: `free_internal=43715` at that
mount against 43,987 with the MQTT session up before it (one session,
no leak to speak of); the card's task's low-water mark 2,464 bytes free
of 6,144 with TinyUSB on it; temperature redraws for half a minute after
it, the BME680 at up to 28 C -- the hand at the button, beside the
sensor. Still to see: the eject (`why=ejected`), "Safely Remove
Hardware", the PC asleep, a charger (`no_host`), a cable pulled on the
battery (`host_gone`), writes and throughput, a second session in a
boot, `sd`'s `USB_DISK` line.

## Firmware update screen and touch lock (ADR 0039)

Added 2026-10-23,
verified on the host and built with BSEC. After installing this version,
copy an image to the card again: the first installation still runs the
old updater. Expect `Firmware update`, checking, writing with a byte
progress bar, verification, preparation and restart. Touch during the
update must neither change screens nor replay later. A rejected image
shows `Image rejected`, then goes home by tap or after ten seconds.
(A display failure aborted the update until 2026-12-23; since ADR 0045
it goes on without the screen.) Measure the new update duration: it includes display work
that the earlier 19.4 s did not. **Owner confirmation, 2026-10-23**:
the update screen and touch lock work with build `b358b13`. No detailed
log or elapsed time accompanied the confirmation; the duration and
individual failure paths remain to check.
**The duration, 2026-11-08** (`b358b13` installing a 1,454,208-byte image,
the owner's YAT log of 09:56): `took_ms=36884` from `installing` to
`restarting into it`, against 19.4 s before the screen existed -- the
progress redrawn partially every 3 s or so meanwhile, each 290-420 ms of
EPDiy, the flash waiting for each acknowledgement.
**A refused image, 2026-12-23** (`6056317` and a copy cut short, twice:
"Firmware from the card on the board" below): the result was drawn
half a second after the refusal. A tap took the first one home in 1.9 s; the
second went home by itself ten seconds after it. Each update took 13 partial
refreshes, three past the budget of 10, and the return home was a full one. By
the owner's eye the message looked right.

## Firmware from the card on the board (ADR 0037)

Built 2026-10-23,
verified on the host only (`docs/adr/0037-firmware-from-the-card.md`):
`home_air_monitor.bin` in the card's root is installed into the other OTA
slot at the next mount, deleted, and booted; the new image confirms itself
at its first frame, or the bootloader -- new, with rollback -- returns to
the old one. **Needs the new bootloader once**: the usual esptool command,
bootloader at 0x0 and `ota_data_initial.bin` at 0xf000 included. What each
check is to show, and the lines that show it:
- *The bootloader*: after the esptool flash, `fw` says `FW running ota_0
  ...: home_air_monitor <version> ..., flashed` and the boot log
  `fw_update: running partition=ota_0 state=flashed`. (**Corrected
  2026-10-23**: `valid`, below.)
- *An update through the USB disk*: copy a build's `home_air_monitor.bin`
  to the disk's root, eject. Then, in the card's `log/`: `firmware on the
  card: installing version=... from_version=... bytes=... slot=ota_1`,
  `firmware from the card installed: restarting into it ... took_ms=`
  (an ESTIMATE of 5-10 s); the panel's boot; `fw_update: running
  partition=ota_1 state=pending_verify`, about four seconds later `the
  update confirmed: it reached its first frame`; `fw` says `valid`; the
  file is gone from the card. The version in Home Assistant's device
  page follows.
- *Back again*: the older image copied the same way installs into
  `ota_0` -- no version check, by design.
- *Refusals*: the slideshow's image (another project), a bootloader or any
  other file under that name, an empty file: `firmware on the card
  refused: renamed .rejected verdict=project` (`not_an_image`, `empty`),
  the file now `home_air_monitor.bin.rejected`, nothing installed. A copy
  cut short (the cable pulled mid-copy): `verdict=invalid step=end`.
- *A rollback*: hard to provoke on purpose -- an image that panics before
  its first frame, or RST held during the first boot of an update. The
  boot after: `the other slot holds an update that did not start: rolled
  back`, and `fw` says so.
- *The update's cost to the rest*: `took_ms=`, a `BSEC called late` at
  it, whether a panel refresh under way showed a glitch, the card task's
  `stack low-water mark`.
- *esptool after an update*: the usual command, `ota_data_initial.bin`
  included, boots what it wrote (`fw`: `running ota_0 ... flashed`);
  without it, the board would stay on `ota_1`.

**On the board, 2026-10-23** (an image of `e44fbfc`, BSEC, flashed with
the new bootloader; from the card's `log/`, 10:39-11:16Z):
- *The bootloader*: the first boot read `running partition=ota_0
  state=valid`, not `flashed`. With rollback on and no factory slot,
  ESP-IDF's bootloader writes an `otadata` entry for `ota_0` itself when
  it finds `otadata` empty (`bootloader_utility.c`, "No factory image,
  trying OTA 0"), so an image from esptool reads `valid`; `flashed` is
  left for an `otadata` that cannot be read. The comments say so now.
- *An update through the USB disk*: the disk lent from the console at
  11:01:25Z, 1,443 KB written to it, back at 11:02:26 (`why=suspended`,
  Windows' eject), mounted, and in the same second `firmware on the card:
  installing version=e44fbfc from_version=e44fbfc bytes=1450048
  slot=ota_1` -- the same image again, installed as designed. `installed:
  restarting into it ... took_ms=19364`: **19.4 s**, against the ESTIMATE
  of 5-10 s; ESP-IDF's two verifications of the slot (`esp_ota_end()`,
  then `esp_ota_set_boot_partition()`, each an `esp_image` segment list)
  took 0.4 s of it, and the log does not say how the rest divides between
  the card's read, the erase and the write. The restart a software reset
  (`reason=software`), no brownout; `running partition=ota_1
  state=pending_verify`, and at 3.7 s of uptime `the update confirmed: it
  reached its first frame partition=ota_1`. The file was gone: the next
  mounts found nothing to install. Wi-Fi joined at its first attempt
  after it, where every esptool or USB reset that morning cost two refused
  attempts and 15 s -- the software reset's shutdown leaves the access
  point nothing stale.
- *The update's cost to the rest*: two taps during it changed the screen,
  each full refresh with **2.7-2.8 s of clear** (1.21 s otherwise) and a
  diff of 270-320 ms (107) -- the flash's erases and writes stalling the
  caches the clear's loop and EPDiy run from -- 3.7-3.9 s to the glass,
  and BSEC late by 3.4-3.8 s. The glass by eye: not reported.
- *A refusal*: the slideshow's image (`hac_slideshow`, `c5c41db-dirty`,
  1,574,880 bytes) under the name: `firmware on the card refused: renamed
  .rejected ... verdict=project step=judge took_ms=29`; the next mount
  found nothing to try.
- **The card's task's stack at 1,304 bytes free** of 6,144 right after
  that refusal, its lowest yet (2,048 when a card was pulled,
  2026-10-22): the open, the header's read, the rename through FatFs with
  long names, and a log line of fourteen fields through the tee's
  `vsnprintf`. The install's own low-water mark is not in the log -- the
  restart comes before the next report. Enough today, with little margin:
  the stack to 8 KB, or the update's log lines split, before anything
  else lands on that task.

**A rollback, 2026-11-08** (the owner's YAT log of 09:56, `b358b13`
installing the first battery-gauge image, ELF `641fd03df...`, twice): the
new image booted in `ota_0` as `pending_verify` and overflowed app_main's
stack inside EPDiy's init (`***ERROR*** A stack overflow in task main`,
open item "The battery gauge on the board"); the bootloader started
`ota_1` at the reset after the panic, which logged `the other slot holds
an update that did not start: rolled back partition=ota_0 ...
state=aborted`, and ran as before. Twice the same: the log begins after
the first attempt's rollback. As designed, and the owner saw only the old
image.
**An install of 2026-12-22** (ELF `c29e3aaf6...`, installed by the
image before it, ELF `3beecb2f4...`; the owner's YAT log of 15:09 local):
- It took 34.2 s. The same day's three installs took 29.9-32.4 s.
- The update screen redrew partially every 3 s with the rail down
  between flushes; none of those rises reset the chip.
- One sensor failure, a first: `source failed source=bme68x_bsec
  step=start status=timeout`, 3.3 s before the end. The reading, not
  proven: the flash's erases stall the I2C driver's interrupt. The
  source read again at its next step, 3.3 s later.
- One BSEC call 1 ms over its tolerance (188 ms against 187).
- The new image booted and confirmed itself at its first frame.

**Two installs of 2026-12-23** (ELF `1e32848a7...`, version `6056317`; the
card's log and the owner's YAT log of 13:57 local):
- The image before it installed it. Then it installed itself again, the first
  run of `fw_update.c` in steps (branch `cleanup`): `took_ms=35045`, against
  31,694-37,164 in the day's five installs by the code before it.
- Each time it booted from the other slot as `pending_verify`, confirmed
  itself at its first frame, 3.6 s after the reset, and found nothing more to
  install.
- During the second, BSEC was called late three times, by 589 ms at most. No
  sensor failure.
- *Internal RAM* got down to 22,627 bytes free in the first and 29,511 in the
  second, before the MQTT session: the least of that day ("The memory budget,
  phase by phase").
- `fw`, two boots later: `running ota_1` and `other ota_0`, both with `6056317`
  and `valid`.

**A copy cut short, 2026-12-23** (the first 1,000,000 of the 1,461,584 bytes
of `6056317`'s own image, put on the card twice; the card's log and the
owner's YAT log of 15:22 local):
- Refused both times once it was written, by ESP-IDF's verification:
  `Checksum failed`, then `firmware on the card refused: renamed .rejected ...
  verdict=invalid step=end err=5379`, `took_ms=28635` and `28596`. The slot
  held this same image whole from an install before, so by ESP-IDF's code no
  more than the rest of one 4 KB sector was wrong in it.
- The board ran on from `ota_1`, without a reset. The file read back from the
  card is `home_air_monitor.bin.rejected`, its bytes unchanged.
- `fw` says `running ota_1 ... valid` and `last from the card: refused
  (invalid) at step "end" err=5379`. Of the other slot it says `6056317 ...
  flashed`: `esp_ota_begin()` erases that slot's `otadata` entry, and the
  description at the image's start is whole. The image is not: after a refusal
  at this step the board has one good image until the next install.
- *The card's task's stack*: 2,216 bytes free after it, the write, the
  verification and the rename included. An install goes one step further,
  `esp_ota_set_boot_partition()`, which verifies the slot again. The 1,304 of
  2026-10-23 were left by a refusal at the step `judge`, in the code before
  its steps; that one has not been repeated.
- BSEC was called late four times in the first and twice in the second, by 880
  ms at most, at the full refresh back to the home screen. No sensor failure.

Still to see: an older image back into the other slot; the version in Home
Assistant after an update.

## Touch, RTC and battery on the diagnostics screen (ADR 0041)

Built
2026-11-08, verified on the host only: under the two sensor sources, a
`touch` and an `rtc` line in their columns, and the battery at the last
line's left; the clock moved to the title's middle. What to see:
- *A normal boot*: `touch running failures 0 at 0x5D` (or `at 0x14`, the
  latch's other address), `rtc running failures 0 drift -` until the
  second hourly sync, then about `drift -20.8 ppm`; `Battery N % NNNN mV`
  on a cell, `Battery n/a NNNN mV` on USB alone (about 4,600, the open
  item "The battery gauge on the board").
- *`touch_sleep`* at the console: the line says `asleep` (grey) at the
  next redraw; `touch_wake`: `running`.
- *`rtc_stop`*: `rtc no time` in black; the network's next write, or
  `time_set`, brings `running` back.
- *A boot after a power cut long enough for the RTC to lose its time*: `rtc
  no time` until SNTP writes it -- and, if it lost minutes with VL clear as
  on 2026-10-28, `running` with nothing wrong on the screen: only the
  network's comparison in the log says so.
- *The redraws* (ADR 0038's amendment): one for each change of the
  millivolts -- every 12 s or so on a cell -- and of the signal, every
  10 s or so; one for a percentage step, a device's change, the drift's
  hourly update; each partial, at once, within a second of the change
  (`decision action=partial reason=status` lines, a second or less after
  the cause). How many a five-minute visit makes, and how many late BSEC
  calls with them (`BSEC called late` while the screen is up).
- *The event loop's stack* (`event_loop: stack low-water mark`) against
  3,316 bytes free, now with the devices' facts built on it.

**First run 2026-11-09** (ELF `b07c2bef5...`, the BSEC image with ADR 0038's
amendment, installed from the card over `da378821b...` in 36.9 s and
confirmed at its first frame; the owner's YAT log of 00:09, one visit of 80
s, 3 minutes after boot in all):
- *Entering*: full, `latency_ms=1910`; home again by tap, full, 1,880.
- *Live*: 18 partial redraws in the 80 s, 0.3 to 9.6 s apart, each 272-323
  ms of EPDiy, `reason=status`, every one within the second the loop looks
  at it. By their rectangles: the signal's digits on the Wi-Fi line (7),
  `sent` on the MQTT line, the millivolts on the last line -- 4,232 mV,
  USB and the cell both connected -- the clock's source in the title when
  SNTP answered at 13.4 s, and once 690 x 281 px across the readings' and
  the network's lines at 62.7 s. More than the 5-10 s estimated, in the
  boot's first minutes: the state messages go out often then.
- *BSEC*: no late call during the visit; 1,775 ms at the full refresh
  home, 567 ms at the first boot's first frame, as before.
- *The event loop's stack*: 3,292 bytes free.
- The touch controller at `0x14` again in the second boot (`gt911: found
  address=20`), the latch. The lines by eye: not reported.

## USB sensed and the rail down (phase 5a)

Built 2026-12-22, verified on
the host (`docs/adr/0043-usb-sensed-and-the-rail-down-when-idle.md`):
`port_power` over G1 and the cell's divider, "USB" in the bar on USB, the
switched rail down between flushes on this unit (`BOARD_SENSORS_ON_VDD3V3`),
CLKOUT off at boot; the firmware, its BSEC variant, the probe image and the
test app build. What to see:
- *A boot on USB*: `adp_power: power port ready ... source=usb`, `main: rtc
  clkout off status=0`, `adp_display: the switched rail down between flushes
  from the next one`; the bar says "USB"; after the first frame the blue LED
  goes out and lights again only while the panel is driven.
- *USB pulled with a cell connected*: `battery: power source from=usb
  to=battery` at once, a redraw with "Battery N %"; plugged back, the same
  the other way.
- *A day on USB with the card*: the `adp_display: rail down between flushes
  rises=` lines (the first and every hundredth), the day's count about the
  day's redraws; no `previous reset reason=BROWNOUT`, no interrupt watchdog;
  a partial refresh's draw as before, its rectangle no different.
- *The heat*: the BME68x's and the SCD41's temperature against a reference
  beside the board, a day before and a day after (requirements 12): the rail
  was about 0.2 W of the 0.67 W the board took from USB.
- *The glass*: no change in the greys or the ghosting from powering the
  panel's supply down between drives -- by eye, close up.
- *The test app*: `contract port_power adp_power+G1+GPIO14` lines, all PASS,
  the supply's changes not exercised, and the printed `source=usb
  battery_mv=` about 4,220.

**First run 2026-12-22** (ELF `d099f5fb3...`, the BSEC image, version
`91293a2-dirty`, installed from the card at 10:24Z; the card's `log/` to
11:08Z and a PPK2 recording of one boot on the SINC cell, 11.6 min at 100
kHz, analysed locally, never committed):
- *The boots*: five, all clean. `source=usb` on USB, `source=battery` at the
  three power-ons on the cell, each `power source from=unknown to=...`;
  `rtc clkout off status=0` and `the switched rail down between flushes`
  every time. No brownout, no watchdog; no `i2c.master` line but the
  software reset's, the SCD41 still measuring, as always.
- **Every rise clean**: in the recorded boot 27 flushes after the first
  frame, 4 of them full refreshes, each with the rail's rise at the cell --
  a peak of 742-831 mA, then about 4.8 mC above the current before it within
  50 ms (2.9-7.9; the third probe run's 5.2) -- matched one to one with the
  log's flushes. EPDiy's draw times as before.
- **The usual firmware now 78.5 mA on the cell** (from 100 s after the
  power-on, taps included 79.9), against 133.8 before the rail came down
  (the probe's first run): 55 mA, 41 %, about 32 hours on 2,500 mAh against
  18.7. The floor between events about 56 mA -- the CPU awake, Wi-Fi's modem
  sleep, the touch controller -- with the SCD41's measurement every 5 s
  (about 45 mA above it for 1.2 s) and BSEC's heater on top. A redraw costs
  the rise and the rail's 58-64 mA for as long as the panel is driven: a
  partial some 50-70 mC above the floor, read crudely through the sensors'
  bursts that coincide with it.
- *The gauge on the cell*: 80 % (4,018-4,024 mV) at each power-on, under the
  boot's load, then 83 % (4,050-4,060); single bursts 3,954-4,074 mV, the
  low ones during a flush or the SCD41's burst, and the cell behind the
  PPK2's shunt. The median keeps the bar within its 5 points.
- *The RTC across two short cuts* (2.5 min and about a minute, CLKOUT off):
  `rtc_minus_sntp_ms=-502` and `-500` after landings of about -490, so
  nothing lost beyond the drift.
- *BSEC*: late at each full refresh as before, and once at a partial by 3
  ms (190 against 187): the rail's 50 ms is on the event loop's task too.
  The day's count is what says whether that matters.
- *The test app* (ELF `36f596b6be47`, the owner's YAT log the same day): `12
  Tests 0 Failures 0 Ignored`; every `contract port_power adp_power+G1+GPIO14`
  line PASS, the supply's two changes not exercised, `source=usb
  battery_mv=4226 status=0`. The other suites as before; the first join of
  `port_net`'s case refused once (`auth_fail`) and failed once, the access
  point still holding the association the firmware had before esptool's
  reset, as on 2026-10-21.

**USB pulled and plugged while running, the same day** (the same image,
reflashed by esptool after the test app; the card's `log/` of 11:28-11:32Z,
a cell connected): eight changes, `battery: power source from=... to=...`
each, the board riding through every one on the cell -- no reset. On the
diagnostics screen each change redrew at once; on the home screen within
2.2-4.5 s, held by the one redraw per sensor cycle. **One fault, fixed**:
after an unplug the bar showed `Battery 100 %` and stepped down a minute
later (`reason=battery`, 100 to about 86 %), because the gauge's median
still held the bursts read on USB, the charger's float. Since then a change
of source starts the gauge over and reads the cell in the same step
(`core/app/power_status.c`, a test). **Seen on the board the same day**
(ELF `3beecb2f4...`, version `30c6506-dirty`, installed from the card,
11:50-11:53Z): an unplug on the home screen redrew 2.7 s later, the
minute's sample right after it `median_mv=4044 burst_mv=4044 percent=82`
-- the median from the cell alone -- and no `reason=battery` step
followed; eleven more changes on the diagnostics screen, each redrawn at
once, no reset.
- *The glass*, by eye (the owner): looks good, no change of note.
- **The rail holds the event loop about 60 ms longer per redraw**: from the
  decision to the flush's start 140 ms (median of 86 partials) against 80
  before this image (207), the 50 ms settle and a tick on the loop's task. A
  BSEC call due in that window comes late: 7 of about 20 partials in three
  minutes on the diagnostics screen, where the visit of 2026-11-09 had 18
  partials and none. The settle could overlap the ~80 ms of rendering
  instead -- the rail raised when the redraw is decided. The fix's run
  showed the pattern once more: 8 late calls in two minutes of diagnostics
  redraws, `late_ms=440` three times, a redraw decided just before BSEC's
  call holding it for the whole redraw. **Built the same day** (ADR 0043,
  amendment; ELF `c29e3aaf6...`): the rail rises at the decision, the pump
  waits only `BOARD_SWITCHED_3V3_INRUSH_MS` (15 ms) and the rest of the
  settling passes while the frame renders. To see: from `decision` to
  `flush`, about 95 ms against 140; `rail down between flushes rises=`
  still one per flush; fewer late calls during a visit to the diagnostics
  screen.
- **The early rise, seen on the board the same day.** ELF `c29e3aaf6...`,
  installed from the card by the image before it; the owner's YAT log of
  15:09 local, 15 minutes from the boot, all on the home screen.
  - From the decision to the flush: 100 ms in all 16 partials (the
    console stamps in 10 ms ticks). Against 138 ms before this change
    and 81 ms before phase 5a.
  - The 15 ms wait takes two ticks, so the rail now costs about 20 ms a
    redraw. The settle on the flush cost about 58.
  - The first rise was logged 20 ms after the decision.
  - No reset.
  - No late BSEC call, but nothing visited the diagnostics screen, so
    this says nothing about late calls.
- **Where a redraw's late BSEC calls come from.** Counted in the gauge
  fix's card log: 40 late calls, 2026-12-21 22Z to 12-22 11:53Z.
  - 10 came from partial redraws decided 1-34 ms before BSEC's call was
    due. Every `late_ms=440` is among them.
  - The reading, from the code, not proven: the event loop turns its
    wait into ticks rounded down (`pdMS_TO_TICKS()`). A wait of N ticks
    ends at the N-th tick boundary, so the loop can wake up to about a
    tick before the sensors' deadline. The poll then finds nothing due,
    a redraw is due, and BSEC's call waits for the whole redraw.
  - 14 came from partials decided 59-703 ms before the call, whose
    redraw lasted past it.
  - 16 came from full refreshes, 15 of them changes of screen.
  - So the early rise makes such a call late by some 40 ms less, and puts
    none back on time.
- **A partial redraw now waits for a due sensor.** Built the same day at
  the owner's request (ADR 0043, second amendment; ELF `37043b951...`),
  verified on the host only. It waits while a sensor is due within 500
  ms, and 500 ms in all; full refreshes and taps do not wait. 21 of the
  24 cases above fall inside that. To see, from the card's `log/` after
  two or three visits to the diagnostics screen and a day on USB:
  - `held_ms=` on the `decision` lines, 500 at most plus the
    sensor's own poll, some tens of ms.
  - `BSEC called late` after a partial redraw almost gone, against 24 in
    that log; those after full refreshes as before.
  - The screen no slower by eye; a tap as quick as before.
  - No reset, and no new `source failed`.
- **The wait, seen on the board the same day.** ELF `37043b951...`,
  installed from the card in 31.7 s; the owner's YAT log of 15:35 local,
  3.3 hours of one boot on USB, three visits to the diagnostics screen.
  - No BSEC call made late by a partial redraw: 0 of 191, 80 of them on
    the diagnostics screen. The log of ELF `3beecb2f4...` and the boots
    before it had 22 of 330, 11 of its 59 on the diagnostics screen.
  - 38 of the 191 waited: `held_ms=` 21-520, 275 the median, 48 ms on
    average over all 191. No full refresh waited.
  - Three late calls, 1,390-1,870 ms, each a full refresh to the
    diagnostics screen. The five full refreshes the budget brought made
    none: they follow a reading just taken, BSEC's next 3 s away.
  - From the decision to the flush 100 ms, as before; a tap 1,879-1,928
    ms to the glass (1,842-1,910 before).
  - 203 flushes, the rail's rises one to one with them; no reset, no
    `source failed`, no lost session, 5,752 rows recorded and none
    dropped, the RTC's drift -19.5 to -20.6 ppm.
  - That image still had the budget of 20: five full refreshes for it on
    the home screen, 7 to 95 minutes apart, which stood after eleven
    partials or more for 54 % of the time. The same redraws counted with
    10 make nine, and never eleven. A lively evening -- the room aired
    twice, IAQ up to 200 -- so no figure for a day.
  - Not seen: the screen by eye; a day.
- *The RTC*: 11.6 s lost beyond its drift between the landing at 10:43Z and
  the comparison at 11:30Z (`rtc_minus_sntp_ms=-12177`). Between them: the
  test app run by esptool -- its `port_i2c` contract leaves the RTC holding
  SDA mid-read until `recover()` -- and a power cut of unknown length before
  the power-on at 11:28:45. Which of the two is not told apart: a PCF8563
  holds its time counter while an access is open (to check in the BM8563's
  datasheet); the cuts of 2026-10-22 and 10-28 lost time without any test
  app. The firmware logs the next comparison after either by itself.
- *Not yet seen*: a day on USB; the heat -- the room warmed 2.3 C over the
  morning, so the sensors' temperatures say nothing without a reference.

## How a redraw ends (ADR 0044)

Built 2026-12-22, verified on the host
(`docs/adr/0044-how-a-redraw-ends.md`), where the event loop itself now
runs in a test. The card's logs of 2026-10-16 to 12-22 hold 26,913 redraw
decisions and neither of the cases it changes, so an ordinary day should
look as before. What to see:
- *A boot*: `event_loop: first frame over now_ms=... shown=true`, then
  `adp_net: asked up` as before. After an update from the card, `fw_update:
  the update confirmed: it reached its first frame` just before it.
- *A redraw that draws the same picture*: after its `decision
  action=partial`, one `redraw skipped: the glass shows this frame
  already`, and not a second for the same change.
- *A failed flush*, if one ever comes: `event_loop: flush failed`, a second
  later `decision action=full reason=request`, and the right picture on the
  glass. If it is the first frame that fails, `shown=false`, and an update
  is confirmed only at the attempt that succeeds.

**First run 2026-12-22** (ELF `c3aa1b648...`, the BSEC image, installed from
the card in 31.2 s; the owner's YAT log of 22:14 local, which ends 72 s
after the boot):
- *The update*: `pending_verify` at the boot, then, in this order, `the
  update confirmed: it reached its first frame`, `first frame over
  now_ms=2785 shown=true` and `adp_net: asked up`. The confirmation writes
  the flash before the `first frame over` line now, which puts that line
  some 50 ms later than on the image before (2,731); the radio starts when
  it did.
- *As before*: eight redraws, 100 ms from the decision to the flush, EPDiy's
  draw times the same; free internal RAM within 16 bytes of the image
  before, the event loop's stack within 8. No reset, no BSEC call late after
  the boot.
- *Not seen*: the other two endings -- no `redraw skipped`, no `flush
  failed` -- and an ordinary day.

## The power probe on the board (ADR 0042)

Built 2026-11-29, verified on
the host only (the boot's decisions, `pcf8563_clkout()`); the probe image
(ELF `53abdfd4b...`), the usual firmware, its BSEC variant and the test app
build. The recording itself is the bench plan's ("The recording"). What the
log and the trace are to show beyond the figures:
- *The boot's decision*: `probe: power probe: boot mode=baseline` at the
  power-on, `mode=program` after step 0's restart and after each wake
  (`woke_from=`), `mode=normal` after the run (`done=true`); `usb_sense`
  1 with G1 and USB, 0 without USB.
- *The rail by hand*: no brownout and no interrupt watchdog at any of step
  9's ten rises, nor at the rises before each step's title; the sensors
  answer after each (no `source failed` in step 2, `status=0` in step 7's
  measurements).
- *Deep sleep holds the register*: after each deep sleep, the panel still
  shows the step's title -- no stray drive, no grey wash -- and the trace's
  floor is steady through the 60 s; with the rail held up (step 11) the
  blue LED stays lit.
- *Automatic light sleep entered at all*: step 3's current well below step
  1's. If they are alike, something holds a power-management lock.
- *RST*: whether it counts as a power-on here (a new run) or not -- read in
  ESP-IDF, not seen.

**First run on the board, 2026-12-19** (ELF `53abdfd4b...`, the BSEC probe image
installed since 2026-12-12 or so; a SINC 18650 at 3.93-3.96 V through a PPK2 in
ampere mode, 100 kHz, the logic port's `VCC` from `VOUT`; two recordings, the
usual firmware for 11.5 min and the run for 30.8 min, with the card's `log/` and
`data/`, analysed locally, never committed). Every step ran, no fault, no reset
but the program's own.
- *The trap the first try fell into*: the run had already been made, unmeasured,
  on USB -- any power-on with the image installed starts it (`done=true` at the
  power-ons of 18:32Z and 18:40Z; the button, at the second, not held when read).
  The button held at a power-on started it at 18:55Z.
- *Markers*: D0-D3 as designed while `PWR_EN` is high. **While it is low they do
  not**: D0 reads low and D1 high for the whole window (steps 6, 10's second
  window, 12-14), D1's pulses lost in step 9. Those windows were cut by the log's
  `uptime_us` stamps instead (the PPK2's time = uptime + 313.726 s for the
  program's boot, the same for every window to 1 ms). Not explained.
- *The probe's own faults*: step 2 measured BSEC alone -- the manager's SCD41
  source was refused the address the probe's own source held (`step=claim
  status=busy`), so the SCD41's periodic cost is not in it; the single shots and
  forced measurements read about 10 ms early (`status=8`, not ready), though the
  current shows each measurement made; step 15 skipped, no card taken out. The
  logic port alone, after `PY2` was pulled: 0.2 uA.

| State (60 s unless said) | mA |
|---|---|
| The usual firmware, steady (from 60 s after power-on, 10.5 min) | 133.8 |
| 1 awake, radio off, rail up, sensors idle, touch awake | 107.6 |
| 2 as 1, BSEC LP every 3 s (no SCD41, above) | 109.3 |
| 3 as 1, automatic light sleep 80-160 MHz | 72.3 |
| 4 Wi-Fi associated: modem sleep / max modem sleep + light sleep | 118.2 / 79.1 |
| 5 an MQTT session, a state a minute (modem sleep) | 117.1 |
| 6 awake, rail down, bus released | 80.5 |
| 10 light sleep, rail up / rail down, touch asleep | 67.0 / **2.7** |
| 11 deep sleep, rail up | 65.5 |
| 12 / 13 deep sleep, rail down, touch asleep, CLKOUT on / off | 39.1 / 39.1 |
| 14 deep sleep as 13, touch awake | 44.0 |

| Action (above step 1) | Charge | Time |
|---|---|---|
| Full refresh, to black / to white | 70 / 49 mC | 2.18 / 1.55 s |
| Partial refresh (a number) | 12.2 mC | 0.40 s |
| SCD41 single shot | 65 mC (+13 mA) | 5.0 s |
| BME68x forced, 300 C / 100 ms | about 1 mC | 0.14 s |
| Card write: from cold / warm | 10.8 / 2.9 mC | 0.28 / 0.11 s |
| A report from cold: radio up, join, session, state, radio off | 325 mC | 6.9-7.0 s |
| A rail rise and 1 s up (above step 6) | 31 mC, peak 0.96 A | 1.05 s |

What the figures say, read together:
- **The rail costs about 64 mA**, measured directly with the CPU asleep (step 10:
  67.0 against 2.7). With the CPU awake, or in deep sleep, lowering it saves
  only 27 mA: **about 37 mA keeps flowing with the rail down** (steps 6 and 12
  against 10's second window). The reading: a pad of the S3 still driving a panel
  line high back-feeds the switched rail's domain -- light sleep's pad isolation
  is the one state that stops it -- and the panel's high-voltage supply, which
  is most of the 64 mA, runs from that. Not proven; a deep sleep with the panel's
  pins isolated (`rtc_gpio_isolate()`, the digital ones low) settles it, and with
  it the true deep-sleep floor, which this run did not measure.
- **The usual firmware's 133.8 mA, by parts**: the rail 64, the CPU awake 36, the
  touch controller awake 5, the floor 2.7, the SCD41's periodic measurement 13
  (one single shot's charge every 5 s), Wi-Fi in modem sleep 10.6, BSEC 1.7 --
  133 in all. About 18.7 hours on a 2,500 mAh cell.
- **Automatic light sleep works**: 35 mA off step 1, 39 off step 4's link.
- **A report from cold costs what staying associated costs in 48 s** (max modem
  sleep with light sleep, 6.8 mA): for any interval past a minute, join per
  report.
- **The touch controller awake costs 5.0 mA.** CLKOUT's cost is under what a 39
  mA floor resolves (0.04 mA).
- **Ten rail rises from the cell, peak 0.96 A, no brownout.**

**The second program, built 2026-12-19** (ADR 0042, amendment; ELF `173089cd9...`):
the floors -- what feeds the rail's domain with the rail down, window by window;
the SCD41's periodic cost; a battery wake's measurement; the light- and deep-sleep
floors with the panel's pins low; the card's idle current. Starts only at a
power-on without USB (`phase-5-bench-plan.md`, "The second recording").
**Run 2026-12-21** (ELF `173089cd9...`; the same cell and wiring as the first,
26.8 min at 100 kHz, the card's `log/`, analysed locally, never committed). The
boots are told apart by the ROM's print on D3 (UART0's TX): a power-on prints
3.9 ms then 17.8 ms, a software or brownout reset one 22.5 ms burst; nothing
shows while the rail is down, as with the other markers.

| State | mA |
|---|---|
| Awake, rail down, touch awake: as left / data bus low | 81.9 / 81.9 |
| ... CKV, STH and CKH low too / the markers low as well | **49.4** / 49.3 |
| Idle, rail up, touch asleep / the SCD41 periodic, every 5 s | 102.4 / 115.8 |
| Light sleep, rail down, the panel's pins low, CLKOUT on | 2.9-3.1 |
| Deep sleep, rail down, the panel's pins low and held, CLKOUT on, card in | **1.23** |
| ... CLKOUT off, card out | **1.04** |

- **The back-feed is the panel's gate clock, start pulse or pixel clock** (CKV,
  STH, CKH, driven low together): 32.5 mA, the same in eight repeats; the data
  bus and the markers feed nothing. With them low the rail costs 58 mA awake,
  64 in light sleep: the panel's high-voltage supply, which the back-feed kept
  running with the rail "down".
- **Deep sleep's floor is about 1.1 mA**, light sleep's 3 mA. CLKOUT and the
  card together 0.19 mA: step 6 (CLKOUT off, card in) was skipped by a fault,
  so the two are not told apart.
- **The SCD41's periodic measurement costs 13.4 mA**, as estimated.
- **A battery wake's measurement, the sensors on the rail: 464 mC** (5.77 s at
  80.5 mA, six repeats within 0.5 %), about 370 of it the rail.
- **Rail rises brown the board out once the rail's domain has really been
  down.** After a minute with the panel's pins low (no back-feed), 11 of 12
  rises reset the chip -- 4 brownouts and 7 power-on resets -- peaks 0.76-0.98
  A; with the back-feed (the survey's ten rises, step 3's short gaps), 1 of 15.
  The first run's "no brownout" held only because the back-feed kept the
  domain charged. The reading: Q4 joins a discharged rail and the panel supply's
  inputs straight to `VDD3V3`, which sags below the reset threshold; the bench
  adds the PPK2's burden, the fuse and the wiring to the cell's resistance.
  So a firmware that lowers the rail properly must raise it gently, or
  `VDD3V3` needs bulk capacitance -- the open item "A reboot loop when the
  switched 3V3 comes up" again, now with the mechanism in view. Every rise
  has the same shape at the cell: about 0.9 A for some 0.1 ms (75 uC above
  the current before it), then 0.4-0.5 A for about 10 ms, tailing off by 50
  ms -- 3.4 mC in all, 7.7 after a minute fully down. The resets come within
  a few milliseconds of the rise (the ROM prints 6 ms after it), so in the
  spike or the plateau's start, not later.
- **Why the run started over**: a power-on reset at the rail's rise after the
  card step's wake -- not a button. Every power-on without USB starts a run,
  and step 1 ends in a restart whose rail rise then reset the chip to a
  power-on every time: from 742 s to the end the board ran step 1 over and
  over, seven times. Step 4's second window (CLKOUT off) and step 6 never ran,
  each cut or skipped by a reset; step 2 ran once.
- A fault of the image found the same day: the last step's deep sleep woke into
  a record pointing at DONE, which the boot rule refused, so the wake would
  boot the usual firmware without saying "Done" or recording the run in NVS
  (here the power-on reset came first). Fixed in `probe_plan_boot()` (a record
  of DONE is valid, to say done), with a test. A probe that lowers the rail
  must also survive a power-on reset mid-run without starting over.

**The third program, built 2026-12-22** (ADR 0042, third amendment; ELF
`a08ada3bc...`): 30 rises counted by their outcome, plain and pre-charged
through CKV/STH/CKH for 20 and 300 ms; a measurement and the deep-sleep floor
with the sensors on `VDD3V3`, the SCD41 idle and powered down. A run now
survives a power-on reset, and a fault at the boot into a step runs it again.
**Run 2026-12-22** (that ELF; 20.2 min at 100 kHz, the card's `log/`, analysed
locally, never committed), after the owner's rework: two 100 uF/10 V
electrolytics across `C2` and the sensors' `V` moved to `VDD3V3` -- the probe read the bus high with the
rail down (`on_vdd3v3=true`). Every step ran, no fault, "Done".
- **30 rises, not one reset**, 10 in each variant -- against 11 resets in 12
  such rises before the rework. Peaks at the cell 808-825 mA plain, 5.2 mC
  above the floor within 50 ms (7.7 before); the two changes together, which
  the recording cannot tell apart. The boots' own rises -- a restart
  after 25 s down, two deep sleeps' wakes with the pins held low -- clean too.
- **The pre-charge gains nothing and costs much**: CKV, STH and CKH driven high
  draw 92-100 mA above the floor through three pads -- not the back-feed's 32.5
  mA, which EPDiy's own drive left -- and the rise's peak falls only to 697-710
  mA, its charge by 2-4 %. 1.7 mC for 20 ms, 27 mC for 300. Not to be used.
- **A battery wake's measurement with the rail down: 92.7 mC** (5.72 s at 16.2
  mA, three within 0.5 %), against 464 with the rail: the SCD41's own burst
  some 57 mC in its last 1.2 s, automatic light sleep's floor 5.9 mA between.
- **Deep sleep's floor 0.81 mA** with the sensors on `VDD3V3` and the SCD41
  idle, **0.68 mA** with it sent `power_down`: the SCD41 idles at 0.13 mA.
  Lower than the second run's 1.04 with the sensors unpowered -- their
  clamping of the bus's pull-ups gone (an inference). Woken at the next boot
  as designed (`scd41 woken`), found by the usual firmware after.
- Rail down, awake, the panel's pins low, touch asleep: 42.4 mA.
- One power-on before the recording started the run unmeasured; the next, at
  the recording's start, carried it on from NVS (`resumed=true`, one "reset
  between rises" counted), as designed.

**Closed 2026-12-23.** The three programs have run. Their figures are in `board_notes.md`, "What it
draws"; what they add up to, and the decisions taken on them, in `docs/phase-5-plan.md`.

**The fourth program, built and run 2026-12-24** (ADR 0053; commit `d2930af`, ELF `0cacd1a6e...`,
flashed over USB with its bootloader; a cell at 4.17 V, 170 s at 100 kHz, the card's `log/`, analysed
locally, never committed): what a wake from deep sleep costs. Both series ran whole, no fault, "Done".

| Twenty wakes of | Awake | Charge above the floor | The floor between them |
|---|---|---|---|
| nothing: back to sleep as `app_main()` begins | 111.5 ms | **4.68 mC**, all within 3 % | 0.388 mA |
| the bus, the RTC's time and a look at the SCD41 | 177.4 ms | **7.06 mC**, all within 2 % | 0.419 mA |

The charge is of the nineteen wakes of each series that go back to sleep.
- **A wake costs a tenth of what it did**: 44-47 mC and 0.8 s before (third run). The log has
  `boot_us=110369`, least 110,321 and most 110,443 of both series; 54 ms of it after the bootloader.
- **A look comes to 2.4 mC over the wake**, all twenty answered (`looks_ok=20`).
- **The floor is half of the third run's**, 0.39-0.42 against 0.81 mA, in what should be the same
  state. Likely 0.33 of it was the RTC's INT held low through its 10 kOhm: before that run the board's
  power went within seconds of an SNTP start, which is when the RTC's alarm is armed; the alarm goes off
  on the backup cell, and no boot of a probe's program lets it go (`net_time_init()` does). The log
  does not reach far enough to show it armed. This run had the same chance, and shows no step at the
  minute. The other 0.06-0.09 is not explained.
- **The chip's slow clock is 0.1 % fast** beside the PPK2's: 3.1074 s from wake to wake, where the chip
  counted at least 3.1104. Of BSEC's 300 s that is 0.3 s.
- The battery firmware's sleeps have the RTC's peripherals powered for the button (`ext0`), which this
  program's do not: their floor is still to measure.

## The reliability fixes on the board

Built 2026-12-22, branch
`reliability-fixes`, verified on the host: the reporter's backoff
(ADR 0030, the amendment of 2026-12-22), the RTC write's bounded spin (ADR
0023), the card task's requests and the log hook's installation (ADR 0024),
and log lines that say when they were cut. An ordinary day should look as
before. What to see:
- *A boot*: as before, the log on the card from its first line; no
  reset before `main:`'s first one.
- *MQTT*: one `reporter: session up` after the link, and after a loss
  of a session that had held a minute the next attempt at once, as
  before. After sessions that drop young, the gaps between `session
  lost` and the next `session up` grow: 5 s, 10 s, 20 s and on, to two
  minutes. 2026-10-26 (seven sessions in eleven minutes) was the last
  such stretch.
- *The hourly sync*: `rtc written ... rearms=0` and `rtc landed` within
  +-12 ms, as before.
- *A cut line*: the `port_log` contract's row of `x` at every boot,
  ending in `...`; no other expected.

**First run 2026-12-22** (ELF `61826ed57...`, the BSEC image, installed
from the card; the owner's YAT log of 23:44 local, which ends 125 s after
the boot):
- *The boot*: the update confirmed at its first frame, `shown=true`; the
  link up in 6.8 s at the first attempt, one session, `online` and nine
  configs; the contract's long row ends in `...`. No reset, no error but
  the SCD41's refusal after a software reset, as always.
- *The boot's sync*: `rtc written ... start_late_ms=1 stopped_ms=21
  rearms=0`; landed 493 ms behind with the datasheet's delay, 1,000 ms
  learned, as at every boot.
- *As before*: 100 ms from the decision to the flush, EPDiy's draw times,
  a change of screen 1,874-1,928 ms; free internal RAM within 16 bytes of
  the image before, the event loop's stack the same.
- *BSEC*: four late calls, three of them at changes of screen; the fourth
  by 200 ms against 187, after a partial redraw of 492 rows, 0.7 s,
  decided some 0.6 s before the call was due -- past the 500 ms a
  redraw waits (ADR 0043).

**The same boot for 80 minutes** (the owner's serial log to 01:02 local):
- *The hourly sync*, the first with the learned delay: `rtc written ...
  first_tick_ms=1000 start_late_ms=1 stopped_ms=30 rearms=0`, landed 1 ms
  behind (`residual_ms=-1`, +-2); `drift_ppm=-19.5` over the hour, within
  this unit's usual spread.
- *An hour of MQTT*: `state=70 heartbeats=52 discovery=9 sessions=1 lost=0
  refused=0`. 1,913 rows recorded, none dropped; the slowest flush 95 ms, the
  event loop's longest post 34 us.
- *The redraws*: 49, two of the full ones for the budget, 21 and 58 minutes
  after the boot. 100 ms from the decision to the flush. No BSEC call late
  after the first 98 s, the four above. No error, no warning, no reset.
- *Not seen*: a session dropping.

## A hung firmware restarts (ADR 0045)

Built 2026-12-23, verified on the
host (`docs/adr/0045-a-hung-firmware-restarts.md`), where the watchdog is a
stand-in. What to see:
- *An ordinary day*: `hang_watch: watching the event loop timeout_ms=30000
  esp_err=0` at every boot, and no `previous reset reason=task_watchdog`.
- *A hang*: `hang` at the console. `hang_watch: the event loop stops here, as
  asked`; 30 s later ESP-IDF's `Task watchdog got triggered` naming `event
  loop`, a backtrace, and a restart by itself. The next boot: `previous reset
  reason=task_watchdog` and `hang_watch: the last run stood still: restarted by
  the watchdog what=event loop`; after that everything as usual.
- *An update that hangs*: `hang update`, then the image that is running copied
  to the card once more. It installs and restarts; `running ...
  state=pending_verify`, `the event loop stops here, as asked`, no first
  frame. About 30 s later it restarts, and the boot after that reads `the
  other slot holds an update that did not start: rolled back` and the old
  slot's `running partition=`.
- *The rail*: whether the restart from a panic, a CPU reset like
  `esp_restart()`'s, keeps `PWR_EN` as it was, with no brownout at the next
  rise.
- *An update without the screen*: hard to provoke on purpose, and not to be
  tried by unplugging the panel. The host's to show.

**Seen 2026-12-23** (ELF `c9eef5f88...`, the BSEC image, installed from the
card; the owner's YAT log of 01:14 local):
- *The hang*: 27 s after `the event loop stops here, as asked`, `Task
  watchdog got triggered` named `event loop` alone, with both cores in their
  idle tasks -- the hang ESP-IDF's default watch does not see. The restart
  followed at once: `previous reset reason=task_watchdog`, `the last run stood
  still: restarted by the watchdog what=event loop`, and the first frame on
  the glass 32 s after the command.
- *The update that hung*: the same image installed into `ota_0` in 33.1 s,
  booted as `pending_verify` and stopped before its first frame. The watchdog
  restarted it 29.8 s later; the boot after that ran `ota_1`, `valid`, and
  read `the other slot holds an update that did not start: rolled back
  partition=ota_0 ... state=aborted`. The old firmware's first frame came 34 s
  after the update's boot.
- *What was asked survives a USB host's reset*: the port reopening after the
  USB disk reset the chip between `hang update` and the installation, and the
  update still stopped.
- *The rail*: no brownout at any of the four boots.
- *Wi-Fi after a watchdog's restart*: 15.2 s and two failed attempts, as after
  any reset without a goodbye to the access point.

Still to see: an ordinary day without a restart.

## The core's loop on the board (phase 5b, ADR 0047)

Built 2026-12-23,
verified on the host (`docs/adr/0047-app-core.md`), where the old and the new
loop gave the same log, flushes and MQTT messages. Nothing should look
different. What to see:
- *A boot*: the same lines in the same order. `first frame over ...
  shown=true`, then `adp_net: asked up`; after an update from the card, `the
  update confirmed: it reached its first frame` before both.
- *The stacks*: `event_loop: stack low-water mark` no lower than the 3,260
  free before; `app_main: stack low-water mark` no lower than 2,592.
- *A redraw*: 100 ms from `decision` to `flush`, `held_ms=` on some partial
  ones; a tap about 1,900 ms to the glass.
- *A day from the card's `log/`*: redraws by reason, full refreshes, `BSEC
  called late`, `published in the hour`, `rtc landed`, as in the days before;
  no `task_watchdog`, no new warning.
- *The supply*: USB pulled and plugged back with a cell in, "USB" and "Battery
  N %" following within a sensor cycle.
- *The watchdog*: `hang` still restarts the board about 30 s later -- the sign
  of life now sits around the core's step.

**First run 2026-12-23** (ELF `2435df3c4...`, the BSEC image, installed from
the card; the owner's YAT log of 08:29 local, 2 h 7 min in three boots, on USB,
the home screen only):
- *The boots*: line for line those of ELF `c9eef5f88...` up to the first frame,
  but for the version, the hash and an address. The update confirmed itself
  first, then `first frame over ... shown=true`, then `adp_net: asked up`.
- *The watchdog*: `hang` restarted the board 27.9 s later, naming `event loop`;
  the first frame came 31 s after the command.
- *The stacks*: the loop's 3,532 bytes free against 3,260, `app_main`'s 3,024
  against 2,592; the loop's went no lower in two hours. Free internal RAM as
  before (143,443 after EPDiy's init).
- *The redraws*: 77 in the long boot, 50 of them for IAQ, six full for the
  budget. 100 ms from the decision to the flush, as before; 20 of the 70
  partial ones waited for a sensor, 501 ms at most. Every flush reached the
  glass.
- *BSEC*: three late calls. One at a full refresh, by 380 ms. Two at partial
  ones, by 190 and 220 ms against 187: each was decided 550-660 ms before the
  call was due, past the 500 ms a redraw waits, and drew 381 and 492 rows,
  0.75-0.85 s in all. The same gap as on 2026-12-22 (open item "The
  reliability fixes on the board"). Not closed on purpose: BSEC's 300 s mode
  (phase 5c) tolerates some 19 s.
- *The hourly syncs*: drift -19.8 and -20.9 ppm, landed within 4 ms.
  `rearms=1` in two writes of four, each held by a partial refresh that
  followed a reading. Not new: the loop picks the RTC's edge up at its next
  pass, 167-690 ms later here and 22-1,798 ms in earlier logs, and that pass is
  often a sensor's.
- *MQTT*: 78 and 70 states an hour, no session lost, nothing refused. 3,831
  rows recorded, none dropped; the loop's longest post 37 us.
- *A reset at 10:36:43*, `previous reset reason=usb rom_code=21`: asked for by
  the PC, as when a terminal reopens the port. No panic, no watchdog before it.

**Taps and USB, the same day** (the same image, the card's `log/`, 08:51-08:55Z,
a cell connected):
- *Taps*: nine changes of screen, 1,869-1,926 ms to the glass, as before.
- *USB pulled nine times*: no reset. The redraw for a change of supply was
  decided within 4.4 s on the home screen, and on the diagnostics screen at
  once, or 0.3 s later when a sensor was due. The one minute's sample on the
  cell read 85 % at 4,078 mV.
- *USB plugged back nine times*: the first four reset the board, each `previous
  reset reason=usb rom_code=21`, with YAT holding COM17 open. The owner closed
  the port, and the other five did not. So it is the terminal, which reopens the
  port when the board comes back and resets the chip by it, as after a USB disk
  session (open item "The card as a USB disk on the board"). No brownout at any
  of the resets.
- *The loop's stack*: still 3,532 bytes free at its lowest, taps and the
  diagnostics screen included.

**The whole of that day's log, to 12:53Z** (the card's; this image and the two
after it, ELF `ac958fcba...` and `1e32848a7...`): 6.3 h of running in 13 boots,
2 h the longest. No reset but by the PC, an update or `hang`; 323 redraws, all
on the glass, and the rail raised for each but a boot's first. BSEC called late
nine times outside the updates, seven of them at a full redraw.

Still to see: a day from the card.

## BSEC every 300 s, its state kept (phase 5c, ADR 0049, 0050)

Verified on the host, against Bosch's x86-64 library. What the board has to show, by its
log:

- *A boot*: `sensor ready ... config=bme680_iaq_33v_300s_4d state=fresh` the first
  time; `heater_c=380 heater_ms=1000`, then `heater_c=400 heater_ms=1943`; the first
  BME680 reading 3-10 s after the sensor is ready, `iaq accuracy ... to=low` some five
  minutes later.
- *A day*: no `BSEC called late` at any redraw, full ones included; a `BSEC state saved`
  every hour; the accuracy up to `high` again.
- *Between two of BSEC's readings*: temperature and humidity on the screen follow a
  window opened or a breath within seconds, and do not jump by more than a tenth or two
  at the reading after.
- *A restart, more than an hour after the boot* -- `restart` at the console, an update
  from the card, the power off for some minutes: `state=restored`, and the first
  reading's accuracy that of the last one before.
- *The BME680 against the SCD41 before and after*: the heater is on a tenth of the
  time, so the level may move by some tenths of a degree.
- `test_board_nvs.c` in the test app: a blob kept by the board's own NVS.

**First run 2026-12-23** (ELF `e36377d02...`, the BSEC image, installed from the card; the
card's log and the owner's YAT log, 17:21-19:12Z, 1 h 50 min in one boot, on USB):
- *The boot*: `state=fresh`, both heater profiles, the first reading 5.0 s after the sensor
  was ready. The update confirmed itself at the first frame.
- *IAQ was `warmup` for 15 minutes, not five*: accuracy `low` and `run_in_done=true` came
  together at the fifth measurement, where the host's library has them at the third. `low`
  until the end, as it should be: `medium` took the host's room 20 hours.
- *No `BSEC called late`* in 24 measurements. The two before the restart are the old
  image's, during the update. No full refresh fell on a call, so that case is still the
  host's only.
- *`BSEC state saved`* at 3,606 s; for the restart, see below.
- *Temperature and humidity between two readings*: the BME680's next number was within
  0.1 C and 0.5 % of the last one moved with the SCD41, by the log's samples once a minute,
  but for 0.22 and 0.14 C at two of 21. A fall of humidity by 2.7 % was drawn 62 s before
  the BME680 measured it.
- *Redraws*: 7 in the 1 h 40 min after the first ten minutes, none for IAQ; the image
  before it drew 32 an hour that afternoon, three in four of them for IAQ. IAQ stands near
  50 while its accuracy is `low`, so the lasting figure is still to come.
- *The BME680's level fell by half a degree against the SCD41's*: 0.52 C above it in the
  median of the four hours before, 0.0-0.1 C after the first hour; humidity from 0.3 % below
  to 1.5 % above. So the heater likely made most of the difference. Which of the two is
  right is for the reference beside the device to say.
- *The SCD41's temperature after a start*: 0.4-0.7 C too high at two minutes, 0.1-0.3 at
  three, settled at four to five, in this boot and in nine others of the day. The screen did
  not show it, by the code and by the log, which has no redraw for it: the BME680's first
  reading comes while the SCD41 is still `warmup`, and nothing moves until the second. It
  would show for up to five minutes if the SCD41 alone were started over after a failure.
  Longer recordings show more: "The SCD41's warm-up" below.
- *Everything else* as before: no warning or error but the touch's three lines of every boot,
  no reset, MQTT's one session, 62 states in the hour, no row dropped; the RTC -19.8 ppm,
  landed within 4 ms.

**A restart, the same evening** (the same image, 19:25Z: `previous reset reason=usb`, the
PC's terminal after the USB disk; the card's log, 99 s of the new boot):
- *`state=restored`*, and the first reading, 5.0 s after the sensor was ready, had accuracy
  `medium`, `run_in_done=true` and an IAQ of 16. A fresh start gives `unreliable`, an IAQ of
  50 and 15 minutes of `warmup`: none of that came.
- *Why `medium`, when the last state in the log was saved at `low`*: the room had been aired
  meanwhile (23.2 to 20.9 C, 53 to 44 %, the gas resistance from 746 to 1,024 kOhm), and
  clean air is what BSEC learns from. Whether it said `medium` already before the restart,
  or only at this reading, the log cannot tell: the card was lent for the 13 minutes between,
  a second hourly save among them.

**A second restart and an update from the card, the same evening** (the card's log and
recordings, 19:28-21:39Z; the update to the image of "The SCD41's warm-up" below):
- *19:28, the PC's terminal again*: `state=restored`, accuracy `low` at the first reading. 5,498 s
  in that boot, the state saved at 3,606 s, no late call.
- *21:00, the update*: `state=restored`, `run_in_done=true` at once. The accuracy was `low` until
  the update and `medium` at the first reading after it; `high`, for the first time in this mode,
  at the third, 606 s after the start. So it was not only kept, it rose, as after the restart of
  19:25. Whether the odd first reading below taught BSEC a cleaner air than the room had, the log
  cannot tell; at 829 kOhm IAQ was 145 before the update and 121-123 after it.
- *Everything else* as before, for the 38 minutes after the update: no `BSEC called late`, no
  warning or error but the touch's three lines of every boot, no reset.

**The first reading after a start is off**, found in those recordings:

| | T | Humidity | IAQ | Gas resistance |
|---|---|---|---|---|
| The last before the update, 20:58 | 23.20 C | 48.9 % | 145 | 829 kOhm |
| **The first after it, 21:00** | **22.69 C** | **51.4 %** | **50** | **930 kOhm** |
| The second, 21:05 | 23.20 C | 48.7 % | 106 | 854 kOhm |
| The third, 21:10 | 23.19 C | 48.9 % | 120 | 832 kOhm |

- *The room had not moved*: the SCD41 read 23.15 C before the update and 23.15 C at its first
  number after it. The restarts of 19:25 and 19:28 fit, IAQ 16 and 0 at their first readings, but
  that room had just been aired.
- *Bosch's x86-64 library does it too*, in a model's room that stays at 24.30 C, 51.7 % and one
  gas resistance: 23.21 C and 55.2 % at the first reading, 24.30 C and 51.7 % at every later one,
  whether BSEC starts fresh or is given its state after 90 s, an hour or twelve. IAQ, after 90 s
  or an hour: 62.5 at the first, 116.3 at the second.
- *Why*, as an inference: 3 s before its first 400 C measurement BSEC has one at 380 C, and it
  takes off the warmth it expects of that, 1.09 C, which is more than this sensor gains. The
  sensor's raw temperature, which would show it, is not logged.
- *Corrected 2026-12-24*: the library does it to temperature and humidity only. The IAQ above
  moved by the noise in the model's gas; without it, it is the same before and after. The warmth
  and IAQ are explained in "BSEC's first reading after a start" below.
- *What it does on USB*: for the first five minutes after every start the screen and Home
  Assistant have some 0.5 C too little, 2.5 % too much and an air better than it is. Nothing
  moves the number meanwhile, since the SCD41 is still warming up. Ultra-low-power mode makes it
  last: every 3 s a wrong first reading would be gone at the next.
- *What it would do on a battery*: every reading would be a first one, if BSEC starts from its
  state at every wake. Eight such wakes 300 s apart, on the host: 23.21 C and 55.2 % at all eight.

Still to see: a power cut with a state kept; a full redraw on one of BSEC's calls; a day.

## The SCD41's warm-up (ADR 0015)

**From the card's recordings, 2026-12-23.** The SCD41's temperature and humidity against the
BME680's, whose heater then ran every 3 s, at the 14 starts of 2026-11-03 to 12-13 that were
recorded for 21 minutes or more; each start against its own difference 18-25 minutes in. The
first minute is missing: the driver withheld it. All on the switched rail, as the sensors were
wired then. Two kinds, by how long nothing had been recorded before:

| After the start | 70 s | 2 min | 4 min | 6 min | 8 min | 10 min |
|---|---|---|---|---|---|---|
| 12 min or more without power, 7 starts: T, median | -1.10 | -0.95 | -0.49 | -0.27 | -0.18 | -0.14 |
| ... humidity, median | +3.4 | +4.1 | +3.4 | +2.3 | +1.7 | +1.4 |
| A reset, or some minutes, 7 starts: T, median | +1.04 | +0.37 | -0.06 | -0.03 | +0.00 | +0.02 |
| ... humidity, median | -2.2 | -0.8 | -0.1 | +0.1 | +0.0 | +0.2 |

- *Why*, as an inference: the sensor takes a fixed 4 C off its temperature for its own warmth.
  Cold, it has not that warmth yet and reads low. What makes it read high after a reset is not
  known; the ten starts of 2026-12-23, with its power kept, did the same by 0.4-0.7 C at two
  minutes.
- *CO2* did not do it: the first number after 60 s went on without a step into the next minutes'.
- *What it did to the screen*, since temperature and humidity move with the SCD41 between two of
  BSEC's readings (ADR 0049), by the same recordings put through that rule:

  | Worst error until 15 minutes in, median | 60 s | 480 s |
  |---|---|---|
  | The board started cold | 0.30 C, 1.7 % | 0.16 C, 1.2 % |
  | The board reset | 0.29 C, 0.6 % | the same |
  | The SCD41 alone started over, cold / warm | 1.11 / 1.14 C | 0.17 / 0.26 C |

  What is left at 480 s is the room's own movement while nothing follows it. 600 s gave the same.
- *The change*: temperature and humidity are `warmup` for 480 s, CO2 for 60 s as before. So for
  the ten minutes after a start the first two stand still between BSEC's readings, where it was
  five; and with no BME680 they come after 8 minutes instead of one.

**To see on the board**, by its log: `scd4x: sample ... co2_ppm=<n> t_c=warmup rh=warmup` from the
second minute to the eighth, all three numbers from the ninth; the home screen as before.

**On the board, 2026-12-23** (ELF `3279a3fec...`, the BSEC image, installed from the card; 38
minutes in one boot, on USB; the SCD41 kept its power, so this is the second kind of start):
- *As designed*: CO2 from 60 s after the start, temperature and humidity from 481 s, by the log's
  samples and the recording. The first temperature was 23.15 C, and so were the next minutes'.
- *Once settled the two sensors agree*: the BME680's temperature within 0.02 C of the SCD41's at
  each of its six readings from the tenth minute on, its humidity 1.5-1.8 % higher.
- *An airing at minute 37* (the SCD41's humidity 47.7 to 43.7 %, CO2 919 to 762 ppm within two
  minutes) was drawn as it came: five partial redraws in 65 s, between two of BSEC's readings.
- *The first five minutes are still wrong*, by the BME680's own first reading: "BSEC every 300 s,
  its state kept" above.

Still to see: a start from cold, after 12 minutes or more without power.

**The 480 s are 240 since 2026-12-24**, and a sensor that kept its power owes none: "Ten minutes of
one temperature".

## BSEC's first reading after a start (ADR 0049, amended)

**What was wrong** is in "BSEC every 300 s, its state kept": after a start 0.5 C too low, 2.5 % too
humid, IAQ 50 between 145 and 106, for five minutes. **Why**, 2026-12-24, from the recordings and
Bosch's x86-64 library:

- *The heater's burst warms the sensor less than BSEC takes off.* In the 3 s mode a start had the
  burst of 380 C for a second every 3 s, and the recordings have 22 such starts: 2-3 s after the
  first measurement the sensor read 0.36 C more in the median (0.10-0.41), and at the most within
  25 s, after four bursts, 1.0 C (0.57-1.32). In the 300 s mode there is one burst, and BSEC takes off
  1.09 C, at 10, 24 and 35 C alike. The board's 0.5 C is between that and what a burst leaves.
- *The gas resistance is higher after the burst*: 930 kOhm between 829 and 854 at the update of
  21:00, and at the restart of 19:28 1,118 before 993, in a room just aired. The library's IAQ falls
  with it from 160 to 107, and with a steady one stays at 160.
- *The same burst explains the board's accuracy.* A model whose gas rises by 12 % after a burst has
  a fresh start at `unreliable` for three readings, so 15 minutes, and a restart at `medium` for two
  and `high` with the third: both as the board had them on 2026-12-23, and neither without the rise.

**The change**: the first reading after a start has the temperature and humidity of the measurement
before the burst, and its gas resistance and IAQ are `warmup`.

**Seen on the board**, 2026-12-23 22:14 UTC, at an update from the card (`a15df8e-dirty`, ELF
`4403e1088`, `state=restored`, confirmed at the first frame):

| | Temperature | Humidity | Gas, kOhm | IAQ |
|---|---|---|---|---|
| The last reading before, 22:10 | 23.52 C | 47.41 % | 840 | 118 |
| The first after, 6.7 s from the start | 23.66 C | 47.49 % | `warmup` | `warmup` |
| The second, five minutes later | 23.80 C | 46.88 % | 850 | 95 |

- *Temperature and humidity are right from the first reading.* The SCD41 rose by 0.11 C between the
  last reading and the restart, so 23.63 C was to be expected. The build before had 0.51 C too little
  and 2.8 % too much at the same place.
- *The screen* had the temperature 8 s after the start and was next redrawn for one at 15 minutes.
  IAQ came at five minutes.
- *BSEC's accuracy* was `medium` at the first reading and `high` at the second.
- Nothing else: no late call, no warning or error but the bus's three lines of every boot, no reset in
  the 27 minutes the log goes on.

**A restart shifts IAQ's scale.** At the same 836,963 Ohm IAQ was 121.5 before this restart and 101.4
after it; at 829 kOhm 145 before the one of 21:00 and 121 after it. Bosch's library on the host, given
the board's recorded gas from the fresh start of 17:22 on, repeats its IAQ within 1.5 points until
21:00, and then goes on at 142 where the board fell to 121. The fall needs the two measurements of
each start to differ from the room as a burst makes them: the second as recorded, the first, which
nothing logs, 10 % lower by a guess. With those the accuracy goes `medium`, `high` as on the board and
IAQ falls at both restarts. The numbers do not fit, only the behaviour: 33 and 4 points, from an IAQ
some 19 too high before. In a made-up room whose gas changes through the day the shift is gone
within a day; in one that never changes it stays for three days, and after five restarts in a row for
the two weeks looked at.

**The night after it**, to 2026-12-24 12:40 UTC (the same image and boot, on USB; the card's log and
recordings): 14 h 26 min without a reset, a late call, or an error after the boot's; `high`
throughout.
- *BSEC*: every reading 300 s after the last, its state saved every hour.
- *The two sensors* between 22:54 and 12:40: temperature -0.14 to 0.26 C apart, the BME680's humidity
  0.4-2.2 % higher.
- *The network and the clock*: one MQTT session, none lost. The RTC landed 486 ms behind at its first
  write after the boot, by the default first tick, and within 8 ms at each of the fourteen after it.
- *The glass*: from 22:44 to 12:39, 39 partial redraws and 4 full ones, each of those by the budget.

**The scale did not come back in those hours.** At some 837 kOhm, 121.5 before the restart: 101.4
twenty minutes after it, 108 at 02:44, when the room was cooler, 98.0 at 10:14 and 94.0 at 11:24.
One function of the gas and the humidity fits the readings within 2.4 points after the first hour
and a half, and within 4.2 before, but for the last one. The library, given the recorded day with
its four restarts and a first measurement 20 % low at each -- a guess, as is the last one's second,
10 % high, which the recording no longer has -- follows the board to 12:39 at 2.9 points below it,
2.8 to 3.3 at every reading; with 10 % low it stays some 25 above. So the board does what the
library does, and what is not logged, the first measurement of a start, decides how far the scale
goes.

- *How long it lasts is not known.* The same recordings played to the library over and over, with
  the restarts and without, were still 50 points apart after five days, by either guess. That is a
  day of 17 hours repeated and not a room, but the made-up room's one day is no better a promise.
- *A way out to try, on the host first*: keep a start's two measurements, before the burst and just
  after it, from what BSEC learns by.

**An airing raises IAQ.** At 12:35 UTC the room was aired, by the look of it: CO2 from 1,213 to 690
ppm and humidity from 55.5 to 44.9 % in five minutes, and IAQ from 99.6 to 121.8, though the gas
resistance rose from 789 to 869 kOhm. The library does the same with those numbers, 96.7 to 118.5:
by its correction for humidity, as it reads. One reading, the first after it.

**Two starts within seconds, and the first temperature is 2.6 C too high** (2026-12-25, ELF `290826b1f...` and
`ae87fd795...`). Both images were flashed with `scripts/board.sh`, which resets the board, and it was reset
again for its log, the second one 2 s later. Their first readings were 26.05 and 25.94 C, and stood on the screen
and in Home Assistant for five minutes; the second one's next was 23.3, with the SCD41 at 22.8. One reset by
itself, a minute after the last burst, gave 23.32 at once, where it had been 23.32 before.
- *Why*, by the order of it and not measured: the first of the two starts had begun its burst when the second
  came, whose measurement "before the burst" was then one just after it.
- *Left as it is*: a restart has to fall into the seconds after a burst, one of which comes every 300 s. At the
  bench, wait a minute after a flash before the next reset, or open the port with `--no-reset`.

**Still to see**: when IAQ is back on its scale, over days without a restart; what it says a while
after an airing; and a start after a power cut.

## The battery mode on the board (phase 5e, ADR 0053)

**First run, 2026-12-24, 12:50-12:58 UTC** (commit `d2930af`, ELF `894cd5fbf...`, flashed over USB with
its bootloader; two minutes on USB, then five on a cell at 4.17 V; the card's log): **it did not stay
asleep.** Four deep sleeps, each over 157 ms after it began, boot included, and each boot said
`woken from deep sleep by=button`. So the board was awake for the button's minute, slept for an instant
and was awake again; no wake by the timer, no lean one, came.

- *Nobody pressed it.* `ext0` hands the pad to the RTC, whose pulls are its own: `gpio_config()` on an
  S3 sets the digital ones alone (`SOC_GPIO_SUPPORT_RTC_INDEPENDENT`), and IO21's RTC pull-down is on by
  default (`rtc_io_reg.h`, `RTC_IO_PAD21_RDE`, default 1). Its 45 kOhm (typical) against `R8`'s 100
  leave some 1 V, which reads as pressed. ESP-IDF's guide leaves these pulls to the application, and its
  example sets them. Of IO10, USB's, both are off by default.
- *What fits*: a boot is 110 ms of the 157, the same each time, so the pad took some 40 to fall. *What
  does not quite*: with `C13`'s 4.7 uF, as printed, it should take a few times that.
- *Fixed* by `board_button_pull_up_asleep()`, before each such sleep. The test app has the pad in the
  RTC's hands both ways, `test_board_button.c`, and prints how long it stays high (its run is below).

**What worked**, seen in the same log:
- *The state through a deep sleep*: `now_ms()` went on; the gauge, the readings and BSEC's instance were
  kept, and IAQ came at its second reading, on time, after three sleeps; the reporter's second session
  sent no discovery (`discovery=0`); the partial refresh at 12:58:19 was the third of its budget.
- *The panel after its pads were held*, with everything set up: a partial refresh, `epd_draw_error=0`.
- *A session per report*: 8.5 and 8.2 s from the radio's start to its stop, 2.4 of it the scan and 3.2
  the lease; the straight join is a lean wake's, and none came.
- *The card*: mounted again at each boot, its log going on in the same file.
- *The RTC's sync kept the board awake*, as meant: 108 s from the power-on to the first sleep.

**The test app, the same day, twice, 14:12-14:31 and 15:09-15:28 UTC** (ELF `71f11a6e1...`, the BSEC
variant with the overlay, built from what became `641c6e8` and `3448bde`; the owner's YAT logs, the
first without its first forty seconds): `15 Tests 0 Failures 0 Ignored`, then **`15 Tests 1 Failures`**,
the telemetry's; 19 minutes each, 15 of them BSEC's three waits of 300 s.
- *The button's pad*, both times: `high for, ms: 50 with the default pulls, 3000 pulled up, of 3000`. So
  the chip's pull-down is what ended the sleeps, in about the time those took, and
  `board_button_pull_up_asleep()` holds the pad for as long as the test looks. Why `C13` slows the fall
  so little is still not known.
- *The SCD41*: told another interval it went to its periodic measurement and back, took a look in some
  60 ms, refused one while it measured, and measured after it; and it went on with the state it had been
  suspended with. BSEC's source did too, its call 300 s after the one before.
- *`port_storage`* over NVS and RTC memory: every check but the power cut, which it cannot make.
- *`settled()`* over esp-mqtt, against the owner's broker: true once every message was taken, and some 80
  and 280 ms after `disconnect()`, once the broker had been told.
- *esp-mqtt's stack*: 3,512 bytes free at least of 6,144, when the network went from under its session.
- *The failure*, in the second run alone: `a message published reaches a subscription, once`. It came more
  than once: 29 messages received where the first run had 27, with 30 published and 30 acknowledged in
  both. By the log's times this one was about a second on its way, where the first run's took some 0.7 s.
- *Why*, found on a PC with the board's adapter over esp-mqtt itself: esp-mqtt sends a QoS 1 message again
  a second after it was *queued*, and may keep it for nearly that second before it sends it at all. The
  message's copy then came back before its acknowledgement, and esp-mqtt sent it again; the broker passes
  on both. Not a slow link, and nothing lost: every message the firmware sends may come twice
  (`core/reporting/topics.h`). *Fixed* by `ADP_MQTT_RETRANSMIT_TIMEOUT_MS` (ADR 0033, amended), and the
  contract now sends messages at the pace that brings it about: on the PC a message came twice in eight
  runs of eight without the fix, and in none of 32 with it. One of the 32 failed another check, that
  `connect()` returns within 10 ms, with sixteen runs sharing the PC. *On the board* 2026-12-25 (the test
  app, ELF `7ca9e9b67...`): `messages sent one at a time come once each` PASS, in one run.

**It sleeps: 16:12-17:24 UTC, the same day** (ELF `24a25869b...`, built from what became `3f75546`, without
the fix above; the card's log and two PPK2 recordings, 16:12:56-16:52:56 and 16:55:32-17:24:55). A cell,
no USB, the default settings, the owner in the room and at the device twice. 48 wakes, 46 by the timer
and 2 by the button, both of those pressed; no reset, nothing refused or not stored.
- *The pace, and why*. Of 41 CO2 measurements 15 were the regular ones, every five minutes with BSEC's; 3
  followed a look; **23 were the extra ones a minute apart**, after CO2 that had moved by more than 50 ppm.
  The looks were 12: 9 found the room as it was. Only the last ten minutes, 17:12-17:22, went as the
  policy means a quiet room to: measure, look, look, measure.

| UTC | What it did | Why |
|---|---|---|
| 16:12-16:15 | awake, 122 s | a power-on: the RTC measured against SNTP and set |
| 16:15-16:27 | every 5 min; a press at 16:23 | no looks until the SCD41's 8 minutes of warm-up were over |
| 16:28-16:39 | every minute, twice over | 1,161 to 1,217 ppm, then up and down by 56-125 |
| 16:42-16:48 | every minute | 1,222 to 1,313, and back |
| 16:52-16:58 | every minute | aired: 1,071 to 592 ppm from 16:50 to 16:55, humidity 57.8 to 49.8 % |
| 16:59-17:05 | every minute, a press at 17:02 | a look saw humidity 1.5 % higher; CO2 on its way back up |
| 17:05-17:10 | every minute | 1,118 beside the person at the device, 953 after |
| 17:10-17:23 | every 5 min, two looks between | CO2 943-966 |

- *CO2 from shot to shot was not still while somebody was there*: from 16:23 to 16:50, before the
  airing, it scattered by 43 ppm about its own course, and 10 of 18 steps passed the policy's 50. The five
  readings from 17:09 on, by 13. In the periodic mode, on USB, a minute apart, 4 steps of 760 did in the
  fourteen hours before. What it is, not proven: air that moves, a breath above all, since humidity rose with CO2
  (correlation 0.5), which the periodic mode's stream smooths and a shot shows; the sensor's own
  repeatability is 10 ppm by its datasheet. Sensirion says to take several shots in a row and average them
  where noise matters (datasheet v1.7, "Single shot"). The owner's recorded days, all of the periodic
  mode, have too little of it, so the simulation's 344 measurements a day are too few for a day with
  people at the device.
- *A look reads what a full shot does*: the three that were followed by one at once, within 0.013 C and
  0.05 %. But two of those three were the sensor's own warmth: a shot 40 s after another reads some 0.1 C
  high, and the look 100 s later finds the room "cooler" by the 0.1 C that calls for a measurement.
- *The straight join* worked every time, 10 of 10: 4.2-4.4 s from the radio's start to an address, 3.2 of
  it the lease. Ten reports; from 17:10 on none, since nothing had moved past the deltas.
- *The clock*: BSEC's calls 300.17 s apart by `now_ms()`, 299.5 by the RTC and by the PPK2. So
  `now_ms()` runs 0.2 % fast through sleeps, 0.65 s in five minutes, of the 18.75 that BSEC allows.
- *EPDiy for a redraw*: 55 ms, 25 times, never without room.
- *The files*: one for each sensor through all 46 wakes.

What it drew, at the cell, a wake at a time, its boot in it. The model is `energy_model.h` as it was then; it has
had these charges since 2026-12-25:

| Wake | Charge | The model's |
|---|---|---|
| a look | 19.6 mC in 0.39 s | 7.1 |
| CO2 measured | 116 mC in 5.6 s | 109 |
| CO2 and the BME680 | 160 mC in 5.8 s | 139 |
| ... a partial redraw of the readings, on top | 114-130 mC, 0.9 s | 17 |
| ... a full one | 253 mC, 2.0 s | 75 |
| ... a report | 420-530 mC, 5.6-6.8 s | 325 |
| deep sleep | 0.417-0.424 mA | 0.42 |

- *On average*: **1.08 mA in the quiet ten minutes**, before any report; 4.6 mA from 16:28 to 16:49. Over
  2,060 mAh the first alone would last 80 days, the second 19.
- *A look's 0.39 s*: 0.12 before the firmware, 0.12 in it by its log, and 0.15 after "to deep sleep", at
  40-90 mA: laying the board down. What of it takes the time is not logged.
- *The chip while the SCD41 measures*: 5 mA in light sleep for 3.3 s, then the sensor's own burst, some
  50 mA for 1.2 s; it ended on time at every one.
- *The recorded days with these charges*, their 344 measurements, 534 looks, 115 redraws and 85 reports a
  day: 1.7 mA, some 50 days by an ESTIMATE where the model had 64. Replayed with them in the model and the
  policy as it is since: 1.7 mA, 49 days (ADR 0052).
- *What came of it*: the policy's 50 ppm is 100 since (ADR 0052). Of that hour's 38 steps from one
  measurement to the next 20 pass 50 and 7 pass 100, most of the 7 at the airing and beside the person.
  The hour's own recording, replayed in the simulator, takes 38 measurements by the one and 31 by the
  other. Not run on the board yet.

**A night of it, 2026-12-25** (03:30-09:33 local, 6 h 4 min; ELF `7a53cf520...`, the code of `6945c9f`,
installed from the card; the card's log; the default settings, a cell at 4.19 V, a window open as it began):
**227 wakes by the timer, no reset, no error line, nothing refused, no BSEC call late.**

- *What the wakes were*: 135 looks, of which 3 called for a measurement, all by 04:02; 95
  measurements of CO2, 73 of them with the BME680, 299-300 s apart by the RTC; 39 partial redraws and 3 full
  ones; 13 reports, each at the first attempt, 5.6-5.8 s longer awake for it.
- *A look* kept it awake 0.12 s by its log, a measurement 5.1, one with a redraw 6.0.
- *CO2* 440 ppm with the window open and 870 at the most. 19 of the measurements came a minute after another.
- *What it drew* was not measured. By the charges in the table above **some 1.7 mA, an ESTIMATE**: 0.65 the
  measurements, 0.40 the deep sleep, 0.28 the reports, 0.25 the redraws, 0.12 the looks. From 04:40 to 08:55, in
  still air, 1.4. The first is some 60 days on 2,500 mAh. The cell went from 4.188 to 4.168 V.
- *The clock*: the RTC fell 490 ms behind SNTP in the 6 h 25 min between two boots on USB, 21 ppm, as ever.
- *`self-calibration set`* came at the first wake that measured, with the default's 5 minutes.
- *Each sleep* leaves `1 line lost ... held off PSRAM` in the card's log, though no rail came up.
- *USB in the morning* woke it with its state kept, the network up in 7 s and a session at once, but the SCD41's
  first start failed: "The SCD41's start that failed at a USB plug".

**A day of it with people about, 2026-12-25 to 26** (17:20 to 22:34 local, 29 h 14 min; ELF `7dd3dab81...`,
the code of `747e136`; the card's log and recordings, no PPK2; the default settings, a cell at 4.186 V, seven
airings, one press of the button): **1,102 wakes, 1,101 by the timer, no reset, no error line, every report at
its first attempt, no BSEC call late, 332 redraws without a failure.** It is livelier than the recorded days that
the policy was chosen by, above all in its redraws:

| A day of | This run | The recorded days, by the simulator |
|---|---|---|
| CO2 measurements | 459 | 344 |
| looks | 526 | 534 |
| redraws, 28 of them full | 273 | 115 |
| reports | 112 | 85 |

- *What it drew* was not measured. By the charges in the table above, and 11 mC for a write to the card, **2.3
  mA, an ESTIMATE**: 0.62 the reports, 0.53 CO2 with its writes, 0.43 the redraws, 0.42 the deep sleep, 0.18 the
  wakes, 0.15 the BME680, 0.01 the looks. From midnight to nine 1.6, the rest of the time 2.6. 2,060 mAh last 37
  days at that. The cell went from 4.186 to 4.140 V, the gauge from 99 to 95 %.
- *CO2*: 559 measurements, 351 of them the regular ones with the BME680. 110 came a minute after CO2 that had moved
  by 100 ppm, a fifth, where at 50 ppm the first hour had 23 of 41; 85 were called by a look. The median step was 38
  ppm, 77 steps of 558 passed 100; from 03:00 to 10:00, by night, 32 and 6 of 98.
- *The looks*: 85 of 640 found the room changed, 55 by humidity alone. 21 of the 85 measurements that followed had CO2
  more than 100 ppm away. The sensor's own warmth can have called for 8 at the most: cooler by 0.1 C or
  more, after two shots within 100 s, with humidity still.
- *The redraws*: 195 of 332 for CO2, at 50 ppm; 72 for IAQ, at 5 points; 32 for humidity, 19 for temperature.
- *The reports*: 79 of 135 came five minutes after the one before, which is the policy's least; seven waited for
  the hour. Humidity alone brought 25, CO2 24, IAQ 20, temperature 10; the rest several at once.
- *What other thresholds would have done*, by a replay of the readings outside the firmware, which gives 261
  redraws and 110 reports a day for those the board has: 156 redraws with 100 ppm and 10 points, as the
  reports have; 75 reports with ten minutes between two, 101 with 2 % RH.
- *Ten minutes between two reports would hide airings from Home Assistant.* The seven, replayed with the last
  report before each at any time within that wait, which is the worst case: with the four minutes the board has
  each shows more than half of its fall in CO2; with ten 79 % do and 3 % do not show at all, with fifteen 58 % and
  8 %. The short ones suffer, whose CO2 stays low for 5 to 8 minutes. Four minutes for a change past 200 ppm or
  0.5 C and ten for a smaller one: 82 reports a day.
- *A session's length*: the radio on for 5.6 s on average and 8.9 at the most, an address after 4.1-4.3 s.
- *The press*, at 15:26: the sign of touch asked for in the wake's first 0.3 s, six changes of screen by a tap at
  1.9 s each, and the sleep 68 s after the press. The sign was taken off before it.
- *USB at the end*: the wake by it, the network and a session in 7 s, and the SCD41 back in its periodic mode at its
  first start.
- *The clock*: the RTC 2,286 ms behind SNTP after 29 h 59 min, 21 ppm, as ever. `now_ms()` 0.2 % fast through
  the sleeps.
- *CO2 fell to 345 ppm* in the first airing, at 17:31, between readings of 382 and 450, and to 425 and 476 at
  the least in two others. Air outdoors has some 420.

**The airings** say that moving the shown temperature with the SCD41's looks is worth it (ADR 0049). What the
screen had shown just before a reading of the BME680, less that reading; and what it would have shown standing
still:

| The airing's first reading | Moved, C | Standing, C | Moved, % RH | Standing, % RH |
|---|---|---|---|---|
| 17:30 | +0.31 | +1.55 | +0.1 | +3.7 |
| 22:39 | +0.12 | +1.14 | -1.5 | +8.6 |
| 23:34 | +1.13 | +2.29 | +0.2 | +4.7 |
| 12:58 | +1.34 | +1.34 | +7.2 | +7.1 |
| 15:33 | +1.57 | +2.63 | +2.7 | +8.7 |
| 17:13 | +1.27 | +1.41 | +8.5 | +10.9 |
| 19:52 | +1.89 | +1.89 | +9.0 | +9.0 |

- Over all 350 readings 0.22 C and 1.0 % RH, as a root mean square, against 0.33 and 1.5 standing. Between the airings
  it costs a little: 0.07 C against 0.05.
- Twice it was the worse as the room warmed again: 1.40 C low against 0.75 at 17:35, 0.70 against 0.50 at 17:18.
- Where the two are the same the last look, 95 s before the reading, had found the room as it was.

**IAQ is worse in an airing's first reading, and better in the next**, though the gas resistance rises at once,
as it should in cleaner air. Before, the first reading, the next: 145, 144, 115; 124, 138, 110; 132, 156, 107;
147, 151, 116; 111, 156, 63; 104, 153, 103; 117, 126, 107: six times in seven, by 4 to 49 points. The first came
with air drier by 1 to 3 g/m3 and cooler by 1.1 to 2.6 C. That BSEC corrects the resistance for such a step by
more than the sensor needs is a guess.

**IAQ's accuracy fell from `high` to `low`** at 10:33, after eleven quiet hours, and came back by `medium` at
18:17, with something in the air: IAQ 262 to 289 for a quarter of an hour, the resistance down by a quarter,
CO2 as it was. Bosch's integration guide (AN011) has `low` until the sensor has met good air and bad for its
trimming; that it falls back to it after a long even stretch is what this looks like, not something the guide
says. Three airings in between did not bring it back.

**By the owner's eye**: the blue LED lit only when it should; the sign of touch left no trace in the white.
Ironing with steam is the owner's likeliest reason for the IAQ of 18:17 and for humidity's rise from 57 to
68 % after 21:00.

**In Home Assistant** the same day has two flat lines, from about 02:40 to 14:50 and from 17:30 to 22:34, though the board
reported all through them: the airings of 12:58 and 19:52 are not there. It runs on the owner's PC, which was
in standby from 00:58 to 14:48 and from 15:30 to 22:34 by Windows' own log. What it missed it does not get
later: the broker keeps one state, the last (ADR 0030). While the PC was awake the curves have no gap after
any report, so no will was published when the radio went off.

**The review's changes, 2026-12-26 to 27** (`2417a19`, with BSEC, Wi-Fi and MQTT; "Phase 5 reviewed" in
`docs/history.md`): an hour and fifty minutes on a cell, half an hour of it with the owner at the button. By the
card's log: 76 wakes, each by `deep_sleep`, 16 reports, no error, no restart.
- *A button held while a wake measures*: four times a sleep ended as it began, `by=button slept_ms=111`, where the
  same press was lost before. The sign of touch was on the glass 5.8 to 8.0 s after that wake's last redraw had
  begun: the rest of the wake, a boot, and what was left of the 5 s between two redraws.
- *Later than that it can be*: one of these wakes was awake for 19 s, because CO2 was due again within the 20 s that
  a sleep has to last to pay (`APP_CORE_DEFAULT_SHORTEST_SLEEP_MS`). A press at its first redraw would have waited
  22 s for the sign. No light sleep in it either for 15 s, since a redraw gives the panel's pads back: some 0.5 C by
  the charges known, a report's worth. Once in these 76 wakes, and once in the 1,374 before them.
- *Held into the sleep*, as the owner was asked to: `USB is out: the button lends the card to nobody` six times, no
  file closed for it. Three of these holds came shortly before the sleep, and each of those sleeps lasted until its
  timer; a press after the next wake was answered. When the button was let go the log does not say.
- *Left alone for 77 minutes*: 50 wakes, all by the timer, none by the button; awake 5.3 % of the time, with CO2
  between 733 and 1,025 ppm and 11 of the run's 32 looks finding the room changed.
- *The `sample` lines*: 54 of the SCD41 and 22 of the BME680, for the 54 and 22 rows of the recordings, each within
  3 s of its own. None of an old reading at the 14 whole boots by the button.
- *USB at the end*, plugged in during the button's minute, so with no wake of its own: the radio on at once, an
  address after 8 s, a session, the SCD41 in its periodic mode at the first start; the button held for 2 s lent the
  card, and it was mounted again after the PC had ejected it.
- *Two wakes by USB*, the owner's, soon after: 32 and 19 s into a sleep, an address after 7 s, a session, the SCD41
  in its periodic mode, no `sample` line of an old reading. After the first USB went again within 17 s, as SNTP had
  just answered: the board stayed awake for 102 s, until the RTC was set and seen to have landed and the BME680,
  due 15 s later, was read. That is what ADR 0053 has keep it awake.

**The night after it, 2026-12-27** (the same firmware, left alone on the cell from 00:19 to 11:57 UTC; the card's
log): 427 wakes, all by the timer, no error, no restart but the sleeps'.
- 247 of them only looked, 20 of the night's 270 looks found the room changed, and 17 times CO2 was on the move.
  The SCD41 was measured every five minutes at the latest, the BME680 every 299 to 300 s.
- Awake 3.1 % of the time, light sleep in it. No wake lasted longer than 12.8 s: none waited awake for a
  measurement due soon.
- 95 redraws, 59 of them for CO2 and 23 for IAQ, 9 of them full; CO2 between 713 and 1,411 ppm.
- 30 reports, 5 to 58 minutes apart, each at the first attempt: an address after 4.2 s, 5.7 to 6.8 s of the CPU.
- The cell from 4.162 to 4.140 V. By the charges of `board_notes.md` 1.8 mA, 48 days of the 2,060 mAh that ADR 0052
  reckons with, an ESTIMATE.
- IAQ's accuracy stayed `high`, but for ten minutes of `medium` at 11:20.
- USB plugged in 97 s into a sleep: the board awake by it, an address after 6.7 s, a session, the SCD41 in its
  periodic mode, no error.

**The settings from Home Assistant, on USB, 2026-12-27** (ADR 0055; `f45c782`, ELF `da97bd1f8...`, with BSEC,
Wi-Fi and MQTT; the console's log, and the owner at Home Assistant):
- The broker's ACL first, `homeassistant/+/%c/#`, then a restart: 14 configs, all acknowledged, and both entities
  in Home Assistant, at 300 s and on.
- 120 s, off, on and 600 s, set there at 14:09:20, :36, :43 and :51 local by its own times: four `asked for a setting ...
  understood=true kept=false`, each with `settings stored=ok` within 25 ms, and Home Assistant showing the answer
  within the second. Nothing went back.
- Eight messages received: the four commands, and the four empty ones that cleared them.
- 300 s at the console afterwards: `stored=ok`, the dynamic mode left as it was, and Home Assistant showing it
  within the second.

**A command left for a battery's report, and an afternoon at 600 s, 2026-12-27** (the same image, people about; the
card's log, 12:53 to 18:39 UTC, 5 h 46 min):
- *The command*: set in Home Assistant while the board slept, at the broker until the next report at 12:53:36 UTC,
  `asked for a setting setting=interval understood=true kept=true`, `settings stored=ok interval_s=600` 17 ms later.
  None of the thirteen sessions after it was given it again, the last one on USB: it had been cleared.
  Whether the slider stayed where it was put until then is not in the log: the owner's to say.
- *What it costs the report*: 1.2 s from the session to the radio off, where the twelve reports after it had 0.13
  to 0.42.
- *The sensor*: `self-calibration set interval_ms=600000 initial_h=24 standard_h=80` just before the first
  measurement after it, once; back to 44 and 156 h at the USB plug.
- *The pace*: from 13:23 to 18:05, which was quiet, 28 measurements of CO2 599 to 605 s apart, five looks between
  each two. The BME680 every 299 to 305 s throughout. When CO2 rose after 18:05 a look found it five minutes before
  the next measurement was due, 528 ppm where 482 had been; that one found 646, and the next came a minute later.
- In all 211 wakes, every one by the timer: 167 looks, 7 of which found the room changed, 49 measurements of CO2, 34
  of them due, 7 by a look and 8 because CO2 was on the move. No reset; awake 2.4 % of the time, light sleep in it.
- 36 redraws, 3 of them full, and 12 reports. By the charges of `board_notes.md` 1.6 mA, and 1.2 in the quiet part,
  where the night before at 300 s had 1.8; ESTIMATES, and of different hours.
- *One report failed*, the first of 44 since the night before: an address at 18:15:46, then the broker did not
  take the connection within 5 s (`ESP_ERR_ESP_TLS_CONNECTION_TIMEOUT`). The client had given up at 18:15:51, but
  the radio stayed on until the report's time was over at 18:16:10, 18 s for nothing and some 1.4 C by an ESTIMATE,
  three reports' worth. `no-broker` on the screen, the next try 300 s later as it should be, and that one went
  through.
- The report with the command had to look for the access point twice (`no_ap_found` at first): 10.1 s to an
  address, where the others took 4.2.
- USB plugged in at 18:39:09: awake by it, an address after 6.6 s, a session, 14 configs, the SCD41 periodic again.

**One pace, 2026-12-28** (`6597bb3`, ADR 0059, with BSEC, Wi-Fi and MQTT; people in the room). Flashed at 00:18 UTC over
the device that had its interval stored: `settings` is no command any more, twelve configs, all acknowledged, and Home
Assistant lost the two old entities once their configs were cleared by hand. On a battery from 00:22:59 to 00:47:25 UTC,
the card's log:
- *The pace*: CO2 at 00:28:31, 33:43, 38:43 and 43:42, each beside the BME680's reading, which came every 300 s. Two
  looks between each two. The one at 00:30:11 found the room changed, by 0.6 % RH, and was followed by a measurement
  at once: 1055 ppm where 1002 had been.
- *A window opened* before 00:43:42: 816 ppm where 1006 had been, then a measurement every 65 s, 601, 558 and 433.
- *The self-calibration*: not a line about it, on the way to single shots or back.
- In all 16 wakes by the timer, 8 looks, 8 measurements of CO2, and three reports, 0.2 s from an address to the session.
  Every one of the run's 22 refreshes `epd_draw_error=0`, no error in the log but those of every cold start.
- The first two looks after USB was out fell into the SCD41's 4 minutes of warm-up and had nothing to say. Two wakes for
  nothing, 40 mC, each time the cable is pulled: left so.
- USB plugged in: awake by it, periodic at once, a session after 7 s with twelve configs.

**Reports with fresh CO2, the dots and a second attempt, 2026-12-28** (ELF `68d2c8cbd...`, ADR 0052 and 0057, amended;
with BSEC, Wi-Fi and MQTT). Flashed over USB at 01:34 UTC on a device that had been on USB for 45 minutes. On USB, by the
console:
- Up without an error, the first two refreshes `epd_draw_error=0`. The access point refused the first attempt and the
  second failed, as at the flash of `6597bb3` an hour before; the third had an address 15 s after the radio's start.
- One attempt at the broker, a session 0.2 s after the address, fifteen messages, all acknowledged.
- `unreported=false` on the redraw, as it must be on USB. Every task's least stack and the least internal RAM free are
  within 90 bytes of that flash's.
- The cloud's tick came with one redraw, `link on the screen shown=online`, once the session had held its minute.

On a battery from 01:38:45 to 01:56:36 UTC, the card's log; the owner breathed on the sensors twice, stopped mosquitto and
started it again:
- *The dots*: five redraws with `unreported=true`, each asked for by a number and none for the dots. The first was for
  the BME680's temperature 41 s after the goodbye's report; the next report went with CO2 five minutes later, and its
  redraw had the tick already. Then 2151 ppm, 1321 and 1050 in the four minutes after a report, a redraw each, all with dots.
  A redraw for the tick alone has not come up yet.
- *The reports*: all three that began on the battery had the CO2 of their wake, 1 s old as the radio started. The BME680's
  reading of one wake came 6 s after the report, the board having stayed awake for it, so the tick was dots again at once.
- *The broker stopped*, its host up: an address at 01:49:35.27, the connection refused 30 ms later, `the broker did not
  answer attempt=1` at 41.27, the second attempt at 42.27, refused as well, and `a report failed got_to=no-broker` at
  48.27, 13.0 s after the address. The radio was off 50 ms later, and one redraw crossed the cloud out. The first client
  was stopped long before the second attempt, and no answer of its was taken for the second's.
- So the cloud had the tick for the 19 s from the wake's redraw to the failure's, as a redraw that a report follows has.
- *The next try* was due at 01:54:48 and went at 01:56:15, with the first CO2 after that. The broker was back, a session
  0.23 s after the address, the tick in one redraw. The redraws in between left the cloud crossed out.
- The run's 25 refreshes `epd_draw_error=0`, and on the battery not an error but the refused connections.
- *By the owner*: dots, tick, dots, crossed out, tick, in that order; the dots are easy to see and to tell from the tick.

**A night of it, 2026-12-28** (02:06:50 to 08:12:09 UTC, 6 h 5 min, the same image; the card's log, no PPK2): **222 wakes,
221 by the timer and the last by USB, no reset, no error line, every report at its first attempt, 41 redraws without a
failure.**
- *The reports*: 13 and the goodbye's, all 13 within 1.2 s after their CO2. Two came an hour after the last, the shortest gap was 5
  minutes, and each had an address in 4.2-4.4 s and the radio off in 5.4-5.7.
- *The tick alone* came up twice, at 03:09:29 and 03:34:27: a report due in a wake that changed no number enough for a
  redraw. Everything on the screen is drawn anew then, so the partial one covered 432 rows, and the second was a full one,
  the partial budget being used up. The other eleven reports had the tick in their wake's own redraw.
- *The dots* stood 71 % of the time, in ten stretches of 12 to 55 minutes. CO2 and IAQ are drawn at half the change that is
  reported, and in still air the next report is the hour's.
- *What was redrawn for*: CO2 23 times, IAQ 12, temperature 2, the pulled cable 2, the tick 2. Four were full.
- *CO2 scattered from shot to shot all night*: from 03:00 to 07:50, 14 of 61 steps of five minutes passed 50 ppm and two
  100, about a level that hardly moved, 840 ppm with a standard deviation of 36. Five recorded nights of the
  periodic mode, taken every five minutes, had 3 of 295. Most of a quiet night's redraws are this scatter, and so are the
  reports of 04:54 and 04:59, 929 and 804 ppm. Whether anybody was near the device is not noted.
- *What it drew*: some 1.7 mA by the charges in the table above, an ESTIMATE, 10 mAh in all. The cell went from 4.164 to
  4.150 V.
- *The clocks*: `now_ms()` 0.199 % fast at 21-22 C, 43.7 s over the night. The RTC was 965 ms behind SNTP: 0.5 s from the
  landing of its last write, the rest its 21 ppm.
- *USB in the morning* woke it with its state kept, a session 7.8 s later, and the SCD41's first start went through.

**The next night, 2026-12-29** (2026-12-28 23:40:18 to 07:35:58 UTC, 7 h 56 min; `db5b623-dirty`, the bar as designed; the
card's log, no PPK2): **290 wakes, 288 by the timer, one by the button and the last by USB, no reset, no error line, all 24
reports at the first attempt and at a session's first try.** The figures below leave out the first two and a half minutes,
in which the owner had the menu open.
- *The reports*: the radio was asked for within 1.2 s after their CO2, an address came in 4.1-4.4 s and the radio was off
  within 7.1 s of the CO2. The gaps between them were 5 to 60 minutes; an airing at the start and CO2 rising
  in the morning made them more than the 13 of the night before.
- *Redraws*: 67, 6 of them full, none with an error: CO2 38 times, IAQ 17, temperature 6, humidity 1, and the tick alone 5
  times. The dots stood 58 % of the time.
- *The looks* found the room changed 8 times in 186.
- *IAQ* went from 139 at 02:00 to 170 at 05:00 while the gas resistance fell from 866 to 817 kOhm, so the air did get worse.
  But at the same resistance and humidity the night before it was some 16 points better, with thirteen restarts between
  the two: the scale's move that "BSEC's first reading after a start" has.
- *An airing*, 23:45 to about 23:56, CO2 from 1,068 ppm to 450: its first reading of IAQ was no better than the one before,
  171 after 169, and the next two 157 and 134, by the gas resistance's rise from 773 to 1,009 kOhm. With the window shut the
  resistance fell to 813 in five minutes, and IAQ was 200, its accuracy `medium` for ten minutes; 159 and 149 came after it.
  Another 200 with `medium` came at 06:55 without an airing, as the room got worse, 191 and 179 after it.
- *What it drew*: some 1.85 mA by the charges in the table above, an ESTIMATE. The cell went from 4.152 to 4.142 V.
- *The clocks*: `now_ms()` 0.200 % fast at 20-23 C. The RTC was 1,107 ms behind SNTP, 0.5 s of it its last write's landing.

**Half an hour with the history and the card's sign in the image**, 2026-12-30 (16:33:32 to 17:00:23 UTC, 27 min; `4657f72`; the card's log, no PPK2):
**17 wakes by the timer and the last by USB, no reset, no error line, no failed flush, each of the 4 reports in the wake of its CO2.** What came since the night
before, the readings' history, the report of a crash and the card on the screen, left the cycle as it was.
- *Asleep* 7 s after the cable was out, and 94 % of the time from then on. A look kept the board awake for 0.24-0.28 s, a redraw for 1.1-1.4, a report for
  6.8-7.8, or 13.0 the once that the access point was not found at the first try: then an address took 10.0 s, otherwise 4.3-4.4.
- *Redraws*: 8, all partial: CO2 3 times, temperature 2, IAQ 1, the tick alone 2. The looks found the room changed 3 times in 9.
- *The cell* went from 4.162 to 4.156 V.
- *What the log does not say*: whether each measurement went into the history, and which sign of the card a wake drew. Neither has a line in it.

**Still to see**: what `board_notes.md` lists under "Power".

## Ten minutes of one temperature (ADR 0049 and 0015, amended)

**The owner's finding, 2026-12-24**, on the first boot of the image with the battery's 100 ppm (ELF
`90e93e329...`, the BSEC image, installed from the card; on USB; ten minutes of the terminal's log,
20:16-20:26 UTC). The update itself went as it should: 35 s, confirmed at the first frame, 2.8 s
after the restart; Wi-Fi at the first attempt, an MQTT session, the RTC written, no reset and nothing
refused. But the room was being aired from the second minute, and the screen did not show it:

| After the start | CO2, ppm | Temperature and humidity on the screen |
|---|---|---|
| 5 s | warming up | 24.29 C, 51.9 %: the BME680's first reading |
| 2, 3, 4 min | 1,398, 1,116, 943 | the same, as good |
| 5 min | 735 | 21.72 C, 40.6 %: its second reading, 2.6 C and 11 % lower |
| 8 min | 560 | the same; the SCD41's warm-up is over |
| 10 min | 520 | its third reading; from here on the number moves with the SCD41 |

- *Why*: what the number moves from is taken down at a reading of the BME680's, every five minutes.
  At the second the SCD41's warm-up of eight minutes was not over; it was ready two minutes before the
  third.
- *The SCD41 had never stopped* (`found_measuring=true`). The driver stopped it, reinitialised it and
  started it, and then waited out the warm-up that this brings about.
- *How often that is so*: the owner's kept logs have 63 boots, after `restart`, an update, a USB
  host's reset, a watchdog's or a panic's, that found it measuring. At every one the chip's clock had
  run on too (`kept_across_reset=true`), so how long both have had their power is known.
- *What the warm-up is*, on all 29 recorded starts against the BME680, from the first minute on: long
  without power 0.94-1.21 C low at one minute, 0.67-0.83 at three, 0.39-0.57 at four, 0.31-0.41 at
  five, 0.11-0.21 at eight, much the same each time; after a shorter cut 0.8-1.4 C high at one minute and within
  0.3-0.4 C from the third. ADR 0049 has what following it from each minute costs.
- *BSEC's own way to a reading between two of its calls*, its measurement on demand, was tried on a PC
  with Bosch's x86-64 library: refused at every moment from 24 to 294 s after a call, with one output
  asked for or all of them, and the regular ones went on undisturbed. Not tried with a state restored.

**The change**: after a reset that left the SCD41 measuring it goes on, and temperature and humidity
move from the BME680's first reading; after a loss of power they move from its second, at five
minutes. Its first run is below.

**To see on the board**, by its log after an update or `restart`: `scd4x: sensor ready ...
found_measuring=true goes_on=true`, all three numbers in the first `scd4x: sample`, and with a window
opened a redraw with `reason=temperature` within the first five minutes. `event_loop: shown` says which
number that is: `t_follow=measured` at each reading of the BME680's and `moved` from five seconds after
it; after a loss of power `waits` until the second. The diagnostics screen has the same in the lines of
temperature and humidity.

**The first run of it, 2026-12-24** (ELF `87f13bc7a...`, on USB; the terminal's log from 235 s after the
boot to 21 minutes): from the fifth minute as designed, and wrong before it.

| After the start | The BME680's own | On the screen | The word |
|---|---|---|---|
| 4 min | 23.89 C, 44.5 %, its reading of the boot | **21.81 C, 49.5 %** | `moved` |
| 5 min | the same | 21.81 C, 49.7 % | `moved` |
| 5 min 6 s | 23.74 C, 45.4 % | the same | `measured` |
| 10, 15, 20 min | 23.76, 23.83, 23.69 C | 23.71, 23.79, 23.92 C just before | `moved` |

- *Two degrees low for five minutes*: the number was moved from an SCD41 that had read 25.45 C and 40.4 %
  beside the BME680's first reading, by the arithmetic, and 23.36 C four minutes later.
- *Why, most likely*: its measurement had been started again shortly before the reset, which an earlier
  firmware did at every boot, and it was still warming up. The driver reckoned the warm-up from when the
  sensor got its power, hours before, and took the reading for good. The log begins after the boot's
  lines, so when that start was is not seen; the card's log of the evening has it.
- *The change*: the warm-up counts from the start of the measurement, which the firmware notes across its
  resets (ADR 0015, amended 2026-12-25). Its run is below.
- *From the fifth minute on* the number and the BME680's next reading were within 0.05 C twice and 0.22 C
  apart once, at the twentieth minute, over five in which humidity fell by 1.4 %.

**The second run, 2026-12-25** (the terminal's log of 00:46-01:01 local, on USB, two boots):

- *The same firmware again*, after a USB host's reset, its SCD41 measuring for longer than its warm-up:
  `goes_on=true`, all three numbers in the first sample, and at six seconds `t_follow=moved` with 23.66 C,
  0.1 C from the BME680's next reading. So going on works, and what was wrong was the reckoning.
- *The next one*, with the warm-up from the measurement's start (ELF `95ebfb8fa...`), installed from the
  card, confirmed at its first frame. No earlier firmware had noted a start, so it waited: the BME680's
  23.78 C stood until its second reading at 5 min 6 s, `measured`, and `moved` a second later.
- *A window opened* at some eleven and a half minutes: 23.65, 23.38, 22.83 and 22.44 C on the screen a minute
  apart, CO2 from 795 to 534 ppm, redraws for humidity, CO2 and temperature, all before the BME680's next
  reading.
- *One fault left, found by reading*: a boot that goes on with a sensor and knows nothing of its start did
  not note itself, so each reset after it would have waited five minutes again. It does since, with a test.
  That, and everything on a battery, has not run on the board yet.

**The third run, 2026-12-25** (01:04-01:31 local, on USB; ELF `95ebfb8fa...`, then `ff91220a1...` with that
mended, installed from the card):

- *The start noted across three resets*: USB plugged in after three minutes on a cell started the SCD41's
  periodic measurement at 01:04:10-12, and the terminal's reset came right after. A second reset a minute later
  still had CO2 at `warmup`; the restart into the new firmware, 97 s after the start, found CO2 good and
  temperature and humidity `warmup`, which were good between 217 and 279 s after it. So the four minutes ran on
  through all of them, and through the change of firmware.
- *What the screen had meanwhile*: the BME680's 23.06 C until its second reading, never the SCD41's 22.87-23.04
  of the end of its warm-up; then `measured` and `moved`. Just before each later reading of the BME680's the
  number was within 0.10 C of it.
- *A third boot found the SCD41 idle* (`found_measuring=false`): half a minute without a line, and none in the
  card's log of a change to a battery, so the power had gone. It was started over, and the number moved from the
  fifth minute, by 0.26 C at that reading.

**`restart` of a sensor long warm, the same day** (02:17:55 local, thirteen minutes after its start, the same
firmware; the terminal's and the card's logs): all three numbers in the first sample, the BME680's reading
`measured` at 5.7 s and `moved` at 10.6, never `waits`. The minutes after it: 23.14 to 23.19 C.

## The SCD41's single shots (phase 5e, ADR 0049, amended)

Out of the card's recordings of the battery mode's first hour (2026-12-24, "The battery mode on the
board"), what the plan had asked 5e to measure: how far the SCD41's temperature shifts where it
measures in single shots. Each pair is of one moment, the SCD41's reading less the BME680's, by BSEC:

| | Pairs | Temperature | Humidity |
|---|---|---|---|
| Periodic, every 5 s, on USB (13:17-14:07 UTC) | 11 | -0.33 to +0.02 C, -0.1 in the middle | -0.1 to -1.1 % |
| Single shots, on a battery (16:23-17:22) | 13 | -4.04 to -4.39 C, -4.2 in the middle | +8.0 to +9.3 %, once +13.5 |

- *Why*: the sensor takes 4 C off for its own warmth (`set_temperature_offset`'s default), which the
  periodic measurement brings about and a shot in minutes does not. Its datasheet has the offset found in
  the mode it is used in (3.7.1); the driver leaves it as the factory set it.
- *Its warmth after shots a minute apart* is the rest of the spread: 4.36-4.39 less after five minutes of
  rest, 4.04-4.20 where CO2 was being followed.
- *The humidity that stands out*, +13.5 % at 16:52, is of an airing: the BME680 had fallen by 5.6 %
  since its last reading and the SCD41, 2 s later, by 1.0; five minutes on by 5.3 more. Temperature
  went together: from 16:47 to 16:57 the BME680 fell by 0.80 C and the SCD41 by 0.72.
- *After the change of mode* the first shot recorded, ten minutes after, is within 0.1 C of the next ones;
  the driver withheld those before it.

**What follows from it**: temperature and humidity on a battery now move with every shot, the numbers of
the two modes are never set against each other, and the simulator's SCD41 reads its shots 4.3 C colder
(`SCD41_MODEL_SHOT_COLDER_C`). Not run on the board yet.

**To see on the board**: in `event_loop: shown`, `t_follow=measured` after a wake of both sensors, `moved`
after an extra shot; USB pulled out and plugged in with the shown temperature moving no more than the room;
the first good shot after USB is pulled out against those from the tenth minute on.

**On a battery, 2026-12-25** (ELF `ff91220a1...`, 01:32-02:04 local, the card's log; 20 wakes by the timer, one
by USB; a window opened at some eight minutes for about five; no reset, no refusal, no BSEC call late):

- *The number moves with the shots*, as built: `measured` at each wake of both sensors but the first, `moved`
  after a shot between two. From 01:41 to 01:46 the screen had 21.32, 20.79, 20.79 and 21.04 C.
- *The SCD41 is slower than the BME680*, and a fast airing shows it. The BME680 fell by 1.8 C in five minutes
  and rose by 0.9 in the next five; the shots fell by 1.0 and then by 0.1. Between the two they read 2.9 C less
  at the bottom, 4.2 from ten minutes later on. So the number was 1.2 C low just before the BME680's
  reading of 01:46, where one that stood would have been 0.9 low; then 0.3, 0.1 and 0.1 against 0.5, 0.1 and 0.1.
  On USB, with a window open at 01:01, it was some 1.1 C high where a standing one would have been 2.4.
- *The first interval after USB is pulled out has nothing to move with*: the SCD41's shot was due 21 s after the
  BME680's reading, further than what counts as one moment, and the two came into one wake only at the next.
  So the number stood from 01:36 to 01:41, with the window open. The first shot, 4.5 minutes after the change of
  mode, read 3.65 C less than the BME680, and those at rest 4.2: four minutes may be half a degree short.
- *USB pulled out in the middle of an airing* (the firmware before, 01:01:15): the number fell back from 22.44 C,
  moved, to 23.64, the BME680's own of four and a half minutes before, was drawn, and was 21.24 at the next reading
  half a minute later. Since then a number that has to wait stands where it was (ADR 0049); its run is below.
- *The extras*: five looks that found nothing, 0.2 s each; seven that called for a shot, five of them in
  the airing and two for humidity that crept up by 0.6-0.7 % after it; two shots for CO2 on its way. Five reports, all at
  the first attempt, and ten redraws, one of them full.
- *CO2 outdoors*, or near it: 395 and 401 ppm with the window open.
- *USB plugged in while it slept* woke it with everything it had kept: the number stood at 22.95 C, the network
  and a session were up in 8 s beside the first redraws, a tap was answered in 2.5 s. The terminal's reset 28 s
  later found the SCD41 measuring and waited out the rest of its four minutes. After them its own warmth went
  on rising: from the fifth minute to the tenth it moved the number by 0.30 C, the BME680 by 0.18.

**USB pulled out in an airing, and the night after it, 2026-12-25** (ELF `7a53cf520...`, the code of `6945c9f`; the
card's log and recordings; the window opened at 03:27 local, USB pulled out at 03:30:01):

- *The number stood where it was*, as mended: 21.41 C and 36.5 %, `waits`, through two wakes, where the BME680's
  own of a minute and a half before was 22.16 C and 38.3 %.
- *Then it was the BME680's*, 20.05 C at 03:33, and stood at that for five minutes in which the room came back,
  the window closed by then: 1.9 C low just before the reading of 03:38. The shots had
  begun at 03:34:28 with no reading of the BME680's beside them; the first pair was that of 03:38. By then they
  had risen by 0.5 C and the BME680 by 1.9.
- *From 03:43 on*, over 70 intervals and in a room that hardly changed, the number was 0.02 C from the
  BME680's next reading on average and 0.16 at the most; one that stood would have been 0.01 and 0.09 off. In
  humidity 0.08 % either way, 0.4 at the most against 0.7. So at night moving gains nothing and costs nothing
  that can be seen; the most came where one shot followed another by a minute, and is the sensor's own warmth.

## The SCD41's start that failed at a USB plug

**2026-12-25, 09:33:43 local** (ELF `7a53cf520...`; the card's log). After the night on a cell USB was plugged in,
which woke the board with its state kept. 0.3 s later: `sensor_manager: source failed source=scd4x id=1 step=start
status=timeout`. The panel showed CO2 as an error, the next start 5 s later worked, and the error was off the
glass 13 s after it had come. The owner thought of a short: the solder joints of the sensors' wires on the back
of the board are not insulated yet.

**Most likely it was the firmware**: the touch controller had the bus. Not proven.

- *The touch's first init reads its whole configuration in one transfer*, 186 bytes and 4 more, 17 ms at 100 kHz, by
  its own task on core 0, some 60 ms after it began. A sensor's transfer waits 20 ms for the bus and its own
  millisecond together (`SCD4X_TRANSFER_TIMEOUT_MS`; the BME68x's and the RTC's drivers have the same 20).
- *The two met here*. The touch began at 43.002 s, so its read at about 43.06; the SCD41's start came at 43.060. The
  Wi-Fi driver's start took core 0 from 43.060 to 43.086, and at 43.086 the SCD41's start gave up.
- *At the only other such boot in the card's logs*, 02:04:47 the same night with the firmware before, the
  network's setup took 71 ms where it now took 32: the touch was ready 20 ms before the SCD41's start, which
  worked.
- *Against a short*: the touch controller is on the same two wires and was read without an error in the same tenth of a
  second, where a failed probe ends its init with `not found`; the RTC answered 20 ms before; no reset, and nothing on
  the supply. Wires pulled off give `not_found` (2026-10-16). A touch of the wires for less than the 50 ms that the
  controller's transfers wait cannot be ruled out by the log.
- *The word misleads*: `ports/port_i2c.h` promises `HAL_ERR_BUSY` where another caller held the bus past the deadline.
  `adp_i2c.c` waits for its lock in whole ticks, up to 30 ms for these 20, and when it gets the lock too late says
  `HAL_ERR_TIMEOUT`, which is the word for a line held low.

**The log says more than was read from it at first**, and all of it points the same way:

- *No transfer failed on the wire.* ESP-IDF's driver writes an `i2c.master` line for each that does, and there is none
  between 43.060 and 43.086, while the log was being written. The one way through `adp_i2c.c` to a `timeout` without
  such a line is the lock that comes after the deadline.
- *The 17 ms alone would not have done it*, against a wait of 20 to 30. The touch task lost core 0 to the Wi-Fi driver
  in the middle of its read, and kept the bus until it ran again.
- *How long that can be*: the 168 starts of the radio in the board's logs, 2026-10-21 to 12-25, took 4 to 66 ms, most
  of them 41 to 46. The one at 02:04:47 took 64, the one here 24.

That only the touch task was on the bus then is from the order of the start, the console's coming a second later; no
line names the holder.

**Mended the same day, on the host** (ADR 0011, "Several callers on one bus"): the configuration is read in six parts of
32 bytes at most; a caller that waits gets the bus between two of them; every driver's transfer waits 200 ms, three
times the longest start of the radio; and a bus that is another caller's to the end is `busy`, which the sensor manager
asks again after 100 ms without an error on the screen. Each test was seen to fail on the code as it was. On USB and on
a battery the simulator gives the same bytes as before.

**On the board the same day** (the firmware ELF `9e8783df3...`, main and this branch alone; the test app
`7ca9e9b67...`):

- *The test app*, 13:04 local: `14 Tests 0 Failures 0 Ignored`, all five `i2c.busy.*` checks PASS. Another task on the
  other core holds the real bus for 60 ms: a caller with 200 ms has its transfer, one with 50 ms is told `busy` in time.
- *USB plugged into the sleeping board three times*, 12:50, 12:58 and 13:03 local: three `woken from deep sleep
  by=usb`, no `source failed`, the touch controller ready each time. Three alone would prove little against a failure
  seen once in two, and no line tells whether the two met again; the first had the radio's start at 24 ms, as the
  failed one had. The test app is what shows the bus itself.
- *A clock mark beside CO2 for the first seconds after such a plug*, seen by the owner. Not the bus: on a battery a CO2
  reading is good for ten minutes, two of its intervals, and on USB for 30 s, so the plug makes the last one stale at
  once, until the first periodic measurement 5 s later. The simulator draws the same, by a rule of the sensor manager
  that this branch has not touched, and it costs a partial refresh of its own.

## The board from WSL (`scripts/board.sh`)

**2026-12-25**, on USB, with esptool 5.2.0 and esp-idf-monitor 1.10.0 on Windows' Python, started from WSL:
- *Flashed twice*, the test app (ELF `5058244325...`) and the firmware with BSEC (ELF `290826b1f5...`): the
  first in 14 s, every part's hash verified.
- *A reset by the monitor*: `rst:0x15 (USB_UART_CHIP_RESET)`, and the log from the ROM's first line, which a
  terminal misses. The test app: 15 cases of 15, as in the run before it.
- *Opened without a reset*, `--no-reset`, twice, 27 and 104 s after the firmware's boot: no boot after either,
  and `rec` and `time` counted on from the same one. The monitor opens the port with DTR and RTS both set and
  takes RTS back first, by its source. YAT, whose settings are DTR on and RTS off, resets the board at the
  same port; that the difference is why is how it reads, not proven.
- *The first command sent was lost* where nothing was waited for before it: the monitor sends it before it has
  the port. The script waits a second first.

Still to see: the port of a board that comes back from its own sleep or from the USB disk, with the monitor
left running.

## Addresses that a scan of the bus finds and nobody has

**2026-12-25**, the firmware with BSEC on USB (ELF `ae87fd795...`), 89 scans, all but the boot's by `i2c_scan` at
the console: four of them found one device too many, each time another, `UNEXPECTED` at 0x67, 0x1C, 0x3A and
0x5B. The four real ones answered in every scan. So about one empty probe in 2,500 says that a device
answered where there is none.

- What follows from it: a scan's single `UNEXPECTED` is worth a second scan. `adp_i2c` asks the same probe after
  a failed transfer, to tell `HAL_ERR_NOT_FOUND` from `HAL_ERR_IO`, and the touch's driver looks for its
  controller at both its addresses by it; neither has been seen to go wrong by this.
- Likely, by ESP-IDF's source and not proven: `i2c_master_probe()` takes its answer from the last event of the
  transfer, and an interrupt served late has the refusal and the end of the transfer at once.

## The cut-off on a bench supply, and the sleep near 3.3 V (phase 5f, ADR 0054)

**2026-12-25**, the firmware with BSEC (ELF `ae87fd795...`), no cell and no USB: a Power Profiler Kit II as the
source at the battery's connector, 3.25 V from a cold start, 1,019 s at 10 kHz, and the card's log of the same
run; both analysed locally, never committed.

| From the recording's start | What | At the source |
|---|---|---|
| 2.8 s | power on, the first screen and a report, to 97 s | 6.5 C, 786 mA at its peak; no reset in the current's shape |
| 97-305 s | deep sleep, the SCD41 idle | **1.685 mA** |
| 305-319 s | a wake: both sensors, a report | 735 mC |
| 319-604 s | deep sleep | 1.685 mA |
| 604.6 s | the last frame, 602 s after the power came | 250 mC in 2.3 s |
| 607-750 s | the cut-off's sleep, the SCD41 sent `power_down` | **1.556 mA** |
| 750.8 s | the button | 92 mC in 1.6 s, then 1.557 mA again |

- *On the glass*, by the owner: "Battery empty", and the same after the button.
- *In the card's log*, in this order: `power mode mode=low` in the first second; at the wake at 604 s `power mode
  mode=critical median_mv=3176.000`, no measurement and no report, the full refresh, `screen changed
  screen=battery_empty by=supply`, `source powered down source=scd4x status=ok`, `to deep sleep timer=false`,
  1.9 s from the wake to there. The button: `woken from deep sleep by=button slept_ms=144560`, a whole boot,
  and `to deep sleep timer=false` again after 1.3 s, nothing measured or drawn. No reset and no error in it.
- *It came when the simulator has it*: 600 s after a cold start on an empty cell, and not the 25 minutes that
  ADR 0054 had said of a reset.
- *The SCD41 slept*: 0.129 mA less, what its idling had measured.
- *But the sleep drew four times the 0.42 mA of the night on a cell.* So the source was changed under the
  sleeping board, from 800 s on, in the order 3.40, 3.60, 3.90, 3.35, 3.40, 3.30, 3.25, 3.35, 3.40 V:

| The source's setting, more than the board had (the second run) | The cut-off's sleep |
|---|---|
| 3.90 V | 0.270 mA |
| 3.60 V | 0.267 |
| 3.40 V, three times | 0.267 |
| 3.35 V, twice | 0.95-0.96 on average, never still |
| 3.30 V | 1.594 |
| 3.25 V, twice | 1.557, 1.569 |

- *At 3.35 V it is no transient*: 101 times a second, for all of the 18 s and the 20 s, the same both times. For
  2.4 ms it draws up to 3.8 mA, falling to 2.5; for 7.5 ms 0.06 mA, rising to 0.49.
- *What it is, not proven*: the LDO `U13` out of the headroom that it needs over its 3.3 V, and drawing 1.3 mA
  itself then; at 3.35 V going in and out of that as its output's capacitors charge and fall, by some 8 mV.
  The firmware is not it: the same sleep, never woken, went from the one current to the other with the supply.
  No other part's supply has been looked at, nor the LDO's output.
- *A sleep between two wakes pays it too*: 1.685 mA at 3.25 V where a cell at 3.9 V or more had 0.42.
- At each change of its voltage the source showed no current for 0.2-0.4 s. The board slept through all nine.
- *The gauge read less than the source was set to*: 3,134 mV in the first second and 3,162-3,176 later, for
  3,250. The second run says why.
- *What came of it*: the cut-off at 3.5 V and "low" at 3.6, where they had been 3.3 and 3.5 (the owner's, the same
  day; ADR 0054).

**The second run, the same day**, with the new limits (ELF `7dd3dab81...`): the source set to 3.45 V, a multimeter at
the board's own battery connector, 705 s at 10 kHz, and the card's log.

| When | The source's setting | The meter | The gauge, by the log | Current |
|---|---|---|---|---|
| awake, 68 s after the power | 3,450 mV | **3,408** | **3,404-3,406** | 47 mA |
| asleep between two wakes | 3,450 | 3,384 | | 0.410 mA |
| asleep after the cut-off | 3,450 | 3,399 | | 0.267 mA |

- *The gauge is right*, within 4 mV at 3.41 V, as within 10 at 4.23.
- *The source gives less than its setting*, 42-66 mV here, and 75 in the first run by the gauge. More at 0.41 mA
  than at 0.27 fits some 100 Ohm in its range for such currents (an inference). So **the step of the sleep's
  current is at about 3.3 V at the board**: quiet at some 3.35, set to 3.40, and unsteady under it, set to 3.35.
- *The new limit works*: `mode=critical median_mv=3402.000`, 601 s after the power, over the old one. Then the last
  frame, the SCD41 powered down, no timer, 0.267 mA.
- *Under load* the meter fell to 3.37 V for a moment, by the owner; which moment is not noted. The gauge has 3,376 mV
  too, in the first second after the power.

## The home screen in icons (phase 6, ADR 0057)

**The first run**, 2026-12-27, 19:29 to 19:44 UTC: the image with BSEC, Wi-Fi and MQTT (ELF `10c483177...`), flashed over
USB on a board that had been running; the console for the first two and a half minutes, then the card's log. The owner
tapped, held the button, and pulled and plugged the cable; the battery's interval was 600 s from Home Assistant.

- *The panel*: 42 refreshes, every one `epd_draw_error=0`. No error and no warning in the log but those that the cold
  starts before it have too, the log's own test lines and two refusals on the bus.
- *The disk*, held for by the button: the card lent at 19:31:29.42, and the redraw for it decided 0.23 s later. Ended by
  the button after 17 s, the card back at 46.46 and the redraw at 48.44, the only one of the way back: from x 286 to 598,
  the time and USB's place. So the serial port came back within the 3 s of `APP_CORE_PC_GONE_AFTER_MS`.
- *USB's icon without a terminal*: at 19:41:25 a cable plugged in, with no program at the port, was one redraw from x 546
  to 900, USB's icon and the bolt together. At 19:40:56 another plug drew the bolt alone, from x 856, in the 5 s that it
  was in.
- *The cable out*: the bolt, the bars and USB's icon in one redraw, 0.6 s after the supply was seen to change.
- *A sign that changes alone* drives its own place: touch, 36 x 35 px at x 622, four times; the cloud and Wi-Fi
  after a report, 112 x 26 at x 688.
- *On the battery*: the goodbye's report ended as `sent` 2.3 s after the cable was out, and the percentage was 95.
  Touch's sign was off before each sleep, and its redraw was decided 0.34 s after the button had woken the chip.
- *What it costs the memory*: the least internal RAM free and each task's stack are within 200 bytes of the firmware
  before it.

**The second image**, the same evening from 19:55 UTC, after the owner's look at the first: the battery and Wi-Fi in a
phone's shapes, a memory stick for the disk (ADR 0057). Up and at the broker as before, its first two redraws without an
error. *By eye*, the owner's: everything can be told apart and looks as it should -- the full battery black with its
bolt in white, the percentage on a battery from the usual distance, the memory stick, the grey names -- and on a charger
the bolt comes without USB's icon. A digit that changes leaves a trace of the one before, barely to be seen.

## The menu, on USB and on a battery (phase 6, ADR 0058)

2026-12-27, 22:14 to 23:14 UTC: the image with BSEC, Wi-Fi and MQTT, twice, over USB; the second (ELF `795b55761...`)
from 22:39:41, with the ten seconds after a tap. The console for the first minutes of each, then the card's log. The
owner tapped, pulled the cable at 22:54:25 and plugged it in again at 23:07:55.

- *The panel*: 76 refreshes, every one `epd_draw_error=0`. No error in the log but those of every cold start.
- *A change of screen* is on the glass 1.8 s after the finger's lift for the menu and 1.9 to 2.0 for home and the
  diagnostics, 22 times of 23; once 2.8 s, the tap having come while the panel was driven for something else.
- *A choice* is a partial refresh of its line, 0.35 s of driving, some 0.5 s after the tap. 14 choices, each
  `stored=ok`, and the layout chosen last was there after the second image's flash and through nine deep sleeps.
- *Left alone* on USB, the menu went home 60 s after the last touch.
- *Left alone on a battery*, opened 4 s after the button: up past the button's minute, home decided 60.0 s after the
  tap in one full refresh, and no other before the sleep. That came 1.7 s after the frame: a look at the SCD41 was due
  by then, too soon to sleep until.
- *Closed by a tap on a battery*, without the button's minute, the cable having just been pulled: a tap 2 s later opened
  it again. After the next close touch's sign was asked off 10.0 s after the frame, and the sleep followed 0.9 s later,
  with that partial refresh.
- *What it costs the memory*: every task's least stack is what it was the evening before, or more.
- *By the owner*, 2026-12-28: accepted; everything that the log does not show, by finger and by eye, works as it should.

## The three styles on the board (phase 6, ADR 0060)

2026-12-28, 10:58 to 12:33 UTC: the image with BSEC, Wi-Fi and MQTT, over USB. The console for the first quarter of an
hour, in which the owner opened the menu nine times and five of the six looks, all but the list with Air; then some
80 minutes on a battery, and USB again.

- *From a tap to the finished screen*, both full refreshes: the menu 1.78 s, nine times of nine; home on lines 1.85 to
  1.88, as a list 1.91, on cards 1.98. So the cards' two fills cost the 0.1 s, and the core's share, from the decision to
  the flush, is under 0.12 s in any style.
- *What it costs the memory*: the event loop's stack had 3,348 bytes of 8,192 left at the least, `app_main`'s its 2,992.
- *Seven choices*, each `stored=ok`; no error of the panel's, and the network and the broker as before.
- *By the owner*: the styles and the firmware accepted. The cards became the default, and the menu's first letter. The
  icons of the bar looked of three sizes, and "%" could hardly be seen: larger and bolder since.

**The second image**, 13:42 UTC: the cards first, the greys a level darker, the icons larger. Up and at the broker in 9 s,
its first two redraws without an error. The owner still saw the battery as the largest icon, the bar's things not in its
middle, and the time small beside them.

**The third**, 14:19 UTC: the bar 72 px high and not 80, its icons 44 and in its middle, the time larger. Up and at the
broker in 18 s after two failed attempts at the Wi-Fi, its first three redraws without an error.

**The fourth**, 15:14 UTC: the battery an outline with its charge apart from it, 2 px of white between the two and before
the contact. Up and at the broker in 18 s after one refused attempt at the Wi-Fi, its first two redraws without an
error. The owner accepted the battery on the glass: 2 px of white are enough there, where the other icons keep 3.

By the card's log it then ran for four minutes on USB, half an hour on a battery with the window opened, and USB again:
24 wakes by the timer, CO2 followed from 1486 ppm down to 527 and back, six more sessions, 27 redraws, 3 of them full,
none with an error, and no restart but the one that plugging USB in brings.

**The touch panel's flex pulled out of `P2`**, by accident, on the third image, at 14:21:23 UTC: on USB, in the second
minute after the flash, a read of the GT911 was refused, and 35 looks at both its addresses found nothing. The sign of
touch was crossed out 4 s later, and the sensors went on. The owner then switched the board off and put the flex back.
That is the next boot's `previous reset reason=BROWNOUT`, at 14:22:39 with `source=battery`, the only one in the card's
logs copied since 2026-12-25: the supply taken away, no fault of it. That boot found the GT911 at `0x14` where it had been
at `0x5D`, and the first tap came 8 s later.

**The fifth**, 15:52 UTC: the menu in Roboto. At the broker in 18 s after two failed attempts at the Wi-Fi, its first two
redraws without an error, 3,428 bytes of the event loop's stack left.

**The bar's icons evened out**, two more images, 16:58 and 17:05 UTC: the hand in the cloud's line, and Wi-Fi with three
arcs, 5 px and then 6 px thick by the owner's choice. The second was looked over at the console for five minutes on USB:
at the broker in 17 s after two failed attempts at the Wi-Fi, -54 dBm, all four devices on the bus, the card written to,
SNTP and the RTC, no message refused, and BSEC's IAQ with its second reading. Of its five redraws the log has four, a
full one and three partial, without an error; 3,460 bytes of the event loop's stack left.

**The bar's icons in black over grey**, 22:34 UTC (`3cddfdb-dirty`, built 22:26): what is off or out of the signal's reach in
level 11, the signs of one width. On USB, at the broker in 18 s after two failed attempts at the Wi-Fi, -62 dBm. In the
first 78 s a full redraw and five partial ones, three of them with the bar in their rectangle, without an error, and 3,460
bytes of the event loop's stack left. Eight minutes after the boot `touch_sleep` crossed the hand out by a partial
refresh, 0.9 s from the command to the glass, `rect` 32,14 660x483. What the grey looks like there, and what it leaves
when it turns black again, the log does not say.

**The bar as the owner drew it**, 23:13 UTC (`3cddfdb-dirty`; `fw` names an older build time, for ESP-IDF renews it only when
that file is compiled again): the new hand, USB, memory stick and battery (`docs/status-bar/`). On USB, an MQTT session at the
first attempt, all four devices on the bus, the GT911 at `0x14`. In the first 70 s the owner's finger opened the menu and
closed it, 1.77 and 1.97 s from the tap to the finished screen, and a partial refresh of the bar and the readings followed,
none with an error. *By the owner*: the menu's stripes are not of one weight, and a touch that is broken cannot be told from
one that is asleep. In between, by the card's log, they had it on a battery and asleep, and lent the card by the button three
times, each time ended by the button and each with its redraw: all without an error.

**The hand with three states and the menu's stripes alike**, 23:25 UTC: at the broker in 18 s after two failed attempts at the
Wi-Fi, -59 dBm. In the first 40 s a tap opened the menu, another chose the lines (`stored=ok`) and a third closed it, 1.77 and
1.86 s from the tap to the finished screen, without an error. The line across the hand has not been on the glass: it takes a
controller that does not answer.

**The cloud without its thorns**, 23:35 UTC: the owner saw a sharp corner inside it, beside the tick. At the broker in 18 s after
two failed attempts at the Wi-Fi, all four devices on the bus, its first two redraws without an error.

## The languages on the board (phase 6, ADR 0061)

**2026-12-29, 07:40 UTC**: `6f77c39-dirty`, built 02:27 local, with BSEC, Wi-Fi and MQTT, 1,547,200 bytes, on USB. Up without an
error line, all four devices on the bus, the card written to; at the broker in 25 s, after three failed attempts at the Wi-Fi at
-64 to -70 dBm. 3,460 bytes of the event loop's stack left at the first frame, as with the image before.

In the first 90 s the owner opened the page of languages three times and chose Russian, Belarusian and Ukrainian, each
`stored=ok`:

- from a tap to the finished screen: the menu 1.81-1.82 s, the page of languages 1.79, home 1.98, all full refreshes, as fast as
  the menu and home were before;
- the choice itself is a partial refresh of the buttons that change, 140 to 298 rows, 0.6 s from the tap to the glass;
- none of its redraws with an error.

*By the owner*, the same morning: everything works. What they thought of the letters' marks, the comma and the globe one by
one is not noted.

**The pictures before the menu's lines**, 07:54 UTC (`b0480a1-dirty`, 1,547,792 bytes; ADR 0058, amended). On USB, at the broker in
18 s after two failed attempts at the Wi-Fi, its first two redraws without an error. In the next five minutes the owner
opened the menu and closed it several times, by the controller's own count of touches without a failed read, and took the
pictures; the arrow back beside the title they like less.

**The menu's header and the firmware's version**, 10:13 UTC (`f47154f-dirty`, 1,554,384 bytes; ADR 0058, amended). On USB, at the
broker in 18 s after two failed attempts at the Wi-Fi, -66 dBm, its first two redraws without an error, 3,460 bytes of the
event loop's stack left at the first frame, as before. In the 34 minutes that it ran the owner's finger went through the pages,
113 events of the controller without a failed read, on the header and on the lines. *By the owner*: the version's grey a
level lighter, 11 where it was 10.

**The title "Pavetra"**, 10:48 UTC (`f47154f-dirty`, 1,554,384 bytes), with the version in that grey. On USB, at the broker in 18 s
after two failed attempts at the Wi-Fi, -64 dBm, its first two redraws without an error, 3,348 bytes of the event loop's stack
left. *By the owner*: they had meant a level darker, not lighter.

**The version's grey at 9**, 10:58 UTC (`6a20cee-dirty`). On USB, at the broker, 3,316 bytes of the event loop's stack left. It ran
eleven minutes: the owner asked for the next image meanwhile.

**The bar's icons in the menu, and the version on its line**, 11:09 UTC (`6a20cee-dirty`, 1,555,104 bytes; ADR 0058, amended). On USB,
at the broker in 25 s after three failed attempts at the Wi-Fi, 3,468 bytes of the event loop's stack left at the first frame, no
line of an error in what was read of its first 100 s, all but 20 of them. The owner's finger went through the pages, 82 interrupts of the controller without a failed
read:

- the menu is on the glass 1.82-1.86 s after a tap, the diagnostics 1.92-1.93 and home 1.97-1.98, as before;
- **an icon that changed while the menu was up**: a minute after the session began the broker's cloud got its tick there, by a
  partial refresh of 60 x 44 pixels at 706,14, that icon and nothing else.

*By the owner*, after 58 events of the controller without a failed read: the version in black, on the menu's line and on the
diagnostics; and only the icons to answer a finger, with a little room, and not the names beside them.

**The icons alone lead, and the clock on the diagnostics**, 11:21 UTC (`6a20cee-dirty`, 1,555,520 bytes; ADR 0058, amended). On USB,
at the broker in 17 s after two failed attempts at the Wi-Fi, -60 dBm, 3,460 bytes of the event loop's stack left at the first
frame, no line of an error in its first 45 s. *By the owner*, after three minutes and 49 events without a failed read: the names are to
answer again, as before.

**The names answer again**, 11:26 UTC (`6a20cee-dirty`, 1,555,440 bytes). On USB, at the broker in 18 s after two failed attempts at the
Wi-Fi, -61 dBm, 3,460 bytes of the event loop's stack left at the first frame, no line of an error or a warning in its first 40 s.

**The menu in sections**, 11:56 UTC (`df3372d-dirty`, 1,553,696 bytes; ADR 0058, amended). On USB, at the broker in 18 s after two
failed attempts at the Wi-Fi, -57 dBm, 3,468 bytes of the event loop's stack left at the first frame, no line of an error or a
warning in its first 45 s. It ran for 58 minutes. *By the owner*: beside "Screen" what the page is for, not what is chosen
there; the firmware's line at the foot; and a few words beside the diagnostics too.

**The pages described, the firmware last**, 12:59 UTC (`df3372d-dirty`, 1,554,560 bytes; ADR 0058, amended). On USB, at the broker in
18 s after two failed attempts at the Wi-Fi, -63 dBm, 3,356 bytes of the event loop's stack left at the first frame, no line of
an error or a warning in its first 35 s. In its first six minutes the owner's finger went through the menu, 99 events of the
controller without a failed read.

**Buttons, and even letters**, 14:23 UTC (`07d8ff8-dirty`, 1,555,088 bytes; ADR 0057 and 0058, amended). On USB, at the broker in 18 s
after two failed attempts at the Wi-Fi, -66 dBm, its first two redraws without an error, 3,468 bytes of the event loop's stack left at
the first frame, no line of an error or a warning in its first 45 s. In the next two minutes the owner's finger went through
the pages, back by the button at 183,32 and home by the house at 31,25 among it, 24 events of the controller without a failed read.
*By the owner*: the degree's ring is crooked too.

**The degree's ring**, 14:32 UTC (`07d8ff8-dirty`, 1,555,088 bytes; ADR 0057, amended). On USB, at the broker in 18 s after two failed
attempts at the Wi-Fi, -61 dBm, its first two redraws without an error, 3,468 bytes of the event loop's stack left at the first frame,
no line of an error or a warning in its first 45 s.

**The icons redrawn, and Roboto everywhere**, 19:48 UTC (`7033eae-dirty`, 1,544,256 bytes; ADR 0057 and 0060, amended). Flashed over
USB. Its first frame, the Wi-Fi at the third attempt and the session without an error, the touch controller at 0x14. Ten minutes
on a battery followed, button wakes and lean ones among them, and USB again. *By the owner*: the drop has lost its light, and the
palette looks like a bitten biscuit.

**The drop's light and the palette, by an update from the card**, 20:11 UTC (`7033eae-dirty`, 1,544,256 bytes), at the owner's wish
from the card and not over USB. Installed into ota_1, the restart, confirmed at its first frame; at the broker 9 s after it, at the
first attempt. The owner's finger went through the menu and chose a layout, 1.75 to 1.99 s from a tap to the finished screen.

**The diagnostics as one table, by an update from the card**, 20:25 UTC (`7033eae-dirty`, 1,545,472 bytes; ADR 0041, amended).
Installed into ota_0 in 33 s, confirmed at its first frame; at the broker 9 s after the restart. The card's free space was there
10 s after the mount and took 0 ms to count: 14,545 MB. No line of an error in its first minute but the SCD41's two refusals
that every reset has which leaves it measuring.

**The review's pictures, pixel for pixel**, 22:27 UTC (`6f3e1c3`, 1,545,408 bytes; ADR 0057, amended), with the second review's two
fixes of the diagnostics. Flashed over USB. On USB, at the broker in 24 s after three failed attempts at the Wi-Fi, -66 dBm, its
first two redraws without an error, 3,468 bytes of the event loop's stack left at the first frame, no line of an error or a warning from
its second second to its 46th. By eye it is still to be seen.

## The history of the readings (phase 6, ADR 0062)

**The first flash of the new partition table**, 2026-12-30, from 23:58 UTC the evening before. The board ran `6f3e1c3` and had nothing under
way. Flashed over USB with everything that `flash_args` names.

- *The test app*: 17 cases, 1 failure. `port_flash`'s contract passes over the partition `storage`, all nine of its checks, in some 0.13 s
  with its erasures, and a partition that there is not has no sectors. `port_storage`, which shares the flash with it, passes as before.
- *The failure is the SCD41's*, `sensor.read_after_ready_in_ms_ok` in the periodic mode, and not this branch's: neither the driver nor
  the suite has changed in it. The firmware had left the sensor measuring, the driver let it go on (`goes_on=true`), and the
  next measurement was up to 5 s away, where the suite asks eight times, 250 ms apart. The rest of the case, after an `init()`
  that starts the sensor over, passes.
- *The firmware with BSEC* (`a458c11-dirty`, 1,559,216 bytes): the bootloader lists `history` at 0x820000, `coredump` and `storage`. The
  home screen, the settings and the session at the broker in 10 s after the start, as before. The first record 5.9 s after
  the start, in slot 1 of sector 0, `history status=ok`.
- *A restart* from the console 92 s after the start, with two records made: the third, at 0.4 s, went into slot 3 of the same
  sector, so the ring's end was found.
- Of the event loop's stack 3,468 bytes were left at the first frame, and with a session 31,303 bytes of internal RAM, 27,831 at the
  least: as in the image of the evening before, 3,468, 31,387 and 27,327. The history's own 8.5 KB are in PSRAM.

**The graphs looked at**, 2026-12-30, by the owner, on the build `281cb8187`: "all excellent". That is of the look; no times were taken.

*Not seen yet*: how long a week's graph takes to read, and a record after a deep sleep.

## The report of a crash (phase 6, ADR 0063)

**A crash and a hang, provoked**, 2026-12-30, 08:44 to 08:56 UTC. The board ran `a458c11-dirty` on USB, with its card in and nothing
under way. Three builds of the firmware with BSEC (`b4ec97b-dirty`), flashed over USB, each known by the start of its ELF's SHA-256. The console's
`crash` writes to address 0, its `hang` stops the event loop. Five reports, each compared with its file on the card by hash and
decoded with its build's ELF.

| Build | What | File in `crash/` | Bytes | The dump says |
|---|---|---|---|---|
| `349913640` | crash | `2026-12-30_elf349913640.bin` | 29,988 | `console_repl` in `cmd_crash`, a store to 0x0 |
| `bff5957d8` | crash | `2026-12-30_elfbff5957d8.bin` | 29,988 | the same |
| | hang | `..._elfbff5957d8_2.bin` | 30,756 | the watchdog's words; `hac_pump` in `hang_watch_hang_if_asked` |
| `124009327` | hang | `2026-12-30_elf124009327.bin` | 30,756 | the same |
| | crash | `..._elf124009327_2.bin` | 29,988 | the first's |

- **After a hang the "crashed task" is `IDLE1`**, the one that the watchdog's interrupt stopped. The event loop is the seventh of the
  dump's threads, `hac_pump`, with its calls from `pump_task()` to `hang_watch.c`'s line that waits for ever.
- *The first build* logged two errors, `mmap: esp_mmu_map(536): paddr block is mapped already`: ESP-IDF's summary maps the partition, and the
  report had it mapped. The copy was whole all the same. They take turns since.
- *The second* showed the watchdog's reason over two lines of the log, and beside it `cause=395552 address=0xa5a5a5a5`, registers
  that no exception had set. A reason is one line since, and has no registers beside it.
- *Times*: 0.35 to 0.37 s from the command to the bootloader's first line, where a plain restart had 0.12. The card is mounted a
  second after that, the copy takes 104 to 115 ms with its lines in the log, during the boot's first refresh, which ended without an error each
  time (`epd_draw_error=0`). The flash is cleared right after it, in 18 to 35 ms.
- *The hang* restarted the board 28.6 and 29.4 s after the command, by the watchdog's 30 s from the last sign of life.
- *Memory*: with a session at the broker 27,455 to 27,499 bytes of internal RAM are free and 23,295 at the least, where the
  build before had 31,303 and 27,831. The card's task has 1,956 bytes of its stack left after a report, 2,676 without one, and
  the event loop's 3,344.
- None of the credentials that the image was built with is in any of the five.

**Without a card, and on a battery**, the same day, 10:16 to 10:48 UTC, the build `124009327`, the owner's hands at the slot and the
cable. Two reports more, compared and decoded as the five were.

- *The card out*: `sd_eject`, the card taken out, `crash` at 10:16:55. The board started with `state=no_card` and without a word of a
  report. The card was put back within the next minute, and the board found it by itself at 10:17:57: the crash told of, 29,988 bytes
  copied in 137 ms and the flash cleared 33 ms later. One file, `..._elf124009327_3.bin`, `console_repl` in `cmd_crash`.
- *On a battery*: `hang` at 10:47:28 and the cable pulled at once. The watchdog restarted the board 26 s later, on the cell
  (`source=battery`, 3,978 mV). A whole boot: the card mounted, 30,756 bytes copied in 84 ms and cleared in 22, before the first frame.
  One file, `..._elf124009327_4.bin`, `hac_pump` in `hang_watch_hang_if_asked`. Then the first session at the broker.
- *The deep sleep after it.* USB was back 54 s after the restart, before any: a session over a Wi-Fi that took four attempts, then the
  owner's finger, which opened a graph and went home. So the cable was pulled once more in the same run, at 10:55:52, and the board
  was in deep sleep 7 s later. Three wakes by the timer, each asleep again, none with a word of a report, and USB woke it at
  10:59:33 into a whole boot that found nothing to copy.
- *By the owner*, both times: the picture on the glass is whole.

*Not seen*: a board without the partition. The seven files are still in the card's `crash/`.

## The card on the screen (phase 6, ADR 0064)

**The first image**, 2026-12-30, 12:14 UTC, the build `42df715df` (`821d071-dirty`, with BSEC, 1,620,864 bytes), over USB with everything that `flash_args`
names. The card is the board's own, SD16G, 14,772 MB by the chip and 14,764 by its filesystem.

- *The start*: the first frame, then the card mounted, and the sign with it 5 s after that frame, a partial refresh. The history went on in the slot
  after its last. A new file for each sensor, since the build before had written the day's others.
- *The room* 10 s after the mount: 14,542 MB free of 14,764, in 1 ms.
- *The network*: the access point refused the first attempts, one of them with `auth_fail`, and the third, 14.8 s after the start, got through. A session, twelve
  discovery configs, SNTP, and the RTC written.
- *`sd_eject` at the console*: the log written out, both files closed and the card unmounted within 55 ms. The sign changed by a partial refresh of
  0.55 s, which took along the readings that had changed.
- *`sd_mount`*, 17 s later: the card mounted in 0.4 s, the first row in a new file after 5 s more, the sign drawn for each, the room counted anew.
- *Memory*: with a session 26,687 bytes of internal RAM free, 22,755 at the least; before this branch 27,483 and 23,295. Of the card's task's
  stack 2,656 bytes are left, of the event loop's 3,460. No resets.

**The card's page looked at**, the same day, by the owner, on the build `281cb8187`: "all excellent".

**The sign while the card is a USB disk**, the same day, by the owner, on the same build, lent to a PC for 62 s: "works properly".

*Not seen yet*, for each takes a hand at the slot or a battery: a card pulled out without a question, the card's page while it is a USB disk, and
what a wake draws of the sign.

## The network's settings on the board (phase 6, ADR 0065)

**The first image without a network in it**, 2026-12-30, 17:05 UTC, the build `247c986d5` (`9f998bc-dirty`, with BSEC, 1,625,408 bytes), over USB with
everything that `flash_args` names. The build before it, `4657f72`, had the network and the broker built in and had left nothing of them on the board.

- *Without settings* the board starts as ever: the first frame, the card, the sensors. The radio stays off, and `wifi` and `mqtt` say that there is no
  network and no broker, and which command gives one.
- *Given at the console*, through `scripts/board.sh` with each password in `$HAC_SECRET`: `wifi_set`, then `mqtt_set`, each kept within 31 ms of the
  question for its password. The console echoed neither password.
- *After `restart`*: at the broker in 18 s, at the Wi-Fi's third attempt and the session's first; twelve discovery configs, SNTP.
- *Refused*, with nothing kept: a password shorter than 8 characters, a broker that is not `mqtt://`, a `wifi_set` without a name.
- *`wifi_forget` and `mqtt_forget`* were kept, and both settings given again after them, without a restart in between.
- *The test app over the same settings*, without BSEC: **17 tests, no failures**, among them `port_net`'s contract on the kept network, 87 s, and
  `port_telemetry`'s on the kept broker, 67 s. The build with BSEC was stopped
  in BSEC's contract, which takes twenty minutes; what it had run until then had passed.
- *The firmware flashed again*, 17:27 UTC, the third image on the board since the settings were given: at the broker in 14 s, with nothing asked.
- *Memory*: with a session 24,923 bytes of internal RAM free, 21,427 at the least; the build before had 26,495 and 22,591 the same evening. The
  event loop's stack has 3,464 bytes left at the first frame, the Wi-Fi task's 2,456 at the least.

**A crash that was not meant**, 17:04 UTC, in the build before: `crash` was sent for a report of the last crash, and makes one. The board restarted by itself
and was at the broker 24 s later. Its report, `2026-12-30_elf281cb8187.bin`, is of a build with the passwords in it.

**On a battery**, the same day, 18:07:00 to 18:20:46 UTC, still `247c986d5`: ten wakes by the timer and the last by USB, no reset, no error line.
The two reports of those wakes went out with the kept network and broker, each at the first attempt, an address in 4.3-4.4 s, and in the wake of their CO2.

**An update from the card**, 18:24 UTC, to the build `1e44ebdb8` (`v0.6.0`, 1,625,408 bytes), the first with a tag for its version. Installed into ota_1
within 35 s of the disk's ejection, confirmed at its first frame, and at the broker 10 s after the restart, at the first attempt of both, with nothing asked.

*Not seen yet*: a password typed by hand.

## What an access point of the board's own takes (phase 6, ADR 0066)

**Measured before anything was built on it**, 2026-12-30, 18:49 UTC, by a throwaway command in `v0.6.0`, with `CONFIG_ESP_WIFI_SOFTAP_SUPPORT` on: the station
stopped in the running firmware, the same driver started as an access point, WPA2, for two stations, and `esp_http_server` with three sockets on it. Internal RAM
free, in bytes:

| After | Free |
|---|---|
| an MQTT session, before it | 23,807 |
| the station and the session gone, the radio off | 36,367 |
| the access point up | 29,639 |
| the web server, its stack of 4 KB in internal RAM | 22,515 |
| ... in PSRAM, the second time | 26,559 |

- So the access point in the place of the station leaves more than a session does, and the 20,263 at the least of that boot were not touched. The largest
  block stayed 15,872 bytes, 11,776 with the stack inside.
- Taken down again, it gave everything back but 150 bytes, and a second start went as the first.
- The access point's support alone costs a session 0.8 KB, 24,139 bytes free against 24,923, and with the web server 91 KB of the image.
- *Not measured*: with a phone on it, whose addresses, connections and buffers come on top.

**The access point in the station's place, by the test app**, 2026-12-30, 22:12 to 22:18 UTC, without BSEC: **18 tests, no failures**, among them the
network's and the broker's contracts over the changed adapter, 100 s and 69 s, and a new one (`tests/contract/esp32/test_net_point.c`). It opens the point under a
link that is up and closes it, four times: each time the link was back by itself 6.8-7.0 s after the opening, with the name and the password that the driver
was given at the start, so they stay in it through the change. Internal RAM: 211,539 bytes free with the point up, 221,899 with the link back after the first
time and 221,891 after the fourth. Closed with no link asked for, the radio stays off. The task's stack has 2,592 bytes left of 6,144.

**The first image that can be set up from a phone**, 2026-12-30, 22:20 UTC, the build `d9a36255c` (`v0.6.0-2-g8c5fd70-dirty`, with BSEC), over USB with everything that
`flash_args` names. At the broker 18 s after the start, with nothing asked. 23,451 bytes of internal RAM free with a session, 19,467 at the least,
against 24,923 and 21,427 of the build before. The first try, two minutes earlier, had 1 KB less: the buffers for the names that a phone asks for were there
from the start. They are in PSRAM now, and only while the point is up.

## The network set up from a phone (phase 6, ADR 0066)

The owner's phone, an Android, with the build before the one that follows: `d9a36255c`, 2026-12-30, 22:29 to 22:35 UTC.

- **The first time** the phone joined by the code in 15 s and the page opened by itself. After "Cancel" the link was back 6.8 s after the radio's start.
- **The second time the page stayed white**, "Sign in to HomeAir-6774" over it. Internal RAM: 13,567 bytes free with the phone joined, and **267 at the least**; the first time had
  left 1,327. 73 s later the card could not be written, `sdmmc_write_sectors: not enough mem`, and the recording stopped; the SCD41's went on in a new
  file 63 s after that.
- So the measurement without a phone had missed half of it. The access point itself takes 5 KB more under WPA3 than it did under WPA2 (an ESTIMATE, from two builds), a phone some 6 KB
  while it is there, and a page on its way up to 12 KB.

**With the Wi-Fi driver's buffers at Espressif's minimum**, the build `9ed20fe71`, 22:37 UTC. With a session 35,227 bytes of internal RAM free and 31,135 at the least, against
23,451 and 19,467. The link came in 4.5 to 7 s, and in 10 where the first attempt had been refused, as happened before too.

- *The owner, 22:52 to 22:58 UTC*: opened six times, and five times a phone joined. **The page came every time**, 13 times in all, 2 to 11 s after the phone had joined. Three ended by
  "Cancel", one of them before a phone was there, and three with the form.
- *Memory*: 25,063 to 25,883 bytes free with the phone joined, 11,827 at the least. The recording went on, no resets but the three asked for. The station's task has
  2,308 bytes of its stack left.
- *Saved with nothing changed*: both passwords kept as they were, the restart 6 s after the form, the session 10 s after it.
- *Saved with a wrong password*: the first refusal 6 s after the restart, the second, which is what the page "Network" waits for, after 16. The access point was then opened without a
  session under it, and the right password given: a session 15 s after the form.
- *What a phone does that the plan had not*: it asks for the page two or three times by itself, and once more after the form, which it gets the last page for.

**The test app with the fewer buffers**, 22:59 to 23:04 UTC: 17 of 18 passed, `port_net`'s contract, `port_telemetry`'s and the access point's among them, the link back in 6.8-7.0 s four
times. `port_sensor`'s failed for the SCD41's periodic mode, `found_measuring=true goes_on=true`: a sensor that the firmware had left measuring, for which the suite does not
wait long enough ("The history of the readings"). The run of an hour before, with the old buffers, had found it idle and passed.

**The build that stays**, 23:04 UTC: `59967568a` (1,748,336 bytes), which differs in the web server's stack, 6 KB in PSRAM, and in saying at each page what is left of it. With a session 35,263 bytes free and 31,279 at the least.

- *The owner's phone, 23:08:49 UTC*: joined after 11 s, the page asked for twice and sent. The web server's task has 3,176 bytes of its 6,144 left once the page is sent; internal RAM 13,167 at the least.
- **The ten minutes to their end**: nobody touched it, and it closed by itself at 23:18:49, 600 s after it was opened, the phone still there. The link was back 7 s later and a session with
  it. No error in the log but esp-mqtt's three.

*Not seen yet*: an iPhone, a phone without WPA3, a second phone beside the first, the set-up on a battery, and a board that has no network at all.

**`v0.6.1` from the card**, 2026-12-30, 23:42 to 23:45 UTC: the tagged build, `0109d1d3d`, over `59967568a`, copied to the lent card and ejected.
- It installed at the mount, restarted and confirmed itself at its first frame. The network, the broker and both passwords are the ones of before, and nobody gave them again.
- *The station found the access point at its third attempt*, 14.7 s after the radio's start (`failed_attempts=2`), -68 dBm. The same came between 27 and 30 December, before the
  driver had its fewest buffers, so it is none of theirs. The session was up 0.2 s after the address.
- *That session*: fourteen messages, all acknowledged, none refused by the queue.

## Firmware over the network (phase 6, ADR 0067)

The question: whether the board checks the owner's signature, fetches an image over HTTP into the slot not running and restarts into it, and what that
takes of its memory.

**The test app**, 2026-12-31, 09:45 to 09:50 UTC, without BSEC: 19 of 20 passed. The one that failed is `port_sensor`'s for the SCD41's periodic mode, the sensor being found
measuring right after the firmware ("The history of the readings").
- *New in it, the signature's check*: 306 ms for a good one. Those of OpenSSL's were taken, one with a number that begins with a zero among them; another text, a shorter one, another key, a changed
  signature, one of zeroes and a key that is no point of the curve were not.

**The firmware with it**, 09:52 UTC, `cacb258f7` (1,775,392 bytes, BSEC): the branch's code, called v0.6.90 for the trial, with a command at the console that hands an offer over as the core does.
- A session began with 16 messages and three subscriptions, all acknowledged, nothing refused by the queue: the ACL's `homeassistant/+/%c/#` covers the new entity. 0.2 s later the reporter said that no newer firmware
  is offered, which is what an empty topic is to say.
- *Memory*: 33,823 bytes of internal RAM free with the session, 29,955 at the least, where the build of the morning had 35,263 and 31,279.
- *An offer with one bit of its signature changed*: refused 2.0 s after it was asked for, the screen's first frame and the check in it, and not one request reached the server. The home screen came back by itself.
- *A good offer whose server does not answer*: given up after 10.9 s, `step=open`, twice, and the second try began as the first had. The readings went on, and so did the session.
- *The task's stack*: 2,740 of 6,144 bytes left so far, the signature and the log's lines in it, and no byte written to the flash yet.
- **Nothing was fetched.** The server ran in WSL, and Windows' firewall lets nobody in from the home's network (`DefaultInboundAction: Block`). `scripts/offer_firmware.py` has the rule that opens its
  one port, which an administrator has to give.

**The rule was given, and changes nothing**, 13:17 UTC: `LocalRulesDisallowed` is its state, for the PC's policy allows no firewall rules but its own, and the board gave up after 12.0 s as before (`step=open err=28674`). So nothing
is served from this PC: the image goes to the Pi.

**From the Pi, and written as it came**, 13:21 UTC, the server a small script on the broker's machine, the trial's command at the console for the button:

- *Broken off half way*: 887,696 bytes took 45 s, and then `step=read err=260`, the page of the failure and home again.
- *A whole one*: given up after 222.9 s, `step=read err=263`, ten seconds without a byte. The radio lost one ping in five that afternoon, at -66 to -69 dBm. No reading was on the glass for the 3 min 43 s.

**What it was**: the same image, fetched by the same client and task, into nothing, into PSRAM and into the slot, 18 s at the most each:

| Into | Modem sleep | KB/s | The longest silence |
|---|---|---|---|
| nothing | on | 357 | 27 ms |
| nothing | off | 366 | 21 ms |
| PSRAM | on | 331 | 311 ms |
| the slot | on | 22.1 | 3,146 ms |
| the slot | on | 17.9 | 4,953 ms |
| the slot | off | 6.5 | 7,705 ms |

A sector takes 58 ms to erase and write, and no packet is taken off the radio meanwhile. The radio's sleep has no part in it. It was the owner who asked, during the first try, whether it was wise to fetch and to write at once.

**Whole into PSRAM, then installed**, 13:34 UTC:

- *A whole one*: fetched in 6.0 s, written and read back in 29.8, 38 s from the command to the restart, and confirmed at its first frame. The least internal RAM free 9,811 bytes, the task's stack 2,740.
- *Broken off half way*: found after 4.3 s, `step=open err=260`, and the slot not touched. The stack 2,668.
- *With another hash, signed*: fetched, written, and refused, `step=hash`, after 37.3 s.
- The build that stays: ELF `5969bf896`, the branch's own, with 34,311 bytes free with a session and 30,139 at the least.

**The owner's finger**, 14:07 UTC, the branch's build on the board and the offer from `scripts/offer_firmware.py` over the broker, with `--url`: heard at once, the page with its button, and 39 s from the tap to the restart, 6.0 of them fetching and 30.4
writing. Confirmed at its first frame; 10,179 bytes of internal RAM free at the least.

**Home Assistant's button**, 14:10 UTC, the same build and offer: the command heard at once (`understood=true kept=false`), fetched in 7.4 s, 41 s from the command to the restart, confirmed, and in the next session `no newer firmware is offered`. 8,731 bytes
of internal RAM free at the least, the task's stack 2,696. So the ACL lets Home Assistant's user write the command.

**The build that stays**, 14:15 UTC: `74e99d2ae` (1,776,064 bytes), with that stage and one line less in the log. 34,307 bytes free with a session, 28,599 at the least.

**The first release over the network**, by 15:14 UTC: `v0.6.2` (ELF `86adf473c`, 1,776,064 bytes, BSEC), built from its tag, put on the Pi's web server, which is a service there since, and offered by the
owner. The board runs it, `valid`, with the build before it in the other slot; its session began at the first attempt, 18 messages acknowledged and none refused.
- *The screen's stages*, seen by the owner: "Checking image" and "Downloading firmware" were both 1 / 4. Since then the fetching alone is an update's first step over the network, from the first frame on. Not on the board yet.
- *The offer is still at the broker*, and nothing of it shows: a board that runs `v0.6.2` has no use for it, as v0.6.91's had none in the afternoon's session after its installation.

**The second release**, by 15:53 UTC: `v0.6.3` (ELF `f433b0981`, 1,776,048 bytes, BSEC) runs, `valid`, `v0.6.2` in the other slot; a session at the first attempt, 24 messages acknowledged, none refused. Over the network, on USB, by the owner.

**The fetching with a bar of its own**, 16:06 UTC: `v0.6.4` (ELF `7533591fe`, 1,778,480 bytes, BSEC) fetched and installed by the branch's build `84d79d07e`, flashed over USB before, since the screen of an update is the older firmware's. By the owner's tap.
- *The bar*, seen by the owner: five steps of the fetching, one every 1.52 s, some 0.52 of it the redraw, during which nothing is fetched. Nothing was drawn between the screen's first frame and the first of them, so the
  fetching is the stage from the beginning, and no checking comes before it.
- *What it costs*: 8.2 s for the image, 5.6 of them without the redraws, so 4 KB at a time are as fast as all in one call was. 41 s from the tap to the restart, where it was 39.
- *Memory*: 10,335 bytes of internal RAM free at the least, where the whole images before it had left 8,731 to 10,179; the task's stack 2,748.
- Confirmed at its first frame, 2.8 s after the restart, and in the next session `no newer firmware is offered`.

**The fourth release, and the first through the menu in tiles**, 2027-01-01, 16:08 UTC: `v0.6.5` (ELF `8e0dd1eed`, 1,781,904 bytes, BSEC) in place of `2d52637be`, on USB, by the owner.
- The offer came 4 s before the menu was opened, so its second page was drawn with it. From the menu to the installation it took three taps in 4 s: the arrow, the tile, the button. The tile with the offer looked right to the owner.
- 8.5 s for the image, 41 s from the tap to the restart, confirmed 2.8 s after it, a session 10 s after it, and `no newer firmware is offered` in that.
- *Memory*: 10,995 bytes of internal RAM free at the least while it came in, the task's stack 2,748; with the new one's session 32,995, and 28,899 at the least.

*Not seen yet*: an update on a battery.

## The menu in tiles (phase 6, ADR 0034, 0058 and 0062, amended)

2026-12-31, 21:21 UTC: `v0.6.4-2-g592d3aa-dirty` with BSEC, ELF `3e3ab0ded`, 1,782,032 bytes, flashed over USB in place of `v0.6.4`, which stays in the other slot.

- *It starts and does what the one before it did*: the card, the network and a session at the first attempt within 16 s of the start, the first reading drawn by a partial refresh.
- *Memory*: 32,827 bytes of internal RAM free with a session, 28,767 at the least, where the firmware that first came over the network had 33,823 and 29,955.
- *The event loop's stack*: 3,348 bytes left at the least before any page was opened.

**The owner goes through the menu**, 21:32 to 21:40 UTC, on USB: 104 taps recorded, 45 of them to another screen, every page but the firmware's; 40 s of it are not in the PC's log, only in the card's. From the finger's lifting to
the glass at rest:

| | Changes | ms |
|---|---|---|
| Home to the menu or a graph, full | 5 | 1,905-1,908 |
| Back home, full | 5 | 1,996-2,008 |
| Page to page, partial | 34 | 1,177-1,311, half of them under 1,238 |
| ... and one tap that came while a new reading was being drawn | 1 | 2,047 |

- *So a page takes 1.2 s and not 1.9*, some 0.1 s more than the simulator's model of the panel alone.
- *The longest visit had 85 partial refreshes in a row*, periods and steps of the graphs and choices of units among them, before the way home took them away with a full one.
- *Every choice was stored*: two of the layout, twelve of the units.
- No error and no warning in the log, and in what was recorded the event loop's stack fell no further.

**The firmware's tile leads to its page always**, 21:45 UTC: ELF `2d52637be`, 1,781,904 bytes, flashed over USB in place of the one before it, of the same version's name. 32,847 bytes of internal RAM free with a session, 28,787 at the least.
The owner opens that page without an offer at once, 0.86 s after the tap, and then the graphs, the sensors and the network: the event loop's stack stays at the 3,324 bytes left that it had before the first of them.

**What stays on the glass**, by the owner's eye: traces of the pages before. The first answer, that evening, was that there were none, and the next day's corrected it. They show most on the graphs, as stripes from the vertical marks and from the curve
itself. They do not hinder the reading, so the number of partial refreshes stays without a bound.

*Not seen yet*: the firmware's page with an offer.

## CO2 on a battery, and why it is less smooth (ADR 0052)

2027-01-01, 01:02 to 15:47 UTC, 14 h 45 min on a battery with the menu in tiles (ELF `2d52637be`), from the card's log and recordings. The owner saw in the graphs that the signal is rougher than on USB, and not only further apart.

**The run itself**: nothing failed.

- 543 wakes, 540 of them by the timer and three by the button; 218 measurements of the SCD41 and 177 of the BME680, 338 looks, of which 9 found the room changed; 50 reports, each with its session at the first attempt.
- 146 partial redraws in wakes and visits together, pages of the menu left out, and 18 full ones. Of the partial, CO2 asked for 69 and IAQ for 37.
- The cell went from 4.154 to 4.136 V. By the charges of `board_notes.md` the run took some 2.5 mA, an ESTIMATE, three visits of 1 to 4 minutes among it.
- USB put in at 15:47 woke it with its state kept; a session 7 s later; the RTC 1.2 s behind SNTP after the night and the day.

**Only CO2 is rougher.** How far a reading is from the line between its two neighbours, five minutes apart each, as a standard deviation of one reading:

| | USB, 22:30-01:00 | Battery, 01:30-05:50 | Battery, 10:00-15:45 |
|---|---|---|---|
| CO2, ppm | 9 | 28 | 30 |
| Temperature, C | 0.009 | 0.005 | 0.013 |
| Humidity, % | 0.10 | 0.03 | 0.11 |
| Pressure, hPa | 0.03 | 0.05 | 0.04 |
| IAQ | 3.1 | 3.0 | 4.2 |

The BME680 is measured every 300 s on both, so nothing of it was to be expected. Over all the recordings kept since 2026-12-25 CO2 has 6 ppm in the median quiet hour on USB, 20 of them, and 27 on a battery, 23.

**It is the sensor's single shot, and not the room, the supply's sag or this firmware's arithmetic.**

- The night had it as the day did, with a level that hardly moved; 15 of 51 steps passed 50 ppm and none 100.
- It goes with nothing that the same shot measured: the correlation with its humidity is 0.04 and with its temperature 0.12. Breath would bring humidity with it. That was the guess of 2026-12-26 ("The battery mode on the board"), and it explains little of this run.
- On USB two readings 5 s apart differ by 1 ppm, far less than the sensor's repeatability of 10. So the periodic mode gives a smoothed value; its datasheet has 60 s for its response. Shots of 30 ppm each, smoothed over 60 s at one every 5 s, would scatter by some 6, which is what USB has.
  An inference: Sensirion does not write what the sensor does inside.
- Sensirion names it itself: "To reduce noise levels, the I2C master can perform several single shot measurements in a row and average" them (datasheet v1.7, 3.11), and fewer measurements have more noise (operation guide, 4.4).
- Not ruled out by a measurement: a part that the supply has in it. A shot takes its current from a cell here and from a PC there, and single shots on USB have not been recorded.

**What averaging would take**, by a simulation over this run's course of CO2, smoothed, with 30 ppm put on each shot; ESTIMATES:

| Shots in a row at each measurement | Scatter, ppm | Redraws for CO2 in the run | Reports | The shots cost, mA | Left after fewer redraws and reports |
|---|---|---|---|---|---|
| 1, as now | 30 | 60 | 21 | | |
| 2 | 21 | 38 | 17 | 0.19 | some 0.11 |
| 3 | 17 | 31 | 17 | 0.38 | some 0.28 |

Two shots in a row would also halve the days that the self-calibration counts, so its two periods would have to be doubled (operation guide, 4.2.2), and its EEPROM would be written twice as often.

**Left as it is.** A mean over several measurements five minutes apart was refused by the owner beforehand: a room really changes in that time, and an airing would be seen ten minutes late. Shots in a row would not have that fault, and are what to build if the scatter
is ever in the way.
