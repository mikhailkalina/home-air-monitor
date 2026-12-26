# 44. How a redraw ends: on the glass, there already, or failed

Date: 2026-12-22

## Status

Accepted, at the owner's request after a review of the code. Amends ADR 0037
(what confirms an updated firmware) and ADR 0007 (what the backoff is for, "The
retry storm was a real defect"). Verified on the host. On the board, 2026-12-22,
an update from the card confirmed itself once its first frame was on the glass;
neither of the other two endings has come up there
(`docs/hardware/board_notes.md`, open item "How a redraw ends").

**Amended by ADR 0045**: an update from the card no longer stops at a milestone
that is not shown, so the table's last row, "ADR 0039's rule stays" and the
consequence about a broken panel below no longer hold.

**Amended 2026-12-25**: on a battery the tries slow down to one an hour; "On a battery", at the end. On
the host; no panel of the board has failed yet.

## Context

The event loop (`apps/firmware_esp32/main/event_loop.c`) knew two endings for a
redraw: the flush succeeded, or it did not. Three defects came of that:

- **An update could be confirmed without showing anything.** ADR 0037 has a new
  image confirm itself at its first frame. The hook for that ran after the first
  redraw whatever came of it, because the radio's start shared the hook and must
  not wait for a working panel. An image whose every flush failed was confirmed
  after its first attempt, and no reset would have brought the old one back.
- **A redraw that changed nothing counted as a failure.** Humidity that settles
  at 46.3 % after 45.6 is due a redraw after 15 minutes (ADR 0028), and both
  draw "46 %". If the footer's time does not move either -- no wall clock, or
  still the same minute -- a partial refresh has nothing to drive. The loop
  skipped it and told nobody, so it stayed due and was tried again under the
  backoff meant for a broken panel, up to 60 s. A tap waited that out too:
  42.9 s to the glass in one run on the host. ADR 0043 removed one cause of
  this, `charging`; any reading can be another.
- **A failed partial refresh was repeated as a partial refresh.** EPDiy's
  `epd_hl_update_area()` takes the new frame into its model of the glass whether
  or not the drive worked, and reports success when the frame and the model do
  not differ. The second attempt therefore drove nothing and "succeeded", and
  the old picture stayed until something else changed those pixels.

None of it has been seen on the board. The logs on its card, 2026-10-16 to
2026-12-22, hold 26,913 redraw decisions, with no failed flush and no skipped
redraw among them. The defects were found by reading the code and then
reproduced on the host.

## Decision

**A redraw ends in one of three ways**, `redraw_result_t` in the event loop. The
simulator's loop tells the same three apart.

| | On the glass | There already | Failed |
|---|---|---|---|
| When | the flush succeeded | a partial redraw drew the frame flushed last | the flush failed, or the display gave no framebuffer |
| What `update_policy` is told | `update_policy_commit()` | `update_policy_already_shown()`: the reading is the baseline now; no partial refresh is counted, and the next redraw is not held for this one | after a failed flush, `update_policy_request()`: the next redraw is full |
| Tried again | no | no | after 1 s, doubling to 60 s |
| A firmware update's milestone (ADR 0039) | shown | shown | not shown: the update stops |

**The first frame has two hooks** (`event_loop.h`; since ADR 0047 `app_hooks_t` in
`core/app/app_core.h`, the second one named `first_redraw_over`):

- `first_frame_shown` is called once, when a frame is on the glass for the first
  time, at whichever attempt that is. The composition confirms an updated
  firmware here. While every flush fails, it is not called.
- `after_first_frame` is called once the first redraw is over, whatever came of
  it. The radio starts here, as before: a dark screen is no reason to be off the
  network.

**After a failed flush the next refresh is full**, because what the glass shows
is no longer known, and only a full refresh clears both the panel and EPDiy's
model of it. `update_policy_request()` already asks for exactly that, whatever
the budget and the panel's interval, so there is no new call for it. In the log
it is `reason=request` after `flush failed`.

**ADR 0039's rule stays**: an update stops when the screen cannot show its
progress. An image that cannot draw is not confirmed, and until it is, ESP-IDF
refuses to write another one over the image before it.

## Consequences

- An image that cannot draw goes back to the one before it at the next reset.
  The reset is someone's to make: nothing resets the board for a dark screen.
- With a panel that is itself broken, no update from the card is possible. It
  was not before either, since its progress cannot be shown; esptool is the way
  then.
- A panel that fails now flashes at every retry. The retries slow down to one a
  minute, which is the panel's minimum interval between full refreshes.
- A change that draws nothing costs one render and one rise of the rail
  (ADR 0043), once.
- **The event loop has a host test**, `tests/unit/test_event_loop.c`: the
  firmware's own `event_loop.c`, with the real sensor manager, policy and
  screens, on a fake FreeRTOS in virtual time (`tests/support/fake_rtos/`). The
  loop's task and the test take turns, so a run comes out the same every time.
  The test's panel behaves as EPDiy's driver does, its model of the glass
  included. Priorities, a second task and stack use are not modelled. Five of
  the ten cases fail on the loop as it was before this ADR.
- `tests/cli/simulator_unchanged_picture.cmake` holds the simulator to the same:
  one redraw skipped in an hour, where there were 1,981.

## Not decided here

Whether an image that fails to draw several times should go back by itself
(`esp_ota_mark_app_invalid_rollback_and_reboot()`). A broken panel would fail
the image before it as well, so that would trade a dark screen that still
measures and reports for a reboot that changes nothing.

## On a battery (2026-12-25)

A device on a battery sleeps between its measurements (ADR 0051, 0052) and used to stay awake until a
failed frame had been tried again and shown. With a panel that is broken for good, that made a wake of
every try, once a minute: on the host 1,445 redraws and 1,439 wakes a day where a day has some 300, 5.6 mA
and a cell empty in two weeks, for a glass that shows nothing.

- **The backoff goes on doubling to an hour** on a battery, and to a minute on USB as before.
- **After three failures in a row the panel is given up** (`APP_CORE_FRAME_TRIES`,
  `app_core_panel_given_up()`): no sleep waits for it any longer. The backoff goes through the sleeps and
  the wake after its end tries again. A day costs 35 tries then, and is a day like any other for
  the sensors and the reports.
- **The tries start over at once** when the supply changes in kind -- USB plugged in or out, a cell that is
  low or empty --, or when touch comes up on a battery, which is the button: somebody is there to see it.
- **An update that waits for its first frame** (ADR 0037) no longer keeps the board awake once the panel
  is given up. It would have run the cell flat, past the cut-off of ADR 0054, since only a frame or a reset
  ends that wait. It sleeps unconfirmed: a wake from deep sleep is no reset to the bootloader. The first
  frame to reach the glass still confirms it, and any reset still brings the image before it back.

`tests/unit/test_app_core.c` has the times of the tries, what starts them over and the first frame after
sleeps; `tests/scenario/test_battery_day.c` a day with a dead panel.
