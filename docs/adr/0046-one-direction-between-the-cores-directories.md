# 46. One direction between the core's directories

Date: 2026-12-23

## Status

Accepted, at the owner's request after a review of the code. Verified on the
host; no behaviour changes.

**Amended 2026-12-30** by ADR 0062: `history` has its place between `config` and `ui`, which draws its graphs.

**Amended 2026-12-24** by ADR 0052: `config` has its place after `ports`; it holds the owner's
settings and needs nothing but `port_storage`.

## Context

`docs/architecture.md` 2.1 says what `core/` may include from outside. It said
nothing of the directories inside it, and they had come to depend on each other
in circles:

- `ports/port_display.h` included `core/ui/framebuffer.h`, while `core/ui/`
  included `ports/`.
- `core/ui/diagnostics_view.h` took a `sensor_manager_t`, a `recorder_state_t`
  and a `reporter_status_t`, so the screens included `core/app/`,
  `core/recording/` and `core/reporting/`; `core/app/screen_controller.h`
  includes the screens.
- `core/recording/` and `core/reporting/` included `core/app/sensor_manager.h`,
  and `core/app/` reached both through the diagnostics view.

Each file compiled and every test passed. The cost was in reading and changing:
no directory could be understood, tested or moved without the others, and a test
of what the diagnostics screen says had to build a sensor manager first. The
battery mode's `app_core` (phase 5b, `docs/phase-5-plan.md`) will sit on top of
all of them, and would have joined the circle.

## Decision

**The directories have one order**, with `ports/` in its place among them:

    domain, text, frame, ports, ui, sensing, recording, reporting, app

Each may include its own headers and those of the directories before it, never of
one after it. `ports/` takes from `core/` two headers of plain types alone,
`domain/measurement.h` and `frame/framebuffer.h`. The order is one line of
`scripts/check_sources.sh`, `HAC_CORE_ORDER`, and CI holds every include to it. A
new directory of `core/` may include nothing until it has a place there.

Three moves made it true:

- **`framebuffer.h/.c` is in `core/frame/`**, below the ports. It is the picture
  that a display port hands over and the screens draw into; it belongs to
  neither.
- **`sensor_manager.h/.c` is in `core/sensing/`**, beside `core/recording/` and
  `core/reporting/`, which use it as `core/app/` does. ADRs before this one name
  it `core/app/sensor_manager.c`.
- **The diagnostics screen is handed facts.** `diag_facts_t` holds types of the
  screen's own: a source with its state and counts, the recorder's state, the
  network. `core/app/diagnostics_facts.c` reads them out of the sensor manager,
  the recorder and the reporter.

Not done:

- **An order for the files inside a directory.** `core/app/` has its own small
  dependencies and no circle; nobody has needed more.
- **A table of who may include whom.** It could say more than the order does:
  `core/reporting/` may include `core/ui/` by the order, and has no reason to. But
  a table can be edited into a circle, and an order cannot.

## Consequences

- `core/ui/` builds and is tested from plain data. What the screen says of a fact
  is `tests/unit/test_diagnostics_view.c`'s; how a fact is read is
  `tests/unit/test_diagnostics_facts.c`'s.
- The recorder's states exist twice, once for the recorder and once for the
  screen, with a `switch` between them that the compiler checks for a missing one.
- Every golden frame is unchanged. The simulator's logs and frames before and
  after, over four scenarios with taps, a sensor failure, a network outage and
  the drivers over the fake bus, are byte for byte the same.
