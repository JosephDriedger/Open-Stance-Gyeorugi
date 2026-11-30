"""Match fighters: bring the chest protector's sides and back down to the belt.

    blender.exe -b <Match/<Kind>_<Sex>/Candidate.blend> -P extend_protector_hem.py -- [--save]

A WT competition protector covers the trunk from the armpits to the belt all the way round (reference: Asian Games 2018
and Grand Prix photos): the side panels run straight down under the arm and the hem sits on the belt. Ours reached the
belt only at the front; at the sides and back the hem stopped about 10 cm above it, showing the jacket at the waist.

Round the torso in BINS directions (about spine_04's vertical axis), wherever the padded shell's lowest point stands
higher than the belt's top plus OVERLAP, every protector part (both styles) is stretched down in that direction: each
vertex keeps its share of the way between the shell's top and bottom there, so the panel, its stitching lines, bindings
and lacing all lengthen together and the top edge (armhole, collar) stays put. Each moved vertex then follows the
jacket's taper: it moves in or out by as much as the jacket's outer surface does between its old and new height in that
direction, so the shell keeps its gap over the jacket at the waist. Shape keys keep their offsets.

Run after cut_protector_armholes.py and before hide_covered_layers.py (build_match_fighters.sh).
"""
import json
import math
import sys

import bpy
from mathutils import Vector
from mathutils.bvhtree import BVHTree

SAVE = '--save' in sys.argv
STYLES = ('Quilted_Lace_Back__', 'Smooth_Buckle_Back__')
BINS = 72
OVERLAP = .006      # m: the hem ends this far above the belt's top, sitting on it
MAX_TAPER = .04     # m: the most a moved vertex follows the jacket in or out

rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE' and o.name.startswith('RIG_Body_'))
pose_position = rig.data.pose_position
rig.data.pose_position = 'REST'
bpy.context.view_layer.update()


def world(obj):
    return (obj.parent.matrix_world @ obj.matrix_parent_inverse @ obj.matrix_basis) if obj.parent else obj.matrix_world


centre = rig.matrix_world @ rig.data.bones['spine_04'].head_local


def angle_of(p):
    return math.atan2(p.y - centre.y, p.x - centre.x)


def bin_of(a):
    return int(round(a / (2 * math.pi) * BINS)) % BINS


def per_bin(points, pick):
    """pick (min/max) of z per direction bin, then filled across empty bins (the lacing gap) from the nearest filled ones."""
    vals = [None] * BINS
    for p in points:
        b = bin_of(angle_of(p))
        vals[b] = p.z if vals[b] is None else pick(vals[b], p.z)
    filled = [i for i, v in enumerate(vals) if v is not None]
    out = []
    for i in range(BINS):
        if vals[i] is not None:
            out.append(vals[i])
            continue
        lo = max((j for j in filled if j < i), default=filled[-1] - BINS)
        hi = min((j for j in filled if j > i), default=filled[0] + BINS)
        t = (i - lo) / max(hi - lo, 1)
        out.append(vals[lo % BINS] * (1 - t) + vals[hi % BINS] * t)
    return out


def at(table, a):
    x = a / (2 * math.pi) * BINS
    i0 = math.floor(x)
    t = x - i0
    return table[i0 % BINS] * (1 - t) + table[(i0 + 1) % BINS] * t


parts = [o for o in bpy.data.objects if o.type == 'MESH' and o.name.startswith(STYLES)]
shell = next(o for o in parts if o.name.endswith('Padded_Torso_Shell') and not o.hide_render)
sw = world(shell)
shell_pts = [sw @ v.co for v in shell.data.vertices]
top = per_bin(shell_pts, max)
bottom = per_bin(shell_pts, min)
belt = bpy.data.objects.get('Belt_Waistband') or bpy.data.objects['Belt']
bw = world(belt)
belt_top = per_bin([bw @ v.co for v in belt.data.vertices], max)
target = [min(bottom[i], belt_top[i] + OVERLAP) for i in range(BINS)]

# The jacket's outer surface, for its taper: the farthest hit of a ray out from the spine axis.
jacket = bpy.data.objects['Jacket']
jw = world(jacket)
jme = jacket.data
jme.calc_loop_triangles()
# The jacket's torso only: at the sides a ray out from the spine would otherwise meet the sleeve of the hanging arm.
arm = {g.index for g in jacket.vertex_groups if g.name.startswith(('upperarm', 'lowerarm', 'hand'))}
arm_share = [sum(g.weight for g in v.groups if g.group in arm) for v in jme.vertices]
jbvh = BVHTree.FromPolygons([jw @ v.co for v in jme.vertices],
                            [tuple(t.vertices) for t in jme.loop_triangles if max(arm_share[i] for i in t.vertices) < .3],
                            all_triangles=True)


def jacket_radius(a, z):
    d = Vector((math.cos(a), math.sin(a), 0.0))
    origin = Vector((centre.x, centre.y, z))
    r, start = None, 0.0
    for _ in range(8):
        hit = jbvh.ray_cast(origin + d * (start + 1e-4), d, .5)
        if hit[0] is None:
            break
        start = (hit[0] - origin).dot(d)
        r = start
    return r


report = {'bins_extended': sum(1 for i in range(BINS) if target[i] < bottom[i] - 1e-4),
          'largest_cm': round(max(bottom[i] - target[i] for i in range(BINS)) * 100, 1)}
for o in parts:
    mw = world(o)
    mwi = mw.inverted()
    me = o.data
    moves = {}
    for v in me.vertices:
        p = mw @ v.co
        a = angle_of(p)
        t_, b_, n_ = at(top, a), at(bottom, a), at(target, a)
        if n_ >= b_ - 1e-4 or p.z >= t_:
            continue
        share = max(0.0, (t_ - p.z) / max(t_ - b_, 1e-4))     # 0 at the top edge, 1 at the hem
        z = t_ - share * (t_ - n_)
        if abs(z - p.z) < 1e-5:
            continue
        r0, r1 = jacket_radius(a, p.z), jacket_radius(a, z)
        # Follow the jacket's taper, but never by more than the jacket could plausibly change over this drop.
        taper = (r1 - r0) if r0 is not None and r1 is not None else 0.0
        taper = max(-MAX_TAPER, min(MAX_TAPER, taper))
        radial = Vector((math.cos(a), math.sin(a), 0.0)) * taper
        q = Vector((p.x, p.y, z)) + radial
        moves[v.index] = mwi.to_3x3() @ (q - p)
    for i, m in moves.items():
        me.vertices[i].co += m
    if me.shape_keys:
        for kb in me.shape_keys.key_blocks:
            for i, m in moves.items():
                kb.data[i].co += m
    me.update()
    if moves:
        report[o.name] = len(moves)

rig.data.pose_position = pose_position
print('EXTEND HEM', json.dumps(report), flush=True)
if SAVE:
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_mainfile(compress=True)
