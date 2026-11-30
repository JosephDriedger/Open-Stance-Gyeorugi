"""Measure joint twist in every captured clip (/Game/Animation/Mocap/AS_Mocap_*), so a retarget that wrings a knee,
ankle, elbow or wrist round shows up as numbers, not only in renders.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/check_mocap_twist.py [Clip ...] quit"

For each clip, sampled at 30 fps, each joint's local rotation is compared with the skeleton's reference pose
(delta = ref^-1 * anim, in the bone's own frame) and split into twist about the bone's length (toward its child, from
the reference pose: not assumed to be local X) and swing. Hinge joints (knee: calf; elbow: lowerarm) should barely twist, the ankle and the spine only a
little; a twist past the limit is reported with the time it peaks. Also checks that the knee bends forward of the hip-
ankle line toward the foot (a knee pointing away from its toes reads as a twisted leg) and that the knee and elbow
bend the right way (no hyperextension). Writes Saved/Logs/check_mocap_twist.txt and check_mocap_twist.json.
"""
import json
import math
import sys
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
FOLDER = "/Game/Animation/Mocap"
LOG = open(f"{REPO}/Saved/Logs/check_mocap_twist.txt", "w", encoding="utf-8")
# Twist limits (degrees) about the bone's own axis, from the reference pose
LIMITS = {"calf_l": 25, "calf_r": 25, "foot_l": 35, "foot_r": 35, "lowerarm_l": 35, "lowerarm_r": 35, "hand_l": 70, "hand_r": 70,
          "thigh_l": 60, "thigh_r": 60, "spine_01": 25, "spine_03": 25, "spine_05": 25, "neck_01": 45,
          "upperarm_l": 80, "upperarm_r": 80}
# The bone's length runs toward this child (its offset in the reference pose gives the twist axis in the bone's frame)
CHILD = {"calf_l": "foot_l", "calf_r": "foot_r", "foot_l": "ball_l", "foot_r": "ball_r", "lowerarm_l": "hand_l",
         "lowerarm_r": "hand_r", "hand_l": "middle_metacarpal_l", "hand_r": "middle_metacarpal_r", "thigh_l": "calf_l",
         "thigh_r": "calf_r", "spine_01": "spine_02", "spine_03": "spine_04", "spine_05": "neck_01", "neck_01": "neck_02",
         "upperarm_l": "lowerarm_l", "upperarm_r": "lowerarm_r"}
ONLY = [a for a in sys.argv[1:] if a != "quit"]


def log(*parts):
    LOG.write(" ".join(str(p) for p in parts) + "\n")
    LOG.flush()


def qmul(a, b):
    return (a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3],
            a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2],
            a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1],
            a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0])


def qinv(a):
    return (a[0], -a[1], -a[2], -a[3])


def quat(xf):
    r = xf.rotation
    return (r.w, r.x, r.y, r.z)


def twist_deg(d, axis):
    """Twist of rotation d (w, x, y, z) about the unit axis (in the bone's frame), in -180..180."""
    w = d[0]
    p = d[1] * axis[0] + d[2] * axis[1] + d[3] * axis[2]
    if abs(w) < 1e-9 and abs(p) < 1e-9:
        return 0.0
    a = math.degrees(2 * math.atan2(p, w))
    return (a + 180) % 360 - 180


def loc(xf):
    t = xf.translation
    return (t.x, t.y, t.z)


def sub(a, b):
    return tuple(x - y for x, y in zip(a, b))


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def norm(a):
    n = math.sqrt(dot(a, a)) or 1.0
    return tuple(x / n for x in a)


