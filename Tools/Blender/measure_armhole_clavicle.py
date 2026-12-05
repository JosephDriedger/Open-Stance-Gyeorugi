"""Per captured clip and frame: how much of each clavicle's rotation keeps the jacket beside the armhole off the protector.

    blender.exe -b <Match/<Kind>_<Sex>/Candidate.blend> -P measure_armhole_clavicle.py -- <out.json> [Clip ...]

The protector rides spine_04 rigidly (rigid_protector.py) and the jacket it covers rides under it; the jacket just
outside the armhole keeps its own weights, mostly clavicle. A clavicle swung hard forward and in rolls that jacket into
the shell and out through its front and side. Easing the clavicle back toward rest clears it; the upper arm and the
spine do not (tested on Tall_Male: Block_Body_Rear, Evade_Duck, Feint_RearLift, Punch_ClinchBreak, Chamber_Rear, Walk,
Block_Head_Rear, Cover_Double).

Each clip is the baked retarget (Resources/Mocap/Session_2026-11-23/Retarget/<Clip>_Baked.fbx; every one when no clip is
named), the rig following it bone for bone. The jacket checked: the vertices the export keeps, off the forearms, less
than 0.7 upper arm, not fully under the shell (UnderProtector below 1), and not already over it at rest. A vertex is over
the shell when a ray straight out from the spine axis (spine_02 to neck_01) meets the shell before it, within 4 cm. Per
frame and side (the side of the jacket's rest position), k is 1 when that side is clear, else the largest influence of
the rig's copy of the captured clavicle rotation (6 halvings: 1/64) that clears it. Every 3rd frame is looked at first;
only frames near one that is not clear are searched. Shape keys at 0, as in game. A clip already in <out.json> is
skipped, so a stopped run carries on. Run it on a few builds in parallel (Tall_Male, Compact_Female and Stocky_Male
were used), one table each, splitting the clips over several processes per build.
Writes {clip: {"frames": n, "l": [k...], "r": [k...]}} for clips with any k below 1, adding to <out.json> as it goes.
Tools/Unreal/ease_clavicles.py takes the smallest k of every table in Saved/Logs/armhole_clavicle/ and eases the clips.
"""
import json
import os
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

ROOT = Path(__file__).resolve().parents[2]
RETARGET = ROOT / 'Resources/Mocap/Session_2026-11-23/Retarget'
ARGS = sys.argv[sys.argv.index('--') + 1:]
OUTF = ARGS[0]
CLIPS = ARGS[1:] or sorted(p.name[:-len('_Baked.fbx')] for p in RETARGET.glob('*_Baked.fbx'))
OVER = .04        # m: a jacket point this far outside the shell (along the ray from the spine axis) is over it
HALVINGS = 6
STEP = 3          # frames: the first pass looks at every STEP-th frame; frames near one that is not clear are searched

rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE' and o.name.startswith('RIG_Body_'))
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


def evaluated(o):
    hidden = []
    for m in o.modifiers:
        if m.type in ('SOLIDIFY', 'CLOTH'):
            hidden.append((m, m.show_viewport))
            m.show_viewport = False
    bpy.context.view_layer.update()
    e = o.evaluated_get(bpy.context.evaluated_depsgraph_get())
    me = e.to_mesh()
    me.calc_loop_triangles()
    co = np.array([(o.matrix_world @ v.co)[:] for v in me.vertices])
    tris = [tuple(t.vertices) for t in me.loop_triangles]
    e.to_mesh_clear()
    for m, s in hidden:
        m.show_viewport = s
    return co, tris


def follow(source):
    for pb in rig.pose.bones:
        for c in [c for c in pb.constraints if c.name.startswith('ArmholeFollow')]:
            pb.constraints.remove(c)
        if source is not None and pb.name in source.pose.bones:
            c = pb.constraints.new('COPY_ROTATION')
            c.name, c.target, c.subtarget = 'ArmholeFollow', source, pb.name
            if pb.name == 'pelvis':
                c = pb.constraints.new('COPY_LOCATION')
                c.name, c.target, c.subtarget = 'ArmholeFollowLoc', source, pb.name


