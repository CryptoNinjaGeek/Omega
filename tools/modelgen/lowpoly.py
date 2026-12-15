"""Tiny low-poly modelling kit that writes .glb files in the same format as the
Kenney-style props already shipped in Demo/Resources/models.

How the existing models are built (and what this module reproduces):

* One material named ``colormap`` whose base colour texture is a shared
  512x512 palette atlas (``Textures/colormap.png`` next to the model).
  Nothing is painted per model: every vertex's UV just points at a swatch.
* The atlas has three usable bands of 128 px (v = 0.25..0.5, 0.5..0.75,
  0.75..1.0). Each band holds 8 colours, each as a 32 px flat column followed
  by a 32 px column that fades light (top) to dark (bottom). Models sample the
  gradient column and vary v with height, so props are lighter at the top.
* Flat shading: every triangle has its own three vertices and a face normal.
* Origin at the base of the object, +Y up, +Z forward, roughly 1 unit = 1 tile
  (Kenney's ``tree.glb`` is 2.4 units tall, ``rock-large.glb`` 1.16).
* On top of that format this kit adds real textured surfaces: a surface name
  that is in TEXTURED_* maps to its own tiling texture (bark, leaves, stone,
  ...) and gets proper UVs (cylindrical on lathed parts, radial on cut ends,
  planar per face elsewhere). Each surface becomes its own glTF material, so
  one model may hold several primitives. Palette names still work for tiny
  details (petals, eyes) and sample the shared colormap as before.
* Multi-part models (the animals) are a node tree ``<name> -> root -> parts``
  with each part's pivot in its node translation, so parts can be animated.
"""
import json
import math
import random
import struct

# ---------------------------------------------------------------------------
# Palettes. name -> (band, gradient column). u = (column + 0.5) / 16.
# Colours noted are light (top of swatch) -> dark (bottom).

PROPS_PALETTE = {  # Demo/Resources/models/Textures/colormap.png
    'yellow':   (1, 1),   # ffd162 -> ff9530
    'orange':   (1, 3),   # ff9b44 -> ff7344
    'coral':    (1, 5),   # fc6c41 -> d2544e
    'blue':     (1, 7),   # 6690d7 -> 5858bd
    'sky':      (1, 9),   # c9e2fc -> 6d99db
    'purple':   (1, 11),  # a374e5 -> 5f3cba
    'pink':     (1, 13),  # ee78ef -> aa77e7
    'slate':    (2, 1),   # 535665 -> 3c3e4a
    'stone':    (2, 3),   # c0c9f1 -> 797f98   (rocks)
    'white':    (2, 5),   # fafafc -> bebed6
    'peach':    (2, 7),   # ec9369 -> b36344
    'rust':     (2, 9),   # ad5f41 -> 845442
    'skin':     (2, 11),  # efbb95 -> ca845d
    'cream':    (2, 13),  # fce2c4 -> f4ca99
    'pine':     (2, 15),  # 5cc689 -> 1d866a
    'red':      (3, 1),   # f0535a -> c64a5c
    'teal':     (3, 3),   # 62c5af -> 449f85
    'sand':     (3, 5),   # f0cfaf -> efbb8a
    'leaf':     (3, 7),   # 4fb683 -> 33936e   (tree canopies)
    'wood':     (3, 9),   # d48d6b -> b67657   (tree trunks)
    'bark':     (3, 11),  # a9664e -> 774838
    'charcoal': (3, 13),  # 464650 -> 353539
    'gray':     (3, 15),  # 83889e -> 585e76
}

ANIMALS_PALETTE = {  # Demo/Resources/models/animals/Textures/colormap.png
    'orange':   (1, 1),
    'coral':    (1, 3),
    'blue':     (1, 5),
    'sky':      (1, 7),
    'purple':   (1, 9),
    'pink':     (1, 11),
    'stone':    (2, 1),
    'white':    (2, 3),   # fafafc -> bebed6
    'peach':    (2, 5),
    'brown':    (2, 7),
    'skin':     (2, 9),
    'cream':    (2, 11),
    'green':    (2, 13),
    'yellow':   (2, 15),
    'rose':     (3, 1),   # ed9cd1 -> da7c93
    'indigo':   (3, 3),
    'tan':      (3, 5),
    'amber':    (3, 7),
    'red':      (3, 9),
    'charcoal': (3, 11),  # 464650 -> 353539
    'gray':     (3, 13),
    'slate':    (3, 15),
}


