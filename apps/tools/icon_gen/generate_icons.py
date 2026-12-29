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

from PIL import Image, ImageChops, ImageDraw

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


# --- the menu --------------------------------------------------------------------


# Before the names of its lines, but for the units', which have their quantity's symbol. As heavy
# as those.
LINE_SIDE = 35  # odd: what stands in the middle is a line about it
LINE_PX = 3


def ring(p, across):  # as high as the picture, `across` wide
    left, right = (LINE_SIDE - across) / 2, (LINE_SIDE + across) / 2
    p.oval(left, 0, right, LINE_SIDE)
    p.oval(left + LINE_PX, LINE_PX, right - LINE_PX, LINE_SIDE - LINE_PX, 0)


def display(p):  # on its foot
    middle = LINE_SIDE / 2
    p.box(0, 2, LINE_SIDE, 27, 5)
    p.box(LINE_PX, 2 + LINE_PX, LINE_SIDE - LINE_PX, 27 - LINE_PX, 2, 0)
    p.box(middle - LINE_PX / 2, 27, middle + LINE_PX / 2, 32)
    p.line([(10, 31.5), (LINE_SIDE - 10, 31.5)], LINE_PX)


def panes(p):  # a screen in three parts
    top, bottom, middle = 2, LINE_SIDE - 2, 16
    p.box(0, top, LINE_SIDE, bottom, 5)
    p.box(LINE_PX, top + LINE_PX, LINE_SIDE - LINE_PX, bottom - LINE_PX, 2, 0)
    p.box(0, middle, LINE_SIDE, middle + LINE_PX)
    p.box(middle, middle, middle + LINE_PX, bottom)


def palette(p):  # a painter's: four paints, and the bay for the thumb
    middle = LINE_SIDE / 2
    ring(p, LINE_SIDE)
    for degrees in (200, 250, 300, 350):
        a = math.radians(degrees)
        p.disc(middle + 8.6 * math.cos(a), middle + 8.6 * math.sin(a), 2.5)
    p.disc(27, 29, 8.5)
    p.disc(27.6, 29.6, 6, 0)
    p.polygon([(27, 27), (36, 24), (36, 36), (24, 36), (24, 30)], 0)


def globe(p):
    middle = LINE_SIDE / 2
    ring(p, LINE_SIDE)
    ring(p, LINE_SIDE / 2)
    p.box(0, middle - LINE_PX / 2, LINE_SIDE, middle + LINE_PX / 2)


def update(p):  # what comes down into the device
    middle = LINE_SIDE / 2
    p.line([(middle, 3), (middle, 22)], LINE_PX)
    p.line([(middle - 8, 14.5), (middle, 22.5), (middle + 8, 14.5)], LINE_PX)
    p.line([(2, 23), (2, 31.5), (LINE_SIDE - 2, 31.5), (LINE_SIDE - 2, 23)], LINE_PX)


def pulse(p):  # a heart's, as a doctor sees it
    p.line([(1.5, 18.5), (8, 18.5), (13, 5), (21, 30), (26, 18.5), (33.5, 18.5)], LINE_PX)


# The way back beside a page's title, and turned over at the end of a line that leads on: two
# strokes at 45 degrees and as heavy as the home screen's stripes, of a size that the owner chose.
ANGLE_W, ANGLE_H = 18, 32


def angle_back():
    across = (ANGLE_H - BAR_LINE) / 2  # from the point to the ends' middle, as far as it is up or down
    point, ends = (ANGLE_W - across) / 2, (ANGLE_W + across) / 2
    top, bottom = BAR_LINE / 2, ANGLE_H - BAR_LINE / 2
    return drawn(ANGLE_W, ANGLE_H, lambda p: p.line(
        [(ends, top), (point, ANGLE_H / 2), (ends, bottom)], BAR_LINE))


