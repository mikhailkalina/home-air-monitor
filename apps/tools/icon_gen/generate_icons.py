#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
#
# Draws the icons of theme_ordinary and writes core/ui/icons/icons_ordinary.generated.c: a
# theme_icons_t (core/ui/theme.h), one-bit pictures by their role. Not part of the CMake
# build: run it by hand after changing a drawing, and commit the result.
#
# Requires Pillow: pip install pillow
#
# Usage:
#   python apps/tools/icon_gen/generate_icons.py
#
# Each is drawn eight times as large and brought down to one bit a pixel, so that a
# slanted line is as even as one bit allows. The shapes are the ones that the owner agreed
# to on 2026-12-27 (docs/phase-6-ui.md, "The home screen, as drawn"). What stands inside or
# beside another shape keeps CLEAR of it: at one bit closer things grow together.

import datetime
import math
import pathlib
import shutil
import subprocess

from PIL import Image, ImageDraw

ROOT = pathlib.Path(__file__).resolve().parents[3]
OUT_PATH = ROOT / "core" / "ui" / "icons" / "icons_ordinary.generated.c"

SCALE = 8
THRESHOLD = 128
CLEAR = 3  # white between two parts of an icon, its own pixels
HOLLOW = 2  # the outline of a part that is not filled


class Pen:
    """Shapes in the icon's own pixels, fractions allowed; ink 0 takes away."""

    def __init__(self, draw):
        self.d = draw

    @staticmethod
    def _px(points):
        return [(x * SCALE, y * SCALE) for x, y in points]

    def line(self, points, width=3, ink=255):
        self.d.line(self._px(points), fill=ink, width=int(width * SCALE), joint="curve")
        for x, y in points:  # round ends
            self.disc(x, y, width / 2, ink)

    def polygon(self, points, ink=255):
        self.d.polygon(self._px(points), fill=ink)

    @staticmethod
    def _within(x0, y0, x1, y1):  # Pillow draws the last column and row too
        return [x0 * SCALE, y0 * SCALE, x1 * SCALE - 1, y1 * SCALE - 1]

    def oval(self, x0, y0, x1, y1, ink=255):
        self.d.ellipse(self._within(x0, y0, x1, y1), fill=ink)

    def disc(self, x, y, r, ink=255):
        self.oval(x - r, y - r, x + r, y + r, ink)

    def arc(self, x, y, r, start, end, width, ink=255):
        box = self._within(x - r, y - r, x + r, y + r)
        self.d.arc(box, start, end, fill=ink, width=int(width * SCALE))

    def box(self, x0, y0, x1, y1, radius=0, ink=255):
        self.d.rounded_rectangle(self._within(x0, y0, x1, y1), radius * SCALE, fill=ink)


def one_bit(image):
    return image.point(lambda v: 255 if v >= THRESHOLD else 0)


def drawn(width, height, draw, size=None):
    """`draw`n on a canvas of width x height, and as large as that or `size`."""
    image = Image.new("L", (width * SCALE, height * SCALE), 0)
    draw(Pen(ImageDraw.Draw(image)))
    return one_bit(image.resize(size or (width, height), Image.LANCZOS))


# --- the marks beside a name ---------------------------------------------------


def stale(p):  # a clock: the number is real, and old
    p.disc(16, 16, 14)
    p.disc(16, 16, 11, 0)
    p.line([(16, 10), (16, 17), (21, 17)], 3)


def not_calibrated(p):  # a question mark
    p.arc(16, 9.5, 7.5, 180, 90, 4)
    p.box(14, 13, 18, 21.5)
    p.disc(16, 27.5, 2.6)


# --- what stands in a number's place ---------------------------------------------


def warming_up(p):  # an hourglass
    for y in (2, 57):
        p.box(8, y, 56, y + 5, 2)
    p.line([(15, 4), (15, 14), (28, 32), (15, 50), (15, 60)], 4)
    p.line([(49, 4), (49, 14), (36, 32), (49, 50), (49, 60)], 4)
    p.polygon([(23, 58), (41, 58), (32, 44)])
    p.polygon([(24, 17), (40, 17), (32, 29)])