class Tex:
    """A tiling texture surface. `density` = texture repeats per world unit."""

    def __init__(self, uri, density=1.0, radial=False):
        self.uri, self.density, self.radial = uri, density, radial


TEXTURED_PROPS = {
    'bark':          Tex('Textures/nature/bark.png', 1.6),
    'birch-bark':    Tex('Textures/nature/birch-bark.png', 1.4),
    'leaves':        Tex('Textures/nature/leaves.png', 1.1),
    'leaves-autumn': Tex('Textures/nature/leaves-autumn.png', 1.1),
    'leaves-yellow': Tex('Textures/nature/leaves-yellow.png', 1.3),
    'pine-needles':  Tex('Textures/nature/pine-needles.png', 1.0),
    'stone':         Tex('Textures/nature/stone.png', 0.9),
    'wood-end':      Tex('Textures/nature/wood-end.png', radial=True),
    'planks':        Tex('Textures/nature/planks.png', 1.2),
    'snow':          Tex('Textures/nature/snow.png', 1.0),
    'mushroom-cap':  Tex('Textures/nature/mushroom-cap.png', 3.0),
    'mushroom-stem': Tex('Textures/nature/mushroom-stem.png', 3.0),
}

TEXTURED_ANIMALS = {
    'wool':     Tex('Textures/wool.png', 1.6),
    'fur-dark': Tex('Textures/fur-dark.png', 2.0),
}

PALETTE_URI = 'Textures/colormap.png'


class Kit:
    """Palette + textured surfaces for one model folder."""

    def __init__(self, palette, textured):
        self.palette, self.textured = palette, textured


PROPS = Kit(PROPS_PALETTE, TEXTURED_PROPS)
ANIMALS = Kit(ANIMALS_PALETTE, TEXTURED_ANIMALS)


def swatch_uv(swatch, s):
    """UV for a palette swatch. s in [0,1]: 0 = light end, 1 = dark end."""
    band, col = swatch
    s = min(1.0, max(0.0, s))
    return ((col + 0.5) / 16.0, band * 0.25 + 0.25 * (0.1 + 0.8 * s))


# ---------------------------------------------------------------------------
# Small vector helpers

def sub(a, b): return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
def add(a, b): return (a[0] + b[0], a[1] + b[1], a[2] + b[2])
def mul(a, k): return (a[0] * k, a[1] * k, a[2] * k)
def dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
def length(a): return math.sqrt(dot(a, a))
def norm(a):
    l = length(a)
    return (a[0] / l, a[1] / l, a[2] / l) if l > 1e-12 else (0.0, 1.0, 0.0)


def rot_y(p, ang):
    c, s = math.cos(ang), math.sin(ang)
    return (c * p[0] + s * p[2], p[1], -s * p[0] + c * p[2])


def rot_x(p, ang):
    c, s = math.cos(ang), math.sin(ang)
    return (p[0], c * p[1] - s * p[2], s * p[1] + c * p[2])


def rot_z(p, ang):
    c, s = math.cos(ang), math.sin(ang)
    return (c * p[0] - s * p[1], s * p[0] + c * p[1], p[2])


# ---------------------------------------------------------------------------
# Mesh building

