#!/usr/bin/env python3
"""All-in-one light and power board for the stadium display.

Writes everything a PCB maker needs (Gerbers, drills, BOM, placement file) to
the folder given on the command line. Needs only the Python standard library.

Coordinates below are the CAD model's, in mm, seen from above: x runs along the
field (0 = left end line, 270 = right), y runs toward the viewer (0 = the
sideline by the screen, 120 = the near one). They're flipped and shifted only
when the files are written.
"""
import csv, json, math, os, sys, zipfile

# ---- size and layout -------------------------------------------------------
X0, X1, Y0, Y1 = -7.0, 277.0, -15.0, 135.0     # main board; four screw tabs stick out of it, see TABS
PITCH = 3.75                                   # 5/3 yards at 2.25 mm per yard: three LEDs per painted 5-yard line
XL, XR, YT, YB = -4.0, 274.0, -3.5, 124.0      # LED centre lines, all inside the 5 mm gap round the field
NROW, NCOL = 73, 33                            # LEDs between the corners
POUR = (-1.4, -0.9, 271.4, 121.4)              # 5 V copper on the top

pads, tracks, vias, fills, comps, silk, holes = [], [], [], [], [], [], []
# pads: (net, ref, pin, x, y, w, h, layer)  tracks: (layer, net, width, [(x, y)...])
# fills: (layer, net, [(x, y)...])   vias: (net, x, y)
# holes: (net, ref, pin, x, y, pad diameter, hole diameter), for legs that go through the board


def rot(side, x, y):
    """Footprint frame (rotation 0) to board, for each side of the field."""
    return {"B": (x, y), "L": (-y, x), "T": (-x, -y), "R": (y, -x)}[side]


CCW = {"B": 0, "L": 270, "T": 180, "R": 90}


def track(net, w, *pts, layer="top"):
    tracks.append((layer, net, w, list(pts)))


def rect(layer, net, x0, y0, x1, y1):
    fills.append((layer, net, [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]))


def part(ref, value, lcsc, pkg, x, y, side, padlist, nets, layer="top"):
    """A part on the bottom is the same footprint mirrored left to right."""
    comps.append(dict(ref=ref, value=value, lcsc=lcsc, pkg=pkg, x=x, y=y, rot=CCW[side], layer=layer))
    for pin, px, py, w, h in padlist:
        dx, dy = rot(side, px if layer == "top" else -px, py)
        if side in "LR":
            w, h = h, w
        pads.append((nets.get(pin), ref, pin, x + dx, y + dy, w, h, layer))


# Pad positions are the assembler's own library footprints for these parts.
LED = [(1, -.75, .45, .8, .65), (2, .75, .45, .8, .65), (3, .75, -.45, .8, .65), (4, -.75, -.45, .8, .65)]
C0402 = [(1, -.42, 0, .5, .54), (2, .42, 0, .5, .54)]
R0402 = [(1, -.433, 0, .566, .54), (2, .433, 0, .566, .54)]
C0805 = [(1, -1.0, 0, 1.41, 1.35), (2, 1.0, 0, 1.41, 1.35)]
SOT235 = [(1, 1.1, .95, 1.0, .6), (2, 1.1, 0, 1.0, .6), (3, 1.1, -.95, 1.0, .6), (4, -1.1, -.95, 1.0, .6), (5, -1.1, .95, 1.0, .6)]
SMA = [(1, -2.0, 0, 2.5, 1.8), (2, 2.0, 0, 2.5, 1.8)]
CAP63 = [(1, -2.8, 0, 3.5, 1.6), (2, 2.8, 0, 3.5, 1.6)]
# The plugs' footprints are KiCad's, turned so the opening faces the screen.
PICO4 = [(i + 1, 1.875 - 1.25 * i, 2.4, .8, 1.6) for i in range(4)] + [(5, 4.425, -.5, 2.1, 3.0), (6, -4.425, -.5, 2.1, 3.0)]
JSTXH3 = [(i + 1, 2.5 - 2.5 * i, 3.25, 1.3, 4.5) for i in range(3)] + [(4, 5.7, -3.55, 1.8, 3.9), (5, -5.7, -3.55, 1.8, 3.9)]
JACK = [(1, 0, 0), (2, 0, 6.0), (3, 4.7, 3.0)]     # legs of the power socket, which opens toward the viewer

