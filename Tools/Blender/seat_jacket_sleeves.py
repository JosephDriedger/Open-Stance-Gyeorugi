"""Match fighters: seat the jacket's torso under its sleeves, so the shoulder seam cannot tear open in the guards.

    blender.exe -b <Match/<Kind>_<Sex>/Candidate.blend> -P seat_jacket_sleeves.py -- [--save]

The jacket is three closed pieces once its thickness is baked (add_protector_dents.py): the torso and two sleeves. At
rest each sleeve's top lies over the torso's shoulder, but the two were skinned on their own: the sleeve top is mostly
upper arm, the torso under it mostly clavicle. When the upper arm swings forward (every guard; most in Mixed and Cross,
where the rear arm crosses the chest) the torso slides out through the sleeve, and the line where they cut through each
other shows as a jagged white tear over the back of the shoulder, in Blender and in game.

Here every torso vertex near a sleeve takes that sleeve's weights (read at the nearest point on the sleeve, blended in
from FAR to NEAR), so the layers move as one; and where the torso lies under the sleeve's inner surface closer than GAP
(or through it), it is pushed in to GAP under it, in every shape key alike, so the two cannot flicker through each
other. The torso under the arm (below UNDER around it) keeps its own weights: at the armpit it would follow the arm out
from under the sleeve when the arm crosses the chest.
Run after add_protector_dents.py (the baked thickness) and before add_jacket_shoulder_correctives.py (it smooths the
jacket as these weights move it); build_match_fighters.sh does. The protector keeps the weights skin_protector_to_jacket.py
gave it from the jacket before this: re-skinned from these, it follows the arm and its armholes and lacing twist.
"""
import json
import sys

import bmesh
import bpy
from mathutils.bvhtree import BVHTree

SAVE = '--save' in sys.argv
NEAR, FAR = .035, .08       # m from the sleeve: full sleeve weights inside NEAR, own weights beyond FAR
GAP = .004                  # m the torso keeps under the sleeve's inner surface
UNDER = -.8                 # the reweight fades in from this height around the arm (z of the arm-to-sleeve direction)
MAX_INFLUENCES = 8

rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE' and o.name.startswith('RIG_Body_'))
deform = {b.name for b in rig.data.bones if b.use_deform}
jacket = bpy.data.objects['Jacket']
assert not any(m.type == 'SOLIDIFY' for m in jacket.modifiers), 'bake the jacket thickness first (add_protector_dents.py)'
me = jacket.data
mw = jacket.matrix_world
mwi = mw.inverted()
gn = {g.index: g.name for g in jacket.vertex_groups}
weights = [{gn[g.group]: g.weight for g in v.groups if gn.get(g.group) in deform and g.weight > 0} for v in me.vertices]

# The closed pieces: the torso is the largest with little upper-arm weight, the sleeves are mostly upper arm.
bm = bmesh.new()
bm.from_mesh(me)
bm.faces.ensure_lookup_table()
piece_of, pieces = {}, []
for f in bm.faces:
    if f.index in piece_of:
        continue
    pieces.append([])
    stack = [f]
    piece_of[f.index] = len(pieces) - 1
    while stack:
        g = stack.pop()
        pieces[-1].append(g.index)
        for e in g.edges:
            for h in e.link_faces:
                if h.index not in piece_of:
                    piece_of[h.index] = len(pieces) - 1
                    stack.append(h)
piece_verts = [sorted({v.index for fi in fs for v in bm.faces[fi].verts}) for fs in pieces]
piece_polys = [[[v.index for v in bm.faces[fi].verts] for fi in fs] for fs in pieces]
bm.free()


def arm_share(vs):
    return sum(sum(w for n, w in weights[i].items() if n.startswith('upperarm')) for i in vs) / max(len(vs), 1)


shares = [arm_share(vs) for vs in piece_verts]
sleeves = [c for c, s in enumerate(shares) if s > .25]
torso = max((c for c, s in enumerate(shares) if s < .15), key=lambda c: len(piece_verts[c]))
assert len(sleeves) == 2, f'expected two sleeves, found pieces {[(len(v), round(s, 2)) for v, s in zip(piece_verts, shares)]}'

co = [mw @ v.co for v in me.vertices]
new_weights, push = {}, {}
rig.data.pose_position, pose_position = 'REST', rig.data.pose_position


def toward_arm(p, side):
    """Direction from p to the nearest point of that upper arm's bone (rest)."""
    a = rig.matrix_world @ rig.data.bones['upperarm_' + side].head_local
    b = rig.matrix_world @ rig.data.bones['lowerarm_' + side].head_local
    t = max(0.0, min(1.0, (p - a).dot(b - a) / max((b - a).length_squared, 1e-12)))
    return (a + (b - a) * t - p).normalized()


