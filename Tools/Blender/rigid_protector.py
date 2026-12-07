"""Match fighters: a rigid chest protector, with the jacket it covers riding under it.

    blender.exe -b <Match/<Kind>_<Sex>/Candidate.blend> -P rigid_protector.py -- [--save]

A competition protector is a stiff foam shell. Skinned to the jacket's weights (skin_protector_to_jacket.py) it followed
the clavicles, the upper arms and the pelvis, and bent 5 to 9 cm out of shape in the captured guards; the jacket it
covers, reweighted afterwards (refine_match_weights.py, seat_jacket_sleeves.py), then passed through it.

Here:
  1. Every protector part (shell, yoke, bindings, stitching, lacing, loops; both styles) rides spine_04 alone: one rigid
     piece with the chest, never bent by an arm, a clavicle, the spine's flex or the hips (audit_gear_layers.py measures
     0 cm in every captured guard). OS_PROTECTOR_SPINE=spine_03,spine_04,spine_05 blends those by height instead (about
     2 cm of flex).
  2. Every jacket, collar and skirt vertex the shell covers at rest (under it, within COVER of its inner surface) takes
     the shell's weights at its nearest point and is tucked GAP under it; beyond the shell's edge the jacket keeps its
     own weights, fading in over FADE. The covered share is kept as the vertex group UnderProtector (1 covered, 0 free)
     for add_jacket_shoulder_correctives.py, which leaves those vertices alone.
  3. The arm-press dents (ArmPress_*; add_protector_dents.py) are removed from the protector and the jacket: the foam does
     not give; the game keeps the arms on its surface instead (OpenStanceFighterAnimInstance).
The protector's hip keys (HipRetract_*) stay; nothing drives them in game.
Run after seat_jacket_sleeves.py and before add_jacket_shoulder_correctives.py; build_match_fighters.sh does.
"""
import json
import sys

import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

SAVE = '--save' in sys.argv
# --protector-only: step 1 and the protector's dents (3) alone. The jacket and skin keep their own weights and every face:
# the match fighters' separate pieces (build_match_pieces.sh), where the garments are cloth that collides with the shell.
PROTECTOR_ONLY = '--protector-only' in sys.argv
# --keep-faces: the fighter in pieces (build_match_pieces.sh). The jacket under the shell still rides with it and is tucked
# under the foam (a strapped-on protector holds the jacket under it), but no face is removed and no skin is hidden: every
# piece stays whole and the game's cloth collision does the rest.
KEEP_FACES = '--keep-faces' in sys.argv
PROTECTOR = ('Quilted_Lace_Back__', 'Smooth_Buckle_Back__')
GARMENTS = ('Jacket', 'Jacket_Collar', 'Jacket_Skirt')
SPINE = tuple(__import__('os').environ.get('OS_PROTECTOR_SPINE', 'spine_04').split(','))
COVER = .035      # m: a jacket vertex this close under the shell's inner surface is covered
FADE = .05        # m: beyond the shell, own weights fade back in over this distance
GAP = .003        # m: a covered vertex sits at least this far under the shell's inner surface
POKE = .06        # m: a jacket vertex at most this far out through the shell (straight out from the spine) is tucked
SKIN_REACH = .10  # m: body skin with the shell this close straight out from it is under the protector
ARM = ('upperarm', 'lowerarm', 'hand')
ARM_SHARE = .45   # a jacket vertex this much on the arm bones keeps its own weights; the shell's share fades in below
HEM_FADE = .08    # m above the hem over which the covered jacket's chest-bone share fades in
REWEIGHT = __import__('os').environ.get('OS_RIGID_REWEIGHT', '1') == '1'
KEEP_RINGS = 4    # rings of jacket faces kept inside the shell's edge when the hidden jacket is removed

rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE' and o.name.startswith('RIG_Body_'))
pose_position = rig.data.pose_position
rig.data.pose_position = 'REST'
bpy.context.view_layer.update()
deform = {b.name for b in rig.data.bones if b.use_deform}
head = {n: rig.matrix_world @ rig.data.bones[n].head_local for n in SPINE}
axis_origin = rig.matrix_world @ rig.data.bones['spine_04'].head_local
axis_dir = ((rig.matrix_world @ rig.data.bones['spine_05'].head_local) - (rig.matrix_world @ rig.data.bones['spine_03'].head_local)).normalized()
heights = [(head[n] - head[SPINE[0]]).dot(axis_dir) for n in SPINE]


