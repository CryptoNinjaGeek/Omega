#!/usr/bin/env python3
"""Generate `rooms_scene.json` for the Rooms demo: a maze of corridors on a
derelict space station, in the style of the 1979 film's freighter.

Layout (a 9 x 9 grid of 4 x 4 x 4 corridor cells, seeded, so it is the same
every run):

  * A maze of corridors (recursive backtracker plus a few extra openings,
    so there are loops as well as dead ends).
  * Cargo hold C: a 3 x 3 open hall in the middle with stacked crates.
  * The entry corridor: you start at its west end looking east down it into
    the hold. On its north wall a monitor shows a security camera in the
    hold, through a green CRT overlay.
  * Airlock 1 (north-west corner) and Airlock 2 (south-east corner): a pair
    of doorway portals. Walk into one and you come out of the other, on
    the far side of the station.
  * A crew washroom in a dead end, with a steel mirror on its end wall.
  * Crates in the dead ends, deck signs, hazard stripes at the airlocks.

Corridor walls are planes 5 cm in front of each cell boundary, so two cells
back to back never z-fight; collision is box colliders on the boundaries,
merged into long runs. Textures come from generate_textures.py.

Run from anywhere; writes rooms_scene.json next to this file.
"""

import json
import random
import zlib
from pathlib import Path

# ---------------------------------------------------------------- constants
# The player is a physics sphere of radius 0.55 x spawn height with the eye
# at its centre: spawning at y=2 gives a 1.1 radius (2.2 across), resting on
# the floor collider (top at 0.1) with the eye 1.2 above the floor.
CAM_Y = 2.0

COLS, ROWS = 9, 9
CELL = 4.0                    # corridor cells are 4 x 4 ...
HEIGHT = 4.0                  # ... x 4 high
SEED = 1979

WALL_INSET = 0.05             # wall planes sit this far inside their cell
DOOR_W, DOOR_H = 3.0, 3.5     # airlock doors
PORTAL_INSET = 0.1            # portal sits this far in front of its wall

# Wall and ceiling textures are 256x512 (one full-height panel). A plane
# repeats its texture every 2 units; stretching V by 2 maps one panel onto
# a 2 x 4 tile, so a 4 x 4 wall shows two panels side by side.
TALL_UV = [1.0, 0.5]
# The damaged wall texture is two panels wide (512x512): spread it once
# over the whole 4 x 4 wall.
WIDE_UV = [0.5, 0.5]

# Lighting. The ambient level is near black and fog swallows the distance,
# so what you see is what the station's own lights (and your flashlight)
# reach. Each surface lists the lights allowed to light it: the ones in its
# own corridor and connected cells nearby, so light never leaks through a
# wall (the engine has no shadows).
AMBIENT = [0.07, 0.075, 0.08, 1.0]
FOG = {"color": [0.006, 0.008, 0.01], "density": 0.075}
LIGHT_Y = HEIGHT - 0.4            # lamps hang just under the ceiling
LIGHT_REACH = 2                   # cells (through openings) a lamp reaches

# kind: colour, strength, range, attenuation (linear, quadratic), pattern
LIGHT_KINDS = {
    "work":    ([0.78, 0.9, 0.84], 3.0, 7.0, (0.15, 0.12), None),
    "failing": ([0.78, 0.9, 0.84], 3.0, 7.0, (0.15, 0.12),
                {"pattern": "flicker", "rate": 0.5, "min": 0.04}),
    "damaged": ([1.0, 0.52, 0.22], 3.2, 6.0, (0.2, 0.18),
                {"pattern": "dying", "rate": 1.1, "min": 0.03}),
    "alarm":   ([1.0, 0.07, 0.04], 3.2, 8.0, (0.12, 0.08),
                {"pattern": "pulse", "rate": 0.45, "min": 0.05}),
    "beacon":  ([1.0, 0.55, 0.1], 3.0, 6.5, (0.18, 0.15),
                {"pattern": "pulse", "rate": 0.9, "min": 0.15}),
    "strobe":  ([0.85, 0.92, 1.0], 4.0, 7.5, (0.15, 0.12),
                {"pattern": "strobe", "rate": 0.6, "min": 0.0}),
    "screen":  ([0.25, 1.0, 0.4], 1.2, 3.5, (0.3, 0.45), None),
}

