#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Offers a firmware to the boards at home, which fetch it themselves when somebody asks for it, at
the board or in Home Assistant (docs/adr/0067-firmware-over-the-network.md).

  offer_firmware.py key
      Once: makes the owner's key, outside this repository, and writes its public half into
      apps/firmware_esp32/main/fw_key.h. A board takes over the network only what this key has
      signed, from the first image on that was built with that file. Keep a copy of the key: with a
      new one a board needs one more update from the card, or over USB.

  offer_firmware.py offer <image.bin> --broker mqtt://<host>[:1883] --user <user> --serve
      Signs the image and offers it. With --serve it is fetched from this machine, for as long as
      this runs: until every board has it, or Ctrl-C, and then the offer is taken back. With --url
      http://... it lies there already, for good; that it does is checked first.

  offer_firmware.py withdraw --broker mqtt://<host>[:1883] --user <user>
      Takes the offer back: for a release that nobody else is to install. Once the boards have it
      there is no need: an offer counts only while it is newer than what runs, and the next takes
      its place. An image has to lie at its --url for as long as its offer stands.

The boards are those that the broker knows by their homeair/<id>/status, but for a simulator, or
those named with --board. The password is $HAC_MQTT_PASSWORD, or is asked for: never an argument.
The user has to be allowed, in mosquitto's acl:

  topic read  homeair/+/status
  topic read  homeair/+/firmware/state
  topic write homeair/+/firmware/offer

Only a release is offered: an image that git describe calls v0.6.2 and nothing more, so tag first
and build then. Needs openssl beside Python's own library.

With --serve the boards come to this machine, port 8070. Windows lets nobody into WSL until it is
told to, once, in a PowerShell of the administrator's (the id is WSL's, the same everywhere):

  New-NetFirewallHyperVRule -Name hac-firmware -DisplayName "Firmware for the boards at home" `
      -VMCreatorId '{40E0AC32-46A5-438A-A0B2-2B479E8F2E90}' -Direction Inbound -Action Allow `
      -Protocol TCP -LocalPorts 8070 -RemoteAddresses LocalSubnet4

On a PC whose policy allows no rules of its own the rule stands there and does nothing: its
EnforcementStatus is LocalRulesDisallowed. Then the image goes to a web server at home, the
broker's machine for one, and is offered with --url. There "python3 -m http.server 8070 --directory
<folder>" will do.
"""

import argparse
import getpass
import hashlib
import http.server
import json
import os
import re
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import urllib.parse
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KEY_HEADER = os.path.join(ROOT, "apps/firmware_esp32/main/fw_key.h")
KEY_FILE = os.path.join(os.path.expanduser("~"), ".config/home-air-monitor/firmware_key.pem")

PROJECT = "home_air_monitor"  # apps/firmware_esp32/CMakeLists.txt
RELEASE = re.compile(r"v(0|[1-9]\d{0,4})\.(0|[1-9]\d{0,4})\.(0|[1-9]\d{0,4})")
SLOT_BYTES = 4 * 1024 * 1024  # apps/firmware_esp32/partitions.csv
URL_MAX = 127  # core/domain/firmware.h, without the terminator
BSEC_CONFIGURATION = b"bme680_iaq_33v_300s_4d"  # what an image with BSEC has in it
PORT = 8070  # CHOICE: this machine's, for --serve
BOARD_ID = re.compile(r"hac-[0-9a-f]{12}")  # core/reporting/topics.h: a simulator has another
KEPT_WITHIN_S = 1.5  # CHOICE: by when a broker at home has said what it keeps
ANSWER_WITHIN_S = 10.0  # CHOICE: by when a board that is there says that it has the offer
PING_S = 30.0


def give_up(message):
    sys.exit(f"offer_firmware: {message}")


def say(message):
    print(message, flush=True)


# --- the key, by openssl -------------------------------------------------------------------------

def openssl(*args, data=None):
    try:
        done = subprocess.run(["openssl", *args], input=data, capture_output=True, check=False)
    except FileNotFoundError:
        give_up("no openssl here: apt install openssl")
    if done.returncode != 0:
        give_up(f"openssl {args[0]}: {done.stderr.decode(errors='replace').strip()}")
    return done.stdout


def public_half(key_file):
    """x and y of the key's point, 32 bytes each: the end of its DER."""
    if not os.path.exists(key_file):
        give_up(f"no key at {key_file}: make one with `{sys.argv[0]} key`")
    der = openssl("pkey", "-in", key_file, "-pubout", "-outform", "DER")
    if len(der) != 91 or der[26] != 0x04:
        give_up(f"{key_file} is no key on the curve P-256")
    return der[27:]


