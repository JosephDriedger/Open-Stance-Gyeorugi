"""Match fighters: give the chest protector arm-press shapes, so the foam dents where an arm presses on it.

    blender.exe -b <Match/<Kind>_<Sex>/Candidate.blend> -P add_protector_dents.py -- [--save]

Game meshes do not collide: a rigid protector skinned to the torso cannot know an arm is on it, so in a tucked guard the
sleeve went through it. A hogu is foam: under an elbow it gives. This adds, on every protector part (both styles), a grid
of shape keys per side, ArmPress_<l|r>_<i>_<j>. Each one dents the protector in towards the spine by DEPTH at
one spot, fading out as a Gaussian (SIGMA_UP along the torso, SIGMA_AROUND around it). The shell, bindings and stitching
move together, so the foam keeps its thickness.

The spots sit on a grid around each side of the torso frame (the same frame as measure_protector_profile.py):
  - HEIGHTS, in cm from spine_04 along Up;
  - ANGLES, in degrees from straight out at that side, positive towards the front.
The game (UOpenStanceFighterAnimInstance) drives the keys as morph targets from where each sleeve presses, then lifts
the arm for whatever is left. Its grid constants must match these.

The parts are flagged PreserveExportShapeKeys, so the FBX export (finish_character_suite.export) keeps the keys.
Run after skin_protector_to_jacket.py (build_match_fighters.sh).
"""
import json
import math
import sys

import bmesh
import bpy

SAVE = '--save' in sys.argv
STYLES = ('Quilted_Lace_Back__', 'Smooth_Buckle_Back__')
HEIGHTS = (-16.0, -8.0, 0.0, 8.0, 16.0)      # cm from spine_04 along Up
ANGLES = (-30.0, 0.0, 30.0, 60.0)            # degrees from straight out at the side, positive towards the front
DEPTH = 5.0                                  # cm at a dent's centre: foam gives this much; deeper, the front caved in
SIGMA_UP, SIGMA_AROUND = 5.0, 7.0            # cm


def world(obj):
    return (obj.parent.matrix_world @ obj.matrix_parent_inverse @ obj.matrix_basis) if obj.parent else obj.matrix_world


rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE' and o.name.startswith('RIG_Body_'))
pose_position = rig.data.pose_position
rig.data.pose_position = 'REST'
bpy.context.view_layer.update()
head = lambda b: rig.matrix_world @ rig.data.bones[b].head_local
origin = head('spine_04')
up = (head('spine_05') - head('spine_03')).normalized()
lat = head('clavicle_r') - head('clavicle_l')
lat = (lat - up * lat.dot(up)).normalized()
fwd = up.cross(lat).normalized()
parts = [o for o in bpy.data.objects if o.type == 'MESH' and o.name.startswith(STYLES)]
lacing = [o for o in parts if 'Lacing' in o.name and not o.hide_render] or [o for o in parts if 'Lacing' in o.name]
if lacing:
    back = sum((world(o) @ v.co for o in lacing for v in o.data.vertices), origin * 0) / sum(len(o.data.vertices) for o in lacing)
    if (back - origin).dot(fwd) > 0:
        fwd = -fwd

spots = []
for side in ('l', 'r'):
    for i, h in enumerate(HEIGHTS):
        for j, a in enumerate(ANGLES):
            # Angle around the torso from Lateral (the fighter's right) towards Forward.
            theta = math.radians(a) if side == 'r' else math.pi - math.radians(a)
            spots.append((f'ArmPress_{side}_{i}_{j}', h, theta))

ARM = ('upperarm', 'lowerarm', 'hand')


def add_dents(obj, share=None):
    """Adds the ArmPress keys to obj; share(vertex) scales the dent per vertex (default 1)."""
    mw = world(obj)
    inv = mw.inverted().to_3x3()
    me = obj.data
    if not me.shape_keys:
        obj.shape_key_add(name='Basis', from_mix=False)
    basis = me.shape_keys.reference_key
    for kb in list(me.shape_keys.key_blocks):
        if kb.name.startswith('ArmPress_'):
            obj.shape_key_remove(kb)
    coords = []
    for v in basis.data:
        d = (mw @ v.co - origin) * 100
        x, y, u = d.dot(lat), d.dot(fwd), d.dot(up)
        q = math.hypot(x, y)
        coords.append((q, math.atan2(y, x), u, (lat * (x / q) + fwd * (y / q)) if q > 1e-6 else lat * 0))
    factor = [share(v) if share else 1.0 for v in me.vertices]
    made = 0
    for name, h, theta in spots:
        weights = []
        for (q, ang, u, radial), f in zip(coords, factor):
            around = (math.remainder(ang - theta, 2 * math.pi)) * max(q, 1.0)
            weights.append(f * math.exp(-.5 * (((u - h) / SIGMA_UP) ** 2 + (around / SIGMA_AROUND) ** 2)))
        if max(weights) < .05:
            continue
        kb = obj.shape_key_add(name=name, from_mix=False)
        kb.slider_min, kb.slider_max = 0.0, 1.0
        for i, (g, (q, ang, u, radial)) in enumerate(zip(weights, coords)):
            if g > 1e-3:
                kb.data[i].co = basis.data[i].co + inv @ (-radial * (DEPTH * g / 100))
        made += 1
    obj['PreserveExportShapeKeys'] = True
    return made


