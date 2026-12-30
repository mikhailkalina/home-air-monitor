# 53. Deep sleep on the board

Date: 2026-12-24

## Status

Accepted, phase 5e (`docs/phase-5-plan.md`). Built and tested on the host as far as a host can. On the
board since 2026-12-24: what a wake costs is measured, and the first run of the battery mode found the
button's pad ending every sleep at once (below). With that fixed it slept and woke for an hour, 48 times,
as designed (`docs/hardware/board_log.md`, "The battery mode on the board"). What else only the board can
say is in the open items of `docs/hardware/board_notes.md`.

**Amended 2026-12-25**: a button held down as a sleep begins is no longer always left out of it, a hold does
not lend the card while USB is out, and an update whose panel stays dark does not keep the board awake for
good. The first two seen on the board on 2026-12-26, the third on the host alone.

**Amended 2026-12-28 by ADR 0058**: a menu or diagnostics screen that is up keeps the device awake past the
button's minute, a tap that closes it leaves ten seconds more, and one that nobody closed goes home without
the sign that touch works, so that it takes no redraw to take it off.

**Amended 2026-12-30 by ADR 0064**: a card that somebody ejected is not mounted by a wake, nor by a boot that the
button or USB brings; and what is known of the card goes through the sleep in RTC memory, so that a wake can draw its sign
before anybody has looked at it. While the card is being ejected or mounted for somebody at the screen, the board
stays awake.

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

**What is left was measured**, by the power probe's fourth program (ADR 0042), 2026-12-24: two series
of 20 wakes, bare, and with the least a look at the SCD41 needs. Each wake reads the RTC timer, which
runs through the sleep, against the time it was to wake at: the ROM, the bootloader and ESP-IDF's
start-up, which no timer of the firmware's own sees. The charge is the Power Profiler's.

| A wake | Time | Charge |
|---|---|---|
| before | 0.8 s | 44-47 mC |
| bare | 0.11 s | 4.7 mC |
| with a look | 0.18 s | 7.1 mC |

**So the dynamic mode is on by default**, as the plan had tied it to a look of about 8 mC. What the
battery firmware adds in each wake, setting up the core and the drivers and laying the board down again, is not
in these figures. By its own recording, the same day, a look's whole wake is 20 mC in 0.4 s.