def spine_weights(p):
    """spine_03..05 by height along the spine: linear between neighbouring joints, all spine_03 below it, all spine_05 above."""
    if len(SPINE) == 1:
        return {SPINE[0]: 1.0}
    u = (p - head[SPINE[0]]).dot(axis_dir)
    if u <= heights[0]:
        return {SPINE[0]: 1.0}
    for i in range(len(SPINE) - 1):
        if u <= heights[i + 1]:
            t = (u - heights[i]) / max(heights[i + 1] - heights[i], 1e-6)
            return {SPINE[i]: 1.0 - t, SPINE[i + 1]: t}
    return {SPINE[-1]: 1.0}


def world_matrix(obj):
    return (obj.parent.matrix_world @ obj.matrix_parent_inverse @ obj.matrix_basis) if obj.parent else obj.matrix_world


def set_weights(obj, index, weights):
    for g in obj.vertex_groups:
        if g.name in deform:
            g.remove([index])
    for n, w in weights.items():
        if w > 1e-4:
            (obj.vertex_groups.get(n) or obj.vertex_groups.new(name=n)).add([index], w, 'REPLACE')


def drop_dents(obj):
    if not obj.data.shape_keys:
        return 0
    n = 0
    for kb in list(obj.data.shape_keys.key_blocks):
        if kb.name.startswith('ArmPress_'):
            obj.shape_key_remove(kb)
            n += 1
    return n


report = {'dents_removed': 0}
parts = [o for o in bpy.data.objects if o.type == 'MESH' and o.name.startswith(PROTECTOR)]
for o in parts:
    mw = world_matrix(o)
    # The shoulder straps (build_protector.py) keep their own blend to the clavicles over the shoulders.
    if 'Shoulder_Strap' not in o.name:
        for v in o.data.vertices:
            set_weights(o, v.index, spine_weights(mw @ v.co))
    report['dents_removed'] += drop_dents(o)
report['protector_parts'] = len(parts)

# The worn shell (whichever style is shown), at rest, for what it covers.
shell = next(o for o in parts if o.name.endswith('Padded_Torso_Shell') and not o.hide_render)
smw = world_matrix(shell)
sme = shell.data
sme.calc_loop_triangles()
sco = [smw @ v.co for v in sme.vertices]
stris = [tuple(t.vertices) for t in sme.loop_triangles]
bvh = BVHTree.FromPolygons(sco, stris, all_triangles=True)
hem_z = min(p.z for p in sco)

