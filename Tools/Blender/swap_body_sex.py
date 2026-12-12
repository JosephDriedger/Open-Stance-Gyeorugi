"""Give a body type the body and head of the other sex, fitted to its own skeleton.

    blender.exe -b <TraditionalDobok/<Kind>/Work.blend> -P swap_body_sex.py -- <donor Work.blend> <out .blend>

The character suite's body types are only two scans: Compact and Stocky are a woman's body and face, LeanTall and Tall a
man's, and prepare_portrait_fighter.py's Male/Female width warp does not change that, so a Compact or Stocky "man" had
breasts and a woman's face and a LeanTall or Tall "woman" a man's chest and face. This takes the skin of a body type
of the right sex (the donor: its Body, every head style, hair, eyebrows, gloves and foot guards, carved from that body,
the head gear fitted to that head and the body collider) and fits it to this body type's skeleton:

- every skinned vertex follows its bones' map from the donor's rest skeleton to this one: along each limb and spine
  segment the donor's length becomes this segment's length, across it the girth is scaled by this body's own girth over
  the donor's there (GIRTH_CLAMP, so it keeps the donor's build and sex but takes this body type's bulk);
- helper bones (twist, corrective, muscle bones) take their main bone's map, hands and fingers the hand's, feet the
  foot's, the head and everything on it a uniform scale by head size;
- custom normals turn with the map.

The donor objects replace this file's (same names, parent, modifiers and drivers pointed at this rig); everything else
(the old dobok panels the layered dobok builds from, the protector, the belt) stays, and build_traditional_dobok.py
refits the garments to the new body afterwards (build_portrait_fighters.sh does this for the swapped targets).
"""
import json
import sys
from collections import defaultdict
from pathlib import Path

import bpy
import numpy as np
from mathutils import Matrix, Vector

args = sys.argv[sys.argv.index('--') + 1:]
OPTS = {a.split('=', 1)[0]: a.split('=', 1)[1] for a in args if a.startswith('--') and '=' in a}
args = [a for a in args if not a.startswith('--')]
DONOR, OUT = Path(args[0]), Path(args[1])
GIRTH_CLAMP = (.82, 1.30)
SWAP_PREFIXES = ('Hair_', 'Eyebrows_', 'Padded_Open_Crown__', 'Perforated_Full_Crown__', 'Vented_Crown__')
SWAP_NAMES = ('Body', 'Head', 'Head_BroadJaw', 'Head_NarrowJaw', 'SIM_Body_Collider', 'Gloves', 'Gloves_PaddedKnuckle',
              'FootGuards', 'FootGuards_PaddedInstep')
# --only=Body,Head: swap just these (a MetaHuman donor, metahuman_donor.py, brings only its body and head; this file
# keeps its gloves, foot guards, helmets and collider). --drop=Hair_,Eyebrows_,Head_BroadJaw,...: objects (names or
# name prefixes) removed outright (a MetaHuman fighter's hair and brows are grooms in Unreal; its head is its own).
if '--only' in OPTS:
    SWAP_NAMES, SWAP_PREFIXES = tuple(OPTS['--only'].split(',')), ()
DROP = tuple(x for x in OPTS.get('--drop', '').split(',') if x)
for o in [o for o in bpy.data.objects if DROP and o.type == 'MESH' and o.name.startswith(DROP)]:
    print('DROPPED', o.name)
    bpy.data.objects.remove(o, do_unlink=True)
# Main bones and the bone whose head ends each one's segment.
CHILD = {'pelvis': 'spine_01', 'spine_01': 'spine_02', 'spine_02': 'spine_03', 'spine_03': 'spine_04',
         'spine_04': 'spine_05', 'spine_05': 'neck_01', 'neck_01': 'neck_02', 'neck_02': 'head'}
for s in 'lr':
    CHILD.update({f'clavicle_{s}': f'upperarm_{s}', f'upperarm_{s}': f'lowerarm_{s}', f'lowerarm_{s}': f'hand_{s}',
                  f'hand_{s}': f'middle_01_{s}', f'thigh_{s}': f'calf_{s}', f'calf_{s}': f'foot_{s}',
                  f'foot_{s}': f'ball_{s}'})
MAIN = set(CHILD) | {'head'}


def swapped(name):
    return name in SWAP_NAMES or name.startswith(SWAP_PREFIXES)


def rig_of(objs):
    return next(o for o in objs if o.type == 'ARMATURE' and o.name.startswith('RIG_Body_'))


target_rig = rig_of(bpy.data.objects)
for o in bpy.data.objects:
    if o.type == 'ARMATURE':
        o.data.pose_position = 'REST'

# This file's objects step aside under OLD_ names first, so the donor's come in with their exact names (".001" twins too).
OLD = 'OLD_SWAP__'
for o in list(bpy.data.objects):
    if o.type == 'MESH' and swapped(o.name.rsplit('.', 1)[0] if o.name.rsplit('.', 1)[-1].isdigit() else o.name):
        o.name = OLD + o.name