# ---- the LED chain, clockwise from the top-right corner --------------------
leds = [(XR, YT, "R", "start")]
step = (YB - YT) / (NCOL + 1)
leds += [(XR, YT + step * (i + 1), "R", "") for i in range(NCOL)] + [(XR, YB, "R", "corner")]
leds += [(270 - PITCH * i, YB, "B", "") for i in range(NROW)] + [(XL, YB, "B", "corner")]
TURN = 4.5                                     # gap after the near-left corner, the same as the end lines' corners have
step2 = (YB - YT - TURN) / NCOL
leds += [(XL, YB - TURN - step2 * i, "L", "") for i in range(NCOL)] + [(XL, YT, "L", "corner")]
leds += [(PITCH * i, YT, "T", "") for i in range(NROW)]
N = len(leds)

for n, (x, y, s, kind) in enumerate(leds):
    P = lambda px, py: (x + rot(s, px, py)[0], y + rot(s, px, py)[1])
    din, dout = f"D{n}", f"D{n + 1}" if n + 1 < N else None
    part(f"LED{n + 1}", "XL-1615RGBC-2812B", "C5349954", "LED-SMD_4P-L1.6-W1.5", x, y, s, LED,
         {1: "GND", 2: din, 3: "5V", 4: dout})
    # 100 nF next to each LED's supply pin, between the LED and the turf.
    cx, cy = P(.33, -1.9)
    part(f"C{n + 1}", "100nF", "C1525", "C0402", cx, cy, s, C0402, {1: "GND", 2: "5V"})
    track("GND", .3, P(-.75, .45), P(-.75, 1.5)); vias.append(("GND", *P(-.75, 1.5)))
    if kind == "corner":
        # The next side starts beside this LED, so its capacitor's ground drops through between the two.
        track("GND", .3, P(-.09, -1.9), P(0, -1.15)); vias.append(("GND", *P(0, -1.15)))
        track("5V", .3, P(.75, -.45), P(.75, -2.9), P(3.4, -2.9))
        nx, ny, ns, _ = leds[n + 1]
        ex, ey = nx + rot(ns, .75, .45)[0], ny + rot(ns, .75, .45)[1]
        ax, ay = P(-.75, -.45)
        # Straight on past the capacitor, then 45 degrees across to the next input.
        if s in "BT":
            d = abs(ex - ax); k = 1 if ey > ay else -1
            track(din[0] + str(n + 1), .2, (ax, ay), (ax, ey - k * (d + .5)), (ex, ey - k * .5), (ex, ey))
        else:
            d = abs(ey - ay); k = 1 if ex > ax else -1
            track(din[0] + str(n + 1), .2, (ax, ay), (ex - k * (d + .5), ay), (ex - k * .5, ey), (ex, ey))
    else:
        gx = -1.0 if n + 1 < N else -.8        # the last LED's sits closer in, clear of the first LED's 5 V
        track("GND", .3, P(-.09, -1.9), P(gx, -1.9)); vias.append(("GND", *P(gx, -1.9)))
        if kind == "start":
            # Down between the capacitor and the last LED, then into the 5 V copper.
            track("5V", .25, P(.75, -.45), P(.75, -2.51), P(-2.9, -2.51), P(-2.9, -3.2))
        else:
            track("5V", .3, P(.75, -.45), P(.75, -3.0))
        if n + 1 < N:
            nx, ny, _, _ = leds[n + 1]
            gap = abs(nx - x) + abs(ny - y)
            track(f"D{n + 1}", .2, P(-.75, -.45), P(-gap / 2 + .45, -.45), P(-gap / 2 - .45, .45), P(-gap + .75, .45))

# ---- power, plugs and level shifters, all under the board ------------------
def supply(x0, y0, x1, y1, at):
    """5 V copper on the bottom, joined to the 5 V copper on top."""
    rect("bot", "5V", x0, y0, x1, y1); vias.extend(("5V", x, y) for x, y in at)


# Power socket under midfield. Centre pin 5 V; both sleeve contacts are ground.
PX, PY = 135.0, 46.0
comps.append(dict(ref="J1", value="PJ-102AH", lcsc="C3096093", pkg="DC-JACK-PJ-102AH", x=PX, y=PY, rot=0, layer="bot", tht=True))
for pin, px, py in JACK:
    holes.append(("5V" if pin == 1 else "GND", "J1", pin, PX - px, PY + py, 2.6, 1.6))