class Mesh:
    """A flat-shaded triangle soup. Each triangle carries its surface name
    and its own UVs: (surface, p0, p1, p2, uv0, uv1, uv2)."""

    def __init__(self, kit):
        self.kit = kit
        self.tris = []

    # -- UV helpers ----------------------------------------------------------
    def _textured(self, surface):
        return self.kit.textured.get(surface)

    def _planar(self, tex, a, b, c):
        """Project the face onto the plane its normal faces most; vertical
        faces keep the texture's top pointing up (+Y)."""
        n = cross(sub(b, a), sub(c, a))
        ax = max(range(3), key=lambda i: abs(n[i]))
        d = tex.density
        if ax == 1:
            f = lambda p: (p[0] * d, p[2] * d)
        elif ax == 0:
            f = lambda p: (p[2] * d, -p[1] * d)
        else:
            f = lambda p: (p[0] * d, -p[1] * d)
        return f(a), f(b), f(c)

    def _uvs(self, surface, a, b, c, shade, uvs):
        tex = self._textured(surface)
        if tex is not None:
            return uvs or self._planar(tex, a, b, c)
        sw = self.kit.palette[surface]
        return swatch_uv(sw, shade(a)), swatch_uv(sw, shade(b)), swatch_uv(sw, shade(c))

    # -- low level ---------------------------------------------------------
    def tri(self, a, b, c, surface, shade=None, outward=None, uvs=None, xform=None):
        """Add triangle a,b,c. `shade(p)` -> 0..1 gradient position (palette
        surfaces only). `outward` (point) flips the winding so the face points
        away from it. `uvs` overrides the automatic mapping. `xform` maps the
        positions after winding/UVs are decided in local space."""
        n = cross(sub(b, a), sub(c, a))
        if length(n) < 1e-9:
            return  # degenerate (collapsed by clamping / apex rings)
        shade = shade or flat(0.5)
        uv = list(self._uvs(surface, a, b, c, shade, uvs))
        if outward is not None:
            cen = mul(add(add(a, b), c), 1.0 / 3.0)
            if dot(n, sub(cen, outward)) < 0:
                b, c = c, b
                uv[1], uv[2] = uv[2], uv[1]
        X = xform or (lambda p: p)
        self.tris.append((surface, X(a), X(b), X(c), uv[0], uv[1], uv[2]))

    def bounds(self):
        pts = [p for t in self.tris for p in t[1:4]]
        return (tuple(min(p[i] for p in pts) for i in range(3)),
                tuple(max(p[i] for p in pts) for i in range(3)))

    def transformed(self, fn, mirror=False):
        """Map every point through fn. Pass mirror=True when fn flips
        handedness (e.g. x -> -x) so the winding, and thus the normals,
        stay pointing outward."""
        m = Mesh(self.kit)
        if mirror:
            m.tris = [(s, fn(a), fn(c), fn(b), ua, uc, ub) for s, a, b, c, ua, ub, uc in self.tris]
        else:
            m.tris = [(s, fn(a), fn(b), fn(c), ua, ub, uc) for s, a, b, c, ua, ub, uc in self.tris]
        return m

    def extend(self, other):
        self.tris.extend(other.tris)
        return self

    # -- primitives ----------------------------------------------------------
    def rings(self, rings, sides, surface, top=None, bottom=None, rot=0.0,
              jitter=0.0, rng=None, shade=None, xform=None):
        """Lathe-style solid. rings: list of (y, radius) or (y, rx, rz, cx, cz)
        from bottom to top. A radius of 0 makes a point (cone tip). Caps are
        added at the ends whose radius is non-zero (surface `top` / `bottom`,
        defaulting to `surface`). Textured sides get cylindrical UVs that wrap
        an integer number of times, so there is no seam; a radial texture
        (wood-end) on a cap is centred on it. `xform` maps every point after
        construction (e.g. to lay a cylinder on its side)."""
        rng = rng or random.Random(0)
        full = [r if len(r) == 5 else (r[0], r[1], r[1], 0.0, 0.0) for r in rings]
        pts = []
        for (y, rx, rz, cx, cz) in full:
            ring = []
            for i in range(sides):
                a = rot + 2 * math.pi * i / sides
                j = 1.0 + (rng.uniform(-jitter, jitter) if jitter and rx > 0 else 0.0)
                ring.append((cx + math.cos(a) * rx * j, y, cz + math.sin(a) * rz * j))
            pts.append(ring)
        ys = [r[0] for r in full]
        shade = shade or gradient_y(min(ys), max(ys))

        tex = self._textured(surface)
        if tex is not None:
            rmax = max(max(r[1], r[2]) for r in full)
            reps = max(1, round(2 * math.pi * rmax * tex.density))
            # v follows the slanted side length so cones aren't stretched
            vs, acc = [0.0], 0.0
            for k in range(1, len(full)):
                dr = (full[k][1] - full[k - 1][1])
                dy = full[k][0] - full[k - 1][0]
                acc += math.sqrt(dr * dr + dy * dy)
                vs.append(acc)
            uv_at = lambda k, i: (reps * i / sides, -vs[k] * tex.density)
        else:
            uv_at = None

        for k in range(len(full) - 1):
            ca = (full[k][3], full[k][0], full[k][4])
            cb = (full[k + 1][3], full[k + 1][0], full[k + 1][4])
            centre = mul(add(ca, cb), 0.5)
            for i in range(sides):
                i1 = (i + 1) % sides
                p0, p1, p2, p3 = pts[k][i], pts[k][i1], pts[k + 1][i1], pts[k + 1][i]
                if uv_at:
                    u0, u1, u2, u3 = uv_at(k, i), uv_at(k, i + 1), uv_at(k + 1, i + 1), uv_at(k + 1, i)
                    self.tri(p0, p1, p2, surface, shade, centre, (u0, u1, u2), xform)
                    self.tri(p0, p2, p3, surface, shade, centre, (u0, u2, u3), xform)
                else:
                    self.tri(p0, p1, p2, surface, shade, centre, None, xform)
                    self.tri(p0, p2, p3, surface, shade, centre, None, xform)
        for idx, surf, dy in ((0, bottom or surface, 1.0), (len(full) - 1, top or surface, -1.0)):
            y, rx, rz, cx, cz = full[idx]
            if rx <= 0:
                continue
            c = (cx, y, cz)
            inside = (cx, y + dy, cz)
            ctex = self._textured(surf)
            for i in range(sides):
                a, b = pts[idx][i], pts[idx][(i + 1) % sides]
                uvs = None
                if ctex is not None and ctex.radial:
                    f = lambda p: (0.5 + 0.49 * (p[0] - cx) / rx, 0.5 + 0.49 * (p[2] - cz) / rz)
                    uvs = (f(c), f(a), f(b))
                self.tri(c, a, b, surf, shade, inside, uvs, xform)
        return self

    def blob(self, center, radii, surface, subdiv=1, jitter=0.12, rng=None,
             floor=None, shade=None):
        """Jittered icosphere — rocks, bushes, canopies, wool. `floor` clamps
        vertices to y >= floor so the blob sits flat on the ground."""
        rng = rng or random.Random(0)
        verts, faces = icosphere(subdiv)
        out = []
        for v in verts:
            j = 1.0 + rng.uniform(-jitter, jitter)
            p = (center[0] + v[0] * radii[0] * j, center[1] + v[1] * radii[1] * j,
                 center[2] + v[2] * radii[2] * j)
            if floor is not None and p[1] < floor:
                p = (p[0], floor, p[2])
            out.append(p)
        ys = [p[1] for p in out]
        shade = shade or gradient_y(min(ys), max(ys))
        for a, b, c in faces:
            self.tri(out[a], out[b], out[c], surface, shade, outward=center)
        return self

    def box(self, lo, hi, surface, shade=None, taper=1.0, grain_along_y=False):
        """Axis-aligned box (optionally narrowing toward the top by `taper`).
        Planar UVs; `grain_along_y` rotates the texture 90° on the side faces
        so plank grain runs up a post instead of across it."""
        (x0, y0, z0), (x1, y1, z1) = lo, hi
        cx, cz = (x0 + x1) / 2, (z0 + z1) / 2
        hx, hz = (x1 - x0) / 2, (z1 - z0) / 2
        b = [(cx - hx, y0, cz - hz), (cx + hx, y0, cz - hz), (cx + hx, y0, cz + hz), (cx - hx, y0, cz + hz)]
        t = [(cx - hx * taper, y1, cz - hz * taper), (cx + hx * taper, y1, cz - hz * taper),
             (cx + hx * taper, y1, cz + hz * taper), (cx - hx * taper, y1, cz + hz * taper)]
        centre = (cx, (y0 + y1) / 2, cz)
        shade = shade or gradient_y(y0, y1)
        quads = [(b[0], b[1], b[2], b[3]), (t[0], t[1], t[2], t[3])]
        for i in range(4):
            quads.append((b[i], b[(i + 1) % 4], t[(i + 1) % 4], t[i]))
        tex = self._textured(surface)
        for qi, q in enumerate(quads):
            uv = [None, None]
            if tex is not None and grain_along_y and qi >= 2:
                d = tex.density
                horiz = (lambda p: p[0]) if abs(q[0][2] - q[1][2]) < 1e-9 else (lambda p: p[2])
                f = lambda p: (-p[1] * d, horiz(p) * d)
                uv = [(f(q[0]), f(q[1]), f(q[2])), (f(q[0]), f(q[2]), f(q[3]))]
            self.tri(q[0], q[1], q[2], surface, shade, centre, uv[0])
            self.tri(q[0], q[2], q[3], surface, shade, centre, uv[1])
        return self


