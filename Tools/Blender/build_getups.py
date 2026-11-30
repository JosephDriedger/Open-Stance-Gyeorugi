"""Hand-keyed get-ups (shot list FAL-11 to FAL-13), until they are captured: from the back, the front and the side.

A knocked-down fighter falls by physics (a ragdoll from the hit's impulse, UOpenStanceCombatDebugSubsystem), so it lands
wherever the hit sends it; the game then blends from the landed body into the get-up for how it lies (on its back, on its
front, on its side) and the get-up ends in the fighting stance. Posed with build_placeholder_techniques.py's model
(pelvis drop and turn, foot and hand targets solved by two-bone IK) on the same rig, facing -Y in a LEFT-lead stance at
the end, like the placeholder techniques; _Mirror is the right-lead version (and lies on the other side).

    blender.exe -b Resources/Models/CharacterSuite/Medium/Gameplay_High.blend -P Tools/Blender/build_getups.py -- <out folder>

Saves <out>/GetUps.blend and GetUp_<Back|Front|Side>[_Mirror].fbx (armature only, named `root`, centimetres) for
Tools/Unreal/import_getups.py. The lying start of each is the pose the game blends the ragdoll into: on the back the head
lies toward +Y and the feet toward -Y; on the front the reverse; on the side (right side down) the head toward +X.
"""
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1].parent
SOURCE = ROOT / 'Tools/Blender/build_placeholder_techniques.py'
OUT = Path(sys.argv[sys.argv.index('--') + 1]) if '--' in sys.argv else ROOT / 'Resources/Models/Animation/GetUps'

# the pose model, rig and FBX export of the placeholder techniques, without building them
ns = {'NOEXPORT': True, '__name__': 'placeholder_model', '__file__': str(SOURCE)}
exec(compile(SOURCE.read_text(encoding='utf-8'), str(SOURCE), 'exec'), ns)
V, pose, key_pose, mirror, STANCE, S, HIP_Z, FOOT_Z = (ns[k] for k in ('V', 'pose', 'key_pose', 'mirror', 'STANCE', 'S', 'HIP_Z', 'FOOT_Z'))
bpy, rig, scene = ns['bpy'], ns['rig'], ns['scene']
FPS = ns['FPS']


def lying(z):
    """Pelvis drop that leaves the hip centre z metres off the mat."""
    return (HIP_Z - z) / S


RELAXED = .35   # hands this far toward a fist: open enough to push off the mat

# A body lying down: the head is free (it rests with the chest), the hands relaxed.
FLOOR = dict(free_head=True, curl=RELAXED)

# Shared end of every get-up: down on the right knee with the left foot planted in front, then up into the stance.
LUNGE = pose(**FLOOR, pelvis=dict(drop=lying(.50), yaw=-30, pitch=8), chest=dict(pitch=14),
             foot_l=dict(at=V(.12, -.32, FOOT_Z), pole=V(.2, -1, .3), toe=V(-.1, -1, 0)),
             foot_r=dict(at=V(-.16, .46, .13), pole=V(0, -.3, -1), toe=V(0, -.35, -1)),
             hand_l=dict(at=V(.16, -.30, .58), pole=V(1, .2, -.2)), hand_r=dict(at=V(-.10, -.16, .70), pole=V(-1, 0, -.3)))
RISING = pose(free_head=False, curl=.7, pelvis=dict(drop=.20, yaw=-40, pitch=12), chest=dict(pitch=12),
              hand_l=dict(at=V(.12, -.34, .92), pole=V(.6, .2, -1)), hand_r=dict(at=V(-.04, -.22, 1.06), pole=V(-.6, .2, -1)))

