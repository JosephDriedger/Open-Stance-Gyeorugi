"""Match fighters: pull the chest protector in snug to the body (a hogu is strapped tight over the dobok).

    blender.exe -b <Match/<Kind>_<Sex>/Candidate.blend> -P snug_protector.py -- [--save]

The protector was fitted over the loose jacket (fit_protector_over_dobok.py) and stood 3.5-5 cm off the body inside and
5-8 cm outside. In the captured guards the elbows tuck in against the ribs and the upper arms hang close to the sides, so
that bulk is where the sleeves cut through it. Here the shell's inner surface is brought to INNER_GAP off the torso (room
for the jacket under it), never moved outward. The move is measured on the padded shell's inner surface and blurred
(BLUR) and fades out above the armpits (TOP_FULL, TOP_NONE), and every part of that protector style (shell, yoke, bindings, stitching, lacing, loops) takes the move at its
position, so the parts stay together and keep their thickness. Shape keys (the hip-driven hem fold) move with the
basis. Near the belt the move fades out (BELT_FADE above the belt top), so the hem still clears the band and knot.
The jacket and collar under the protector and just past its edges take the same move (fading out over FADE_OUT), so the
jacket keeps its place under it. The pull is capped at MAX_MOVE.

Run hide_covered_layers.py after it (what the protector covers has changed), then skin_protector_to_jacket.py;
build_match_fighters.sh does.
"""
import json
import math
import sys

import bpy
from mathutils import Vector
from mathutils.bvhtree import BVHTree
from mathutils.kdtree import KDTree

SAVE = '--save' in sys.argv
STYLES = ('Quilted_Lace_Back__', 'Smooth_Buckle_Back__')
INNER_GAP = .010     # m between the body and the shell's inner surface
BLUR = .03           # m, Gaussian sigma of the move field
FADE_OUT = .04       # m past the shell over which the jacket's share of the move fades out
BELT_FADE = .06      # m above the belt top over which the move fades in
MAX_MOVE = .035      # m: the largest pull in (the back and shoulders stand farthest off)
TOP_FULL, TOP_NONE = .04, .14   # m above spine_04: the pull fades out from TOP_FULL to TOP_NONE, so the yoke, the neck
                                # opening and the jacket and collar around them stay as fitted
ARM = ('upperarm', 'lowerarm', 'hand')

rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE' and o.name.startswith('RIG_Body_'))
pose_position = rig.data.pose_position
rig.data.pose_position = 'REST'
bpy.context.view_layer.update()


def world(obj):
    return (obj.parent.matrix_world @ obj.matrix_parent_inverse @ obj.matrix_basis) if obj.parent else obj.matrix_world


# The torso surface: the body without its arms (an upper arm beside the ribs must not count as the body there).
body = bpy.data.objects['Body']
bm, bw = body.data, world(body)
arm_groups = {g.index for g in body.vertex_groups if g.name.startswith(ARM)}
arm_weight = [sum(g.weight for g in v.groups if g.group in arm_groups) for v in bm.vertices]
bm.calc_loop_triangles()
bco = [bw @ v.co for v in bm.vertices]
torso = BVHTree.FromPolygons(bco, [tuple(t.vertices) for t in bm.loop_triangles
                                    if sum(arm_weight[i] for i in t.vertices) / 3 < .3], all_triangles=True)

belt = [bpy.data.objects[n] for n in ('Belt_Waistband', 'Belt') if bpy.data.objects.get(n)]
belt_top = max((world(o) @ v.co).z for o in belt for v in o.data.vertices) if belt else -1e9


spine_z = (rig.matrix_world @ rig.data.bones['spine_04'].head_local).z


def belt_factor(p):
    low = min(1.0, max(0.0, (p.z - belt_top) / BELT_FADE))
    high = min(1.0, max(0.0, (spine_z + TOP_NONE - p.z) / (TOP_NONE - TOP_FULL)))
    return low * high


report = {}
fields = []
worn_shell = next(o for o in bpy.data.objects if o.type == 'MESH' and o.name.startswith(STYLES)
                  and 'Padded_Torso_Shell' in o.name and not o.hide_render)
_w = world(worn_shell)
worn_shell.data.calc_loop_triangles()
old_shell = BVHTree.FromPolygons([_w @ v.co for v in worn_shell.data.vertices],
                                 [tuple(t.vertices) for t in worn_shell.data.loop_triangles], all_triangles=True)
for style in STYLES:
    parts = [o for o in bpy.data.objects if o.type == 'MESH' and o.name.startswith(style)]
    shell = next((o for o in parts if 'Padded_Torso_Shell' in o.name), None)
    if shell is None:
        continue
    sw, sn = world(shell), world(shell).to_3x3()
    samples = []
    for v in shell.data.vertices:
        p = sw @ v.co
        loc, _n, _i, dist = torso.find_nearest(p)
        if loc is None:
            continue
        if (sn @ v.normal).dot(p - loc) >= 0:     # outer surface
            continue
        excess = dist - INNER_GAP
        if excess > 0:
            samples.append((p, (loc - p).normalized() * min(excess, MAX_MOVE) * belt_factor(p)))
    kd = KDTree(len(samples))
    for i, (p, _d) in enumerate(samples):
        kd.insert(p, i)
    kd.balance()

    def move_at(p, kd=kd, samples=samples):
        acc, total = Vector(), 0.0
        found = kd.find_range(p, 2.5 * BLUR)
        if len(found) < 4:
            # Across the back opening (the lacing and its loops) there is no shell: take the nearest shell's move.
            found = kd.find_n(p, 16)
            near = found[0][2] if found else 0.0
            found = [(c, i, d - near) for c, i, d in found]
        for _co, i, d in found:
            g = math.exp(-.5 * (d / BLUR) ** 2)
            acc += samples[i][1] * g
            total += g
        return acc / total if total else Vector()

    worn = not shell.hide_render
    if worn:
        fields.append(move_at)
    moved = 0.0
    for obj in parts:
        mw = world(obj)
        inv = mw.inverted().to_3x3()
        keys = obj.data.shape_keys.key_blocks if obj.data.shape_keys else []
        for i, v in enumerate(obj.data.vertices):
            d = move_at(mw @ v.co)
            local = inv @ d
            v.co += local
            for key in keys:
                key.data[i].co += local
            moved = max(moved, d.length)
        obj.data.update()
    report[style] = {'inner_samples': len(samples), 'largest_move_cm': round(moved * 100, 1), 'worn': worn}

# The jacket and collar under the worn protector follow it in by the same move, so they keep their place under it (the
# jacket there is hidden, and at the edges it stays tucked under). Their share fades out past the protector's old surface.
if fields:
    move_at = fields[0]
    for name in ('Jacket', 'Jacket_Collar'):
        obj = bpy.data.objects.get(name)
        if obj is None:
            continue
        mw = world(obj)
        inv = mw.inverted().to_3x3()
        count = 0
        for v in obj.data.vertices:
            p = mw @ v.co
            loc, _n, _i, dist = old_shell.find_nearest(p)
            if loc is None:
                continue
            share = max(0.0, 1.0 - max(0.0, dist - .05) / FADE_OUT)
            if share <= 0:
                continue
            d = move_at(p) * share
            if d.length_squared == 0:
                continue
            v.co += inv @ d
            count += 1
        obj.data.update()
        report[name] = {'moved_vertices': count}

rig.data.pose_position = pose_position
print('PROTECTOR SNUG', json.dumps(report), flush=True)
if SAVE:
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_mainfile(compress=True)