# --- the bar ---------------------------------------------------------------------
#
# Every icon there is BAR_H of ink from its first row to its last, whatever it says, so that they
# stand in one line, but for the memory stick, two rows less at either end, and the menu's stripes,
# as high as the text. Of touch, the broker and Wi-Fi the screen draws the whole in a grey and over it
# in black what is there, or a line that crosses it out: `crossed()`, which need not keep CLEAR of a
# grey. These three and USB are SIGN_W wide, so that they stand evenly and are crossed out at one slant.
BAR_H = 44
SIGN_W = 58
BAR_LINE = 5  # of every one but Wi-Fi, and of the line across


def sign(draw):
    return drawn(SIGN_W, BAR_H, draw)


def crossed():  # a line from corner to corner
    r = BAR_LINE / 2
    return sign(lambda p: p.line([(r, BAR_H - r), (SIGN_W - r, r)], BAR_LINE))


def bend(p, x, y, r, start, end, width):  # an arc with round ends, `r` to the middle of its line
    for degrees in range(start, end + 1):
        a = math.radians(degrees)
        aside, down = (round(r * f(a) * SCALE) / SCALE for f in (math.cos, math.sin))
        p.disc(x + aside, y + down, width / 2)  # on the canvas' pixels: both ends alike


def stroke(p, start, *parts):
    """A line of BAR_LINE with round ends: through a point, or by a cubic Bezier of three."""
    x, y = start
    for part in parts:
        if len(part) == 2:
            p.line([(x, y), part], BAR_LINE)
        else:
            a, b, c, d, e, f = part
            for step in range(151):
                t = step / 150
                weights = ((1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t**3)
                along, down = (round(sum(w * v for w, v in zip(weights, of)) * SCALE) / SCALE
                               for of in ((x, a, c, e), (y, b, d, f)))
                p.disc(along, down, BAR_LINE / 2)
        x, y = part[-2:]


def outline(shape):  # of what shape(inset, ink) fills as one
    shape(0, 255)
    shape(BAR_LINE, 0)


def menu(p):  # three stripes, the last one shorter
    for y, end in ((3.5, 36.5), (16.5, 36.5), (29.5, 24.5)):
        p.line([(BAR_LINE / 2, y), (end, y)], BAR_LINE)


HOUSE_W = 39  # odd: the top of its roof is a pixel


def house(p):  # the way home, its door open
    def corner(start, by, end, steps=4):  # a quadratic Bezier; finer, Pillow's discs are uneven
        for t in (step / steps for step in range(1, steps + 1)):
            yield tuple((1 - t) ** 2 * a + 2 * t * (1 - t) * b + t * t * c
                        for a, b, c in zip(start, by, end))

    half = [(13.5, 29.5), (9.5, 29.5), *corner((9.5, 29.5), (5.5, 29.5), (5.5, 25.5)),
            (5.5, 18), *corner((5.5, 18), (5.5, 16.5), (7, 15)), (HOUSE_W / 2, 2.5)]
    p.line(half, BAR_LINE)
    p.line([(HOUSE_W - x, y) for x, y in half], BAR_LINE)


UPDATED_W = 43


def updated(p):  # a ring about the bar's middle that comes round, its head on the ring's line
    middle = BAR_H / 2
    r = middle - BAR_LINE / 2
    start, end = 20, 305  # degrees
    bend(p, middle, middle, r, start, end, BAR_LINE)
    x, y = (middle + r * f(math.radians(end)) for f in (math.cos, math.sin))
    a = math.radians(end + 21)  # so the head's middle keeps to the ring
    along, across = (-math.sin(a), math.cos(a)), (math.cos(a), math.sin(a))
    p.polygon([(x + along[0] * u + across[0] * v, y + along[1] * u + across[1] * v)
               for u, v in ((-1, 11), (-1, -11), (16, 0))])


# A dot and three arcs about it, with as much white between any two as an arc is heavy; together they
# are BAR_H. A picture has what the signal reaches.
WIFI_DOT = 4  # its radius
WIFI_LINE = 6
WIFI_WHITE = 6


def wifi(level):
    x, y = SIGN_W / 2, BAR_H - WIFI_DOT

    def draw(p):
        p.disc(x, y, WIFI_DOT)
        for i in range(level - 1):
            r = WIFI_DOT + WIFI_WHITE + i * (WIFI_LINE + WIFI_WHITE) + WIFI_LINE / 2
            bend(p, x, y, r, 225, 315, WIFI_LINE)

    return sign(draw)


# The cloud's: x, y and radius. Where two of them meet the outline is an arc of FOLD, and the inside's
# goes about the same middle. Circles drawn a line's width smaller would meet in a thorn instead.
PUFFS = ((15, 29, 15), (28.5, 19.5, 19.5), (44, 30, 14))
FOLD = 5


def fold(p, a, b, inset, ink):  # fills between two puffs up to an arc that touches both from above
    (ax, ay, ar), (bx, by, br) = a, b
    ar, br, apart = ar + FOLD, br + FOLD, math.dist((ax, ay), (bx, by))
    along = (apart**2 + ar**2 - br**2) / (2 * apart)
    up = math.sqrt(ar**2 - along**2)
    ux, uy = (bx - ax) / apart, (by - ay) / apart
    x, y = ax + ux * along + uy * up, ay + uy * along - ux * up  # the arc's middle
    start, end = (math.atan2(to_y - y, to_x - x) for to_x, to_y in ((ax, ay), (bx, by)))
    arc = [start + (end - start) * i / 40 for i in range(41)]
    r = FOLD + inset
    p.polygon([(ax, ay), *((x + r * math.cos(t), y + r * math.sin(t)) for t in arc), (bx, by)], ink)


def cloud(kind=None):
    def draw(p):
        def puffs(inset, ink):
            for x, y, r in PUFFS:
                p.disc(x, y, r - inset, ink)
            for a, b in zip(PUFFS, PUFFS[1:]):
                fold(p, a, b, inset, ink)
            p.box(15, 22 + inset, 44, 44 - inset, 0, ink)

        outline(puffs)
        if kind == "sent":
            p.line([(20, 25), (27, 32), (37.5, 19)], BAR_LINE)
        if kind == "behind":
            for x in (17, 29, 41):
                p.disc(x, 28.5, 3.5)
        if kind == "failed":
            p.box(26, 11, 32, 27, 1)
            p.box(26, 31, 32, 37, 1)

    return sign(draw)


# A finger that taps, its hand in one line, and a stroke to either side of its tip and above it.
def touch(p):
    stroke(p, (23.5, 29.5), (23.5, 12.5), (23.5, 5, 34.5, 5, 34.5, 12.5),
           (34.5, 21), (45.5, 24), (51.5, 25.5, 52.5, 29, 51.5, 34), (51, 36),
           (50, 40.5, 48.5, 41.5, 45, 41.5), (31, 41.5), (27.5, 41.5, 26, 41, 23.5, 39.5),
           (11.5, 31), (6.5, 27.5, 11.5, 20, 16.5, 23), (23.5, 27))
    for side in (-1, 1):
        stroke(p, (29 + side * 12, 6.5), (29 + side * 17, 2.5))
        stroke(p, (29 + side * 18, 14.5), (29 + side * 26.5, 14.5))


# What the cable is for: a serial port on somebody's PC, or its disk.


def usb(p):  # the trident
    p.disc(6.5, 22, 6.5)
    stroke(p, (6.5, 22.5), (50, 22.5))
    arrow = [(44.5, 16), (56.5, 22.5), (44.5, 29)]
    p.polygon(arrow)
    p.line([*arrow, arrow[0]], 3)
    # One arm is the other turned over about y = 22, within the shaft, and five pixels further along
    # it: begun on the shaft's own middle, half a pixel lower, one came out thinner at one bit.
    for x, y in ((12, 5.5), (17, 38.5)):
        stroke(p, (x, 22), (x + 7, 22, x + 8.25, y, x + 15, y), (x + 20.5, y))
    p.disc(32.5, 5.5, 5.5)
    p.box(33, 33, 44, 44, 2)


def disk(p):  # a memory stick in outline, its plug to the right
    p.box(31, 8, 58, 36, 4)
    p.box(39, 13, 53, 31, 0, 0)
    for y in (16, 24):  # the plug's two windows
        p.box(44, y, 49, y + 4, 0.5)
    p.box(0, 2, 39, 42, 10)
    p.box(5, 7, 34, 37, 5, 0)


# The battery: a line, white within it, then what is charged, round one centre at a corner, and the
# contact as far from the line. The white keeps them apart on the panel, and the icon as light as
# those beside it.
SHELL_W, SHELL_CORNER, SHELL_LINE = 69, 12, BAR_LINE
SHELL_WHITE = 2  # less than CLEAR, the owner's choice
CONTACT_W, CONTACT_H = 4, 18
BATTERY_W = SHELL_W + SHELL_WHITE + CONTACT_W
# How far each of the bars reaches: between two of the percentage's digits, which are 18 px
# apart, beside them, and all the way. Each is as round at its right end as at its left.
CHARGE_ENDS = (17, 35, 53, SHELL_W - SHELL_LINE - SHELL_WHITE)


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
        p.box(within, within, end, BAR_H - within, SHELL_CORNER - within)

    return drawn(BATTERY_W, BAR_H, draw)


# In the percentage's place, the middle of the shell. One half is the other turned about that
# middle, to the pixel.
def bolt():
    x, y = SHELL_W / 2, BAR_H / 2
    half = ((4.5, -12), (-10, 3), (-1, 3))
    points = [(x + s * dx, y + s * dy) for s in (1, -1) for dx, dy in half]
    icon = drawn(BATTERY_W, BAR_H, lambda p: p.polygon(points))
    shell = icon.crop((0, 0, SHELL_W, BAR_H))
    icon.paste(ImageChops.lighter(shell, shell.transpose(Image.Transpose.ROTATE_180)))
    return icon


def no_charge(p):
    p.box(25, 20, 44, 24, 2)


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
    "screen": drawn(LINE_SIDE, LINE_SIDE, display),
    "layout": drawn(LINE_SIDE, LINE_SIDE, panes),
    "style": drawn(LINE_SIDE, LINE_SIDE, palette),
    "language": drawn(LINE_SIDE, LINE_SIDE, globe),
    "firmware": drawn(LINE_SIDE, LINE_SIDE, update),
    "diagnostics": drawn(LINE_SIDE, LINE_SIDE, pulse),
    "back": angle_back(),
    "on": angle_back().transpose(Image.Transpose.FLIP_LEFT_RIGHT),
    "menu": drawn(40, 33, menu),
    "house": drawn(HOUSE_W, 32, house),
    "updated": drawn(UPDATED_W, BAR_H, updated),
    "usb": {
        "USB_LINK_SERIAL": sign(usb),
        "USB_LINK_DISK": sign(disk),
    },
    "touch": {
        "TOUCH_WORKS": sign(touch),
        "TOUCH_FAILED": crossed(),
    },
    "cloud": cloud(),
    "broker": {
        "VM_BROKER_NONE": crossed(),
        "VM_BROKER_FAILED": cloud("failed"),
        "VM_BROKER_SENT": cloud("sent"),
        "VM_BROKER_BEHIND": cloud("behind"),
    },
    "wifi": {
        "VM_WIFI_LOST": crossed(),
        "VM_WIFI_WEAK": wifi(1),
        "VM_WIFI_FAIR": wifi(2),
        "VM_WIFI_GOOD": wifi(3),
        "VM_WIFI_STRONG": wifi(4),
    },
    "battery": drawn(BATTERY_W, BAR_H, battery),
    "charge": {str(bars): charge(end) for bars, end in enumerate(CHARGE_ENDS, 1)},
    "bolt": bolt(),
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