GETUPS = {
    # On the back (head toward +Y): sit up, feet in, lean onto the right hand, tuck the right leg, kneel, rise.
    'Back': [
        (0.00, pose(**FLOOR, pelvis=dict(drop=lying(.11), yaw=0, pitch=-88), chest=dict(pitch=0),
                    foot_l=dict(at=V(.13, -.95, .07), pole=V(.2, 0, 1), toe=V(.3, -.2, 1)),
                    foot_r=dict(at=V(-.13, -.95, .07), pole=V(-.2, 0, 1), toe=V(-.3, -.2, 1)),
                    hand_l=dict(at=V(.33, .05, .06), pole=V(1, 0, .2)), hand_r=dict(at=V(-.33, .05, .06), pole=V(-1, 0, .2)))),
        (0.20, pose(**FLOOR, pelvis=dict(drop=lying(.11), yaw=0, pitch=-80), chest=dict(pitch=10),
                    foot_l=dict(at=V(.13, -.90, .07), pole=V(.2, 0, 1), toe=V(.2, -.2, 1)),
                    foot_r=dict(at=V(-.13, -.90, .07), pole=V(-.2, 0, 1), toe=V(-.2, -.2, 1)),
                    hand_l=dict(at=V(.30, .10, .05), pole=V(1, 0, .4)), hand_r=dict(at=V(-.30, .10, .05), pole=V(-1, 0, .4)))),
        # sitting up, knees up, hands behind on the mat
        (0.55, pose(**FLOOR, pelvis=dict(drop=lying(.14), yaw=0, pitch=-25), chest=dict(pitch=22),
                    foot_l=dict(at=V(.16, -.48, .07), pole=V(.2, -.4, 1), toe=V(.1, -1, -.3)),
                    foot_r=dict(at=V(-.16, -.48, .07), pole=V(-.2, -.4, 1), toe=V(-.1, -1, -.3)),
                    hand_l=dict(at=V(.26, .24, .06), pole=V(1, .4, .2)), hand_r=dict(at=V(-.26, .24, .06), pole=V(-1, .4, .2)))),
        # over onto the right hand, the right leg tucking under
        (0.95, pose(**FLOOR, pelvis=dict(drop=lying(.30), yaw=-35, pitch=10, roll=-10), chest=dict(pitch=24, roll=-6),
                    foot_l=dict(at=V(.16, -.36, FOOT_Z), pole=V(.2, -1, .4), toe=V(0, -1, 0)),
                    foot_r=dict(at=V(-.12, .40, .13), pole=V(0, -.3, -1), toe=V(0, -.35, -1)),
                    hand_l=dict(at=V(.20, -.30, .45), pole=V(1, 0, -.3)), hand_r=dict(at=V(-.30, -.06, .05), pole=V(-1, .3, .3)))),
        (1.30, LUNGE),
        (1.70, RISING),
        (2.05, STANCE),
    ],
    # On the front (head toward -Y): hands under the shoulders, push up, knees under, kneel, rise.
    'Front': [
        (0.00, pose(**FLOOR, pelvis=dict(drop=lying(.12), yaw=0, pitch=86), chest=dict(pitch=0),
                    foot_l=dict(at=V(.13, .95, .06), pole=V(.2, 0, -1), toe=V(0, 1, -.15)),
                    foot_r=dict(at=V(-.13, .95, .06), pole=V(-.2, 0, -1), toe=V(0, 1, -.15)),
                    hand_l=dict(at=V(.26, -.42, .04), pole=V(1, .2, .5)), hand_r=dict(at=V(-.26, -.42, .04), pole=V(-1, .2, .5)))),
        (0.20, pose(**FLOOR, pelvis=dict(drop=lying(.12), yaw=0, pitch=84), chest=dict(pitch=-6),
                    foot_l=dict(at=V(.13, .93, .06), pole=V(.2, 0, -1), toe=V(0, 1, -.15)),
                    foot_r=dict(at=V(-.13, .93, .06), pole=V(-.2, 0, -1), toe=V(0, 1, -.15)),
                    hand_l=dict(at=V(.24, -.44, .03), pole=V(1, .4, .5)), hand_r=dict(at=V(-.24, -.44, .03), pole=V(-1, .4, .5)))),
        # arms straight: the chest up off the mat
        (0.55, pose(**FLOOR, pelvis=dict(drop=lying(.24), yaw=0, pitch=62), chest=dict(pitch=-8),
                    foot_l=dict(at=V(.13, .80, .06), pole=V(.2, 0, -1), toe=V(0, 1, -.15)),
                    foot_r=dict(at=V(-.13, .80, .06), pole=V(-.2, 0, -1), toe=V(0, 1, -.15)),
                    hand_l=dict(at=V(.22, -.48, .03), pole=V(1, .6, 0)), hand_r=dict(at=V(-.22, -.48, .03), pole=V(-1, .6, 0)))),
        # knees pulled under the hips, hands still down
        (0.95, pose(**FLOOR, pelvis=dict(drop=lying(.42), yaw=0, pitch=30), chest=dict(pitch=20),
                    foot_l=dict(at=V(.14, .30, .07), pole=V(.2, -.6, -1), toe=V(0, 1, -.25)),
                    foot_r=dict(at=V(-.14, .30, .07), pole=V(-.2, -.6, -1), toe=V(0, 1, -.25)),
                    hand_l=dict(at=V(.20, -.40, .03), pole=V(1, .4, .2)), hand_r=dict(at=V(-.20, -.40, .03), pole=V(-1, .4, .2)))),
        (1.30, LUNGE),
        (1.70, RISING),
        (2.05, STANCE),
    ],
    # On the right side (head toward +X... the body's length along X): up on the right forearm, knees in, kneel, rise.
    'Side': [
        (0.00, pose(**FLOOR, pelvis=dict(drop=lying(.17), yaw=0, roll=-86), chest=dict(roll=0),
                    foot_l=dict(at=V(.92, -.10, .20), pole=V(0, -1, .2), toe=V(1, -.2, 0)),
                    foot_r=dict(at=V(.90, -.06, .07), pole=V(0, -1, 0), toe=V(1, -.2, 0)),
                    hand_l=dict(at=V(-.02, -.30, .10), pole=V(0, .3, 1)), hand_r=dict(at=V(-.62, -.10, .05), pole=V(0, -1, 0)))),
        (0.20, pose(**FLOOR, pelvis=dict(drop=lying(.17), yaw=0, roll=-82), chest=dict(roll=4),
                    foot_l=dict(at=V(.88, -.14, .20), pole=V(0, -1, .2), toe=V(1, -.2, 0)),
                    foot_r=dict(at=V(.86, -.10, .07), pole=V(0, -1, 0), toe=V(1, -.2, 0)),
                    hand_l=dict(at=V(-.06, -.32, .06), pole=V(0, .3, 1)), hand_r=dict(at=V(-.55, -.14, .05), pole=V(0, -1, 0)))),
        # up on the right hand, knees drawn in
        (0.55, pose(**FLOOR, pelvis=dict(drop=lying(.22), yaw=20, roll=-55), chest=dict(roll=18, pitch=10),
                    foot_l=dict(at=V(.48, -.22, .14), pole=V(0, -1, .5), toe=V(.6, -.4, -.2)),
                    foot_r=dict(at=V(.44, -.04, .07), pole=V(0, -1, -.2), toe=V(.6, -.3, -.4)),
                    hand_l=dict(at=V(-.10, -.34, .04), pole=V(0, .3, 1)), hand_r=dict(at=V(-.30, -.06, .04), pole=V(-1, -.2, .2)))),
        # onto both knees and the hands
        (0.95, pose(**FLOOR, pelvis=dict(drop=lying(.42), yaw=-10, pitch=28), chest=dict(pitch=20),
                    foot_l=dict(at=V(.14, .30, .07), pole=V(.2, -.6, -1), toe=V(0, 1, -.25)),
                    foot_r=dict(at=V(-.14, .30, .07), pole=V(-.2, -.6, -1), toe=V(0, 1, -.25)),
                    hand_l=dict(at=V(.20, -.38, .03), pole=V(1, .4, .2)), hand_r=dict(at=V(-.20, -.38, .03), pole=V(-1, .4, .2)))),
        (1.30, LUNGE),
        (1.70, RISING),
        (2.05, STANCE),
    ],
}


