#!/usr/bin/env python3
"""elsewhere, the box: generates the printable enclosure as STL files.

    python3 -m venv .venv && .venv/bin/pip install manifold3d numpy fonttools
    .venv/bin/python make_enclosure.py

A low matte slab on a wider, wavy-edged plinth. Six pots, a round latching
button set like a badge, a speaker behind concentric arcs, and the signal
path drawn on the lid: where -> how much -> when -> out. The lid is
lettered in the elsewhere look: lowercase, one weight, the name in brackets
with no box round it.

Everything is in millimetres. Assembly coordinates: x is left to right
(0..L), y is front to rear (0..W), z = 0 is the top of the plinth, the lid
is the last TOP mm below z = H. Each part is written in the orientation it
should be printed in.

Parts written:
  elsewhere-body.stl      shell + lid, printed lid-down, no supports
  elsewhere-base.stl      the plinth, carrying the boards and the battery
  elsewhere-assembly.stl  both in place, for looking at, not printing
"""
import math
import os
import struct

import numpy as np
from fontTools.pens.basePen import BasePen
from fontTools.ttLib import TTFont
from manifold3d import CrossSection, FillRule, Manifold, set_circular_segments

set_circular_segments(72)
OUT = os.path.dirname(os.path.abspath(__file__))
FONT = ("/System/Library/Fonts/HelveticaNeue.ttc", 0)   # any TrueType font will do
NAME = "[ elsewhere ]"

# ---------------------------------------------------------------- dimensions
L, W, H = 200.0, 110.0, 37.0      # body outside
WALL, TOP, BASE = 2.4, 2.4, 5.0
R, CHAMFER = 12.0, 2.0            # corner radius, lid edge chamfer
ZP = H - TOP                      # underside of the lid

# controls on the lid: (x, y). columns read where, how much, when
POTS = {"latitude": (24, 83), "longitude": (24, 30),
        "density": (60, 83), "volume": (60, 30),
        "season": (96, 83), "time": (96, 30)}
LABELS = {"latitude": "lat", "longitude": "long", "density": "density",
          "volume": "volume", "season": "season", "time": "time of day"}
LABEL_EM, LABEL_DROP = 6.0, 23.6  # type size, and how far under a knob its word sits
BUS_Y = 55.0                      # the drawn signal line between the rows
BUTTON = (126, BUS_Y)             # dub, sitting on the line
SPEAKER = (170, 66)
SPK_D, SPK_T = 28.0, 4.5          # Adafruit 1890 mini metal speaker
LOGO = (170, 24, 6.6)             # centre x, y, type size
POT_HOLE = 7.4                    # M7 bushing
BUTTON_HOLE = 12.4                # 12 mm latching pushbutton
JACK_HOLE = 6.4                   # Same Sky SJ1-3515: M6 x 0.5 bushing, 3.6 mm long

# the rear bay: a full-height notch so the plugs sit inside the outline
BAY = (104.0, 158.0, 5.0)         # x from, x to, depth
JACK = (146.0, 20.0)              # x, z on the bay wall
USB_X, USB_W, USB_H = 123.0, 10.5, 9.0
USB_Z = 6.2                       # centre of the USB-C socket: pad 2 + tape 1 + board 1.6 + half of 3.2
USB_SKIN = 1.0                    # wall left around the socket, so a plug's overmould can seat
USB_POCKET = (13.0, 7.0)          # outside pocket for that overmould

# what lives on the plinth
PERF = (145.0, 15.0, 50.0, 70.0)  # x, y, size x, size y: 50 x 70 perfboard
PERF_Z = 5.0                      # underside of the perfboard
BATT = (20.0, 12.0, 60.0, 36.0)   # 2000 mAh LiPo, 60 x 36 x 7
# pad for the bq25185 boost board (29.2 x 19.1): the USB-C socket is on a
# short edge, so the board stands end-on to the bay wall, centred on USB_X
CHG = (USB_X - 9.8, W - BAY[2] - WALL - 0.2 - 29.8, 19.6, 29.8)
CHG_Z = 2.0
SCREWS = [(8, 8), (L - 8, 8), (8, W - 8), (L - 8, W - 8)]   # M3 x 40 cap screws, from the top


# ------------------------------------------------------------------- helpers
def box(x, y, z, sx, sy, sz):
    return Manifold.cube([sx, sy, sz]).translate([x, y, z])


def cyl(x, y, z, d, h):
    return Manifold.cylinder(h, d / 2).translate([x, y, z])


def union(parts):
    out = parts[0]
    for p in parts[1:]:
        out = out + p
    return out


