"""Render a match body's dobok for review: rest pose plus chosen frames of captured clips, from four sides, as one sheet.

    blender.exe -b <Match/<Kind>_<Sex>/Candidate.blend> -P review_dobok.py -- <out folder> [<clip.fbx>@<seconds> ...]
        [--gear] [--label=<name>] [--views=front,side,back,front34] [--size=360]

Each clip is an FBX with an animated skeleton of the same bone names (a Saved/Exports/GuardPose guard, or a
Resources/Mocap/.../Retarget/*_Baked.fbx); the rig copies each bone's rotation change from rest at that time (as
audit_gear_layers.py does), and the pelvis its height change. Shape keys stay at 0 except the hip-driven ones the file
drives itself. Without --gear the protector, helmet, gloves and foot guards are hidden, so the dobok can be judged on
its own. Workbench, studio light, object colour by material, so folds and lumps read clearly.

Writes <out>/<label>_<pose>_<view>.png and <out>/<label>_sheet.png (poses down, views across).
"""
import math
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Matrix, Vector

ARGS = sys.argv[sys.argv.index('--') + 1:]
OUT = Path(ARGS[0])
OUT.mkdir(parents=True, exist_ok=True)
CLIPS = [a for a in ARGS[1:] if not a.startswith('--')]
GEAR = '--gear' in ARGS
HIDE = set(next((a.split('=', 1)[1].split(',') for a in ARGS if a.startswith('--hide=')), []))
LABEL = next((a.split('=', 1)[1] for a in ARGS if a.startswith('--label=')), Path(bpy.data.filepath).parent.name)
VIEWS = next((a.split('=', 1)[1] for a in ARGS if a.startswith('--views=')), 'front,side,back,front34').split(',')
SIZE = int(next((a.split('=', 1)[1] for a in ARGS if a.startswith('--size=')), '360'))
# --zoom=<z>,<height>: frame only that band (metres, rest-pose world z of its centre and the height shown)
ZOOM = next(([float(x) for x in a.split('=', 1)[1].split(',')] for a in ARGS if a.startswith('--zoom=')), None)
DIRECTIONS = {'front': (0, -1, 0), 'side': (1, 0, 0), 'back': (0, 1, 0), 'front34': (.7, -.7, .12), 'back34': (-.7, .7, .12),
              'low': (.3, -.9, -.25)}

scene = bpy.context.scene
rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE' and o.name.startswith('RIG_Body_'))
body = bpy.data.objects['Body']
GEAR_WORDS = ('Protector', 'Helmet', 'Crown', 'Gloves', 'FootGuards', 'Lace_Back', 'Torso_Shell', 'Mat')
if not GEAR:
    for key in ('Wear_Protector', 'Wear_Helmet', 'Wear_Gloves', 'Wear_FootGuards'):
        if key in rig.keys():
            rig[key] = False
    rig.update_tag()
for o in bpy.data.objects:
    if o.type == 'MESH' and o.name.startswith(('Mat', 'MatBorder')):
        o.hide_render = True
    if not GEAR and o.type == 'MESH' and any(w in o.name for w in GEAR_WORDS):
        if o.animation_data:
            for d in o.animation_data.drivers:
                if d.data_path in ('hide_render', 'hide_viewport'):
                    d.mute = True
        o.hide_render = True
    # --hide=Body,Head: leave those objects out (is a fault the garment's own, or skin poking through it?)
    if o.name in HIDE:
        if o.animation_data:
            for d in o.animation_data.drivers:
                if d.data_path in ('hide_render', 'hide_viewport'):
                    d.mute = True
        o.hide_render = True
    # --nomask: every mask modifier off (the separate pieces show every face)
    if '--nomask' in ARGS:
        for m in o.modifiers:
            if m.type == 'MASK':
                m.show_viewport = m.show_render = False
    # Live cloth is not what the game shows (Chaos cloth there): off.
    if o.type == 'MESH':
        for m in o.modifiers:
            if m.type == 'CLOTH':
                if o.animation_data:
                    for d in o.animation_data.drivers:
                        if m.name in d.data_path:
                            d.mute = True
                m.show_render = m.show_viewport = False

# --fold=<0..1>: the jacket's ShoulderFold correctives (add_jacket_shoulder_correctives.py; the game drives them in guard)
FOLD = next((float(a.split('=', 1)[1]) for a in ARGS if a.startswith('--fold=')), None)
if FOLD is not None:
    for o in bpy.data.objects:
        keys = o.data.shape_keys if o.type == 'MESH' else None
        for b in (keys.key_blocks if keys else ()):
            if b.name.startswith('ShoulderFold_'):
                if keys.animation_data:
                    for d in keys.animation_data.drivers:
                        if b.name in d.data_path:
                            d.mute = True
                b.value = FOLD
