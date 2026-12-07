"""The bow (AS_Mocap_Bow, _Mirror): a shallower lean, and arms that hang nearly straight with the hands on the thighs.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/fix_bow_arms.py [dry] quit"

Run after Tools/Unreal/fix_mocap_twist.py whenever the bow is re-imported (import_mocap_takes.py).

1. Lean. The performer bowed 44 degrees (trunk, pelvis to neck, from upright); a competition bow is shallower. The spine
   bones' local turns are eased toward the clip's first frame (upright), again until the deepest lean is MAX_LEAN (the
   pelvis's own tilt is left as captured). A clip already that shallow is left alone, so a second run changes nothing.
   Why the arms matter: with the trunk bent, arms hanging plumb go down through the protector's front and sides, and the
   game's arm-on-protector solver (OpenStanceFighterAnimInstance RestArmsOnProtector) then pushed each elbow ~25 cm
   straight out sideways: chicken wings. Laid along the trunk's sides to the outer thighs they stay outside the shell.
2. Arms. With the trunk raised and the hands left where the deep bow put them, the elbows had to bend ~90 degrees and
   went out to the sides (chicken wings). Each frame, from the (eased) shoulders: the wrist goes to the point on the front
   and outer side of its thigh that an arm at REACH of its length meets (sliding down the thigh as the trunk bends), and
   the elbow bends back and a little out, never sideways; the crease faces forward. Hands keep their local turn (fix_mocap_twist's
   straight wrist), twist bones are left as they are. Recomputed from the shoulders and thighs each run: idempotent.

Perforce: p4 edit the two assets first (P4CLIENT=joey-desktop). Log: Saved/Logs/fix_bow_arms.txt.
"""
import math
import sys
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
FOLDER = "/Game/Animation/Mocap"
CLIPS = ("AS_Mocap_Bow", "AS_Mocap_Bow_Mirror")
DRY = "dry" in sys.argv[1:]
EAL = unreal.EditorAssetLibrary
AL = unreal.AnimationLibrary
LOCAL, WORLD = unreal.AnimPoseSpaces.LOCAL, unreal.AnimPoseSpaces.WORLD
LOG = open(f"{REPO}/Saved/Logs/fix_bow_arms.txt", "w", encoding="utf-8")

MAX_LEAN = 27.0          # degrees: the deepest trunk lean kept (the earlier soften_bow pass's result)
SPINE = ("spine_01", "spine_02", "spine_03", "spine_04", "spine_05")
REACH = 0.975            # of the arm's length, shoulder to wrist: about 25 degrees of elbow bend
THIGH_OUT = 11.0         # cm: the wrist off the thigh bone's line, outward (the outer side of the thigh: arms along the protector's sides)
THIGH_FRONT = 2.0
ELBOW_OUT = 0.5          # the elbow bends back (-Y) and this much out to the side
ARMS = (("upperarm_l", "lowerarm_l", "hand_l", "thigh_l", "calf_l", "thigh_r", 1.0),
        ("upperarm_r", "lowerarm_r", "hand_r", "thigh_r", "calf_r", "thigh_l", -1.0))
FWD = (0.0, 1.0, 0.0)    # the fighter faces the mesh's +Y; the fighter's left is +X


def log(*parts):
    LOG.write(" ".join(str(p) for p in parts) + "\n")
    LOG.flush()


def add(a, b): return tuple(x + y for x, y in zip(a, b))
def sub(a, b): return tuple(x - y for x, y in zip(a, b))
def mul(a, s): return tuple(x * s for x in a)
def dot(a, b): return sum(x * y for x, y in zip(a, b))
def cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
def length(a): return math.sqrt(dot(a, a))
def unit(a):
    n = length(a)
    return mul(a, 1.0 / n) if n > 1e-9 else a
def perp(v, axis): return sub(v, mul(axis, dot(v, axis)))


def qmul(a, b):
    return (a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3],
            a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2],
            a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1],
            a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0])


def qinv(a): return (a[0], -a[1], -a[2], -a[3])
def qrot(q, v): return qmul(qmul(q, (0.0,) + tuple(v)), qinv(q))[1:]


def slerp(a, b, t):
    d = dot(a, b)
    if d < 0:
        b, d = tuple(-x for x in b), -d
    if d > 0.9995:
        q = tuple(x + (y - x) * t for x, y in zip(a, b))
    else:
        th = math.acos(d)
        s = math.sin(th)
        q = tuple(x * math.sin((1 - t) * th) / s + y * math.sin(t * th) / s for x, y in zip(a, b))
    return unit(q)


