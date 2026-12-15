#!/usr/bin/env python3
"""Generate `rooms_scene.json` for the Rooms demo: two rooms connected by a
hallway, with doorway portals between them.

    Room A  --door-->  hallway  --door-->  Room B

The three spaces are separate closed shells 60 units apart; the doorway
portals are the only thing that joins them, exactly like the Castle demo.
Each doorway is a pair of portals (one in each space) and its wall has a
door-sized gap in its collision, so the player can walk through.

Room A (start) has sandstone walls and a wooden floor, the hallway stone
walls and a stone floor, Room B grey brick and blue tiles, so it's obvious
from a screenshot which space a doorway shows. Room B has a tinted mirror
on its north wall, so you can see yourself (toggle your body with B).

Run from anywhere; writes rooms_scene.json next to this file.
"""

import json
from pathlib import Path

# ---------------------------------------------------------------- constants
# The player is a physics sphere of radius 0.55 x spawn height with the eye
# at its centre: spawning at y=2 gives a 1.1 radius (2.2 across), resting
# with the eye 1.2 above the floor. Doors and the hallway are sized for it.
CAM_Y = 2.0

ROOM_HALF = 8.0                # rooms are 16 x 16 ...
ROOM_HEIGHT = 8.0              # ... x 8 high
ROOM_TILE = 8.0                # walls are 8x8 plane tiles (two per wall)

HALL_HALF_LEN = 8.0            # hallway is 16 long (along X) ...
HALL_HALF_WIDTH = 2.0          # ... 4 wide ...
HALL_HEIGHT = 4.0              # ... and 4 high
HALL_TILE = 4.0                # 4x4 plane tiles

DOOR_W, DOOR_H = 3.0, 3.5
INSET = 0.1                    # portal sits this far in front of its wall

SPACING = 60.0                 # distance between the shells' centres
ROOM_A = (0.0, 0.0)
HALL = (SPACING, 0.0)
ROOM_B = (2 * SPACING, 0.0)

# Wall/ceiling textures are 64x128 (twice as tall as wide). A plane repeats
# its texture every 2 units on both axes, which squashes them to half
# height; stretching V by 2 keeps each tile 2 wide x 4 tall.
TALL_UV = [1.0, 0.5]

TEXTURES = {
    "a_floor":    ":/castle/textures/floor_wood_planks.png",
    "a_wall":     ":/castle/textures/wall_brick_sand_center.png",
    "a_ceiling":  ":/castle/textures/wall_timber.png",
    "h_floor":    ":/castle/textures/floor_stone_pattern.png",
    "h_wall":     ":/castle/textures/wall_stone.png",
    "h_ceiling":  ":/castle/textures/wall_timber_structure.png",
    "b_floor":    ":/castle/textures/floor_tiles_blue_large.png",
    "b_wall":     ":/castle/textures/wall_brick_stone_center.png",
    "b_ceiling":  ":/castle/textures/wall_timber.png",
    "crate":      ":/textures/Wooden_box_v1.tga",
    "barrel":     ":/textures/Barrel_v1.tga",
    "cargo":      ":/textures/Cargo_container_v1.tga",
    "frame":      ":/castle/textures/wall_timber_structure.png",
}

# Wall sides: plane rotation and outward direction. The loader composes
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


def r(v):
    return [round(x, 4) for x in v]


# --------------------------------------------------------------- primitives
def plane(name, position, rotation, half, texture, collider=False,
          uv=None):
    obj = {
        "type": "plane",
        "name": name,
        "position": r(position),
        "size": half,
        "textures": [texture],
        "material": "default",
        "physics": ({"enabled": True, "bodyType": "STATIC",
                     "colliderType": "PLANE"}
                    if collider else {"enabled": False}),
    }
    if rotation is not None:
        obj["rotation"] = rotation
    if uv is not None:
        obj["uvScale"] = uv
    return obj


def collider(name, centre, dims):
    """Invisible static box collider with full dimensions `dims`."""
    return {
        "type": "box",
        "name": name,
        "position": r(centre),
        "size": 0.5,                       # unit cube, sized by scale
        "scale": r(dims),
        "textures": ["crate"],
        "material": "default",
        "visible": False,
        "physics": {"enabled": True, "bodyType": "STATIC",
                    "colliderType": "BOX"},
    }


def crate(name, position, size, texture):
    """A dynamic physics box (the engine's default for boxes)."""
    return {
        "type": "box",
        "name": name,
        "position": r(position),
        "size": size,
        "textures": [texture],
        "material": "default",
    }


def slab(name, centre, dims, texture):
    """Static scenery box (no physics body, so `scale` sticks)."""
    return {
        "type": "box",
        "name": name,
        "position": r(centre),
        "size": 0.5,
        "scale": r(dims),
        "textures": [texture],
        "material": "default",
        "physics": {"enabled": False},
    }