def header_text(public):
    rows = [public[i:i + 16] for i in range(0, len(public), 16)]
    lines = "\n".join("    " + " ".join(f"0x{b:02x}," for b in row) for row in rows)
    return f"""// SPDX-License-Identifier: Apache-2.0
//
// Whose firmware this board takes over the network (docs/adr/0067-firmware-over-the-network.md):
// the public half of its owner's key, x and y of a point of the curve P-256. No secret. The other
// half is on the owner's PC and nowhere here. Written by `scripts/offer_firmware.py key`.

#ifndef HAC_APPS_FIRMWARE_ESP32_FW_KEY_H
#define HAC_APPS_FIRMWARE_ESP32_FW_KEY_H

#include <stdint.h>

#include "image_signature.h"

// clang-format off
static const uint8_t k_fw_key[IMAGE_SIGNATURE_KEY_BYTES] = {{
{lines}
}};
// clang-format on

#endif  // HAC_APPS_FIRMWARE_ESP32_FW_KEY_H
"""


def header_key(header):
    if not os.path.exists(header):
        return None
    with open(header, encoding="utf-8") as f:
        found = re.findall(r"0x([0-9a-f]{2}),", f.read())
    return bytes(int(b, 16) for b in found)


def make_key(args):
    if os.path.exists(args.key):
        say(f"the key is there already: {args.key}")
    else:
        os.makedirs(os.path.dirname(os.path.abspath(args.key)), mode=0o700, exist_ok=True)
        pem = openssl("genpkey", "-algorithm", "EC", "-pkeyopt", "ec_paramgen_curve:P-256")
        with open(os.open(args.key, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "wb") as f:
            f.write(pem)
        say(f"a new key: {args.key}\nkeep a copy of it somewhere else, and show it to nobody")
    public = public_half(args.key)
    before = header_key(args.header)
    if before == public:
        say(f"its public half is in {args.header} already")
        return
    with open(args.header, "w", encoding="utf-8") as f:
        f.write(header_text(public))
    say(f"its public half is written to {args.header}")
    if before is not None:
        say("which had another one: a board takes nothing more over the network until it has got "
            "an image with this one from the card or over USB")


def der_number(raw):
    """An unsigned number as DER has it: no zeroes before it but one that keeps it positive."""
    body = raw.lstrip(b"\0") or b"\0"
    body = b"\0" + body if body[0] & 0x80 else body
    return bytes([0x02, len(body)]) + body


def raw_signature(der):
    """r and s, 32 bytes each, out of openssl's SEQUENCE of two INTEGERs."""
    out, at = b"", 2
    for _ in range(2):
        length = der[at + 1]
        out += der[at + 2:at + 2 + length].lstrip(b"\0").rjust(32, b"\0")
        at += 2 + length
    return out


def sign(key_file, text):
    signature = raw_signature(openssl("dgst", "-sha256", "-sign", key_file, data=text))
    check_signature(key_file, text, signature)
    return signature


def check_signature(key_file, text, signature):
    """What a board will do, with openssl: that this script reads its DER rightly."""
    body = der_number(signature[:32]) + der_number(signature[32:])
    with tempfile.TemporaryDirectory() as tmp:
        public, der = os.path.join(tmp, "key"), os.path.join(tmp, "signature")
        openssl("pkey", "-in", key_file, "-pubout", "-out", public)
        with open(der, "wb") as f:
            f.write(bytes([0x30, len(body)]) + body)
        openssl("dgst", "-sha256", "-verify", public, "-signature", der, data=text)


# --- the image -------------------------------------------------------------------------------------

class Image:
    """ESP-IDF's: a header of 24 bytes, a segment's of 8, and the app's description."""

    def __init__(self, path):
        try:
            with open(path, "rb") as f:
                self.data = f.read()
        except OSError as e:
            give_up(f"{path}: {e.strerror}")
        if len(self.data) < 288 or self.data[0] != 0xE9 or self.word(32) != 0xABCD5432:
            give_up(f"{path} is no image of an app")
        if self.text(80) != PROJECT:
            give_up(f"{path} is {self.text(80)}'s, not {PROJECT}'s")
        if len(self.data) > SLOT_BYTES:
            give_up(f"{path} is longer than the board's slot for it")
        self.version = self.text(48)
        self.sha256 = hashlib.sha256(self.data).hexdigest()
        self.has_bsec = BSEC_CONFIGURATION in self.data

    def word(self, at):
        return struct.unpack_from("<I", self.data, at)[0]

    def text(self, at):
        return self.data[at:at + 32].split(b"\0")[0].decode(errors="replace")

    def signed_text(self):
        """core/reporting/firmware_offers.h's firmware_offer_signed_text()."""
        return f"firmware {self.version} {len(self.data)} {self.sha256}".encode()

    def offer(self, signature, url):
        return f"{self.version} {len(self.data)} {self.sha256} {signature.hex()} {url}"


def image_to_offer(args):
    image = Image(args.image)
    if not RELEASE.fullmatch(image.version):
        give_up(f"{image.version} is no release: commit, tag it v0.x.y, and build then")
    if not image.has_bsec and not args.without_bsec:
        give_up("this image has no BSEC in it, so a board would lose its air quality: build it as "
                "CLAUDE.md says, or say --without-bsec")
    if public_half(args.key) != header_key(args.header):
        give_up(f"{args.key} is not the key in {args.header}: no board would take what it signs")
    return image


# --- where the image lies --------------------------------------------------------------------------

def check_url(url, image):
    """That the board will find there what is offered."""
    parts = urllib.parse.urlsplit(url)
    if parts.scheme != "http" or not parts.hostname or len(url) > URL_MAX or " " in url:
        give_up(f"{url}: an http:// address of {URL_MAX} characters at most")
    try:
        with urllib.request.urlopen(url, timeout=10) as answer:
            found = answer.read(SLOT_BYTES + 1)
            length = answer.headers.get("Content-Length")
    except OSError as e:
        give_up(f"{url}: {e}")
    if hashlib.sha256(found).hexdigest() != image.sha256:
        give_up(f"{url} has something else than the image")
    if length != str(len(image.data)):
        give_up(f"{url}: the server does not say how long the image is, and a board wants to know")


def server_of(image, port, visitors):
    """This machine's web server, with the image and nothing else."""

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):  # noqa: N802, the library's name
            if self.path != f"/{image.version}.bin":
                self.send_error(404)
                return
            visitors.append(self.client_address[0])
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            self.send_header("Content-Length", str(len(image.data)))
            self.end_headers()
            self.wfile.write(image.data)

        def log_message(self, format, *args):  # noqa: A002, the library's name
            say(f"  {self.address_string()}: {format % args}")

    try:
        server = http.server.ThreadingHTTPServer(("", port), Handler)
    except OSError as e:
        give_up(f"port {port}: {e.strerror}")
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server