def failed(p):  # a cross, knocked out of a solid block
    p.box(2, 2, 62, 62, 8)
    p.line([(19, 19), (45, 45)], 7, 0)
    p.line([(45, 19), (19, 45)], 7, 0)


def no_sensor(p):  # a dash
    p.box(5, 30, 59, 37, 3)


# --- the bar ---------------------------------------------------------------------


def strike(p, width, height, around=9):  # crossed out, the line clear of what it crosses
    ends = [(3, height - 4), (width - 4, 3)]
    p.line(ends, around, 0)
    p.line(ends, 3)


def updated(p):  # an arrow that comes round
    p.arc(15, 17, 11, -20, 270, 3.5)
    p.polygon([(14, 1), (14, 14.5), (24, 7.75)])


# A dot and two arcs in a phone's proportions, all heavy; what the signal does not reach is
# hollow. An arc is its radius, how high its middle stands and half its angle.
WIFI_W, WIFI_H = 54, 40
WIFI_STROKE = 8
WIFI_ARCS = ((15, 19, 45), (35, 4.5, 39.5))
WIFI_DOT = (33.5, 5)  # how high, the radius


def wifi(level, lost=False):
    middle = WIFI_W / 2

    def arc(p, r, top, half, width, ink):
        p.arc(middle, top + r, r + width / 2, 270 - half, 270 + half, width, ink)
        for side in (-1, 1):  # round ends
            a = side * math.radians(half)
            p.disc(middle + r * math.sin(a), top + r - r * math.cos(a), width / 2, ink)

    def draw(p):
        y, r = WIFI_DOT
        p.disc(middle, y, r)
        if level < 1:
            p.disc(middle, y, r - HOLLOW, 0)
        for i, (r, top, half) in enumerate(WIFI_ARCS):
            arc(p, r, top, half, WIFI_STROKE, 255)
            if level < i + 2:
                arc(p, r, top, half, WIFI_STROKE - 2 * HOLLOW, 0)
        if lost:
            strike(p, WIFI_W, WIFI_H, 13)  # or a splinter is left of the smaller arc

    return drawn(WIFI_W, WIFI_H, draw)


def cloud(kind):
    def shape(p, inset, ink):
        p.disc(15, 24, 11 - inset, ink)
        p.disc(27, 17, 14 - inset, ink)
        p.disc(40, 25, 10 - inset, ink)
        p.box(15, 18 + inset, 40, 35 - inset, 0, ink)

    def draw(p):
        shape(p, 0, 255)
        shape(p, 3, 0)
        if kind == "sent":
            p.line([(20, 19.5), (25, 24.5), (33, 14.5)], 3.5)
        if kind == "behind":
            for x in (18, 27, 36):
                p.disc(x, 23, 2.6)
        if kind == "failed":
            p.box(25, 9, 29, 21, 1)
            p.box(25, 24, 29, 28, 1)
        if kind == "none":
            strike(p, 52, 40)

    return drawn(52, 40, draw)


# A finger that taps, drawn by hand, a pixel a character.
FINGER = [
    ".......########..............",
    ".....############............",
    "....####......####...........",
    "...###..........###..........",
    "...##............##..........",
    "..##......##......##.........",
    "..##....######....##.........",
    ".###...###..###...###........",
    ".##....##....##....##........",
    ".##....##....##....##........",
    ".##....##....##....##........",
    ".##....##....##....##........",
    "..##...##....##...##.........",
    ".......##....##..............",
    ".......##....##..............",
    ".......##....##..............",
    ".......##....##..............",
    ".......##....###.............",
    ".......##....########........",
    ".......##.....###########....",
    "...##..##............######..",
    ".########................###.",
    ".########.................###",
    "###...###..................##",
    ".##....##..................##",
    ".##........................##",
    ".###.......................##",
    "..###.....................##.",
    "...###....................##.",
    "....###...................##.",
    ".....###..................##.",
    "......###.................##.",
    ".......###...............##..",
    ".........###.............##..",
    "..........#################..",
    "...........###############...",
]
TOUCH_SIDE = 40
FINGER_AT = (6, 2)
THUMB = (6, 20, 14, 28)