HOLD = {(c, r) for c in range(3, 6) for r in range(3, 6)}
ENTRY = [(0, 4), (1, 4), (2, 4)]           # straight corridor into the hold
START = (0, 4)
AIRLOCK_1 = (0, 0)                          # door in its west wall
AIRLOCK_2 = (COLS - 1, ROWS - 1)            # door in its east wall

T = ":/station/textures/"
TEXTURES = {
    "wall":        T + "wall_padded.png",
    "wall_pipes":  T + "wall_pipes.png",
    "wall_hazard": T + "wall_hazard.png",
    "wall_damaged": T + "wall_damaged.png",
    "ceil_dead":   T + "ceiling_dead.png",
    "floor":       T + "floor_grate.png",
    "floor_hold":  T + "floor_plate.png",
    "ceil_light":  T + "ceiling_light.png",
    "ceil_hatch":  T + "ceiling_hatch.png",
    "crate_olive": T + "crate_olive.png",
    "crate_steel": T + "crate_steel.png",
    "crate_hazard": T + "crate_hazard.png",
    "metal":       T + "metal_dark.png",
    "stripes":     T + "hazard_stripes.png",
    "bezel":       T + "bezel.png",
    "sign_airlock_1": T + "sign_airlock_1.png",
    "sign_airlock_2": T + "sign_airlock_2.png",
    "sign_cargo":  T + "sign_cargo.png",
    "sign_deck":   T + "sign_deck.png",
    "sign_wash":   T + "sign_wash.png",
    "sign_mother": T + "sign_mother.png",
}
CRT_OVERLAY = ":/station/overlays/crt.png"

# Cell sides: plane rotation and outward direction. The loader composes
# rotations as Rx * Ry * Rz, so [90, 0, c] spins the plane by c about its
# normal, then stands it up; the normal ends up at (-sin c, 0, cos c) and
# the texture stays upright as seen from inside (see Castle's generator).
#   side: (yaw c, outward unit vector (x, z), wall runs along X?)
SIDES = {
    "N": (0.0,   (0.0, -1.0), True),
    "S": (180.0, (0.0,  1.0), True),
    "E": (90.0,  (1.0,  0.0), False),
    "W": (-90.0, (-1.0, 0.0), False),
}
STEP = {"N": (0, -1), "S": (0, 1), "E": (1, 0), "W": (-1, 0)}
OPPOSITE = {"N": "S", "S": "N", "E": "W", "W": "E"}


def r(v):
    return [round(x, 4) for x in v]


def centre(cell):
    c, row = cell
    return c * CELL, row * CELL


# ---------------------------------------------------------------- the maze
def edge(cell, side):
    """Key of the boundary on `side` of `cell`: ('v', c, r) is the vertical
    line west of column c, ('h', c, r) the horizontal one north of row r."""
    c, row = cell
    return {"N": ("h", c, row), "S": ("h", c, row + 1),
            "W": ("v", c, row), "E": ("v", c + 1, row)}[side]


def in_grid(cell):
    return 0 <= cell[0] < COLS and 0 <= cell[1] < ROWS


def neighbour(cell, side):
    dx, dz = STEP[side]
    return (cell[0] + dx, cell[1] + dz)


def generate_maze(rng):
    """Returns the set of open edges."""
    open_edges = set()
    # The hold is one open hall; the entry corridor runs straight into it.
    for cell in HOLD:
        for side in "ES":
            n = neighbour(cell, side)
            if n in HOLD:
                open_edges.add(edge(cell, side))
    for a, b in zip(ENTRY, ENTRY[1:] + [(3, 4)]):
        open_edges.add(edge(a, "E"))
    # Keep the entry corridor's side walls (the monitor hangs on one).
    locked = {edge(cell, s) for cell in ENTRY for s in "NS"}

    visited = set(HOLD) | set(ENTRY)
    stack = [(3, 3)]
    while len(visited) < COLS * ROWS:
        if not stack:
            frontier = [c for c in visited for s in "NSEW"
                        if in_grid(neighbour(c, s))
                        and neighbour(c, s) not in visited
                        and edge(c, s) not in locked]
            stack.append(rng.choice(sorted(frontier)))
        cell = stack[-1]
        options = [s for s in "NSEW"
                   if in_grid(neighbour(cell, s))
                   and neighbour(cell, s) not in visited
                   and edge(cell, s) not in locked]
        if not options:
            stack.pop()
            continue
        side = rng.choice(options)
        nxt = neighbour(cell, side)
        open_edges.add(edge(cell, side))
        visited.add(nxt)
        stack.append(nxt)

    # A few extra openings so the maze has loops, not just one path.
    interior = sorted(
        e for e in ({edge((c, row), s) for c in range(COLS)
                     for row in range(ROWS) for s in "ES"
                     if in_grid(neighbour((c, row), s))})
        if e not in open_edges and e not in locked)
    for e in rng.sample(interior, 7):
        open_edges.add(e)
    return open_edges


