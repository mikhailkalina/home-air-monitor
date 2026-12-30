# 42. The power probe

Date: 2026-11-29

## Status

Accepted, at the owner's request: the bench before phase 5 is one recording,
not a list of hand-taken readings (`docs/hardware/phase-5-bench-plan.md`).
Verified on the host (the plan's decisions, the RTC's CLKOUT); the probe image,
the usual firmware, its BSEC variant and the test app build. Not yet run on the
board (`docs/hardware/board_notes.md`, open item "The power probe on the
board").

## Context

Phase 5 is to make the firmware draw less on a cell. What it can change is
known -- the switched rail, sleep between wakes, the radio's windows, the
sensors' modes, the card, the touch controller, the RTC's CLKOUT -- and what
each costs is not: nothing on this board has had its current measured. The
owner has a Nordic Power Profiler Kit II, which samples the current at 100 kHz
with eight digital inputs beside it, so a trace can say what the firmware was
doing at each moment; and the owner asked for as few manual steps as possible,
the goal being to optimise the firmware, not to document the board.

A plan of hand-taken readings (the file's history, 2026-11-22) needed dozens of
manual steps and could not isolate most states anyway: the usual firmware never
sleeps, never runs with the rail down, never joins the network from cold.

## Decision

**A bench image that runs every state and action the firmware could use, each
alone and marked.** `CONFIG_HAC_POWER_PROBE` (`main/Kconfig.projbuild`), built
with the overlay `sdkconfig.power_probe` in a build directory of its own, as
the calibration image is; installed from the card like any update.

**What a boot does** (`apps/firmware_esp32/main/power_probe_plan.c`, pure,
`tests/unit/test_power_probe_plan.c`):

- A power-on -- the cell connected through the PPK2 -- starts a run, unless
  this image's run is done (NVS, keyed by the image's ELF SHA-256); the button
  held at power-on starts one regardless.
- Step 0 is the usual firmware itself, 5 minutes (`HAC_POWER_PROBE_BASELINE_S`):
  the "before" figure. Then the card is ejected and the board restarts into the
  program.
- The program's steps carry on across its own restarts and deep sleeps through
  a record in RTC memory, its magic and check rejecting a power-on's garbage. A
  fault -- panic, watchdog, brownout -- skips the step it hit, three at most.
- Every other boot, and every boot after the run, is the usual firmware: the
  image can stay installed.

**The program** (`power_probe.c`, the table in the bench plan): awake with the
rail up and the sensors idle; the sensors measuring as today; automatic light
sleep (`esp_pm`, 80-160 MHz, tickless idle, configured only for its steps);
Wi-Fi associated, in modem sleep and in max modem sleep with light sleep; an
MQTT session idle; the rail down and the bus released; each action alone, five
times -- a full refresh, a partial one, an SCD41 single shot, a BME68x forced
measurement, a card write from cold; a report from cold -- radio, join, the
reporter's session, radio off -- five times; ten rises of the rail; light sleep
with the rail up and down; deep sleep with the rail up, with it down and the
touch asleep, with CLKOUT off, with the touch awake; optionally the card taken
out. Each step: its title as a full refresh, 5 s, then its windows.

**Markers** (`platform/esp32_t5s3/board_markers.c`, pins in `board_config.h`):
D0 (IO39, `P8` pin 24) a step's measured window; D1 (IO48, pin 21) the step's
number plus one in 2 ms pulses at its start, and one pulse at the start of
every wake; D2 (IO44, pin 8) the panel driven, raised by `adp_display.c` around
each flush; D3 (IO43, pin 10) the radio busy on purpose, raised by `adp_net.c`
while the station starts and joins and by `adp_mqtt.c` while a session is set
up and while a QoS 1 message waits for its PUBACK. Until `board_markers_init()`
has run -- every image but this one -- each call is a load and a branch. Not
IO10, which G1's USB sense takes (`BOARD_USB_SENSE_GPIO`), and never IO45, a
strapping pin, whose state at reset the PPK2's auto-direction translator might
hold.

**The rail stepped by hand.** EPDiy keeps PWR_EN in a static of its board file,
always set, so the probe lowers it by writing the 74HCT4094 itself
(`board_power_switched_3v3()`, the register as `epd_poweroff()` leaves it, the
strobe high as EPDiy leaves it) -- the bus deinitialised and its pins let go
first -- and raises it again before any flush or bus traffic, the log held off
PSRAM while it rises (`log_tee_hold()`). Through every sleep the register's
three lines are held (`board_power_hold()`), as are the markers and, while the
touch controller sleeps, its INT low.

**The card between windows.** No card task runs in the program: the probe
mounts, drains the log's ring into the day's file and unmounts between windows
and before each deep sleep, whose PSRAM is lost. Step 0's restart ejects the
card through the usual card task.

**The RTC's CLKOUT** gets a driver call, `pcf8563_clkout()`: its power-on value
runs a 32.768 kHz square wave into its pull-up, which nothing on this board
uses and nothing ever switched off (`board_notes.md`, "The RTC"). The probe
measures it on and off and leaves it on at the end, as the usual firmware finds
it; switching it off for good is phase 5's, if the figures say so.

## Consequences

- One recording and the card's log give each state's current and each action's
  charge, matched by the markers to the log's lines: the energy model's terms,
  and decisions 3, 5, 6, 7, 11 and 12 of the bench plan.
- The adapters carry marker calls that do nothing outside the probe; the MQTT
  adapter keeps two counters for them.
- The probe image holds the network's and the broker's credentials, as every
  image built with the overlay does: never attached anywhere. (**Since ADR
  0065** it takes them from the board, and holds none.)
- Its reports are real sessions under the board's own device id: Home
  Assistant sees the device go offline and online a few times, and the state
  messages of step 8 carry step 2's readings, minutes old.
- Not verified, and the board's to show: that the deep sleeps hold PWR_EN and
  the panel's lines as read (`board_notes.md`, "The 74HCT4094"); that automatic
  light sleep is entered at all with this composition -- the trace says; that a
  rail rise on a cell never browns out; that the RST button counts as a
  power-on (read, not seen); the S3's light sleep with the octal PSRAM.

## Not decided here

- Anything about phase 5's firmware: this image measures, the owner decides
  from the figures.
- Whether D2 should also mark the card's writes and D3 the sensors': the trace
  shows both by their periods, and the four header pins are all taken.

## Amendment (2026-12-19): the first run, and a second program

The first run (`board_notes.md`, open item "The power probe on the board")
measured every step, and left four things open: with the rail down about 37 mA
kept flowing, awake and in deep sleep but not in light sleep, so deep sleep's
floor read 39 mA and the true one is unknown; the SCD41's periodic cost, lost
to the probe's own source holding the sensor's address; a battery wake's
measurement as a whole; and the card's idle current (its step skipped). And the
run had been made once already, unmeasured, on USB: any power-on with the image
installed started it.

**Two programs, one per image**, `CONFIG_HAC_POWER_PROBE_PROGRAM`
(`power_probe_plan.c`, each an ordered list of the steps): 1, the survey above,
step for step as the first run made it; 2, the floors, the default:

1. Awake, the rail down, four windows of 30 s, each letting one more thing go:
   as the survey left it; the panel's data bus driven low; its gate clock,
   start pulse and pixel clock low too; and the markers left low. The panel's
   lines go back to EPDiy only through its init, so the step ends in a restart.
2. Idle, then the SCD41 measuring every 5 s alone, through a periodic source of
   its own once the single-shot one has given the sensor up.
3. A battery wake's measurement, three times: the rail raised, both sensors
   initialised from power-on, a single shot and a forced measurement read, the
   rail down; automatic light sleep throughout.
4. Light sleep with the rail down and the panel's lines low, CLKOUT on, then off.
5. Deep sleep, the rail down, the panel's lines low and held, CLKOUT on;
6. the same with CLKOUT off;
7. optionally, the same with the card taken out.

**A run starts only at a power-on without USB**, G1's level read at boot, or
with the button held: nothing is measured on USB. A survey image starts with
step 0 as before; a floors image with its first step.

**Markers.** While the rail is down the survey's markers read wrong (D0 low, D1
high) and may themselves feed the rail's domain, so the floors' rail-down
windows are not marked: their log lines carry `uptime_us` and `marked=false`,
and the trace is cut by those. Sensor reads now ask again until the
measurement is ready; the survey's read about 10 ms early.