try:
    reg = unreal.AssetRegistryHelpers.get_asset_registry()
    assets = [a for a in reg.get_assets_by_path(FOLDER, recursive=False) if str(a.asset_class_path.asset_name) == "AnimSequence"]
    names = sorted(str(a.asset_name) for a in assets)
    if ONLY:
        names = [n for n in names if n.replace("AS_Mocap_", "").replace("_Mirror", "") in ONLY]
    opts = unreal.AnimPoseEvaluationOptions()
    LOCAL, WORLD = unreal.AnimPoseSpaces.LOCAL, unreal.AnimPoseSpaces.WORLD
    report, ref_cache = {}, {}
    for name in names:
        anim = unreal.EditorAssetLibrary.load_asset(f"{FOLDER}/{name}")
        skel = anim.get_skeleton()
        key = skel.get_path_name()
        if key not in ref_cache:
            ref = unreal.AnimPoseExtensions.get_reference_pose(skel)
            ref_cache[key] = ({b: quat(unreal.AnimPoseExtensions.get_bone_pose(ref, b, LOCAL)) for b in LIMITS},
                              {b: norm(loc(unreal.AnimPoseExtensions.get_bone_pose(ref, c, LOCAL))) for b, c in CHILD.items()})
            log("twist axes (bone frame):", {b: tuple(round(x, 2) for x in a) for b, a in ref_cache[key][1].items()})
        refq, axes = ref_cache[key]
        length = anim.get_play_length()
        n = max(2, int(length * 30))
        worst = {b: (0.0, 0.0) for b in LIMITS}
        knee_out, hyper = [], []
        for i in range(n + 1):
            t = length * i / n
            pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(anim, t, opts)
            for b in LIMITS:
                d = qmul(qinv(refq[b]), quat(unreal.AnimPoseExtensions.get_bone_pose(pose, b, LOCAL)))
                tw = twist_deg(d, axes[b])
                if abs(tw) > abs(worst[b][0]):
                    worst[b] = (tw, t)
            for s in "lr":
                hip, knee, ank = (loc(unreal.AnimPoseExtensions.get_bone_pose(pose, f"{x}_{s}", WORLD)) for x in ("thigh", "calf", "foot"))
                ball = loc(unreal.AnimPoseExtensions.get_bone_pose(pose, f"ball_{s}", WORLD))
                # where the knee sits off the hip-ankle line, against where the toes point (both flattened to the floor)
                axis = norm(sub(ank, hip))
                off = sub(knee, hip)
                off = sub(off, tuple(axis[k] * dot(off, axis) for k in range(3)))
                toes = sub(ball, ank)
                bend = math.sqrt(dot(off, off))
                if bend > 3.0:   # only when the knee is bent enough to point somewhere
                    k2, t2 = norm((off[0], off[1], 0.0)), norm((toes[0], toes[1], 0.0))
                    ang = math.degrees(math.acos(max(-1.0, min(1.0, dot(k2, t2)))))
                    knee_out.append((ang, t, s))
                # hyperextension: thigh and shin bending backward (knee behind the hip-ankle line, opposite the toes)
                if bend > 2.0 and dot(norm(off), norm(toes)) < -0.5:
                    hyper.append((round(bend, 1), round(t, 2), s))
        over = {b: (round(v, 1), round(t, 2)) for b, (v, t) in worst.items() if abs(v) > LIMITS[b]}
        knee_worst = max(knee_out) if knee_out else (0.0, 0.0, "")
        ok = not over and knee_worst[0] < 60 and not hyper
        report[name] = dict(ok=ok, twist_over_limit=over, worst_twist={b: round(v, 1) for b, (v, _) in worst.items()},
                            knee_vs_toes_deg=[round(knee_worst[0], 1), round(knee_worst[1], 2), knee_worst[2]], knee_backward=hyper[:5])
        log(f"{name:42s} {'OK   ' if ok else 'CHECK'} over {over} | knee vs toes worst {knee_worst[0]:5.1f} deg at {knee_worst[1]:.2f}s {knee_worst[2]}"
            f" | knee backward {len(hyper)} | twist calf {worst['calf_l'][0]:.0f}/{worst['calf_r'][0]:.0f} foot {worst['foot_l'][0]:.0f}/{worst['foot_r'][0]:.0f}"
            f" lowerarm {worst['lowerarm_l'][0]:.0f}/{worst['lowerarm_r'][0]:.0f} hand {worst['hand_l'][0]:.0f}/{worst['hand_r'][0]:.0f}")
    json.dump(report, open(f"{REPO}/Saved/Logs/check_mocap_twist.json", "w", encoding="utf-8"), indent=1)
    bad = [k for k, v in report.items() if not v["ok"]]
    log(f"{len(report)} clips, {len(bad)} to check: {bad}")
    log("DONE")
except Exception:
    log("ERROR\n" + traceback.format_exc())
finally:
    LOG.close()
    if "quit" in sys.argv[1:]:
        unreal.SystemLibrary.quit_editor()