# Plugs at the middle of the top edge, in line with the display box. All open toward the screen.
SX = -106.875                                   # moves the whole plug group along the edge
AX, BX, CX = SX + 227.0, SX + 240.0, SX + 255.0                # display power, display data, stand lights
part("J2", "HC-1.25-4PWT", "C2845381", "CONN-1.25-4P-SMD-RA", AX, 1.2, "B", PICO4,
     {1: "5VD", 2: "GND", 5: "GND", 6: "GND"}, "bot")           # 5 V, GND, TXD, RXD
part("J3", "HC-1.25-4PWT", "C2845381", "CONN-1.25-4P-SMD-RA", BX, 1.2, "B", PICO4,
     {2: "FIELD", 3: "STANDS", 5: "GND", 6: "GND"}, "bot")      # 3V3, IO32, IO25, GND
part("J4", "S3B-XH-SM4-TB(LF)(SN)", "C5306495", "JST-XH-3P-SMD-RA", CX, 4.6, "B", JSTXH3,
     {1: "5V", 2: "SOUT", 3: "GND", 4: "GND", 5: "GND"}, "bot")
supply(CX - 5.7, 5.7, CX - 1.9, 10.0, [(CX - 5.2 + dx, y) for dx in (0, .8) for y in (6.3, 7.3, 8.3, 9.3)])

# One-way diode: USB on the display can't feed back into the lights.
part("D1", "SS34", "C8678", "SMA", SX + 224.0, 8.0, "B", SMA, {1: "5VD", 2: "5V"}, "bot")
track("5VD", .8, (AX - 1.875, 3.6), (AX - 1.875, 8.0), layer="bot")
supply(SX + 219.4, 7.1, SX + 223.0, 8.9, [(SX + x, y) for x in (219.8, 220.45) for y in (7.5, 8.5)])


def channel(k, net, out, px, ux, uy, side):
    """Data from the display: 100k to ground, 3.3 V to 5 V buffer, then 330R to the first LED."""
    if side == "left":                         # resistor beside the wire
        part(f"R{k + 2}", "100k", "C25741", "R0402", px - 1.0, uy, "B", R0402, {1: net, 2: "GND"}, "bot")
    else:                                      # resistor above the wire
        part(f"R{k + 2}", "100k", "C25741", "R0402", px + 1.9, uy - .433, "R", R0402, {2: net, 1: "GND"}, "bot")
    track(net, .25, (px, 3.6), (px, uy), (ux - 1.1, uy), layer="bot")
    if side == "left":
        track(net, .25, (px - .567, uy), (px, uy), layer="bot")
    part(f"U{k}", "SN74LV1T34DBVR", "C100024", "SOT-23-5", ux, uy, "B", SOT235, {2: net, 3: "GND", 4: f"Y{k}", 5: "5V"}, "bot")
    part(f"R{k}", "330R", "C25104", "R0402", ux + 3.5, uy - .95, "B", R0402, {2: f"Y{k}", 1: out}, "bot")
    track(f"Y{k}", .25, (ux + 1.1, uy - .95), (ux + 3.067, uy - .95), layer="bot")
    part(f"C{200 + k}", "100nF", "C1525", "C0402", ux + .68, uy + 2.3, "B", C0402, {1: "5V", 2: "GND"}, "bot")
    track("5V", .4, (ux + 1.1, uy + .95), (ux + 1.1, uy + 3.4), layer="bot"); vias.append(("5V", ux + 1.1, uy + 3.4))


channel(1, "FIELD", "D0", BX - .625, SX + 246.0, 20.0, "left")       # GPIO 32
channel(2, "STANDS", "SOUT", BX + .625, SX + 246.0, 13.0, "above")   # GPIO 25
track("SOUT", .25, (SX + 249.933, 12.05), (CX - .5, 12.05), (CX, 11.55), (CX, 8.0), layer="bot")
# Field data goes round to the first LED along the board's top edge, outside the LED row.
XV = SX + 267.5
track("D0", .25, (SX + 249.933, 19.05), (XV - .5, 19.05), (XV, 18.55), (XV, -5.7), layer="bot")
vias.append(("D0", XV, -5.7))
track("D0", .25, (XV, -5.7), (XR - .3, -5.7), (XR + .45, -4.95), (XR + .45, YT - .75))