## Amendment (2026-12-21): what the second run found

The floors' run (`board_notes.md`, open item "The power probe on the board",
second run) answered its questions and raised one that comes before the battery
mode. The back-feed is the panel's CKV, STH and CKH lines: driven low, the rail
costs 58-64 mA and the rail's domain is really down; deep sleep's floor is then
about 1.1 mA, light sleep's 3. But a rail raised after its domain has really been
down resets the chip, 11 times in 12 on the bench: the back-feed had been
charging the domain, which is why the first run's ten rises were clean.

For a probe this means a power-on reset mid-run, which starts a run over; step
1's restart did so every time, and the board looped on it until the recording
stopped. A next program that lowers the rail properly records in NVS that a run
is under way, so that a power-on during it carries on rather than restarting,
and counts each rise's outcome rather than assuming it survives.

## Amendment (2026-12-22): a third program, the rises

The second run's question is the battery mode's first: will a rail that is
really lowered come back without resetting the chip? The owner fits what they
have -- 100 uF electrolytics on `VDD3V3`, beside `U3`'s `C2` -- and moves the
sensors' supply to `VDD3V3` (`phase-5-bench-plan.md`, other check 4). Program 3
(`CONFIG_HAC_POWER_PROBE_PROGRAM`, now the overlay's) measures the result:

1. **The rises**: 30 rises of the rail, each after 30 s with it down and the
   panel's lines low, so its domain is empty. Three variants interleaved, ten
   each: plain; and pre-charged through CKV, STH and CKH driven high for 20 ms
   (the rail's ~32 uF) and for 300 ms (the boost's outputs too) -- the
   back-feed the floors found, turned into a current-limited pre-charge that
   firmware alone could do. Outside the panel's own ratings for that long; the
   survey left those lines so for minutes.
2. A battery wake's measurement with the rail down throughout, the sensors on
   `VDD3V3`, three times -- against the floors' 464 mC with the rail.
3. Deep sleep with the rail down, the panel's pins low and held, CLKOUT off,
   the SCD41 idle on `VDD3V3`;
4. the same with the SCD41 sent to sleep (`power_down`): its idle current.

Steps 2 and 4 are skipped while the sensors are still on the switched rail,
which the probe reads off the bus with the rail down: unpowered sensors clamp
both lines low.

**A rise's reset is counted, not survived.** Each rise is written to NVS before
it happens (`probe_rises_t`); a reset that follows is its outcome, by the
reset's reason -- brownout or power-on -- counted by the boot that resumes the
step. The step is the plan's only resuming one (`probe_step_info_t.resumes`):
a reset in it charges no fault, and a boot that resets before the step can
count -- its own rail rise -- is bounded by `PROBE_PLAN_MAX_RETRIES`.

**A run survives a power-on reset.** Its record is mirrored in NVS with the
image's SHA, written at every change of step and at once by a boot that
carries a run on; a power-on without USB finds it and carries the run on
rather than starting over. A USB boot ends an unfinished run, and the button
still starts afresh. And a fault before a step's code has run -- the boot into
it, a deep sleep's wake: their rail rises -- runs that step again rather than
skipping it, as the second run's skipped steps showed was needed
(`probe_record_t.started`).

**The SCD41 left asleep** would not answer the usual firmware: on `VDD3V3`
nothing powers it off. The probe records the sleep in NVS before the command,
and every boot of a probe image wakes it once the bus is up
(`power_probe_after_bus()`).

**Run 2026-12-22**, after the rework: 30 rises without a reset, and the boots'
own rises clean; the pre-charge drew about 100 mA through the three pads and
changed the rise by a few percent, so the battery mode does without it. A
measurement with the rail down cost 93 mC, deep sleep's floor 0.81 mA (0.68
with the SCD41 powered down). Figures in `board_notes.md`, the probe's open
item, third run.
