"""Audit a match body for gear that bends or layers that pass through each other, in the captured guards.

    blender.exe -b <Match/<Kind>_<Sex>/Candidate.blend> -P audit_gear_layers.py -- [<pose.fbx> ...] [--json=<out>]

Each pose is an FBX of a guard clip exported from Unreal (Saved/Exports/GuardPose/AS_Mocap_Guard_<Guard>.fbx); the rig
copies each bone's rotation change from rest at 1.2 s (as the guard holds in game). Reported per pose:
  - protector_bend_cm: how far the protector's padded shell strays from moving as one rigid piece (best-fit rigid
    transform from rest; max and 99th percentile). A foam shell should not bend.
  - jacket_through_protector: jacket vertices under the shell at rest (on its body side) that end up on its outside.
  - skin_through_jacket: body skin vertices (those the export keeps: the mask modifiers applied) under the jacket at rest
    that end up outside it.
Shape keys are all at 0 (as in game with nothing pressing).
"""
import json
import sys

import bpy
import numpy as np
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree

ARGS = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
POSES = [a for a in ARGS if not a.startswith('--')]
OUT = next((a.split('=', 1)[1] for a in ARGS if a.startswith('--json=')), None)
rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE' and o.name.startswith('RIG_Body_'))
# As in game: every shape key at 0 and nothing driving them (Blender drives the protector's hip keys from the thighs).
for o in bpy.data.objects:
    if o.type == 'MESH' and o.data.shape_keys:
        ad = o.data.shape_keys.animation_data
        if ad:
            for d in ad.drivers:
                d.mute = True
        for k in o.data.shape_keys.key_blocks:
            k.value = 0.0
shell = next(o for o in bpy.data.objects if o.type == 'MESH' and o.name.endswith('Padded_Torso_Shell') and not o.hide_render)
jacket = bpy.data.objects['Jacket']
body = bpy.data.objects['Body']


def evaluated(o, keep_masks):
    """World-space vertices and triangles of o as deformed now. keep_masks: apply its mask modifiers (as the export)."""
    hidden = []
    for m in o.modifiers:
        if m.type in ('SOLIDIFY', 'CLOTH') or (m.type == 'MASK' and not keep_masks):
            hidden.append((m, m.show_viewport))
            m.show_viewport = False
    bpy.context.view_layer.update()
    dg = bpy.context.evaluated_depsgraph_get()
    e = o.evaluated_get(dg)
    me = e.to_mesh()
    me.calc_loop_triangles()
    co = np.array([(o.matrix_world @ v.co)[:] for v in me.vertices])
    tris = [tuple(t.vertices) for t in me.loop_triangles]
    e.to_mesh_clear()
    for m, s in hidden:
        m.show_viewport = s
    return co, tris


def side_of(points, co, tris, reach):
    """For each point: (signed distance along the normal of the nearest surface within reach, that triangle), or nan."""
    bvh = BVHTree.FromPolygons([Vector(c) for c in co], tris, all_triangles=True)
    out = np.full(len(points), np.nan)
    faces = np.full(len(points), -1)
    for i, p in enumerate(points):
        loc, nor, ti, d = bvh.find_nearest(Vector(p), reach)
        if loc is not None:
            out[i] = (Vector(p) - loc).dot(nor)
            faces[i] = ti
    return out, faces


def side_against(points, faces, co, tris):
    """Signed distance of each point from the plane of its own triangle (as it is now): the triangle it was nearest at
    rest, so coincident surfaces (a shell's doubled faces) cannot swap in and flip the sign."""
    out = np.full(len(points), np.nan)
    for i, (p, f) in enumerate(zip(points, faces)):
        if f < 0:
            continue
        a, b, c = (np.array(co[k]) for k in tris[f])
        n = np.cross(b - a, c - a)
        n /= np.linalg.norm(n) or 1.0
        out[i] = float(np.dot(p - a, n))
    return out


