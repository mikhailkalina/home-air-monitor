# 65. The network's settings on the device

Date: 2026-12-30

## Status

Accepted, phase 6. Verified on the host and on the board: `docs/hardware/board_log.md`, "The network's settings on the board". It replaces the sections "Credentials" of ADR 0032 and "Configuration" of ADR 0033, but for the topics' prefix; both are
noted there.

## Context

The Wi-Fi network, its password, the broker, its user and that one's password were built into the image, from a gitignored overlay. That was
right for one board on its developer's desk, and it had three costs:

- Another password, or another house, took a build and a flash. An update from the card brought the network of whoever had built it.
- Every image, every ELF and every `sdkconfig` was a secret: none could be shown, attached or handed on.
- Firmware over the network, the next thing that phase 6 has to bring, was out of the question. An image offered there gives its
  passwords to whoever asks for it.

Requirements 14.2 ask for the settings in NVS.

## Decision

**The network and the broker are kept in the board's flash, and in no image.** `platform/esp32_t5s3/net_settings.h`: two values through
`port_storage` (ADR 0051), so in the NVS partition, where an update from the card, a flash over USB and a loss of power leave them. The five Kconfig symbols
are gone, and with them the overlay `sdkconfig.credentials`, its example and `cmake/credentials_idf.cmake`. Nothing falls back to a value that was
built in: two places for one fact would leave it to chance which network a board joins.

| Key | What | Bytes |
|---|---|---|
| `net_wifi` | the network's name and password | 98 |
| `net_mqtt` | the broker's URI, the user, the password | 208 |

**Each is written whole.** A name never stands beside another network's password, whatever interrupts the writing: NVS keeps the old value until the
new one is there. All of it empty is "none", which is how a network is forgotten.

**What may be kept is the adapters' own rule**, asked before it is written and again when it is read: `adp_net_credentials_fault()`,
`adp_mqtt_access_fault()`. So a mistake is told to whoever makes it, at the console, and not to a log at the next start.

**They are given at the console**, on the USB cable that a new board is flashed over in any case:

| Command | |
|---|---|
| `wifi_set <network> [open]` | asks for the password; `open`: there is none |
| `mqtt_set mqtt://<host>[:<port>] [<user>]` | with a user, asks for the password |
| `wifi_forget`, `mqtt_forget` | keep none |

**The password is a line of its own, and not an argument.** The console's line editor echoes what is typed and keeps it for the arrow keys. So the
command reads the port itself, a character at a time (`secret_line.h`), shows nothing, and gives up after a minute. No log line, no
answer and no status has a password in it; its length says whether there is one.

**The event loop writes them.** A write stops whatever runs from the flash, EPDiy's row output too, and only the task that drives the panel knows that
it is idle (`port_storage.h`). So the console's task hands them over and waits, 15 s at the most (`net_settings_writer.h`). An answer that
comes later is told from the next request's by a number.

**They hold from the next start on.** The station and the MQTT client are set up once in a boot, before the first frame, and every part above them takes that for
granted. To take them down and up again in a running device would be a new state in each, for something done once in a house. The answer says
`restart`.

**No network and no broker is a normal state**, as it was: the board measures, draws and records. One that is kept and cannot be used, or a
storage that cannot be read, is an error in the log, and none for the rest of the device.

**The topics' prefix stays in Kconfig.** It is no secret, nobody has asked for another, and one that changed on a running device would leave
its old entities behind in Home Assistant.

**The test app takes both from the same place**, since it has the firmware's partition table: the contracts of `port_net` and `port_telemetry` run
against the network that the firmware was given, and are IGNORED on a board that has none.

**`scripts/board.sh` types a password without keeping it**: a command says `$HAC_SECRET`, the value comes from the environment, and neither
the screen nor `out/board/*.log` has it. The monitor's own repetition of the command is left out whole. It goes through a formatter that drops
some brackets, so that a search for the value would have let some through; the first run of its test did just that.

### What this does not protect

**The passwords are in the flash as they were typed.** Whoever holds the board and a USB cable can read them, as they could read the image before.
Forgetting a network writes an empty value beside the old one, whose bytes stay until NVS needs the room. Before a board is given
away, its NVS partition is to be erased: `esptool erase-region 0x9000 0x6000`, which takes the look and what BSEC has learnt along.
ESP-IDF's NVS encryption would want a key in the chip's fuses, burnt once and for ever, against somebody who is already in the house. Not
worth it here; the owner may see it otherwise.

A crash's dump can still hold them (ADR 0063): they are handed to the drivers on a task's stack.

## What else was weighed

- **The overlay kept beside it, as a default for a board that has nothing in NVS.** It would have saved typing two commands once a board, and kept every
  image a secret.
- **A file on the card, taken over at the start.** A password on a medium that is made to be pulled out and read elsewhere.
- **BLE**, with Espressif's app: a second radio stack in the internal RAM, of which 23 KB are left at the least, and an app to install.
  What it would take was not measured.
- **A page of the device's own access point**, opened from the menu: what somebody without a cable needs, and the next step. It will
  hand what it was given to the same `net_settings_writer`. *Built 2026-12-31, ADR 0066.*

## Consequences

- **An image holds no secret of the house any more**, nor does an ELF or an `sdkconfig` made from now on. Those made before still do. What stays of the
  rules is Bosch's library, which an image with BSEC may not be handed on with (ADR 0020).
- **A board that gets this firmware from the card has no network until somebody gives it one at the console.** It says so in the log and in the
  bar, and everything else goes on. There is no migration: the old image's values are in that image, not in the flash.
- **Every image links Wi-Fi, lwIP and esp-mqtt**, the one that CI builds too: until now a missing component would have shown on the
  owner's machine alone. On a board without a network they cost flash and their static memory, and start nothing.
- **`idf.py build` needs nothing beside the repository**: no overlay to copy, no `sdkconfig` to delete after a change of it.
- The boot's line `console ready` names the number of commands and not all of them, which no longer fitted a line. `help` lists them.
