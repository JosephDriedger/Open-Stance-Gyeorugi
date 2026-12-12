"""Export a MetaHuman fighter's bare body (its MetaHuman body and head) for Unreal, as the pieces fighters' Body asset.

    blender.exe -b <MetaHuman/Pieces/<Key>/Fighter.blend> -P export_metahuman_fighter.py -- <SK_Fighter_<Key>_Body.fbx>

Fighter.blend is the build's Pieces.blend with the fighter's own head fitted on (build_metahuman_fighters.sh). Only Body
and Head are exported (hair and brows are MetaHuman grooms in Unreal), with nothing hidden: the coverage masks are
removed (their show_render is driven, so switching them off does nothing) and the twin vertices the body was cut into
along the coverage lines are welded, as export_portrait_fighter.py --pieces does. The sections keep MetaHuman's material
names (M_GrayTexture_Body, M_GrayTexture_Head, ..._<slot index>): the import gives each its saved MetaHuman material.
The armature goes out as `root`, as every fighter piece does. The .blend is not saved.
"""
import json
import sys
from pathlib import Path

import bmesh
import bpy

sys.path.insert(0, str(Path(__file__).parent))
import finish_character_suite as finish  # noqa: E402

out = Path(sys.argv[sys.argv.index('--') + 1])
out.parent.mkdir(parents=True, exist_ok=True)
rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE' and o.name.startswith('RIG_Body_'))
rig.data.pose_position = 'REST'
parts = [bpy.data.objects[n] for n in ('Body', 'Head')]
for o in parts:
    for m in [m for m in o.modifiers if m.type == 'MASK']:
        if o.animation_data:
            for d in [d for d in o.animation_data.drivers if d.data_path.startswith(f'modifiers["{m.name}"]')]:
                o.animation_data.drivers.remove(d)
        o.modifiers.remove(m)
    if o.animation_data:
        for d in [d for d in o.animation_data.drivers if d.data_path in ('hide_render', 'hide_viewport')]:
            o.animation_data.drivers.remove(d)
    o.hide_render = o.hide_viewport = False
    if o.get('PreserveExportShapeKeys') is None and o.data.shape_keys:
        o['PreserveExportShapeKeys'] = True
body = parts[0]
me = body.data
bm = bmesh.new()
bm.from_mesh(me)
before = len(bm.verts)
bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.0002)
welded = before - len(bm.verts)
bm.to_mesh(me)
bm.free()
if welded:
    normals = [v.normal.copy() for v in me.vertices]
    if me.has_custom_normals:
        sums = [n * 0.0 for n in normals]
        for loop in me.loops:
            sums[loop.vertex_index] += loop.normal
        normals = [s.normalized() if s.length > 1e-8 else n for s, n in zip(sums, normals)]
    me.normals_split_custom_set_from_vertices(normals)
print('BODY WELDED', welded, 'vertices', flush=True)
bpy.context.view_layer.update()
# The head as exported, for make_fighter_grooms.py's fit: the eyes' midpoint and the crown (the top of the scalp), at rest,
# in the exported mesh's space (Unreal centimetres: x, -y, z). The vertices, not the mesh's bounds, which are not tight.
head = parts[1]
names = [s.material.name if s.material else '' for s in head.material_slots]
eye_slots = {i for i, n in enumerate(names) if n.startswith('M_GrayTexture_Eyes')}
skin_slot = names.index('M_GrayTexture_Head') if 'M_GrayTexture_Head' in names else 0
eye_verts, skin_verts = set(), set()
for p in head.data.polygons:
    if p.material_index in eye_slots:
        eye_verts.update(p.vertices)
    elif p.material_index == skin_slot:
        skin_verts.update(p.vertices)
evaluated = head.evaluated_get(bpy.context.evaluated_depsgraph_get())
emesh = evaluated.to_mesh()
mw = head.matrix_world
eyes = sum((mw @ emesh.vertices[i].co for i in eye_verts), emesh.vertices[0].co * 0) / max(len(eye_verts), 1)
crown = max((mw @ emesh.vertices[i].co).z for i in skin_verts)
# the skull 6 cm above the eyes: its width, depth and centre front to back (the groom fit maps the authoring head's onto it)
band = [mw @ emesh.vertices[i].co for i in skin_verts]
band = [q for q in band if abs(q.z - (eyes.z + .06)) < .006]
measure = {'eyes': [round(eyes.x * 100, 3), round(-eyes.y * 100, 3), round(eyes.z * 100, 3)], 'crown': round(crown * 100, 3),
           'skull_width': round((max(q.x for q in band) - min(q.x for q in band)) * 100, 3),
           'skull_depth': round((max(q.y for q in band) - min(q.y for q in band)) * 100, 3),
           'skull_centre_y': round(-(max(q.y for q in band) + min(q.y for q in band)) / 2 * 100, 3)}
evaluated.to_mesh_clear()
(out.parent / (out.stem.replace('_Body', '') + '_head.json')).write_text(json.dumps(measure), encoding='utf-8')
print('HEAD MEASURED', measure, flush=True)
rig.data.pose_position = 'POSE'
rig.name = 'root'
finish.export(rig, parts, out, False)
print('MH FIGHTER EXPORTED', out, [(o.name, len(o.data.vertices), [m.name for m in o.data.materials]) for o in parts], flush=True)
