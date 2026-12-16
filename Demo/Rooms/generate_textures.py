#!/usr/bin/env python3
"""Generate the space-station textures for the Rooms demo, procedurally, so
they are original and reproducible.

The look is "used future" industrial sci-fi: quilted off-white wall padding
between dark structural ribs, pipe runs and conduit, worn deck grating,
fluorescent ceiling strips, yellow/black hazard markings, stencilled deck
signs, stencilled cargo crates and a green phosphor CRT overlay for the
monitors. Everything is drawn here from shapes and noise; no external art.

Wall and ceiling textures are 256x512: the scene maps one of them onto a
2 x 4 unit tile (planes repeat every 2 units; walls stretch V by 2), so a
corridor wall 4 high shows exactly one panel, top to bottom.

Needs numpy. Run from anywhere; writes under Demo/Resources/station/.
"""

import math
import struct
import zlib
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
RES = HERE.parent / "Resources" / "station"


# ------------------------------------------------------------------ PNG I/O
def write_png(path, img):
    """Write an HxWx3/4 float (0..1) or uint8 array as a PNG."""
    if img.dtype != np.uint8:
        img = (np.clip(img, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)
    h, w, c = img.shape
    colour_type = {3: 2, 4: 6}[c]
    raw = b"".join(b"\x00" + img[y].tobytes() for y in range(h))

    def chunk(kind, data):
        body = kind + data
        return (struct.pack(">I", len(data)) + body
                + struct.pack(">I", zlib.crc32(body)))

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, colour_type,
                                      0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9))
    png += chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png)
    print(f"Wrote {path.relative_to(HERE.parent.parent)} ({w}x{h})")


# ------------------------------------------------------------------- basics
def rgb(hexstr):
    h = hexstr.lstrip("#")
    return np.array([int(h[i:i + 2], 16) / 255.0 for i in (0, 2, 4)],
                    dtype=np.float32)


def canvas(w, h, colour):
    img = np.empty((h, w, 3), dtype=np.float32)
    img[:] = colour
    return img


def noise(w, h, seed, periods=(4, 8, 16, 32, 64)):
    """Periodic value noise in 0..1 that tiles across the image edges."""
    rng = np.random.default_rng(seed)
    out = np.zeros((h, w), dtype=np.float32)
    total = 0.0
    for k, p in enumerate(periods):
        px, py = p, max(1, int(round(p * h / w)))
        grid = rng.random((py, px)).astype(np.float32)
        ys = np.arange(h) / h * py
        xs = np.arange(w) / w * px
        y0 = np.floor(ys).astype(int); x0 = np.floor(xs).astype(int)
        ty = ys - y0; tx = xs - x0
        ty = ty * ty * (3 - 2 * ty); tx = tx * tx * (3 - 2 * tx)
        y1 = (y0 + 1) % py; x1 = (x0 + 1) % px
        y0 %= py; x0 %= px
        a = grid[np.ix_(y0, x0)]; b = grid[np.ix_(y0, x1)]
        c = grid[np.ix_(y1, x0)]; d = grid[np.ix_(y1, x1)]
        tx2 = tx[None, :]; ty2 = ty[:, None]
        layer = (a + (b - a) * tx2) * (1 - ty2) + (c + (d - c) * tx2) * ty2
        amp = 0.55 ** k
        out += amp * layer
        total += amp
    return out / total


def blend(img, colour, alpha):
    """Mix `colour` (rgb or HxWx3) into img by alpha (scalar or HxW)."""
    a = alpha if np.ndim(alpha) == 0 else alpha[..., None]
    img[:] = img * (1 - a) + colour * a


def rect(img, x0, y0, x1, y1, colour, alpha=1.0):
    sub = img[y0:y1, x0:x1]
    sub[:] = sub * (1 - alpha) + np.asarray(colour) * alpha


def bevel(img, x0, y0, x1, y1, light=0.18, dark=0.22, width=2):
    """Raised edge: light top/left, dark bottom/right."""
    img[y0:y0 + width, x0:x1] += light
    img[y0:y1, x0:x0 + width] += light
    img[y1 - width:y1, x0:x1] -= dark
    img[y0:y1, x1 - width:x1] -= dark


def rivet(img, cx, cy, r=3.0, colour=None):
    h, w, _ = img.shape
    ys, xs = np.ogrid[0:h, 0:w]
    d = np.sqrt((xs - cx) ** 2 + (ys - cy) ** 2)
    mask = np.clip(r + 0.5 - d, 0, 1)
    base = colour if colour is not None else img[int(cy) % h, int(cx) % w]
    shade = np.clip(1.0 - ((xs - cx + r * 0.4) ** 2 + (ys - cy + r * 0.4) ** 2)
                    / (r * r * 1.6), 0, 1)
    col = base[None, None, :] * (0.6 + 0.7 * shade[..., None])
    blend(img, col, mask * 0.95)
    # contact shadow below-right
    sh = np.clip(r + 1.5 - np.sqrt((xs - cx - 1) ** 2 + (ys - cy - 1.5) ** 2),
                 0, 1) * (1 - mask)
    img[:] *= (1 - 0.35 * sh)[..., None]


