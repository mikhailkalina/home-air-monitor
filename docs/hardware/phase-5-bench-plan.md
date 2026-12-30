# Phase 5: what to measure before the power work

Started 2026-11-07, rewritten 2026-11-29 at the owner's request: the goal is not to
learn every detail of the board but to know enough to make the firmware draw less.
So the plan is one recording -- a probe image that runs every state and action the
firmware could use, each labelled, while a Power Profiler Kit II records the current
-- and a short list of other checks, each with the decision it serves. The earlier
step-by-step version is in this file's history (2026-11-22).

## Known already (2026-11-29)

- **The cells**: bare 18650s, SINC ISR18650, about 2,500 mAh each (the owner's
  measure), reused, **no protection circuit** -- and the board has none either.
- **`Q3` does not bypass the charger**: with USB and no cell, `PY2` reads 4.23 V with
  the firmware running and with RST held alike -- the charger's float, not `VBUS`
  less `D8` (2026-11-22). Weeks with USB and a cell at 4.22 V agree.
- **The gauge reads what a meter does**: 4,226 mV against 4.23 V (2026-11-22). **On
  USB it cannot tell a full cell from no cell**: the charger holds the node at 4.22 V
  either way, so the bar shows a battery that may not be there until G1.
- **The RTC's backup cell holds** (an MS412FE, 2026-11-22 to 29): 2.98 V right after
  USB was removed, 2.83 V two hours later, 2.57 V after four days unpowered -- far
  above what the RTC needs. The 23 minutes lost across the cut of 2026-10-28 were not
  a flat cell.
- **The RTC's CLKOUT runs**: the driver never writes `CLKOUT_control`, so it puts out
  32.768 kHz from power-on into its pull-up (`board_notes.md`, "The RTC"). If that
  pull-up is on `VDD3V3`, it costs current whenever the board is powered, deep sleep
  included: a firmware change of one register, if the recording says it is worth it.
- **Parts**: the RTC is a BM8563; `P4` is fitted with `R23` and `R26`, so IO48 and
  IO45 reach `P8` pins 21 and 23 (continuity, 2026-11-22).
- **Today's firmware on a cell**: 4,230 to 3,940 mV in its first 54 minutes, ADC2
  never refused beside Wi-Fi (2026-11-08). Nothing on the board has had its current
  measured.

## The recording (one session, about 40 minutes)

**What the owner does**:

1. Copy the probe image (`build-probe/home_air_monitor.bin`) to the card's root (the
   USB disk, as any update) **with no cell connected**. It installs and the board runs
   as usual: nothing is measured until a power-on.
2. Unplug USB. Wire once: the PPK2 in **ampere mode** between the cell and `PY2` --
   cell `+` through a **1-2 A fuse** to `VIN`, `VOUT` to `PY2`'s `+`, the cell's `-`
   to `PY2`'s `-` and a PPK2 `GND`; the logic port as below.
3. In the Power Profiler app (v4.4), **before anything reaches `VIN` or `VOUT`**:
   "Ampere meter", not "Source meter" -- the blue dot on it, no "Set supply voltage"
   slider, which only Source meter shows: in Source meter the PPK2 drives `VOUT`
   itself. "Enable power output" on (Ampere meter turns it on; off, `VOUT` is dead).
   100,000 samples per second; "Sample for": the unit "minutes", then 60 -- it stops
   by itself. The digital inputs are recorded with every sample; "Display options",
   "Digital channels" only shows them. Start. Connect the cell, and a few seconds
   later `PY2` to the board: those seconds are the logic port's own draw from `VOUT`,
   which the rest of the trace includes. The board runs the usual firmware for 5
   minutes (step 0), restarts into the program and runs it alone, about 30 minutes;
   the panel names each step, asks for the card at the optional last one (skipped
   after 2 minutes without the button), and says "Done" at the end. The next power-on
   boots the usual firmware; to run the program again, hold the button while powering
   on.
4. Once it stops, "Save / Export", `.ppk2` (about 2.2 GB for the hour; while it runs
   the app writes to the "Temp disk" folder, and offers the session back if it
   crashes). Unplug `PY2` and the cell -- only then USB -- and copy the card's `log/`
   off (a card reader, or the button held 2 s for the USB disk) and the usual image on.
5. Send the `.ppk2` file and `log/`. I read them: each step's current and each
   action's charge, from the trace's marker windows matched to the log's lines.