for name in (() if PROTECTOR_ONLY else GARMENTS):
    g = bpy.data.objects.get(name)
    if g is None:
        continue
    mw = world_matrix(g)
    mwi = mw.inverted()
    under = g.vertex_groups.get('UnderProtector') or g.vertex_groups.new(name='UnderProtector')
    gn = {x.index: x.name for x in g.vertex_groups}
    moves = {}
    covered = 0
    arm_groups = {x.index for x in g.vertex_groups if x.name.startswith(ARM)}
    for v in g.data.vertices:
        p = mw @ v.co
        # The sleeves (and anything mostly arm) keep their own weights: the arm moves on its own under its sleeve. Between,
        # the shell's share fades out with the arm's (ARM_SHARE): a hard switch tore the jacket behind the shoulder in guard.
        arm_share = sum(x.weight for x in v.groups if x.group in arm_groups)
        if arm_share >= ARM_SHARE:
            under.add([v.index], 0.0, 'REPLACE')
            continue
        arm_keep = 1.0 - arm_share / ARM_SHARE
        loc, nor, ti, d = bvh.find_nearest(p, COVER + FADE)
        if loc is None:
            under.add([v.index], 0.0, 'REPLACE')
            continue
        # Under the shell: straight out from the spine axis through the point, the shell is met within SKIN_REACH. (The
        # shell's surfaces are doubled in places, so the nearest face's normal cannot tell under from over.)
        out = Vector((p.x - axis_origin.x, p.y - axis_origin.y, 0.0))
        hit = bvh.ray_cast(p, out.normalized(), SKIN_REACH) if out.length > 1e-6 else (None,)
        # Or through it: straight out from the spine axis at the point's height, the shell's inner surface is met short
        # of the point, by at most POKE (the unpressed jacket, restore_uncovered_jacket.py --all).
        through = None
        if hit[0] is None and out.length > 1e-6:
            a = Vector((axis_origin.x, axis_origin.y, p.z))
            h = bvh.ray_cast(a, out.normalized(), out.length + .01)
            if h[0] is not None and out.length - h[3] < POKE:
                through = h[3]
        if hit[0] is not None or through is not None:
            f = 1.0
        else:
            f = max(0.0, 1.0 - d / FADE)
        geometric = f
        f *= arm_keep
        under.add([v.index], f, 'REPLACE')
        if f <= 0.0:
            continue
        own = {gn[x.group]: x.weight for x in v.groups if gn.get(x.group) in deform and x.weight > 0}
        tot = sum(own.values()) or 1.0
        shell_w = spine_weights(loc)
        # Near the hem the jacket keeps its own (hip) weights: the hem and the belt cover it there, and the hips tip
        # under the rigid shell in a guard. The chest bone's share fades in over HEM_FADE above the hem.
        fw = f * max(0.0, min(1.0, (p.z - hem_z) / HEM_FADE))
        mix = {n: own.get(n, 0.0) / tot * (1.0 - fw) + shell_w.get(n, 0.0) * fw for n in set(own) | set(shell_w)}
        top = dict(sorted(mix.items(), key=lambda x: -x[1])[:4])
        s = sum(top.values()) or 1.0
        if REWEIGHT:
            set_weights(g, v.index, {n: w / s for n, w in top.items()})
        if geometric >= 1.0:
            covered += 1
            if through is not None:
                moves[v.index] = mwi.to_3x3() @ (-out.normalized() * (out.length - through + GAP))
            elif hit[3] < GAP:
                moves[v.index] = mwi.to_3x3() @ (-out.normalized() * (GAP - hit[3]))
    for i, m in moves.items():
        g.data.vertices[i].co += m
    if g.data.shape_keys:
        for kb in g.data.shape_keys.key_blocks:
            for i, m in moves.items():
                kb.data[i].co += m
    g.data.update()
    report['dents_removed'] += drop_dents(g)
    # The jacket wholly under the shell is never seen: its faces go, so none of it can show through the protector
    # whatever the engine's skinning does. A margin of KEEP_RINGS rings of faces is kept inside the shell's edge.
    # (Not the skirt: the game simulates it as cloth.)
    removed = 0
    if name == 'Jacket' and not KEEP_FACES:
        import bmesh
        f_of = {}
        for v in g.data.vertices:
            for x in v.groups:
                if x.group == under.index:
                    f_of[v.index] = x.weight
        bm = bmesh.new()
        bm.from_mesh(g.data)
        bm.verts.ensure_lookup_table()
        inside = {v for v in bm.verts if f_of.get(v.index, 0.0) >= 1.0}
        for _ in range(KEEP_RINGS):
            border = {v for v in inside if any(e.other_vert(v) not in inside for e in v.link_edges)}
            inside -= border
        dead = [f for f in bm.faces if all(v in inside for v in f.verts)]
        removed = len(dead)
        bmesh.ops.delete(bm, geom=dead, context='FACES')
        loose = [v for v in bm.verts if not v.link_faces]
        bmesh.ops.delete(bm, geom=loose, context='VERTS')
        bm.to_mesh(g.data)
        bm.free()
        g.data.update()
    report[name] = {'covered': covered, 'tucked': len(moves), 'faces_removed': removed}

# 4. The body's skin under the protector (under the jacket under it) is hidden like the skin under the jacket: it moves
# with the spine and the hips inside the rigid shell, and would otherwise show through the jacket there. Not the arms.
body = bpy.data.objects.get('Body')
cover = body.vertex_groups.get('CoveredBy_Jacket') if body and not PROTECTOR_ONLY and not KEEP_FACES else None
if cover is not None:
    bw = world_matrix(body)
    arm_groups = {x.index for x in body.vertex_groups if x.name.startswith(ARM)}
    hidden = []
    for v in body.data.vertices:
        if sum(x.weight for x in v.groups if x.group in arm_groups) > .3:
            continue
        p = bw @ v.co
        out = Vector((p.x - axis_origin.x, p.y - axis_origin.y, 0.0))
        if out.length < 1e-6:
            continue
        hit = bvh.ray_cast(p, out.normalized(), SKIN_REACH)
        if hit[0] is not None:
            hidden.append(v.index)
    cover.add(hidden, 1.0, 'REPLACE')
    report['skin_hidden_under_protector'] = len(hidden)

rig.data.pose_position = pose_position
print('RIGID PROTECTOR', json.dumps(report), flush=True)
if SAVE:
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_mainfile(compress=True)
