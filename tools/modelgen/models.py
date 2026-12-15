"""Model definitions. Run `python3 tools/modelgen/generate.py` to (re)build them.

Each builder returns a lowpoly.Node tree. Props are a single node with one
mesh (like tree.glb / rock-large.glb); animals follow the Kenney animal layout
`animal-x -> root -> body(+head, tail), leg-*` with pivots in the node
translations so the parts can be animated later.

Surface names that appear in lowpoly.TEXTURED_* (bark, leaves, stone, wool,
...) are textured; any other name is a palette colour, used for small details.
"""
import math
import random

from lowpoly import ANIMALS, PROPS, Mesh, Node, flat, gradient_y, rot_y, rot_z


def P():
    return Mesh(PROPS)


def A():
    return Mesh(ANIMALS)


# ---------------------------------------------------------------------------
# Trees

def trunk(m, height, r0, r1, rng, color='bark', sides=6, lean=(0.0, 0.0)):
    m.rings([(0.0, r0, r0, 0.0, 0.0),
             (height, r1, r1, lean[0], lean[1])], sides, color,
            rot=rng.uniform(0, math.pi), shade=gradient_y(0, height, 0.25, 0.85))
    return m


def tree_pine(snow=False, seed=3):
    rng = random.Random(seed)
    m = trunk(P(), 0.7, 0.13, 0.10, rng)
    tiers = [(0.45, 0.95, 1.35), (1.05, 0.75, 1.15), (1.6, 0.52, 0.95)]
    total_top = 1.6 + 0.95
    for i, (y, r, h) in enumerate(tiers):
        rot = rng.uniform(0, math.pi)
        shade = gradient_y(0.4, total_top, 0.05, 0.95)
        if not snow:
            m.rings([(y, r), (y + h * 0.18, r * 0.9), (y + h, 0.0)], 7, 'pine-needles',
                    rot=rot, jitter=0.08, rng=rng, shade=shade)
        else:
            # same cone, top 45% painted as a snow cap
            cut = 0.55
            m.rings([(y, r), (y + h * 0.18, r * 0.9), (y + h * cut, r * (1 - cut) * 1.04)], 7,
                    'pine-needles', rot=rot, rng=rng, shade=shade)
            m.rings([(y + h * cut, r * (1 - cut) * 1.04), (y + h, 0.0)], 7, 'snow',
                    rot=rot, rng=rng, shade=gradient_y(y + h * cut, y + h, 0.0, 0.35))
            # a skirt of snow drooping over the tier edge
            m.rings([(y + h * 0.13, r * 0.97), (y + h * 0.2, r * 0.86), (y + h * 0.22, r * 0.8)],
                    7, 'snow', rot=rot, rng=rng)
    return Node('tree-pine-snow' if snow else 'tree-pine', m)


def tree_autumn(seed=11):
    rng = random.Random(seed)
    m = trunk(P(), 1.05, 0.14, 0.09, rng, lean=(0.04, -0.02))
    # a couple of stub branches
    for ang, h in ((0.6, 0.75), (2.9, 0.88)):
        d = rot_y((0.32, 0.0, 0.0), ang)
        m.rings([(h, 0.05, 0.05, 0, 0), (h + 0.28, 0.03, 0.03, d[0], d[2])], 5, 'bark')
    m.blob((0.0, 1.62, 0.0), (0.72, 0.66, 0.72), 'leaves-autumn', jitter=0.12, rng=rng)
    m.blob((0.33, 1.38, 0.18), (0.42, 0.38, 0.42), 'leaves-autumn', jitter=0.12, rng=rng)
    m.blob((-0.3, 1.45, -0.22), (0.45, 0.4, 0.45), 'leaves-autumn', jitter=0.12, rng=rng)
    return Node('tree-autumn', m)


def tree_oak(seed=17):
    rng = random.Random(seed)
    m = trunk(P(), 0.95, 0.2, 0.13, rng, sides=7)
    for ang, h in ((0.2, 0.7), (2.3, 0.8), (4.2, 0.75)):
        d = rot_y((0.42, 0.0, 0.0), ang)
        m.rings([(h, 0.08, 0.08, 0, 0), (h + 0.42, 0.04, 0.04, d[0], d[2])], 5, 'bark')
    for c, r in (((0.0, 1.55, 0.0), (0.8, 0.6, 0.8)), ((0.45, 1.3, 0.2), (0.5, 0.42, 0.5)),
                 ((-0.42, 1.32, 0.15), (0.5, 0.42, 0.5)), ((0.05, 1.35, -0.45), (0.5, 0.42, 0.5)),
                 ((0.1, 1.95, 0.05), (0.5, 0.4, 0.5))):
        m.blob(c, r, 'leaves', jitter=0.12, rng=rng)
    return Node('tree-oak', m)