**The logic port** (six wires, nothing soldered): its `VCC` is the inputs' reference,
not a supply -- an input reads high above 0.65 x `VCC` and low below 0.35 x `VCC`, and
`VCC` must hold 1.6-5.5 V through the whole recording. `P8` has no 3.3 V pin, and the
switched `3V3` on `P5` goes down in the probe's rail-off steps, so it goes to the PPK2's
own `VOUT` by a short jumper, or to `PY2`'s `+`, the same node: the cell's voltage,
which puts the high threshold at 2.7 V at most, below the S3's 3.3 V. Its `GND` to `P8`
pin 6, and

| Input | `P8` pin | GPIO | High while |
|---|---|---|---|
| D0 | 24 (`CS`) | IO39 | a step's measured window |
| D1 | 21 (`MSIO`) | IO48 | pulses at a step's start: its number plus one, 2 ms each; one pulse as each wake from deep sleep starts |
| D2 | 8 (`RX`) | IO44 | the panel is driven |
| D3 | 10 (`TX`) | IO43 | the radio is busy on purpose: starting, joining, a session's start, a publish to its PUBACK. The ROM also prints on it at every boot: a burst there marks a boot |

Not IO10 (`P8` pin 19): G1 takes it. **Never IO45** (pin 23, printed `SCL`): it
straps the flash voltage at reset, and the PPK2's inputs pass through an
auto-direction translator whose hold on an undriven line is not known.

**Rules**: USB stays out while the PPK2 is wired in -- with `VBUS` the charger drives
current back into the PPK2's output, which it cannot measure and may not survive.
The fuse stays in: a bare 18650 shorted across the tap's ends delivers tens of amps.

**The program**, in its order (each state 60 s, each action five times):

| # | Step | What it settles |
|---|---|---|
| 0 | The usual firmware as it runs every day, 5 minutes, then a restart into the steps | The "before" figure: today's average on a cell |
| 1 | Awake, radio off, `PWR_EN` high, sensors idle | The awake floor |
| 2 | 1 with the sensors measuring as today (SCD41 periodic, BSEC every 3 s) | What continuous measuring costs |
| 3 | 1 with automatic light sleep (`esp_pm`, 80-160 MHz) | Whether the awake floor can drop to a few mA |
| 4 | Wi-Fi associated, idle: modem sleep as today, then max modem sleep with automatic light sleep | Staying associated against joining for each report |
| 5 | 4 with an MQTT session, a state a minute | The same, with the broker |
| 6 | Awake, radio off, `PWR_EN` low, the bus released | The panel's HV rails and the sensors' rail: step 1 minus this |
| 7 | Actions: a full refresh; a partial one; an SCD41 single shot; a BME68x forced measurement (this driver's heater profile); a card write from cold -- mounted, the log written, unmounted | Each action's charge: the energy model's terms |
| 8 | A report from cold: radio started, joined, an MQTT session as the reporter makes one, closed, radio stopped | A battery wake's Wi-Fi window: decision 7 |
| 9 | `PWR_EN` raised and dropped, ten times | The inrush a wake that redraws pays, and whether a cell's supply sags into a brownout |
| 10 | Light sleep, `PWR_EN` high, then low | Against 12 and 13: what deep sleep saves |
| 11 | Deep sleep, `PWR_EN` high (IO12, IO13 held) | Deep sleep keeping the sensors powered |
| 12 | Deep sleep, `PWR_EN` low, touch asleep, RTC CLKOUT on | The floor as the firmware would leave it today |
| 13 | 12 with CLKOUT off | What one register write saves |
| 14 | 13 with the touch awake | What sleeping the GT911 is worth |
| 15 | *Optional, last*: the panel asks for the card to be taken out and the button pressed, then 13 again | The card's idle current, on a rail nothing switches: decision 6 |

And at each wake from a deep sleep, from the current's rise to D1's pulse: what a
reboot costs (decision 5).

## The second recording (about 12 minutes)

Built 2026-12-19 after the first (ADR 0042, amendment): program 2, the floors.
The wiring and the app's settings are the first's; what changes for the owner:

1. Copy the image to the card's root on USB as any update. It installs and runs as
   the usual firmware: **on USB it never starts a run** (G1).
2. Unplug USB. In the app: Ampere meter, "Enable power output" **off**, Start. Then
   "Enable power output" on: that power-on starts the run, no button needed.
3. The panel names each step. At the last it asks for the card: **take it out and
   press the button** this time -- the card's idle current is the step's point. The
   board sleeps a minute, wakes and says "Done".
4. Pull `PY2`, 5 s, Stop, Save `.ppk2`. Cell off, the card back in, USB, `log/` off.

| # | Step | What it settles |
|---|---|---|
| 1 | Awake, rail down, four windows of 30 s: as left; the panel's data bus low; its clocks low too; the markers low | Who feeds the rail's domain with the rail down -- the first run's 37 mA |
| 2 | Idle 30 s, then the SCD41 every 5 s alone, 60 s | The SCD41's periodic cost, which the first run lost |
| 3 | A battery wake's measurement, three times: rail up, both sensors from power-on, a single shot and a forced measurement, rail down; automatic light sleep | What one measurement costs with the sensors on the rail -- and without it, by subtracting the rail |
| 4 | Light sleep, rail down, the panel's pins low: CLKOUT on, then off, 60 s each | The light-sleep floor, and CLKOUT on a floor that can show it |
| 5 | Deep sleep, rail down, the panel's pins low and held, CLKOUT on, 60 s | The deep-sleep floor: decision 5 |
| 6 | 5 with CLKOUT off | The same, for decision 12 |
| 7 | 6 with the card taken out | The card's idle current: decision 6 |

**Recorded 2026-12-21** (`board_log.md`, "The power probe on the board", second
run): all but step 4's second window and step 6, each cut by a reset at a rail
rise -- the run's main finding, with the floors.

## The third recording (about 25 minutes)

Built 2026-12-22 (ADR 0042, third amendment): program 3, the rises. Before it, if
the owner does them: the 100 uF on `VDD3V3` and the sensors' `V` moved there (other
check 4); the probe finds whether the sensors moved and skips what needs them. The
wiring and the app's settings are the second's; nothing to do during the run:

