"""Bring the Mixed and Cross guards' cross-body forearm down to belly height, in front of the chest protector.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/lower_guard_arm.py [Clip ...] [dry] quit"

In the WT Mixed guard the rear arm lies across the lower trunk, the forearm level at the belly in front of the
protector, the other hand high by the face; in the Cross guard the forearm lies across the belly too (the reference
footage). The captured clips (AS_Mocap_Guard_Mixed and AS_Mocap_Guard_Cross, and their _Mirror) hold that forearm
across the middle of the chest, some 19 cm inside the protector the fighters now wear, so in game the arm contact could
only push it up the front of the protector to the collarbones.

Per frame, for the cross-body arm (the one whose hand reaches furthest past the centre line), in the torso frame (Up from spine_03 to spine_05,
Lateral from clavicle_l to clavicle_r, Forward square to both, the fighter's +Y):
  - the hand goes down to BELLY below spine_04, out to at least FRONT from the spine axis and across to
    just past the centre line (HAND_ACROSS); the change is the same every frame (worked out on the first frame), so the clip's own motion stays;
  - shoulder (upperarm), elbow and hand are re-solved as a two-bone chain to it: bone lengths kept, the elbow bending
    the way it did;
  - the upper arm, forearm and hand turn by the change; the hand keeps its grip on the forearm, the forearm's twist
    bones (set by fix_mocap_twist.py) stay as they were.
In the Mixed clips the lead arm (the other one) then goes low and forward too, its hand low in front of the hip, past the
protector (LEAD_TARGET), the same offset every frame, as the user asked from the reference footage
(2026-12-06); the clavicle is left alone.
Writes the upper arm, forearm and hand tracks and saves (Perforce: check the assets out first). With `dry` it only
reports. A clip whose hand is already within 1 cm of its target is left alone, so running it again is safe; the mocap
import (import_mocap_takes.py) runs it on these clips whenever it re-imports them. Log: Saved/Logs/lower_guard_arm.txt.
"""
import math
import sys
import traceback

import unreal

FOLDER = "/Game/Animation/Mocap"
DEFAULT_CLIPS = [f"AS_Mocap_{c}{m}" for c in (
    "Guard_Mixed", "GuardChange_LowToMixed", "GuardChange_MixedToLow",
    "Guard_Cross", "GuardChange_LowToCross", "GuardChange_CrossToLow", "GuardChange_HighToCross", "GuardChange_CrossToHigh")
    for m in ("", "_Mirror")]
CLIPS = [a for a in sys.argv[1:] if a not in ("dry", "quit")] or DEFAULT_CLIPS


LOWERED = ("Mixed", "Cross")   # the guards whose cross-body forearm goes across the belly
LEAD_LOW = ("Mixed",)          # the guards whose lead hand goes low and forward (user, 2026-12-06, from the reference footage)
LEAD_TARGET = (14.0, -15.0, 26.0)   # cm from spine_04: out to its own side, down, forward (past the protector's front)


def lowered_end(name):
    """Where name is in a lowered guard: "all" (the guard's own clip), "end" (a change into one), "start" (a change out
    of one) or None."""
    if "GuardChange_" not in name:
        return "all" if any(f"Guard_{g}" in name for g in LOWERED) else None
    pair = name.split("GuardChange_")[1].split("_")[0]
    src, dst = pair.split("To")
    return "end" if dst in LOWERED else "start" if src in LOWERED else None


def weight(name, u):
    """How much of the change at u (0..1 through the clip): all of it in the guard; in a guard change, eased in towards
    the lowered guard's end, so the change meets the edited guard."""
    s = lambda x: x * x * (3 - 2 * x)
    end = lowered_end(name)
    if end == "end":
        return s(min(1.0, max(0.0, (u - 0.25) / 0.65)))
    if end == "start":
        return 1.0 - s(min(1.0, max(0.0, (u - 0.1) / 0.65)))
    return 1.0
DRY = "dry" in sys.argv[1:]
BELLY = 10.0     # cm below spine_04: the forearm's height
FRONT = 21.0     # cm from the spine axis: the wrist this far forward (the game slides the forearm the last cm out)
HAND_ACROSS = 4.0  # cm past the centre line, towards the other side: the hand across the belly
PROTRACT, SHOULDER_DROP = 8.0, 2.0   # cm: the shoulder rounds forward and down (the clavicle turns), as a fighter's does
EAL = unreal.EditorAssetLibrary
WORLD, LOCAL = unreal.AnimPoseSpaces.WORLD, unreal.AnimPoseSpaces.LOCAL
LOG = open("D:/Open-Stance-Gyeorugi/Saved/Logs/lower_guard_arm.txt", "w", encoding="utf-8")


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


def qmul(a, b):
    return (a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3],
            a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2],
            a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1],
            a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0])


def qinv(a): return (a[0], -a[1], -a[2], -a[3])