def over_shell(j, s, tris, idx):
    """The points of idx that the shell lies between the spine axis and, within OVER."""
    bvh = BVHTree.FromPolygons([Vector(c) for c in s], tris, all_triangles=True)
    a = np.array((rig.matrix_world @ rig.pose.bones['spine_02'].head)[:])
    b = np.array((rig.matrix_world @ rig.pose.bones['neck_01'].head)[:])
    ax = (b - a) / np.linalg.norm(b - a)
    out = []
    for i in idx:
        p = j[i]
        o = a + ax * np.dot(p - a, ax)
        d = p - o
        L = np.linalg.norm(d)
        if L < 1e-4:
            continue
        hit = bvh.ray_cast(Vector(o), Vector(d / L), L)
        if hit[0] is not None and L - hit[3] < OVER:
            out.append(int(i))
    return out


rig.data.pose_position = 'REST'
bpy.context.view_layer.update()
s0, tris = evaluated(shell)
j0, _ = evaluated(jacket)
gn = {g.index: g.name for g in jacket.vertex_groups}
w = [{gn[g.group]: g.weight for g in v.groups} for v in jacket.data.vertices]
used = np.zeros(len(jacket.data.vertices), bool)
for p in jacket.data.polygons:
    used[list(p.vertices)] = True
fore = np.array([sum(x for k, x in ws.items() if k.startswith(('lowerarm', 'hand'))) for ws in w])
upper = np.array([sum(x for k, x in ws.items() if k.startswith('upperarm')) for ws in w])
cov = np.array([ws.get('UnderProtector', 0.0) for ws in w])
cand = np.where(used & (fore < .01) & (upper < .7) & (cov < .999))[0]
cand = np.setdiff1d(cand, over_shell(j0, s0, tris, cand))
by_side = {'l': cand[j0[cand][:, 0] > 0], 'r': cand[j0[cand][:, 0] <= 0]}
rig.data.pose_position = 'POSE'
out = json.load(open(OUTF)) if os.path.exists(OUTF) else {}


def clear(side):
    s, _ = evaluated(shell)
    j, _ = evaluated(jacket)
    return not over_shell(j, s, tris, by_side[side])


for clip in CLIPS:
    if clip in out:
        continue      # measured already (the table is added to as it goes, so a stopped run picks up where it was)
    before = set(bpy.data.objects)
    bpy.ops.import_scene.fbx(filepath=str(RETARGET / f'{clip}_Baked.fbx'), use_anim=True)
    new = [o for o in bpy.data.objects if o not in before]
    src = next(o for o in new if o.type == 'ARMATURE')
    follow(src)
    f0, f1 = (int(f) for f in src.animation_data.action.frame_range)
    n = f1 - f0 + 1
    ks = {'l': [1.0] * n, 'r': [1.0] * n}
    # every STEP-th frame first; then each frame within STEP of one that is not clear, side by side
    todo = {'l': set(), 'r': set()}
    for f in range(0, n, STEP):
        bpy.context.scene.frame_set(f0 + f)
        bpy.context.view_layer.update()
        for side in 'lr':
            if not clear(side):
                todo[side] |= set(range(max(0, f - STEP + 1), min(n, f + STEP)))
    for f in sorted(todo['l'] | todo['r']):
        bpy.context.scene.frame_set(f0 + f)
        for side in 'lr':
            if f not in todo[side]:
                continue
            cons = [c for c in rig.pose.bones['clavicle_' + side].constraints if c.name == 'ArmholeFollow']
            bpy.context.view_layer.update()
            if clear(side):
                continue
            lo, hi = 0.0, 1.0
            for _ in range(HALVINGS):
                mid = (lo + hi) / 2
                for c in cons:
                    c.influence = mid
                bpy.context.view_layer.update()
                lo, hi = (mid, hi) if clear(side) else (lo, mid)
            ks[side][f] = lo
            for c in cons:
                c.influence = 1.0
    eased = {sd: sum(x < 1 for x in ks[sd]) for sd in 'lr'}
    print('ARMHOLE', clip, 'frames', n, 'least k', min(ks['l']), min(ks['r']), 'frames eased', eased['l'], eased['r'], flush=True)
    if eased['l'] or eased['r']:
        out[clip] = {'frames': n, 'l': [round(x, 3) for x in ks['l']], 'r': [round(x, 3) for x in ks['r']]}
        json.dump(out, open(OUTF, 'w'))
    follow(None)
    for o in new:
        bpy.data.objects.remove(o, do_unlink=True)