# --- the broker: as much of MQTT 3.1.1 as this takes ------------------------------------------------

def utf8(text):
    data = text.encode()
    return struct.pack(">H", len(data)) + data


class Broker:
    def __init__(self, address, user, password):
        url = urllib.parse.urlsplit(address)
        if url.scheme != "mqtt" or not url.hostname or url.username:
            give_up(f"{address}: mqtt://<host>[:<port>], the user by --user")
        self.buf = b""
        try:
            self.sock = socket.create_connection((url.hostname, url.port or 1883), timeout=5)
            # What a board at home reaches this machine by.
            self.own_address = self.sock.getsockname()[0]
            self.log_in(user, password)
        except OSError as e:
            give_up(f"{address}: {e}")
        self.pinged = time.monotonic()

    def log_in(self, user, password):
        flags = 0x02 | (0x80 if user else 0) | (0x40 if password else 0)
        body = utf8("MQTT") + bytes([4, flags]) + struct.pack(">H", int(2 * PING_S))
        body += utf8(f"hac-offer-{os.getpid()}")
        body += (utf8(user) if user else b"") + (utf8(password) if password else b"")
        self.send(0x10, body)
        kind, answer = self.read(5.0)
        if kind != 0x20 or answer[1] != 0:
            raise OSError("the broker refuses this user" if kind == 0x20 else "no answer")

    def send(self, header, body):
        n, length = len(body), b""
        while True:
            n, low = n >> 7, n & 0x7F
            length += bytes([low | (0x80 if n else 0)])
            if not n:
                break
        self.sock.sendall(bytes([header]) + length + body)

    def packet(self):
        n = 0
        for i in range(1, 5):
            if len(self.buf) <= i:
                return None
            n |= (self.buf[i] & 0x7F) << (7 * (i - 1))
            if not self.buf[i] & 0x80:
                break
        if len(self.buf) < i + 1 + n:
            return None
        first, body, self.buf = self.buf[0], self.buf[i + 1:i + 1 + n], self.buf[i + 1 + n:]
        return first, body

    def read(self, seconds):
        until = time.monotonic() + seconds
        while (packet := self.packet()) is None:
            left = until - time.monotonic()
            if left <= 0:
                return None, None
            self.sock.settimeout(left)
            try:
                data = self.sock.recv(65536)
            except TimeoutError:
                return None, None
            if not data:
                raise OSError("the broker has closed the connection")
            self.buf += data
        return packet

    def subscribe(self, *filters):
        self.send(0x82, struct.pack(">H", 1) + b"".join(utf8(f) + b"\0" for f in filters))

    def keep(self, topic, text):
        """Published and kept by the broker; "" takes back what it keeps."""
        self.send(0x31, utf8(topic) + text.encode())

    def messages(self, seconds):
        """What comes within `seconds`: (topic, text)."""
        until = time.monotonic() + seconds
        while (left := until - time.monotonic()) > 0:
            if time.monotonic() - self.pinged > PING_S:
                self.send(0xC0, b"")
                self.pinged = time.monotonic()
            kind, body = self.read(min(left, PING_S))
            if kind is not None and kind & 0xF0 == 0x30:
                n = struct.unpack(">H", body[:2])[0]
                yield body[2:2 + n].decode(), body[2 + n:].decode(errors="replace")

    def close(self):
        self.send(0xE0, b"")
        self.sock.close()