# Reservoir capacitors: two beside the power socket, one by the plugs, and two small fast ones.
for ref, x, y in (("C301", PX - 18, 52.0), ("C302", PX + 18, 52.0), ("C303", SX + 230.0, 15.0)):
    part(ref, "330uF 6.3V", "C139569", "CAP-SMD-D6.3", x, y, "B", CAP63, {1: "5V", 2: "GND"}, "bot")
    supply(x + 1.1, y - .8, x + 6.2, y + .8, [(x + 5.1, y - .4), (x + 5.1, y + .4), (x + 5.8, y - .4), (x + 5.8, y + .4)])
for i, cy in enumerate((14.0, 16.4)):
    part(f"C{203 + i}", "22uF", "C45783", "C0805", SX + 257.0, cy, "B", C0805, {1: "5V", 2: "GND"}, "bot")
    supply(SX + 257.4, cy - .65, SX + 260.0, cy + .65, [(SX + 259.5, cy - .35), (SX + 259.5, cy + .35)])

# Cuts in the base, board coordinates: name, x0, y0, x1, y1, depth from the base's top face.
BASE = 10.0
GAP = .3                                       # play round the board, so the recess lines it up
CUTS = [("BOARD", X0 - GAP, Y0 - GAP, X1 + GAP, Y1 + GAP, 1.6),
        ("PLUGS1", 110.5, -24.0, 152.6, 25.5, 8.6), ("PLUGS2", 152.1, -7.0, 160.6, 25.5, 8.6),
        ("CAP1", PX - 23.5, 47.5, PX - 11.0, 56.5, 8.6), ("CAP2", PX + 12.5, 47.5, PX + 25.0, 56.5, 8.6),
        ("POWER", PX - 9.0, 44.0, PX + 9.0, 100.0, BASE),
        ("CHANNEL", 125.0, -55.0, 145.0, -24.0, 5.0)]     # straight back from the plugs, under the box's front wall
# Four tabs reach under the case walls, so no screw sits under the turf. M3 screws, 6 mm long, go straight
# into the plastic like the display's, and the case has a blind pocket over each head.
SCREWS = [(x, y) for x in (5.0, 265.0) for y in (-36.0, 156.0)]
TABW, TABEND, TABR = 14.0, 5.5, 1.0            # tab width, screw to its end, radius where it meets the board
TABS = [(x - TABW / 2, min(y - TABEND, Y1), x + TABW / 2, Y0) if y < 0 else (x - TABW / 2, Y1, x + TABW / 2, y + TABEND) for x, y in SCREWS]
# The slots are 1 mm wider each side, which clears those radii. The main recess does the lining up.
TABCUTS = [(f"TAB{i + 1}", x0 - 1, y0 - (.5 if y0 < Y0 else 0), x1 + 1, y1 + (.5 if y1 > Y1 else 0), 1.6) for i, (x0, y0, x1, y1) in enumerate(TABS)]
HEADPOCKET = (9.0, 3.5)                        # in the underside of the case walls: diameter, height
WALLS = (-30.0, 150.0)                         # inner faces of the case's long walls
SCREWHOLE, PILOT, PILOTDEPTH = 3.4, 2.75, 8.6            # hole in the board, hole in the base, its depth from the base's top
# Filled level with the top before cutting: the four corner pockets the old LED strip needed.
FILLS = [(x, y, x + 30.25, y + 30.25, 3.0) for x in (-17.0, 256.75) for y in (-17.0, 106.75)]

rect("top", "5V", *POUR)
FIDS = [(20, 20), (205, 20), (20, 100)]


def outline():
    """The board's edge, clockwise from the top left, with a small radius where each tab meets it."""
    arc = lambda cx, cy, a: [(cx + TABR * math.cos(math.radians(a + 11.25 * k)), cy + TABR * math.sin(math.radians(a + 11.25 * k))) for k in range(8, -1, -1)]
    p = [(X0, Y0)]
    for x0, y0, x1, y1 in sorted(t for t in TABS if t[1] < Y0):
        p += arc(x0 - TABR, Y0 - TABR, 0) + [(x0, y0), (x1, y0)] + arc(x1 + TABR, Y0 - TABR, 90)
    p += [(X1, Y0), (X1, Y1)]
    for x0, y0, x1, y1 in sorted((t for t in TABS if t[3] > Y1), reverse=True):
        p += arc(x1 + TABR, Y1 + TABR, 180) + [(x1, y1), (x0, y1)] + arc(x0 - TABR, Y1 + TABR, 270)
    return p + [(X0, Y1)]