1. Copy the image to the card's root on USB as any update. On USB it never runs.
2. Unplug USB. In the app: Ampere meter, "Enable power output" off, "Sample for" 40
   minutes, Start; then "Enable power output" on: the power-on starts the run.
3. The panel names each step; a reset during the rises redraws step 1 and the run
   carries on by itself. "Done" at the end.
4. Pull `PY2`, 5 s, Stop, Save `.ppk2`. Cell off, USB, `log/` off the card.

| # | Step | What it settles |
|---|---|---|
| 1 | 30 rises of the rail, each after 30 s down with the panel's pins low: plain, and pre-charged through CKV/STH/CKH for 20 and 300 ms, interleaved; each reset counted by its reason | Whether the capacitor is enough, and whether firmware's pre-charge makes it so: decision 3 |
| 2 | A battery wake's measurement with the rail down, the sensors on `VDD3V3`, three times | Against 464 mC with the rail: the energy model's measurement term |
| 3 | Deep sleep, rail down, pins low and held, CLKOUT off, the SCD41 idle | The floor with the sensors on `VDD3V3` |
| 4 | 3 with the SCD41 powered down | The SCD41's idle current: whether the battery mode powers it down |

**Recorded 2026-12-22** (`board_log.md`, "The power probe on the board", third
run): every step, no fault; 30 rises, not one reset.

## The fourth recording (about 6 minutes)

Built 2026-12-24 (ADR 0053): program 4, the wakes. What a wake from deep sleep costs once
the boot is lean, before the battery mode is held to it. The wiring and the app's settings
are the second's; nothing to do during the run:

1. **Flash the image over USB, with its bootloader**: half of what is measured is a setting
   of the bootloader's, which an update from the card does not carry. With no cell
   connected, as always with USB. On USB it runs as the usual firmware.
2. Unplug USB. In the app: Ampere meter, "Enable power output" off, "Sample for" 10
   minutes, Start; then "Enable power output" on: the power-on starts the run.
3. The panel names the two steps; between them, a minute each, it shows nothing new.
   "Done" at the end.
4. Pull `PY2`, 5 s, Stop, Save `.ppk2`. Cell off, USB, `log/` off the card.