def gradient_y(y0, y1, lo=0.0, hi=1.0):
    """Shade light at y1, dark at y0 (mapped into [lo, hi] of the swatch)."""
    span = max(y1 - y0, 1e-6)
    return lambda p: lo + (hi - lo) * (1.0 - (p[1] - y0) / span)


def flat(s):
    return lambda p: s


def icosphere(subdiv):
    t = (1 + 5 ** 0.5) / 2
    verts = [norm(v) for v in [(-1, t, 0), (1, t, 0), (-1, -t, 0), (1, -t, 0), (0, -1, t), (0, 1, t),
                               (0, -1, -t), (0, 1, -t), (t, 0, -1), (t, 0, 1), (-t, 0, -1), (-t, 0, 1)]]
    faces = [(0, 11, 5), (0, 5, 1), (0, 1, 7), (0, 7, 10), (0, 10, 11), (1, 5, 9), (5, 11, 4),
             (11, 10, 2), (10, 7, 6), (7, 1, 8), (3, 9, 4), (3, 4, 2), (3, 2, 6), (3, 6, 8),
             (3, 8, 9), (4, 9, 5), (2, 4, 11), (6, 2, 10), (8, 6, 7), (9, 8, 1)]
    for _ in range(subdiv):
        cache, nf = {}, []

        def mid(a, b):
            key = (min(a, b), max(a, b))
            if key not in cache:
                cache[key] = len(verts)
                verts.append(norm(mul(add(verts[a], verts[b]), 0.5)))
            return cache[key]
        for a, b, c in faces:
            ab, bc, ca = mid(a, b), mid(b, c), mid(c, a)
            nf += [(a, ab, ca), (b, bc, ab), (c, ca, bc), (ab, bc, ca)]
        faces = nf
    return verts, faces


