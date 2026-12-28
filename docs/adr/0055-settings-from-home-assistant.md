# 55. The battery's settings from Home Assistant

Date: 2026-12-27

## Status

**Superseded by ADR 0059** on 2026-12-28: a battery's device has one pace and no settings. What follows is how it
was, for the day when something else has to reach a device that sleeps.

It had been accepted, phase 5e (`docs/phase-5-plan.md`). Verified on the host, and against mosquitto 2.0.22 with the
simulator on a battery. Seen on the board and in a Home Assistant on 2026-12-27, on USB and with a command that
waited for a battery's report (`docs/hardware/board_log.md`, "The battery mode on the board").

## Context

The owner has two settings for a battery (ADR 0052): the interval between two measurements, and the dynamic
mode. They could be changed at the console alone, which takes a cable, and with the cable in the device is on
USB, where neither applies. On a battery its radio is on for some seconds an hour (P2), so whatever is asked
of it has to wait somewhere, and Home Assistant hears the answer up to an hour later.

## Decision

**A command waits at the broker, in a letterbox of its own.** Each setting has a topic,
`<prefix>/<device id>/interval/set` and `.../dynamic/set`, to which Home Assistant publishes `300` or `on`,
QoS 1 and retained. The device subscribes to both with one filter at the start of every session, on USB too.

**The device empties the letterbox.** It reads the command, carries it out, answers and publishes an empty
retained message to that topic. The broker would otherwise hand the command over again at every session, and
undo what has been changed at the console since. So of two changes the one that reaches the device last
counts, wherever it was made. A command that reaches the broker between the reading and the clearing is not
lost either: the broker has sent it to the device by the time it acknowledges the clearing.

**The answer is the state message**, which has `interval` and `dynamic` from now on, and goes out at once for a
command: with what the device has, and not with what was asked. A command that makes no sense, or that could not
be stored, is answered and cleared as well, so Home Assistant goes back to what is true. A change at the
console is told the same way.

**On a battery the last look comes after the last acknowledgement.** The commands' subscription is the first
thing in a session. `settled()` of `port_telemetry` now promises that what the broker kept for a subscription can
be polled once a message published after it has been acknowledged. MQTT does not say so. mosquitto does it, and
the port's contract checks it. So the reporter waits for the acknowledgements, as it did, empties its inbox once
more, and says goodbye only if that brought nothing to do. Without a command a report lasts no longer than it did;
with one, a second longer (MEASURED, 2026-12-27).

**Two entities**, both of the `config` category: a number, 60 to 600 seconds in steps of 10, and a switch. They
have no `expire_after`: a setting stays true in silence. On a battery they are announced as `optimistic`:
Home Assistant shows what was asked for at once, where otherwise the slider would jump back and stay there
until the next report. On USB the answer takes a moment, and they are not. A device that is not put to sleep,
and so has no settings, announces neither (ADR 0053, `SLEEPS_ON_A_BATTERY`).

**The core changes them in one place**, `app_core_change_settings()`: stored, in force, told to the reporter,
and to the log whoever asked. The console had kept its own copy of the settings from the boot, and changing one
of them would have put the other back. Now it hands over the one it changes, and shows those in force.

### Not taken

- **A command that stays retained**, compared with the settings at every session. The console's change would
  last until the next report.
- **A persistent session**, whose messages the broker queues while the device is away. The letterbox needs
  nothing of the port, and Home Assistant's own `retain` option does it.
- **An answer on a topic of its own.** The state is there, and one message cannot contradict another.

## Consequences

- **For up to an hour Home Assistant shows a wish as if it were a fact.** Its history of the two has the time of
  the wish. The state message has the time of the change.
- **The broker has to let the device publish the two configs.** `homeassistant/sensor/%c/#` in mosquitto's ACL does
  not, and mosquitto acknowledges what it drops, so neither side says anything. `pattern readwrite
  homeassistant/+/%c/#` in its place covers them, tried against a private broker 2026-12-27: with the old line
  twelve configs arrive, with the new one fourteen.
- A session begins with eighteen messages, where it was fifteen: the board's queue has 20 slots now
  (`ADP_MQTT_OUT_SLOTS`), 5 KB more of PSRAM.
- Whoever may write below `<prefix>/<device id>` at the broker can change how often the device measures,
  within the console's limits.