def touch(works):
    image = Image.new("L", (TOUCH_SIDE, TOUCH_SIDE), 0)
    for y, row in enumerate(FINGER):
        for x, pixel in enumerate(row):
            if pixel == "#":
                image.putpixel((FINGER_AT[0] + x, FINGER_AT[1] + y), 255)
    if not works:
        ends = [(3, TOUCH_SIDE - 4), (TOUCH_SIDE - 4, 3)]
        image.paste(0, (0, 0), drawn(TOUCH_SIDE, TOUCH_SIDE, lambda p: p.line(ends, 9)))
        image.paste(0, THUMB)  # what the line leaves of it is a speck
        image.paste(255, (0, 0), drawn(TOUCH_SIDE, TOUCH_SIDE, lambda p: p.line(ends, 3)))
    return image


# What the cable is for: a serial port on somebody's PC, or its disk. One place, one size.
USB_W, USB_H = 52, 40


def usb(p):  # the trident
    p.disc(6, 20.5, 5)
    p.box(6, 19, 43, 22)
    p.polygon([(42, 14), (42, 27), (52, 20.5)])
    p.line([(13, 20.5), (22, 10.5), (31, 10.5)], 3)
    p.disc(33, 10.5, 4)
    p.line([(18, 20.5), (27, 30.5), (33, 30.5)], 3)
    p.box(31, 27, 38, 34)


def disk(p):  # a memory stick, its plug to the right
    p.box(1, 8, 36, 33, 6)
    p.box(33, 11, 51, 30, 1.5)
    p.box(36, 14, 48, 27, 0, 0)
    for y in (16, 22):  # the plug's two windows
        p.box(40, y, 44, y + 3)


# A battery in a phone's proportions: a wall and, CLEAR of it, the contact; then how much of
# it is full: its ends stand beside the two digits of a percentage and between them, none cut.
BATTERY_H = 44
WALL = 3
CORNER = 14
BODY_W = 80
CONTACT_W, CONTACT_H = 5, 20
CHARGE_ENDS = (18, 41, 63, BODY_W - WALL)  # by its bars (core/domain/measurement.h)
BATTERY_W = BODY_W + CLEAR + CONTACT_W


def inside(p, ink):
    p.box(WALL, WALL, BODY_W - WALL, BATTERY_H - WALL, CORNER - WALL, ink)


def battery(p):
    left, top = BATTERY_W - CONTACT_W, (BATTERY_H - CONTACT_H) / 2
    p.oval(left - CONTACT_W, top, BATTERY_W, top + CONTACT_H)
    p.box(0, top, left, top + CONTACT_H, 0, 0)  # its right half is the contact
    p.box(0, 0, BODY_W, BATTERY_H, CORNER)
    inside(p, 0)


def charge(end):
    def draw(p):
        inside(p, 255)
        p.box(end, 0, BATTERY_W, BATTERY_H, 0, 0)

    return drawn(BATTERY_W, BATTERY_H, draw)


# In the percentage's place.
def bolt(p):
    p.polygon([(47, 6), (25, 24), (37, 24), (32, 38), (55, 19), (43, 19)])


def no_charge(p):
    p.box(29, 20, 51, 24, 2)


# --- the table -------------------------------------------------------------------

# The mark beside a name of 32 and of 40 px, and what stands in the place of a number, as high
# as its digits, by how the reading is drawn (core/ui/home_layout.h, home_widget_kind_t).
MARK_SIDES = (28, 35)
STATE_SIDES = {
    "HOME_HEADLINE": 148,
    "HOME_CELL_SMALL": 65,
    "HOME_CELL_MEDIUM": 80,
    "HOME_CELL_LARGE": 86,
}


def by_status(side):
    return {
        "VAL_WARMUP": drawn(64, 64, warming_up, (side, side)),
        "VAL_ERROR": drawn(64, 64, failed, (side, side)),
        "VAL_UNAVAILABLE": drawn(64, 64, no_sensor, (side, side)),
    }