def tree_birch(seed=5):
    rng = random.Random(seed)
    m = P()
    h = 1.6
    m.rings([(0.0, 0.1), (h, 0.065)], 7, 'birch-bark', rot=0.3)
    m.blob((0.0, 1.9, 0.0), (0.5, 0.75, 0.5), 'leaves-yellow', subdiv=1, jitter=0.1, rng=rng)
    m.blob((0.12, 1.45, 0.1), (0.35, 0.35, 0.35), 'leaves-yellow', jitter=0.1, rng=rng)
    return Node('tree-birch', m)


# ---------------------------------------------------------------------------
# Small vegetation

def bush(seed=7, berries=False):
    rng = random.Random(seed)
    m = P()
    puffs = [((0.0, 0.32, 0.0), 0.42), ((0.32, 0.24, 0.12), 0.3), ((-0.28, 0.22, -0.1), 0.3),
             ((0.05, 0.22, -0.3), 0.27)]
    for c, r in puffs:
        m.blob(c, (r, r * 0.85, r), 'leaves', jitter=0.14, rng=rng, floor=0.0)
    if berries:
        for _ in range(9):
            a = rng.uniform(0, 2 * math.pi)
            el = rng.uniform(0.15, 0.9)
            c, r = puffs[rng.randrange(len(puffs))]
            d = (math.cos(a) * math.cos(el), math.sin(el), math.sin(a) * math.cos(el))
            p = (c[0] + d[0] * r * 0.92, c[1] + d[1] * r * 0.8, c[2] + d[2] * r * 0.92)
            m.blob(p, (0.05, 0.05, 0.05), 'red', subdiv=0, jitter=0.0, rng=rng, shade=flat(0.2))
    return Node('bush-berries' if berries else 'bush', m)


def mushroom(seed=2):
    rng = random.Random(seed)
    m = P()
    m.rings([(0.0, 0.07), (0.16, 0.06), (0.22, 0.055)], 6, 'mushroom-stem')
    m.rings([(0.19, 0.12), (0.2, 0.2), (0.26, 0.19), (0.33, 0.12), (0.36, 0.0)], 8, 'mushroom-cap',
            bottom='mushroom-stem')
    # a smaller one leaning against it
    lean = lambda p: (0.17 + rot_z(p, -0.35)[0], rot_z(p, -0.35)[1], 0.1 + p[2])
    m.rings([(0.0, 0.04), (0.12, 0.035)], 6, 'mushroom-stem', xform=lean)
    m.rings([(0.11, 0.07), (0.12, 0.11), (0.16, 0.1), (0.2, 0.0)], 7, 'mushroom-cap',
            bottom='mushroom-stem', xform=lean)
    return Node('mushroom', m)


def flowers(seed=9):
    rng = random.Random(seed)
    m = P()
    colors = ['pink', 'yellow', 'purple', 'white', 'coral']
    for i in range(6):
        a = i * 2.4 + rng.uniform(-0.3, 0.3)
        r = 0.08 + 0.2 * (i / 6)
        x, z = math.cos(a) * r, math.sin(a) * r
        h = rng.uniform(0.2, 0.34)
        m.rings([(0.0, 0.012, 0.012, x, z), (h, 0.01, 0.01, x * 1.1, z * 1.1)], 4, 'leaf',
                shade=gradient_y(0, h, 0.3, 0.9))
        c = (x * 1.1, h, z * 1.1)
        col = colors[i % len(colors)]
        for k in range(5):
            pa = k * 2 * math.pi / 5 + a
            m.blob((c[0] + math.cos(pa) * 0.04, c[1], c[2] + math.sin(pa) * 0.04),
                   (0.035, 0.012, 0.035), col, subdiv=0, jitter=0.0, shade=flat(0.15))
        m.blob(c, (0.022, 0.022, 0.022), 'yellow' if col != 'yellow' else 'orange', subdiv=0,
               jitter=0.0, shade=flat(0.6))
    # a leafy tuft at the base
    for i in range(5):
        a = i * 2 * math.pi / 5
        tip = (math.cos(a) * 0.18, 0.08, math.sin(a) * 0.18)
        m.rings([(0.0, 0.03, 0.03, 0, 0), (0.1, 0.0, 0.0, tip[0], tip[2])], 3, 'leaf',
                rot=a, shade=flat(0.5))
    return Node('flowers', m)


