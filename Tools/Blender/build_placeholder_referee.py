"""Keyframe placeholder animation for the match referee (GDD 8.5, 11.2), until captured referee motion exists.

The referees share the fighters' MetaHuman skeleton, so this reuses build_placeholder_techniques.py's two-bone IK pose
model and FBX export: each pose is written as targets (feet, hands, hips, chest). Idle is a three-second breathing loop
with a slight weight shift; every other pose is a gesture that moves out of the idle stance (the bow from attention)
through its steps (STEPS, read off WT referees on YouTube) and then holds, the game playing it once. Hands are open (a referee signals with
flat hands). Gestures are made with the right arm; the _Mirror version uses the left (the game picks the arm on the
named fighter's side).

Built on a referee's own body (--referee <Name>: Resources/Models/MetaHuman/MH_Referee_<Name>_Body.fbx as the rig), the
clips carry that referee's bone lengths: the clips only key rotations (and the pelvis), so the other bones' lengths come
from the rig they are built on, and a clip built on the fighters' 175 cm rig stretched the referee to it (the head sat
about 14 cm high).

    blender.exe -b --factory-startup -P build_placeholder_referee.py -- <out folder> --referee <Name>
    blender.exe -b Resources/Models/CharacterSuite/Medium/Gameplay_High.blend -P build_placeholder_referee.py -- <out folder>

Saves <out folder>/PlaceholderReferee.blend and Placeholder_Referee_[<Name>_]<Pose>[_Mirror].fbx for
Tools/Unreal/import_placeholder_techniques.py referee [referee=<Name>].
"""
import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ARGS = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
REFEREE = ARGS[ARGS.index('--referee') + 1] if '--referee' in ARGS else ''
ARGS = [a for i, a in enumerate(ARGS) if a != '--referee' and (i == 0 or ARGS[i - 1] != '--referee')]
OUT = Path(ARGS[0]) if ARGS else HERE.parents[1] / 'Resources/Models/Animation/PlaceholderReferee'
PREFIX = f'Referee_{REFEREE}_' if REFEREE else 'Referee_'
if REFEREE:
    # the referee's own body as the rig (the technique library takes the armature named RIG_Body_*)
    import bpy
    for o in list(bpy.data.objects):   # the startup file's cube, camera and light
        bpy.data.objects.remove(o, do_unlink=True)
    before = set(bpy.data.objects)
    bpy.ops.import_scene.fbx(filepath=str(HERE.parents[1] / f'Resources/Models/MetaHuman/MH_Referee_{REFEREE}_Body.fbx'),
                             use_anim=False, ignore_leaf_bones=False, automatic_bone_orientation=False)
    next(o for o in bpy.data.objects if o not in before and o.type == 'ARMATURE').name = 'RIG_Body_Referee'

# The technique builder as a library: its pose model, solver and exporter, without building the techniques.
lib = {'NOEXPORT': True, '__name__': 'placeholder_techniques', '__file__': str(HERE / 'build_placeholder_techniques.py')}
exec(compile((HERE / 'build_placeholder_techniques.py').read_text(encoding='utf-8'), lib['__file__'], 'exec'), lib)
V, pose, key_pose, mirror, FOOT_Z, rig, scene = lib['V'], lib['pose'], lib['key_pose'], lib['mirror'], lib['FOOT_Z'], lib['rig'], lib['scene']
lib['OUT'] = OUT
lib['FIST'] = {}   # open hands: the fingers keep the rig's rest (relaxed) pose
import bpy  # noqa: E402  (after the library has loaded the scene)


def referee(**changes):
    """The referee's base: square to the fighters, upright, feet a little apart, hands relaxed in front of the belt."""
    base = dict(
        pelvis=dict(drop=.0, yaw=0, pitch=0, roll=0, shift=V(0, 0, 0)),
        chest=dict(yaw=0, pitch=0, roll=0),
        look=0,
        foot_l=dict(at=V(.14, -.02, FOOT_Z), pole=V(.1, -1, .1), toe=V(.15, -1, 0)),
        foot_r=dict(at=V(-.14, .02, FOOT_Z), pole=V(-.1, -1, .1), toe=V(-.15, -1, 0)),
        hand_l=dict(at=V(.12, -.20, .98), pole=V(1, .3, -1)),
        hand_r=dict(at=V(-.12, -.20, .98), pole=V(-1, .3, -1)),
    )
    p = pose(**base)
    for key, value in changes.items():
        p[key] = {**p[key], **value} if isinstance(value, dict) and isinstance(p.get(key), dict) else value
    return p


AT_SIDES = dict(hand_l=dict(at=V(.23, .0, .84), pole=V(1, .4, -.3)), hand_r=dict(at=V(-.23, .0, .84), pole=V(-1, .4, -.3)))
FEET_TOGETHER = dict(foot_l=dict(at=V(.07, -.02, FOOT_Z)), foot_r=dict(at=V(-.07, .02, FOOT_Z)))
# Both open hands raised beside the head, palms forward (CHARYEOT, as WT referees call it)
HANDS_UP = dict(hand_l=dict(at=V(.22, -.08, 1.60), pole=V(.5, .3, -1)), hand_r=dict(at=V(-.22, -.08, 1.60), pole=V(-.5, .3, -1)))
# Forearms level in front of the chest, palms down, fingertips nearly meeting (KYEONGRYE)
FOREARMS_LEVEL = dict(hand_l=dict(at=V(.05, -.32, 1.28), pole=V(1, .1, -.4)), hand_r=dict(at=V(-.05, -.32, 1.28), pole=V(-1, .1, -.4)))
RIGHT_TO_CHEST = dict(hand_r=dict(at=V(-.04, -.20, 1.30), pole=V(-1, .2, -.5)))

