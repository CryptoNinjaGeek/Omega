#!/usr/bin/env python3
"""Generate `castle_labyrinth.json` — a 4x4 grid of cubic rooms linked by
through-portal doorways. Rooms are 16x16x16 world units so the square
Plane object (size s → 2s x 2s) fits each surface exactly without
overlap. Run from anywhere; writes next to this file."""

import json
import math
import os
from pathlib import Path

# ---------------------------------------------------------------- constants
HALF = 8                       # plane.size — each surface is 16x16
ROOM_HEIGHT = 2 * HALF         # cubic room, ceiling at y=16
ROOM_SPACING = 5 * 2 * HALF    # 80 units — plenty of air between shells
CAM_Y = 2.0

# Door (portal) geometry. We sit the portal 0.1 unit inside the wall face
# so the portal quad never z-fights with the wall.
DOOR_W, DOOR_H = 3.0, 5.0
DOOR_OFFSET = HALF - 0.1       # 7.9

GRID_COLS, GRID_ROWS = 4, 4

# Which neighbour pairs have a CLOSED door (player opens with O key).
CLOSED_PAIRS = {
    ("r10", "r20"),
    ("r22", "r32"),
    ("r12", "r13"),
}

FLOORS = ["floor_stone", "floor_stone_pattern",
          "floor_tiles_tan_large", "floor_wood_planks"]
WALLS  = ["wall_stone", "wall_brick_stone_center", "wall_rock",
          "wall_rock_structure", "wall_brick_sand_center"]
CEILS  = ["wall_timber", "wall_timber_structure"]

TEXTURE_DECL = {
    # Floor tex
    "floor_stone":            {"file": ":/castle/textures/floor_stone.png"},
    "floor_stone_pattern":    {"file": ":/castle/textures/floor_stone_pattern.png"},
    "floor_tiles_tan_large":  {"file": ":/castle/textures/floor_tiles_tan_large.png"},
    "floor_wood_planks":      {"file": ":/castle/textures/floor_wood_planks.png"},
    # Wall tex
    "wall_stone":             {"file": ":/castle/textures/wall_stone.png"},
    "wall_brick_stone_center":{"file": ":/castle/textures/wall_brick_stone_center.png"},
    "wall_rock":              {"file": ":/castle/textures/wall_rock.png"},
    "wall_rock_structure":    {"file": ":/castle/textures/wall_rock_structure.png"},
    "wall_brick_sand_center": {"file": ":/castle/textures/wall_brick_sand_center.png"},
    # Ceiling tex
    "wall_timber":            {"file": ":/castle/textures/wall_timber.png"},
    "wall_timber_structure":  {"file": ":/castle/textures/wall_timber_structure.png"},
    # Box props
    "crate":                  {"file": ":/castle/textures/wall_timber.png"},
    "mirror_frame":           {"file": ":/castle/textures/wall_timber_structure.png"},
    "monitor_bezel":          {"file": ":/castle/textures/monitor_bezel.png"},
}

# Portal overlays (see generate_overlays.py).
CRACKED_GLASS = ":/castle/overlays/cracked_glass.png"
DIRTY_GLASS   = ":/castle/overlays/dirty_glass.png"

# --------------------------------------------------------------------- helpers
def rid(c, r):        return f"r{c}{r}"
def centre(c, r):     return [c * ROOM_SPACING, 0.0, r * ROOM_SPACING]

# Wall and ceiling textures are 64x128 (twice as tall as wide). A plane
# repeats its texture every 2 units on both axes, which squashes them to
# half height; stretching V by 2 keeps each tile 2 wide x 4 tall.
TALL_TEXTURE_UV = [1.0, 0.5]


def plane(name, position, rotation, size, texture, physics=False,
          uv_scale=None):
    obj = {
        "type": "plane",
        "name": name,
        "position": position,
        "size": size,
        "textures": [texture],
        "material": "default",
        "physics": {"enabled": physics,
                    "bodyType": "STATIC", "colliderType": "PLANE"}
                    if physics else {"enabled": False},
    }
    if rotation is not None:
        obj["rotation"] = rotation
    if uv_scale is not None:
        obj["uvScale"] = uv_scale
    return obj


