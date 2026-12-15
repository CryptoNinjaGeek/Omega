#!/usr/bin/env python3
"""Generate the Castle demo's portal overlay images (and a monitor bezel
texture) procedurally, so they are original and reproducible:

  castle/overlays/cracked_glass.png  impact point with radial and ring cracks
  castle/overlays/dirty_glass.png    grime, smudges and drip streaks
  castle/textures/monitor_bezel.png  dark brushed plastic for the screen frame

Overlays are RGBA: the portal shader mixes their colour over the portal
picture by alpha * the portal's "opacity". Needs numpy. Run from anywhere;
writes under Demo/Resources/castle/.
"""

import struct
import zlib
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
RES = HERE.parent / "Resources" / "castle"


# ------------------------------------------------------------------ PNG I/O
def write_png(path, rgba):
    """Write an HxWx4 (or HxWx3) uint8 array as a PNG, no extra libraries."""
    h, w, c = rgba.shape
    colour_type = {3: 2, 4: 6}[c]
    raw = b"".join(b"\x00" + rgba[y].tobytes() for y in range(h))

    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body))

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, colour_type, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9))
    png += chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png)
    print(f"Wrote {path} ({w}x{h})")


# ------------------------------------------------------------------ drawing
def draw_segment(alpha, p0, p1, width, strength):
    """Max-blend an anti-aliased line of `width` px into the float `alpha`."""
    h, w = alpha.shape
    pad = width + 2
    x0 = int(max(0, min(p0[0], p1[0]) - pad)); x1 = int(min(w, max(p0[0], p1[0]) + pad + 1))
    y0 = int(max(0, min(p0[1], p1[1]) - pad)); y1 = int(min(h, max(p0[1], p1[1]) + pad + 1))
    if x0 >= x1 or y0 >= y1:
        return
    ys, xs = np.mgrid[y0:y1, x0:x1].astype(np.float32) + 0.5
    a = np.asarray(p0, np.float32); b = np.asarray(p1, np.float32)
    ab = b - a
    t = ((xs - a[0]) * ab[0] + (ys - a[1]) * ab[1]) / max(float(ab @ ab), 1e-6)
    t = np.clip(t, 0.0, 1.0)
    d = np.hypot(xs - (a[0] + t * ab[0]), ys - (a[1] + t * ab[1]))
    cover = np.clip(width * 0.5 + 0.5 - d, 0.0, 1.0) * strength
    np.maximum(alpha[y0:y1, x0:x1], cover, out=alpha[y0:y1, x0:x1])


def jagged_path(rng, start, angle, length, step, wobble):
    """A crack: a random walk that mostly keeps its heading."""
    pts = [np.asarray(start, np.float32)]
    travelled = 0.0
    while travelled < length:
        angle += rng.normal(0.0, wobble)
        seg = step * rng.uniform(0.6, 1.4)
        pts.append(pts[-1] + seg * np.array([np.cos(angle), np.sin(angle)], np.float32))
        travelled += seg
    return pts


def value_noise(rng, h, w, cell):
    """Smooth random field in [0,1]: bicubic-ish upsampling of a coarse grid."""
    gh, gw = h // cell + 2, w // cell + 2
    grid = rng.random((gh, gw)).astype(np.float32)
    ys = np.arange(h, dtype=np.float32) / cell
    xs = np.arange(w, dtype=np.float32) / cell
    y0 = ys.astype(int); x0 = xs.astype(int)
    fy = ys - y0; fx = xs - x0
    fy = fy * fy * (3 - 2 * fy); fx = fx * fx * (3 - 2 * fx)
    g00 = grid[y0][:, x0]; g01 = grid[y0][:, x0 + 1]
    g10 = grid[y0 + 1][:, x0]; g11 = grid[y0 + 1][:, x0 + 1]
    top = g00 + (g01 - g00) * fx
    bot = g10 + (g11 - g10) * fx
    return top + (bot - top) * fy[:, None]


def fbm(rng, h, w, cells):
    out = np.zeros((h, w), np.float32); total = 0.0
    for i, cell in enumerate(cells):
        amp = 0.5 ** i
        out += amp * value_noise(rng, h, w, cell); total += amp
    return out / total