def pose(fbx):
    before = set(bpy.data.objects)
    bpy.ops.import_scene.fbx(filepath=fbx, automatic_bone_orientation=False, ignore_leaf_bones=False)
    new = [o for o in bpy.data.objects if o not in before]
    src = next(o for o in new if o.type == 'ARMATURE')
    act = src.animation_data.action if src.animation_data else None
    sc = bpy.context.scene
    if act:
        sc.frame_set(int(round(act.frame_range[0] + 1.2 * sc.render.fps / sc.render.fps_base)))
    rig.data.pose_position = 'POSE'
    for pb in rig.pose.bones:
        pb.matrix_basis = Matrix()
    bpy.context.view_layer.update()

    def depth(b):
        n = 0
        while b.parent:
            b, n = b.parent, n + 1
        return n
    sw, dw = src.matrix_world, rig.matrix_world
    R = dw.to_quaternion()
    for pb in sorted(rig.pose.bones, key=lambda p: depth(p.bone)):
        sp = src.pose.bones.get(pb.name)
        if not sp:
            continue
        delta = (sw @ sp.matrix).to_quaternion() @ (sw @ sp.bone.matrix_local).to_quaternion().inverted()
        rot = ((R.inverted() @ delta @ R) @ pb.bone.matrix_local.to_quaternion()).to_matrix().to_4x4()
        pb.matrix = Matrix.Translation(pb.matrix.translation.copy()) @ rot
        bpy.context.view_layer.update()
    for o in new:
        bpy.data.objects.remove(o, do_unlink=True)
    bpy.context.view_layer.update()


def rigid_residual(a, b):
    ca, cb = a.mean(0), b.mean(0)
    u, s, vt = np.linalg.svd((a - ca).T @ (b - cb))
    d = np.sign(np.linalg.det(vt.T @ u.T))
    r = vt.T @ np.diag([1, 1, d]) @ u.T
    fit = (a - ca) @ r.T + cb
    return np.linalg.norm(fit - b, axis=1) * 100


rig.data.pose_position = 'REST'
bpy.context.view_layer.update()
shell_rest, shell_tris = evaluated(shell, True)
jacket_rest, jacket_tris = evaluated(jacket, False)
skin_rest, _ = evaluated(body, True)
jacket_side0, jacket_face = side_of(jacket_rest, shell_rest, shell_tris, .03)
skin_side0, skin_face = side_of(skin_rest, jacket_rest, jacket_tris, .03)
# Under the shell at rest: nearest shell surface faces away from the jacket point (the shell's inside faces the body).
# The sleeves are left out: they move with the arms, which the game keeps off the protector (its arm contact).
_arm = {g.index for g in jacket.vertex_groups if g.name.startswith(('upperarm', 'lowerarm', 'hand'))}
_torso = np.array([sum(g.weight for g in v.groups if g.group in _arm) <= .3 for v in jacket.data.vertices])
_used = np.zeros(len(jacket.data.vertices), bool)
for p_ in jacket.data.polygons: _used[list(p_.vertices)] = True
# Only jacket the shell covers (rigid_protector.py's UnderProtector at 1, when it is there): jacket seen through the lacing
# gap or beside an edge lies next to the shell, not under it.
_ug = jacket.vertex_groups.get('UnderProtector')
_cov = np.ones(len(jacket.data.vertices), bool)
if _ug is not None:
    _cov[:] = False
    for v in jacket.data.vertices:
        for g in v.groups:
            if g.group == _ug.index and g.weight >= .999:
                _cov[v.index] = True