# ---------------------------------------------------------------------------
# Wood

def stump(seed=4):
    rng = random.Random(seed)
    m = P()
    m.rings([(0.0, 0.3), (0.08, 0.26), (0.34, 0.24)], 9, 'bark', top='wood-end',
            rot=0.2, jitter=0.04, rng=rng)
    for i in range(4):
        a = i * math.pi / 2 + 0.5
        d = rot_y((1.0, 0.0, 0.0), a)
        # roots: wedge from the trunk down to the ground
        root = [(d[0] * 0.22, 0.17, d[2] * 0.22), (d[0] * 0.45, 0.0, d[2] * 0.45)]
        side = rot_y((0.0, 0.0, 0.07), a)
        a0 = (root[0][0] + side[0], 0.0, root[0][2] + side[2])
        a1 = (root[0][0] - side[0], 0.0, root[0][2] - side[2])
        m.tri(a0, root[0], root[1], 'bark', outward=(0, 0.1, 0))
        m.tri(a1, root[1], root[0], 'bark', outward=(0, 0.1, 0))
    return Node('stump', m)


def log(seed=6):
    rng = random.Random(seed)
    length, r = 1.3, 0.17
    # build along +Y, then lay it along X so it rests on the ground
    lay = lambda p: (p[1] - length / 2, r + p[0], p[2])
    m = P()
    m.rings([(0.0, r), (length, r * 0.94)], 9, 'bark', top='wood-end', bottom='wood-end',
            rot=math.pi / 8, jitter=0.03, rng=rng, xform=lay)
    # a small broken-off branch stub
    m.rings([(0.0, 0.05, 0.05, 0, 0), (0.18, 0.035, 0.035, 0.05, 0.0)], 5, 'bark',
            top='wood-end', xform=lambda p: (0.2 + p[0], r * 1.8 + p[1] * 0.9, p[2] + 0.06))
    return Node('log', m)


def fence(seed=8):
    m = P()
    width = 1.0
    for x in (-width / 2 + 0.06, width / 2 - 0.06):
        m.box((x - 0.06, 0.0, -0.06), (x + 0.06, 0.62, 0.06), 'planks', grain_along_y=True)
        # pointed cap
        m.rings([(0.62, 0.085, 0.085, x, 0.0), (0.72, 0.0, 0.0, x, 0.0)], 4, 'planks',
                rot=math.pi / 4)
    for y in (0.22, 0.46):
        m.box((-width / 2, y, -0.025), (width / 2, y + 0.09, 0.025), 'planks')
    return Node('fence', m)


# ---------------------------------------------------------------------------
# Rocks

def rock_tall(seed=21):
    rng = random.Random(seed)
    m = P()
    m.blob((0.0, 0.45, 0.0), (0.52, 0.55, 0.45), 'stone', subdiv=1, jitter=0.12, rng=rng,
           floor=0.0)
    m.blob((0.06, 1.05, -0.04), (0.34, 0.45, 0.3), 'stone', subdiv=1, jitter=0.14, rng=rng)
    return Node('rock-tall', m)


def rock_pile(seed=33):
    rng = random.Random(seed)
    m = P()
    for c, r in (((0.0, 0.0, 0.0), 0.34), ((0.4, 0.0, 0.15), 0.22), ((-0.25, 0.0, 0.32), 0.18),
                 ((0.15, 0.0, -0.35), 0.15), ((-0.38, 0.0, -0.15), 0.13)):
        m.blob((c[0], r * 0.55, c[2]), (r, r * 0.9, r * 0.95), 'stone', subdiv=1, jitter=0.15,
               rng=rng, floor=0.0)
    return Node('rock-pile', m)


# ---------------------------------------------------------------------------
# Animals