def rr_path(x0, y0, sx, sy, r, n=24):
    """rounded rectangle as (point, outward normal) pairs, anticlockwise"""
    out = []
    corners = [(x0 + sx - r, y0 + r, -90), (x0 + sx - r, y0 + sy - r, 0),
               (x0 + r, y0 + sy - r, 90), (x0 + r, y0 + r, 180)]
    for cx, cy, a0 in corners:
        for i in range(n + 1):
            a = math.radians(a0 + 90 * i / n)
            out.append(((cx + r * math.cos(a), cy + r * math.sin(a)),
                        (math.cos(a), math.sin(a))))
    return out


def rr(x0, y0, sx, sy, r):
    return CrossSection([[p for p, _ in rr_path(x0, y0, sx, sy, r)]])


def prism(cs, z, h):
    return cs.extrude(h).translate([0, 0, z])


def stroke(points, w):
    """a drawn line of width w through the points, as a cross-section"""
    segs = []
    for (ax, ay), (bx, by) in zip(points, points[1:]):
        a = CrossSection.circle(w / 2, 16).translate([ax, ay])
        b = CrossSection.circle(w / 2, 16).translate([bx, by])
        segs.append(CrossSection.batch_hull([a, b]))
    return _cs_union(segs)


def _cs_union(items):
    out = items[0]
    for i in items[1:]:
        out = out + i
    return out


def arc(cx, cy, r, w, a0, a1, n=24):
    pts = [(cx + (r + w / 2) * math.cos(math.radians(a0 + (a1 - a0) * i / n)),
            cy + (r + w / 2) * math.sin(math.radians(a0 + (a1 - a0) * i / n))) for i in range(n + 1)]
    pts += [(cx + (r - w / 2) * math.cos(math.radians(a1 - (a1 - a0) * i / n)),
             cy + (r - w / 2) * math.sin(math.radians(a1 - (a1 - a0) * i / n))) for i in range(n + 1)]
    return CrossSection([pts])


class _Outline(BasePen):
    def __init__(self, glyphs):
        super().__init__(glyphs)
        self.contours, self.cur = [], None

    def _moveTo(self, p):
        self.cur = [p]

    def _lineTo(self, p):
        self.cur.append(p)

    def _curveToOne(self, a, b, c):
        p0 = self.cur[-1]
        for i in range(1, 9):
            t = i / 8
            self.cur.append(tuple((1 - t) ** 3 * p0[k] + 3 * (1 - t) ** 2 * t * a[k]
                                  + 3 * (1 - t) * t * t * b[k] + t ** 3 * c[k] for k in (0, 1)))

    def _closePath(self):
        if self.cur and len(self.cur) > 2:
            self.contours.append(self.cur)
        self.cur = None

    _endPath = _closePath


def text(s, em, cx, cy, track=0.02):
    """the string as a cross-section, em millimetres to the em, centred on
    cx, with the middle of its x-height on cy"""
    font = TTFont(FONT[0], fontNumber=FONT[1])
    glyphs, cmap, hmtx = font.getGlyphSet(), font.getBestCmap(), font["hmtx"]
    upm, xh = font["head"].unitsPerEm, font["OS/2"].sxHeight
    contours, x = [], 0
    for ch in s:
        g = cmap[ord(ch)]
        pen = _Outline(glyphs)
        glyphs[g].draw(pen)
        contours += [[(px + x, py) for px, py in c] for c in pen.contours]
        x += hmtx[g][0] + track * upm
    cs = CrossSection(contours, FillRule.EvenOdd)
    x0, _, x1, _ = cs.bounds()
    k = em / upm
    return cs.translate([-(x0 + x1) / 2, -xh / 2]).scale([k, k]).translate([cx, cy])


def ring(cx, cy, r, w=0.7):
    return (CrossSection.circle(r + w / 2, 32) - CrossSection.circle(r - w / 2, 32)).translate([cx, cy])


def sun(cx, cy):
    out = [ring(cx, cy, 1.25)]
    for i in range(8):
        a = math.radians(45 * i)
        out.append(stroke([(cx + 2.05 * math.cos(a), cy + 2.05 * math.sin(a)),
                           (cx + 2.8 * math.cos(a), cy + 2.8 * math.sin(a))], 0.7))
    return _cs_union(out)


def moon(cx, cy):
    return (CrossSection.circle(2.3, 40) - CrossSection.circle(2.0, 40).translate([1.1, 0.5])).translate([cx, cy])


