# 67. Firmware over the network: offered through the broker, signed by the owner, fetched over HTTP

Date: 2026-12-31

## Status

Accepted, phase 6. Where the image comes from, who starts an update and who vouches for it are the owner's choices, of three questions asked before a
line was written. Verified on the host; on the board in part: `docs/hardware/board_log.md`, "Firmware over the network".

## Context

A new firmware reaches the board over USB or from the card (ADR 0037): somebody walks to it with a cable, or lends its card to a PC. ADR 0037 left the
network's part to this one, with a rule: tagged, clean images only, newer than the one that runs. ADR 0065 took the passwords out of the image, without which
none could have been offered to whoever asks. And an image with BSEC cannot come from a public release, for the library is Bosch's.

The home has a broker that every board talks to, a PC that builds the images and is off at night, and boards on batteries that have a network for ten seconds in the hour.

## Decision

**The board fetches the image itself, over HTTP, when somebody asks for it.** `scripts/offer_firmware.py` signs an image and leaves an *offer* with the broker, a retained message for
each board: the version, the length, the SHA-256, the signature and the address. A board on a battery hears it at its next report. The image lies on the PC while the script
runs, or for good on any web server at home. Not chosen: the image through MQTT itself, which would keep 1.7 MB in the broker for each board and in pieces that the
outbox was not made for; and a push from the PC to a server on the board, which a board that sleeps has not.

**Only a release is offered, `v0.6.2` and nothing more, and an offer stands while it is newer than what runs** (`core/domain/firmware.h`). What runs may be something in between, and counts as the release it began
from. The script refuses anything else, and so does the board. Going back to an older one is for the card, which compares nothing.

**An update begins at the board, on the menu's page "Firmware", or in Home Assistant**, as an `update` entity with its button. Nothing is ever installed by itself: for a minute there are
no readings, and somebody should know why. Home Assistant's command is retained, so that it waits for a board that sleeps; the board clears it from the broker *before* it acts on it, so
that no failure can turn into an update at every report.

**The owner's signature is what is trusted, and nothing else**: ECDSA over P-256 and SHA-256, of the text `firmware v0.6.2 <length> <SHA-256>`. The private key is on the owner's PC, outside this repository; the public one
is in the firmware, `apps/firmware_esp32/main/fw_key.h`, and is no secret. So neither the broker, whose every user is a user who might write an offer, nor the server, nor the Wi-Fi has to be, and plain HTTP does: a certificate
would say who sent the image, not who made it, and would cost some 40 KB of an internal RAM that has 34 (an ESTIMATE). The address is not signed, since its owner may move the image.
Nor is the signature ESP-IDF's own for images (Secure Boot's scheme without its eFuses): that one binds the card and the cable too, which are to stay open to whoever holds the board.

- *When it is checked*: at the installation, before a byte is asked for, on the task that installs. It takes 0.3 s and a stack that the event loop has not. An offer that is not the owner's therefore *shows*, and fails when it is
  asked for.
- *The hash* is of the bytes as they are written, and is compared before the image is made the one to boot. What was broken or exchanged on the way is in the slot then, and is never started.
- *An old offer* is good for ever by its signature, and harms nobody: it is no newer.
- *A lost key*: a new one, and its first image by the card or the cable, for which no signature is asked.

**One installs at a time, by the same code** (`fw_update.c`): what differs between the card and the network is a `fw_source_t`, whether it is allowed, opened, read and closed. Whoever installs claims it first. The card is lent to no PC
meanwhile, for the restart would pull it out.

**The image is fetched whole into PSRAM, and only then installed**, as a file from the card is. While a sector of the flash is erased the chip takes no packet off the radio; TCP takes them for lost and waits longer each time. Written
as it came, 1.7 MB went at 6 to 22 KB/s with silences of up to 7.7 s, and the first try at a whole image was given up after 3 min 43 s; into memory it comes in 5 to 6 s, by the same radio (2026-12-31). PSRAM has 6.6 MB free, and a slot is 4. What
breaks off is found before the slot is touched, so the older version stays in it. The internal RAM that the connection takes is given back before the writing begins. Not chosen: a file on the card, which may be out, full or lent.

**The network's part runs on a task that lives as long** (`fw_fetch.c`): a flash is written from a stack in internal RAM, 6 KB that nobody can spare for good. Every wait in it ends: 30 s for
the network, 10 s of a server's silence, 2 minutes for all of it. (The last held in no build up to `v0.6.3`: the image was asked for in one call, which
ESP-IDF's client comes back from only with all of it. It is asked for 4 KB at a time since, which is also how the screen comes to know how far it is.) A failure is not tried again by itself. The screen says so, as after the card's (ADR 0039), and the offer still stands.

**One button does both**, the owner's choice: the update's screen has the fetching as its first stage, where the card's has the checking. A button to fetch and another to install, as a telephone has them, were weighed while fetching took minutes; for six seconds they are one tap more, and what lies in PSRAM is gone
with the next deep sleep.

**The core knows an offer, and not how it is fetched.** It is a hook of the composition's, `app_hooks_t::firmware_install`; its progress comes back as the card's does. There is no port, for one implementation; the simulator
plays the stages (`--firmware-script`).

**On a battery** the network is kept and the board stays awake until it is over, and on an empty cell nothing begins (ADR 0054).

## Consequences

- An update costs a tag, a build and one command. A board that has the key can be updated from another room, a board that sleeps within the hour after it is asked for.
- **The first firmware with this has to come from the card or over USB**, and so does the first with another key.
- **The broker needs a user for it**, who may write `homeair/+/firmware/offer` and read what the boards answer. The boards' own lines stay as they are, but `homeassistant/+/%c/#` is needed again, which ADR 0059 could have done without: the entity is
  no sensor. A config outside the ACL is lost in silence.
- Whoever can write to the broker can still ask a board to install what its owner has offered, or show it an offer that will fail. Neither is worth more lines in the ACL.
- *The PC has to let the boards in*: Windows' firewall lets nobody into WSL until it is told to. The script has the command. A PC whose policy allows no rules of its
  own cannot be told, as the one here (2026-12-31): there the image goes to a web server at home and is offered with `--url`.
- A session begins with three subscriptions, thirteen configs and two states: the MQTT adapter has 20 slots for it, where it had 16 (ADR 0033), and a received message may have 512 bytes.
- `PERSISTED_STATE_VERSION` is 16: an offer goes through a deep sleep.
- The image is 27 KB larger, and mbed TLS is called by this project's own code for the first time. No dependency is new: all of it is ESP-IDF's.
- **Tests**: `test_firmware`, `test_firmware_offers`, `test_firmware_view`, `test_screen_firmware`, `test_fw_fetch` and the page's golden frames are new; `test_reporter`, `test_app_core`, `test_fw_update`, `test_card_writer` and their like have their part.
  `simulator_firmware` plays it from the command line, `offer_firmware` runs the script against a real broker with the simulator for a board. The signature's check is held to OpenSSL's on the board, in the test app.