# ------------------------------------------------------------------- images
def cracked_glass():
    """Impact crater with radial cracks and a spider-web of ring cracks.
    1024x640 to match the demo's 3.2 x 2.0 monitor."""
    rng = np.random.default_rng(1337)
    h, w = 640, 1024
    alpha = np.zeros((h, w), np.float32)
    impact = np.array([w * 0.66, h * 0.38], np.float32)

    rays = []
    n_rays = 14
    for i in range(n_rays):
        angle = 2 * np.pi * i / n_rays + rng.uniform(-0.18, 0.18)
        length = rng.uniform(0.35, 0.95) * w
        path = jagged_path(rng, impact, angle, length, step=18, wobble=0.12)
        rays.append(path)
        for k in range(len(path) - 1):
            fade = 1.0 - 0.55 * k / len(path)
            draw_segment(alpha, path[k], path[k + 1], 2.2 * fade + 0.6, 0.95 * fade)
            # Occasional short side branch.
            if k > 2 and rng.random() < 0.12:
                br = jagged_path(rng, path[k], angle + rng.choice([-1, 1]) * rng.uniform(0.5, 1.1),
                                 rng.uniform(30, 120), step=12, wobble=0.2)
                for j in range(len(br) - 1):
                    draw_segment(alpha, br[j], br[j + 1], 1.2, 0.7 * fade)

    # Ring cracks join neighbouring rays at a few radii (the "spider web").
    for ring_r in (40, 85, 150, 240):
        for i in range(n_rays):
            if rng.random() < 0.25:
                continue
            a, b = rays[i], rays[(i + 1) % n_rays]
            ia = min(len(a) - 1, int(ring_r / 18 * rng.uniform(0.85, 1.15)))
            ib = min(len(b) - 1, int(ring_r / 18 * rng.uniform(0.85, 1.15)))
            mid = (a[ia] + b[ib]) / 2 + rng.normal(0, 6, 2).astype(np.float32)
            strength = 0.85 - ring_r / 400
            draw_segment(alpha, a[ia], mid, 1.4, strength)
            draw_segment(alpha, mid, b[ib], 1.4, strength)

    # Crushed, frosted glass right at the impact.
    ys, xs = np.mgrid[0:h, 0:w].astype(np.float32)
    dist = np.hypot(xs - impact[0], ys - impact[1])
    frost = np.clip(1.0 - dist / 34.0, 0.0, 1.0) ** 0.7
    frost *= 0.55 + 0.45 * fbm(rng, h, w, (6, 3))
    alpha = np.maximum(alpha, frost * 0.9)

    rgba = np.zeros((h, w, 4), np.uint8)
    rgba[..., 0] = 236; rgba[..., 1] = 242; rgba[..., 2] = 250
    rgba[..., 3] = np.clip(alpha * 255, 0, 255).astype(np.uint8)
    write_png(RES / "overlays" / "cracked_glass.png", rgba)


def dirty_glass():
    """Patchy grime, a few round smudges and drip streaks from the top."""
    rng = np.random.default_rng(4242)
    h = w = 768
    grime = fbm(rng, h, w, (192, 96, 48, 24, 12))
    alpha = np.clip((grime - 0.45) * 1.6, 0.0, 1.0) * 0.55

    ys, xs = np.mgrid[0:h, 0:w].astype(np.float32)
    # Grime builds up toward the frame.
    edge = np.minimum(np.minimum(xs, w - 1 - xs), np.minimum(ys, h - 1 - ys)) / (0.18 * w)
    alpha = np.maximum(alpha, np.clip(1.0 - edge, 0.0, 1.0) ** 2 * (0.35 + 0.4 * grime))

    fine = fbm(rng, h, w, (6, 3))
    for _ in range(11):  # greasy smears: soft, elongated, broken up by fine noise
        cx, cy = rng.uniform(0.1, 0.9) * w, rng.uniform(0.1, 0.9) * h
        r = rng.uniform(25, 80)
        ang = rng.uniform(0, np.pi)
        u = (xs - cx) * np.cos(ang) + (ys - cy) * np.sin(ang)
        v = -(xs - cx) * np.sin(ang) + (ys - cy) * np.cos(ang)
        blob = np.exp(-(u / (r * rng.uniform(1.2, 2.2))) ** 2 - (v / r) ** 2)
        alpha = np.maximum(alpha, blob * fine * rng.uniform(0.35, 0.6))

    for _ in range(10):  # drips running down from wherever they started
        x = rng.uniform(0.03, 0.97) * w
        top = rng.uniform(0.0, 0.4) * h
        length = rng.uniform(0.1, 0.35) * h
        width = rng.uniform(1.5, 3.5)
        wiggle = 2.0 * np.sin(ys[:, :1] / rng.uniform(25, 60) + rng.uniform(0, 6))
        d = np.abs(xs - (x + wiggle))
        along = np.clip((ys - top) / 12.0, 0.0, 1.0) * np.clip(1.0 - (ys - top) / length, 0.0, 1.0)
        streak = np.clip(width - d, 0.0, 1.0) * along * rng.uniform(0.25, 0.45)
        alpha = np.maximum(alpha, streak)

    tone = fbm(rng, h, w, (64, 16))
    rgba = np.zeros((h, w, 4), np.uint8)
    rgba[..., 0] = (95 + 45 * tone).astype(np.uint8)
    rgba[..., 1] = (85 + 40 * tone).astype(np.uint8)
    rgba[..., 2] = (65 + 30 * tone).astype(np.uint8)
    rgba[..., 3] = np.clip(alpha * 255, 0, 255).astype(np.uint8)
    write_png(RES / "overlays" / "dirty_glass.png", rgba)


def monitor_bezel():
    rng = np.random.default_rng(7)
    h = w = 64
    brushed = value_noise(rng, h, w, 32)[:, :] * 0.5 + rng.random((h, 1)).astype(np.float32) * 0.5
    v = (28 + 14 * brushed).astype(np.uint8)
    rgb = np.stack([v, v, (v.astype(np.int32) + 4).clip(0, 255).astype(np.uint8)], axis=-1)
    write_png(RES / "textures" / "monitor_bezel.png", rgb)


if __name__ == "__main__":
    cracked_glass()
    dirty_glass()
    monitor_bezel()