def animal_sheep(seed=12):
    """Kenney-style animal rig: root -> body(+head, tail), 4 legs.
    Chunky proportions like animal-cow.glb: short legs, boxy body. Faces +Z.
    Each leg's mesh hangs down from its hip pivot."""
    rng = random.Random(seed)
    leg_h = 0.24
    body_y = leg_h - 0.04

    body = A()
    body.box((-0.36, 0.0, -0.46), (0.36, 0.56, 0.46), 'wool')
    # fleece puffs breaking up the box silhouette
    for x in (-0.3, 0.3):
        for z in (-0.36, 0.0, 0.36):
            body.blob((x, 0.42, z), (0.16, 0.16, 0.18), 'wool', subdiv=1, jitter=0.12, rng=rng)
            body.blob((x * 1.08, 0.18, z), (0.12, 0.14, 0.16), 'wool', subdiv=1, jitter=0.12, rng=rng)
    for z in (-0.3, 0.05, 0.36):
        body.blob((0.0, 0.55, z), (0.24, 0.12, 0.2), 'wool', subdiv=1, jitter=0.12, rng=rng)

    head = A()
    head.box((-0.17, -0.2, 0.0), (0.17, 0.16, 0.3), 'fur-dark', taper=0.9)
    head.blob((0.0, 0.17, 0.08), (0.17, 0.09, 0.14), 'wool', subdiv=1, jitter=0.12, rng=rng)  # tuft
    for sx in (-1, 1):
        ear = A().box((0.0, -0.03, -0.055), (0.16, 0.03, 0.055), 'fur-dark')
        tilt = lambda p, sx=sx: (sx * (0.15 + rot_z(p, -0.45)[0]), 0.06 + rot_z(p, -0.45)[1],
                                 p[2] + 0.1)
        head.extend(ear.transformed(tilt, mirror=sx < 0))
        # eyes: white with a dark pupil, on the front face
        head.box((sx * 0.085 - 0.04, -0.02, 0.29), (sx * 0.085 + 0.04, 0.06, 0.305), 'white',
                 shade=flat(0.0))
        head.box((sx * 0.085 - 0.018, -0.01, 0.3), (sx * 0.085 + 0.018, 0.04, 0.312), 'charcoal',
                 shade=flat(0.9))
    head.box((-0.06, -0.15, 0.295), (0.06, -0.1, 0.31), 'rose', shade=flat(0.3))  # nose

    tail = A().blob((0.0, 0.0, -0.06), (0.1, 0.1, 0.1), 'wool', subdiv=1, jitter=0.1, rng=rng)

    def leg():
        lm = A()
        lm.box((-0.07, -leg_h, -0.07), (0.07, 0.0, 0.07), 'fur-dark')
        lm.box((-0.075, -leg_h, -0.075), (0.075, -leg_h + 0.05, 0.075), 'charcoal',
               shade=flat(0.8))  # hoof
        return lm

    body_node = Node('body', body, translation=(0.0, body_y, 0.0), children=[
        Node('head', head, translation=(0.0, 0.44, 0.42)),
        Node('tail', tail, translation=(0.0, 0.42, -0.5)),
    ])
    legs = [Node(n, leg(), translation=(x, leg_h, z)) for n, x, z in (
        ('leg-back-left', 0.22, -0.3), ('leg-back-right', -0.22, -0.3),
        ('leg-front-left', 0.22, 0.3), ('leg-front-right', -0.22, 0.3))]
    root = Node('root', children=[body_node] + legs)
    return Node('animal-sheep', children=[root])


# name -> (builder, output path relative to Demo/Resources/models)
MODELS = {
    'tree-pine':      (lambda: tree_pine(False), 'tree-pine.glb'),
    'tree-pine-snow': (lambda: tree_pine(True), 'tree-pine-snow.glb'),
    'tree-autumn':    (tree_autumn, 'tree-autumn.glb'),
    'tree-birch':     (tree_birch, 'tree-birch.glb'),
    'tree-oak':       (tree_oak, 'tree-oak.glb'),
    'bush':           (bush, 'bush.glb'),
    'bush-berries':   (lambda: bush(berries=True), 'bush-berries.glb'),
    'mushroom':       (mushroom, 'mushroom.glb'),
    'flowers':        (flowers, 'flowers.glb'),
    'stump':          (stump, 'stump.glb'),
    'log':            (log, 'log.glb'),
    'fence':          (fence, 'fence.glb'),
    'rock-tall':      (rock_tall, 'rock-tall.glb'),
    'rock-pile':      (rock_pile, 'rock-pile.glb'),
    'animal-sheep':   (animal_sheep, 'animals/animal-sheep.glb'),
}
