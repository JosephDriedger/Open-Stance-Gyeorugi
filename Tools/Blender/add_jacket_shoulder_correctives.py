"""Match fighters: jacket shoulder correctives, so the jacket does not fold over itself when an arm is raised high.

    blender.exe -b <Match/<Kind>_<Sex>/Candidate.blend> -P add_jacket_shoulder_correctives.py -- [--save]

In the captured high guard the rear shoulder rolls forward with the upper arm swung forward and in. Linear blend
skinning then folds the jacket over itself at the back of that shoulder: a dark pocket that shows from behind. Weight smoothing does not
remove it (refine_match_weights.py measures stretch; a fold is a bend). The gear-free jacket does the same.

Per side this:
  1. Poses the rig at the frame of REFERENCE (and its _Mirror for the right arm) where that upper arm swings furthest
     from straight down.
  2. Smooths the jacket in posed space around that shoulder (Taubin smoothing, which keeps the volume) inside a soft
     region: within REACH of the shoulder joint, off the forearm.
  3. Maps the smoothed offset back to rest space through each vertex's own skinning, as shape key
     ShoulderFold_<l|r>. At the reference pose, skinning plus the key gives the smoothed jacket.
It stores that upper arm's direction at the reference pose in the torso frame (Lateral, Forward, Up, the frame of
measure_protector_profile.py) as ShoulderFoldRef_<l|r> on the jacket; measure_protector_profile.py puts it in the
game's table, and UOpenStanceFighterAnimInstance fades the key in as the upper arm comes within 35 degrees of it.
(In the guards the upper arm is not raised high: it hangs about 35 degrees from straight down, swung forward and in
while the shoulder rolls, and that is what folds the jacket.)

The jacket must already carry its fabric thickness (add_protector_dents.py bakes it) and is flagged
PreserveExportShapeKeys. Run after add_protector_dents.py (build_match_fighters.sh does).
"""
import json
import math
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Vector

SAVE = '--save' in sys.argv
ROOT = Path(__file__).resolve().parents[2]
REFERENCE = ROOT / 'Resources/Mocap/Session_2026-11-23/Retarget/Guard_High{}_Baked.fbx'
REACH = .20            # m from the shoulder joint: the smoothed region (soft edge over the outer half)
ITERATIONS, LAMBDA, MU = 40, .5, -.53

rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE' and o.name.startswith('RIG_Body_'))
pose_position = rig.data.pose_position
rig.data.pose_position = 'POSE'
jacket = bpy.data.objects['Jacket']
assert not any(m.type == 'SOLIDIFY' for m in jacket.modifiers), 'bake the jacket thickness first (add_protector_dents.py)'


def follow(source):
    for pb in rig.pose.bones:
        for c in [c for c in pb.constraints if c.name.startswith('CorrectiveFollow')]:
            pb.constraints.remove(c)
        if source is not None and pb.name in source.pose.bones:
            c = pb.constraints.new('COPY_ROTATION')
            c.name, c.target, c.subtarget = 'CorrectiveFollow', source, pb.name
            if pb.name == 'pelvis':
                c = pb.constraints.new('COPY_LOCATION')
                c.name, c.target, c.subtarget = 'CorrectiveFollowLoc', source, pb.name


def torso_frame():
    P = lambda b: rig.matrix_world @ rig.pose.bones[b].head
    up = (P('spine_05') - P('spine_03')).normalized()
    lat = P('clavicle_r') - P('clavicle_l')
    lat = (lat - up * lat.dot(up)).normalized()
    fwd = up.cross(lat).normalized()
    lacing = [o for o in bpy.data.objects if o.type == 'MESH' and 'Crossed_Back_Lacing' in o.name and not o.hide_render]
    if lacing:
        dg = bpy.context.evaluated_depsgraph_get()
        pts = []
        for o in lacing:
            e = o.evaluated_get(dg)
            m = e.to_mesh()
            pts += [o.matrix_world @ v.co for v in m.vertices]
            e.to_mesh_clear()
        back = sum(pts, Vector()) / len(pts)
        if (back - P('spine_04')).dot(fwd) > 0:
            fwd = -fwd
    return lat, fwd, up


def elevation(side):
    """Degrees between the upper arm and straight down along the torso (spine_05 to spine_03)."""
    P = lambda b: rig.matrix_world @ rig.pose.bones[b].head
    down = (P('spine_03') - P('spine_05')).normalized()
    arm = (P('lowerarm_' + side) - P('upperarm_' + side)).normalized()
    return math.degrees(math.acos(max(-1.0, min(1.0, arm.dot(down)))))


me = jacket.data
if me.shape_keys:
    for kb in list(me.shape_keys.key_blocks):
        if kb.name.startswith('ShoulderFold_'):
            jacket.shape_key_remove(kb)
    keys_mute = [(kb, kb.mute) for kb in me.shape_keys.key_blocks]
else:
    jacket.shape_key_add(name='Basis', from_mix=False)
    keys_mute = []
