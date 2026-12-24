# 53. Deep sleep on the board

Date: 2026-12-24

## Status

Accepted, phase 5e (`docs/phase-5-plan.md`). Built and tested on the host as far as a host can;
nothing of it has run on the board yet. What only the board can say is in the open items of
`docs/hardware/board_notes.md`.

## Context

ADR 0051 has what outlives a deep sleep, ADR 0052 what a battery's device does between two of
them. Both ran in the simulator, where a wake costs nothing. On the board every wake is a boot,
288 a day, 864 with the dynamic mode, and the third probe recording showed what a boot costs:
0.8 s and 44-47 mC before the firmware has done anything, half of what a measurement of both
sensors takes.

## Decision

**The boot of a wake leaves out what it need not repeat.** Two parts of ESP-IDF's boot took most
of the 0.8 s, by the times in its own log:

- the bootloader's check of the image, about 0.32 s. It is left out at a wake from deep sleep
  alone (`CONFIG_BOOTLOADER_SKIP_VALIDATE_IN_DEEP_SLEEP`): the bootloader checked the same image
  at the last reset of any other kind;
- the PSRAM's memory test, about 0.44 s, which writes and reads back all 8 MB. It is left out at
  every boot (`CONFIG_SPIRAM_MEMTEST` off), since ESP-IDF has no setting for wakes alone. A PSRAM
  that does not answer is still found by its initialisation; one with a bad cell no longer is.

Both are in `sdkconfig.defaults`, and `main.c` refuses to build with an `sdkconfig` from before.

**What is left is measured before anything is built on it.** The power probe's fourth program
(ADR 0042) makes two series of 20 wakes: bare, and with the least a look at the SCD41 needs. Each
wake reads the RTC timer, which runs through the sleep, against the time it was to wake at: the
ROM, the bootloader and ESP-IDF's start-up, which no timer of the firmware's own sees. The charge
is the Power Profiler's to say. The dynamic mode is on by default only if a look comes to about
8 mC (`docs/hardware/phase-5-bench-plan.md`, "The fourth recording").

**The SCD41's self-calibration is told how often it measures.** It takes the lowest CO2 of a
period, 44 hours at first and 156 after, for fresh air's, and in single shots tells the time by
counting them, five minutes each (Sensirion's operation guide for low power, 4.2.2). At one every
ten minutes its week would be two. So `drivers/scd4x/scd4x_source.c` writes both periods for the
interval, in multiples of 4 hours, before the first shot at it, and puts the factory's back before
the periodic measurement of a USB supply. They go into the sensor's RAM, which keeps them for as long
as it has its supply, through the board's deep sleeps; its EEPROM takes some 2,000 writes and gets
none. After `init()`, which has the sensor load its EEPROM's, they are written again.

The interval counted is the setting's. The shots beside it, for CO2 on the move (ADR 0052), make some
341 a day of 288 and the 156 hours some 132: left so, since the count is known only afterwards. The
looks are taken not to count, as they measure no CO2; neither document says so, and if they did, a
week would pass in under three days of the dynamic mode. That is Sensirion's to answer.

**A recording goes on through a sleep.** ADR 0024 never reopens a file, because a reboot starts
the monotonic clock over and because the last bytes before a power cut are not known. Neither is so
at a deep sleep: the clock goes on, and the file was closed. Without this a day on a battery would be
576 files of one row. `recorder_suspend()` closes the files and leaves, for each source, the file's
number, its first row's time, its fields and its length; `recorder_resume()` takes that up, and the
next row goes on in that file if it is still the last of its day and exactly as long as it was left.
Otherwise -- another card, a PC's editing, a new day, a write that failed -- the next file starts, as
after a reboot. The simulator's card goes through the same.

## Consequences

- **The bootloader has to be flashed over USB once.** An update from the card (ADR 0037) replaces
  the application alone, and with the old bootloader every wake would take its 0.32 s more.
- A row on the card costs a listing of `data/` at every wake: how long that takes with a year's
  files there is not known.
- A flash that goes bad between two ordinary resets is not noticed at a wake; the next ordinary
  reset still checks it.