OUT = outline()
YTOP, YBOT = min(q[1] for q in OUT), max(q[1] for q in OUT)
INSET = .4                                     # copper to board edge
GNDPLANE = [(X0 + INSET, Y0 + INSET), (X1 - INSET, Y0 + INSET), (X1 - INSET, Y1 - INSET), (X0 + INSET, Y1 - INSET)]
CLEAR, VIA, DRILL = .25, .6, .3
HCLEAR = .4                                    # gap round the power socket's legs

# ---- silkscreen: turf outline, yard ticks and labels, in a small stroke font
F = {"J": "24 20 00 01", "0": "04 00 20 24 04", "1": "03 14 10|00 20", "2": "04 24 22 02 00 20", "3": "04 24 20 00|02 22", "4": "04 02 22|24 20", "5": "24 04 02 22 20 00",
     "6": "24 04 00 20 22 02", "7": "04 24 10", "8": "00 04 24 20 00|02 22", "9": "20 24 04 02 22", "A": "00 03 14 23 20|02 22", "B": "00 04 14 23 12 21 10 00|02 12",
     "C": "24 04 00 20", "D": "00 04 14 23 21 10 00", "E": "24 04 00 20|02 12", "F": "24 04 00|02 12", "G": "24 04 00 20 22 12", "H": "00 04|20 24|02 22",
     "I": "10 14", "K": "00 04|24 02 20", "L": "04 00 20", "M": "00 04 12 24 20", "N": "00 04 20 24", "O": "00 04 24 20 00", "P": "00 04 24 22 02", "R": "00 04 24 22 02|12 20",
     "S": "24 04 02 22 20 00", "T": "04 24|14 10", "U": "04 00 20 24", "V": "04 10 24", "W": "04 00 12 20 24", "X": "00 24|04 20", "Y": "04 12 24|12 10",
     "-": "02 22", "+": "02 22|13 11", ".": "10 11", "/": "00 24", " ": "", ">": "04 22 00"}


silkbot = []


def text(s, x, y, h, w=.15, bottom=False):
    x0 = x
    u = h / 4
    for ch in s:
        for st in F[ch].split("|"):
            p = [(x + int(a[0]) * u * .8, y - int(a[1]) * u) for a in st.split()]
            if len(p) > 1:
                (silkbot if bottom else silk).append((w, [(2 * x0 - a, b) for a, b in p] if bottom else p))
        x += (1.6 if ch != "I" else 1.6) * u + u * .9


silk.append((.15, [(0, 0), (270, 0), (270, 120), (0, 120), (0, 0)]))
for i in range(11):
    gx = 22.5 * (i + 1)
    lab = "G" if i in (0, 10) else str(10 * min(i, 10 - i))
    silk += [(.15, [(gx, 0), (gx, 4)]), (.15, [(gx, 116), (gx, 120)])]
    text(lab, gx + .8, 4, 2.4); text(lab, gx + .8, 118.6, 2.4)
text("GLUE TURF INSIDE THIS LINE", 98, 58, 4, .25)
text("SCREEN SIDE", 120, 12, 3, .2)
text("STADIUM LIGHTS AND POWER V2", 98, 68, 4, .25)
text("5V ONLY  216 LEDS  1.67 YD", 98, 76, 3, .2)
text("JLCJLCJLCJLC", 98, 84, 2, .15)                 # tells JLCPCB where to print its order number


def label(s, xc, y, h, w=.15):
    """Text on the underside, centred on xc, reading correctly from underneath. y is its foot."""
    text(s, xc + (2.5 * len(s) - .9) * h / 8, y, h, w, bottom=True); labels.append((s, xc, y, h))


labels = []
# At each plug's opening: its name, and its pins in the order you see them from underneath.
label("J2 UART", AX, -4.2, 2, .25); label("RX TX G 5V", AX, -2.0, 1.2)
label("J3 I2C", BX, -4.2, 2, .25); label("G 25 32 3V", BX, -2.0, 1.2)
label("J4 STRIP", CX, -4.2, 2, .25)
for t, x in (("5V", CX - 2.5), ("D", CX), ("G", CX + 2.5)):
    label(t, x, -1.3, 1.2)