def open_sides(cell, open_edges):
    return [s for s in "NSEW" if edge(cell, s) in open_edges]


# --------------------------------------------------------------- primitives
def plane(name, position, rotation, half, texture, uv=None):
    obj = {
        "type": "plane",
        "name": name,
        "position": r(position),
        "size": half,
        "textures": [texture],
        "material": "default",
        "physics": {"enabled": False},
    }
    if rotation is not None:
        obj["rotation"] = rotation
    if uv is not None:
        obj["uvScale"] = uv
    return obj


def collider(name, centre_pos, dims):
    """Invisible static box collider with full dimensions `dims`."""
    return {
        "type": "box",
        "name": name,
        "position": r(centre_pos),
        "size": 0.5,                       # unit cube, sized by scale
        "scale": r(dims),
        "textures": ["metal"],
        "material": "default",
        "visible": False,
        "physics": {"enabled": True, "bodyType": "STATIC",
                    "colliderType": "BOX"},
    }


def slab(name, centre_pos, dims, texture):
    """Static scenery box, no collision."""
    return {
        "type": "box",
        "name": name,
        "position": r(centre_pos),
        "size": 0.5,
        "scale": r(dims),
        "textures": [texture],
        "material": "default",
        "physics": {"enabled": False},
    }


def crate(name, position, size, texture, loose=False):
    """A crate: `size` is the half extent. Stacked crates are static (you
    bump into them); loose ones are dynamic and can be pushed around."""
    obj = {
        "type": "box",
        "name": name,
        "position": r(position),
        "size": 0.5,
        "scale": r([2 * size] * 3),
        "textures": [texture],
        "material": "default",
        "physics": {"enabled": True, "bodyType": "STATIC",
                    "colliderType": "BOX"},
    }
    if loose:
        obj["size"] = size
        del obj["scale"]
        del obj["physics"]                 # the loader's default: dynamic
    return obj


def on_wall(cell, side, lateral, y, out, inset=WALL_INSET):
    """A point on the inside face of `side` of `cell`: `lateral` along the
    wall (+X for N/S walls, +Z for E/W walls), `out` towards the cell."""
    cx, cz = centre(cell)
    _, (ox, oz), along_x = SIDES[side]
    d = CELL / 2 - inset - out
    if along_x:
        return [cx + lateral, y, cz + oz * d]
    return [cx + ox * d, y, cz + lateral]


def wall_dims(side, length, h, thick):
    return [length, h, thick] if SIDES[side][2] else [thick, h, length]


def inward(side):
    _, (ox, oz), _ = SIDES[side]
    return [-ox, 0.0, -oz]


# ------------------------------------------------------------------ shells
def cell_surfaces(cell, open_edges, wall_tex, floor_tex, ceiling_tex):
    c, row = cell
    cx, cz = centre(cell)
    name = f"c{c}{row}"
    sides = open_sides(cell, open_edges)
    objs = [plane(f"{name}_floor", [cx, 0.0, cz], None, CELL / 2, floor_tex)]
    # Ceiling: a light strip where a lamp works, a dead one or a hatch
    # elsewhere; turn the strip to run along the corridor.
    along_x = set(sides) <= {"E", "W"} and sides
    objs.append(plane(f"{name}_ceiling", [cx, HEIGHT, cz],
                      [180.0, 90.0 if along_x else 0.0, 0.0], CELL / 2,
                      ceiling_tex(cell), uv=TALL_UV))
    for side in "NSEW":
        if side in sides:
            continue
        yaw = SIDES[side][0]
        objs.append(plane(f"{name}_wall_{side}",
                          on_wall(cell, side, 0.0, HEIGHT / 2, 0.0),
                          [90.0, 0.0, yaw], CELL / 2, wall_tex(cell, side),
                          uv=WIDE_UV if wall_tex(cell, side) == "wall_damaged"
                          else TALL_UV))
    return objs