def connect(args):
    password = os.environ.get("HAC_MQTT_PASSWORD")
    if args.user and password is None:
        password = getpass.getpass(f"the password of {args.user}: ")
    return Broker(args.broker, args.user, password)


class Boards:
    """Those that an offer goes to, and what each has said of its firmware."""

    def __init__(self, broker, args, visitors=None):
        self.broker, self.prefix = broker, args.prefix
        self.visitors = visitors  # who has come for the image, or None: elsewhere
        self.ids, self.there, self.says = [], {}, {}
        broker.subscribe(f"{self.prefix}/+/status", f"{self.prefix}/+/firmware/state")
        self.listen(KEPT_WITHIN_S)
        self.ids = args.board or sorted(b for b in self.there if BOARD_ID.fullmatch(b))
        if not self.ids:
            give_up(f"no board known to this broker, or its user may not read {self.prefix}/+/status")

    def listen(self, seconds, until=lambda: False):
        for topic, text in self.broker.messages(seconds):
            board, what = topic[len(self.prefix) + 1:].split("/", 1)
            if what == "status":
                self.there[board] = text == "online"
            elif text:
                self.hear(board, json.loads(text))
            if until():
                return

    def hear(self, board, state):
        before, self.says[board] = self.says.get(board, {}), state
        if board not in self.ids or state == before:
            return
        runs, latest = state.get("installed_version"), state.get("latest_version")
        what = "installs" if state.get("in_progress") else "is offered"
        say(f"  {board}: runs {runs}" + (f", {what} {latest}" if latest != runs else ""))
        if before.get("in_progress") and not state.get("in_progress") and self.visitors == []:
            say("  ... and gave up without having come here for it: does this machine's firewall "
                "let it in?")

    def offer(self, text):
        for board in self.ids:
            self.broker.keep(f"{self.prefix}/{board}/firmware/offer", text)

    def all(self, key, version, boards=None):
        return all(self.says.get(b, {}).get(key) == version
                   for b in (self.ids if boards is None else boards))


