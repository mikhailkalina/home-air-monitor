#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""scripts/offer_firmware.py (docs/adr/0067-firmware-over-the-network.md) with a key of its own, an
image that is one by its header alone, a private mosquitto and the simulator as the board:

  * the key is the owner's alone to read, is made once, and its public half goes into a header;
  * what is refused: an image of no release, of another project, without BSEC, or not to be signed
    with the key that the boards know; an address that has something else;
  * the offer: the simulator reads it and says so to Home Assistant, its signature is good by
    openssl and the header, and the image comes from where it says;
  * who the offer is for: every board that the broker knows, and no simulator unless it is named;
  * its end: the offer taken back, on Ctrl-C and once the board runs what was offered.

  offer_firmware.py --script <path> --simulator <path> --mosquitto <path> --scenarios <dir>
                    --work <dir> [--with-mqtt]
"""

import argparse
import hashlib
import os
import re
import shutil
import signal
import stat
import struct
import subprocess
import sys
import time
import urllib.error
import urllib.request

from simulator_broker import (DEVICE, FIRMWARE_STATE, SKIPPED, Broker, Client, Sim, fail, free_port,
                              note, retained, wait_for)

VERSION = "v9.9.1"
OFFER = f"homeair/{DEVICE}/firmware/offer"
BOARD = "hac-a1b2c3d4e5f6"
BSEC = b"bme680_iaq_33v_300s_4d"
# A public key's DER up to the two numbers of its point: id-ecPublicKey, prime256v1 (RFC 5480).
P256_KEY = bytes.fromhex("3059301306072a8648ce3d020106082a8648ce3d03010703420004")


def an_image(path, version=VERSION, project="home_air_monitor", body=BSEC):
    """A header, a segment's, and esp_app_desc_t's beginning, as ESP-IDF 5.5 writes them."""
    data = bytes([0xE9, 6]) + bytes(22) + bytes(8)
    data += struct.pack("<IIII", 0xABCD5432, 0, 0, 0)
    data += version.encode().ljust(32, b"\0") + project.encode().ljust(32, b"\0") + bytes(144)
    data += body + bytes(i * 7 % 256 for i in range(5000))
    with open(path, "wb") as f:
        f.write(data)
    return data


class Script:
    def __init__(self, args):
        self.args = args
        self.key = os.path.join(args.work, "home", "key.pem")
        self.header = os.path.join(args.work, "fw_key.h")
        self.image = os.path.join(args.work, "image.bin")

    def command(self, name, *extra):
        own = [] if name == "withdraw" else ["--key", self.key, "--header", self.header]
        return [sys.executable, self.args.script, name, *own, *extra]

    def run(self, name, *extra):
        done = subprocess.run(self.command(name, *extra), capture_output=True, text=True,
                              timeout=30, check=False)
        return done.returncode, done.stdout + done.stderr

    def refuses(self, what, *extra):
        # No broker's address, which is the last thing to be refused.
        code, out = self.run("offer", self.image, "--broker", "none", *extra)
        if code == 0 or what not in out:
            fail(f"not refused for \"{what}\" (exit {code}):\n{out}")

    def start(self, name, *extra):
        out = open(os.path.join(self.args.work, f"{name}.txt"), "w+", encoding="utf-8")
        return subprocess.Popen(self.command("offer", self.image, *extra), stdout=out,
                                stderr=subprocess.STDOUT), out


def said(out):
    out.flush()
    out.seek(0)
    return out.read()


def ends(process, out, within=10):
    try:
        code = process.wait(timeout=within)
    except subprocess.TimeoutExpired:
        process.kill()
        fail(f"the script did not end within {within} s:\n{said(out)}")
    if code != 0 or "the offer is taken back" not in said(out):
        fail(f"the script ended with {code}:\n{said(out)}")


def the_key(script):
    code, out = script.run("key")
    if code != 0 or stat.S_IMODE(os.stat(script.key).st_mode) != 0o600:
        fail(f"no key, or one that others can read:\n{out}")
    with open(script.header, encoding="utf-8") as f:
        first = f.read()
    code, out = script.run("key")
    with open(script.header, encoding="utf-8") as f:
        if code != 0 or f.read() != first:
            fail(f"a second `key` changed something:\n{out}")
    note("the key: made once, the owner's alone to read, its public half in the header")
    return bytes(int(b, 16) for b in re.findall(r"0x([0-9a-f]{2}),", first))


def what_is_refused(script):
    for version in ("v9.9.1-2-g1a2b3c4", "v9.9.1-dirty", "v9.9", "v09.9.1"):
        an_image(script.image, version=version)
        script.refuses("is no release", "--serve")
    an_image(script.image, project="slideshow")
    script.refuses("is slideshow's", "--serve")
    an_image(script.image, body=b"")
    script.refuses("no BSEC", "--serve")
    an_image(script.image)
    # Past the image and the key.
    script.refuses("none: mqtt://", "--serve")
    script.refuses("an http:// address", "--url", "https://127.0.0.1/x.bin")
    with open(script.header, encoding="utf-8") as f:
        good = f.read()
    with open(script.header, "w", encoding="utf-8") as f:
        f.write(good.replace("0x", "0x0", 1).replace("0x0", "0x", 1).replace(", 0x", ", 0x00, 0x", 1))
    script.refuses("is not the key in", "--serve")
    with open(script.header, "w", encoding="utf-8") as f:
        f.write(good)
    note("refused: no release, another project, no BSEC, https, a key that no board knows")


def check_offer(script, public, line, data):
    """As a board reads it (core/reporting/firmware_offers.h), and by openssl."""
    version, length, sha256, signature, url = line.split(" ")
    if (version, length, sha256) != (VERSION, str(len(data)), hashlib.sha256(data).hexdigest()):
        fail(f"not this image's offer: {line}")
    paths = [os.path.join(script.args.work, n) for n in ("public.der", "text.sig", "text")]
    raw = bytes.fromhex(signature)
    numbers = b""
    for n in (raw[:32], raw[32:]):
        value = int.from_bytes(n, "big")
        body = value.to_bytes(value.bit_length() // 8 + 1, "big")
        numbers += bytes([2, len(body)]) + body
    for path, content in zip(paths, (P256_KEY + public, bytes([0x30, len(numbers)]) + numbers,
                                     f"firmware {version} {length} {sha256}".encode())):
        with open(path, "wb") as f:
            f.write(content)
    done = subprocess.run(["openssl", "dgst", "-sha256", "-verify", paths[0], "-keyform", "DER",
                           "-signature", paths[1], paths[2]], capture_output=True, text=True,
                          check=False)
    if done.returncode != 0:
        fail(f"the signature is not good: {done.stdout}{done.stderr}")
    with urllib.request.urlopen(url, timeout=5) as answer:
        if answer.headers["Content-Length"] != length or answer.read() != data:
            fail(f"{url} has something else")
    try:
        urllib.request.urlopen(url.rsplit("/", 1)[0] + "/", timeout=5)
        fail("the server has more than the image")
    except urllib.error.HTTPError as e:
        if e.code != 404:
            fail(f"the server says {e.code} to what it does not have")
    return url


def publish(port, topic, text):
    c = Client(port, f"hac-test-says-{os.getpid()}")
    c.publish(topic, text, retain=True)
    c.close()


def the_simulator_takes_it(script, public, data, port):
    sim = Sim(script.args, port, "sim", ["--duration", "0"])
    try:
        wait_for("the simulator's firmware", lambda k: FIRMWARE_STATE in k, port, [FIRMWARE_STATE],
                 within=15)
        broker = f"mqtt://127.0.0.1:{port}"
        serving, out = script.start("serving", "--broker", broker, "--board", DEVICE, "--serve",
                                    "--port", str(free_port()))
        wait_for("the offer in the simulator's words", lambda k: VERSION in k[FIRMWARE_STATE], port,
                 [FIRMWARE_STATE], within=10)
        url = check_offer(script, public, retained(port, [OFFER])[OFFER], data)
        # The same by an address that it does not serve itself.
        code, text = script.run("offer", script.image, "--broker", broker, "--board", DEVICE,
                                "--url", url)
        if code != 0 or f"{DEVICE} has the offer" not in text:
            fail(f"the simulator's answer was not heard:\n{text}")
        script.refuses("404", "--url", url + "x")
        serving.send_signal(signal.SIGINT)
        ends(serving, out)
        wait_for("the offer gone", lambda k: VERSION not in k[FIRMWARE_STATE], port,
                 [FIRMWARE_STATE], within=10)
        if OFFER in retained(port, [OFFER]):
            fail("the broker keeps the offer after Ctrl-C")
        note("the simulator had the offer, and has it no more; its signature and its image good")
    finally:
        sim.kill()


def every_board_until_it_runs(script, port):
    state = f"homeair/{BOARD}/firmware/state"
    publish(port, f"homeair/{BOARD}/status", "offline")
    broker = f"mqtt://127.0.0.1:{port}"
    serving, out = script.start("until_it_runs", "--broker", broker, "--serve", "--port",
                                str(free_port()))
    wait_for("the offer to the board", lambda k: len(k) == 1, port, ["homeair/+/firmware/offer"],
             within=10)
    if f"homeair/{BOARD}/firmware/offer" not in retained(port, ["homeair/+/firmware/offer"]):
        fail("the offer went to the simulator, not to the board")
    said_of = '{"installed_version":"%s","latest_version":"%s","in_progress":%s}'
    publish(port, state, said_of % ("v0.6.1", VERSION, "true"))
    time.sleep(0.5)
    publish(port, state, said_of % ("v0.6.1", VERSION, "false"))
    time.sleep(0.5)
    if serving.poll() is not None or "firewall" not in said(out):
        fail(f"it ended before the board ran the firmware, or did not see it give up:\n{said(out)}")
    publish(port, state, said_of % (VERSION, VERSION, "false"))
    ends(serving, out)
    if retained(port, ["homeair/+/firmware/offer"]):
        fail("the broker keeps an offer")
    note("a board that is away has the offer too; it ran what was offered, and that was the end")

    code, text = script.run("withdraw", "--broker", broker)
    if code != 0 or BOARD not in text:
        fail(f"withdraw:\n{text}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--script", required=True)
    parser.add_argument("--simulator", required=True)
    parser.add_argument("--mosquitto", default="")
    parser.add_argument("--mosquitto-passwd", default="")
    parser.add_argument("--scenarios", required=True)
    parser.add_argument("--work", required=True)
    parser.add_argument("--with-mqtt", action="store_true")
    args = parser.parse_args()
    if shutil.which("openssl") is None:
        print("not exercised: no openssl here")
        return SKIPPED
    shutil.rmtree(args.work, ignore_errors=True)
    os.makedirs(args.work)

    script = Script(args)
    public = the_key(script)
    what_is_refused(script)
    if not args.with_mqtt or not args.mosquitto:
        print("the rest not exercised: no broker, or a simulator without libmosquitto")
        return SKIPPED
    data = an_image(script.image)
    port = free_port()
    broker = Broker(args.mosquitto, port, args.work)
    try:
        broker.start()
        the_simulator_takes_it(script, public, data, port)
        every_board_until_it_runs(script, port)
    finally:
        broker.stop()
    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