def door_sides(col, row):
    """Walls of room (col, row) that have a doorway (rooms link to every
    grid neighbour, door centred on the wall)."""
    sides = set()
    if row > 0: sides.add("N")
    if row + 1 < GRID_ROWS: sides.add("S")
    if col + 1 < GRID_COLS: sides.add("E")
    if col > 0: sides.add("W")
    return sides


def collider(name, centre_pos, dims):
    """Invisible static box collider with full dimensions `dims`."""
    return {
        "type": "box",
        "name": name,
        "position": [round(v, 4) for v in centre_pos],
        "size": 0.5,                      # unit cube, sized by scale
        "scale": [round(v, 4) for v in dims],
        "textures": ["crate"],
        "material": "default",
        "visible": False,
        "physics": {"enabled": True, "bodyType": "STATIC", "colliderType": "BOX"},
    }


def doorway_wall_colliders(room_id, side, cx, cz):
    """A wall with a doorway gets no collider of its own; instead three
    solid blocks frame a door-sized hole (left, right, lintel), so the
    player can walk up to the portal and through it, plus a sill under
    the hole. They sit outside the room so the wall surface stays where
    it is."""
    t = 0.2                                   # collider thickness
    solid = HALF - DOOR_W / 2.0               # wall length each side of door
    out = HALF + t / 2.0                      # centre, just outside the wall
    lintel_h = ROOM_HEIGHT - DOOR_H
    along_x = side in ("N", "S")              # wall runs along X
    sign = {"N": -1, "S": 1, "E": 1, "W": -1}[side]
    objs = []
    for part, lateral, y, length, height in (
            ("l", -(DOOR_W / 2 + solid / 2), HALF, solid, ROOM_HEIGHT),
            ("r",  (DOOR_W / 2 + solid / 2), HALF, solid, ROOM_HEIGHT),
            ("top", 0.0, DOOR_H + lintel_h / 2, DOOR_W, lintel_h)):
        if along_x:
            pos = [cx + lateral, y, cz + sign * out]
            dims = [length, height, t]
        else:
            pos = [cx + sign * out, y, cz + lateral]
            dims = [t, height, length]
        objs.append(collider(f"{room_id}_wall_{side}_collider_{part}", pos, dims))

    # Floor sill through the hole. Walking through lands you just behind
    # the far doorway, a little beyond its room's floor edge: without
    # support there you'd roll back off the edge if you stopped.
    sill_len = 2.0
    sill_out = HALF + sill_len / 2.0
    if along_x:
        pos, dims = [cx, 0.0, cz + sign * sill_out], [DOOR_W, 0.2, sill_len]
    else:
        pos, dims = [cx + sign * sill_out, 0.0, cz], [sill_len, 0.2, DOOR_W]
    objs.append(collider(f"{room_id}_wall_{side}_collider_sill", pos, dims))
    return objs