def blossom(cx, cy):
    out = [CrossSection.circle(0.55, 20).translate([cx, cy])]
    for i in range(5):
        a = math.radians(90 + 72 * i)
        out.append(ring(cx + 1.65 * math.cos(a), cy + 1.65 * math.sin(a), 0.85, 0.6))
    return _cs_union(out)


def leaf(cx, cy):
    """a pointed leaf leaning to the right, with its midrib and stalk"""
    pts = []
    for i in range(13):                       # two arcs meeting at the tips
        t = i / 12
        pts.append((-2.6 + 5.2 * t, 1.5 * math.sin(math.pi * t)))
    for i in range(1, 12):
        t = 1 - i / 12
        pts.append((-2.6 + 5.2 * t, -1.5 * math.sin(math.pi * t)))
    pts.append(pts[0])
    shape = stroke(pts, 0.6) + stroke([(-3.6, 0), (1.6, 0)], 0.6)
    return shape.rotate(35).translate([cx, cy])


def snowflake(cx, cy):
    out = []
    for i in range(6):
        a = math.radians(30 + 60 * i)
        ux, uy = math.cos(a), math.sin(a)
        out.append(stroke([(cx, cy), (cx + 2.8 * ux, cy + 2.8 * uy)], 0.6))
        for s in (-1, 1):
            b = a + s * math.radians(55)
            out.append(stroke([(cx + 1.7 * ux, cy + 1.7 * uy),
                               (cx + 1.7 * ux + 0.9 * math.cos(b), cy + 1.7 * uy + 0.9 * math.sin(b))], 0.6))
    return _cs_union(out)


def around(cx, cy, deg, r=21.0):
    """a point r from a knob's centre; deg is clockwise from 'away from you'"""
    t = math.radians(90 - deg)
    return cx + r * math.cos(t), cy + r * math.sin(t)


def scale(cx, cy, angles, majors):
    """tick marks round a pot; angle is clockwise from 'away from you'"""
    out = []
    for a in angles:
        big = any(abs(a - m) < 1e-6 for m in majors)
        t = math.radians(90 - a)
        r1 = 16.5 if big else 15.0
        out.append(stroke([(cx + 13 * math.cos(t), cy + 13 * math.sin(t)),
                           (cx + r1 * math.cos(t), cy + r1 * math.sin(t))], 1.1 if big else 0.8))
    return out


# ------------------------------------------------------------ the lid drawing
def lid_drawing():
    """everything engraved 0.5 mm into the lid"""
    d = []
    sweep = lambda n: [-150 + 300 * i / (n - 1) for i in range(n)]
    d += scale(*POTS["latitude"], sweep(7), [-150, 0, 150])       # 30 degrees a tick, equator long
    d += scale(*POTS["longitude"], sweep(13), [-150, 0, 150])     # 30 degrees a tick, greenwich long
    d += scale(*POTS["season"], sweep(13), [-150, -75, 0, 75, 150])   # a month a tick
    d += scale(*POTS["time"], sweep(25), [-150, -75, 0, 75, 150])     # an hour a tick
    d += scale(*POTS["density"], sweep(11), [-150, 150])
    d += scale(*POTS["volume"], sweep(11), [-150, 150])

    # each knob's word, under it
    for k, (x, y) in POTS.items():
        d.append(text(LABELS[k], LABEL_EM, x, y - LABEL_DROP))
    d.append(text("dub", LABEL_EM, BUTTON[0], BUTTON[1] - 14.5))

    # the year, northern: 1 january at the left stop, midsummer at the top
    day = lambda n: -150 + 300 * n / 365
    sx_, sy_ = POTS["season"]
    d.append(blossom(*around(sx_, sy_, day(105))))        # mid april
    d.append(sun(*around(sx_, sy_, 0)))                   # early july
    d.append(leaf(*around(sx_, sy_, day(288))))           # mid october
    d.append(snowflake(*around(sx_, sy_, 180, 17.2)))     # new year, in the gap between the stops

    # the day: midnight at both stops, noon at the top
    tx, ty = POTS["time"]
    d.append(sun(*around(tx, ty, 0)))
    d.append(moon(*around(tx, ty, 180, 17.2)))

    # the signal path: a line from where, through when and how much, to the speaker
    bx, by = BUTTON
    sx, sy = SPEAKER
    zig = [(108, BUS_Y)] + [(108.8 + i * 1.2, BUS_Y + (2.0 if i % 2 == 0 else -2.0)) for i in range(6)] + [(115.6, BUS_Y)]
    d.append(stroke([(24, BUS_Y), (108, BUS_Y)], 0.8))
    d.append(stroke(zig, 0.8))
    d.append(stroke([(115.6, BUS_Y), (bx - 9.5, BUS_Y)], 0.8))
    d.append(stroke([(bx + 9.5, BUS_Y), (sx - 20, BUS_Y), (sx - 16, sy - 6)], 0.8))
    d.append(CrossSection([[(sx - 13.2, sy - 3.6), (sx - 17.6, sy - 4.4), (sx - 15.2, sy - 8.0)]]))  # arrowhead
    for k in ("longitude", "volume", "time"):             # the front knobs hang from the line
        x, y = POTS[k]
        if k != "time":                                   # the day's sun already sits under the line
            d.append(CrossSection.circle(1.5, 24).translate([x, BUS_Y]))
            d.append(stroke([(x, BUS_Y), (x, y + 17.6)], 0.8))

    # the name: brackets, lowercase, no box
    d.append(text(NAME, LOGO[2], LOGO[0], LOGO[1]))
    return _cs_union(d)


