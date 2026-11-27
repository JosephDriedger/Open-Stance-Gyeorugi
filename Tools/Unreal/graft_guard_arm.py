"""Replace one arm of a captured travel loop with the same arm from a guard loop, where the take's arm markers failed.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/graft_guard_arm.py <Clip> <l|r> [Guard] quit"

FTW-09 (Strafe_Left) lost and re-stuck its right-arm markers, so the solve holds the right arm out to the side instead
of in the guard. The shot list builds footwork in each guard from the FTW rows' lower body and the guard loop's upper
body; this does that for the failed arm: the arm's local rotations (clavicle, upper arm, forearm, hand, their twist
bones and the fingers) come from AS_Mocap_<Guard> (default Guard_High), played from the guard's stillest point for the
clip's length. The last 0.25 s blends back towards the arm's first pose so the loop closes. The torso, legs and the other
arm stay as captured; the _Mirror clip gets the guard's _Mirror arm on the other side. Run after fix_mocap_twist.py.
Log: Saved/Logs/graft_guard_arm.txt.
"""
import math
import sys
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
FOLDER = "/Game/Animation/Mocap"
LOG = open(f"{REPO}/Saved/Logs/graft_guard_arm.txt", "w", encoding="utf-8")
ARGS = [a for a in sys.argv[1:] if a != "quit"]
CLIP, SIDE = ARGS[0], ARGS[1]
GUARD = ARGS[2] if len(ARGS) > 2 else "Guard_High"
SEAM = 0.25
LOCAL = unreal.AnimPoseSpaces.LOCAL
EAL = unreal.EditorAssetLibrary


def log(*p):
    LOG.write(" ".join(str(x) for x in p) + "\n")
    LOG.flush()


def arm_bones(side, names):
    keys = ("clavicle", "upperarm", "lowerarm", "hand", "upperarm_twist", "upperarm_twistCor", "lowerarm_twist",
            "thumb", "index", "middle", "ring", "pinky")
    return [n for n in names if n.endswith(f"_{side}") and n.split("_")[0] in [k.split("_")[0] for k in keys]
            and (n.startswith(("clavicle", "upperarm", "lowerarm", "hand", "thumb", "index", "middle", "ring", "pinky")))]


def slerp(a, b, t):
    d = sum(x * y for x, y in zip(a, b))
    if d < 0:
        b, d = tuple(-x for x in b), -d
    if d > 0.9995:
        r = tuple(x + (y - x) * t for x, y in zip(a, b))
    else:
        th = math.acos(d)
        s = math.sin(th)
        r = tuple((math.sin((1 - t) * th) * x + math.sin(t * th) * y) / s for x, y in zip(a, b))
    n = math.sqrt(sum(x * x for x in r))
    return tuple(x / n for x in r)


def q(xf):
    r = xf.rotation
    return (r.w, r.x, r.y, r.z)


def graft(clip_name, guard_name, side):
    anim = EAL.load_asset(f"{FOLDER}/{clip_name}")
    guard = EAL.load_asset(f"{FOLDER}/{guard_name}")
    opts = unreal.AnimPoseEvaluationOptions()
    names = [str(n) for n in unreal.AnimationLibrary.get_animation_track_names(anim)]
    bones = arm_bones(side, names)
    n = unreal.AnimationLibrary.get_num_keys(anim)
    length, glen = anim.get_play_length(), guard.get_play_length()
    # start the guard where its arm moves least (a steady stretch reads best under travel)
    best, t0 = None, 0.0
    for k in range(24):
        t = glen * k / 24
        a = unreal.AnimPoseExtensions.get_anim_pose_at_time(guard, t, opts)
        b = unreal.AnimPoseExtensions.get_anim_pose_at_time(guard, (t + length) % glen, opts)
        d = sum(1 - abs(sum(x * y for x, y in zip(q(unreal.AnimPoseExtensions.get_bone_pose(a, bb, LOCAL)),
                                                       q(unreal.AnimPoseExtensions.get_bone_pose(b, bb, LOCAL)))))
                for bb in (f"upperarm_{side}", f"lowerarm_{side}", f"hand_{side}"))
        if best is None or d < best:
            best, t0 = d, t
    first = unreal.AnimPoseExtensions.get_anim_pose_at_time(guard, t0, opts)
    tracks = {b: ([], [], []) for b in bones}
    for i in range(n):
        t = length * i / max(n - 1, 1)
        gp = unreal.AnimPoseExtensions.get_anim_pose_at_time(guard, (t0 + t) % glen, opts)
        cp = unreal.AnimPoseExtensions.get_anim_pose_at_time(anim, t, opts)
        w = max(0.0, (t - (length - SEAM)) / SEAM)
        w = w * w * (3 - 2 * w)
        for b in bones:
            r = slerp(q(unreal.AnimPoseExtensions.get_bone_pose(gp, b, LOCAL)), q(unreal.AnimPoseExtensions.get_bone_pose(first, b, LOCAL)), w)
            own = unreal.AnimPoseExtensions.get_bone_pose(cp, b, LOCAL)
            tracks[b][0].append(unreal.Vector(own.translation.x, own.translation.y, own.translation.z))
            tracks[b][1].append(unreal.Quat(r[1], r[2], r[3], r[0]))
            tracks[b][2].append(unreal.Vector(own.scale3d.x, own.scale3d.y, own.scale3d.z))
    ctrl = anim.controller
    ctrl.open_bracket(unreal.Text("Graft guard arm"), False)
    for b, (p, r, s) in tracks.items():
        ctrl.set_bone_track_keys(b, p, r, s, False)
    ctrl.close_bracket(False)
    ok = EAL.save_asset(f"{FOLDER}/{clip_name}", only_if_is_dirty=False)
    log(f"{clip_name}: {len(bones)} {side} arm bones from {guard_name} at {t0:.2f}s, seam blend {SEAM}s, saved {ok}")


try:
    graft(f"AS_Mocap_{CLIP}", f"AS_Mocap_{GUARD}", SIDE)
    graft(f"AS_Mocap_{CLIP}_Mirror", f"AS_Mocap_{GUARD}_Mirror", "l" if SIDE == "r" else "r")
    log("DONE")
except Exception:
    log("ERROR\n" + traceback.format_exc())
finally:
    LOG.close()
    if "quit" in sys.argv[1:]:
        unreal.SystemLibrary.quit_editor()