def blend(a, b, t):
    """The pose t of the way from a to b: numbers and vectors eased (smoothstep), switches taken from the nearer key."""
    e = t * t * (3 - 2 * t)
    if isinstance(a, dict):
        return {k: blend(a[k], b[k], t) if k in a and k in b else (a[k] if k in a else b[k]) for k in set(a) | set(b)}
    if isinstance(a, bool) or isinstance(b, bool):
        return a if t < .5 else b
    if isinstance(a, (int, float)) and isinstance(b, (int, float)):
        return a + (b - a) * e
    if isinstance(a, ns['Vector']):
        return a.lerp(b, e)
    return a if t < .5 else b


FLOOR_MIN = .025   # m: nothing goes nearer the mat than this (bone joints; the flesh around them reaches it)
CONTACTS = [('calf', None), ('foot', None), ('foot', 'ball'), ('hand', None), ('head', None)]


def lowest(posed):
    REST, head = ns['REST'], ns['head']
    z = []
    for side in 'lr':
        for bone, child in CONTACTS:
            name = bone if bone == 'head' else f'{bone}_{side}'
            m = posed.get(name)
            if m is None:
                continue
            z.append((m @ (REST[name].inverted() @ head(f'{child}_{side}'))).z if child else m.translation.z)
    return min(z)