# ------------------------------------------------------------------ shells
def wall(prefix, side, cx, cz, half_x, half_z, height, tile, texture,
         door):
    """One wall of a box-shaped space centred at (cx, cz): visual plane
    tiles plus collision. A solid wall gets one box collider just outside
    it; a wall with a door gets blocks left, right and above a door-sized
    gap, plus a floor sill through the gap (walking through a doorway
    lands you just behind the far portal, a little past its room's floor
    edge)."""
    yaw, (ox, oz), along_x = SIDES[side]
    half_len = half_x if along_x else half_z
    dist = half_z if along_x else half_x        # centre -> wall
    wx, wz = cx + ox * dist, cz + oz * dist     # wall centre on the floor

    def at(lateral, y, out):
        """Point on this wall: `lateral` along it, `out` beyond it."""
        if along_x:
            return [wx + lateral, y, wz + oz * out]
        return [wx + ox * out, y, wz + lateral]

    def dims(length, h, thick):
        return [length, h, thick] if along_x else [thick, h, length]

    objs = []
    cols = int(round(2 * half_len / tile))
    rows = int(round(height / tile))
    for i in range(cols):
        for j in range(rows):
            lateral = -half_len + tile / 2 + i * tile
            objs.append(plane(f"{prefix}_wall_{side}_{i}{j}",
                              at(lateral, tile / 2 + j * tile, 0.0),
                              [90.0, 0.0, yaw], tile / 2, texture,
                              uv=TALL_UV))

    t = 0.2                                     # collider thickness
    out = t / 2
    if not door:
        objs.append(collider(f"{prefix}_wall_{side}_collider",
                             at(0.0, height / 2, out),
                             dims(2 * half_len + 2 * t, height, t)))
        return objs

    solid = half_len - DOOR_W / 2               # wall each side of the door
    for part, lateral in (("l", -(DOOR_W + solid) / 2),
                          ("r", (DOOR_W + solid) / 2)):
        objs.append(collider(f"{prefix}_wall_{side}_collider_{part}",
                             at(lateral, height / 2, out),
                             dims(solid, height, t)))
    lintel = height - DOOR_H
    objs.append(collider(f"{prefix}_wall_{side}_collider_top",
                         at(0.0, DOOR_H + lintel / 2, out),
                         dims(DOOR_W, lintel, t)))
    sill_len = 2.0
    objs.append(collider(f"{prefix}_wall_{side}_collider_sill",
                         at(0.0, 0.0, sill_len / 2),
                         dims(DOOR_W, 0.2, sill_len)))
    return objs


def room(prefix, centre, door_sides):
    """A 16 x 16 x 8 room: one floor and ceiling plane, two tiles a wall."""
    cx, cz = centre
    objs = [
        plane(f"{prefix}_floor", [cx, 0.0, cz], None, ROOM_HALF,
              f"{prefix}_floor", collider=True),
        plane(f"{prefix}_ceiling", [cx, ROOM_HEIGHT, cz], [180.0, 0.0, 0.0],
              ROOM_HALF, f"{prefix}_ceiling", uv=TALL_UV),
    ]
    for side in "NSEW":
        objs += wall(prefix, side, cx, cz, ROOM_HALF, ROOM_HALF, ROOM_HEIGHT,
                     ROOM_TILE, f"{prefix}_wall", side in door_sides)
    return objs


def hallway(prefix, centre):
    """A 16 long (X) x 4 wide x 4 high hallway with doors at both ends."""
    cx, cz = centre
    objs = []
    n = int(round(2 * HALL_HALF_LEN / HALL_TILE))
    for i in range(n):
        x = cx - HALL_HALF_LEN + HALL_TILE / 2 + i * HALL_TILE
        objs.append(plane(f"{prefix}_floor_{i}", [x, 0.0, cz], None,
                          HALL_TILE / 2, f"{prefix}_floor", collider=True))
        objs.append(plane(f"{prefix}_ceiling_{i}", [x, HALL_HEIGHT, cz],
                          [180.0, 0.0, 0.0], HALL_TILE / 2,
                          f"{prefix}_ceiling", uv=TALL_UV))
    for side in "NSEW":
        objs += wall(prefix, side, cx, cz, HALL_HALF_LEN, HALL_HALF_WIDTH,
                     HALL_HEIGHT, HALL_TILE, f"{prefix}_wall",
                     door=side in "EW")
    return objs