def room_surfaces(room_id, col, row):
    cx, _, cz = centre(col, row)
    doors = door_sides(col, row)
    floor_tex = FLOORS[(col + row) % len(FLOORS)]
    wall_tex  = WALLS[(col + row) % len(WALLS)]
    ceil_tex  = CEILS[(col + row) % len(CEILS)]

    objs = []
    # Floor @ y=0, default +Y normal
    objs.append(plane(f"{room_id}_floor", [cx, 0.0, cz],
                      None, HALF, floor_tex, physics=True))
    # Ceiling @ y=ROOM_HEIGHT, flipped to -Y via Rx(180)
    objs.append(plane(f"{room_id}_ceiling",
                      [cx, ROOM_HEIGHT, cz],
                      [180.0, 0.0, 0.0], HALF, ceil_tex,
                      uv_scale=TALL_TEXTURE_UV))
    # Walls. All four surfaces are 16x16 squares fitting exactly.
    # The loader composes rotations as Rx * Ry * Rz, so [90, 0, c] first
    # spins the plane by c about its normal, then stands it up. That keeps
    # the plane's local Z (texture V) pointing down on every wall: textures
    # stay upright and unmirrored as seen from inside the room. The normal
    # ends up at (-sin c, 0, cos c).
    for side, offset, yaw in (("N", [0.0, -HALF], 0.0),     # +Z normal
                              ("S", [0.0,  HALF], 180.0),   # -Z normal
                              ("E", [HALF,  0.0], 90.0),    # -X normal
                              ("W", [-HALF, 0.0], -90.0)):  # +X normal
        objs.append(plane(f"{room_id}_wall_{side}",
                          [cx + offset[0], HALF, cz + offset[1]],
                          [90.0, 0.0, yaw], HALF, wall_tex,
                          physics=side not in doors,
                          uv_scale=TALL_TEXTURE_UV))
        if side in doors:
            objs.extend(doorway_wall_colliders(room_id, side, cx, cz))
    return objs


def box(name, position, size, texture, scale=None, mass=1.0, rotation=None,
        static=False):
    """Boxes are dynamic physics props by default (the engine's default);
    static=True makes them fixed scenery with no physics body, which is
    also what lets `scale`/`rotation` stick (a body's transform has no
    scale)."""
    obj = {
        "type": "box",
        "name": name,
        "position": position,
        "size": size,
        "textures": [texture],
        "material": "default",
    }
    if static:
        obj["physics"] = {"enabled": False}
    if scale is not None:
        obj["scale"] = scale
    if rotation is not None:
        obj["rotation"] = rotation
    return obj


def slab(name, centre, dims, texture, yaw_deg=0.0):
    """A box with full dimensions `dims` = [x, y, z] (the Box mesh is a
    unit cube at size 0.5), turned `yaw_deg` about +Y."""
    return box(name, [round(v, 4) for v in centre], 0.5, texture,
               scale=[round(v, 4) for v in dims],
               rotation=[0.0, yaw_deg, 0.0] if yaw_deg else None,
               static=True)


def portal(pid, name, position, normal, dest, closed=False, mirror=False):
    p = {
        "id": pid,
        "name": name,
        "type": "doorway",
        "position": position,
        "normal": normal,
        "width":  DOOR_W,
        "height": DOOR_H,
        "destination": dest,
        "passable": True,
        "open": not closed,
        "mirrorOverlay": mirror,
        "enabled": True,
        "visible": True,
        "framebuffer": {"width": 512, "height": 512},
    }
    return p


def free_standing_mirror(centre, yaw_deg, width=2.0, height=3.0, lift=0.6):
    """A mirror on a wooden stand in the middle of a room, not on a wall.

    The mirror is a self-linked portal; its front faces `yaw_deg` from +Z.
    A back board sits just behind the glass so the stand looks solid from
    behind (the mirror's clip plane keeps the board out of the reflection),
    and a dirt overlay makes the glass look used."""
    yaw = math.radians(yaw_deg)
    n = [math.sin(yaw), 0.0, math.cos(yaw)]          # mirror front
    ax = [math.cos(yaw), 0.0, -math.sin(yaw)]        # along the glass
    cy = lift + height / 2.0
    mc = [centre[0], cy, centre[2]]                  # glass centre

    def at(along, up, out):
        return [mc[0] + ax[0] * along + n[0] * out,
                mc[1] + up,
                mc[2] + ax[2] * along + n[2] * out]

    t, d = 0.12, 0.16                                # frame bar thickness/depth
    post_h = lift + height + t
    objs = [
        slab("mirror_top", at(0, height / 2 + t / 2, -0.03), [width + 2 * t, t, d],
             "mirror_frame", yaw_deg),
        slab("mirror_bottom", at(0, -height / 2 - t / 2, -0.03), [width + 2 * t, t, d],
             "mirror_frame", yaw_deg),
        slab("mirror_back", at(0, 0, -0.07), [width, height, 0.05],
             "mirror_frame", yaw_deg),
    ]
    for side in (-1, 1):
        post = at(side * (width / 2 + t / 2), 0, -0.03)
        post[1] = post_h / 2.0
        objs.append(slab(f"mirror_post_{'l' if side < 0 else 'r'}", post,
                         [t, post_h, d], "mirror_frame", yaw_deg))
        foot = at(side * (width / 2 + t / 2), 0, -0.03)
        foot[1] = 0.05
        objs.append(slab(f"mirror_foot_{'l' if side < 0 else 'r'}", foot,
                         [t * 1.4, 0.1, 1.0], "mirror_frame", yaw_deg))

    portal_json = {
        "id": "standing_mirror",
        "name": "r00 free-standing mirror",
        "type": "doorway",
        "position": [round(v, 4) for v in mc],
        "normal": [round(v, 4) for v in n],
        "width": width,
        "height": height,
        "destination": "standing_mirror",            # self = mirror
        "passable": False,
        "open": True,
        "enabled": True,
        "visible": True,
        "framebuffer": {"width": 512, "height": 512},
        "overlay": {"texture": DIRTY_GLASS, "opacity": 0.75},
    }
    return objs, portal_json