n = len(me.vertices)
rest = np.array([v.co[:] for v in me.vertices])
edges = np.array([e.vertices[:] for e in me.edges])
deg = np.bincount(edges.ravel(), minlength=n).astype(float)
bones = {g.index: g.name for g in jacket.vertex_groups if g.name in rig.pose.bones}
weights = [[(bones[g.group], g.weight) for g in v.groups if g.group in bones and g.weight > 0] for v in me.vertices]
mw = jacket.matrix_world
RW = np.array(rig.matrix_world)
RWI = np.linalg.inv(RW)


def skin_matrices():
    """Per vertex, the 3x3 part of its blended skinning transform (world space), from the current pose."""
    mats = {}
    for pb in rig.pose.bones:
        mats[pb.name] = RW @ np.array(pb.matrix @ rig.data.bones[pb.name].matrix_local.inverted()) @ RWI
    out = np.zeros((n, 3, 3))
    for i, ws in enumerate(weights):
        total = sum(w for _, w in ws) or 1.0
        for b, w in ws:
            out[i] += (w / total) * mats[b][:3, :3]
    return out


def laplacian(p):
    acc = np.zeros_like(p)
    np.add.at(acc, edges[:, 0], p[edges[:, 1]])
    np.add.at(acc, edges[:, 1], p[edges[:, 0]])
    return acc / np.maximum(deg, 1)[:, None] - p


report = {}
for side, mirror in (('l', ''), ('r', '_Mirror')):
    before = set(bpy.data.objects)
    bpy.ops.import_scene.fbx(filepath=str(REFERENCE).format(mirror), use_anim=True)
    new = [o for o in bpy.data.objects if o not in before]
    src = next(o for o in new if o.type == 'ARMATURE')
    follow(src)
    f0, f1 = (int(f) for f in src.animation_data.action.frame_range)
    best = (-1.0, f0)
    for f in range(f0, f1 + 1, 6):
        bpy.context.scene.frame_set(f)
        best = max(best, (elevation(side), f))
    bpy.context.scene.frame_set(best[1])
    bpy.context.view_layer.update()
    for kb, _ in keys_mute:
        kb.mute = True
    dg = bpy.context.evaluated_depsgraph_get()
    ev = jacket.evaluated_get(dg)
    em = ev.to_mesh()
    posed = np.array([(mw @ v.co)[:] for v in em.vertices])
    ev.to_mesh_clear()
    for kb, m in keys_mute:
        kb.mute = m
    # Soft region around this shoulder, off the forearm.
    shoulder = np.array((rig.matrix_world @ rig.pose.bones['upperarm_' + side].head)[:])
    dist = np.linalg.norm(posed - shoulder, axis=1)
    falloff = np.clip((REACH - dist) / (REACH * .5), 0.0, 1.0)
    fore = np.array([sum(w for b, w in ws if b.startswith(('lowerarm_' + side, 'hand_' + side))) for ws in weights])
    falloff *= np.clip(1.0 - 2.0 * fore, 0.0, 1.0)
    # The jacket the protector covers rides the rigid protector (rigid_protector.py): leave it where it is.
    under = jacket.vertex_groups.get('UnderProtector')
    if under is not None:
        covered = np.zeros(n)
        for v in me.vertices:
            for g in v.groups:
                if g.group == under.index:
                    covered[v.index] = g.weight
        falloff *= 1.0 - covered
    smoothed = posed.copy()
    for _ in range(ITERATIONS):
        smoothed += (LAMBDA * falloff)[:, None] * laplacian(smoothed)
        smoothed += (MU * falloff)[:, None] * laplacian(smoothed)
    offset_posed = smoothed - posed
    # Back to rest space through each vertex's skinning (Unreal applies morph targets before skinning).
    M = skin_matrices()
    offset_world = np.einsum('nij,nj->ni', np.linalg.inv(M + np.eye(3) * 1e-9), offset_posed)
    offset_rest = offset_world @ np.array(mw.inverted().to_3x3()).T
    kb = jacket.shape_key_add(name='ShoulderFold_' + side, from_mix=False)
    kb.slider_min, kb.slider_max = 0.0, 1.0
    moved = 0
    for i in np.nonzero(np.linalg.norm(offset_rest, axis=1) > 1e-5)[0]:
        kb.data[int(i)].co = Vector(rest[i] + offset_rest[i])
        moved += 1
    lat, fwd, up = torso_frame()
    P = lambda b: rig.matrix_world @ rig.pose.bones[b].head
    arm = (P('lowerarm_' + side) - P('upperarm_' + side)).normalized()
    jacket['ShoulderFoldRef_' + side] = [round(arm.dot(lat), 4), round(arm.dot(fwd), 4), round(arm.dot(up), 4)]
    report[side] = {'reference_frame': best[1], 'elevation_deg': round(best[0], 1), 'vertices': moved,
                    'largest_cm': round(float(np.linalg.norm(offset_posed, axis=1).max()) * 100, 1)}
    follow(None)
    for o in new:
        bpy.data.objects.remove(o, do_unlink=True)
    for pb in rig.pose.bones:
        pb.matrix_basis.identity()

jacket['PreserveExportShapeKeys'] = True
rig.data.pose_position = pose_position
print('SHOULDER CORRECTIVES', json.dumps(report), flush=True)
if SAVE:
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_mainfile(compress=True)