for c in sleeves:
    side = 'l' if sum(weights[i].get('upperarm_l', 0) for i in piece_verts[c]) > \
        sum(weights[i].get('upperarm_r', 0) for i in piece_verts[c]) else 'r'
    tris = [(p[0], p[k], p[k + 1]) for p in piece_polys[c] for k in range(1, len(p) - 1)]
    bvh = BVHTree.FromPolygons(co, tris, all_triangles=True)
    # The sleeve's inner surface: faces whose normal points to the arm inside it.
    inner = []
    for t in tris:
        n = (co[t[1]] - co[t[0]]).cross(co[t[2]] - co[t[0]])
        if n.length > 1e-12 and n.normalized().dot(toward_arm((co[t[0]] + co[t[1]] + co[t[2]]) / 3, side)) > 0:
            inner.append(t)
    inner_bvh = BVHTree.FromPolygons(co, inner, all_triangles=True)
    for i in piece_verts[torso]:
        loc, nor, ti, d = bvh.find_nearest(co[i], FAR)
        if loc is None:
            continue
        a, b, cc = tris[ti]
        v0, v1, v2 = co[b] - co[a], co[cc] - co[a], loc - co[a]
        d00, d01, d11, d20, d21 = v0.dot(v0), v0.dot(v1), v1.dot(v1), v2.dot(v0), v2.dot(v1)
        den = d00 * d11 - d01 * d01 or 1e-12
        w1 = (d11 * d20 - d01 * d21) / den
        w2 = (d00 * d21 - d01 * d20) / den
        target = {}
        for bw, vi in zip((1 - w1 - w2, w1, w2), (a, b, cc)):
            for n, w in weights[vi].items():
                target[n] = target.get(n, 0.0) + max(bw, 0.0) * w
        ts = sum(target.values()) or 1.0
        own = new_weights.get(i, weights[i])
        tot = sum(own.values()) or 1.0
        f = 1.0 if d <= NEAR else 1.0 - (d - NEAR) / (FAR - NEAR)
        # Only over the top of the arm (the shoulder seam): the torso at the armpit stays with the torso, or it
        # follows the arm out from under the sleeve when the arm crosses the chest.
        above = -toward_arm(loc, side).z
        f *= max(0.0, min(1.0, (above - UNDER) / .3))
        if f <= 0:
            continue
        new_weights[i] = {n: own.get(n, 0.0) / tot * (1 - f) + target.get(n, 0.0) / ts * f for n in set(own) | set(target)}
        # Under the sleeve: measured from the sleeve's inner surface along its normal (towards the arm), the torso
        # should be at least GAP in. Closer, or through the sleeve, it is pushed in; far outside it (not under this
        # sleeve at all, e.g. below the armpit) it is left alone.
        if d <= NEAR and f >= 1.0:
            iloc, inor, iti, idist = inner_bvh.find_nearest(co[i], NEAR)
            if iloc is not None:
                t = inner[iti]
                n = (co[t[1]] - co[t[0]]).cross(co[t[2]] - co[t[0]]).normalized()
                depth = (co[i] - iloc).dot(n)
                if -.02 < depth < GAP:
                    push[i] = n * (GAP - depth)

for i, nw in new_weights.items():
    top = sorted(nw.items(), key=lambda x: -x[1])[:MAX_INFLUENCES]
    s = sum(w for _, w in top) or 1.0
    for n in weights[i]:
        jacket.vertex_groups[n].remove([i])
    for n, w in top:
        (jacket.vertex_groups.get(n) or jacket.vertex_groups.new(name=n)).add([i], w / s, 'REPLACE')

# The push, in rest space, on the mesh and on every shape key (each key keeps its own offset from the basis).
local = {i: mwi.to_3x3() @ p for i, p in push.items()}
for i, p in local.items():
    me.vertices[i].co += p
if me.shape_keys:
    for kb in me.shape_keys.key_blocks:
        for i, p in local.items():
            kb.data[i].co += p
me.update()
rig.data.pose_position = pose_position

report = {'pieces': [len(v) for v in piece_verts], 'torso': torso, 'sleeves': sleeves,
          'reweighted': len(new_weights), 'pushed': len(push),
          'largest_push_mm': round(max((p.length for p in push.values()), default=0) * 1000, 1)}
print('SEAT SLEEVES', json.dumps(report), flush=True)
if SAVE:
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_mainfile(compress=True)