# ---------------------------------------------------------------------------
# glTF / GLB writer

class Node:
    def __init__(self, name, mesh=None, translation=None, children=None):
        self.name, self.mesh = name, mesh
        self.translation = translation
        self.children = children or []


def write_glb(path, root):
    """Write a node tree (single Node for a prop) as binary glTF.

    Palette surfaces share one `colormap` material set up exactly like the
    shipped Kenney models; every textured surface becomes its own material
    (named after the surface) pointing at its tiling texture. A mesh gets one
    primitive per material it uses."""
    blob = bytearray()
    views, accessors, meshes, nodes = [], [], [], []
    materials, textures, images = [], [], []
    mat_index = {}

    def material_for(kit, surface):
        tex = kit.textured.get(surface)
        key = tex.uri if tex else PALETTE_URI
        if key not in mat_index:
            name = surface if tex else 'colormap'
            images.append({'uri': key, 'name': name})
            textures.append({'sampler': 0, 'source': len(images) - 1, 'name': name})
            materials.append({'pbrMetallicRoughness': {
                'baseColorTexture': {'index': len(textures) - 1,
                                     'extensions': {'KHR_texture_transform': {'texCoord': 0}}},
                'metallicFactor': 0.0, 'roughnessFactor': 1.0},
                'doubleSided': True, 'name': name})
            mat_index[key] = len(materials) - 1
        return mat_index[key]

    def push(data, target):
        while len(blob) % 4:
            blob.append(0)
        views.append({'buffer': 0, 'byteOffset': len(blob), 'byteLength': len(data), 'target': target})
        blob.extend(data)
        return len(views) - 1

    fpack = lambda rows: b''.join(struct.pack('<%df' % len(r), *r) for r in rows)

    def add_primitive(tris, material):
        pos, nrm, tan, uv = [], [], [], []
        for _, a, b, c, ua, ub, uc in tris:
            n = norm(cross(sub(b, a), sub(c, a)))
            t = norm(cross((0.0, 1.0, 0.0), n)) if abs(n[1]) < 0.99 else (1.0, 0.0, 0.0)
            for p, u in ((a, ua), (b, ub), (c, uc)):
                pos.append(p); nrm.append(n); tan.append(t + (1.0,)); uv.append(u)
        count = len(pos)
        assert count < 65536, 'too many vertices for uint16 indices'
        attrs = {}
        for key, rows, typ in (('POSITION', pos, 'VEC3'), ('NORMAL', nrm, 'VEC3'),
                               ('TANGENT', tan, 'VEC4'), ('TEXCOORD_0', uv, 'VEC2')):
            acc = {'bufferView': push(fpack(rows), 34962), 'componentType': 5126,
                   'count': count, 'type': typ}
            if key == 'POSITION':
                acc['min'] = [min(p[i] for p in pos) for i in range(3)]
                acc['max'] = [max(p[i] for p in pos) for i in range(3)]
            accessors.append(acc)
            attrs[key] = len(accessors) - 1
        idx = struct.pack('<%dH' % count, *range(count))
        accessors.append({'bufferView': push(idx, 34963), 'componentType': 5123,
                          'count': count, 'type': 'SCALAR'})
        return {'attributes': attrs, 'indices': len(accessors) - 1, 'material': material}

    def add_mesh(name, mesh):
        groups = {}
        for t in mesh.tris:
            groups.setdefault(material_for(mesh.kit, t[0]), []).append(t)
        prims = [add_primitive(ts, m) for m, ts in sorted(groups.items())]
        meshes.append({'name': name, 'primitives': prims})
        return len(meshes) - 1

    def add_node(n):
        i = len(nodes)
        nodes.append({'name': n.name})
        if n.mesh is not None:
            nodes[i]['mesh'] = add_mesh(n.name, n.mesh)
        if n.translation:
            nodes[i]['translation'] = list(n.translation)
        if n.children:
            nodes[i]['children'] = [add_node(c) for c in n.children]
        return i

    add_node(root)
    while len(blob) % 4:
        blob.append(0)
    gltf = {
        'asset': {'generator': 'Omega tools/modelgen', 'version': '2.0'},
        'extensionsUsed': ['KHR_texture_transform'],
        'scene': 0,
        'scenes': [{'nodes': [0], 'name': root.name}],
        'nodes': nodes,
        'meshes': meshes,
        'materials': materials,
        'textures': textures,
        'images': images,
        # trilinear minification, linear magnification, repeat wrap (glTF default)
        'samplers': [{'magFilter': 9729, 'minFilter': 9987, 'wrapS': 10497, 'wrapT': 10497}],
        'accessors': accessors,
        'bufferViews': views,
        'buffers': [{'byteLength': len(blob)}],
    }
    js = json.dumps(gltf, separators=(',', ':')).encode()
    js += b' ' * (-len(js) % 4)
    total = 12 + 8 + len(js) + 8 + len(blob)
    with open(path, 'wb') as f:
        f.write(struct.pack('<4sII', b'glTF', 2, total))
        f.write(struct.pack('<I4s', len(js), b'JSON') + js)
        f.write(struct.pack('<I4s', len(blob), b'BIN\x00') + bytes(blob))
