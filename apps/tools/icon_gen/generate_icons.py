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
import functools
import itertools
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


def bend(p, x, y, r, start, end, width, ink=255):
    """An arc with round ends, `r` to the middle of its line."""
    for degrees in range(start, end + 1):
        a = math.radians(degrees)
        aside, down = (round(r * f(a) * SCALE) / SCALE for f in (math.cos, math.sin))
        p.disc(x + aside, y + down, width / 2, ink)  # on the canvas' pixels: both ends alike


def stroke(p, start, *parts, width, ink=255):
    """A line with round ends: through a point, or by a cubic Bezier of three."""
    x, y = start
    for part in parts:
        if len(part) == 2:
            p.line([(x, y), part], width, ink)
        else:
            a, b, c, d, e, f = part
            for step in range(151):
                t = step / 150
                weights = ((1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t**3)
                along, down = (round(sum(w * v for w, v in zip(weights, of)) * SCALE) / SCALE
                               for of in ((x, a, c, e), (y, b, d, f)))
                p.disc(along, down, width / 2, ink)
        x, y = part[-2:]


def one_bit(image):
    return image.point(lambda v: 255 if v >= THRESHOLD else 0)


def drawn(width, height, draw, size=None):
    """`draw`n on a canvas of width x height, and as large as that or `size`."""
    image = Image.new("L", (width * SCALE, height * SCALE), 0)
    draw(Pen(ImageDraw.Draw(image)))
    return one_bit(image.resize(size or (width, height), Image.LANCZOS))


def mirrored(icon):
    """Its left half, and the same turned over for the right one. What is slanted or bent falls
    between the pixels in a way of its own on either side."""
    half = icon.crop((0, 0, (icon.width + 1) // 2, icon.height))
    icon.paste(half.transpose(Image.Transpose.FLIP_LEFT_RIGHT), (icon.width // 2, 0))
    return icon


def mirrored_both_ways(icon):
    upright = mirrored(icon).transpose(Image.Transpose.ROTATE_90)
    return mirrored(upright).transpose(Image.Transpose.ROTATE_270)


def touched(icon, *pixels):
    """With these pixels the other way round, ink or white: where a picture agreed to has one that no
    line drawn here gives. They are of one size's picture, and to be looked at again if it changes."""
    for at in pixels:
        icon.putpixel(at, 255 - icon.getpixel(at))
    return icon


def together(*icons):
    return functools.reduce(ImageChops.lighter, icons)


# --- before a name: what is measured --------------------------------------------


# Each has two sides, 34 and 40, and is drawn for either in its own pixels: shrunk from one drawing, a
# line of three fell on two of them here and on four there. A line's middle is that of a pixel where
# it is an odd number wide, and between two where it is an even one.
SYMBOL_LINE = 3


def wind(side):
    # The three lines' middles; where the upper and the lower one bend, and how far to the bend's line.
    upper, middle, lower, above, below = {
        34: (12.5, 18.5, 24.5, (19.5, 7.5, 5), (21.5, 28.5, 4)),
        40: (12.5, 19.5, 26.5, (23.5, 7.5, 5), (26.5, 31.5, 5)),
    }[side]
    end = SYMBOL_LINE / 2

    def draw(p):
        p.line([(end, middle), (side - end, middle)], SYMBOL_LINE)
        p.line([(4 + end, upper), (above[0], upper)], SYMBOL_LINE)
        bend(p, *above, -141, 90, SYMBOL_LINE)
        p.line([(8 + end, lower), (below[0], lower)], SYMBOL_LINE)
        bend(p, *below, -90, 140, SYMBOL_LINE)

    return drawn(side, side, draw)


def thermometer(side):
    # One axis; the tube's top end and the bulb's middle, how large that is, and how much of it is full;
    # where the column begins; the ticks, each to its own length.
    axis, top, bulb, r, full, column, ticks = {
        34: (14.5, 8.5, 23.5, 9.625, 3.5, 10, ((4, 8), (11, 6))),
        40: (17.5, 8.5, 28.5, 10.5, 4.375, 11, ((4, 8), (11, 6), (18, 8))),
    }[side]
    line = SYMBOL_LINE
    tube = 5 * line / 2  # a wall, white, the column, white and a wall

    def draw(p):
        for inset, ink in ((0, 255), (line, 0)):
            p.disc(axis, top, tube - inset, ink)
            p.disc(axis, bulb, r - inset, ink)
            p.box(axis - tube + inset, top, axis + tube - inset, bulb, 0, ink)
        p.box(axis - line / 2, column, axis + line / 2, bulb)
        p.disc(axis, bulb, full)
        for y, length in ticks:
            p.box(axis + tube + line, y, axis + tube + line + length, y + line)

    return drawn(side, side, draw)


def light(r, half):
    """On a drop whose round end is of `r`: an arc along it at the lower left, CLEAR of it, `half`
    degrees to either side of the slant; one half of it, and the same turned over about that."""
    around = r - SYMBOL_LINE - CLEAR - SYMBOL_LINE / 2
    arc = drawn(2 * r, 2 * r, lambda p: bend(p, r, r, around, 135 - half, 135, SYMBOL_LINE))
    return together(arc, arc.transpose(Image.Transpose.TRANSVERSE))


def drop(side):
    # Its round end, the point from which its sides touch that, a little above the picture, and the
    # half of its light.
    y, r, point, half = {34: (21, 13, -1.25, 30), 40: (25, 15, -1.25, 36)}[side]
    x = side / 2

    def draw(p):
        slant = math.asin(r / (y - point))  # of a side, from upright
        for inset, ink in ((0, 255), (SYMBOL_LINE, 0)):
            around = r - inset
            aside, up = around * math.cos(slant), around * math.sin(slant)
            p.disc(x, y, around, ink)
            p.polygon([(x - aside, y - up), (x, y - around / math.sin(slant)), (x + aside, y - up)],
                      ink)

    icon = drawn(side, side, draw)
    if side == 40:
        touched(icon, (15, 10), (13, 38))
    icon = mirrored(icon)
    icon.paste(255, (side // 2 - r, y - r), light(r, half))
    return icon


def gauge(side):
    # The rim; from its middle to a mark's, and how much lower the two at its sides are; the needle, from
    # its hub, and how large that is.
    r, out, lower, hub, end, hub_r = {
        34: (16, 8, 2, (17, 20), (22, 12), 3),
        40: (19, 11, 0, (20, 23), (26, 13), 4),
    }[side]
    middle = side / 2

    def dial(p):
        p.disc(middle, middle, r)
        p.disc(middle, middle, r - SYMBOL_LINE, 0)
        for x, y in ((-out, lower), (0, -out), (out, lower)):
            p.disc(middle + x, middle + y, 2)

    def needle(p):
        p.disc(*hub, hub_r)
        p.line([hub, end], SYMBOL_LINE)

    return together(mirrored(drawn(side, side, dial)), drawn(side, side, needle))


def leaf(side):
    # Where its two edges meet at the stalk; by the one to the tip, and by the other back; the vein, and
    # how thick.
    base, one, other, vein, thick = {
        34: ((7.5, 26.5), (-1.125, 6.5, 17.125, 8.875, 30.3125, 2.75), (31.8125, 21.25, 25, 33.1875),
             ((3, 30.75), (20.375, 14.5)), SYMBOL_LINE),
        40: ((9, 31.25), (-3, 5.5, 26, 10, 35.375, 3.125), (37.875, 25, 29.1875, 39),
             ((3.9375, 36.0625), (23.5, 17.375)), 3.125),
    }[side]

    def draw(p):
        stroke(p, base, one, (*other, *base), width=SYMBOL_LINE)
        p.line(vein, thick)

    return touched(drawn(side, side, draw), {34: (19, 17), 40: (5, 32)}[side])


def molecule(side):
    # Two atoms above and one below, and the white in each; how far beside the lower one's middle the
    # line to it ends.
    (x, y), below, r, hole, aside = {34: ((8, 8), 27, 6, 3, 0), 40: ((9, 9), 32, 7.125, 4, 0.25)}[side]
    middle = side / 2
    atoms = ((x, y), (side - x, y), (middle, below))

    def draw(p):
        p.line(atoms[:2], SYMBOL_LINE + 1)  # their middles are between two pixels
        p.line([atoms[0], (middle - aside, below)], SYMBOL_LINE)
        for atom in atoms:
            p.disc(*atom, r)
        for atom in atoms:
            p.disc(*atom, hole, 0)

    return mirrored(drawn(side, side, draw))


SYMBOLS = {
    "QUANTITY_TEMPERATURE": thermometer,
    "QUANTITY_HUMIDITY": drop,
    "QUANTITY_PRESSURE": gauge,
    "QUANTITY_CO2": wind,
    "QUANTITY_IAQ": leaf,
    "QUANTITY_GAS_RESISTANCE": molecule,
}


def symbols(side):
    return {quantity: symbol(side) for quantity, symbol in SYMBOLS.items()}


# The four that a home screen may have large, where it stands in little on the page of its looks
# (core/ui/home_picture.c). At 24 their lines are two pixels, and a drawing brought down to that is out
# by one here and there: these are as they were agreed to, pixel by pixel.
SMALL_SYMBOLS = {
    "QUANTITY_TEMPERATURE": """
........................
........................
..........###...........
........######..........
.......###..####..######
.......##.....##..######
......##......##........
......##......##........
......##..##..##........
......##..##..##..####..
......##..##..##..####..
......##..##..##........
......##..##..##........
......##..##..##........
......##..##...##.......
.....###..##...###......
.....##..#####..##......
.....##..#####..##......
.....##...###...##......
.....###..##...###......
......##......###.......
......####...###........
........#######.........
.........#####..........
""",
    "QUANTITY_HUMIDITY": """
........................
............##..........
............##..........
...........####.........
..........######........
..........##..##........
.........##....##.......
........###....###......
........##......##......
.......###......###.....
......##..........##....
......##..........##....
.....##............##...
....###............###..
....##..............##..
....##..............##..
....##..##..........##..
....##..###.........##..
.....##...###......##...
.....###..###.....###...
......##..........##....
......####......####....
........##########......
.........########.......
""",
    "QUANTITY_CO2": """
........................
........................
.............###........
............######......
...........###..##......
............#...###.....
.................##.....
.................##.....
................##......
....##############......
....############........
........................
........................
.#######################
.#######################
........................
........................
.......###########......
.......############.....
.................###....
..................##....
..................##....
.............######.....
..............####......
""",
    "QUANTITY_IAQ": """
........................
........................
.....................#..
....................###.
................#######.
.............#######.##.
.........#######.....##.
........#####........##.
......####...........##.
......##.............##.
.....##.......##.....##.
....##........##....###.
....##......####....##..
....##......##......##..
....##....###.......##..
....##....##........##..
....###.###.......###...
.....##.##........##....
......###.......####....
......####.....####.....
....###.#########.......
...###....#####.........
...##...................
........................
""",
}


def pictured(rows):
    rows = rows.split()
    icon = Image.new("L", (len(rows[0]), len(rows)), 0)
    icon.putdata([255 if pixel == "#" else 0 for pixel in "".join(rows)])
    return icon


# --- after a name: its marks ----------------------------------------------------


# Drawn for each side in its own pixels, as the symbols are.


def disc(side, within=0):  # as wide as its picture, and even
    return mirrored_both_ways(drawn(side, side, lambda p: p.disc(side / 2, side / 2,
                                                                 side / 2 - within - 1 / 16)))


def stale(side):  # a clock: the number is real, and old
    # Where its hands meet, a line of three in the middle of a pixel; their ends.
    hub, minute, hour = {
        28: ((14.5, 14.5), (14.5, 8.5), (18.5, 17.5)),
        34: ((17.5, 17.5), (17.5, 8.5), (24.75, 20.5)),
    }[side]
    return together(ImageChops.subtract(disc(side), disc(side, 3)),
                    drawn(side, side, lambda p: p.line([minute, hub, hour], 3)))


def not_calibrated(side):  # a question mark, white in a disc
    # The hook: its arc, from where to where, and the way down from there to the stem's end; the dot.
    arc, start, end, down, dot = {
        28: ((14.25, 9.875, 4.3125), -174, 40, (16, 12, 14, 14, 14, 15), (14, 22, 2)),
        34: ((17, 11.125, 5.375), -180, 32, (19, 15, 16.5, 18, 17, 19.625), (17, 27, 2.75)),
    }[side]
    x, y, around = arc
    width = 3.875

    def mark(p):
        bend(p, *arc, start, end, width)
        turn = math.radians(end)
        stroke(p, (x + around * math.cos(turn), y + around * math.sin(turn)), down, width=width)
        p.disc(*dot)

    icon = ImageChops.subtract(disc(side), drawn(side, side, mark))
    return touched(icon, (14, 4), (12, 5), (23, 7)) if side == 34 else icon


# --- what stands in a number's place ---------------------------------------------
#
# Of 64 units a side, and what is straight in whole pixels.


# An hourglass, by its side. The glass: how thick, its middle where it stands upright, to where it does,
# its middle in the neck, and the corner of its lids; the pixels to touch. The sand above and below, each
# from the left end of its flat side to its point; the pixels to touch.
HOURGLASS = {
    34: ((3, 8, 8, 14.5, 1), (), ((12, 10, 15.5), (11, 30, 22)), ()),
    60: ((4.125, 14, 13.25, 25.875, 2), (), ((22.5, 15.75, 27), (21, 54.5, 41)), ()),
    72: ((5.125, 16.5, 15.75, 31.0625, 2), ((17, 21),), ((27, 19, 32.5), (26.5, 63.5, 49.5)), ()),
    110: ((7, 25.375, 24, 47.375, 4), ((36, 33),), ((41.5, 29.375, 50), (38.5, 100, 75.5)), ()),
    130: ((8, 30, 28.5, 56.125, 5), ((41, 51), (46, 58)),
          ((48.375, 33.75, 59), (45.875, 117.5, 89.5)), ((49, 34),)),
}


def warming_up(side):
    unit, middle = side / 64, side / 2
    top, edge, height = round(2 * unit), round(8 * unit), round(5 * unit)
    (wall, left, turn, neck, corner), of_glass, heaps, of_sand = HOURGLASS[side]

    def glass(p):  # its upper half
        p.box(edge, top, side - edge, top + height, corner)
        p.line([(left, top + height / 2), (left, turn), (neck, middle)], wall)

    def sand(p):
        for x, y, point in heaps:
            p.polygon([(x, y), (side - x, y), (middle, point)])

    return together(mirrored_both_ways(touched(drawn(side, side, glass), *of_glass)),
                    mirrored(touched(drawn(side, side, sand), *of_sand)))


def failed(side):  # a cross, knocked out of a solid block
    def cross(p, across, edge, corner, start, width):
        end = across - start
        p.box(edge, edge, across - edge, across - edge, corner)
        p.line([(start, start), (end, end)], width, 0)
        p.line([(end, start), (start, end)], width, 0)

    if side == 130:  # brought down as the other three are, its strokes were uneven
        return mirrored_both_ways(
            drawn(side, side, lambda p: cross(p, side, 3.75, 16.75, 39, 14)))
    return drawn(64, 64, lambda p: cross(p, 64, 2, 8, 19, 7), (side, side))


def no_sensor(side):  # a dash, its ends round
    unit = side / 64
    edge, half = round(5 * unit), round(3.5 * unit)  # half of its height: as much above the middle
    return drawn(side, side, lambda p: p.box(edge, side / 2 - half, side - edge, side / 2 + half,
                                             half))


# --- before a word: a face that says the same -----------------------------------


FACE = 32
FACE_LINE = 3


def face(level):
    middle = FACE / 2

    def draw(p):
        p.disc(middle, middle, middle)
        p.disc(middle, middle, middle - FACE_LINE, 0)
        if level == "EXCELLENT":  # its eyes are shut
            bend(p, 10.5, 14, 2, 188, 352, 2.375)
        else:
            p.disc(10, 13, 2)
        if level in ("EXCELLENT", "GOOD"):
            bend(p, middle, 15.25, 7.375, 38, 142, FACE_LINE)
        elif level == "FAIR":
            p.line([(10.5, 21.5), (FACE - 10.5, 21.5)], 2.5)  # three rows, the outer two shorter
        elif level == "POOR":
            bend(p, middle, 25.625, 6, 220, 320, FACE_LINE)
        else:
            p.disc(middle, 21, 3)

    return mirrored(drawn(FACE, FACE, draw))


FACES = {f"AIR_LEVEL_{level}": face(level)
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


def globe(p):
    middle = LINE_SIDE / 2
    ring(p, LINE_SIDE)
    ring(p, LINE_SIDE / 2)
    p.box(0, middle - LINE_PX / 2, LINE_SIDE, middle + LINE_PX / 2)


def update(p):  # what comes down into the device
    middle = LINE_SIDE / 2
    p.line([(middle, 3.5), (middle, 22)], LINE_PX)
    p.line([(9.5, 13.5), (18, 21.5)], 3.5)  # slanted, it is as heavy as the upright ones by this
    p.line([(2.5, 23.5), (2.5, 31.5), (middle, 31.5)], LINE_PX)


def pulse(p):  # a heart's, as a doctor sees it: up and down at one slant
    p.line([(1.5, 17.5), (9.5, 17.5), (13.5, 5.5), (21.5, 29.5), (25.5, 17.5), (33.5, 17.5)], LINE_PX)


def sliders(p):  # what can be set, each at its own place
    for y, x in ((6.5, 23.5), (17.5, 10.5), (28.5, 20.5)):
        p.box(0, y - 1.5, LINE_SIDE, y + 1.5)
        p.disc(x, y, 5.5)
        p.disc(x, y, 2.5, 0)


def graph(p):  # a line over its two axes
    p.line([(1.5, 2), (1.5, 33.5), (33.5, 33.5)], LINE_PX)
    p.line([(8.5, 24.5), (15.5, 14.5), (22.5, 19.5), (32, 6.5)], LINE_PX)


# The arrow back, among the menu's pages and a history's times, and turned over the one on: two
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
# stand in one line, but for the memory stick, two rows less at either end, and the menu's stripes and
# the arrow before the time, as high as the text. Of the card, touch, the broker and Wi-Fi the screen
# draws the whole in a grey and over it in black what is there, or a line that crosses it out:
# `crossed()`, which need not keep CLEAR of a grey. These four and USB are SIGN_W wide, so that they
# stand evenly, and all but the card are crossed out at one slant.
BAR_H = 44
SIGN_W = 58
BAR_LINE = 5  # of every one but Wi-Fi, and of the line across


def sign(draw):
    return drawn(SIGN_W, BAR_H, draw)


def crossed():  # a line from corner to corner
    r = BAR_LINE / 2
    return sign(lambda p: p.line([(r, BAR_H - r), (SIGN_W - r, r)], BAR_LINE))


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


# Before the time, as high as its digits and of a line of its own, for it is one with them. Its head is
# open, two strokes at a right angle, and what bends into them comes round against the clock.
UPDATED_W, UPDATED_H = 30, 28
UPDATED_LINE = 4


def updated(p):
    bend(p, 16, 14, 12, -90, 139, UPDATED_LINE)
    stroke(p, (2, 12), (7.5, 5.5, 9, 2, 16, 2), width=UPDATED_LINE)
    p.line([(2, 3), (2, 12), (11, 12)], UPDATED_LINE)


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
                p.disc(x, 28, 3)
        if kind == "failed":
            p.box(26, 11, 32, 26)
            p.box(26, 30, 32, 36)

    return sign(draw)


# A finger that taps, its hand in one line, and a stroke to either side of its tip and above it.
def touch(p):
    stroke(p, (23.5, 29.5), (23.5, 12.5), (23.5, 5, 34.5, 5, 34.5, 12.5),
           (34.5, 21), (45.5, 24), (51.5, 25.5, 52.5, 29, 51.5, 34), (51, 36),
           (50, 40.5, 48.5, 41.5, 45, 41.5), (31, 41.5), (27.5, 41.5, 26, 41, 23.5, 39.5),
           (11.5, 31), (6.5, 27.5, 11.5, 20, 16.5, 23), (23.5, 27), width=BAR_LINE)
    for side in (-1, 1):
        stroke(p, (29 + side * 18, 14.5), (29 + side * 26.5, 14.5), width=BAR_LINE)


def spray(p):  # above the tip, the left one of two
    stroke(p, (17, 6.5), (12, 2.5), width=BAR_LINE)


# What the cable is for: a serial port on somebody's PC, or its disk.


def usb(p):  # the trident
    p.disc(6.5, 22, 6.5)
    stroke(p, (6.5, 22.5), (50, 22.5), width=BAR_LINE)
    arrow = [(44.5, 16), (56.5, 22.5), (44.5, 29)]
    p.polygon(arrow)
    p.line([*arrow, arrow[0]], 3)
    # One arm is the other turned over about y = 22, within the shaft, and five pixels further along
    # it: begun on the shaft's own middle, half a pixel lower, one came out thinner at one bit.
    for x, y in ((12, 5.5), (17, 38.5)):
        stroke(p, (x, 22), (x + 7, 22, x + 8.25, y, x + 15, y), (x + 20.5, y), width=BAR_LINE)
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


# On USB with two bars the charge ends within the bolt. Turned over there, as a digit is that the charge
# is under, the bolt was half black and half white and looked broken. So this is one picture of both: the
# bolt whole and black, and BOLT_WHITE of the charge taken away around it. Under the bolt's lower point the
# charge ends before it, or a tongue of it would reach out below.
BOLT_WHITE = 2
BOLT_POINT_X = 29


def charge_with_bolt():
    charged, lower_half = charge(CHARGE_ENDS[1]), (0, BAR_H // 2, BATTERY_W, BAR_H)
    charged.paste(charge(BOLT_POINT_X).crop(lower_half), lower_half)
    around = Image.new("L", charged.size, 0)
    reach = range(-BOLT_WHITE, BOLT_WHITE + 1)
    for dx, dy in itertools.product(reach, reach):
        if abs(dx) + abs(dy) < 2 * BOLT_WHITE:  # a square without its corners
            around.paste(255, (dx, dy), bolt())
    charged = ImageChops.subtract(charged, around)
    touched(charged, (24, 26), (29, 27), (29, 28),  # where the bolt turns in, and its lower corner
            (27, 33), (26, 34), (27, 34), (26, 35), (27, 35), (24, 36), (25, 36))
    return together(charged, bolt())


def no_charge(p):
    p.box(25, 20, 44, 24, 2)


# The card of the recordings, upright, a corner cut off and three contacts at its top, in the middle of a
# sign; what is said of it stands under the contacts.
CARD_W = 42
CARD_X = (SIGN_W - CARD_W) / 2
CARD_MIDDLE = SIGN_W / 2


def card(p):
    p.box(CARD_X, 0, CARD_X + CARD_W, BAR_H, 6)
    p.box(CARD_X + BAR_LINE, BAR_LINE, CARD_X + CARD_W - BAR_LINE, BAR_H - BAR_LINE, 1.5, 0)
    p.polygon([(CARD_X, 0), (CARD_X + 17, 0), (CARD_X, 17)], 0)
    p.line([(CARD_X + 2.5, 15), (CARD_X + 15, 2.5)], BAR_LINE)
    for x in (16, 24, 32):
        p.box(CARD_X + x - 2, 3, CARD_X + x + 2, 14, 1.5)


def card_check(p):
    p.line([(CARD_X + x, y) for x, y in ((12.5, 26.5), (18.5, 32.5), (29.5, 21.5))], BAR_LINE)


def card_pause(p):
    for x in (14, 23):
        p.box(CARD_X + x, 21, CARD_X + x + 5, 34, 1)


def card_dots(p):
    for x in (-9, 0, 9):
        p.disc(CARD_MIDDLE + x - 0.5, 27.5, 2.5)


def card_bang(p, ink=255):
    p.box(CARD_MIDDLE - 3, 16, CARD_MIDDLE + 3, 28, 2, ink)
    p.disc(CARD_MIDDLE, 33.5, 3, ink)


def card_eject(p):
    p.polygon([(CARD_X + 10, 28), (CARD_MIDDLE, 18), (CARD_X + 32, 28)])
    p.box(CARD_X + 10, 31, CARD_X + 32, 35, 1)


def card_fault(p):  # steeper than what crosses the others out, for the card is narrower
    p.line([(6.5, BAR_H - BAR_LINE / 2), (51.5, BAR_LINE / 2)], BAR_LINE)


def card_filled(p):  # but for its contacts
    card(p)
    p.box(CARD_X + 1, 14, CARD_X + CARD_W - 1, BAR_H - 1, 4)
    card_bang(p, 0)


def with_card(mark):
    return sign(lambda p: (card(p), mark(p)))


def card_line(p):  # the same before its line in the menu, in that size's own pixels
    p.box(3, 1, 32, 34, 4)
    p.box(3 + LINE_PX, 1 + LINE_PX, 32 - LINE_PX, 34 - LINE_PX, 1, 0)
    p.polygon([(3, 1), (14, 1), (3, 12)], 0)
    p.line([(4.5, 11.5), (13.5, 2.5)], LINE_PX)
    for x in (15, 20, 25):
        p.box(x, 3, x + 2, 11, 0.5)


def signal_line(p):  # the bar's dot and arcs, before the network's line
    x, y = LINE_SIDE / 2, 27.5
    p.disc(x, y, 3)
    for r in (8, 15, 22):
        bend(p, x, y, r, 225, 315, LINE_PX)


# --- the table -------------------------------------------------------------------

def by_status(side):
    return {
        "VAL_WARMUP": warming_up(side),
        "VAL_ERROR": failed(side),
        "VAL_UNAVAILABLE": no_sensor(side),
    }


def by_mark(side):
    return {
        "VM_MARK_STALE": stale(side),
        "VM_MARK_LOW_ACCURACY": not_calibrated(side),
    }


# home_icons_t's members in its order: a picture, or a table by an enumerator, of pictures or
# of tables.
ICONS = {
    "symbol_24": {quantity: pictured(rows) for quantity, rows in SMALL_SYMBOLS.items()},
    **{f"symbol_{side}": symbols(side) for side in (34, 40)},
    **{f"mark_{side}": by_mark(side) for side in (28, 34)},
    **{f"state_{side}": by_status(side) for side in (34, 60, 72, 110, 130)},
    "face_32": FACES,
    "dot": drawn(9, 9, lambda p: p.disc(4.5, 4.5, 4.5)),
    "screen": drawn(LINE_SIDE, LINE_SIDE, display),
    "language": drawn(LINE_SIDE, LINE_SIDE, globe),
    "firmware": mirrored(drawn(LINE_SIDE, LINE_SIDE, update)),
    "diagnostics": drawn(LINE_SIDE, LINE_SIDE, pulse),
    "sensors": drawn(LINE_SIDE, LINE_SIDE, sliders),
    "card_line": drawn(LINE_SIDE, LINE_SIDE, card_line),
    "network": drawn(LINE_SIDE, LINE_SIDE, signal_line),
    "history": drawn(LINE_SIDE, LINE_SIDE, graph),
    "back": angle_back(),
    "on": angle_back().transpose(Image.Transpose.FLIP_LEFT_RIGHT),
    "menu": drawn(40, 33, menu),
    "house": drawn(HOUSE_W, 32, house),
    "updated": drawn(UPDATED_W, UPDATED_H, updated),
    "usb": {
        "USB_LINK_SERIAL": sign(usb),
        "USB_LINK_DISK": sign(disk),
    },
    "card": sign(card),
    "card_now": {
        "CARD_SEARCHING": sign(card_dots),
        "CARD_UNAVAILABLE": sign(card_fault),
        "CARD_LENT": with_card(card_pause),
        "CARD_EJECTED": sign(card_eject),
        "CARD_LOST": sign(card_fault),
        "CARD_UNREADABLE": sign(card_fault),
        "CARD_FULL": sign(card_filled),
        "CARD_FAILED": sign(card_fault),
        "CARD_LOW": with_card(card_bang),
        "CARD_RECORDING": with_card(card_check),
        "CARD_READY": sign(card),
    },
    "touch": {
        "TOUCH_WORKS": together(sign(touch), mirrored(sign(spray))),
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
    "charge_with_bolt": charge_with_bolt(),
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