def grille():
    """concentric arcs over the speaker, cut right through the lid"""
    sx, sy = SPEAKER
    g = [CrossSection.circle(1.4, 24).translate([sx, sy])]
    for i, r in enumerate((4.0, 7.0, 10.0, 12.6)):
        for k in range(3):
            a0 = 40 * i + 120 * k
            g.append(arc(sx, sy, r, 1.5, a0, a0 + 96))
    return _cs_union(g)


# ---------------------------------------------------------------------- body
def make_body():
    x0, x1, bd = BAY
    outer = Manifold.batch_hull([
        prism(rr(0, 0, L, W, R), 0, H - CHAMFER),
        prism(rr(CHAMFER, CHAMFER, L - 2 * CHAMFER, W - 2 * CHAMFER, R - CHAMFER), H - 0.01, 0.01)])
    cavity = prism(rr(WALL, WALL, L - 2 * WALL, W - 2 * WALL, R - WALL), -1, ZP + 1)
    bay = box(x0, W - bd, -1, x1 - x0, bd + 1, H + 2)
    bay_wall = box(x0 - WALL, W - bd - WALL, -2, x1 - x0 + 2 * WALL, bd + WALL + 1, H + 4)
    shell = (outer - bay) - (cavity - bay_wall)
    add, cut = [], []

    # corner columns: cap screws drop in from the top and show
    for sx, sy in SCREWS:
        add.append(cyl(sx, sy, 0, 8.5, ZP + 0.1))
        cut.append(cyl(sx, sy, -1, 3.4, H + 2))
        cut.append(cyl(sx, sy, H - 2.0, 6.2, 3))   # 2 mm deep: an M3 x 40 then ends flush under the plinth, through the whole nut

    for x, y in POTS.values():
        cut.append(cyl(x, y, ZP - 1, POT_HOLE, TOP + 2))
    cut.append(cyl(*BUTTON, ZP - 1, BUTTON_HOLE, TOP + 2))

    # speaker: grille through the lid, and a collar underneath to glue it into
    sx, sy = SPEAKER
    collar = cyl(sx, sy, ZP - 4, SPK_D + 3.6, 4.1) - cyl(sx, sy, ZP - 5, SPK_D + 0.5, 6)
    add.append(collar - box(sx - 3, sy - SPK_D, ZP - 5, 6, SPK_D / 2, 6))   # gap for the leads
    cut.append(prism(grille(), ZP - 1, TOP + 2))

    # rear bay wall: headphone jack, and a notch for the USB-C socket
    wy = W - bd - WALL
    cut.append(Manifold.cylinder(WALL + 2, JACK_HOLE / 2).rotate([-90, 0, 0])
               .translate([JACK[0], wy - 1, JACK[1]]))
    cut.append(Manifold.cylinder(1.6, 5.0).rotate([-90, 0, 0])       # seat for the nut: the bushing is short
               .translate([JACK[0], W - bd - 0.6, JACK[1]]))
    cut.append(box(USB_X - USB_W / 2, wy - 1, -1, USB_W, WALL + 2, USB_H + 1))
    pw_, ph_ = USB_POCKET
    cut.append(box(USB_X - pw_ / 2, wy + USB_SKIN, USB_Z - ph_ / 2, pw_, WALL, ph_))

    cut.append(prism(lid_drawing(), H - 0.5, 1))
    return union([shell] + add) - union(cut)


# ---------------------------------------------------------------------- base
def plinth_outline():
    """the body's outline pushed out by a slow wave, so the layer shows"""
    path = rr_path(0, 0, L, W, R)
    pts = []
    for i, ((px, py), (nx, ny)) in enumerate(path):
        t = i / len(path)
        off = 4.2 + 2.4 * math.sin(2 * math.pi * 2 * t + 0.6) + 1.4 * math.sin(2 * math.pi * 5 * t + 2.0)
        pts.append((px + nx * off, py + ny * off))
    return CrossSection([pts])


