"""Software preview renderer for .glb files (generated or the shipped Kenney
ones), so models can be checked without launching a demo.

It reads the .glb from disk exactly as written — node TRS transforms,
every primitive, each material's base-colour texture resolved relative to
the model like the engine's Loader does — and shades it the way prop.fs
does (ambient * albedo + sun * N.L * albedo). Nothing beyond the standard
library is needed.

    python3 tools/modelgen/preview.py out.png a.glb b.glb ...
"""
import json
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pngio import read_png, write_png  # noqa: E402

CELL = 300
SS = 2  # supersampling factor
SUN = (0.45, 0.8, 0.4)
AMBIENT, SUN_K = 0.55, 0.65
YAW, PITCH = math.radians(-35), math.radians(24)

# 3x5 bitmap font for labels (only what model names need)
FONT = {
    'a': '010101111101101', 'b': '110101110101110', 'c': '011100100100011', 'd': '110101101101110',
    'e': '111100110100111', 'f': '111100110100100', 'g': '011100101101011', 'h': '101101111101101',
    'i': '111010010010111', 'j': '001001001101010', 'k': '101101110101101', 'l': '100100100100111',
    'm': '101111111101101', 'n': '110101101101101', 'o': '010101101101010', 'p': '110101110100100',
    'q': '010101101110011', 'r': '110101110101101', 's': '011100010001110', 't': '111010010010010',
    'u': '101101101101111', 'v': '101101101101010', 'w': '101101111111101', 'x': '101101010101101',
    'y': '101101010010010', 'z': '111001010100111', '-': '000000111000000', ' ': '0' * 15,
    '0': '111101101101111', '1': '010110010010111', '2': '110001010100111', '3': '110001010001110',
    '4': '101101111001001', '5': '111100110001110', '6': '011100111101111', '7': '111001010010010',
    '8': '111101111101111', '9': '111101111001110', '.': '000000000000010', '(': '010100100100010',
    ')': '010001001001010', '/': '001001010100100',
}


def load_glb(path):
    b = open(path, 'rb').read()
    magic, ver, _ = struct.unpack('<4sII', b[:12])
    assert magic == b'glTF' and ver == 2, f'{path}: not a glTF 2 binary'
    jl, jt = struct.unpack('<I4s', b[12:20])
    assert jt == b'JSON'
    j = json.loads(b[20:20 + jl])
    off = 20 + jl
    bl, bt = struct.unpack('<I4s', b[off:off + 8])
    assert bt == b'BIN\x00'
    return j, b[off + 8:off + 8 + bl]


def accessor(j, binary, i):
    a = j['accessors'][i]
    bv = j['bufferViews'][a['bufferView']]
    n = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}[a['type']]
    fmt = {5126: 'f', 5123: 'H', 5125: 'I', 5121: 'B'}[a['componentType']]
    size = struct.calcsize(fmt)
    o = bv.get('byteOffset', 0) + a.get('byteOffset', 0)
    stride = bv.get('byteStride', size * n)
    assert o + stride * (a['count'] - 1) + size * n <= len(binary), 'accessor out of range'
    return [struct.unpack_from('<' + fmt * n, binary, o + k * stride) for k in range(a['count'])]


def mat_mul(a, b):
    return [[sum(a[r][k] * b[k][c] for k in range(4)) for c in range(4)] for r in range(4)]