def q_between(a, b):
    """The shortest rotation taking direction a to direction b (w, x, y, z)."""
    a, b = unit(a), unit(b)
    c = cross(a, b)
    w = 1.0 + dot(a, b)
    if w < 1e-8:
        axis = unit(cross(a, (1.0, 0.0, 0.0)) if abs(a[0]) < .9 else cross(a, (0.0, 1.0, 0.0)))
        return (0.0,) + axis
    n = math.sqrt(w * w + dot(c, c))
    return (w / n, c[0] / n, c[1] / n, c[2] / n)


def q_of(xf):
    r = xf.rotation
    return (r.w, r.x, r.y, r.z)


def loc(xf):
    t = xf.translation
    return (t.x, t.y, t.z)


def frame(get):
    up = unit(sub(loc(get("spine_05")), loc(get("spine_03"))))
    lat = sub(loc(get("clavicle_r")), loc(get("clavicle_l")))
    lat = unit(sub(lat, mul(up, dot(lat, up))))
    fwd = unit(cross(up, lat))
    if fwd[1] < 0:
        fwd = mul(fwd, -1.0)
    return loc(get("spine_04")), up, lat, fwd


def two_bone(s, h, l1, l2, pole):
    """Elbow position for shoulder s and hand h with bone lengths l1, l2, bending toward pole."""
    d = sub(h, s)
    dist = min(length(d), 0.999 * (l1 + l2))
    axis = unit(d)
    a = (l1 * l1 - l2 * l2 + dist * dist) / (2 * dist)
    r = math.sqrt(max(l1 * l1 - a * a, 0.0))
    side = unit(sub(pole, mul(axis, dot(pole, axis))))
    return add(add(s, mul(axis, a)), mul(side, r)), add(s, mul(axis, dist))


def fix(name):
    anim = EAL.load_asset(f"{FOLDER}/{name}")
    if not anim:
        log("missing", name)
        return False
    nkeys = unreal.AnimationLibrary.get_num_keys(anim)
    length_s = anim.get_play_length()
    opts = unreal.AnimPoseEvaluationOptions()
    # The offset is worked out where the clip is in the lowered guard: its start, or the end of a change into it.
    pose0 = unreal.AnimPoseExtensions.get_anim_pose_at_time(anim, length_s if lowered_end(name) == "end" else 0.0, opts)
    g0 = lambda b: unreal.AnimPoseExtensions.get_bone_pose(pose0, b, WORLD)
    # The cross-body arm: its hand reaches furthest past the centre line, to the other side.
    o_, up_, lat_, fwd_ = frame(g0)
    across = {sd: dot(sub(loc(g0("hand_" + sd)), o_), lat_) * (1.0 if sd == "l" else -1.0) for sd in "lr"}
    side = max(across, key=across.get)
    upper, lower, hand, clav = f"upperarm_{side}", f"lowerarm_{side}", f"hand_{side}", f"clavicle_{side}"
    # The offset, from the first frame, in the torso frame: down to the belly, out past the protector.
    o, up, lat, fwd = frame(g0)
    h = sub(loc(g0(hand)), o)
    du = -BELLY - dot(h, up)
    hq = (dot(h, lat), dot(h, fwd))
    df = max(0.0, FRONT - hq[1])
    dl = HAND_ACROSS * (1.0 if side == "l" else -1.0) - hq[0]    # across the belly: the hand just past the centre line
    sh = sub(loc(g0(upper)), o)
    log(f"{name}: arm {side}, shoulder lat {dot(sh, lat):.1f} up {dot(sh, up):.1f} fwd {dot(sh, fwd):.1f}; hand lat {hq[0]:.1f} up {dot(h, up):.1f} fwd {hq[1]:.1f} -> down {-du:.1f}, out {df:.1f}, across {dl:.1f}")
    # Already lowered (a second run, or a clip the import has just run this on): the hand is where it goes, and the
    # shoulder's roll would be added again, so it is left alone.
    if length((du, df, dl)) < 1.0:
        log(f"{name}: already lowered, left as it is")
    elif not write(anim, name, side, du, df, dl, PROTRACT, SHOULDER_DROP):
        return False
    return lower_lead(name, anim, "r" if side == "l" else "l") if any(g in name for g in LEAD_LOW) else True


def hand_in_torso(anim, t, side):
    pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(anim, t, unreal.AnimPoseEvaluationOptions())
    get = lambda b: unreal.AnimPoseExtensions.get_bone_pose(pose, b, WORLD)
    o, up, lat, fwd = frame(get)
    h = sub(loc(get("hand_" + side)), o)
    return dot(h, lat), dot(h, up), dot(h, fwd)


def lower_lead(name, anim, side):
    """The Mixed guard's lead hand goes low and forward (the reference footage: the lead arm low in front of the hip,
    the rear forearm across the belly): to LEAD_TARGET in the torso frame, the same offset every frame."""
    tl = LEAD_TARGET[0] * (-1.0 if side == "l" else 1.0)
    tu, tf = LEAD_TARGET[1], LEAD_TARGET[2]
    t0 = anim.get_play_length() if lowered_end(name) == "end" else 0.0
    hl, hu, hf = hand_in_torso(anim, t0, side)
    du, df, dl = tu - hu, tf - hf, tl - hl
    log(f"{name}: lead arm {side}: hand lat {hl:.1f} up {hu:.1f} fwd {hf:.1f} -> lat {tl:.1f} up {tu:.1f} fwd {tf:.1f}")
    if length((du, df, dl)) < 1.0:
        log(f"{name}: lead already lowered, left as it is")
        return True
    return write(anim, name, side, du, df, dl, 0.0, 0.0)