def pipe(img, y0, y1, colour, x0=0, x1=None, vertical=False):
    """A cylinder lit from above: bright band near the top, dark below."""
    h, w, _ = img.shape
    x1 = w if x1 is None else x1
    n = y1 - y0
    t = (np.arange(n) + 0.5) / n                      # 0 top .. 1 bottom
    shade = 0.35 + 0.95 * np.sin(np.pi * t) ** 0.6 - 0.35 * t
    spec = np.exp(-((t - 0.28) / 0.08) ** 2) * 0.45
    band = colour[None, :] * shade[:, None] + spec[:, None]
    if vertical:
        img[x0:x1, y0:y1] = band[None, :, :]
    else:
        img[y0:y1, x0:x1] = band[:, None, :]


def grime(img, seed, strength=0.35, bottom=0.0):
    """Darken with blotchy noise; `bottom` adds a dirt gradient at the
    bottom edge (floor splash)."""
    h, w, _ = img.shape
    n = noise(w, h, seed)
    dirt = np.clip((n - 0.45) * 2.2, 0, 1) * strength
    if bottom:
        g = np.linspace(0, 1, h)[:, None] ** 6 * bottom
        dirt = np.clip(dirt + g, 0, 0.9)
    img[:] *= (1 - dirt)[..., None]
    fine = noise(w, h, seed + 17, periods=(32, 64, 128))
    img[:] *= (0.9 + 0.2 * fine)[..., None]