def q_from_m(m):
    t = m[0][0] + m[1][1] + m[2][2]
    if t > 0:
        s = math.sqrt(t + 1.0) * 2
        return (0.25 * s, (m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s)
    if m[0][0] > m[1][1] and m[0][0] > m[2][2]:
        s = math.sqrt(1.0 + m[0][0] - m[1][1] - m[2][2]) * 2
        return ((m[2][1] - m[1][2]) / s, 0.25 * s, (m[0][1] + m[1][0]) / s, (m[0][2] + m[2][0]) / s)
    if m[1][1] > m[2][2]:
        s = math.sqrt(1.0 + m[1][1] - m[0][0] - m[2][2]) * 2
        return ((m[0][2] - m[2][0]) / s, (m[0][1] + m[1][0]) / s, 0.25 * s, (m[1][2] + m[2][1]) / s)
    s = math.sqrt(1.0 + m[2][2] - m[0][0] - m[1][1]) * 2
    return ((m[1][0] - m[0][1]) / s, (m[0][2] + m[2][0]) / s, (m[1][2] + m[2][1]) / s, 0.25 * s)


def frame_rotation(axis_l, front_l, axis_w, front_w):
    """The rotation taking the local frame (axis_l, front_l) onto the world frame (axis_w, front_w)."""
    a1, f1 = unit(axis_l), unit(perp(front_l, unit(axis_l)))
    a2, f2 = unit(axis_w), unit(perp(front_w, unit(axis_w)))
    s1, s2 = cross(a1, f1), cross(a2, f2)
    m = [[a2[i] * a1[j] + f2[i] * f1[j] + s2[i] * s1[j] for j in range(3)] for i in range(3)]
    return unit(q_from_m(m))


def q_of(xf):
    r = xf.rotation
    return (r.w, r.x, r.y, r.z)


def loc(xf):
    t = xf.translation
    return (t.x, t.y, t.z)


def uquat(q): return unreal.Quat(q[1], q[2], q[3], q[0])


def poses(anim):
    n = AL.get_num_keys(anim)
    T = anim.get_play_length()
    opts = unreal.AnimPoseEvaluationOptions()
    return [unreal.AnimPoseExtensions.get_anim_pose_at_time(anim, min(T, T * i / max(n - 1, 1)), opts) for i in range(n)]


def lean(pose):
    g = lambda b: loc(unreal.AnimPoseExtensions.get_bone_pose(pose, b, WORLD))
    v = unit(sub(g("neck_01"), g("pelvis")))
    return math.degrees(math.acos(max(-1.0, min(1.0, v[2]))))


def write(anim, tracks, label):
    ctrl = anim.controller
    ctrl.open_bracket(unreal.Text(label), False)
    for b, (p, r, s) in tracks.items():
        ctrl.set_bone_track_keys(b, p, r, s, False)
    ctrl.close_bracket(False)


def soften(anim, ps):
    leans = [lean(p) for p in ps]
    deep, start = max(leans), leans[0]
    if deep <= MAX_LEAN + 0.5:
        log(f"  lean {start:.0f} at the start, {deep:.1f} at the deepest: shallow enough, left as it is")
        return False
    k = (MAX_LEAN - start) / max(deep - start, 1e-3)
    base = {b: q_of(unreal.AnimPoseExtensions.get_bone_pose(ps[0], b, LOCAL)) for b in SPINE}
    tracks = {b: ([], [], []) for b in SPINE}
    for p in ps:
        for b in SPINE:
            x = unreal.AnimPoseExtensions.get_bone_pose(p, b, LOCAL)
            tracks[b][0].append(x.translation)
            tracks[b][1].append(uquat(slerp(base[b], q_of(x), k)))
            tracks[b][2].append(x.scale3d)
    log(f"  lean {start:.0f} at the start, {deep:.1f} at the deepest -> spine keeps {k:.2f} of its bend")
    if not DRY:
        write(anim, tracks, "Soften the bow")
    return True


def arm_frames(ref):
    out = {}
    for upper, lower, hand, *_ in ARMS:
        for bone, child in ((upper, lower), (lower, hand)):
            rq = q_of(unreal.AnimPoseExtensions.get_bone_pose(ref, bone, WORLD))
            axis_w = unit(sub(loc(unreal.AnimPoseExtensions.get_bone_pose(ref, child, WORLD)),
                              loc(unreal.AnimPoseExtensions.get_bone_pose(ref, bone, WORLD))))
            out[bone] = (qrot(qinv(rq), axis_w), qrot(qinv(rq), unit(perp(FWD, axis_w))))
    return out


def fix_arms(anim, ps, frames):
    bones = [b for a in ARMS for b in a[:3]]
    tracks = {b: ([], [], []) for b in bones}
    worst = {a[1]: [0.0, 0.0] for a in ARMS}   # elbow bend: before (most) and after (most)
    for p in ps:
        get = lambda b: unreal.AnimPoseExtensions.get_bone_pose(p, b, WORLD)
        for upper, lower, hand, thigh, calf, other, side in ARMS:
            sh, el, wr = loc(get(upper)), loc(get(lower)), loc(get(hand))
            lu, ll = length(sub(el, sh)), length(sub(wr, el))
            before = math.degrees(math.acos(max(-1.0, min(1.0, dot(unit(sub(el, sh)), unit(sub(wr, el)))))))
            hip, knee = loc(get(thigh)), loc(get(calf))
            along = unit(sub(knee, hip))
            outward = unit(perp(sub(hip, loc(get(other))), along))
            front = unit(perp(FWD, along))
            on = lambda t: add(add(hip, mul(sub(knee, hip), t)), add(mul(outward, THIGH_OUT), mul(front, THIGH_FRONT)))
            reach = REACH * (lu + ll)
            lo, hi = 0.0, 1.25
            if length(sub(on(lo), sh)) >= reach:
                goal = on(lo)
            elif length(sub(on(hi), sh)) <= reach:
                goal = on(hi)
            else:
                for _ in range(30):
                    mid = (lo + hi) / 2
                    lo, hi = (mid, hi) if length(sub(on(mid), sh)) < reach else (lo, mid)
                goal = on((lo + hi) / 2)
            line = unit(sub(goal, sh))
            d = min(length(sub(goal, sh)), reach)
            pole = unit(perp((side * ELBOW_OUT, -1.0, 0.0), line))     # elbow back and a little out
            a_ = (lu * lu - ll * ll + d * d) / (2 * d)
            el = add(add(sh, mul(line, a_)), mul(pole, math.sqrt(max(0.0, lu * lu - a_ * a_))))
            wr = add(sh, mul(line, d))
            au, al = unit(sub(el, sh)), unit(sub(wr, el))
            crease = mul(pole, -1.0)   # the inside of the elbow faces forward
            qu = frame_rotation(frames[upper][0], frames[upper][1], au, crease)
            ql = frame_rotation(frames[lower][0], frames[lower][1], al, crease)
            after = math.degrees(math.acos(max(-1.0, min(1.0, dot(au, al)))))
            worst[lower][0] = max(worst[lower][0], before)
            worst[lower][1] = max(worst[lower][1], after)
            pw = q_of(get(upper.replace("upperarm", "clavicle")))
            xu, xl, xh = (unreal.AnimPoseExtensions.get_bone_pose(p, b, LOCAL) for b in (upper, lower, hand))
            for b, x, q in ((upper, xu, qmul(qinv(pw), qu)), (lower, xl, qmul(qinv(qu), ql)), (hand, xh, q_of(xh))):
                tracks[b][0].append(x.translation)
                tracks[b][1].append(uquat(q))
                tracks[b][2].append(x.scale3d)
    for lower, (b, a) in worst.items():
        log(f"  {lower}: most elbow bend {b:.0f} deg -> {a:.0f} deg")
    if not DRY:
        write(anim, tracks, "Bow arms on the thighs")


try:
    for name in CLIPS:
        anim = EAL.load_asset(f"{FOLDER}/{name}")
        if not isinstance(anim, unreal.AnimSequence):
            log(name, "no such clip")
            continue
        log(name)
        ref = unreal.AnimPoseExtensions.get_reference_pose(anim.get_skeleton())
        # part of the lean is the pelvis's tilt, which the spine's ease leaves: ease again until it is shallow enough
        for _ in range(1 if DRY else 4):
            if not soften(anim, poses(anim)) or DRY:
                break
            log(f"  deepest lean now {max(lean(p) for p in poses(anim)):.1f}")
        fix_arms(anim, poses(anim), arm_frames(ref))
        if not DRY and not EAL.save_asset(f"{FOLDER}/{name}", only_if_is_dirty=False):
            log(name, "SAVE FAILED (read-only? p4 edit it first)")
    log("DONE")
except Exception:
    log("ERROR\n" + traceback.format_exc())
finally:
    LOG.close()
    if "quit" in sys.argv[1:]:
        unreal.SystemLibrary.quit_editor()
