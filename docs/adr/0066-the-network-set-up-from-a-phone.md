# 66. The network set up from a phone

Date: 2026-12-31

## Status

Accepted, phase 6. The owner agreed to it by three pictures. Verified on the host, and on the board with the owner's phone: `docs/hardware/board_log.md`, "What an access
point of the board's own takes" and "The network set up from a phone".

## Context

The network and the broker are kept on the board since ADR 0065, and given at its console: over a USB cable, with a terminal. Whoever has neither
cannot move the device to another house, nor follow a changed password. ADR 0065 named the next step, a page on the device's own access point, opened from a
line "Network" in the menu.

## Decision

**A page "Network" says what is kept and how it goes, and has one button, which opens the set-up.** While that is open the device is an access point with a
name and a password that stand on its screen, and serves one page: the network, its password, the broker, the user and that one's password. The radio
starts once the screen that says so is on the glass, away from the panel's drive and the rail's rise (ADR 0032), and stops when it goes.

**The access point takes the station's place in the running firmware**, and not a restart's. The driver has one radio and one set of buffers. The device goes on measuring, drawing and recording; to the reporter there is no network.
Both at once was not chosen: the session's 10 KB would stay in use, and an access point has to follow its station from channel to channel.

**The adapter that has the station has the point**, `platform/esp32_t5s3/adp_net.h`, and `adp_net_pure.c` decides between them: what was asked of the station meanwhile
is remembered, and done when the point is gone. No port: a PC has no such thing, and the simulator plays its states alone. Who joins is served by the composition, called on
the adapter's task, which may wait for the web server's end as the event loop may not. The core knows neither: it says when the set-up is wanted (`app_hooks_t::network_setup`)
and shows what the facts say.

**What the page is given goes the console's way**: `net_settings_make_*()` says whether it can be used, `net_settings_writer` has the event loop write it, and it
holds from the next start on (ADR 0065). The device then restarts by itself, 5 s later, since whoever has no cable has no `restart` either. A kept password is never
sent to the page. Left empty beside the same network it stays as it was, and the broker's beside the same user, whatever the address: a broker that moves takes its users along.
What is typed is seen, the passwords too: a wrong letter is found only after the restart, and the phone is in its owner's hand.

**The access point is protected by WPA3 for a phone that has it and by WPA2 for one that has not, with a password of eight digits drawn anew each time.** What is typed on the
page is the house's own password, and an open network would give it to whoever listens. Eight digits are what can be typed from a screen. Under WPA2 they can be found from what was
in the air while a phone joined, in minutes, and with them what it sent; under WPA3 they cannot. It is on the glass only while the set-up is open, and two phones at most can join.

**A QR code beside it** joins a phone without typing. The encoder is written here, bytes alone and the one or two sizes that are needed, and held in its tests to codes from
another encoder. A library would be a dependency for one picture.

**The page opens by itself**: a small DNS server answers every name with the device's address, and the web server every address with the way to the page, which is how a phone
notices a network that wants something of it. The address stands on the screen for a phone that does not. DHCP can say the same in an option of its own, 114 (RFC 8910); it asks for
HTTPS, and with it a certificate that no phone would take.

**It ends by itself**: with what was kept, with "Cancel", with leaving the page, or after ten minutes untouched (a CHOICE), and the station comes back. No deep sleep
while it is open, and no report of a battery's.

**The menu gets a seventh line.** Six of 77 px filled it, so its lines become 66 px high, 7.2 mm on this panel. The firmware's stays the last (ADR 0058). *Tiles since
2026-12-31, and the network's says its name, or what is the matter.*

### What a phone takes

**The Wi-Fi driver has the fewest buffers that Espressif names for this chip**, whatever it does: 3 static and 6 dynamic for receiving, and 6 for sending, where the defaults
are 10, 32 and 32, of 1.6 KB each (`sdkconfig.defaults`; ESP-IDF 5.5, "Wi-Fi Driver", "How to Configure Parameters", the rank "Minimum"). Measured without a phone, the access point and the
web server left 26.5 KB of internal RAM, more than a session does, and that looked like plenty. With the owner's phone it was 13.6 KB, for WPA3 and what is kept of one that
has joined, and each page sent took nearly all of that for a moment: it is copied for TCP and again for the driver. 1,327 bytes were left at the least, 267 the second time. The phone showed a white
page, and the card could not be written, so the recording stopped. With the fewer buffers 25 KB are free beside a phone, and 11.8 at the least. A session has 11.8 KB more too. The
price is throughput, which was not measured: by Espressif's table this rank has the least, and a message a minute needs none of it.

## What else was weighed

- **A restart into a mode of its own**: the simplest for the memory, and two restarts for each set-up, each of which moves BSEC's scale
  (`board_notes.md`, "Open items").
- **Trying the network before it is kept**, which takes the station beside the access point. A password typed wrong is found after the restart instead, and the page
  "Network" says so. Worth another look if it happens often.
- **Other buffers for the access point alone**: the driver taken down and set up again at each change, for a memory that the station can use as well.
- **The driver's and lwIP's buffers in PSRAM**: what ADR 0032 decided against, for the sake of a board whose rail dips. It stays the last lever.
- **WPA2 alone**, which would save some 5 KB, an ESTIMATE from the two measurements: it takes a password that is too long to type from a screen.
- **BLE**: ADR 0065.

## Consequences

- `CONFIG_ESP_WIFI_SOFTAP_SUPPORT` goes on: 0.8 KB of internal RAM for good, and with the web server 91 KB of the image, which is 122 KB larger in all.
- An `sdkconfig` from before is refused, for the access point and for the buffers.
- Each opening costs a session: the reporter begins another once the link is back, 5 to 11 s after the end.
- esp-mqtt says three lines at ERROR whenever the station goes from under a session. They mean nothing here.
- The page's words are needed in ten languages, beside the screen's.