# --- the commands ------------------------------------------------------------------------------------

def wait_for_answers(boards, version):
    there = [b for b in boards.ids if boards.there.get(b)]
    boards.listen(ANSWER_WITHIN_S, lambda: boards.all("latest_version", version, there))
    for board in boards.ids:
        if boards.all("latest_version", version, [board]):
            say(f"{board} has the offer")
        elif board in there:
            say(f"{board} has not said that it has the offer: a firmware without updates over the "
                f"network, or a user who may not write {boards.prefix}/+/firmware/offer")
        else:
            say(f"{board} is not there now, on a battery as a rule: it hears of it at its next "
                "report")


def serve_until_done(boards, version):
    say("Ctrl-C ends it and takes the offer back")
    try:
        while not boards.all("installed_version", version):
            boards.listen(PING_S, lambda: boards.all("installed_version", version))
        say(f"every board runs {version}")
    except KeyboardInterrupt:
        say("")


def offer(args):
    image = image_to_offer(args)
    signature = sign(args.key, image.signed_text())
    if args.url:
        check_url(args.url, image)
    broker = connect(args)
    url = args.url or f"http://{broker.own_address}:{args.port}/{image.version}.bin"
    visitors = []
    server = server_of(image, args.port, visitors) if args.serve else None
    if server is not None:
        check_url(url, image)
        visitors.clear()
    boards = Boards(broker, args, visitors if server is not None else None)
    say(f"offering {image.version}, {len(image.data)} bytes, at {url}")
    boards.offer(image.offer(signature, url))
    wait_for_answers(boards, image.version)
    if server is not None:
        serve_until_done(boards, image.version)
        boards.offer("")
        say("the offer is taken back")
        server.shutdown()
    broker.close()


def withdraw(args):
    broker = connect(args)
    boards = Boards(broker, args)
    boards.offer("")
    say(f"nothing is offered any more to {', '.join(boards.ids)}")
    broker.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    key = commands.add_parser("key", help="make the owner's key, and write its public half")
    put_out = commands.add_parser("offer", help="sign an image and offer it to the boards")
    take_back = commands.add_parser("withdraw", help="take the offer back")
    for p in (key, put_out):
        p.add_argument("--key", default=os.environ.get("HAC_FIRMWARE_KEY", KEY_FILE),
                       help="the owner's key ($HAC_FIRMWARE_KEY, or %(default)s)")
        p.add_argument("--header", default=KEY_HEADER, help=argparse.SUPPRESS)
    for p in (put_out, take_back):
        p.add_argument("--broker", required=True, help="mqtt://<host>[:<port>]")
        p.add_argument("--user", help="the broker's; the password from $HAC_MQTT_PASSWORD")
        p.add_argument("--board", action="append", help="this one alone, by its id; more than once")
        p.add_argument("--prefix", default="homeair", help="of the topics (%(default)s)")
    put_out.add_argument("image", help="build-bsec/home_air_monitor.bin")
    where = put_out.add_mutually_exclusive_group(required=True)
    where.add_argument("--serve", action="store_true", help="from this machine, while this runs")
    where.add_argument("--url", help="the image lies there already")
    put_out.add_argument("--port", type=int, default=PORT, help="for --serve (%(default)s)")
    put_out.add_argument("--without-bsec", action="store_true", help="offer an image without BSEC")
    args = parser.parse_args()
    try:
        {"key": make_key, "offer": offer, "withdraw": withdraw}[args.command](args)
    except OSError as e:
        give_up(f"{e}; an offer that the broker has got stands until `withdraw`")


if __name__ == "__main__":
    main()