# ----------------------------------------------------------------- portals
def doorway(pid, name, position, normal, dest):
    return {
        "id": pid,
        "name": name,
        "type": "doorway",
        "position": r(position),
        "normal": normal,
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


def door_pair(west_id, west_x, east_id, east_x, west_name, east_name):
    """A doorway through an east-west wall pair: `west_id` sits in the east
    wall of the western space (x = west_x, facing -X), `east_id` in the
    west wall of the eastern space (x = east_x, facing +X)."""
    y = DOOR_H / 2
    return [
        doorway(west_id, west_name, [west_x - INSET, y, 0.0],
                [-1.0, 0.0, 0.0], east_id),
        doorway(east_id, east_name, [east_x + INSET, y, 0.0],
                [1.0, 0.0, 0.0], west_id),
    ]


def mirror(cx, cz):
    """A tinted mirror (self-linked portal) on Room B's north wall, in a
    wooden frame."""
    w, h, lift = 3.0, 4.0, 0.8
    z = cz - ROOM_HALF
    cy = lift + h / 2
    t = 0.15
    objs = [
        slab("b_mirror_frame_top", [cx, cy + h / 2 + t / 2, z + 0.05],
             [w + 2 * t, t, 0.1], "frame"),
        slab("b_mirror_frame_bottom", [cx, cy - h / 2 - t / 2, z + 0.05],
             [w + 2 * t, t, 0.1], "frame"),
        slab("b_mirror_frame_l", [cx - w / 2 - t / 2, cy, z + 0.05],
             [t, h, 0.1], "frame"),
        slab("b_mirror_frame_r", [cx + w / 2 + t / 2, cy, z + 0.05],
             [t, h, 0.1], "frame"),
    ]
    portal = {
        "id": "mirror_b",
        "name": "Room B mirror",
        "type": "mirror",
        "position": [cx, cy, z + INSET],
        "normal": [0.0, 0.0, 1.0],
        "width": w,
        "height": h,
        "destination": "mirror_b",
        "passable": False,
        "open": True,
        "mirrorOverlay": True,
        "mirrorIntensity": 0.35,
        "mirrorTint": [0.7, 0.85, 1.0],
        "enabled": True,
        "visible": True,
        "framebuffer": {"width": 1024, "height": 1024},
    }
    return objs, portal


# ------------------------------------------------------------------- build
def build():
    objects = []
    objects += room("a", ROOM_A, door_sides="E")
    objects += hallway("h", HALL)
    objects += room("b", ROOM_B, door_sides="W")

    # Props that tell the spaces apart at a glance.
    ax, az = ROOM_A
    bx, bz = ROOM_B
    hx, hz = HALL
    objects += [
        crate("a_crate_0", [ax + 4.0, 0.75, az - 5.0], 0.75, "crate"),
        crate("a_crate_1", [ax + 4.0, 0.5, az + 5.0], 0.5, "crate"),
        crate("a_crate_2", [ax - 5.0, 1.0, az - 4.5], 1.0, "crate"),
        crate("h_barrel_0", [hx - 2.0, 0.4, hz + 1.4], 0.4, "barrel"),
        crate("h_barrel_1", [hx + 3.0, 0.4, hz - 1.4], 0.4, "barrel"),
        crate("b_cargo_0", [bx + 4.5, 1.0, bz + 4.5], 1.0, "cargo"),
        crate("b_cargo_1", [bx + 4.5, 1.0, bz - 3.0], 1.0, "cargo"),
        crate("b_barrel_0", [bx - 4.0, 0.5, bz + 5.0], 0.5, "barrel"),
    ]

    portals = []
    portals += door_pair("door_a_hall", ax + ROOM_HALF,
                         "door_hall_a", hx - HALL_HALF_LEN,
                         "Room A -> hallway", "hallway -> Room A")
    portals += door_pair("door_hall_b", hx + HALL_HALF_LEN,
                         "door_b_hall", bx - ROOM_HALF,
                         "hallway -> Room B", "Room B -> hallway")
    o, p = mirror(bx, bz)
    objects += o
    portals.append(p)

    return {
        "version": "1.0",
        "scene": {
            "name": "Rooms: two rooms and a hallway",
            "_doc": (
                "Generated by Demo/Rooms/generate_scene.py - edit that, "
                "not this file. Room A (start, sandstone), a hallway "
                "(stone) and Room B (grey brick, mirror on the north "
                "wall) are separate shells 60 units apart, joined only by "
                "two pairs of doorway portals: door_a_hall <-> "
                "door_hall_a and door_hall_b <-> door_b_hall. Doored "
                "walls have colliders with a door-sized gap so the "
                "player can walk through."
            ),
            "camera": {
                "position": [ax - 3.0, CAM_Y, az],
                "yaw": 0.0,
                "pitch": 0.0,
            },
            "ambient": [0.45, 0.45, 0.45, 1.0],
            "textures": {name: {"file": f, "type": "diffuse"}
                         for name, f in TEXTURES.items()},
            "materials": {"default": {"shininess": 32.0}},
            "objects": objects,
            "portals": portals,
        },
    }


if __name__ == "__main__":
    here = Path(__file__).resolve().parent
    scene = build()
    out = here / "rooms_scene.json"
    out.write_text(json.dumps(scene, indent=2) + "\n")
    print(f"Wrote {out}: {len(scene['scene']['objects'])} objects, "
          f"{len(scene['scene']['portals'])} portals")