def trs(node):
    if 'matrix' in node:
        m = node['matrix']
        return [[m[c * 4 + r] for c in range(4)] for r in range(4)]
    t = node.get('translation', [0, 0, 0])
    x, y, z, w = node.get('rotation', [0, 0, 0, 1])
    s = node.get('scale', [1, 1, 1])
    R = [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
         [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
         [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]
    return [[R[r][0] * s[0], R[r][1] * s[1], R[r][2] * s[2], t[r]] for r in range(3)] + [[0, 0, 0, 1]]


def apply(m, p, w=1.0):
    return tuple(m[r][0] * p[0] + m[r][1] * p[1] + m[r][2] * p[2] + m[r][3] * w for r in range(3))


class TexCache:
    def __init__(self):
        self.cache = {}

    def get(self, path):
        if path not in self.cache:
            w, h, px = read_png(path)
            self.cache[path] = (w, h, [[px(x, y) for x in range(w)] for y in range(h)])
        return self.cache[path]


def triangles(path, texcache):
    """World-space triangles: (p0, p1, p2, uv0, uv1, uv2, texture)."""
    j, binary = load_glb(path)
    base = os.path.dirname(path)
    out = []

    def tex_for(prim):
        if 'material' not in prim:
            return None
        mat = j['materials'][prim['material']]
        bct = mat.get('pbrMetallicRoughness', {}).get('baseColorTexture')
        if not bct:
            return None
        uri = j['images'][j['textures'][bct['index']]['source']]['uri']
        full = os.path.join(base, uri)
        assert os.path.exists(full), f'{path}: missing texture {uri}'
        return texcache.get(full)

    def walk(ni, parent):
        node = j['nodes'][ni]
        m = mat_mul(parent, trs(node))
        if 'mesh' in node:
            for prim in j['meshes'][node['mesh']]['primitives']:
                pos = accessor(j, binary, prim['attributes']['POSITION'])
                uv = accessor(j, binary, prim['attributes']['TEXCOORD_0']) \
                    if 'TEXCOORD_0' in prim['attributes'] else [(0, 0)] * len(pos)
                idx = [i[0] for i in accessor(j, binary, prim['indices'])] \
                    if 'indices' in prim else list(range(len(pos)))
                tex = tex_for(prim)
                wp = [apply(m, p) for p in pos]
                for k in range(0, len(idx), 3):
                    a, b, c = idx[k:k + 3]
                    out.append((wp[a], wp[b], wp[c], uv[a], uv[b], uv[c], tex))
        for c in node.get('children', []):
            walk(c, m)

    ident = [[1 if r == c else 0 for c in range(4)] for r in range(4)]
    for root in j['scenes'][j.get('scene', 0)]['nodes']:
        walk(root, ident)
    return out


def view(p):
    x, y, z = p
    c, s = math.cos(YAW), math.sin(YAW)
    x, z = c * x + s * z, -s * x + c * z
    c, s = math.cos(PITCH), math.sin(PITCH)
    y, z = c * y - s * z, s * y + c * z
    return x, y, z  # +z toward the viewer


def render(tris, size):
    W = H = size * SS
    sun = tuple(v / math.sqrt(sum(k * k for k in SUN)) for v in SUN)
    vt = [(view(a), view(b), view(c)) for a, b, c, *_ in tris]
    xs = [p[0] for t in vt for p in t]
    ys = [p[1] for t in vt for p in t]
    span = max(max(xs) - min(xs), max(ys) - min(ys)) or 1.0
    scale = 0.8 * W / span
    cx, cy = (max(xs) + min(xs)) / 2, (max(ys) + min(ys)) / 2
    zbuf = [[-1e9] * W for _ in range(H)]
    img = [[None] * W for _ in range(H)]
    for (va, vb, vc), (a, b, c, ua, ub, uc, tex) in zip(vt, tris):
        n = (lambda u, v: (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]))(
            tuple(b[i] - a[i] for i in range(3)), tuple(c[i] - a[i] for i in range(3)))
        ln = math.sqrt(sum(k * k for k in n))
        if ln < 1e-12:
            continue
        n = tuple(k / ln for k in n)
        nv = view(n)
        if nv[2] < 0:  # double-sided: light the side we see
            n = tuple(-k for k in n)
        light = AMBIENT + SUN_K * max(0.0, sum(n[i] * sun[i] for i in range(3)))
        P = [((p[0] - cx) * scale + W / 2, H / 2 - (p[1] - cy) * scale, p[2]) for p in (va, vb, vc)]
        (x0, y0, z0), (x1, y1, z1), (x2, y2, z2) = P
        area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
        if abs(area) < 1e-9:
            continue
        minx, maxx = max(0, int(min(x0, x1, x2))), min(W - 1, int(max(x0, x1, x2)) + 1)
        miny, maxy = max(0, int(min(y0, y1, y2))), min(H - 1, int(max(y0, y1, y2)) + 1)
        for py in range(miny, maxy + 1):
            fy = py + 0.5
            for px in range(minx, maxx + 1):
                fx = px + 0.5
                w0 = ((x1 - fx) * (y2 - fy) - (x2 - fx) * (y1 - fy)) / area
                w1 = ((x2 - fx) * (y0 - fy) - (x0 - fx) * (y2 - fy)) / area
                w2 = 1 - w0 - w1
                if w0 < 0 or w1 < 0 or w2 < 0:
                    continue
                z = w0 * z0 + w1 * z1 + w2 * z2
                if z <= zbuf[py][px]:
                    continue
                zbuf[py][px] = z
                if tex:
                    tw, th, tp = tex
                    u = w0 * ua[0] + w1 * ub[0] + w2 * uc[0]
                    v = w0 * ua[1] + w1 * ub[1] + w2 * uc[1]
                    col = tp[int((v % 1.0) * th) % th][int((u % 1.0) * tw) % tw]
                else:
                    col = (200, 200, 200)
                img[py][px] = tuple(min(255, k * light) for k in col)
    # downsample with a soft background
    out = []
    for y in range(size):
        row = bytearray()
        bg = tuple(int(244 - 22 * y / size + k) for k in (0, 2, 6))
        for x in range(size):
            acc = [0, 0, 0]
            for sy in range(SS):
                for sx in range(SS):
                    c = img[y * SS + sy][x * SS + sx] or bg
                    for i in range(3):
                        acc[i] += c[i]
            row.extend(int(v / (SS * SS)) for v in acc)
        out.append(row)
    return out


def label(rows, text, x0, y0, k=2, color=(60, 60, 72)):
    x = x0
    for ch in text.lower():
        g = FONT.get(ch, FONT[' '])
        for gy in range(5):
            for gx in range(3):
                if g[gy * 3 + gx] == '1':
                    for dy in range(k):
                        for dx in range(k):
                            yy, xx = y0 + gy * k + dy, x + gx * k + dx
                            if 0 <= yy < len(rows) and 0 <= xx * 3 < len(rows[0]):
                                rows[yy][xx * 3:xx * 3 + 3] = bytes(color)
        x += 4 * k


def render_sheet(paths, out, cols=5):
    texcache = TexCache()
    rows_n = (len(paths) + cols - 1) // cols
    W, H = cols * CELL, rows_n * CELL
    sheet = [bytearray(b'\xff' * (W * 3)) for _ in range(H)]
    for i, p in enumerate(paths):
        tris = triangles(p, texcache)
        cell = render(tris, CELL)
        ox, oy = (i % cols) * CELL, (i // cols) * CELL
        for y in range(CELL):
            sheet[oy + y][ox * 3:(ox + CELL) * 3] = cell[y]
        name = os.path.splitext(os.path.basename(p))[0]
        label(sheet, f'{name} ({len(tris)})', ox + 8, oy + 8)
    write_png(out, W, H, [bytes(r) for r in sheet])


if __name__ == '__main__':
    render_sheet(sys.argv[2:], sys.argv[1])
