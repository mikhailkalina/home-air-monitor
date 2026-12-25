# 51. What survives a deep sleep

Date: 2026-12-24

## Status

Accepted, phase 5d, first half (`docs/phase-5-plan.md`). Verified on the host, against
Bosch's library too, and in the simulator. No board has slept by it yet: the sleep itself,
the clock across it and the wake's own path are phase 5e's (**since**: ADR 0053).

**Amended 2026-12-24** by ADR 0052: a reporter keeps the device awake for a report alone, the
block has the battery's pace and the reporter in it too, and the simulator sleeps on
`--power battery`, without a `--deep-sleep`.

## Context

On a battery the board sleeps deeply between its measurements, and every wake is a cold
boot: the RAM, the PSRAM, the display driver's buffers and the drivers' state are gone. The
clock, 8 KB of RTC memory, the sensors, which stay powered, and the picture on the glass
are not. `docs/architecture.md` 4.2 and 7.3 had this as a block of a few fields and a
simulator that would show what was forgotten. This decides what is kept, who says so, and
how it is known that nothing is missing.

## Decision

**Each module says what it goes on with, in a struct of its own.** Every module with state
that must outlive a sleep has its changing fields in a `<module>_kept_t`, apart from what a
boot sets up again: pointers, configuration, limits. To keep it is to copy the struct.
There is no list of fields anywhere to fall behind the module. `persisted_state_t`
(`core/app/persisted_state.h`) is these structs side by side, 4,240 bytes on the host, in
an envelope: a mark, a version, the time, a CRC. It is not in `core/domain/`, as the
architecture sketched it, because it knows every module above that layer.

**A sensor's source goes through a sleep by two calls of `port_sensor`.** `suspend()`
readies the sensor and writes what the source goes on with into the caller's buffer;
`resume()` takes a source set up afresh back to there without a word to the sensor. A
source may have nothing to go on with: the SCD41's periodic mode ends with `suspend()`,
and `init()` starts it over. The bytes are the source's own; the manager keeps each
source's by its id. What it buys:

- **BSEC's whole instance is kept**, 1,296 bytes, with the source's own fields. Started
  from its 180 bytes of learnt state at each wake it would give first readings only, which
  have no IAQ (ADR 0049, "Amendment"). Against Bosch's library a simulated day with a sleep
  after every reading, the instance at another address each time, gives the same bits as a
  day without.
- **The SCD41's warm-up is not started again**, nor the BME680's calibration read.
- **`HAL_ERR_BUSY` is the only answer that prevents a sleep**: a measurement is under way.
  A sensor that is broken, or whose state has no room, is started over after the sleep
  instead: a fault must not run the cell down (requirements 15.1).

**The core says whether to sleep; the platform sleeps.** `app_core_prepare_sleep()` is
asked between two steps. It puts the sensors to rest, stores the state and gives the time
to wake at, the last step's deadline, or it says why not: on USB or an unknown supply,
another screen than home, a measurement under way, a wake too soon to pay, a state not
stored, nowhere to store it. A reporter keeps the device awake as well, until its battery
session comes (the second half of 5d). Whatever stands in the way is over by itself, or is
no reason to be asleep. The sleep is a plain function of the platform, not a member of
`port_power`, as the architecture had it: the core never calls it.

**A redraw after a sleep stays a partial one.** A partial refresh drives what differs from
the driver's model of the glass, and after a boot that model is white. The policy keeps the
reading last drawn and the time it was drawn at, from which the same frame can be drawn
again, 253 KB from some 700 bytes. Before the first partial refresh after a sleep the core
draws it, and tells the driver with `port_display`'s new `assume_shown()` that the glass
holds it. A full refresh needs none of this, and a wake that redraws nothing draws nothing.

**Two kinds of storage, one port.** `port_storage` has values by key, which outlive a loss
of power -- NVS, or a file on a PC -- and one retained block, which outlives a deep sleep
only and costs no flash. BSEC's hourly record moved onto it from `board_nvs.c` (ADR 0050).
The sketch's `kv_erase` and `log_append` are not in it: nothing would call them.

**A block is believed only whole.** Another version or size, a wrong checksum, or a time in
the clock's future -- the clock has started again from zero -- and the device starts from
nothing, as from a power-on. There is no attempt to save a part of it.

**`now_ms()` goes on through a deep sleep**, by its length. Every kept time would be
meaningless otherwise. `port_clock.h` promises it now; the board's clock, which restarts,
has to be taught it before the board sleeps (5e).

**The shortest sleep is 20 s**, an ESTIMATE, made when a wake cost some 44 mC against the 2.2 mA
that light sleep draws more. A bare wake is 4.7 mC since (ADR 0053), which two seconds of deep sleep
pay back; the 20 stay until the battery firmware's own wake is recorded, which does more than a bare one.

## How it is known that nothing is missing

`tests/scenario/test_deep_sleep.c` runs a day twice over the board's own SCD4x and BME68x
drivers and their device models. Once the device never sleeps. Once it sleeps wherever it
may, 288 times, its RAM filled with rubbish each time and everything set up again. Readings,
times, redraws and the picture after each must be the same to the bit; six hours with a
stuck bus as well. The emulated glass keeps what the panel shows apart from what the driver
believes, in the tests and in the simulator, so a forgotten `assume_shown()` leaves the old
ink there as it would on the panel. Dropping any one of the kept parts on purpose was
noticed by a test.

The simulator does the same from its command line: `--power battery:<mv> --deep-sleep`.

## Consequences

- **A new field that must survive goes into its module's `_kept_t`**, and
  `PERSISTED_STATE_VERSION` is raised if the size stays the same. A field left outside is
  found by the day above if it matters to a reading or a picture.
- **An update of the firmware never meets an old block**: it ends in a reset that is not a
  wake, and RTC memory is loaded afresh. The version is for a bootloader that rolls back.
- **`port_sensor` grew by a call and `suspend()` by two arguments.** Each source has them,
  and the contract checks them on the host and on the board, with a set-up afresh between.
- **`port_display` grew by a call**, which on the board is a `memcpy` within PSRAM.
- **What is lost at a sleep**: the diagnostics screen's counters, the console's session,
  taps, and in RAM whatever else a boot sets up. The device sleeps only with the home
  screen up, so nobody is looking at the first.
- **The card's recorder is not part of it.** Its files are never reopened after a boot (ADR
  0024), and 288 boots a day would be as many files. In the simulator the recorder lives
  beside the chip; the board's has to take its file up again, which is phase 5e's. (**Since ADR
  0053** both do.)