report = {}
for obj in parts:
    report[obj.name] = add_dents(obj)

# The jacket, its skirt and the collar band under the protector dent with it, or the jacket shows through the dented
# foam. They are drawn under the protector (their mask modifier removed): they follow the protector's weights there
# (skin_protector_to_jacket.py), so they cannot poke out, and a dent shows the jacket sunk with it, not a hollow.
# For the export to keep their keys (PreserveExportShapeKeys exports the mesh as it is), their fabric thickness
# (Solidify) is baked in first and the Blender-only modifiers go (the mask and the preview cloth); the skirt is
# baked the same way because the export joins it into the jacket. Only the torso dents: a sleeve rides the arm.
for name in ('Jacket', 'Jacket_Skirt', 'Jacket_Collar'):
    garment = bpy.data.objects.get(name)
    if garment is None:
        continue
    for mod in list(garment.modifiers):
        if mod.type in ('MASK', 'CLOTH'):
            garment.modifiers.remove(mod)
    for mod in list(garment.modifiers):
        if mod.type == 'SOLIDIFY':
            if garment.data.shape_keys:
                garment.shape_key_clear()
            with bpy.context.temp_override(object=garment, active_object=garment):
                bpy.ops.object.modifier_move_to_index(modifier=mod.name, index=0)
                bpy.ops.object.modifier_apply(modifier=mod.name)
            # Where the thickness pinches to nothing the bake leaves triangles with two corners on one point; Unreal's
            # cloth builder refuses a section with any (the dobok section's jacket skirt and trouser hems are cloth).
            bm = bmesh.new()
            bm.from_mesh(garment.data)
            before_verts = len(bm.verts)
            bmesh.ops.dissolve_degenerate(bm, dist=.0005, edges=bm.edges[:])
            bmesh.ops.remove_doubles(bm, verts=bm.verts[:], dist=.00005)
            bm.to_mesh(garment.data)
            bm.free()
            garment.data.update()
            report[name + '_welded'] = before_verts - len(garment.data.vertices)
    # Only the jacket the protector covers dents with it: the jacket the armholes uncover rides the shoulder, and a dent
    # there (set off by an upper arm near the armhole) showed as a crease at the back of the shoulder. The covered set
    # is hide_covered_layers.py's hidden group (kept: with its mask modifier gone it hides nothing) grown back by its
    # erosion rings; the share fades out over FADE rings.
    group = garment.vertex_groups.get('HiddenUnder_OuterLayer')
    covered = {}
    if group is not None:
        me = garment.data
        hidden = {v.index for v in me.vertices if any(g.group == group.index and g.weight > .5 for g in v.groups)}
        links = {v.index: [] for v in me.vertices}
        for e in me.edges:
            a, b = e.vertices
            links[a].append(b)
            links[b].append(a)
        covered = dict.fromkeys(hidden, 1.0)
        front = set(hidden)
        COVER, FADE = 3, 2
        for k in range(1, COVER + FADE + 1):
            front = {j for i in front for j in links[i] if j not in covered}
            for j in front:
                covered[j] = 1.0 if k <= COVER else 1.0 - (k - COVER) / (FADE + 1)
    arm = {g.index for g in garment.vertex_groups if g.name.startswith(ARM)}
    torso = lambda v, arm=arm, covered=covered: covered.get(v.index, 0.0) * max(0.0, 1.0 - 2.0 * sum(g.weight for g in v.groups if g.group in arm))
    report[name] = add_dents(garment, torso)

rig.data.pose_position = pose_position
print('PROTECTOR DENTS', json.dumps(report), flush=True)
if SAVE:
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_mainfile(compress=True)
