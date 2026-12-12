"""A MetaHuman body and head as a donor .blend for swap_body_sex.py: the human layer of a fighter from MetaHuman Creator.

    blender.exe -b --factory-startup -P metahuman_donor.py -- <MH_..._Body.fbx> <MH_..._Head.fbx> <out .blend>

The fbxs come from Tools/Unreal/create_fighter_metahumans.py (geometry only: no face rig). The body is on MetaHuman's
341-bone body skeleton, which the character suite's rig shares bone for bone; the head is on its own 874-bone skeleton
(the body's spine and neck plus 843 FACIAL_ joints). The fighters' faces do not animate (no face rig), so every weight on
a joint the body skeleton lacks goes to its nearest ancestor that it has (the FACIAL_ joints to head), and the head
hangs on the body's armature. Out: RIG_Body_MetaHuman (the body's armature), Body and Head, in the suite's object names,
each keeping MetaHuman's material sections (named after the exported materials, M_GrayTexture_Head, ..._9 and so on,
so the import can give each section its saved MetaHuman material). swap_body_sex.py --only=Body,Head then fits them to
a build's skeleton.
"""
import sys
from collections import defaultdict

import bpy

args = sys.argv[sys.argv.index('--') + 1:]
BODY_FBX, HEAD_FBX, OUT = args[0], args[1], args[2]


def import_fbx(path):
    before = set(bpy.data.objects)
    bpy.ops.import_scene.fbx(filepath=path, use_custom_normals=True, ignore_leaf_bones=False,
                             automatic_bone_orientation=False)
    new = [o for o in bpy.data.objects if o not in before]
    rig = next(o for o in new if o.type == 'ARMATURE')
    mesh = next(o for o in new if o.type == 'MESH')
    return new, rig, mesh


bpy.ops.wm.read_factory_settings(use_empty=True)
body_new, body_rig, body = import_fbx(BODY_FBX)
head_new, head_rig, head = import_fbx(HEAD_FBX)

body_bones = {b.name for b in body_rig.data.bones}
# Each head joint -> the nearest of itself and its ancestors that the body skeleton has.
target = {}
for b in head_rig.data.bones:
    a = b
    while a is not None and a.name not in body_bones:
        a = a.parent
    target[b.name] = a.name if a else 'head'

# Re-weight the head onto body joints: sum each vertex's weights per target joint.
names = {g.index: g.name for g in head.vertex_groups}
per_vertex = []
for v in head.data.vertices:
    acc = defaultdict(float)
    for g in v.groups:
        n = names.get(g.group)
        if n is not None and g.weight > 0:
            acc[target.get(n, n if n in body_bones else 'head')] += g.weight
    per_vertex.append(acc)
for g in list(head.vertex_groups):
    head.vertex_groups.remove(g)
groups = {}
for i, acc in enumerate(per_vertex):
    tot = sum(acc.values())
    if tot <= 0:
        acc, tot = {'head': 1.0}, 1.0
    for n, w in acc.items():
        if n not in groups:
            groups[n] = head.vertex_groups.new(name=n)
        groups[n].add([i], w / tot, 'REPLACE')

# The head hangs on the body's armature, where it is now.
mw = head.matrix_world.copy()
head.parent = body_rig
head.matrix_world = mw
for m in head.modifiers:
    if m.type == 'ARMATURE':
        m.object = body_rig

# Drop the head's own skeleton and the fbx root empties (keep the body rig's world matrix: its 0.01 scale).
rig_mw = body_rig.matrix_world.copy()
for o in head_new:
    if o is not head:
        bpy.data.objects.remove(o, do_unlink=True)
for o in body_new:
    if o.type == 'EMPTY':
        for c in o.children:
            cmw = c.matrix_world.copy()
            c.parent = None
            c.matrix_world = cmw
        bpy.data.objects.remove(o, do_unlink=True)
body_rig.matrix_world = rig_mw
body_rig.name = 'RIG_Body_MetaHuman'
body.name, head.name = 'Body', 'Head'
body.data.name, head.data.name = 'Body', 'Head'
for o in (body, head):
    if o.parent is not body_rig:
        omw = o.matrix_world.copy()
        o.parent = body_rig
        o.matrix_world = omw
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=OUT, compress=True)
print('MH DONOR', OUT, 'body', len(body.data.vertices), 'head', len(head.data.vertices),
      'head groups', len(head.vertex_groups), 'materials', [m.name for m in head.data.materials])
