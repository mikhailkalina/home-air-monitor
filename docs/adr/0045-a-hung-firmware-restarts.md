# 45. A hung firmware restarts, and an update does not wait for the screen

Date: 2026-12-23

## Status

Accepted, at the owner's request after a review of the code. Amends ADR 0037
(what the rollback covers), ADR 0039 and ADR 0044 (an update no longer stops when
the screen cannot show its progress). Verified on the host; the firmware, its
BSEC variant, the calibration and the probe images build. Seen on the board the
same day: a loop stopped on purpose restarted the board after 30 s, and an update
that hung before its first frame was rolled back
(`docs/hardware/board_notes.md`, open item "A hung firmware restarts").

## Context

Requirements 15.1 asks for a watchdog. The firmware had ESP-IDF's as it comes:
the task watchdog watches the two idle tasks, for 5 s, and prints a warning. Two
things were missing from that.

- **It saw only a busy hang.** A task that spins keeps the idle task from
  running. A task that waits for something that never comes -- an answer from the
  panel's driver, a lock -- leaves the idle task free, and nothing noticed. The
  screen keeps its last picture without power, so to anyone looking at it the
  device still works.
- **It only warned.** The device stood still until someone reset it. An update
  from the card that hung before its first frame therefore stayed: ADR 0037
  rolls back an image that *resets* before it confirms itself, and a hung one
  does not reset.

The update had a third weakness. It waited without a limit for the event loop to
try each milestone on the glass, and stopped when a flush failed (ADR 0039). So a
firmware whose screen or event loop is broken could not be replaced from the
card -- by the very image that cures it.

None of this had been seen on the board: no log from it held a line of this
watchdog's.

## Decision

**The event loop gives a sign of life at every pass, and a firmware that gives
none for 30 s restarts** (`apps/firmware_esp32/main/hang_watch.c`).

- It is ESP-IDF's task watchdog, told to panic. No second mechanism: the restart
  is a panic like any other, with its lines on the console, and the next boot
  reports `previous reset reason=task_watchdog`.
- The loop waits at most 10 s (`EVENT_LOOP_LONGEST_WAIT_MS`; it was a minute),
  so a quiet loop is never taken for a hung one. The longest work seen in one
  pass is 3.9 s, a full refresh during an update. 30 s is a CHOICE; what it costs
  is the time a hung device stands still.
- The watch begins in `app_main()`, before the panel, the bus and the sensors. A
  boot that never gets to the event loop ends the same way, and so does one that
  gives up on the way, without a display or the memory for the loop: a restart
  is a new attempt.
- The two idle tasks stay watched, now for 30 s and with a restart.
- It is set at run time, in `main.c`'s composition, not in `sdkconfig.defaults`:
  the test app, the slideshow, the calibration image and the power probe's
  program share the defaults and have no event loop to watch.
- Who stood still is kept in RTC memory and logged at the next boot. The panic's
  own lines reach only an attached terminal, never the card. *Since 2026-12-30 the
  stacks of all tasks do, by way of the flash: ADR 0063.*

**What is not watched: the card's, the touch, the Wi-Fi and the MQTT tasks.** The
device measures and shows without any of them. A card that takes seconds over
every access, or a broker that does not answer, is no reason to restart it twice
a minute, and a restart would not cure either.

**An update from the card no longer depends on the screen.** The updater still
waits until each milestone has been tried on the glass, since flash written while
the panel is driven spoils the picture. But it goes on when the milestone could
not be shown, and when the event loop does not answer: that is waited for once,
for 15 s, and after that each milestone is only left for the loop, until it
answers again. The updater gives signs of life itself while it gets on, so the
watchdog does not cut an update short that may be the cure.

**The console's `hang` stops the event loop on purpose**, so that the watchdog
can be tried on the board: at its next pass, or, as `hang update`, before the
first frame of the next update from the card, once. The loop is put to sleep, not
to spinning: that is the hang nothing saw before.

## Consequences

- An update that hangs before its first frame is rolled back, like one that
  crashes. One that hangs later is confirmed already and restarts for as long as
  it hangs, every half minute or so; an update from the card found at a boot's
  mount still gets its chance in each of those runs.
- A hang costs the readings of up to 30 s and a boot, and BSEC's calibration,
  which no reboot keeps yet (phase 5c).
- **A new image is still confirmed only by a frame on the glass** (ADR 0044). On a
  board whose screen is broken an update therefore installs and runs, but comes
  back to the old image at the next reset; and until then ESP-IDF refuses to
  write another one. A panel that is dead behind a driver that reports success
  does not count as broken here: the driver cannot tell.
- The loop wakes at least every 10 s. The sensors already wake it every 3 to 5 s,
  so nothing changes in the usual firmware. A battery mode that sleeps longer
  (phase 5e) must stop or feed the watchdog around its sleep.
- `tests/unit/test_hang_watch.c` runs the watch over a stand-in for ESP-IDF's
  watchdog, `tests/unit/test_event_loop.c` the loop's signs of life and an update
  beside a loop that stands still, and `tests/unit/test_fw_update.c` the updater
  itself, which had no test: real files in a directory, the slots in memory, and
  each step made to fail.
