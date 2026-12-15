"""Procedural, seamlessly tiling textures for the generated models.

Every texture is 256x256 RGB and tiles in both directions (all noise is
periodic and every stamped shape wraps around the edges), so the engine's
GL_REPEAT sampling can repeat it across a surface without seams. The one
exception is `wood-end`, which is mapped radially onto cut log/stump faces.

The colours are pulled from the same palette the Kenney colormap uses, so the
textured models still sit comfortably next to the existing palette models.
"""
import math
import random

SIZE = 256


def hexrgb(h):
    h = h.lstrip('#')
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


def lerp(a, b, t):
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))


def clamp8(c):
    return tuple(max(0, min(255, int(round(v)))) for v in c)


class Noise:
    """Periodic value noise: tiles every `SIZE` pixels at every octave."""

    def __init__(self, seed, periods=(4, 8, 16, 32), periods_y=None):
        rng = random.Random(seed)
        self.octaves = []
        for k, p in enumerate(periods):
            py = periods_y[k] if periods_y else p
            grid = [[rng.random() for _ in range(p)] for _ in range(py)]
            self.octaves.append((p, py, grid, 0.5 ** k))
        self.norm = sum(o[3] for o in self.octaves)

    def __call__(self, x, y):
        total = 0.0
        for p, py, g, amp in self.octaves:
            fx, fy = x / SIZE * p, y / SIZE * py
            x0, y0 = int(math.floor(fx)), int(math.floor(fy))
            tx, ty = fx - x0, fy - y0
            tx, ty = tx * tx * (3 - 2 * tx), ty * ty * (3 - 2 * ty)
            a = g[y0 % py][x0 % p]; b = g[y0 % py][(x0 + 1) % p]
            c = g[(y0 + 1) % py][x0 % p]; d = g[(y0 + 1) % py][(x0 + 1) % p]
            total += amp * ((a + (b - a) * tx) * (1 - ty) + (c + (d - c) * tx) * ty)
        return total / self.norm


class Canvas:
    def __init__(self, fill):
        self.px = [[fill(x, y) for x in range(SIZE)] for y in range(SIZE)]

    def stamp(self, cx, cy, radius, fn):
        """Call fn(dx, dy) for every pixel within `radius` of (cx, cy), with
        wrap-around; fn returns None (skip) or (colour, alpha)."""
        r = int(math.ceil(radius))
        for dy in range(-r, r + 1):
            for dx in range(-r, r + 1):
                res = fn(dx, dy)
                if res is None:
                    continue
                col, a = res
                x, y = (int(cx) + dx) % SIZE, (int(cy) + dy) % SIZE
                if a >= 1:
                    self.px[y][x] = col
                else:
                    self.px[y][x] = lerp(self.px[y][x], col, a)

    def rows(self):
        return [bytes(v for p in row for v in clamp8(p)) for row in self.px]


# ---------------------------------------------------------------------------

def leaves(seed, base, leaf_cols, count=230, length=(13, 22), width=(5, 8)):
    """Dense canopy of overlapping leaves with a lighter edge and a midrib."""
    rng = random.Random(seed)
    n = Noise(seed)
    b0, b1 = hexrgb(base[0]), hexrgb(base[1])
    cv = Canvas(lambda x, y: lerp(b1, b0, n(x, y)))
    cols = [hexrgb(c) for c in leaf_cols]
    for _ in range(count):
        cx, cy = rng.uniform(0, SIZE), rng.uniform(0, SIZE)
        L, W = rng.uniform(*length), rng.uniform(*width)
        ang = rng.uniform(0, math.pi)
        ca, sa = math.cos(ang), math.sin(ang)
        col = cols[rng.randrange(len(cols))]
        light = rng.uniform(0.85, 1.12)

        def leaf(dx, dy, ca=ca, sa=sa, L=L, W=W, col=col, light=light):
            u = (dx * ca + dy * sa) / L          # along the leaf, -1..1
            v = (-dx * sa + dy * ca) / W         # across, -1..1
            # pointed ellipse: narrower toward both tips
            half = (1 - u * u) ** 0.8 if abs(u) < 1 else 0
            if abs(v) > half:
                return None
            edge = abs(v) / max(half, 1e-3)
            shade = light * (1.0 - 0.18 * edge) * (0.92 if v > 0 else 1.05)
            if abs(v) < 0.09 and abs(u) < 0.85:
                shade *= 0.82                      # midrib
            c = tuple(min(255, k * shade) for k in col)
            return c, 1.0 if edge < 0.85 else 0.6
        cv.stamp(cx, cy, L + 1, leaf)
    return cv.rows()