scene.render.engine = 'BLENDER_WORKBENCH'
scene.display.shading.light = 'STUDIO'
scene.display.shading.color_type = 'MATERIAL'
scene.display.shading.show_cavity = True
scene.display.shading.cavity_type = 'BOTH'
scene.display.shading.show_shadows = '--noshadow' not in ARGS
scene.render.resolution_x, scene.render.resolution_y = SIZE, int(SIZE * 1.45)
scene.render.film_transparent = False
scene.world = scene.world or bpy.data.worlds.new('Review')
scene.world.color = (.42, .45, .5)
cam = bpy.data.objects.new('ReviewCam', bpy.data.cameras.new('ReviewCam'))
scene.collection.objects.link(cam)
cam.data.type = 'ORTHO'
scene.camera = cam


def depth(b):
    n = 0
    while b.parent:
        b, n = b.parent, n + 1
    return n


if rig.animation_data:
    rig.animation_data.action = None
for c in [c for pb in rig.pose.bones for c in pb.constraints]:
    c.mute = True


def rest():
    rig.data.pose_position = 'POSE'
    for pb in rig.pose.bones:
        pb.matrix_basis = Matrix()
    bpy.context.view_layer.update()


def pose(fbx, seconds):
    before = set(bpy.data.objects)
    actions = set(bpy.data.actions)
    bpy.ops.import_scene.fbx(filepath=fbx, automatic_bone_orientation=False, ignore_leaf_bones=False)
    new = [o for o in bpy.data.objects if o not in before]
    src = next(o for o in new if o.type == 'ARMATURE')
    act = src.animation_data.action if src.animation_data else None
    fps = scene.render.fps / scene.render.fps_base
    if act:
        scene.frame_set(int(round(act.frame_range[0] + seconds * fps)))
    rest()
    sw, dw = src.matrix_world, rig.matrix_world
    R = dw.to_quaternion()
    for pb in sorted(rig.pose.bones, key=lambda p: depth(p.bone)):
        sp = src.pose.bones.get(pb.name)
        if not sp:
            continue
        delta = (sw @ sp.matrix).to_quaternion() @ (sw @ sp.bone.matrix_local).to_quaternion().inverted()
        rot = ((R.inverted() @ delta @ R) @ pb.bone.matrix_local.to_quaternion()).to_matrix().to_4x4()
        translation = pb.matrix.translation.copy()
        if pb.name == 'pelvis':
            # The pelvis drops into the stance: its height change from rest, nothing sideways (camera follows anyway).
            drop = (sw @ sp.matrix).translation.z - (sw @ sp.bone.matrix_local).translation.z
            translation.z += drop / max(1e-6, dw.to_scale().z)
        pb.matrix = Matrix.Translation(translation) @ rot
        bpy.context.view_layer.update()
    for o in new:
        bpy.data.objects.remove(o, do_unlink=True)
    for a in set(bpy.data.actions) - actions:
        bpy.data.actions.remove(a)
    bpy.context.view_layer.update()


def shoot(name):
    dg = bpy.context.evaluated_depsgraph_get()
    pts = []
    for o in (body,):
        e = o.evaluated_get(dg)
        me = e.to_mesh()
        pts += [o.matrix_world @ v.co for i, v in enumerate(me.vertices) if i % 7 == 0]
        e.to_mesh_clear()
    lo = Vector((min(p.x for p in pts), min(p.y for p in pts), min(p.z for p in pts)))
    hi = Vector((max(p.x for p in pts), max(p.y for p in pts), max(p.z for p in pts)))
    centre = (lo + hi) / 2
    size = max(hi.z - lo.z, (hi.x - lo.x) * 1.45, (hi.y - lo.y) * 1.45) * 1.08
    cam.data.ortho_scale = size * 1.12
    if ZOOM:
        centre = Vector((centre.x, centre.y, ZOOM[0] + (centre.z - (lo.z + hi.z) / 2) * 0))
        cam.data.ortho_scale = ZOOM[1] * 1.45
    files = []
    for view in VIEWS:
        d = Vector(DIRECTIONS[view]).normalized()
        cam.location = centre + d * 6
        cam.rotation_euler = (-d).to_track_quat('-Z', 'Y').to_euler()
        path = OUT / f'{LABEL}_{name}_{view}.png'
        scene.render.filepath = str(path)
        bpy.ops.render.render(write_still=True)
        files.append(path)
    return files


rows = []
rest()
rows.append(shoot('rest'))
for clip in CLIPS:
    path, _, at = clip.rpartition('@')
    pose(path, float(at))
    rows.append(shoot(Path(path).stem.replace('_Baked', '').replace('AS_Mocap_', '') + '_' + at.replace('.', 'p')))

# Contact sheet: poses down, views across.
tiles = [[np.array(bpy.data.images.load(str(f)).pixels[:]).reshape(scene.render.resolution_y, scene.render.resolution_x, 4)
          for f in row] for row in rows]
sheet = np.concatenate([np.concatenate(r, axis=1) for r in reversed(tiles)], axis=0)
img = bpy.data.images.new('sheet', sheet.shape[1], sheet.shape[0])
img.pixels = sheet.ravel()
img.filepath_raw = str(OUT / f'{LABEL}_sheet.png')
img.file_format = 'PNG'
img.save()
print('REVIEW DONE', OUT / f'{LABEL}_sheet.png', flush=True)