def wall_colliders(open_edges, doors):
    """Box colliders on every closed boundary, merged into straight runs;
    door edges get a door-sized gap and a sill outside it."""
    t = 0.2
    objs = []
    closed = {}
    for c in range(COLS + 1):
        for row in range(ROWS + 1):
            for kind in "vh":
                e = (kind, c, row)
                if e in open_edges or e in doors:
                    continue
                if kind == "v" and row < ROWS:
                    closed[e] = True
                if kind == "h" and c < COLS:
                    closed[e] = True
    # vertical lines (x = const), runs along z
    for c in range(COLS + 1):
        row = 0
        while row < ROWS:
            if ("v", c, row) not in closed:
                row += 1
                continue
            start = row
            while row < ROWS and ("v", c, row) in closed:
                row += 1
            x = (c - 0.5) * CELL
            z0, z1 = (start - 0.5) * CELL, (row - 0.5) * CELL
            objs.append(collider(f"wall_v{c}_{start}",
                                 [x, HEIGHT / 2, (z0 + z1) / 2],
                                 [t, HEIGHT, z1 - z0 + t]))
    for row in range(ROWS + 1):
        c = 0
        while c < COLS:
            if ("h", c, row) not in closed:
                c += 1
                continue
            start = c
            while c < COLS and ("h", c, row) in closed:
                c += 1
            z = (row - 0.5) * CELL
            x0, x1 = (start - 0.5) * CELL, (c - 0.5) * CELL
            objs.append(collider(f"wall_h{row}_{start}",
                                 [(x0 + x1) / 2, HEIGHT / 2, z],
                                 [x1 - x0 + t, HEIGHT, t]))
    # Door walls: blocks left, right and above the gap, and a sill beyond
    # it (walking through lands you just behind the far portal).
    for (cell, side) in doors.values():
        solid = CELL / 2 - DOOR_W / 2
        for part, lateral in (("l", -(DOOR_W + solid) / 2),
                              ("r", (DOOR_W + solid) / 2)):
            objs.append(collider(f"door_{cell[0]}{cell[1]}_{part}",
                                 on_wall(cell, side, lateral, HEIGHT / 2,
                                         -t / 2, inset=0.0),
                                 wall_dims(side, solid + t, HEIGHT, t)))
        objs.append(collider(f"door_{cell[0]}{cell[1]}_top",
                             on_wall(cell, side, 0.0,
                                     DOOR_H + (HEIGHT - DOOR_H) / 2, -t / 2,
                                     inset=0.0),
                             wall_dims(side, DOOR_W, HEIGHT - DOOR_H, t)))
        objs.append(collider(f"door_{cell[0]}{cell[1]}_sill",
                             on_wall(cell, side, 0.0, 0.0, -1.0, inset=0.0),
                             wall_dims(side, DOOR_W, 0.2, 2.0)))
    # One floor under the whole station: top at 0.1, like the other demos.
    objs.append(collider("deck", [(COLS - 1) * CELL / 2, -0.1,
                                  (ROWS - 1) * CELL / 2],
                         [COLS * CELL + 8, 0.4, ROWS * CELL + 8]))
    return objs


# ----------------------------------------------------------------- features
def sign(name, cell, side, lateral, y, texture, w=1.6, h=0.8):
    """A sign plate on a wall, 2 cm proud of it."""
    return slab(name, on_wall(cell, side, lateral, y, 0.02),
                wall_dims(side, w, h, 0.04), texture)


