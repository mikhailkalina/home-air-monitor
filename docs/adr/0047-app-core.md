# 47. One loop, in the core

Date: 2026-12-23

## Status

Accepted, phase 5b (`docs/phase-5-plan.md`). Verified on the host; no behaviour
changes. Its first two hours on the board, 2026-12-23, went as before; a day is
still to come (`docs/hardware/board_notes.md`, open item "The core's loop on the
board").

## Context

Architecture 6.1 designed `app_core`, a state machine that spawns no threads and
never waits. Until now there was none. Two loops did its work, one in
`apps/firmware_esp32/main/event_loop.c` and one in `apps/simulator/main.c`: poll
the sensors, age the reading, step the reporter, hold the link, ask the screens
and the policy, draw, flush, back off after a failure, take the earliest
deadline.

ADR 0030 put `app_core` off until the battery mode. Its hardest requirement,
serialising the core before a deep sleep, was not known yet. The price was named
there too: two loops can drift. They did. ADR 0044 had to fix how a redraw ends
twice, once in each. The hold for a sensor (ADR 0043) and the backoff existed only
on the board, so the simulator could not show them.

A review of the code in December added two points:

- both `main.c` files held logic -- the battery's lines, the samples' lines, the
  RTC's state for the screen -- beside the composition they are for;
- `app_main()` and the simulator's `main()` had grown to hundreds of lines.

The battery mode will add a third caller, one that steps once and goes to sleep.

## Decision

**`core/app/app_core.c` is the loop, without the waiting.** `app_core_step()` does
everything that is due and returns when to call it again. Who calls it waits:

| Caller | How it waits |
|---|---|
| `event_loop.c`, the board's task | on a FreeRTOS queue, 10 s at most, so that the watchdog hears from it (ADR 0045) |
| `apps/simulator/main.c` | the virtual clock jumps, or follows real time in the window |
| the tests | the fake clock jumps to the deadline |

**One step instead of typed events.** Architecture 6.1 sketched
`app_core_handle(event)` with eight kinds of event. Neither loop ever looked at
one. What happened waits in its port, with its own time, and a step looks at every
port. So an event is only a reason to step now, and a step too early changes
nothing. `tests/scenario/test_day.c` holds it to that: half a day stepped every
370 ms makes the same redraws, at the same milliseconds, as one stepped at its
deadlines.

**The core's state is one struct in the caller's memory**, `app_core_t`, with the
policy, the screens, the link's hold, the recorder's watch and the reading inside.
The composition brings what only it can set up: the sensor manager with its
sources and priorities, the reporter with its topics, the battery's gauge with its
table, and room for a copy of the glass.

**The core logs nothing of its own here.** The board writes lines for a card,
the simulator prints others, and scripts read both. So the core tells an observer
(`app_observer_t`) what happened, and each composition words it:
`apps/firmware_esp32/main/loop_log.c` and `apps/simulator/sim_log.c`.

**What a composition has to do inside a step is a hook** (`app_hooks_t`): the
panel's supply around a redraw, the time sync's work with its own deadline, the
recorder, the two hooks of the first frame (ADR 0044), what the diagnostics screen
shows of the board's devices.

**The hold for a sensor moved with the loop**, to `core/app/redraw_hold.c`. How
long it holds is configuration: 500 ms on the board, nothing in the simulator,
whose flush keeps no sensor waiting. That is as it was. (Gone since 2026-12-23:
no sensor needs it, ADR 0043's second amendment.)

**The composition roots only compose.** `app_main()` is a list of steps in the
order the board needs them. What was logic in the two files is in modules of its
own:

| Firmware (`apps/firmware_esp32/main/`) | |
|---|---|
| `loop_log.c` | what the loop says in the log, and the samples: the minute's, and on a battery each as it comes |
| `screen_facts.c` | the touch controller's and the RTC's state in the screen's words, pure |
| `boot_report.c` | the boot's lines: the reset's reason, memory, the contract suites, the stack |
| `boot_clock.c` | the RTC read at boot, its CLKOUT switched off |
| `epd_test_pattern.c` | the bring-up pattern |

| Simulator (`apps/simulator/`) | |
|---|---|
| `sim_args.c` | the command line, from a table |
| `sim_sensors.c`, `sim_telemetry.c`, `sim_panel.c` | what each option builds |
| `sim_log.c` | what a run prints |

## Not done

- **`app_core_prepare_sleep()` and `allow_sleep`.** They come with the state that
  survives a reboot (5c) and the battery cycle (5d). The struct is ready for it:
  everything a wake has to know is in `app_core_t` or in the modules it is given.
- **An `app_deps.h` of ports alone**, as architecture 6.2 sketched, with the
  sensors and the reporter set up inside the core. Their priorities, ids, topics
  and names are the composition's, so the core would only pass them through.

## Consequences

- **One loop to change and to test.** `tests/unit/test_app_core.c` steps it on a
  fake clock. The cases about how a redraw ends moved there from
  `test_event_loop.c`, which keeps what the task adds: when it wakes, the
  handshake with an update, a loop that stands still. The panel, the room and the
  finger both use are in `tests/support/fake_device.c`.
- **Days in seconds.** `tests/scenario/test_day.c` runs the core through a quiet
  day, an afternoon of meetings, a sensor that keeps failing and a night without
  Wi-Fi, and holds each to bounds. The battery's days go there next.
- **The same behaviour, checked three ways** on the host, against the code before:
  - 29 runs of the simulator, their output and 346 frames byte for byte;
  - the board's two loops, old and new, over the fake FreeRTOS with the same room,
    taps, failed flushes, outages, updates and supply changes: 48 runs, 169 hours
    of the device, every log line, flush, frame and MQTT message the same. This
    comparison was made once and is not in the repository;
  - `tests/unit/test_loop_log.c` holds the log's lines to ones copied from the
    board.
- **The board pays little.** The BSEC image grew by some 700 bytes and static RAM
  by 16. `app_main()`'s frame shrank from 528 bytes to 32. On the board the loop's
  stack has 3,532 bytes free at its lowest, against 3,260 before, and
  `app_main()`'s 3,024 against 2,592.
- **A log line that names the tick's deadlines is gone**: `sensors_due_abs_ms` on
  the `tick` line, a DEBUG line the card never had.