under = np.where((jacket_side0 > 0.0005) & _torso & _used & _cov)[0]
report = {}
# Jacket edges (visible faces only) for stretch: an edge more than STRETCH times its rest length is fabric torn into a sheet.
STRETCH = 1.6
_jm = jacket.data
_ef = {k for p_ in _jm.polygons for k in p_.edge_keys}
_edges = np.array([e.vertices[:] for e in _jm.edges if e.key in _ef])
_rest_len = np.linalg.norm(jacket_rest[_edges[:, 0]] - jacket_rest[_edges[:, 1]], axis=1)
for fbx in POSES:
    pose(fbx)
    s, _ = evaluated(shell, True)
    bend = rigid_residual(shell_rest, s)
    j, _ = evaluated(jacket, False)
    k, _ = evaluated(body, True)
    jside = side_against(j[under], jacket_face[under], s, shell_tris)
    flipped = int(np.sum(~(jside > -0.003)))
    if '--where' in ARGS:
        import collections
        gn = {g.index: g.name for g in jacket.vertex_groups}
        c = collections.Counter()
        for i in under[~(jside > -0.003)]:
            v = jacket.data.vertices[int(i)]
            ws = sorted(((g.weight, gn[g.group]) for g in v.groups if gn[g.group] in {b.name for b in rig.data.bones}), reverse=True)[:2]
            up = next((g.weight for g in v.groups if gn[g.group] == 'UnderProtector'), -1)
            c[(tuple(n for _, n in ws), round(up, 1), round(float(jacket_rest[int(i)][2]), 1))] += 1
        print('WHERE', c.most_common(12))
        ca, cb = shell_rest.mean(0), s.mean(0)
        u_, s_, vt_ = np.linalg.svd((shell_rest - ca).T @ (s - cb)); R_ = vt_.T @ u_.T
        bad = under[~(jside > -0.003)][:6]
        for i in bad:
            exp = (jacket_rest[int(i)] - ca) @ R_.T + cb
            print('RIGIDCHK', int(i), 'off from shell motion cm', round(float(np.linalg.norm(exp - j[int(i)])) * 100, 2))
            b0 = BVHTree.FromPolygons([Vector(c) for c in shell_rest], shell_tris, all_triangles=True)
            b1 = BVHTree.FromPolygons([Vector(c) for c in s], shell_tris, all_triangles=True)
            r0 = b0.find_nearest(Vector(jacket_rest[int(i)]), .03); r1 = b1.find_nearest(Vector(j[int(i)]), .10); r2 = b1.find_nearest(Vector(j[int(i)]))
            print('NEAR', int(i), 'rest face', r0[2], round(r0[3]*1000,1), 'posed face', r1[2], round(r1[3]*1000,1), 'unbounded', r2[2], round(r2[3]*1000,1))
        for i in bad:
            i = int(i)
            print('PT', i, 'rest side mm', round(float(jacket_side0[i]) * 1000, 1), 'posed side mm', round(float(jside[list(under).index(i)]) * 1000, 1),
                  'moved cm', round(float(np.linalg.norm(j[i] - jacket_rest[i])) * 100, 1))
    sk = np.where(skin_side0 > 0.0005)[0]
    kside = side_against(k[sk], skin_face[sk], j, jacket_tris)
    skin_out = int(np.sum(~(kside > -0.003)))
    if '--where' in ARGS:
        import collections
        bg = {g.index: g.name for g in body.vertex_groups}
        c = collections.Counter()
        bones = {b.name for b in rig.data.bones}
        for i in sk[~(kside > -0.003)]:
            v = body.data.vertices[int(i)] if int(i) < len(body.data.vertices) else None
            zc = round(float(skin_rest[int(i)][2]), 1)
            c[zc] += 1
        print('SKINWHERE z', sorted(c.items()))
    _len = np.linalg.norm(j[_edges[:, 0]] - j[_edges[:, 1]], axis=1)
    stretched = int(np.sum(_len > STRETCH * np.maximum(_rest_len, 1e-5)))
    name = fbx.replace('\\', '/').rsplit('/', 1)[-1].replace('.fbx', '')
    report[name] = {'protector_bend_cm': {'max': round(float(bend.max()), 2), 'p99': round(float(np.percentile(bend, 99)), 2)},
                    'jacket_through_protector': flipped, 'jacket_checked': len(under),
                    'skin_through_jacket': skin_out, 'skin_checked': len(sk), 'jacket_stretched_edges': stretched}
    print('AUDIT', name, json.dumps(report[name]), flush=True)
    rig.data.pose_position = 'REST'
    bpy.context.view_layer.update()
if OUT:
    with open(OUT, 'w') as f:
        json.dump(report, f, indent=1)