| # | Step | What it settles |
|---|---|---|
| 1 | 20 deep sleeps of 3 s, the rail down, pins low and held, CLKOUT off; each wake goes back to sleep as `app_main()` begins | The wake's own cost, against 44-47 mC with the boot of before; how much of it is ESP-IDF's |
| 2 | The same, each wake starting the bus, reading the RTC and taking a look at the SCD41 (`measure_single_shot_rht_only`) | The dynamic mode's look: on by default only if it costs about 8 mC |

**Recorded 2026-12-24** (`board_log.md`, "The power probe on the board", the fourth
program): both steps, no fault. 4.7 mC a bare wake, 7.1 with a look, 0.39-0.42 mA between.

The log has both in a line each, `probe: power probe: wakes`: the wakes, the time from the
timer to `app_main()` (`boot_us`, its least and most), the part of it after the bootloader
(`of_it_app_us`), and the looks answered. **Success**: `wakes=20` in both, `looks_ok=20` in
the second, `boot_us` a small part of the 0.8 s the third recording showed. The charge is in
the trace. With `boot_us` still near 0.8 s, the old bootloader is on the board.

## Other checks, and why

1. **G1, USB sense** (two resistors, `board_notes.md`, "The battery path"):
   `P8` pin 2 (`VBUS`) - 10 kOhm - pin 19 (IO10) - 12 kOhm - pin 20 (GND), the 12 kOhm
   standing between the two neighbouring holes; pin 6 is the logic port's. Any pair of
   about 0.545 does (82k/100k, 47k/56k): read digitally from 4.54 V of `VBUS`, and by
   ADC1 within its calibrated 2.9 V up to 5.3 V (`board_config.h`). *Why*: the
   firmware must know it is on a battery to switch to the battery mode by itself, and
   the bar must stop showing a full battery on USB. Without it the mode is a setting.
   Any time; after it, pin 19 reads 2.6-2.85 V with USB (0.545 of `VBUS`) and 0 without.
2. **Nothing to do for the RTC's lost minutes**: every boot after a power cut logs
   `net_time: rtc against sntp rtc_minus_sntp_ms=`, and the card keeps it. *Why*: it
   decides whether a cold boot on a battery, before Wi-Fi, may show the RTC's time as
   true (decision 10). Deep sleep never cuts the RTC's supply, so it does not touch
   the battery mode itself.
3. **The discharge run moves to the end of phase 5**: a full cell to the cut-off with
   the optimised firmware, the log's millivolts once a minute and the PPK2 counting.
   *Why*: it checks the autonomy against the energy model and gives the gauge its
   table. Run now, it would measure a firmware about to change.