# The same again, large, with where each one goes.
for x, lines in ((AX - 2, ("J2", "DISPLAY", "UART", "RX TX G 5V")), (BX, ("J3", "DISPLAY", "I2C", "G 25 32 3V")), (CX + 2, ("J4", "STADIUM", "LED STRIP", "G  D  5V"))):
    for t, y, h, w in zip(lines, (32.5, 36.2, 39.4, 42.4), (4, 2.5, 2.2, 1.7), (.4, .25, .25, .2)):
        label(t, x, y, h, w)
label("CHECK CABLE PIN ORDER BEFORE PLUGGING IN", 192, 34, 1.7, .2)
label("DO NOT SWAP J2 AND J3", 192, 38, 2, .25)
label("J1  POWER IN", PX, 69.3, 4, .4); label("5V DC ONLY", PX, 73.8, 3, .3); label("CENTRE PIN +   SLEEVE -", PX, 77.3, 2, .25)
label("PLUG IN FROM THIS END", PX, 63.5, 2, .25)
label("STADIUM LIGHTS AND POWER V2", PX, 84, 4, .4); label("THIS SIDE DOWN", PX, 91, 4, .4); label("4 X M3 SCREWS  6 MM LONG", PX, 97, 2.5, .25); label("SCREEN SIDE", 55, 4, 3, .3)
for x, y in SCREWS:
    ty = y + 9 if y < 0 else y - 7
    label("M3 X 6", x, ty, 2, .25)
    text("M3 X 6", x - 3.5, ty, 2, .25)
# Small parts.
for t, x, y in (("U1", SX + 243, 22.7), ("U2", SX + 243.2, 15.9), ("R1 330R", SX + 250.6, 21.2), ("R2 330R", SX + 250.6, 14.2), ("R3 100K", SX + 236.4, 22.2), ("R4", SX + 243.3, 11.3),
                ("C201", SX + 249.6, 23.5), ("C202", SX + 249.6, 16.5), ("C203", SX + 253.4, 16.0), ("C204", SX + 253.4, 18.2), ("D1", SX + 221, 11.2), ("C303 330UF", SX + 230, 20.4),
                ("C301 330UF", PX - 18, 57.6), ("C302 330UF", PX + 18, 57.6)):
    label(t, x, y, 1.2)
for x, y in ((PX - 18, 52.0), (PX + 18, 52.0), (SX + 230.0, 15.0)):     # + end of each big capacitor
    text("+", x + 4.6, y - 1.6, 1.6, bottom=True)
silkbot.append((.25, [(SX + 227.7, 6.6), (SX + 227.7, 9.4)]))         # the diode's banded end

# ---- output ----------------------------------------------------------------
fx, fy = lambda x: x - X0, lambda y: YBOT - y      # to the maker's frame: y up, from the bottom-left corner


class Gerber:
    def __init__(self, func, polarity="Positive"):
        self.ap, self.body, self.cur = {}, [], None
        self.head = ["G04 Stadium field light board*", "%FSLAX46Y46*%", "%MOMM*%", f"%TF.FileFunction,{func}*%",
                     f"%TF.FilePolarity,{polarity}*%", "%LPD*%", "G01*"]

    def use(self, spec):
        d = self.ap.setdefault(spec, 10 + len(self.ap))
        if d != self.cur:
            self.body.append(f"D{d}*"); self.cur = d

    @staticmethod
    def c(p):
        return f"X{round(fx(p[0]) * 1e6)}Y{round(fy(p[1]) * 1e6)}"

    def flash(self, p, w, h=None):
        self.use(f"C,{w:.4f}" if h is None else f"R,{w:.4f}X{h:.4f}"); self.body.append(self.c(p) + "D03*")

    def line(self, pts, w):
        self.use(f"C,{w:.4f}"); self.body.append(self.c(pts[0]) + "D02*"); self.body += [self.c(p) + "D01*" for p in pts[1:]]

    def poly(self, pts):
        self.body += ["G36*", self.c(pts[0]) + "D02*"] + [self.c(p) + "D01*" for p in pts[1:] + pts[:1]] + ["G37*"]

    def polarity(self, p):
        self.body.append(f"%LP{p}*%")

    def write(self, fn):
        defs = [f"%ADD{d}{s}*%" for s, d in self.ap.items()]
        open(fn, "w").write("\n".join(self.head + defs + self.body + ["M02*"]) + "\n")


