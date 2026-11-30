"""Match fighters: cut the chest protector's armholes deep and wide, like a competition trunk protector.

    blender.exe -b <Match/<Kind>_<Sex>/Candidate.blend> -P cut_protector_armholes.py -- [--save]

Reference (WT competition protectors, e.g. Rio 2016 and national-team training photos): the front panel's top corners
stop on the chest inside the shoulder joint, the shoulder itself carries only the strap, and the side panels and back
wings start well below the armpit, so the upper arm hangs outside the protector and rests against its side. Ours ran
the front panel out over the shoulders and the side panels up to the armpit, so in a guard (upper arms forward and in)
the arm went behind the protector.

Per side, an elliptic cylinder running front to back through the torso is cut out of every protector part (both
styles), seen from the front: centred OUT beyond the protector's side at TOP above the shoulder joint, reaching in to
CORNER inside the shoulder joint and down to the armpit (ARMPIT below it) where it crosses the side panel. Measured from the fighter's own bones, so each body type
gets its own armholes. The cut faces take the protector binding's material, so the new edges read as bound edges.
Shape keys (the hip-driven hem fold) are kept: the cut is far above the hem.

Run after snug_protector.py and before hide_covered_layers.py and skin_protector_to_jacket.py (build_match_fighters.sh).
"""
import json
import math
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector
from mathutils.kdtree import KDTree

SAVE = '--save' in sys.argv
STYLES = ('Quilted_Lace_Back__', 'Smooth_Buckle_Back__')
TOP = .10       # m above the shoulder joint: the ellipse's centre height (above the protector)
ARMPIT = .125   # m below the shoulder joint, at 175 cm (scaled by the build's height): the armpit, where the side
                # panel starts. The ellipse's depth is solved per side so its edge crosses the side panel there.
CORNER = .06    # m inside the shoulder joint (towards the neck): how far in the armhole reaches at the top
OUT = .10       # m outside the shoulder joint: the ellipse's centre, beyond the protector's side
SEGMENTS = 96

rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE' and o.name.startswith('RIG_Body_'))
body = bpy.data.objects['Body']
HEIGHT = max((o.matrix_world @ v.co).z for o in (body, bpy.data.objects['Head']) for v in o.data.vertices) - min((body.matrix_world @ v.co).z for v in body.data.vertices)
pose_position = rig.data.pose_position
rig.data.pose_position = 'REST'
bpy.context.view_layer.update()


def world(obj):
    return (obj.parent.matrix_world @ obj.matrix_parent_inverse @ obj.matrix_basis) if obj.parent else obj.matrix_world


head = lambda b: rig.matrix_world @ rig.data.bones[b].head_local
up = (head('spine_05') - head('spine_03')).normalized()
lat = head('clavicle_r') - head('clavicle_l')
lat = (lat - up * lat.dot(up)).normalized()
fwd = up.cross(lat).normalized()

binding = next((o for o in bpy.data.objects if o.type == 'MESH' and 'Bound_Upper_Edge' in o.name and o.data.materials), None)
bind_mat = binding.data.materials[0] if binding else None