def airlock(pid, dest, cell, side, label_tex):
    """Doorway portal in `side` of `cell`, with a hazard-striped frame."""
    objs = []
    post = 0.3
    for part, lateral in (("l", -(DOOR_W + post) / 2),
                          ("r", (DOOR_W + post) / 2)):
        objs.append(slab(f"{pid}_post_{part}",
                         on_wall(cell, side, lateral, DOOR_H / 2, 0.08),
                         wall_dims(side, post, DOOR_H, 0.16), "stripes"))
    objs.append(slab(f"{pid}_lintel",
                     on_wall(cell, side, 0.0, DOOR_H + 0.15, 0.08),
                     wall_dims(side, DOOR_W + 2 * post, 0.3, 0.16),
                     "stripes"))
    # The sign goes on the wall to the right of the door, seen from inside.
    right = {"N": "E", "S": "W", "E": "S", "W": "N"}[side]
    objs.append(sign(f"{pid}_sign", cell, right, 0.0, 2.6, label_tex))
    portal = {
        "id": pid,
        "name": pid.replace("_", " ").title(),
        "type": "doorway",
        "position": r(on_wall(cell, side, 0.0, DOOR_H / 2,
                              PORTAL_INSET - WALL_INSET)),
        "normal": inward(side),
        "width": DOOR_W,
        "height": DOOR_H,
        "destination": dest,
        "passable": True,
        "open": True,
        "mirrorOverlay": False,
        "enabled": True,
        "visible": True,
        "framebuffer": {"width": 1024, "height": 1024},
    }
    return objs, portal


def washroom_mirror(cell, side):
    """A steel mirror on the end wall of a dead end, in a dark metal frame,
    with the WASH sign above it."""
    w, h, lift = 2.0, 2.2, 0.9
    cy = lift + h / 2
    t = 0.12
    objs = [
        slab("wash_frame_top", on_wall(cell, side, 0.0, cy + h / 2 + t / 2,
                                       0.04),
             wall_dims(side, w + 2 * t, t, 0.08), "metal"),
        slab("wash_frame_bottom", on_wall(cell, side, 0.0,
                                          cy - h / 2 - t / 2, 0.04),
             wall_dims(side, w + 2 * t, t, 0.08), "metal"),
        slab("wash_frame_l", on_wall(cell, side, -w / 2 - t / 2, cy, 0.04),
             wall_dims(side, t, h, 0.08), "metal"),
        slab("wash_frame_r", on_wall(cell, side, w / 2 + t / 2, cy, 0.04),
             wall_dims(side, t, h, 0.08), "metal"),
        sign("wash_sign", cell, side, 0.0, 3.55, "sign_wash", 1.2, 0.5),
    ]
    portal = {
        "id": "wash_mirror",
        "name": "Washroom mirror",
        "type": "mirror",
        "position": r(on_wall(cell, side, 0.0, cy, 0.06)),
        "normal": inward(side),
        "width": w,
        "height": h,
        "destination": "wash_mirror",
        "passable": False,
        "open": True,
        "mirrorOverlay": True,
        "mirrorIntensity": 0.3,
        "mirrorTint": [0.75, 0.85, 0.8],
        "enabled": True,
        "visible": True,
        "framebuffer": {"width": 1024, "height": 1024},
    }
    return objs, portal


def monitor(cell, side):
    """A monitor on the entry corridor's wall showing a camera up in a
    corner of the cargo hold, behind a green CRT overlay."""
    w, h = 2.4, 1.5                          # 16:10, matches the framebuffer
    cy = 2.15
    b = 0.16
    objs = [
        slab("monitor_bezel", on_wall(cell, side, 0.0, cy, 0.04),
             wall_dims(side, w + 2 * b, h + 2 * b, 0.08), "bezel"),
        sign("monitor_sign", cell, side, 0.0, 3.55, "sign_mother", 1.2, 0.5),
    ]
    hx0, hz0 = centre((3, 3))
    hx1, hz1 = centre((5, 5))
    portal = {
        "id": "hold_monitor",
        "name": "Cargo hold camera",
        "type": "screen",
        "position": r(on_wall(cell, side, 0.0, cy, 0.09)),
        "normal": inward(side),
        "width": w,
        "height": h,
        "camera": {
            # high in the hold's north-east corner, looking across it
            "position": r([hx1 + 1.6, 3.6, hz0 - 1.6]),
            "target": r([hx0 - 0.5, 0.8, hz1 + 0.5]),
            "fov": 80.0,
        },
        "passable": False,
        "open": True,
        "enabled": True,
        "visible": True,
        "framebuffer": {"width": 1024, "height": 640},
        "overlay": {"texture": CRT_OVERLAY, "opacity": 0.85},
    }
    return objs, portal