def write(anim, name, side, du, df, dl, protract, drop):
    """Moves side's hand by (du up, df forward, dl lateral) in the torso frame every frame (weighted for guard changes),
    the clavicle rounding the shoulder forward by protract and down by drop, re-solves the arm and saves."""
    nkeys = unreal.AnimationLibrary.get_num_keys(anim)
    length_s = anim.get_play_length()
    opts = unreal.AnimPoseEvaluationOptions()
    upper, lower, hand, clav = f"upperarm_{side}", f"lowerarm_{side}", f"hand_{side}", f"clavicle_{side}"
    tracks = {b: ([], [], []) for b in (clav, upper, lower, hand)}
    worst = 0.0
    for i in range(nkeys):
        t = min(length_s, length_s * i / max(nkeys - 1, 1))
        pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(anim, t, opts)
        get = lambda b: unreal.AnimPoseExtensions.get_bone_pose(pose, b, WORLD)
        o, up, lat, fwd = frame(get)
        c, s0, e0, h0 = loc(get(clav)), loc(get(upper)), loc(get(lower)), loc(get(hand))
        l1, l2 = length(sub(e0, s0)), length(sub(h0, e0))
        w = weight(name, t / max(length_s, 1e-6))
        target = add(add(add(h0, mul(up, du * w)), mul(fwd, df * w)), mul(lat, dl * w))
        # the clavicle turns the shoulder forward and down; the arm goes with it
        qc = q_between(sub(s0, c), add(sub(s0, c), mul(sub(mul(fwd, protract), mul(up, drop)), w)))
        s = add(c, qrot(qc, sub(s0, c)))
        e = add(s, qrot(qc, sub(e0, s0)))
        hpos = add(e, qrot(qc, sub(h0, e0)))
        old_line = unit(sub(hpos, s))
        pole = sub(e, add(s, mul(old_line, dot(sub(e, s), old_line))))
        e2, h2 = two_bone(s, target, l1, l2, pole if length(pole) > 1e-3 else mul(lat, -1.0 if side == "l" else 1.0))
        worst = max(worst, length(sub(h2, target)))
        q1 = qmul(q_between(sub(e, s), sub(e2, s)), qc)
        q2 = q_between(qrot(q1, sub(h0, e0)), sub(h2, e2))
        cl_w = qmul(qc, q_of(get(clav)))
        up_w = qmul(q1, q_of(get(upper)))
        lo_w = qmul(q2, qmul(q1, q_of(get(lower))))
        ha_w = qmul(q2, qmul(q1, q_of(get(hand))))
        par_w = q_of(get("spine_05"))
        locals_ = {clav: qmul(qinv(par_w), cl_w), upper: qmul(qinv(cl_w), up_w), lower: qmul(qinv(up_w), lo_w), hand: qmul(qinv(lo_w), ha_w)}
        for b, ql in locals_.items():
            old = unreal.AnimPoseExtensions.get_bone_pose(pose, b, LOCAL)
            tracks[b][0].append(unreal.Vector(old.translation.x, old.translation.y, old.translation.z))
            tracks[b][1].append(unreal.Quat(ql[1], ql[2], ql[3], ql[0]))
            tracks[b][2].append(unreal.Vector(old.scale3d.x, old.scale3d.y, old.scale3d.z))
    log(f"{name}: {nkeys} keys, arm length {l1:.1f}+{l2:.1f}, hand short of its target by at most {worst:.1f} cm")
    if DRY:
        return True
    ctrl = anim.controller
    ctrl.open_bracket(unreal.Text("Lower guard arm"), False)
    for b, (p, r, sc) in tracks.items():
        ctrl.set_bone_track_keys(b, p, r, sc, False)
    ctrl.close_bracket(False)
    if not EAL.save_asset(f"{FOLDER}/{name}", only_if_is_dirty=False):
        log(name, "SAVE FAILED (read-only? check it out in Perforce)")
        return False
    return True


def qrot(q, v):
    p = qmul(qmul(q, (0.0,) + tuple(v)), qinv(q))
    return p[1:]


def run(clips):
    """Lowers the guard arm in each of clips that is not lowered yet (Tools/Unreal/import_mocap_takes.py calls this after
    a re-import, which brings back the captured arm)."""
    return all([fix(c) for c in clips])


if __name__ == "__main__":
    try:
        log("DONE" if run(CLIPS) else "SOME FAILED")
    except Exception:
        log("ERROR\n" + traceback.format_exc())
    finally:
        LOG.close()
        if "quit" in sys.argv[1:]:
            unreal.SystemLibrary.quit_editor()