def cutter(side):
    shoulder = head('upperarm_' + side)
    out_dir = lat if side == 'r' else -lat
    centre = shoulder + out_dir * OUT + up * TOP
    ax = OUT + CORNER                 # lateral half-axis: from the centre in to CORNER inside the joint
    # Vertical half-axis: where the ellipse crosses the protector's side panel (its outermost reach at armpit height,
    # sideways from the centre), its edge is at the armpit.
    pit = ARMPIT * HEIGHT / 1.75
    level = (shoulder - up * pit)
    reach = max((((world(o) @ v.co) - level).dot(out_dir) for o in bpy.data.objects
                 if o.type == 'MESH' and o.name.endswith('Padded_Torso_Shell') for v in o.data.vertices
                 if abs(((world(o) @ v.co) - level).dot(up)) < .03), default=0.0)
    c = max(-.95, min(.95, (reach - OUT) / ax))     # cos of the ellipse angle where it crosses the side panel
    au = (TOP + pit) / math.sqrt(1.0 - c * c)
    mesh = bpy.data.meshes.new(f'ArmholeCutter_{side}')
    bm = bmesh.new()
    rings = []
    for y in (-.6, .6):
        ring = []
        for k in range(SEGMENTS):
            t = 2 * math.pi * k / SEGMENTS
            p = centre + out_dir * (ax * math.cos(t)) + up * (au * math.sin(t)) + fwd * y
            ring.append(bm.verts.new(p))
        rings.append(ring)
    for k in range(SEGMENTS):
        a, b = rings[0][k], rings[0][(k + 1) % SEGMENTS]
        c, d = rings[1][(k + 1) % SEGMENTS], rings[1][k]
        bm.faces.new((a, b, c, d))
    bm.faces.new(rings[0][::-1])
    bm.faces.new(rings[1])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new(mesh.name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    if bind_mat:
        mesh.materials.append(bind_mat)
    return obj


cutters = [cutter('l'), cutter('r')]
report = {}
for obj in [o for o in bpy.data.objects if o.type == 'MESH' and o.name.startswith(STYLES)]:
    mw = world(obj)
    me = obj.data
    # Only parts that reach into an armhole are cut.
    inv = [c.matrix_world.inverted() for c in cutters]
    before = len(me.vertices)
    # Keep the shape keys as offsets per basis position, then put them back by position after the cut.
    keys = {}
    if me.shape_keys:
        basis = me.shape_keys.reference_key
        for kb in me.shape_keys.key_blocks:
            if kb is basis:
                continue
            keys[kb.name] = ([kb.data[i].co - basis.data[i].co for i in range(before)],
                             kb.slider_min, kb.slider_max, kb.relative_key.name, kb.vertex_group)
        drivers = None
        if me.shape_keys.animation_data:
            drivers = [(fc.data_path, fc.driver.expression, fc.driver.type,
                        [(v.name, v.type, [(t.id, t.bone_target, t.transform_type, t.transform_space, t.rotation_mode,
                                            t.data_path) for t in v.targets]) for v in fc.driver.variables])
                       for fc in me.shape_keys.animation_data.drivers]
        keys_basis_co = [v.co.copy() for v in basis.data]
        obj.shape_key_clear()
    else:
        drivers, keys_basis_co = None, None
    for c in cutters:
        mod = obj.modifiers.new('Armhole', 'BOOLEAN')
        mod.operation = 'DIFFERENCE'
        mod.solver = 'EXACT'
        mod.object = c
        mod.material_mode = 'TRANSFER'
        mod.use_hole_tolerant = True
        # The boolean must be applied before the armature/mask modifiers (on the rest shape).
        with bpy.context.temp_override(object=obj, active_object=obj):
            bpy.ops.object.modifier_move_to_index(modifier=mod.name, index=0)
            bpy.ops.object.modifier_apply(modifier=mod.name)
    after = len(obj.data.vertices)
    if keys:
        me = obj.data
        kd = KDTree(len(keys_basis_co))
        for i, co in enumerate(keys_basis_co):
            kd.insert(co, i)
        kd.balance()
        match = []
        for v in me.vertices:
            co, i, d = kd.find(v.co)
            match.append(i if d < 1e-5 else None)
        obj.shape_key_add(name='Basis', from_mix=False)
        for name, (deltas, smin, smax, rel, vg) in keys.items():
            kb = obj.shape_key_add(name=name, from_mix=False)
            kb.slider_min, kb.slider_max, kb.vertex_group = smin, smax, vg
            for vi, i in enumerate(match):
                if i is not None:
                    kb.data[vi].co = me.vertices[vi].co + deltas[i]
        if drivers:
            for path, expr, dtype, variables in drivers:
                fc = me.shape_keys.driver_add(path)
                fc.driver.type = dtype
                fc.driver.expression = expr
                for vname, vtype, targets in variables:
                    var = fc.driver.variables.new()
                    var.name, var.type = vname, vtype
                    for t, (tid, bone, ttype, tspace, rmode, dpath) in zip(var.targets, targets):
                        t.id = tid
                        if vtype == 'TRANSFORMS':
                            t.bone_target, t.transform_type, t.transform_space, t.rotation_mode = bone, ttype, tspace, rmode
                        else:
                            t.data_path = dpath
    if after == 0:
        report[obj.name] = 'removed (all inside an armhole)'
        bpy.data.objects.remove(obj, do_unlink=True)
    elif after != before:
        report[obj.name] = {'vertices_before': before, 'after': after}

for c in cutters:
    bpy.data.objects.remove(c, do_unlink=True)
rig.data.pose_position = pose_position
print('ARMHOLES CUT', json.dumps(report), flush=True)
if SAVE:
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_mainfile(compress=True)
