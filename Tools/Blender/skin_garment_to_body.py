"""Give a simulated garment the skin weights of the body right under it (the fighter in pieces, build_match_pieces.sh).

    blender.exe -b Resources/Models/FinalRefinement/Match/<Kind>_<Sex>/Pieces.blend -P skin_garment_to_body.py -- [--save]
        [--objects=Jacket,Jacket_Collar] [--above=0.05] [--fade=0.08] [--maxinf=4]

The portrait dobok's weights are the nearest skin's, smoothed so linear blend skinning does not tear the jacket where
neighbouring skin follows very different bones (scapula, back of the armpit). Smoothed, the jacket lags the skin there,
and in the captured guards the shoulder came out through it by more than the cloth may move. In the game the jacket is
cloth: its own edges hold it together, so it can follow the skin exactly. Each vertex takes the weights of the nearest
point on the body (interpolated across the body face, four influences kept), blended in over FADE from ABOVE over the belt
top up; the skirt and waist keep their weights, which match the trousers'. Run before rigid_protector.py --keep-faces
(the jacket under the shell then rides with it). Prints SKIN GARMENT lines.

Second pass, after rigid_protector.py (build_match_pieces.sh): every garment, all of it, with the body's own influence count
(--objects=Jacket,Jacket_Collar,Jacket_Skirt,Pants --above=-5 --fade=0.01 --maxinf=8). The jacket under the shell had been
left riding spine_04 and the trousers kept smoothed weights, so in game the body came out through them in large patches
(upper back, arms, inner thighs; user 2026-12-06: "the weights on the uniform are broken"). Each piece now moves with the
skin under it, and the cloth's colliders only have the folds left to sort out.
"""
import json
import sys

import bpy
from mathutils import Vector
from mathutils.bvhtree import BVHTree
from mathutils.interpolate import poly_3d_calc

args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
SAVE = "--save" in args
OBJECTS = next((a.split("=", 1)[1].split(",") for a in args if a.startswith("--objects=")), ["Jacket", "Jacket_Collar"])
ABOVE = float(next((a.split("=", 1)[1] for a in args if a.startswith("--above=")), 0.05))
FADE = float(next((a.split("=", 1)[1] for a in args if a.startswith("--fade=")), 0.08))
MAX_INF = int(next((a.split("=", 1)[1] for a in args if a.startswith("--maxinf=")), 4))

rig = next(o for o in bpy.data.objects if o.type == "ARMATURE" and o.name.startswith("RIG_Body_"))
deform = {b.name for b in rig.data.bones if b.use_deform}
pose_position = rig.data.pose_position
rig.data.pose_position = "REST"
bpy.context.view_layer.update()

body = bpy.data.objects["Body"]
bw = body.matrix_world
bverts = [bw @ v.co for v in body.data.vertices]
bpolys = [tuple(p.vertices) for p in body.data.polygons]
tree = BVHTree.FromPolygons(bverts, bpolys)
bnames = {g.index: g.name for g in body.vertex_groups}
bweights = [{bnames[x.group]: x.weight for x in v.groups if bnames.get(x.group) in deform and x.weight > 0}
            for v in body.data.vertices]

belt = [o for o in bpy.data.objects if o.type == "MESH" and o.name.startswith("Belt") and not o.hide_render]
belt_top = max((o.matrix_world @ v.co).z for o in belt for v in o.data.vertices) if belt else 1.0


def body_weights(p):
    loc, _, face, _ = tree.find_nearest(p)
    corners = bpolys[face]
    factors = poly_3d_calc([bverts[i] for i in corners], loc)
    mix = {}
    for i, f in zip(corners, factors):
        for n, w in bweights[i].items():
            mix[n] = mix.get(n, 0.0) + w * f
    return mix


report = {"belt_top": round(belt_top, 3)}
for name in OBJECTS:
    g = bpy.data.objects.get(name)
    if g is None or g.type != "MESH":
        continue
    mw = g.matrix_world
    names = {x.index: x.name for x in g.vertex_groups}
    changed = 0
    for v in g.data.vertices:
        p = mw @ v.co
        t = (p.z - (belt_top + ABOVE)) / FADE
        f = 0.0 if t <= 0 else 1.0 if t >= 1 else t * t * (3 - 2 * t)
        if f <= 0.0:
            continue
        own = {names[x.group]: x.weight for x in v.groups if names.get(x.group) in deform and x.weight > 0}
        tot = sum(own.values()) or 1.0
        skin = body_weights(p)
        stot = sum(skin.values()) or 1.0
        mix = {n: own.get(n, 0.0) / tot * (1 - f) + skin.get(n, 0.0) / stot * f for n in set(own) | set(skin)}
        top = dict(sorted(mix.items(), key=lambda x: -x[1])[:MAX_INF])
        s = sum(top.values()) or 1.0
        for x in list(v.groups):
            if names.get(x.group) in deform:
                g.vertex_groups[x.group].remove([v.index])
        for n, w in top.items():
            grp = g.vertex_groups.get(n) or g.vertex_groups.new(name=n)
            grp.add([v.index], w / s, "REPLACE")
        changed += 1
    report[name] = changed

rig.data.pose_position = pose_position
print("SKIN GARMENT", json.dumps(report), flush=True)
if SAVE:
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_mainfile(compress=True)