def needles(seed):
    """Pine: many thin overlapping needle strokes in sprays."""
    rng = random.Random(seed)
    n = Noise(seed)
    cv = Canvas(lambda x, y: lerp(hexrgb('#0f4f3d'), hexrgb('#1a6e52'), n(x, y)))
    cols = [hexrgb(c) for c in ('#1d866a', '#26946f', '#3da679', '#2f9b74', '#4cb685')]
    for _ in range(170):
        cx, cy = rng.uniform(0, SIZE), rng.uniform(0, SIZE)
        base_ang = rng.uniform(0.3, 1.0) * (1 if rng.random() < 0.5 else -1) + math.pi / 2
        for k in range(7):
            ang = base_ang + (k - 3) * 0.16
            L = rng.uniform(10, 17)
            col = cols[rng.randrange(len(cols))]
            ca, sa = math.cos(ang), math.sin(ang)

            def needle(dx, dy, ca=ca, sa=sa, L=L, col=col):
                u = dx * ca + dy * sa
                v = -dx * sa + dy * ca
                if u < 0 or u > L or abs(v) > 1.1:
                    return None
                return lerp(col, (255, 255, 255), 0.12 * (1 - u / L)), 1.0 if abs(v) < 0.6 else 0.5
            cv.stamp(cx, cy, L + 1, needle)
    return cv.rows()


def bark(seed):
    """Vertical furrowed bark."""
    furrow = Noise(seed, periods=(12, 24, 48), periods_y=(2, 4, 8))
    fine = Noise(seed + 1, periods=(32, 64), periods_y=(32, 64))
    dark, mid, ridge = hexrgb('#5a3426'), hexrgb('#8a5240'), hexrgb('#b47456')

    def px(x, y):
        f = furrow(x, y)
        g = fine(x, y)
        if f < 0.42:
            c = lerp(dark, mid, f / 0.42)
        else:
            c = lerp(mid, ridge, min(1.0, (f - 0.42) / 0.4))
        return tuple(k * (0.88 + 0.24 * g) for k in c)
    return Canvas(px).rows()


def birch(seed):
    rng = random.Random(seed)
    n = Noise(seed, periods=(4, 8, 32), periods_y=(8, 16, 64))
    cv = Canvas(lambda x, y: lerp(hexrgb('#d9d7e0'), hexrgb('#f7f6f8'), n(x, y)))
    dark = hexrgb('#33333a')
    for _ in range(46):  # horizontal lenticels
        cx, cy = rng.uniform(0, SIZE), rng.uniform(0, SIZE)
        L, H = rng.uniform(8, 34), rng.uniform(1.2, 3.2)

        def dash(dx, dy, L=L, H=H):
            u, v = dx / L, dy / H
            if u * u + v * v > 1:
                return None
            return dark, 0.85
        cv.stamp(cx, cy, L + 1, dash)
    for _ in range(7):  # bigger dark scars
        cx, cy = rng.uniform(0, SIZE), rng.uniform(0, SIZE)
        L, H = rng.uniform(16, 30), rng.uniform(5, 9)

        def scar(dx, dy, L=L, H=H):
            u, v = dx / L, dy / H
            d = u * u + v * v * (1.6 if v > 0 else 1.0)
            if d > 1:
                return None
            return dark, 0.95
        cv.stamp(cx, cy, L + 1, scar)
    return cv.rows()