# --- the donor objects come in (with their rig, which is mapped onto this one and then removed) ---
with bpy.data.libraries.load(str(DONOR), link=False) as (src, dst):
    dst.objects = [n for n in src.objects if swapped(n.rsplit('.', 1)[0] if n.rsplit('.', 1)[-1].isdigit() else n)
                   or n.startswith('RIG_Body_') or n == 'Body']   # the donor's body always comes, to measure it
donor_objs = [o for o in dst.objects if o is not None]
for o in donor_objs:
    bpy.context.scene.collection.objects.link(o)
donor_rig = rig_of(donor_objs)
donor_rig.data.pose_position = 'REST'
bpy.context.view_layer.update()


def main_of(bone):
    b = bone
    while b is not None and b.name not in MAIN:
        b = b.parent
    if b is None:
        return 'pelvis'
    n = b.name
    # hands carry the fingers, feet the balls; the head carries everything on it
    return n


def world_heads(rig):
    return {b.name: rig.matrix_world @ b.head_local for b in rig.data.bones}


hd, ht = world_heads(donor_rig), world_heads(target_rig)


def axis(heads, m):
    c = CHILD.get(m)
    if c and c in heads:
        return heads[m], heads[c] - heads[m]
    return heads[m], Vector((0, 0, .2))


def dominant_main(obj, rig):
    """Per vertex: the main bone that carries most of its weight (helpers folded into their main bone)."""
    gn = {g.index: g.name for g in obj.vertex_groups}
    mains = {b.name: main_of(b) for b in rig.data.bones}
    out = []
    for v in obj.data.vertices:
        acc = defaultdict(float)
        for g in v.groups:
            n = gn.get(g.group)
            if n in mains:
                acc[mains[n]] += g.weight
        out.append(max(acc, key=acc.get) if acc else None)
    return out


def girths(obj, rig, heads):
    mw = obj.matrix_world
    dom = dominant_main(obj, rig)
    d = defaultdict(list)
    for v, m in zip(obj.data.vertices, dom):
        if m is None:
            continue
        p = mw @ v.co
        o, a = axis(heads, m)
        an = a.normalized()
        r = (p - o) - an * (p - o).dot(an)
        d[m].append(r.length)
    return {m: float(np.median(x)) for m, x in d.items() if len(x) >= 20}


old_body = bpy.data.objects.get(OLD + 'Body') or bpy.data.objects['Body']
donor_body = next(o for o in donor_objs if o.type == 'MESH' and o.name.rsplit('.', 1)[0] == 'Body')
gt, gd = girths(old_body, target_rig, ht), girths(donor_body, donor_rig, hd)
if 'Body' not in SWAP_NAMES:   # --only without Body: the donor's body was only measured
    donor_objs.remove(donor_body)
    _me = donor_body.data
    bpy.data.objects.remove(donor_body, do_unlink=True)
    bpy.data.meshes.remove(_me)
BODY_PARENT_INV = old_body.matrix_parent_inverse.copy()
BODY_COLLECTIONS = list(old_body.users_collection)


def head_size(rig_objs_head):
    zs = [(rig_objs_head.matrix_world @ v.co).z for v in rig_objs_head.data.vertices]
    return max(zs)


old_head = bpy.data.objects[OLD + 'Head']
donor_head = bpy.data.objects['Head']
head_scale = (head_size(old_head) - ht['head'].z) / (head_size(donor_head) - hd['head'].z)

maps, report = {}, {'girth': {}, 'length': {}, 'head_scale': round(head_scale, 3)}
for m in MAIN:
    if m not in hd or m not in ht:
        continue
    od, ad = axis(hd, m)
    ot, at = axis(ht, m)
    if m == 'head':
        s = Matrix.Scale(head_scale, 4)
        maps[m] = Matrix.Translation(ot) @ s @ Matrix.Translation(-od)
        continue
    lr = at.length / ad.length if ad.length > 1e-6 else 1.0
    g = gt.get(m, 1.0) / gd.get(m, 1.0) if m in gt and m in gd else 1.0
    g = min(max(g, GIRTH_CLAMP[0]), GIRTH_CLAMP[1])
    if m.startswith(('hand_', 'foot_')):
        g = lr   # hands and feet scale whole
    report['girth'][m], report['length'][m] = round(g, 3), round(lr, 3)
    an = ad.normalized()
    # scale lr along the donor axis, g across it
    S = Matrix.Identity(3) * g + (lr - g) * Matrix([[an.x * an.x, an.x * an.y, an.x * an.z],
                                                   [an.y * an.x, an.y * an.y, an.y * an.z],
                                                   [an.z * an.x, an.z * an.y, an.z * an.z]])
    R = ad.rotation_difference(at).to_matrix()
    maps[m] = Matrix.Translation(ot) @ (R @ S).to_4x4() @ Matrix.Translation(-od)