**The SCD41's self-calibration is told how often it measures** (until ADR 0059: at one pace of five minutes the
factory's periods are right, and the driver writes none). It takes the lowest CO2 of a
period, 44 hours at first and 156 after, for fresh air's, and in single shots tells the time by
counting them, five minutes each (Sensirion's operation guide for low power, 4.2.2). At one every
ten minutes its week would be two. So `drivers/scd4x/scd4x_source.c` writes both periods for the
interval, in multiples of 4 hours, before the first shot at it, and puts the factory's back before
the periodic measurement of a USB supply. They go into the sensor's RAM, which keeps them for as long
as it has its supply, through the board's deep sleeps; its EEPROM takes some 2,000 writes and gets
none. After `init()`, which has the sensor load its EEPROM's, they are written again.

The interval counted is the setting's. The shots beside it, for CO2 on the move (ADR 0052), make some
341 a day of 288 and the 156 hours some 132: left so, since the count is known only afterwards. The
looks are taken not to count, as they measure no CO2; neither document says so, nor did a search of the
web on 2026-12-24 find anyone who does, and if they did, a
week would pass in under three days of the dynamic mode, which is now the default: too short for a room
to see fresh air in, and CO2 would read low. That is Sensirion's to answer; until then the first weeks'
lowest CO2 is what shows it.

**A recording goes on through a sleep.** ADR 0024 never reopens a file, because a reboot starts
the monotonic clock over and because the last bytes before a power cut are not known. Neither is so
at a deep sleep: the clock goes on, and the file was closed. Without this a day on a battery would be
576 files of one row. `recorder_suspend()` closes the files and leaves, for each source, the file's
number, its first row's time, its fields and its length; `recorder_resume()` takes that up, and the
next row goes on in that file if it is still the last of its day and exactly as long as it was left.
Otherwise -- another card, a PC's editing, a new day, a write that failed -- the next file starts, as
after a reboot. The simulator's card goes through the same.

**The clock goes on by the RTC timer.** esp_timer starts from 0 at every boot; the RTC timer runs
through a deep sleep. `adp_clock_prepare_sleep()` keeps both in RTC memory, and the next boot's
`now_ms()` goes on from there by what the RTC timer counted (`adp_clock_pure.c`). At any other boot
the memory is loaded empty and the clock starts from 0, as `port_clock` allows. The RTC timer runs
on the chip's RC oscillator, so an interval across a sleep is off by a fraction of a percent at best
(ESTIMATE); every wake logs `slept_ms`, which the card's log puts beside the RTC chip's time. Whatever
stamps a time in microseconds of its own, an interrupt above all, converts it with
`adp_clock_ms_at()`: esp_timer's time is `now_ms()` only until the first sleep. The `port_clock`
contract has no case of a sleep, since a contract cannot live through a boot; the arithmetic is
tested on the host.

**The pads are held, and the hold outlives the wake.** What the power probe measured at 0.39-0.42 mA
is done before each sleep (`board_sleep.c`): the shift register's clock, data and strobe held, so
that `PWR_EN` stays low; the panel's data and clock lines low; the touch controller's INT low. The
wake sources are the timer, the button (`ext0`) and USB (`ext1` on IO10). **The button's pad needs its
pulls set for the sleep**: `ext0` hands it to the RTC, whose pulls are apart from those `gpio_config()`
sets, and IO21's pull-down is on there by default. Against the board's 100 kOhm it reads as pressed: in the first run
every sleep ended at once, `by=button`. `board_button_pull_up_asleep()` sets them, as ESP-IDF's guide
leaves to the application. The pads stay held through the boot, so a wake
that draws nothing never touches the panel. They stay so through a crash as well, whose boot is no
wake: whether to give them back is read from the chip's hold register, not from the reason of the
boot.

It is a function of the platform and not a port, as ADR 0051 decided: the simulator's sleep is
another thing altogether.

**There are three kinds of boot, and `main.c` composes for each.**

| Boot | Sets up |
|---|---|
| Any but a wake | everything, from nothing |
| A wake by the button or by USB | everything, over the state the sleep left |
| A wake by the timer, "lean", 288 a day | what a measurement, a redraw and a report need |

A lean wake has no touch, no console, no scan of the bus, no boot report, no contract checks and no
SNTP. Three parts start only if they are wanted:

- *EPDiy*, 142 KB of internal RAM and the rail, at the first redraw (`adp_display_init_late()`),
  if the RAM has the room: a report's radio may have it at the time, and EPDiy asserts where it
  cannot allocate. The redraw then fails and is tried again as any other (ADR 0044).
- *The Wi-Fi driver*, at the reporter's first `up()`. Its first attempt goes straight to the access
  point of the last session, whose channel and BSSID are kept in RTC memory; if that fails, the next
  scans for the strongest, as always. DHCP is asked anew each time (P9).
- *The card*, once, just before the sleep: mounted, the wake's rows and lines written, unmounted. A
  wake that finds no card leaves the next attempt for an hour. Firmware on a card is looked for at
  whole boots only.

**A lean wake waits for the SCD41 in light sleep.** A single shot takes 5 s, in which nothing else
runs. `esp_light_sleep_start()` is called by the event loop, only with the radio off and the panel's
pads still held, and stops every task with it. ESP-IDF's automatic light sleep would do it unasked,
but it is a setting of the whole image, on USB too, where USB-Serial-JTAG does not live through it
(`board_notes.md`, "USB").

**What keeps the board awake** besides the core (ADR 0051): `app_main()` still running; an update
that has not reached its first frame, since only a reset rolls it back, until the panel has failed
three times in a row (ADR 0044, amended); the RTC in the middle of
being measured or set, whose alarm would hold INT low through the sleep; the card's first look,
an update from it, or the card lent to a PC; and the minute after the button
(`battery_rest.c`, `kept_awake()` in `main.c`). A deep sleep then lays everything down in an order:
the radio off, the touch controller asleep, the rail down, the card last, so that what the others say
is on it. Each of these waits ends.

**The button gives a minute with touch, and the glass says so.** The owner asked for the sign on
2026-12-24: the finger in the status bar, there whenever a touch is answered (ADR 0025, amended). At a
press it waits for no reading, being the button's only answer. It must not outlive touch, and the glass
keeps whatever it shows through a deep sleep; so a core that is ready for one, with the sign on the glass,
first says `APP_SLEEP_TOUCH_SHOWN`, and the step that follows takes the sign off. That is a partial
refresh of its own rows, 0.33 s, once after a cold start, a press or USB's leaving: a wake by the timer has no
touch and no sign. The step may have to wait out the 5 s between two redraws first. A panel that fails to
take the sign off keeps nothing awake: it is asked for once, and the next wake corrects it.

**A press during a lean wake gets its answer at the end of it.** Such a wake has no touch and cannot give
the minute, and the button's level ends a sleep at once. So a button that is down as a lean wake goes to
sleep stays a wake source: the sleep ends as it begins, and the whole boot by the button follows, with the
state. Held on, it has had that answer. It is left out of the sleep after a whole boot, and after a lean
wake whose last sleep began with it down already, or something lying on it would cost a minute awake at
every wake (`battery_rest.c`; whether it was down is kept in RTC memory). A press let go before the wake
ends is lost, in the 0.4 s of a look, the 6 of a measurement or the 12 with a report; two wakes
in 1,450 took 19 and 23. Before 2026-12-25 a button that was down
was always left out, so whoever held it because nothing had happened got nothing until the next wake
either.

**USB plugged in during a sleep wakes a whole boot**, with its state. Plugged in during the few
seconds of a lean wake it restarts the board, since that boot has no console, no touch and no EPDiy to
become a USB device's; the SCD41's warm-up and the day's history of the policy start over. By the
time awake that is one plug in some forty.

**The settings are changed at the console and stored by the event loop** (until ADR 0059, which has none).
`settings interval <60..600>` and `settings dynamic on|off` go through `app_core_change_settings()`: stored in flash and in force
from the next step. The console's task does not store them itself, because a flash write by a task
beside a panel being driven spoils the drive (`ports/port_storage.h`). At an interval under five
minutes the console says what that costs the SCD41 (ADR 0052).

**A board that cannot do this does not.** `SLEEPS_ON_A_BATTERY` in `main.c` is false on a board whose
sensors hang on the switched rail, in a bench image and with the null display. The core is then given
no storage, and a battery is used as USB is.

## Consequences

- **The bootloader has to be flashed over USB once.** An update from the card (ADR 0037) replaces
  the application alone, and with the old bootloader every wake would take its 0.32 s more.
- A row on the card costs a listing of `data/` at every wake: how long that takes with a year's
  files there is not known.
- A flash that goes bad between two ordinary resets is not noticed at a wake; the next ordinary
  reset still checks it.
- **On a battery the RTC chip keeps the time alone**: 1.8 s lost a day (`board_notes.md`, "The RTC"),
  until USB, the button or a power-on brings SNTP back.
- The settings from Home Assistant, left out here, came on 2026-12-27 (ADR 0055) and went, with the console's, the
  day after (ADR 0059).
- RTC slow memory holds 6,464 of its 8,192 bytes, the core's block the most of them. The linker
  refuses more than there is.
- A crash during a wake is an ordinary reset: the block is gone with the RTC memory, and the device
  starts as from a power-on.