def stone(seed, light='#c0c9f1', mid='#9da4c4', dark='#6e7390'):
    """Voronoi slabs with cracks and speckle, tinted like Kenney's rocks."""
    rng = random.Random(seed)
    pts = [(rng.uniform(0, SIZE), rng.uniform(0, SIZE), rng.uniform(-0.12, 0.12)) for _ in range(22)]
    n = Noise(seed)
    sp = Noise(seed + 7, periods=(64, 128))
    L, M, D = hexrgb(light), hexrgb(mid), hexrgb(dark)

    def px(x, y):
        best = [1e9, 1e9]; tone = 0
        for (pxp, pyp, t) in pts:
            dx = min(abs(x - pxp), SIZE - abs(x - pxp))
            dy = min(abs(y - pyp), SIZE - abs(y - pyp))
            d = math.sqrt(dx * dx + dy * dy)
            if d < best[0]:
                best = [d, best[0]]; tone = t
            elif d < best[1]:
                best[1] = d
        f = n(x, y) + tone
        c = lerp(M, L, max(0.0, min(1.0, (f - 0.3) * 1.6)))
        crack = best[1] - best[0]
        if crack < 2.2:
            c = lerp(D, c, crack / 2.2 * 0.6)
        s = sp(x, y)
        if s > 0.68:
            c = lerp(c, D, 0.35)
        return c
    return Canvas(px).rows()


def wood_end(seed):
    """Cut end grain: concentric growth rings + bark rim. Not tiling — mapped
    radially (UV centre 0.5,0.5 = pith, radius 0.5 = bark)."""
    n = Noise(seed)
    light, darkring, rim = hexrgb('#f0cfaf'), hexrgb('#c98f5f'), hexrgb('#6b3d2d')

    def px(x, y):
        dx, dy = x - SIZE / 2 + 0.5, y - SIZE / 2 + 0.5
        r = math.sqrt(dx * dx + dy * dy) / (SIZE / 2)
        rr = r + 0.05 * (n(x, y) - 0.5)
        if rr > 0.9:
            return rim
        ring = 0.5 + 0.5 * math.cos(rr * 48)
        c = lerp(light, darkring, ring ** 3 * 0.8)
        if rr > 0.84:
            c = lerp(c, darkring, 0.7)
        return c
    return Canvas(px).rows()


def planks(seed):
    """Sawn wood: grain running along +u."""
    n = Noise(seed, periods=(2, 4, 8), periods_y=(8, 16, 32))
    fine = Noise(seed + 3, periods=(16, 64), periods_y=(64, 128))
    a, b = hexrgb('#d9946f'), hexrgb('#a86448')

    def px(x, y):
        w = n(x, y)
        grain = 0.5 + 0.5 * math.sin((y / SIZE * 2 * math.pi * 9) + w * 9)
        c = lerp(a, b, grain ** 2.5 * 0.75)
        return tuple(k * (0.9 + 0.2 * fine(x, y)) for k in c)
    return Canvas(px).rows()


def snow(seed):
    rng = random.Random(seed)
    n = Noise(seed)
    cv = Canvas(lambda x, y: lerp(hexrgb('#cfd9ee'), hexrgb('#f8fbff'), n(x, y) ** 0.7))
    for _ in range(260):
        cx, cy = rng.uniform(0, SIZE), rng.uniform(0, SIZE)
        cv.stamp(cx, cy, 1, lambda dx, dy: ((255, 255, 255), 1.0) if dx * dx + dy * dy <= 1 else None)
    return cv.rows()