bone_map = {b.name: maps.get(main_of(b), maps['pelvis']) for b in donor_rig.data.bones}


def fit(obj, new_mw, mw=None):
    """Move the donor object's vertices (every shape key too) onto the target skeleton; new_mw is the object's world
    matrix once it hangs under this rig, mw the space its vertices are in (default: its own world matrix)."""
    gn = {g.index: g.name for g in obj.vertex_groups}
    mw = (mw or obj.matrix_world).copy()
    mats = []
    for v in obj.data.vertices:
        acc, tot = Matrix(((0, 0, 0, 0),) * 4), 0.0
        for g in v.groups:
            n = gn.get(g.group)
            if n in bone_map and g.weight > 0:
                acc = acc + bone_map[n] * g.weight
                tot += g.weight
        mats.append(acc * (1.0 / tot) if tot > 0 else bone_map.get('head') if obj.name.startswith(SWAP_PREFIXES) else maps['pelvis'])
    inv = new_mw.inverted()
    me = obj.data
    custom = me.has_custom_normals
    if custom:
        loop_n = [Vector(n.vector) for n in me.corner_normals]
    blocks = me.shape_keys.key_blocks if me.shape_keys else None
    if blocks:
        for kb in blocks:
            for i, p in enumerate(kb.data):
                p.co = inv @ (mats[i] @ (mw @ p.co))
    for i, v in enumerate(me.vertices):
        v.co = inv @ (mats[i] @ (mw @ v.co))
    if custom:
        rot = [(m.to_3x3().inverted_safe().transposed()) for m in mats]
        mw3 = mw.to_3x3()
        inv3 = inv.to_3x3().inverted_safe().transposed()
        new_n = []
        for li, loop in enumerate(me.loops):
            n = inv3 @ (rot[loop.vertex_index] @ (mw3.inverted_safe().transposed() @ loop_n[li]))
            new_n.append(n.normalized())
        me.normals_split_custom_set(new_n)
    me.update()
    return new_mw


# --- swap: the donor objects take the target objects' names, parent, modifiers' rig and drivers ---
replaced = []
# Head_BroadJaw / Head_NarrowJaw are only mesh data the look swaps into Head (export_portrait_fighter.py HeadStyle):
# their vertices are in Head's space, not their own object's (which has no 0.01 rig scale), so they map head to head.
donor_head = next((o for o in donor_objs if o.name == 'Head'), None)
old_head = bpy.data.objects.get(OLD + 'Head')
HEAD_SPACE = ((donor_head.matrix_world.copy(), target_rig.matrix_world @ old_head.matrix_parent_inverse @ donor_head.matrix_basis)
              if donor_head and old_head else None)
for o in sorted(donor_objs, key=lambda x: x.name):
    if o.type != 'MESH':
        continue
    old = bpy.data.objects.get(OLD + o.name)
    parent_inv = old.matrix_parent_inverse.copy() if old else BODY_PARENT_INV.copy()
    collections = list(old.users_collection) if old else BODY_COLLECTIONS
    if o.name.startswith('Head_') and HEAD_SPACE:
        fit(o, HEAD_SPACE[1], HEAD_SPACE[0])
    else:
        fit(o, target_rig.matrix_world @ parent_inv @ o.matrix_basis)
    o.parent = target_rig
    o.matrix_parent_inverse = parent_inv
    for c in list(o.users_collection):
        c.objects.unlink(o)
    for c in collections:
        c.objects.link(o)
    replaced.append(o.name)
for o in [o for o in bpy.data.objects if o.name.startswith(OLD)]:
    me = o.data
    bpy.data.objects.remove(o, do_unlink=True)
    if me.users == 0:
        bpy.data.meshes.remove(me)
# Every remaining reference to the donor rig (armature modifiers, visibility drivers) now points at this rig.
donor_rig.user_remap(target_rig)
donor_arm = donor_rig.data
bpy.data.objects.remove(donor_rig, do_unlink=True)
if donor_arm.users == 0:
    bpy.data.armatures.remove(donor_arm)
# Duplicate materials the donor brought ("M_Skin_Body.001") are the same materials: use this file's.
for mat in list(bpy.data.materials):
    base = mat.name.rsplit('.', 1)[0]
    if base != mat.name and mat.name.rsplit('.', 1)[-1].isdigit() and base in bpy.data.materials:
        mat.user_remap(bpy.data.materials[base])
        bpy.data.materials.remove(mat)
for o in bpy.data.objects:
    if o.type == 'ARMATURE':
        o.data.pose_position = 'POSE'
report['replaced'] = replaced
report['donor'] = str(DONOR)
print('SWAP REPORT', json.dumps(report))
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=str(OUT), compress=True)
print('SWAP BODY DONE')