def key_floored(p, frame):
    """Key pose p, the whole body lifted first if a knee, foot, hand or the head would go into the mat."""
    # a foot pinned to its target is not lifted with the body: raise the target by what its ball or ankle lacks
    posed = ns['solve'](p)
    REST, head = ns['REST'], ns['head']
    for side in 'lr':
        m = posed.get(f'foot_{side}')
        if m is None:
            continue
        under = FLOOR_MIN - min(m.translation.z, (m @ (REST[f'foot_{side}'].inverted() @ head(f'ball_{side}'))).z)
        if under > 0:
            p = dict(p)
            foot = dict(p[f'foot_{side}'])
            at = foot['at']
            # targets are in metres at the reference size (z unscaled only for a planted foot at FOOT_Z)
            foot['at'] = V(at.x, at.y, at.z + (under if at.z == FOOT_Z else under / S))
            p[f'foot_{side}'] = foot
    low = lowest(ns['solve'](p))
    if low < FLOOR_MIN:
        p = dict(p)
        pelvis = dict(p['pelvis'])
        pelvis['shift'] = pelvis.get('shift', V(0, 0, 0)) + V(0, 0, (FLOOR_MIN - low) / S)
        p['pelvis'] = pelvis
    key_pose(p, frame)


def build():
    scene.render.fps = FPS
    rig.animation_data_create()
    made = {}
    for name, keys in GETUPS.items():
        for suffix, shape in (('', lambda p: p), ('_Mirror', mirror)):
            action = bpy.data.actions.new('GetUp_' + name + suffix)
            action.use_fake_user = True
            rig.animation_data.action = action
            frames = [1 + round(seconds * FPS) for seconds, _ in keys]
            # every second frame solved from the keys' targets, so the limbs move between them as targets do (and the
            # floor is kept), not as interpolated bone turns that can sweep through the mat
            for (f0, (_, a)), (f1, (_, b)) in zip(zip(frames, keys), zip(frames[1:], keys[1:])):
                for f in range(f0, f1, 2):
                    key_floored(shape(blend(a, b, (f - f0) / (f1 - f0))), f)
            key_floored(shape(keys[-1][1]), frames[-1])
            made[name + suffix] = {'action': action.name, 'frames': frames[-1], 'seconds': round((frames[-1] - 1) / FPS, 3)}
    return made


def export(made):
    OUT.mkdir(parents=True, exist_ok=True)
    rig.name = 'root'
    for o in bpy.context.view_layer.objects:
        o.select_set(o == rig)
    bpy.context.view_layer.objects.active = rig
    for name, info in made.items():
        rig.animation_data.action = bpy.data.actions[info['action']]
        scene.frame_start, scene.frame_end = 1, info['frames']
        with bpy.context.temp_override(active_object=rig, object=rig, selected_objects=[rig]):
            bpy.ops.export_scene.fbx(filepath=str(OUT / f'GetUp_{name}.fbx'), use_selection=True, object_types={'ARMATURE'},
                                     add_leaf_bones=False, bake_anim=True, bake_anim_use_all_actions=False,
                                     bake_anim_use_nla_strips=False, bake_anim_simplify_factor=0, axis_forward='-Z', axis_up='Y',
                                     apply_scale_options='FBX_SCALE_NONE', use_armature_deform_only=False)


made = build()
for o in scene.objects:
    for m in o.modifiers:
        if m.type == 'CLOTH':
            for prop in ('show_viewport', 'show_render'):
                m.driver_remove(prop)
            m.show_viewport = m.show_render = False
OUT.mkdir(parents=True, exist_ok=True)
(OUT / 'getups.json').write_text(json.dumps(made, indent=1))
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=str(OUT / 'GetUps.blend'), compress=True)
export(made)
# bone positions through each get-up, for a stick-figure check (Tools/Mocap/draw_clip_strips.py style)
STICK = ['pelvis', 'spine_03', 'spine_05', 'neck_01', 'head', 'upperarm_l', 'lowerarm_l', 'hand_l', 'upperarm_r', 'lowerarm_r',
         'hand_r', 'thigh_l', 'calf_l', 'foot_l', 'ball_l', 'thigh_r', 'calf_r', 'foot_r', 'ball_r']
dump = {}
for name, info in made.items():
    rig.animation_data.action = bpy.data.actions[info['action']]
    frames = [1 + round(i * (info['frames'] - 1) / 9) for i in range(10)]
    dump[name] = []
    for f in frames:
        scene.frame_set(f)
        dump[name].append({b: list(rig.matrix_world @ rig.pose.bones[b].head) for b in STICK})
(OUT / 'getups_poses.json').write_text(json.dumps(dump))
print('GETUPS DONE', json.dumps({k: v['seconds'] for k, v in made.items()}), flush=True)