def mushroom_cap(seed):
    rng = random.Random(seed)
    n = Noise(seed)
    cv = Canvas(lambda x, y: lerp(hexrgb('#b8343c'), hexrgb('#f0535a'), n(x, y)))
    for _ in range(11):
        cx, cy = rng.uniform(0, SIZE), rng.uniform(0, SIZE)
        r = rng.uniform(9, 20)

        def spot(dx, dy, r=r):
            d = math.sqrt(dx * dx + dy * dy) / r
            if d > 1:
                return None
            return lerp(hexrgb('#fffaf0'), hexrgb('#ead9c4'), d ** 3), 1.0
        cv.stamp(cx, cy, r + 1, spot)
    return cv.rows()


def stem(seed):
    n = Noise(seed, periods=(16, 32, 64), periods_y=(2, 4, 8))
    return Canvas(lambda x, y: lerp(hexrgb('#e5c9a5'), hexrgb('#fcebd3'), n(x, y))).rows()


def wool(seed):
    """Fleece: overlapping little curls, each with a soft shaded rim."""
    rng = random.Random(seed)
    n = Noise(seed)
    cv = Canvas(lambda x, y: lerp(hexrgb('#b9b9ca'), hexrgb('#dcdce8'), n(x, y)))
    for _ in range(520):
        cx, cy = rng.uniform(0, SIZE), rng.uniform(0, SIZE)
        r = rng.uniform(6, 10)
        tone = rng.uniform(0.92, 1.0)

        def curl(dx, dy, r=r, tone=tone):
            d = math.sqrt(dx * dx + dy * dy) / r
            if d > 1:
                return None
            # bright centre, lit from the upper left, darker rim
            lit = 1.0 - 0.25 * d * d - 0.08 * (dx + dy) / r
            c = tuple(min(255, k * lit * tone) for k in hexrgb('#fbfbfe'))
            return c, 1.0 if d < 0.9 else 0.5
        cv.stamp(cx, cy, r + 1, curl)
    return cv.rows()


def short_fur(seed, a='#2f2f36', b='#4a4a55'):
    rng = random.Random(seed)
    n = Noise(seed)
    cv = Canvas(lambda x, y: lerp(hexrgb(a), hexrgb(b), n(x, y)))
    for _ in range(900):
        cx, cy = rng.uniform(0, SIZE), rng.uniform(0, SIZE)
        L = rng.uniform(3, 6)
        col = lerp(hexrgb(b), hexrgb('#5e5e6c'), rng.random())

        def hair(dx, dy, L=L, col=col):
            if dx != 0 or dy < 0 or dy > L:
                return None
            return col, 0.7
        cv.stamp(cx, cy, L + 1, hair)
    return cv.rows()


# file (relative to Demo/Resources/models) -> generator
TEXTURES = {
    'Textures/nature/bark.png':          lambda: bark(1),
    'Textures/nature/birch-bark.png':    lambda: birch(2),
    'Textures/nature/leaves.png':        lambda: leaves(3, ('#2e8a60', '#1f6b4c'),
                                                        ('#4fb683', '#41a479', '#33936e', '#5cc689', '#3d9a6d')),
    'Textures/nature/leaves-autumn.png': lambda: leaves(4, ('#d2544e', '#a53e2f'),
                                                        ('#ff9b44', '#ff8744', '#fc6c41', '#ffb349', '#e76047')),
    'Textures/nature/leaves-yellow.png': lambda: leaves(5, ('#e0a030', '#c07a1c'),
                                                        ('#ffd162', '#ffc044', '#ffb349', '#f5d470', '#e9b13d'),
                                                        count=200, length=(10, 16), width=(6, 9)),
    'Textures/nature/pine-needles.png':  lambda: needles(6),
    'Textures/nature/stone.png':         lambda: stone(7),
    'Textures/nature/wood-end.png':      lambda: wood_end(8),
    'Textures/nature/planks.png':        lambda: planks(9),
    'Textures/nature/snow.png':          lambda: snow(10),
    'Textures/nature/mushroom-cap.png':  lambda: mushroom_cap(11),
    'Textures/nature/mushroom-stem.png': lambda: stem(12),
    'animals/Textures/wool.png':         lambda: wool(13),
    'animals/Textures/fur-dark.png':     lambda: short_fur(14),
}