4. **Solder only if the recording asks**: the sensors' power to `VDD3V3` if step 1
   minus 6 is milliamps and the battery mode keeps the sensors powered between wakes;
   bulk capacitance on `VDD3V3` if step 9 shows a brownout or a deep sag. **Both
   asked for since 2026-12-21** (the second recording: 11 resets in 12 rises).
   Where, proposed to the owner the same day: a 470 uF 6.3 V aluminium polymer
   capacitor across `C2` (4.7 uF, `U3`'s decoupling beside its pin 16) -- `+` on
   its `VDD3V3` pad, `-` on its ground pad or into `P8` pin 39 (`GND`), the body
   glued down; `VDD3V3` holds about 59 uF today, the switched rail about 32
   (`board_notes.md`, "Capacitance on the 3.3 V rails"). The owner has 100 uF at
   most: one makes the step about 0.55 V (to about 2.75 V, 0.3 V above the
   detector), two in parallel 0.36 V, three 0.27 V -- ESTIMATES from nominal
   values, worse for a ceramic under bias; an ordinary electrolytic's ESR slows
   it, so it helps from tens of microseconds on, not in the first few. A
   rise test in the next probe settles whether it is enough; the sensors' `V` wire moved from `P5` pin 1 to the
   same `+`, their `G` unchanged. Checked with a meter first: 3.3 V there with RST
   held, while `P5` pin 1 reads 0. Why polymer: low ESR, no tantalum's surge
   failure on a stiff rail. Why 470 uF: the rise's first 0.1 ms takes about 75 uC
   beyond what flowed before, so 470 uF holds the sag to about 0.16 V even if the
   LDO supplies none of it (an ESTIMATE); larger slows `VDD3V3`'s rise at power-on
   against `EN`'s RC. What follows for the firmware: the sensors keep their power
   through RST and with the rail down (the drivers already stop or reset them at
   init); the SCD41 idles between single shots unless sent `power_down`; the bus
   is no longer clamped by unpowered sensors while the rail is down.

**Dropped, and why**: the charge-current test (the readings without a cell settled
`Q3`); the supply sweep (the cut-off is set by the cell's own limit, about 3.3 V,
above anything the board needs, and the gauge already agrees with a meter); brownout
counts on USB (they do not bear on a battery, and step 9 covers the cell); every
hand-taken current reading (all in the recording).

## Decisions the firmware needs (the owner's)

| # | Decision | Settled by | Recommendation now |
|---|---|---|---|
| 1 | `Q3`: leave it or remove it | the readings without a cell | Leave it |
| 2 | How the board knows it is on a battery | -- | G1, **soldered and read** (`usb_sense` 0 on the cell, 1 on USB, 2026-12-19) |
| 3 | Whether a wake that only measures raises `PWR_EN` | both recordings | **The rail costs 58-64 mA**; down, CKV, STH and CKH must be driven low or 32.5 mA back-feeds it (2026-12-21). A measurement with the sensors on it costs 464 mC, about 370 of it the rail. A rise after it had really been down reset the chip 11 times in 12 on the bench -- **none in 30, and none at three boots, since the owner's rework** (2026-12-22: 100 uF on `VDD3V3`, the sensors moved there). **Up for redraws alone**: a measurement with the rail down costs 93 mC against 464 with it. No pre-charge: it gained nothing |
| 4 | "Charging" on the screen | -- | A plug mark from G1; the charger's LEDs stay unread |
| 5 | Deep or light sleep between wakes | the three recordings, and the fourth | **Deep**: 0.81 mA with the sensors on `VDD3V3` and the SCD41 idle, 0.68 with it powered down (2026-12-22), against light sleep's 2.9-3.1; 0.39-0.42 on 2026-12-24. A lean wake costs 4.7 mC in 0.11 s, against 44-47 |
| 6 | The card on a battery | the second recording | A write costs 3 mC warm, 11 from cold: batch them. Idle, with CLKOUT, 0.19 mA in deep sleep; the two are not told apart (step 6 skipped by a reset). Leave it in |
| 7 | The Wi-Fi window | steps 4, 5, 8 | **Join per report**: one costs 325 mC, what staying associated costs in 48 s. Every 5-15 minutes, sooner for a change past the deltas |
| 8 | The autonomy to aim for | the energy model from the recording | -- |
| 9 | A cut-off below 0 % | the cells (no protection) | **Required**: at about 3.3 V (3.5 since 2026-12-25, ADR 0054) a last frame, then deep sleep with no timer |
| 10 | The RTC's time after a cold boot, before the network | the logs, as cuts come | Shown as unsure until SNTP if a cut loses time again |
| 11 | Automatic light sleep while awake | step 3, 4 | **In every mode**: 35 mA off the awake board, 39 off an associated link |
| 12 | The RTC's CLKOUT off | both recordings | Off at every boot: one register; with the card, at most 0.19 mA on a 1.2 mA floor |
| 13 | The touch controller on a battery | steps 13, 14 | Asleep between interactions: awake costs 5.0 mA; the button wakes the screen |

The recording's figures and how they were read: `board_log.md`, "The power probe on
the board", first run.

## The probe image

`docs/adr/0042-the-power-probe.md` has the design; `apps/firmware_esp32/main/bench/power_probe.c`
the program. Built in a directory of its own, with BSEC as the board runs it; the
network and the broker are those kept on the board (ADR 0065):

    cd apps/firmware_esp32 && idf.py -B build-probe -D SDKCONFIG=build-probe/sdkconfig \
        -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.bsec;sdkconfig.power_probe" build

`CONFIG_HAC_POWER_PROBE_PROGRAM` picks the program: 4, the wakes (the overlay's); 3, the
rises of the third recording; 2, the floors of the second; or 1, the survey of the first.

The log's lines to look for: `probe: power probe: boot` at every boot (the program,
the mode, the step, the reset, `usb` -- G1's level), `probe: window` and `probe: window done`
around every measured window, `probe: deep sleep` before each, `probe: step skipped`
with why, `probe: power probe: done`.

## The plan these feed

`docs/phase-5-plan.md` (2026-12-22): the branches from here to the battery mode's
acceptance, the energy model from these recordings, and the decisions it needs.