def hold_cargo(rng):
    """Stacks of crates in the cargo hold, leaving lanes between them."""
    x0, z0 = centre((3, 3))
    x1, z1 = centre((5, 5))
    kinds = ["crate_olive", "crate_steel", "crate_hazard"]
    objs = []
    stacks = [  # (x, z, footprint cols, rows, height)
        (x0 - 0.6, z0 - 0.6, 2, 2, 2),
        (x1 + 0.6, z1 + 0.6, 2, 1, 3),
        (x1 + 0.6, z0 - 0.6, 1, 2, 2),
        (x0 - 0.6, z1 + 0.6, 1, 1, 1),
        ((x0 + x1) / 2 + 2.0, (z0 + z1) / 2 - 1.5, 1, 1, 2),
    ]
    s = 0.7                                   # crate half extent
    for k, (sx, sz, nx, nz, nh) in enumerate(stacks):
        for i in range(nx):
            for j in range(nz):
                for lvl in range(nh - (1 if (i + j) % 2 else 0)):
                    objs.append(crate(
                        f"hold_crate_{k}_{i}{j}{lvl}",
                        [sx + (i - (nx - 1) / 2) * 2 * s * 1.02,
                         s + lvl * 2 * s,
                         sz + (j - (nz - 1) / 2) * 2 * s * 1.02],
                        s, rng.choice(kinds)))
    # a few loose ones to push about
    for k, (dx, dz) in enumerate([(-1.0, 2.2), (2.6, 1.0), (0.4, -2.4)]):
        objs.append(crate(f"hold_loose_{k}",
                          [(x0 + x1) / 2 + dx, 0.45, (z0 + z1) / 2 + dz],
                          0.4, rng.choice(kinds), loose=True))
    return objs