def security_monitor():
    """A monitor on r00's west wall showing a camera in the room's
    north-east ceiling corner, behind cracked glass."""
    w, h = 3.2, 2.0                       # 16:10, matches the framebuffer
    x = -DOOR_OFFSET                      # 0.1 in front of the west wall
    centre = [x, 3.4, 2.5]
    bezel = 0.18
    objs = [
        # Bezel face 3 cm behind the screen so the two never z-fight.
        slab("monitor_bezel", [-HALF + 0.035, centre[1], centre[2]],
             [0.07, h + 2 * bezel, w + 2 * bezel], "monitor_bezel"),
    ]
    portal_json = {
        "id": "security_screen",
        "name": "r00 security monitor",
        "type": "screen",
        "position": centre,
        "normal": [1.0, 0.0, 0.0],
        "width": w,
        "height": h,
        "camera": {
            "position": [6.8, 6.5, -6.8],
            "target": [-1.5, 1.2, 1.0],
            "fov": 75.0,
        },
        "passable": False,
        "open": True,
        "enabled": True,
        "visible": True,
        "framebuffer": {"width": 1024, "height": 640},
        "overlay": {"texture": CRACKED_GLASS, "opacity": 0.9},
    }
    return objs, portal_json


# ---------------------------------------------------------- build everything
def build():
    objects = []
    portals = []

    # Rooms
    for c in range(GRID_COLS):
        for r in range(GRID_ROWS):
            objects.extend(room_surfaces(rid(c, r), c, r))

    # A few prop crates scattered across the labyrinth
    crate_spots = [
        ("r00", -3.0, 1.0, -3.0, 1.0),
        ("r11",  2.5, 0.75,  1.5, 0.75),
        ("r11", -2.0, 1.5,  -2.0, 1.5),
        ("r21",  0.0, 1.0,   3.0, 1.0),
        ("r22", -2.5, 0.5,  -3.5, 0.5),
        ("r33",  2.0, 1.25, -2.0, 1.25),
        ("r30", -1.5, 1.0,   1.5, 1.0),
    ]
    for i, (room, dx, dy, dz, size) in enumerate(crate_spots):
        col = int(room[1]); row = int(room[2])
        cx, _, cz = centre(col, row)
        objects.append(box(f"{room}_crate_{i}",
                           [cx + dx, dy, cz + dz], size, "crate"))

    # Portals — connect adjacent rooms on the 4x4 grid. Every cardinal
    # adjacency becomes a through-portal pair (a on one side, b on the
    # other). Doors whose id begins "closed_" boot shut.
    def pair(a_room, b_room, side):
        """side is 'E' (a east → b west) or 'S' (a south → b north)."""
        a_col, a_row = int(a_room[1]), int(a_room[2])
        b_col, b_row = int(b_room[1]), int(b_room[2])
        ca = centre(a_col, a_row)
        cb = centre(b_col, b_row)
        closed = (a_room, b_room) in CLOSED_PAIRS \
              or (b_room, a_room) in CLOSED_PAIRS
        prefix = "closed_door" if closed else "door"
        id_a = f"{prefix}_{a_room}_{b_room}_a"
        id_b = f"{prefix}_{a_room}_{b_room}_b"
        door_cy = DOOR_H / 2.0   # portal centre sits DOOR_H/2 above the floor
        if side == "E":
            a_pos = [ca[0] + DOOR_OFFSET, door_cy, ca[2]]
            a_nor = [-1.0, 0.0, 0.0]
            b_pos = [cb[0] - DOOR_OFFSET, door_cy, cb[2]]
            b_nor = [ 1.0, 0.0, 0.0]
        elif side == "S":
            a_pos = [ca[0], door_cy, ca[2] + DOOR_OFFSET]
            a_nor = [0.0, 0.0, -1.0]
            b_pos = [cb[0], door_cy, cb[2] - DOOR_OFFSET]
            b_nor = [0.0, 0.0,  1.0]
        else:
            raise ValueError(side)
        portals.append(portal(id_a, f"{a_room}->{b_room} (side {side})",
                              a_pos, a_nor, id_b, closed=closed))
        portals.append(portal(id_b, f"{b_room}->{a_room}", b_pos, b_nor,
                              id_a, closed=closed))

    for c in range(GRID_COLS):
        for r in range(GRID_ROWS):
            if c + 1 < GRID_COLS:
                pair(rid(c, r), rid(c + 1, r), "E")
            if r + 1 < GRID_ROWS:
                pair(rid(c, r), rid(c, r + 1), "S")

    # A flavour mirror on r11's west wall — self-linked doorway with
    # mirrorOverlay=true renders the reflection via the mirror path.
    c, r = 1, 1
    cx, _, cz = centre(c, r)
    portals.append(portal(
        "mirror_r11", "r11 west mirror",
        [cx - DOOR_OFFSET, DOOR_H / 2.0 + 1.0, cz + 5.0],   # clear of the doorway
        [1.0, 0.0, 0.0],
        "mirror_r11", closed=False, mirror=True))

    # Showcase in the start room r00 (you spawn at its centre facing -Z).
    o, p = free_standing_mirror(centre=[1.6, 0.0, -4.6], yaw_deg=-15.0)
    objects.extend(o); portals.append(p)
    o, p = security_monitor()
    objects.extend(o); portals.append(p)

    # Textures list
    textures = {
        name: {"file": meta["file"], "type": "diffuse"}
        for name, meta in TEXTURE_DECL.items()
    }

    scene = {
        "version": "1.0",
        "scene": {
            "name": "Castle Labyrinth POC",
            "_doc": (
                f"16 cubic rooms ({2*HALF}x{2*HALF}x{2*HALF}) arranged on a "
                f"{GRID_COLS}x{GRID_ROWS} grid with {ROOM_SPACING}-unit "
                "separation. Rooms are physically disconnected — the "
                "portal math is the only thing that moves you between "
                "them. Doorway ids beginning 'closed_' start shut; cycle "
                "with O."
            ),
            "camera": {
                "position": [0.0, CAM_Y, 0.0],
                "yaw": -90.0,
                "pitch": 0.0,
            },
            "ambient": [0.45, 0.45, 0.45, 1.0],
            "textures": textures,
            "materials": {
                "default": {"shininess": 32.0},
                "metal":   {"shininess": 128.0},
            },
            "objects": objects,
            "portals": portals,
        }
    }
    return scene


if __name__ == "__main__":
    here = Path(__file__).resolve().parent
    scene = build()
    out = here / "castle_labyrinth.json"
    out.write_text(json.dumps(scene, indent=2))
    obj_count = len(scene["scene"]["objects"])
    portal_count = len(scene["scene"]["portals"])
    print(f"Wrote {out}: {obj_count} objects, {portal_count} portals")
