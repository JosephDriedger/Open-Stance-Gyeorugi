"""Portrait/match fighters, men only: shorter, finer eyelashes.

    blender.exe -b <Portrait/<Kind>_Male/Work.blend> -P male_face_cues.py -- [--save]

Every body type's head is the same face scan (prepare_portrait_fighter.py only warps it), and its lashes are long, dense
and dark: on every man that read as mascara, the strongest "woman" cue on a face otherwise half hidden by the helmet.
Each lash strand (a separate island of the head's M_Eyelashes faces, not joined to the skin) is scaled about its root
(the strand vertex nearest the eyelid skin) by LENGTH along the strand and WIDTH across it, on every head style.
"""
import sys

import bmesh
import bpy
from mathutils import Vector
from mathutils.bvhtree import BVHTree

SAVE = '--save' in sys.argv
LENGTH = .45
WIDTH = .7
HEADS = [o for o in bpy.data.objects if o.type == 'MESH' and (o.name == 'Head' or o.name.startswith('Head_'))]

report = {}
for head in HEADS:
    me = head.data
    lash = {i for i, m in enumerate(me.materials) if m and 'lash' in m.name.lower()}
    if not lash:
        continue
    bm = bmesh.new()
    bm.from_mesh(me)
    skin_faces = [f for f in bm.faces if f.material_index not in lash]
    skin = BVHTree.FromPolygons([v.co.copy() for v in bm.verts], [[v.index for v in f.verts] for f in skin_faces])
    verts = {v for f in bm.faces if f.material_index in lash for v in f.verts}
    seen, n = set(), 0
    for v in verts:
        if v in seen:
            continue
        comp, stack = [], [v]
        seen.add(v)
        while stack:
            x = stack.pop()
            comp.append(x)
            for e in x.link_edges:
                y = e.other_vert(x)
                if y in verts and y not in seen:
                    seen.add(y)
                    stack.append(y)
        root = min(comp, key=lambda x: skin.find_nearest(x.co)[3])
        tip = max(comp, key=lambda x: (x.co - root.co).length)
        axis = (tip.co - root.co)
        if axis.length < 1e-6:
            continue
        axis.normalize()
        for x in comp:
            d = x.co - root.co
            along = axis * d.dot(axis)
            x.co = root.co + along * LENGTH + (d - along) * WIDTH
        n += 1
    bm.to_mesh(me)
    bm.free()
    me.update()
    report[head.name] = n
print('MALE FACE CUES', report)
if SAVE:
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_mainfile()