def make_base():
    add, cut = [prism(plinth_outline(), -BASE, BASE)], []
    for sx, sy in SCREWS:
        cut.append(cyl(sx, sy, -BASE - 1, 3.4, BASE + 2))
        cut.append(Manifold.cylinder(2.6 + 1, 3.35, 3.35, 6).translate([sx, sy, -BASE - 1]))  # M3 nut

    # perfboard: four corner rests with L-shaped guides, two screw-down posts
    px, py, pw, ph = PERF
    g, t, top = 0.3, 1.6, PERF_Z + 1.6 + 1.4
    for i in (0, 1):
        for j in (0, 1):
            cx, cy = px + i * pw, py + j * ph
            dx, dy = (1 if i == 0 else -1), (1 if j == 0 else -1)
            add.append(box(min(cx, cx + dx * 6), min(cy, cy + dy * 6), -0.1, 6, 6, PERF_Z + 0.1))
            ox, oy = cx - dx * (g + t), cy - dy * (g + t)
            add.append(box(min(ox, ox + dx * 8), min(oy, oy + dy * t), -0.1, 8, t, top + 0.1))
            add.append(box(min(ox, ox + dx * t), min(oy, oy + dy * 8), -0.1, t, 8, top + 0.1))
    # the posts lap 1.5 mm under the board's edge, so a 7 mm washer bites it
    board = box(px - g, py - g, PERF_Z, pw + 2 * g, ph + 2 * g, 10)
    for y in (py - g - 1.5, py + ph + g + 1.5):
        add.append(cyl(px + pw / 2, y, -0.1, 7.0, PERF_Z + 1.6 + 0.1) - board)
        cut.append(cyl(px + pw / 2, y, -1.5, 2.8, 12))

    # battery: a low fence, open at one point for the lead
    bx, by, bw, bh = BATT
    fence = (box(bx - 2.1, by - 2.1, -0.1, bw + 4.2, bh + 4.2, 6.1)
             - box(bx - 0.5, by - 0.5, 0, bw + 1, bh + 1, 10))
    add.append(fence - box(bx + 6, by + bh, 0, 10, 4, 10))

    # charger board pad, and a tab that closes the notch under the USB-C socket
    cx, cy, cw, ch = CHG
    add.append(box(cx, cy, -0.1, cw, ch, CHG_Z + 0.1))
    wy = W - BAY[2] - WALL
    add.append(box(USB_X - USB_W / 2 + 0.25, wy, -0.1, USB_W - 0.5, USB_SKIN, 4.4 + 0.1))

    return union(add) - union(cut)


# -------------------------------------------------------------------- output
def write_stl(m, name):
    mesh = m.to_mesh()
    v = np.asarray(mesh.vert_properties, dtype=np.float64)[:, :3]
    f = np.asarray(mesh.tri_verts, dtype=np.int64)
    tri = v[f]
    n = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)
    path = os.path.join(OUT, name)
    with open(path, "wb") as fh:
        fh.write(b"elsewhere enclosure".ljust(80, b" "))
        fh.write(struct.pack("<I", len(f)))
        rec = np.zeros(len(f), dtype=[("n", "<f4", 3), ("v", "<f4", (3, 3)), ("a", "<u2")])
        rec["n"], rec["v"] = n, tri
        fh.write(rec.tobytes())
    return path


def on_bed(m):
    b = m.bounding_box()
    return m.translate([-b[0], -b[1], -b[2]])


def report(name, m):
    b = m.bounding_box()
    size = [round(b[i + 3] - b[i], 2) for i in range(3)]
    print(f"{name:24s} status={m.status().name:8s} genus={m.genus():3d} "
          f"volume={m.volume() / 1000:7.2f} cm3  size={size}  tris={m.num_tri()}")


if __name__ == "__main__":
    body, base = make_body(), make_base()
    print(f"overlap between body and base: {(body ^ base).volume():.3f} mm3")
    print(f"separate pieces: body {len(body.decompose())}, base {len(base.decompose())}")
    parts = {
        "elsewhere-body.stl": on_bed(body.rotate([180, 0, 0])),
        "elsewhere-base.stl": on_bed(base),
        "elsewhere-assembly.stl": Manifold.compose([body, base]),
    }
    for name, m in parts.items():
        report(name, m)
        write_stl(m, name)
