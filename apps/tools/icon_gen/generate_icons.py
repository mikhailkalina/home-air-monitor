#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
#
# Draws the home screen's icons and writes core/ui/icons/home_icons.generated.c: a
# home_icons_t (core/ui/home_icons.h), one-bit pictures by their role. Not part of the CMake
# build: run it by hand after changing a drawing, and commit the result.
#
# Requires Pillow: pip install pillow
#
# Usage:
#   python apps/tools/icon_gen/generate_icons.py
#
# Each is drawn eight times as large and brought down to one bit a pixel, so that a
# slanted line is as even as one bit allows. The shapes are the ones that the owner agreed
# to (docs/adr/0057-the-home-screen-in-icons.md, 0060-styles-and-layouts.md). What stands
# inside or beside another shape keeps CLEAR of it: at one bit closer things grow together.

import datetime
import math
import pathlib
import shutil
import subprocess

from PIL import Image, ImageDraw

ROOT = pathlib.Path(__file__).resolve().parents[3]
OUT_PATH = ROOT / "core" / "ui" / "icons" / "home_icons.generated.c"

SCALE = 8
THRESHOLD = 128
CLEAR = 3  # white between two parts of an icon, its own pixels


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


# --- before a name: what is measured --------------------------------------------


class Grid:
    """A symbol's own units, forty to its side, from its middle; no line under 2.4 pixels."""

    def __init__(self, pen, side):
        self.p, self.middle, self.scale = pen, side / 2, side / 40

    def _at(self, x, y):
        return self.middle + x * self.scale, self.middle + y * self.scale

    def _width(self, width):
        return max(2.4, width * self.scale)

    def line(self, x0, y0, x1, y1, width=3.5, ink=255):
        self.p.line([self._at(x0, y0), self._at(x1, y1)], self._width(width), ink)

    def disc(self, x, y, r, ink=255):
        self.p.disc(*self._at(x, y), r * self.scale, ink)

    def arc(self, x, y, r, start, end, width=3.5):
        for step in range(int((end - start) / 2) + 1):  # with round ends
            a = math.radians(min(start + 2 * step, end))
            self.p.disc(*self._at(x + r * math.cos(a), y + r * math.sin(a)),
                        self._width(width) / 2)

    def curve(self, *points):  # Bezier's, cubic
        for step in range(141):
            t = step / 140
            weights = ((1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t**3)
            x, y = (sum(w * p[axis] for w, p in zip(weights, points)) for axis in (0, 1))
            self.disc(x, y, 1.8)


def wind(g):
    g.line(-18, 0, 12, 0)
    g.arc(12, -6, 6, -160, 90)
    g.line(-15, -9, -6, -9)
    g.arc(-6, -13, 4, -140, 90)
    g.line(-10, 9, 5, 9)
    g.arc(5, 13, 4, -90, 140)


def thermometer(g):
    g.line(0, -13, 0, 8, 12)
    g.disc(0, 9, 10)
    g.line(0, -13, 0, 8, 6, 0)
    g.disc(0, 9, 7, 0)
    g.line(0, -5, 0, 9, 3.3)
    g.disc(0, 9, 4)
    for y, end in ((-14, 15), (-8, 13), (-2, 15)):
        g.line(10, y, end, y, 2.7)


def drop(g):
    g.arc(0, 5, 13, -35, 215)
    for side in (-1, 1):
        g.line(side * 10.65, -2.45, 0, -18)
    g.arc(0, 5, 7, 95, 165, 3)


def gauge(g):
    g.arc(0, 0, 17, 0, 360, 3.3)
    for degrees in (180, 225, 270, 315, 360):
        a = math.radians(degrees)
        g.disc(11.3 * math.cos(a), 11.3 * math.sin(a), 1.8)
    g.disc(0, 4, 3)
    g.line(0, 4, 5, -6, 3)


def leaf(g):
    g.curve((-11, 11), (-22, -13), (2, -9), (16, -17))
    g.curve((16, -17), (18, 6), (8, 22), (-11, 11))
    g.curve((-17, 17), (-12, 10), (-4, 6), (5, -3))


def molecule(g):
    atoms = ((-11, -9), (10, -11), (0, 12))
    for i, (x, y) in enumerate(atoms):
        g.line(x, y, *atoms[i - 1])
    for x, y in atoms:
        g.disc(x, y, 7.3)
        g.disc(x, y, 3.9, 0)


SYMBOLS = {
    "QUANTITY_TEMPERATURE": thermometer,
    "QUANTITY_HUMIDITY": drop,
    "QUANTITY_PRESSURE": gauge,
    "QUANTITY_CO2": wind,
    "QUANTITY_IAQ": leaf,
    "QUANTITY_GAS_RESISTANCE": molecule,
}


def symbols(side):
    return {quantity: drawn(side, side, lambda p, symbol=symbol: symbol(Grid(p, side)))
            for quantity, symbol in SYMBOLS.items()}


# --- after a name: its marks ----------------------------------------------------


def stale(p):  # a clock: the number is real, and old
    p.disc(16, 16, 16)
    p.disc(16, 16, 12.5, 0)
    p.line([(16, 8), (16, 16), (22.5, 20)], 3.6)


def not_calibrated(p):  # a question mark
    p.disc(16, 16, 16)
    p.arc(16, 12.2, 6.2, 180, 90, 3.8, 0)
    p.box(14.1, 14.7, 17.9, 19.8, 0, 0)
    p.disc(16, 24.3, 2.4, 0)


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


# --- before a word: a face that says the same -----------------------------------


def face(level):
    def draw(p, side):
        r = side / 2
        stroke = min(max(0.135 * r, 2.7), 6)

        def dot(x, y, size):
            p.disc(r + x * r, r + y * r, size * r)

        def bend(x, y, size, start, end, width):
            for degrees in range(start, end + 1, 2):  # with round ends
                a = math.radians(degrees)
                p.disc(r + (x + size * math.cos(a)) * r, r + (y + size * math.sin(a)) * r,
                       width / 2)

        p.disc(r, r, r)
        p.disc(r, r, r - stroke, 0)
        for eye in (-1, 1):
            if level == "EXCELLENT":
                bend(eye * 0.33, -0.11, 0.133, 195, 345, stroke * 0.84)
            else:
                dot(eye * 0.32, -0.18, 0.097)
        if level in ("EXCELLENT", "GOOD"):
            bend(0, -0.025, 0.5, 40, 140, stroke)
        elif level == "FAIR":
            p.line([(r - 0.32 * r, r + 0.32 * r), (r + 0.32 * r, r + 0.32 * r)], stroke)
        elif level == "POOR":
            bend(0, 0.67, 0.44, 220, 320, stroke)
        else:
            dot(0, 0.31, 0.19)

    return draw


def faces(side):
    return {f"AIR_LEVEL_{level}": drawn(side, side, lambda p, draw=face(level): draw(p, side))
            for level in ("EXCELLENT", "GOOD", "FAIR", "POOR", "VERY_POOR")}


# --- the bar ---------------------------------------------------------------------
#
# Every icon there is BAR_H of ink from its first row to its last, whatever it says, so that they
# stand in one line, but for USB's two, which lie on their side, and the menu's stripes, as high as
# the text.
BAR_H = 44


def standing(height, box, draw):
    """`draw`n, and what is within `box`, in the drawing's own units, brought to `height`."""
    x0, y0, x1, y1 = box
    image = Image.new("L", (math.ceil(x1) * SCALE, math.ceil(y1) * SCALE), 0)
    draw(Pen(ImageDraw.Draw(image)))
    size = (round((x1 - x0) * height / (y1 - y0)), height)
    icon = one_bit(image.resize(size, Image.LANCZOS, [edge * SCALE for edge in box]))
    _, top, _, bottom = icon.getbbox()
    assert (top, bottom) == (0, height), f"ink in the rows {top} to {bottom} of {height}"
    return icon


def in_the_middle(icon, of):
    canvas = Image.new("L", of.size, 0)
    canvas.paste(icon, ((of.width - icon.width) // 2, (of.height - icon.height) // 2))
    return canvas


def strike(p, box, around, stroke):  # crossed out, corner to corner, clear of what it crosses
    x0, y0, x1, y1 = box
    r = stroke / 2
    ends = [(x0 + r, y1 - r), (x1 - r, y0 + r)]
    p.line(ends, around, 0)
    p.line(ends, stroke)


def menu(p):  # three stripes, the last one shorter
    for y, end in ((3, 37), (16.5, 37), (30, 25)):
        p.line([(2.5, y), (end, y)], 4.6)


UPDATED_BOX = (1, 1, 37, 45.5)


def updated(p):  # an arrow that comes round
    p.arc(19, 27.5, 18, -20, 270, 5)
    p.polygon([(18, 1), (18, 23), (34, 12)])


# A dot and three arcs about it, in the bar's pixels, with as much white between any two as an arc is
# heavy; together they are BAR_H. What the signal does not reach is a thin line, where the arc's outer
# edge is: three hollow arcs were a ripple of lines at this size.
WIFI_BOX = (0, 0, 58, BAR_H)
WIFI_DOT = 4  # its radius
WIFI_LINE = 6
WIFI_WHITE = 6
WIFI_THIN = 2
WIFI_HALF = 45  # half an arc's angle


def wifi(level, lost=False):
    x, y = WIFI_BOX[2] / 2, BAR_H - WIFI_DOT

    def arc(p, inner, width):
        r = inner + WIFI_LINE - width / 2
        for degrees in range(-WIFI_HALF, WIFI_HALF + 1):  # with round ends
            a = math.radians(degrees)
            aside, up = (round(r * f(a) * SCALE) / SCALE for f in (math.sin, math.cos))
            p.disc(x + aside, y - up, width / 2)  # on the canvas' pixels: both ends alike

    def draw(p):
        p.disc(x, y, WIFI_DOT)
        if level < 1:
            p.disc(x, y, WIFI_DOT - WIFI_THIN, 0)
        for i in range(3):
            inner = WIFI_DOT + WIFI_WHITE + i * (WIFI_LINE + WIFI_WHITE)
            arc(p, inner, WIFI_LINE if level > i + 1 else WIFI_THIN)
        if lost:
            strike(p, WIFI_BOX, WIFI_LINE + 2 * CLEAR, WIFI_LINE)

    return standing(BAR_H, WIFI_BOX, draw)


CLOUD_BOX = (4, 3, 50, 35)
CLOUD_LINE = 3.4


def cloud(kind):
    def shape(p, inset, ink):
        p.disc(15, 24, 11 - inset, ink)
        p.disc(27, 17, 14 - inset, ink)
        p.disc(40, 25, 10 - inset, ink)
        p.box(15, 18 + inset, 40, 35 - inset, 0, ink)

    def draw(p):
        shape(p, 0, 255)
        shape(p, CLOUD_LINE, 0)
        if kind == "sent":
            p.line([(20, 19.5), (25, 24.5), (33, 14.5)], 3.8)
        if kind == "behind":
            for x in (18, 27, 36):
                p.disc(x, 23, 2.6)
        if kind == "failed":
            p.box(25, 9, 29, 21, 1)
            p.box(25, 24, 29, 28, 1)
        if kind == "none":
            strike(p, CLOUD_BOX, 10, CLOUD_LINE)

    return standing(BAR_H, CLOUD_BOX, draw)


# A finger that taps, and the wave it makes, as near to it as CLEAR lets it: the smaller the wave,
# the larger the hand. Its line comes out as heavy as the cloud's beside it.
TOUCH_BOX = (0.5, 0.35, 38, 38)
TOUCH_LINE = 4
TOUCH_WAVE = 10.65  # its radius


def touch(works):
    x, y = 20, 19

    def draw(p):
        def bend(cx, cy, r, start, end):
            for degrees in range(start, end + 1, 2):  # with round ends
                a = math.radians(degrees)
                p.disc(cx + r * math.cos(a), cy + r * math.sin(a), TOUCH_LINE / 2)

        bend(x - 5, y - 6, TOUCH_WAVE, 176, 364)
        bend(x - 5, y - 6, 4, 180, 360)
        p.line([(x - 9, y - 6), (x - 9, y + 6)], TOUCH_LINE)
        p.line([(x - 1, y - 6), (x - 1, y + 1), (x + 14, y + 5), (x + 16, y + 8),
                (x + 14, y + 17), (x - 6, y + 17), (x - 17.5, y + 7)], TOUCH_LINE)
        bend(x - 14.5, y + 6, 3, 155, 300)
        p.line([(x - 13.5, y + 3), (x - 9, y + 6)], TOUCH_LINE)
        if not works:
            strike(p, TOUCH_BOX, 9.5, TOUCH_LINE)

    return standing(BAR_H, TOUCH_BOX, draw)


# What the cable is for: a serial port on somebody's PC, or its disk, which is black all over and
# so a little less. One place, one size.
USB_H, USB_BOX = 34, (1, 6.5, 52, 34)
DISK_H, DISK_BOX = 30, (0, 8, 52, 33)


def usb(p):  # the trident
    p.disc(6, 20.5, 5)
    p.box(6, 19, 43, 22)
    p.polygon([(42, 14), (42, 27), (52, 20.5)])
    p.line([(13, 20.5), (22, 10.5), (31, 10.5)], 3)
    p.disc(33, 10.5, 4)
    p.line([(18, 20.5), (27, 30.5), (33, 30.5)], 3)
    p.box(31, 27, 38, 34)


def disk(p):  # a memory stick, its plug to the right
    p.box(0, 8, 36, 33, 6)
    p.box(33, 11, 52, 30, 1.5)
    p.box(36, 14, 49, 27, 0, 0)
    for y in (16, 22):  # the plug's two windows
        p.box(40, y, 44, y + 3)


# The battery: a line, white within it, then what is charged, round one centre at a corner, and the
# contact as far from the line. The white keeps them apart on the panel, and the icon as light as
# those beside it.
SHELL_W, SHELL_CORNER, SHELL_LINE = 69, 12, 4
SHELL_WHITE = 2  # less than CLEAR, the owner's choice
CONTACT_W, CONTACT_H = 4, 18
BATTERY_W = SHELL_W + SHELL_WHITE + CONTACT_W
# How far each of the bars reaches: between two of the percentage's digits, which are 18 px
# apart, beside them, and all the way.
CHARGE_ENDS = (17, 35, 53, SHELL_W)


def battery(p):
    p.box(0, 0, SHELL_W, BAR_H, SHELL_CORNER)
    within = SHELL_LINE
    p.box(within, within, SHELL_W - within, BAR_H - within, SHELL_CORNER - within, 0)
    top, bottom = (BAR_H - CONTACT_H) / 2, (BAR_H + CONTACT_H) / 2
    p.box(SHELL_W + SHELL_WHITE, top, BATTERY_W, bottom, 3)
    p.box(SHELL_W + SHELL_WHITE, top, BATTERY_W - 2, bottom, 1)  # square on the shell's side


def charge(end):
    def draw(p):
        within = SHELL_LINE + SHELL_WHITE
        p.box(within, within, SHELL_W - within, BAR_H - within, SHELL_CORNER - within)
        p.box(end, 0, BATTERY_W, BAR_H, 0, 0)

    return drawn(BATTERY_W, BAR_H, draw)


# In the percentage's place, the middle of the shell.
def bolt(p):
    p.polygon([(41, 9), (22.5, 23.5), (32.5, 23.5), (28.5, 35), (47, 19.5), (37.5, 19.5)])


def no_charge(p):
    p.box(24, 20, 45, 24, 2)


# --- the table -------------------------------------------------------------------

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


# home_icons_t's members in its order: a picture, or a table by an enumerator, of pictures or
# of tables.
ICONS = {
    **{f"symbol_{side}": symbols(side) for side in (34, 40)},
    **{f"mark_{side}": by_mark(side) for side in (28, 34)},
    **{f"state_{side}": by_status(side) for side in (60, 72, 110, 130)},
    "face_32": faces(32),
    "dot": drawn(9, 9, lambda p: p.disc(4.5, 4.5, 4.4)),
    "menu": drawn(40, 33, menu),
    "updated": standing(BAR_H, UPDATED_BOX, updated),
    "usb": {
        "USB_LINK_SERIAL": standing(USB_H, USB_BOX, usb),
        "USB_LINK_DISK": in_the_middle(standing(DISK_H, DISK_BOX, disk),
                                       standing(USB_H, USB_BOX, usb)),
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
        "VM_WIFI_LOST": wifi(4, lost=True),
        "VM_WIFI_WEAK": wifi(1),
        "VM_WIFI_FAIR": wifi(2),
        "VM_WIFI_GOOD": wifi(3),
        "VM_WIFI_STRONG": wifi(4),
    },
    "battery": drawn(BATTERY_W, BAR_H, battery),
    "charge": {str(bars): charge(end) for bars, end in enumerate(CHARGE_ENDS, 1)},
    "bolt": drawn(BATTERY_W, BAR_H, bolt),
    "no_charge": drawn(BATTERY_W, BAR_H, no_charge),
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
        '#include "ui/home_icons.h"',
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
    lines += ["const home_icons_t home_icons = {"] + table + ["};", ""]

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