def by_mark(side):
    return {
        "VM_MARK_STALE": drawn(32, 32, stale, (side, side)),
        "VM_MARK_LOW_ACCURACY": drawn(32, 32, not_calibrated, (side, side)),
    }


# theme_icons_t's members in its order: a picture, or a table by an enumerator, of pictures or
# of tables.
ICONS = {
    "mark": by_mark(MARK_SIDES[0]),
    "large_mark": by_mark(MARK_SIDES[1]),
    "state": {kind: by_status(side) for kind, side in STATE_SIDES.items()},
    "updated": drawn(32, 32, updated),
    "usb": {
        "USB_LINK_SERIAL": drawn(USB_W, USB_H, usb),
        "USB_LINK_DISK": drawn(USB_W, USB_H, disk),
    },
    "touch": {"false": touch(False), "true": touch(True)},
    "broker": {
        "VM_BROKER_UNKNOWN": cloud("unknown"),
        "VM_BROKER_NONE": cloud("none"),
        "VM_BROKER_FAILED": cloud("failed"),
        "VM_BROKER_SENT": cloud("sent"),
        "VM_BROKER_BEHIND": cloud("behind"),
    },
    "wifi": {
        "VM_WIFI_UNKNOWN": wifi(0),
        "VM_WIFI_LOST": wifi(3, lost=True),
        "VM_WIFI_WEAK": wifi(1),
        "VM_WIFI_FAIR": wifi(2),
        "VM_WIFI_STRONG": wifi(3),
    },
    "battery": drawn(BATTERY_W, BATTERY_H, battery),
    "charge": {str(bars): charge(end) for bars, end in enumerate(CHARGE_ENDS, 1)},
    "bolt": drawn(BATTERY_W, BATTERY_H, bolt),
    "no_charge": drawn(BATTERY_W, BATTERY_H, no_charge),
}


def packed(image):
    row_bytes = (image.width + 7) // 8
    rows = bytearray(row_bytes * image.height)
    for y in range(image.height):
        for x in range(image.width):
            if image.getpixel((x, y)):
                rows[y * row_bytes + x // 8] |= 0x80 >> (x % 8)
    return bytes(rows)


def main():
    lines = [
        "// SPDX-License-Identifier: Apache-2.0",
        "//",
        "// GENERATED FILE - do not edit by hand.",
        f"// Produced by apps/tools/icon_gen/generate_icons.py on {datetime.date.today().isoformat()}.",
        "// Re-run the generator and commit the result to change it.",
        "",
        "#include <stdbool.h>",
        "#include <stdint.h>",
        "",
        '#include "ui/icons/icons_ordinary.h"',
        "",
    ]
    table = []
    total = 0

    def add(name, image):
        nonlocal total
        bits = packed(image)
        total += len(bits)
        lines.append(f"static const uint8_t {name}[{len(bits)}] = {{")
        for i in range(0, len(bits), 16):
            lines.append("    " + ", ".join(f"0x{b:02x}" for b in bits[i : i + 16]) + ",")
        lines.append("};")
        lines.append("")
        return f"{{{image.width}, {image.height}, {name}}}"

    def value(name, icon):
        if not isinstance(icon, dict):
            return add(name, icon)
        entries = [f"[{key}] = {value(f'{name}_{key.lower()}', i)}," for key, i in icon.items()]
        return f"{{{' '.join(entries)}}}"

    for role, icon in ICONS.items():
        table.append(f"    .{role} = {value(f'k_{role}', icon)},")
    lines += ["const theme_icons_t icons_ordinary = {"] + table + ["};", ""]

    OUT_PATH.write_text("\n".join(lines), encoding="ascii")
    print(f"wrote {OUT_PATH} ({total} bytes of pictures)")
    clang_format = shutil.which("clang-format")
    if clang_format:
        subprocess.run([clang_format, "-i", str(OUT_PATH)], check=True)
    else:
        print("  warning: clang-format not found on PATH; "
              "run it on the output before committing (CI enforces formatting)")


if __name__ == "__main__":
    main()