def grow(poly, d):
    """Offset a right-angled polygon outward by d."""
    a = sum(p[0] * q[1] - q[0] * p[1] for p, q in zip(poly, poly[1:] + poly[:1])); s = 1 if a > 0 else -1
    out = []
    for i, p in enumerate(poly):
        q, r = poly[i - 1], poly[(i + 1) % len(poly)]
        n = lambda u, v: ((v[1] - u[1]) / math.dist(u, v) * s, -(v[0] - u[0]) / math.dist(u, v) * s)
        a1, a2 = n(q, p), n(p, r)
        k = (0, 0) if a1 == a2 else a2
        out.append((p[0] + d * (a1[0] + k[0]), p[1] + d * (a1[1] + k[1])))
    return out


def main(out):
    os.makedirs(out, exist_ok=True); g = os.path.join(out, "gerbers"); os.makedirs(g, exist_ok=True); name = "field-lights"
    top, bot = Gerber("Copper,L1,Top"), Gerber("Copper,L2,Bot"); spokes = []
    top.poly([(POUR[0], POUR[1]), (POUR[2], POUR[1]), (POUR[2], POUR[3]), (POUR[0], POUR[3])])
    top.polarity("C")                          # openings in the 5 V copper
    for net, x, y in vias:
        if net == "GND" and POUR[0] - 1 < x < POUR[2] + 1 and POUR[1] - 1 < y < POUR[3] + 1:
            top.flash((x, y), VIA + 2 * CLEAR)
    for f in FIDS:
        top.flash(f, 3.0)
    for net, ref, pin, x, y, d, _ in holes:
        top.flash((x, y), d + 2 * HCLEAR)
    top.polarity("D")
    for gb, plane in ((top, "5V"), (bot, "GND")):  # four thick spokes, so the legs can still be soldered
        for net, ref, pin, x, y, d, _ in holes:
            if net == plane:
                r = d / 2 + HCLEAR + .1
                spokes.append((gb, [(x - r, y), (x + r, y)])); spokes.append((gb, [(x, y - r), (x, y + r)]))
    for gb, p in spokes:
        if gb is top:
            gb.line(p, 1.5)
    for layer, net, p in fills:
        if layer == "top" and p[0] != (POUR[0], POUR[1]):
            top.poly(p)
    for layer, net, w, p in tracks:
        if layer == "top":
            top.line(p, w)
    for net, ref, pin, x, y, w, h, layer in pads:
        if layer == "top":
            top.flash((x, y), w, h)
    for f in FIDS:
        top.flash(f, 1.0)
    # Bottom: ground everywhere, with gaps around anything on another net.
    bfill = [p for layer, net, p in fills if layer == "bot"]
    btrack = [(w, p) for layer, net, w, p in tracks if layer == "bot"]
    bpads = [p for p in pads if p[7] == "bot"]
    bot.poly(GNDPLANE); bot.polarity("C")
    for p in bfill:
        bot.poly(grow(p, CLEAR))
    for w, p in btrack:
        bot.line(p, w + 2 * CLEAR)
    for net, ref, pin, x, y, w, h, _ in bpads:
        if net != "GND":
            bot.flash((x, y), w + 2 * CLEAR, h + 2 * CLEAR)
    for f in FIDS:
        bot.flash(f, 3.0)
    for net, x, y in vias:
        if net != "GND":
            bot.flash((x, y), VIA + 2 * CLEAR)
    for net, ref, pin, x, y, d, _ in holes:
        bot.flash((x, y), d + 2 * HCLEAR)
    for p in SCREWS:
        bot.flash(p, 6.4)                      # no copper under a screw
    bot.polarity("D")
    for gb, p in spokes:
        if gb is bot:
            gb.line(p, 1.5)
    for p in bfill:
        bot.poly(p)
    for w, p in btrack:
        bot.line(p, w)
    for net, ref, pin, x, y, w, h, _ in bpads:
        bot.flash((x, y), w, h)
    for f in FIDS:
        bot.flash(f, 1.0)
    for net, x, y in vias:
        top.flash((x, y), VIA); bot.flash((x, y), VIA)
    for net, ref, pin, x, y, d, _ in holes:
        top.flash((x, y), d); bot.flash((x, y), d)
    tm, bm, tp, bp, ts, bs, ed = (Gerber("Soldermask,Top", "Negative"), Gerber("Soldermask,Bot", "Negative"), Gerber("Paste,Top"), Gerber("Paste,Bot"),
                              Gerber("Legend,Top"), Gerber("Legend,Bot"), Gerber("Profile,NP"))
    for net, ref, pin, x, y, w, h, layer in pads:
        (tm if layer == "top" else bm).flash((x, y), w + .1, h + .1); (tp if layer == "top" else bp).flash((x, y), w, h)
    for f in FIDS:
        tm.flash(f, 2.0); bm.flash(f, 2.0)
    for net, ref, pin, x, y, d, _ in holes:
        tm.flash((x, y), d + .1); bm.flash((x, y), d + .1)
    for w, p in silk:
        ts.line(p, w)
    for w, p in silkbot:
        bs.line(p, w)
    ed.line(OUT + OUT[:1], .1)
    files = {"GTL": top, "GBL": bot, "GTS": tm, "GBS": bm, "GTP": tp, "GBP": bp, "GTO": ts, "GBO": bs, "GKO": ed}
    for ext, gb in files.items():
        gb.write(f"{g}/{name}.{ext}")
    with open(f"{g}/{name}.DRL", "w") as f:
        tools = [(DRILL, [(x, y) for _, x, y in vias])] + [(h, [(q[3], q[4]) for q in holes if q[6] == h]) for h in sorted({q[6] for q in holes})]
        f.write("M48\nMETRIC,TZ\nFMAT,2\n" + "".join(f"T{i + 1}C{d:.3f}\n" for i, (d, _) in enumerate(tools)) + "%\nG90\nG05\n")
        for i, (_, pts) in enumerate(tools):
            f.write(f"T{i + 1}\n"); f.writelines(f"X{fx(x):.3f}Y{fy(y):.3f}\n" for x, y in pts)
        f.write("M30\n")
    with open(f"{g}/{name}-NPTH.DRL", "w") as f:       # screw holes, no copper in them
        f.write(f"M48\n;TYPE=NON_PLATED\nMETRIC,TZ\nFMAT,2\nT1C{SCREWHOLE:.3f}\n%\nG90\nG05\nT1\n")
        f.writelines(f"X{fx(x):.3f}Y{fy(y):.3f}\n" for x, y in SCREWS); f.write("M30\n")
    with zipfile.ZipFile(f"{out}/1-gerbers.zip", "w", zipfile.ZIP_DEFLATED) as z:
        for fn in sorted(os.listdir(g)):
            z.write(f"{g}/{fn}", fn)
    groups = {}
    for c in comps:
        groups.setdefault((c["value"], c["pkg"], c["lcsc"]), []).append(c["ref"])
    with open(f"{out}/2-bom.csv", "w", newline="") as f:
        w = csv.writer(f); w.writerow(["Comment", "Designator", "Footprint", "JLCPCB Part #"])
        for (v, pk, l), r in groups.items():
            w.writerow([v, ",".join(r), pk, l])
    with open(f"{out}/3-placement.csv", "w", newline="") as f:
        w = csv.writer(f); w.writerow(["Designator", "Mid X", "Mid Y", "Layer", "Rotation"])
        for c in comps:
            w.writerow([c["ref"], f"{fx(c['x']):.3f}mm", f"{fy(c['y']):.3f}mm", "Top" if c["layer"] == "top" else "Bottom", c["rot"]])
    # Board outline for the CAD model, in the model's own coordinates (y up = away from you).
    with open(f"{out}/board-outline.dxf", "w") as f:
        f.write("0\nSECTION\n2\nHEADER\n9\n$INSUNITS\n70\n4\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n")
        for name, x0, y0, x1, y1, _ in CUTS + TABCUTS:
            q = [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
            for a, b in zip(q, q[1:] + q[:1]):
                f.write(f"0\nLINE\n8\n{name}\n10\n{a[0]}\n20\n{-a[1]}\n11\n{b[0]}\n21\n{-b[1]}\n")
        for x, y in SCREWS:
            f.write(f"0\nCIRCLE\n8\nSCREWS\n10\n{x}\n20\n{-y}\n40\n{PILOT / 2}\n")
        f.write("0\nENDSEC\n0\nEOF\n")
    return dict(pads=[[*p] for p in pads], vias=vias, comps=len(comps), leds=N, step=step)


if __name__ == "__main__":
    r = main(sys.argv[1] if len(sys.argv) > 1 else "order-files")
    print(f"{r['leds']} LEDs, {r['comps']} parts, {len(vias)} vias; end-line spacing {r['step']:.3f} mm")