def streaks(img, seed, count=18, x0=0, x1=None, y0=0, y1=None,
            strength=0.25):
    """Vertical drip stains running down from random points."""
    h, w, _ = img.shape
    x1 = w if x1 is None else x1
    y1 = h if y1 is None else y1
    rng = np.random.default_rng(seed)
    for _ in range(count):
        x = rng.integers(x0, x1)
        top = rng.integers(y0, max(y0 + 1, y1 - 20))
        length = rng.integers(20, max(21, y1 - top))
        width = rng.integers(1, 4)
        fade = np.linspace(1, 0, length) ** 1.5 * strength
        xs = slice(max(0, x - width // 2), min(w, x + width // 2 + 1))
        img[top:top + length, xs] *= (1 - fade[: min(length, h - top), None,
                                              None])


def rust(img, seed, amount=0.35, x0=0, x1=None, y0=0, y1=None):
    """Rust blooms: orange-brown patches with darker pitted centres,
    strongest where noise peaks. `amount` ~ fraction of the area touched."""
    h, w, _ = img.shape
    x1 = w if x1 is None else x1
    y1 = h if y1 is None else y1
    n = noise(w, h, seed, periods=(4, 8, 16, 32, 64))
    fine = noise(w, h, seed + 1, periods=(32, 64, 128))
    t = 1.0 - amount
    a = np.clip((n - t) / max(0.05, 1 - t) * 1.8, 0, 1) * (0.55 + 0.45 * fine)
    mask = np.zeros((h, w), dtype=np.float32)
    mask[y0:y1, x0:x1] = 1.0
    a *= mask
    col = rgb("#6e3a1c")[None, None, :] * (0.7 + 0.6 * fine[..., None])
    blend(img, col, a * 0.85)
    pits = np.clip((fine - 0.72) * 6, 0, 1) * a
    img[:] *= (1 - 0.6 * pits)[..., None]


def stains(img, seed, count=5, strength=0.35):
    """Dried water stains: soft dark blotches with a darker tide-mark rim."""
    h, w, _ = img.shape
    rng = np.random.default_rng(seed)
    ys, xs = np.mgrid[0:h, 0:w]
    wobble = noise(w, h, seed + 1, periods=(8, 16, 32))
    for _ in range(count):
        cx, cy = rng.uniform(0, w), rng.uniform(0, h)
        rx, ry = rng.uniform(14, 46), rng.uniform(10, 40)
        dx = np.minimum(np.abs(xs - cx), w - np.abs(xs - cx)) / rx
        dy = np.minimum(np.abs(ys - cy), h - np.abs(ys - cy)) / ry
        # ragged outline: the radius wanders with noise
        d = np.sqrt(dx * dx + dy * dy) * (0.7 + 0.6 * wobble)
        inside = np.clip(1 - d, 0, 1) ** 0.7 * 0.45
        rim = np.exp(-((d - 1.0) / 0.22) ** 2) * 0.45 * (0.4 + 0.6 * wobble)
        img[:] *= (1 - strength * np.clip(inside + rim, 0, 1))[..., None]


def scorch(img, cx, cy, radius, seed, strength=0.85):
    """Burn mark: black core fading out through brown, ragged edge."""
    h, w, _ = img.shape
    ys, xs = np.mgrid[0:h, 0:w]
    n = noise(w, h, seed, periods=(8, 16, 32))
    d = np.sqrt((xs - cx) ** 2 + ((ys - cy) * 0.8) ** 2) / radius
    d = d * (0.75 + 0.5 * n)
    a = np.clip(1.2 - d, 0, 1) ** 1.5 * strength
    blend(img, rgb("#2a1a10"), np.clip(a * 1.4, 0, 1) * 0.6)
    img[:] *= (1 - a)[..., None]


def weather(img, seed, rust_amount=0.22, stain_count=4):
    """The common used-and-abused pass for structural surfaces."""
    rust(img, seed + 500, rust_amount)
    stains(img, seed + 600, stain_count)
    grime(img, seed + 700, strength=0.25)


def hazard(img, x0, y0, x1, y1, period=28, seed=0, worn=0.35):
    """Yellow/black diagonal stripes, worn."""
    h, w, _ = img.shape
    ys, xs = np.mgrid[y0:y1, x0:x1]
    stripe = ((xs + ys) // (period // 2)) % 2 == 0
    yellow, black = rgb("#d9a514"), rgb("#1b1a17")
    area = np.where(stripe[..., None], yellow, black).astype(np.float32)
    wear = noise(w, h, seed + 5, periods=(16, 32, 64))[y0:y1, x0:x1]
    scuff = np.clip((wear - (1 - worn)) * 4, 0, 1)
    area = area * (1 - scuff[..., None]) + rgb("#55524a") * scuff[..., None]
    img[y0:y1, x0:x1] = area


# 5x7 stencil font for signs and crate markings.
FONT = {
    "A": ["01110", "10001", "10001", "11111", "10001", "10001", "10001"],
    "B": ["11110", "10001", "10001", "11110", "10001", "10001", "11110"],
    "C": ["01111", "10000", "10000", "10000", "10000", "10000", "01111"],
    "D": ["11110", "10001", "10001", "10001", "10001", "10001", "11110"],
    "E": ["11111", "10000", "10000", "11110", "10000", "10000", "11111"],
    "F": ["11111", "10000", "10000", "11110", "10000", "10000", "10000"],
    "G": ["01111", "10000", "10000", "10011", "10001", "10001", "01111"],
    "H": ["10001", "10001", "10001", "11111", "10001", "10001", "10001"],
    "I": ["11111", "00100", "00100", "00100", "00100", "00100", "11111"],
    "K": ["10001", "10010", "10100", "11000", "10100", "10010", "10001"],
    "L": ["10000", "10000", "10000", "10000", "10000", "10000", "11111"],
    "M": ["10001", "11011", "10101", "10101", "10001", "10001", "10001"],
    "N": ["10001", "11001", "10101", "10011", "10001", "10001", "10001"],
    "O": ["01110", "10001", "10001", "10001", "10001", "10001", "01110"],
    "P": ["11110", "10001", "10001", "11110", "10000", "10000", "10000"],
    "R": ["11110", "10001", "10001", "11110", "10100", "10010", "10001"],
    "S": ["01111", "10000", "10000", "01110", "00001", "00001", "11110"],
    "T": ["11111", "00100", "00100", "00100", "00100", "00100", "00100"],
    "U": ["10001", "10001", "10001", "10001", "10001", "10001", "01110"],
    "V": ["10001", "10001", "10001", "10001", "10001", "01010", "00100"],
    "W": ["10001", "10001", "10001", "10101", "10101", "11011", "10001"],
    "X": ["10001", "10001", "01010", "00100", "01010", "10001", "10001"],
    "Y": ["10001", "10001", "01010", "00100", "00100", "00100", "00100"],
    "Z": ["11111", "00001", "00010", "00100", "01000", "10000", "11111"],
    "0": ["01110", "10001", "10011", "10101", "11001", "10001", "01110"],
    "1": ["00100", "01100", "00100", "00100", "00100", "00100", "01110"],
    "2": ["01110", "10001", "00001", "00110", "01000", "10000", "11111"],
    "3": ["11110", "00001", "00001", "01110", "00001", "00001", "11110"],
    "4": ["00010", "00110", "01010", "10010", "11111", "00010", "00010"],
    "5": ["11111", "10000", "11110", "00001", "00001", "10001", "01110"],
    "6": ["01110", "10000", "10000", "11110", "10001", "10001", "01110"],
    "7": ["11111", "00001", "00010", "00100", "01000", "01000", "01000"],
    "8": ["01110", "10001", "10001", "01110", "10001", "10001", "01110"],
    "9": ["01110", "10001", "10001", "01111", "00001", "00001", "01110"],
    "-": ["00000", "00000", "00000", "11111", "00000", "00000", "00000"],
    "!": ["00100", "00100", "00100", "00100", "00100", "00000", "00100"],
    ">": ["10000", "01000", "00100", "00010", "00100", "01000", "10000"],
    "<": ["00001", "00010", "00100", "01000", "00100", "00010", "00001"],
    " ": ["00000"] * 7,
}


def text_width(s, scale):
    return len(s) * 6 * scale - scale


def stencil(img, s, x, y, scale, colour, seed=0, alpha=0.92):
    """Draw `s` with its top-left at (x, y); each font pixel is a
    scale x scale block with a 1 px stencil gap, slightly worn."""
    h, w, _ = img.shape
    wear = noise(w, h, seed + 99, periods=(16, 32, 64))
    for i, ch in enumerate(s.upper()):
        glyph = FONT.get(ch, FONT[" "])
        for gy, row in enumerate(glyph):
            for gx, bit in enumerate(row):
                if bit != "1":
                    continue
                bx = x + (i * 6 + gx) * scale
                by = y + gy * scale
                g = max(1, scale // 6)
                x0, y0 = bx, by
                x1, y1 = bx + scale - (g if gy % 3 == 2 else 0), by + scale
                x0c, x1c = max(0, x0), min(w, x1)
                y0c, y1c = max(0, y0), min(h, y1)
                if x0c >= x1c or y0c >= y1c:
                    continue
                a = alpha * np.clip(1.4 - wear[y0c:y1c, x0c:x1c] * 1.1,
                                    0, 1)
                blend(img[y0c:y1c, x0c:x1c], colour, a)


def fit_scale(s, scale, width):
    """Largest scale <= `scale` at which `s` fits in `width` pixels."""
    while scale > 1 and text_width(s, scale) > width:
        scale -= 1
    return scale


def stencil_centred(img, s, cy, scale, colour, seed=0, cx=None):
    h, w, _ = img.shape
    scale = fit_scale(s, scale, w - 28)
    cx = w // 2 if cx is None else cx
    stencil(img, s, cx - text_width(s, scale) // 2, cy - 7 * scale // 2,
            scale, colour, seed)


# ------------------------------------------------------------------ walls
W, H = 256, 512
RIB = 14                      # dark structural rib at each tile edge


def ribs(img, colour):
    """The vertical structural rib split across both edges, so tiles join
    into a full rib every 2 units."""
    half = RIB // 2
    for x0, x1 in ((0, half), (W - half, W)):
        img[:, x0:x1] = colour
    img[:, half - 2:half] += 0.12
    img[:, W - half:W - half + 2] -= 0.12
    img[:, 0:2] -= 0.08
    img[:, W - 2:W] += 0.06
    for y in range(24, H, 64):
        rivet(img, half / 2, y, 2.2)
        rivet(img, W - half / 2, y + 32, 2.2)


def conduit_band(img, y0, y1, seed):
    """Top band: dark recess with a bundle of pipes."""
    img[y0:y1] = rgb("#23272a")
    pipe(img, y0 + 6, y0 + 24, rgb("#6d746f"))
    pipe(img, y0 + 28, y0 + 40, rgb("#7a5034"))       # rusty line
    pipe(img, y0 + 44, y1 - 6, rgb("#4d5a52"))
    # pipe clamps
    for x in (40, 168):
        img[y0 + 2:y1 - 2, x:x + 8] = rgb("#2e3133")
        bevel(img, x, y0 + 2, x + 8, y1 - 2, 0.1, 0.1, 1)
    img[y1 - 3:y1] -= 0.15


def kick_plate(img, y0, y1, seed, colour="#3d4144"):
    img[y0:y1] = rgb(colour)
    bevel(img, RIB // 2, y0, W - RIB // 2, y1, 0.14, 0.2, 2)
    for x in range(24, W - 16, 40):
        rivet(img, x, y0 + 9, 2.6)
        rivet(img, x, y1 - 9, 2.6)
    # vent slots
    for i in range(6):
        sx = 70 + i * 20
        img[y0 + 30:y1 - 26, sx:sx + 10] = rgb("#121416")
        img[y0 + 30:y0 + 32, sx:sx + 10] -= 0.05
        img[y1 - 28:y1 - 26, sx:sx + 10] += 0.12


def quilted(img, y0, y1, cols, rows, base, seed):
    """Pillowed padding cells: soft, bright centres, dark stitched seams."""
    x0, x1 = RIB // 2 + 4, W - RIB // 2 - 4
    img[y0:y1, x0:x1] = rgb("#5f5b52")
    cw = (x1 - x0) / cols
    ch = (y1 - y0) / rows
    n = noise(W, H, seed, periods=(8, 16, 32))
    for r in range(rows):
        for c in range(cols):
            cx0 = int(x0 + c * cw) + 2; cx1 = int(x0 + (c + 1) * cw) - 2
            cy0 = int(y0 + r * ch) + 2; cy1 = int(y0 + (r + 1) * ch) - 2
            ys, xs = np.mgrid[cy0:cy1, cx0:cx1]
            u = (xs - cx0) / max(1, cx1 - cx0 - 1) * 2 - 1
            v = (ys - cy0) / max(1, cy1 - cy0 - 1) * 2 - 1
            puff = (1 - np.abs(u) ** 4) * (1 - np.abs(v) ** 4)
            light = 0.55 + 0.45 * puff - 0.12 * v - 0.06 * u
            col = base[None, None, :] * light[..., None]
            col *= (0.88 + 0.24 * n[cy0:cy1, cx0:cx1])[..., None]
            img[cy0:cy1, cx0:cx1] = col
            # button tuft in the middle
            rivet(img, (cx0 + cx1) / 2, (cy0 + cy1) / 2, 2.0,
                  base * 0.45)


def wall_padded():
    img = canvas(W, H, rgb("#3a3e40"))
    conduit_band(img, 0, 70, 1)
    quilted(img, 70, 396, 2, 5, rgb("#c9c3b1"), 2)
    kick_plate(img, 396, H, 3)
    ribs(img, rgb("#2b2f31"))
    streaks(img, 4, count=26, x0=RIB, x1=W - RIB, y0=80, y1=390,
            strength=0.28)
    grime(img, 5, strength=0.42, bottom=0.6)
    weather(img, 6, rust_amount=0.12)
    rust(img, 7, 0.45, y0=396)                     # kick plate rusts most
    return img


def wall_pipes():
    img = canvas(W, H, rgb("#4a5048"))
    # ribbed metal sheet
    for x in range(RIB // 2, W - RIB // 2, 16):
        img[:, x:x + 2] += 0.07
        img[:, x + 13:x + 15] -= 0.08
    conduit_band(img, 0, 60, 11)
    # big horizontal pipe bundle mid-height
    img[170:300] = rgb("#1f2224")
    pipe(img, 176, 214, rgb("#868b86"))
    pipe(img, 218, 246, rgb("#3f6a4a"))
    pipe(img, 250, 266, rgb("#8a6a2a"))
    pipe(img, 270, 294, rgb("#6b706c"))
    for x in (60, 190):
        img[168:302, x:x + 10] = rgb("#2b2e30")
        bevel(img, x, 168, x + 10, 302, 0.12, 0.12, 2)
    # coloured flow bands with arrows on the green line
    img[218:246, 110:150] = rgb("#b8b19a")
    stencil(img, ">>", 116, 225, 2, rgb("#1b1b1b"), seed=12)
    # vent grille
    gx0, gy0, gx1, gy1 = 60, 330, 196, 392
    img[gy0:gy1, gx0:gx1] = rgb("#1a1c1d")
    for y in range(gy0 + 4, gy1 - 4, 7):
        img[y:y + 3, gx0 + 4:gx1 - 4] = rgb("#5a5f5c")
        img[y:y + 1, gx0 + 4:gx1 - 4] += 0.1
    bevel(img, gx0, gy0, gx1, gy1, 0.15, 0.2, 3)
    for (x, y) in ((gx0 + 6, gy0 + 6), (gx1 - 6, gy0 + 6),
                   (gx0 + 6, gy1 - 6), (gx1 - 6, gy1 - 6)):
        rivet(img, x, y, 2.4)
    kick_plate(img, 412, H, 13, colour="#34383a")
    ribs(img, rgb("#262a2c"))
    streaks(img, 14, count=30, x0=RIB, x1=W - RIB, y0=300, y1=410,
            strength=0.32)
    grime(img, 15, strength=0.45, bottom=0.6)
    weather(img, 16, rust_amount=0.3, stain_count=6)
    return img


def wall_damaged():
    """Padded wall torn open: a hole into the wall cavity with cables and a
    broken pipe, scorch marks and leaking stains around it."""
    img = wall_padded()
    ys, xs = np.mgrid[0:H, 0:W]
    n = noise(W, H, 201, periods=(8, 16, 32))
    cx, cy = 132, 250
    d = np.sqrt(((xs - cx) / 78.0) ** 2 + ((ys - cy) / 120.0) ** 2)
    d = d * (0.8 + 0.4 * n)
    hole = d < 1.0
    edge = (d >= 1.0) & (d < 1.12)
    img[hole] = rgb("#0a0b0b")
    img[edge] = rgb("#8c8572") * 0.7                 # torn padding lip
    # cables hanging through the hole
    rng = np.random.default_rng(202)
    for k in range(7):
        x = cx + rng.uniform(-55, 55)
        colour = rgb(rng.choice(["#262626", "#6b1f17", "#2f4a2c",
                                 "#7a6a1c", "#1d2a44"]))
        sway = rng.uniform(-18, 18)
        for y in range(int(cy - 120), int(cy + 140)):
            t = (y - (cy - 120)) / 260.0
            xx = int(x + sway * t * t)
            for dx in range(-2, 3):
                if 0 <= xx + dx < W and hole[y, xx + dx] | (y > cy):
                    shade = 0.6 + 0.5 * (1 - abs(dx) / 2.5)
                    img[y, xx + dx] = colour * shade
    # broken pipe stub across the cavity
    pipe(img, cy - 30, cy - 12, rgb("#5c6058"), x0=cx - 70, x1=cx + 10)
    scorch(img, cx, cy - 20, 140, 203)
    streaks(img, 204, count=30, x0=cx - 70, x1=cx + 70, y0=cy, y1=H - 20,
            strength=0.5)
    rust(img, 205, 0.4)
    return img


def wall_hazard():
    img = wall_padded()
    hazard(img, RIB // 2, 396, W - RIB // 2, 430, period=30, seed=21)
    img[396:398] -= 0.2
    img[428:430] -= 0.2
    # an amber warning lamp housing on the conduit band
    cx, cy = W // 2, 40
    ys, xs = np.mgrid[0:H, 0:W]
    d = np.sqrt((xs - cx) ** 2 + ((ys - cy) * 1.2) ** 2)
    glow = np.clip(1 - d / 60, 0, 1) ** 2
    img += glow[..., None] * rgb("#ff9a2a") * 0.6
    lamp = d < 14
    img[lamp] = rgb("#ffbf5a")
    img[(d >= 14) & (d < 18)] = rgb("#202224")
    return img


# ----------------------------------------------------------------- floors
def floor_grate():
    S = 256
    img = canvas(S, S, rgb("#0d0e0f"))
    n = noise(S, S, 31, periods=(8, 16, 32))
    # main frame border (tile edges join into a plate seam)
    plate = np.zeros((S, S), dtype=bool)
    plate[:10, :] = plate[-10:, :] = plate[:, :10] = plate[:, -10:] = True
    img[plate] = rgb("#46494b")
    # bars of the grating
    bar = rgb("#5d6163")
    for i in range(10, S - 10, 18):
        img[10:S - 10, i:i + 6] = bar
        img[10:S - 10, i:i + 2] += 0.12
        img[10:S - 10, i + 5:i + 6] -= 0.1
    for j in range(10, S - 10, 36):
        img[j:j + 4, 10:S - 10] = bar * 0.8
    # worn, polished walking line down the middle
    ys, xs = np.mgrid[0:S, 0:S]
    worn = np.exp(-((xs - S / 2) / 70.0) ** 2) * (0.6 + 0.4 * n)
    lit = img.sum(-1) > 0.4
    img[lit] += (worn[lit] * 0.18)[:, None]
    for (x, y) in ((5, 5), (S - 5, 5), (5, S - 5), (S - 5, S - 5),
                   (S // 2, 5), (S // 2, S - 5), (5, S // 2),
                   (S - 5, S // 2)):
        rivet(img, x, y, 2.6)
    grime(img, 32, strength=0.45)
    weather(img, 33, rust_amount=0.3, stain_count=6)
    return img


def floor_plate():
    """Diamond tread plate for the cargo hold."""
    S = 256
    img = canvas(S, S, rgb("#4c4f4f"))
    ys, xs = np.mgrid[0:S, 0:S]
    for k in (1, -1):
        u = (xs + k * ys) % 32
        v = (xs - k * ys) % 32
        lug = (np.abs(u - 16) < 9) & (np.abs(v - 16) < 2.5)
        img[lug] += 0.16
        img[lug & (np.abs(v - 16) > 1.2)] -= 0.08
    img[:4, :] -= 0.18; img[:, :4] -= 0.18
    img[-2:, :] += 0.08; img[:, -2:] += 0.08
    grime(img, 41, strength=0.5)
    streaks(img, 42, count=10, strength=0.25)
    weather(img, 43, rust_amount=0.35, stain_count=7)
    return img


# ---------------------------------------------------------------- ceilings
def ceiling(light=True, glow=True):
    img = canvas(W, H, rgb("#2b2e30"))
    # cross beams
    for y in (0, H // 2):
        img[y:y + 18] = rgb("#1d2022")
        img[y + 16:y + 18] -= 0.08
        img[y:y + 2] += 0.08
    # side pipe runs (along the length of the tile)
    pipe(img, 16, 34, rgb("#6b706c"), vertical=True)
    pipe(img, W - 34, W - 16, rgb("#7b5a3a"), vertical=True)
    if light:
        x0, x1 = 84, W - 84
        img[30:H - 30, x0:x1] = rgb("#e9f3df")
        if glow:
            ys, xs = np.mgrid[0:H, 0:W]
            dx = np.maximum(0, np.maximum(x0 - xs, xs - x1))
            dy = np.maximum(0, np.maximum(30 - ys, ys - (H - 30)))
            halo = np.exp(-(dx ** 2 + dy ** 2) / (2 * 26.0 ** 2))
            img += halo[..., None] * rgb("#cfe6c4") * 0.55
        # diffuser grille
        for y in range(36, H - 30, 22):
            img[y:y + 3, x0:x1] = rgb("#9aa69a")
        img[30:H - 30, x0:x0 + 3] = rgb("#3a3d3a")
        img[30:H - 30, x1 - 3:x1] = rgb("#3a3d3a")
    else:
        # access hatch with a hazard edge
        img[150:362, 70:186] = rgb("#363a3c")
        bevel(img, 70, 150, 186, 362, 0.12, 0.18, 3)
        for (x, y) in ((78, 158), (178, 158), (78, 354), (178, 354)):
            rivet(img, x, y, 2.6)
        stencil_centred(img, "C-2", 256, 5, rgb("#c9b56a"), seed=52)
    grime(img, 53 if light else 54, strength=0.4)
    weather(img, 55 if light else 56, rust_amount=0.25)
    return img


def ceiling_dead():
    """A light strip that has failed: dark, cracked diffuser with a panel
    hanging open and soot above it."""
    img = ceiling(light=True, glow=False)
    x0, x1 = 84, W - 84
    img[30:H - 30, x0:x1] = rgb("#3b4038")
    for y in range(36, H - 30, 22):
        img[y:y + 3, x0:x1] = rgb("#22261f")
    ys, xs = np.mgrid[0:H, 0:W]
    rng = np.random.default_rng(57)
    for _ in range(14):                              # cracks
        x, y = rng.uniform(x0, x1), rng.uniform(40, H - 40)
        ang = rng.uniform(0, np.pi)
        for k in range(rng.integers(20, 70)):
            xx = int(x + k * np.cos(ang)); yy = int(y + k * np.sin(ang))
            if x0 <= xx < x1 and 30 <= yy < H - 30:
                img[yy, xx] = rgb("#8d9688")
            ang += rng.normal(0, 0.15)
    img[180:300, x0:x1] = rgb("#0b0c0b")             # missing panel: a hole
    scorch(img, W / 2, 240, 90, 58, strength=0.7)
    grime(img, 59, strength=0.3)
    return img


# ---------------------------------------------------------------- crates
def crate_face(base, label, code, seed, stripes=False):
    S = 256
    img = canvas(S, S, rgb(base))
    n = noise(S, S, seed, periods=(8, 16, 32))
    img *= (0.85 + 0.3 * n)[..., None]
    # reinforced frame
    t = 22
    frame = rgb(base) * 0.62
    for (x0, y0, x1, y1) in ((0, 0, S, t), (0, S - t, S, S),
                             (0, 0, t, S), (S - t, 0, S, S)):
        img[y0:y1, x0:x1] = frame
    bevel(img, 0, 0, S, S, 0.16, 0.22, 3)
    bevel(img, t, t, S - t, S - t, -0.12, -0.08, 3)
    for (x, y) in ((11, 11), (S - 11, 11), (11, S - 11), (S - 11, S - 11)):
        img[y - 9:y + 9, x - 9:x + 9] = rgb("#3b3d3d")
        rivet(img, x, y, 3.2, rgb("#7d8080"))
    if stripes:
        hazard(img, t, t, S - t, t + 26, period=26, seed=seed)
        hazard(img, t, S - t - 26, S - t, S - t, period=26, seed=seed + 1)
    stencil_centred(img, label, 104 if stripes else 96, 6,
                    rgb("#e6dfc8") if not stripes else rgb("#1b1a17"),
                    seed=seed)
    stencil_centred(img, code, 178 if stripes else 170, 3,
                    rgb("#e6dfc8") if not stripes else rgb("#1b1a17"),
                    seed=seed + 3)
    grime(img, seed + 7, strength=0.3)
    streaks(img, seed + 8, count=8, y0=t, y1=S - t, strength=0.2)
    return img


def warning_triangle(img, cx, cy, size, seed):
    h, w, _ = img.shape
    ys, xs = np.mgrid[0:h, 0:w]
    rel_y = (ys - (cy - size * 0.55)) / size
    inside = (rel_y >= 0) & (rel_y <= 1.0) & \
             (np.abs(xs - cx) <= rel_y * size * 0.58)
    inner = (rel_y >= 0.16) & (rel_y <= 0.9) & \
            (np.abs(xs - cx) <= (rel_y - 0.16) * size * 0.58 - 2)
    img[inside] = rgb("#1b1a17")
    img[inner] = rgb("#e0a419")
    stencil(img, "!", int(cx - 5 * size / 70 * 2.5),
            int(cy - size * 0.1), max(2, int(size / 14)),
            rgb("#1b1a17"), seed=seed)


def crate_hazard():
    img = crate_face("#c26a1d", "", "HZ-7731", 61, stripes=True)
    warning_triangle(img, 128, 118, 84, 62)
    return img


# ------------------------------------------------------------ signs & misc
def sign(text, sub, colour="#d9c99a", bg="#232628", w=256, h=128, seed=0,
         stripes=False):
    img = canvas(w, h, rgb(bg))
    bevel(img, 0, 0, w, h, 0.12, 0.2, 3)
    if stripes:
        hazard(img, 6, 6, w - 6, 18, period=20, seed=seed)
        hazard(img, 6, h - 18, w - 6, h - 6, period=20, seed=seed + 1)
    scale = 8 if len(text) <= 4 else (6 if len(text) <= 7 else 4)
    stencil_centred(img, text, h // 2 - (10 if sub else 0), scale,
                    rgb(colour), seed=seed)
    if sub:
        stencil_centred(img, sub, h // 2 + 30, 3, rgb(colour), seed=seed + 2)
    for (x, y) in ((10, 10), (w - 10, 10), (10, h - 10), (w - 10, h - 10)):
        rivet(img, x, y, 2.6)
    grime(img, seed + 4, strength=0.25)
    return img


def metal_dark():
    S = 256
    img = canvas(S, S, rgb("#34383a"))
    rng = np.random.default_rng(71)
    for _ in range(140):                                # scratches
        x, y = rng.integers(0, S, 2)
        L = rng.integers(8, 40)
        ang = rng.normal(0.0, 0.25)
        for k in range(L):
            xx = int(x + k * math.cos(ang)) % S
            yy = int(y + k * math.sin(ang)) % S
            img[yy, xx] += 0.07
    grime(img, 72, strength=0.3)
    return img


def bezel():
    S = 256
    img = canvas(S, S, rgb("#b8b09a"))
    n = noise(S, S, 81, periods=(16, 32, 64))
    img *= (0.9 + 0.15 * n)[..., None]
    for y in range(20, S, 12):                          # vent slots
        img[y:y + 4, 18:60] = rgb("#3a3832")
        img[y:y + 4, S - 60:S - 18] = rgb("#3a3832")
    grime(img, 82, strength=0.25)
    return img


def crt_overlay(w=512, h=320):
    """RGBA: green phosphor tint, scanlines, dark rounded corners, a
    little glare. The portal shader mixes it over the camera picture by
    alpha x the portal's overlay opacity."""
    ys, xs = np.mgrid[0:h, 0:w].astype(np.float32)
    u = xs / (w - 1) * 2 - 1
    v = ys / (h - 1) * 2 - 1
    out = np.zeros((h, w, 4), dtype=np.float32)
    out[..., :3] = rgb("#0c2a12")
    alpha = np.full((h, w), 0.32, dtype=np.float32)    # green wash
    alpha += 0.28 * (np.sin(ys * math.pi / 2.0) ** 8)  # scanlines
    corner = np.clip((u ** 8 + v ** 8) * 1.6 - 0.6, 0, 1)    # rounded rect
    alpha = np.clip(alpha + corner * 1.4, 0, 1)
    out[..., :3] *= (1 - corner)[..., None]
    glare = np.exp(-(((u + 0.45) / 0.35) ** 2 + ((v + 0.55) / 0.22) ** 2))
    out[..., :3] += glare[..., None] * 0.9
    alpha = np.clip(alpha * (1 - 0.6 * glare) + glare * 0.25, 0, 1)
    noise_ = noise(w, h, 91, periods=(64, 128))
    alpha = np.clip(alpha + (noise_ - 0.5) * 0.08, 0, 1)
    out[..., 3] = alpha
    return out


def build():
    tex = RES / "textures"
    write_png(tex / "wall_padded.png", wall_padded())
    write_png(tex / "wall_pipes.png", wall_pipes())
    write_png(tex / "wall_hazard.png", wall_hazard())
    # A damaged wall shows its texture once across the whole 4-unit wall
    # (one torn panel beside an intact one), so the hole doesn't repeat.
    write_png(tex / "wall_damaged.png",
              np.concatenate([wall_damaged(), wall_padded()], axis=1))
    write_png(tex / "ceiling_dead.png", ceiling_dead())
    write_png(tex / "floor_grate.png", floor_grate())
    write_png(tex / "floor_plate.png", floor_plate())
    write_png(tex / "ceiling_light.png", ceiling(light=True))
    write_png(tex / "ceiling_hatch.png", ceiling(light=False))
    write_png(tex / "crate_olive.png",
              crate_face("#4f5a3a", "MT-4", "WEYLAND-YUTANI", 101))
    write_png(tex / "crate_steel.png",
              crate_face("#6a7175", "C-22", "COOLANT", 111))
    write_png(tex / "crate_hazard.png", crate_hazard())
    write_png(tex / "metal_dark.png", metal_dark())
    write_png(tex / "hazard_stripes.png",
              (lambda im: (hazard(im, 0, 0, 256, 256, period=32, seed=121),
                           grime(im, 122, strength=0.25), im)[-1])(
                  canvas(256, 256, rgb("#000000"))))
    write_png(tex / "bezel.png", bezel())
    write_png(tex / "sign_airlock_1.png",
              sign("AIRLOCK 1", "TO AIRLOCK 2", seed=131, stripes=True))
    write_png(tex / "sign_airlock_2.png",
              sign("AIRLOCK 2", "TO AIRLOCK 1", seed=133, stripes=True))
    write_png(tex / "sign_cargo.png",
              sign("CARGO", "HOLD C", seed=135))
    write_png(tex / "sign_deck.png",
              sign("DECK C", "USCSS NOSTROMO", seed=137))
    write_png(tex / "sign_wash.png",
              sign("WASH", "CREW ONLY", seed=139))
    write_png(tex / "sign_mother.png",
              sign("MU-TH-UR", "INTERFACE 2037", colour="#7dff8a",
                   seed=141))
    write_png(RES / "overlays" / "crt.png", crt_overlay())


if __name__ == "__main__":
    build()