# Each pose: what it ends in, and on the way there (seconds from the start, pose). Read off World Taekwondo referees'
# signals (YouTube: "World Taekwondo Referee Guide - Rules, Regulations, and Hand Signals", Godzillarex, QR9ruMJvc-4,
# 7:00-13:07, and its WT championship footage; "Taekwondo Referee Hand Signals PTA", 9L0rXbJ90xU). The facing is -Y
# (toward the fighters); the referee's right is -X.
STEPS = {
    'Idle': [],
    # CHARYEOT: feet together, both open hands raised beside the head
    'Attention': [(.30, referee(**FEET_TOGETHER, **HANDS_UP))],
    # KYEONGRYE: from attention the forearms come down level in front of the chest while the fighters bow; the referee
    # stays upright, with a small nod
    'Bow': [(.35, referee(**FEET_TOGETHER, **FOREARMS_LEVEL, chest=dict(pitch=5)))],
    # JOON-BI: both arms out toward the two fighters at chest height, palms toward them
    'Ready': [(.30, referee(hand_l=dict(at=V(.52, -.40, 1.30), pole=V(1, .2, -.6)), hand_r=dict(at=V(-.52, -.40, 1.30), pole=V(-1, .2, -.6))))],
    # SHI-JAK / KYE-SOK: the hand drawn to the chest, then driven straight forward at chest height, edge on
    'Start': [(.15, referee(**RIGHT_TO_CHEST)),
              (.32, referee(hand_r=dict(at=V(-.06, -.66, 1.30), pole=V(-1, 0, -.3)), chest=dict(yaw=-6)))],
    # KAL-YEO: hands together in front of the chest, then both arms swept straight out to the sides at shoulder height
    'Separate': [(.15, referee(hand_l=dict(at=V(.05, -.30, 1.28), pole=V(1, 0, -.6)), hand_r=dict(at=V(-.05, -.30, 1.28), pole=V(-1, 0, -.6)))),
                 (.35, referee(hand_l=dict(at=V(.74, -.10, 1.42), pole=V(0, .4, -1)), hand_r=dict(at=V(-.74, -.10, 1.42), pole=V(0, .4, -1))))],
    # KEU-MAN: the right arm raised forward to stop the round
    'Stop': [(.30, referee(hand_r=dict(at=V(-.08, -.36, 1.68), pole=V(-1, 0, -.2))))],
    # GAM-JEOM: the straight right arm pointing at the penalized fighter, out to the right at shoulder height
    'Point': [(.30, referee(hand_r=dict(at=V(-.66, -.20, 1.42), pole=V(0, .4, -1)), chest=dict(yaw=-12)))],
    # HANA..YEODEOL: the right hand raised in front of the face, counting
    'Count': [(.25, referee(hand_r=dict(at=V(-.10, -.34, 1.52), pole=V(-1, 0, -.5)), chest=dict(pitch=6)))],
    # CHUNG SEUNG / HONG SEUNG: the hand to the chest, then the arm raised high and out toward the winner's side
    'RaiseWinner': [(.20, referee(**RIGHT_TO_CHEST)),
                    (.45, referee(hand_r=dict(at=V(-.52, -.10, 1.98), pole=V(-1, .3, 0)), chest=dict(roll=-3)))],
}
POSES = {name: (steps[-1][1] if steps else referee()) for name, steps in STEPS.items()}


IDLE_SECONDS = 3.0      # one breath
HOLD_SECONDS = .75      # a gesture holds its pose this long after reaching it


def breathing(p, inhale):
    """The idle pose part way through a breath: the chest rises and the weight drifts a little to one side."""
    q = {k: (dict(v) if isinstance(v, dict) else v) for k, v in p.items()}
    q['chest'] = {**q['chest'], 'pitch': q['chest'].get('pitch', 0) - 1.5 * inhale}
    q['pelvis'] = {**q['pelvis'], 'shift': q['pelvis']['shift'] + V(.006 * inhale, 0, 0), 'drop': q['pelvis']['drop'] - .004 * inhale}
    return q


def build():
    fps = scene.render.fps = 30
    rig.animation_data_create()
    made = {}
    for name, p in POSES.items():
        for suffix, shape in (('', lambda q: q), ('_Mirror', mirror)):
            action = bpy.data.actions.new(f'Placeholder_{PREFIX}{name}{suffix}')
            action.use_fake_user = True
            rig.animation_data.action = action
            if name == 'Idle':
                last = round(IDLE_SECONDS * fps) + 1
                for frame, inhale in ((1, 0), (last // 2, 1), (last, 0)):
                    key_pose(shape(breathing(p, inhale)), frame)
            else:
                key_pose(shape(POSES['Attention'] if name == 'Bow' else POSES['Idle']), 1)
                for seconds, step in STEPS[name]:
                    key_pose(shape(step), 1 + round(seconds * fps))
                last = 1 + round((STEPS[name][-1][0] + HOLD_SECONDS) * fps)
                key_pose(shape(p), last)
            made[f'{PREFIX}{name}{suffix}'] = {'action': action.name, 'frames': last, 'loops': name == 'Idle'}
    return made


made = build()
for o in scene.objects:
    for m in o.modifiers:
        if m.type == 'CLOTH':
            for prop in ('show_viewport', 'show_render'):
                m.driver_remove(prop)
            m.show_viewport = m.show_render = False
OUT.mkdir(parents=True, exist_ok=True)
(OUT / 'referee_poses.json').write_text(json.dumps(made, indent=1))
if '--' in sys.argv:
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(OUT / 'PlaceholderReferee.blend'), compress=True)
    lib['export'](made)
print('PLACEHOLDER REFEREE DONE', len(made), flush=True)