# ---------------------------------------------------------------- lighting
def plan_lights(rng, open_edges, wash, monitor_cell):
    """Place the station's lamps. Returns (lights, damaged) where lights is a
    list of (id, kind, cell, position) and damaged maps a cell to the wall
    side that is torn open."""
    cells = [(c, row) for row in range(ROWS) for c in range(COLS)]
    lights = []
    damaged = {}
    taken = set()

    def add(kind, cell, pos=None):
        if pos is None:
            cx, cz = centre(cell)
            pos = [cx, LIGHT_Y, cz]
        lights.append((f"{kind}_{len(lights)}", kind, cell, pos))
        taken.add(cell)

    # The entry corridor: you start in the dark, the monitor glows green,
    # and the lamp beyond it is failing.
    add("screen", monitor_cell, on_wall(monitor_cell, "N", 0.0, 2.2, 0.6))
    add("failing", ENTRY[2])
    # Airlock beacons
    for cell in (AIRLOCK_1, AIRLOCK_2):
        add("beacon", cell)
    # The hold: two working lamps, one failing, a red alarm over it all.
    add("work", (3, 3)); add("work", (5, 5)); add("failing", (5, 3))
    add("alarm", (4, 4))
    # The washroom strobes.
    add("strobe", wash)

    free = [c for c in cells if c not in taken and c not in HOLD
            and c not in ENTRY]
    junctions = [c for c in free if len(open_sides(c, open_edges)) >= 3]
    for cell in rng.sample(junctions, min(3, len(junctions))):
        add("alarm", cell)
    # Damaged spots: a torn wall with a sputtering light in front of it.
    corridors = [c for c in free if c not in taken
                 and len(open_sides(c, open_edges)) <= 2]
    for cell in rng.sample(corridors, 5):
        side = rng.choice([s for s in "NSEW"
                           if s not in open_sides(cell, open_edges)])
        damaged[cell] = side
        add("damaged", cell, on_wall(cell, side, 0.0, 2.6, 0.7))
    # Ordinary corridor lamps, some failing, leaving dark stretches.
    rest = [c for c in free if c not in taken]
    for cell in rng.sample(rest, len(rest) * 3 // 10):
        add("failing" if rng.random() < 0.45 else "work", cell)
    return lights, damaged


def light_json(lid, kind, pos):
    colour, strength, reach, (lin, quad), anim = LIGHT_KINDS[kind]
    light = {
        "id": lid,
        "type": "point",
        "position": r(pos),
        "ambient": r([c * 0.06 for c in colour]),
        "diffuse": r([c * strength for c in colour]),
        "specular": r([c * 0.5 for c in colour]),
        "constant": 1.0,
        "linear": lin,
        "quadratic": quad,
        "range": reach,
    }
    if anim:
        light["animation"] = dict(anim, seed=zlib.crc32(lid.encode()) % 9973)
    return light


def reachable_cells(cell, open_edges, depth):
    """Cells within `depth` steps through openings (the hold counts as one
    room: its cells are all mutually reachable)."""
    seen = {cell}
    frontier = [cell]
    for _ in range(depth):
        nxt = []
        for c in frontier:
            for side in open_sides(c, open_edges):
                n = neighbour(c, side)
                if in_grid(n) and n not in seen:
                    seen.add(n)
                    nxt.append(n)
        frontier = nxt
    if cell in HOLD or seen & HOLD:
        seen |= HOLD
    return seen


def cell_of(position):
    c = min(COLS - 1, max(0, round(position[0] / CELL)))
    row = min(ROWS - 1, max(0, round(position[2] / CELL)))
    return (c, row)


# ------------------------------------------------------------------- build
def build():
    rng = random.Random(SEED)
    open_edges = generate_maze(rng)

    cells = [(c, row) for row in range(ROWS) for c in range(COLS)]
    dead_ends = [cell for cell in cells
                 if len(open_sides(cell, open_edges)) == 1
                 and cell not in (AIRLOCK_1, AIRLOCK_2, START)
                 and cell not in HOLD]
    # The washroom is the dead end farthest from the start.
    sx, sz = START
    wash = max(dead_ends, key=lambda c: (c[0] - sx) ** 2 + (c[1] - sz) ** 2)
    wash_side = OPPOSITE[open_sides(wash, open_edges)[0]]

    doors = {
        edge(AIRLOCK_1, "W"): (AIRLOCK_1, "W"),
        edge(AIRLOCK_2, "E"): (AIRLOCK_2, "E"),
    }

    lights, damaged = plan_lights(rng, open_edges, wash, ENTRY[1])
    lamp_kind = {cell: kind for (_, kind, cell, _) in lights
                 if kind in ("work", "failing", "alarm", "strobe", "beacon")}

    def wall_tex(cell, side):
        if damaged.get(cell) == side:
            return "wall_damaged"
        if cell in (AIRLOCK_1, AIRLOCK_2) or cell in HOLD:
            return "wall_hazard" if cell not in HOLD else "wall_pipes"
        h = (cell[0] * 7 + cell[1] * 13 + "NSEW".index(side) * 5) % 5
        return "wall_pipes" if h == 0 else "wall"

    def ceiling_tex(cell):
        if lamp_kind.get(cell) in ("work", "failing", "strobe"):
            return "ceil_light"
        if cell in damaged or (cell[0] * 5 + cell[1] * 3) % 3 == 0:
            return "ceil_dead"
        return "ceil_hatch"

    objects = []
    for cell in cells:
        objects += cell_surfaces(cell, open_edges, wall_tex,
                                 "floor_hold" if cell in HOLD else "floor",
                                 ceiling_tex)
    objects += wall_colliders(open_edges, doors)

    portals = []
    for pid, dest, cell, side, label in (
            ("airlock_1", "airlock_2", AIRLOCK_1, "W", "sign_airlock_1"),
            ("airlock_2", "airlock_1", AIRLOCK_2, "E", "sign_airlock_2")):
        o, p = airlock(pid, dest, cell, side, label)
        objects += o
        portals.append(p)

    o, p = washroom_mirror(wash, wash_side)
    objects += o
    portals.append(p)

    o, p = monitor(ENTRY[1], "N")
    objects += o
    portals.append(p)

    # Signs: cargo hold at the end of the entry corridor, deck markers in
    # some corridors.
    objects.append(sign("sign_cargo_entry", ENTRY[2], "S", 0.0, 2.6,
                        "sign_cargo"))
    deck_cells = [c for c in cells if c not in HOLD and c not in ENTRY
                  and len(open_sides(c, open_edges)) == 2
                  and set(open_sides(c, open_edges)) in ({"N", "S"},
                                                          {"E", "W"})]
    for k, cell in enumerate(rng.sample(deck_cells, 5)):
        side = sorted(set("NSEW") - set(open_sides(cell, open_edges)))[0]
        objects.append(sign(f"sign_deck_{k}", cell, side, 0.0, 2.7,
                            "sign_deck"))

    # Cargo: stacks in the hold, a crate or two in the other dead ends.
    objects += hold_cargo(rng)
    kinds = ["crate_olive", "crate_steel", "crate_hazard"]
    for k, cell in enumerate(c for c in dead_ends if c != wash):
        end = OPPOSITE[open_sides(cell, open_edges)[0]]
        lateral = rng.choice([-1.0, 1.0]) * 0.9
        objects.append(crate(f"deadend_crate_{k}",
                             on_wall(cell, end, lateral, 0.6, 0.65),
                             0.6, rng.choice(kinds)))
        if rng.random() < 0.5:
            objects.append(crate(f"deadend_crate_{k}_top",
                                 on_wall(cell, end, lateral, 1.75, 0.65),
                                 0.55, rng.choice(kinds)))

    # Every visible surface lists the lamps that may light it.
    by_cell = {}
    for lid, _, cell, _ in lights:
        by_cell.setdefault(cell, []).append(lid)
    allowed = {}
    for cell in cells:
        ids = []
        for c in sorted(reachable_cells(cell, open_edges, LIGHT_REACH)):
            ids += by_cell.get(c, [])
        allowed[cell] = ids
    for obj in objects:
        if obj.get("visible", True) is False:
            continue
        obj["lights"] = allowed[cell_of(obj["position"])]

    sx_w, sz_w = centre(START)
    return {
        "version": "1.0",
        "scene": {
            "name": "Rooms: derelict station maze",
            "_doc": (
                "Generated by Demo/Rooms/generate_scene.py - edit that, "
                "not this file. A 9 x 9 maze of 4 x 4 x 4 corridor cells "
                "around cargo hold C (3 x 3 cells). You start at the west "
                "end of the entry corridor; its monitor shows a camera in "
                "the hold. airlock_1 (north-west) <-> airlock_2 "
                "(south-east) is a doorway pair across the station; "
                "wash_mirror is in the dead end farthest from the start. "
                "Lighting: near-black ambient and fog; point lights with a "
                "range and blink patterns (work, failing, damaged, alarm, "
                "beacon, strobe, screen); every surface lists the lights "
                "of its own and nearby connected cells in \"lights\"."
            ),
            "camera": {
                "position": [sx_w - 0.5, CAM_Y, sz_w],
                "yaw": 0.0,
                "pitch": 0.0,
            },
            "ambient": AMBIENT,
            "fog": FOG,
            "lights": [light_json(lid, kind, pos)
                       for lid, kind, _, pos in lights],
            "textures": {name: {"file": f, "type": "diffuse"}
                         for name, f in TEXTURES.items()},
            "materials": {"default": {"shininess": 24.0}},
            "objects": objects,
            "portals": portals,
        },
    }


def ascii_map(open_edges, wash):
    """Top-down plan for the console: north up, west left."""
    marks = {AIRLOCK_1: "1", AIRLOCK_2: "2", START: "@", wash: "W"}
    lines = []
    for row in range(ROWS):
        top = "+"
        mid = ""
        for c in range(COLS):
            top += ("   " if ("h", c, row) in open_edges else "---") + "+"
            west = " " if ("v", c, row) in open_edges else "|"
            if (c, row) == AIRLOCK_1:
                west = "]"
            mark = marks.get((c, row), "#" if (c, row) in HOLD else " ")
            mid += west + f" {mark} "
        east = "[" if (COLS - 1, row) == AIRLOCK_2 else "|"
        lines += [top, mid + east]
    lines.append("+" + "---+" * COLS)
    return "\n".join(lines)


if __name__ == "__main__":
    here = Path(__file__).resolve().parent
    scene = build()
    out = here / "rooms_scene.json"
    out.write_text(json.dumps(scene, indent=2) + "\n")
    rng = random.Random(SEED)
    edges = generate_maze(rng)
    wash = next(p["position"] for p in scene["scene"]["portals"]
                if p["id"] == "wash_mirror")
    wash_cell = (round(wash[0] / CELL), round(wash[2] / CELL))
    print(ascii_map(edges, wash_cell))
    print(f"Wrote {out}: {len(scene['scene']['objects'])} objects, "
          f"{len(scene['scene']['portals'])} portals")
