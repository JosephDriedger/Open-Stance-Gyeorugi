"""Take the wrung roll out of the knees and elbows of the captured clips (/Game/Animation/Mocap/AS_Mocap_*).

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/fix_mocap_twist.py [Clip ...] [dry] quit"

The MotionBuilder retarget leaves each shin rolled 40-60 degrees about its own length against the thigh and each
forearm 90-180 degrees against the upper arm (Tools/Unreal/check_mocap_twist.py): the knee and elbow, which are hinges,
read as wrung round, the knee points off the toes and the foot looks rolled. The joints' positions are right; only the
bones' roll is not. Per frame, from the clip's own pose, this rebuilds:
  legs  thigh and calf as a hinge from the hip to the ankle where it was, the knee bending toward the toes on a
        standing leg (the captured bend on a lifted one), its front (the kneecap) toward that bend; the foot
        keeps the world rotation it had, so the feet land and point exactly as captured;
  arms  upper arm and forearm as a hinge about the elbow's bend (the crease toward the side the forearm folds to), or,
        with the arm near straight, the roll the upper arm had; the hand keeps its world rotation.
The hand's turn about the forearm (pronation) and the foot's about the shin are then spread along the forearm and calf
twist bones by where each sits between the joints, as the MetaHuman rig does, so the skin turns along the limb instead
of wringing at the elbow, wrist, knee or ankle.
Every joint stays where it was (bone lengths are untouched). The fingers, which the capture has no markers for, are open
(15% of the closed fist the placeholder techniques use, AS_Placeholder_Stance) except in the High and Mixed guards and
joon-bi, which are fists; guard changes open or close the hands over the change (hand_schedule). The
wrists are straight, each hand turned about its forearm by the clip's pronation (PRONATION) along the twist bones. A bone's "front" in its own frame is where the fighter's
forward (+Y) lies in the reference pose. Writes the tracks back and saves (Perforce: check the assets out first).
With `dry` it only reports how much it would change. Log: Saved/Logs/fix_mocap_twist.txt.
"""
import math
import sys
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
FOLDER = "/Game/Animation/Mocap"
LOG = open(f"{REPO}/Saved/Logs/fix_mocap_twist.txt", "w", encoding="utf-8")
ARGS = [a for a in sys.argv[1:] if a not in ("quit", "dry") and not a.startswith("sign=")]
DRY = "dry" in sys.argv[1:]
EAL = unreal.EditorAssetLibrary
LOCAL, WORLD = unreal.AnimPoseSpaces.LOCAL, unreal.AnimPoseSpaces.WORLD


def log(*parts):
    LOG.write(" ".join(str(p) for p in parts) + "\n")
    LOG.flush()


# ---- small vector / quaternion / matrix helpers (tuples) ----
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
def smooth(x):
    x = max(0.0, min(1.0, x))
    return x * x * (3 - 2 * x)


def q_of(xf):
    r = xf.rotation
    return (r.w, r.x, r.y, r.z)


def qmul(a, b):
    return (a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3],
            a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2],
            a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1],
            a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0])


def qinv(a): return (a[0], -a[1], -a[2], -a[3])


def qrot(q, v):
    p = qmul(qmul(q, (0.0,) + tuple(v)), qinv(q))
    return p[1:]


def qaxis(axis, ang):
    s = math.sin(ang / 2)
    return (math.cos(ang / 2), axis[0] * s, axis[1] * s, axis[2] * s)


def q_from_m(m):
    """Rotation matrix (rows) to quaternion (w, x, y, z)."""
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
    # R = [a2 f2 s2] [a1 f1 s1]^T
    m = [[a2[i] * a1[j] + f2[i] * f1[j] + s2[i] * s1[j] for j in range(3)] for i in range(3)]
    q = q_from_m(m)
    n = math.sqrt(sum(c * c for c in q))
    return tuple(c / n for c in q)


def twist_about(q, axis):
    p = q[1] * axis[0] + q[2] * axis[1] + q[3] * axis[2]
    return 2 * math.atan2(p, q[0])


# ---- the limbs ----
LEGS = [("thigh_l", "calf_l", "foot_l", "ball_l", "pelvis"), ("thigh_r", "calf_r", "foot_r", "ball_r", "pelvis")]
ARMS = [("upperarm_l", "lowerarm_l", "hand_l", "clavicle_l"), ("upperarm_r", "lowerarm_r", "hand_r", "clavicle_r")]
FWD = (0.0, 1.0, 0.0)   # the fighter faces the mesh's +Y


def local_frames(ref):
    """Per bone, in its own frame: its length axis (toward the child) and its front (the fighter's forward in the ref)."""
    out = {}
    pairs = [(t, c) for t, c, _, _, _ in LEGS] + [(c, f) for _, c, f, _, _ in LEGS] + [(u, l) for u, l, _, _ in ARMS] + [(l, h) for _, l, h, _ in ARMS]
    for bone, child in pairs:
        rq = q_of(unreal.AnimPoseExtensions.get_bone_pose(ref, bone, WORLD))
        axis_w = unit(sub(loc(unreal.AnimPoseExtensions.get_bone_pose(ref, child, WORLD)), loc(unreal.AnimPoseExtensions.get_bone_pose(ref, bone, WORLD))))
        front_w = unit(perp(FWD, axis_w))
        out[bone] = (qrot(qinv(rq), axis_w), qrot(qinv(rq), front_w))
    return out


def loc(xf):
    t = xf.translation
    return (t.x, t.y, t.z)


def hip_raise_limit(pose):
    """The most the pelvis can rise (cm) before a leg straightens past LEG_REACH, with the feet where they are."""
    get = lambda b: loc(unreal.AnimPoseExtensions.get_bone_pose(pose, b, WORLD))
    out = 1e9
    for thigh, calf, foot, _, _ in LEGS:
        hip, knee, ank = get(thigh), get(calf), get(foot)
        L = LEG_REACH * (length(sub(knee, hip)) + length(sub(ank, knee)))
        h2 = (hip[0] - ank[0]) ** 2 + (hip[1] - ank[1]) ** 2
        if L * L <= h2:
            return 0.0
        out = min(out, math.sqrt(L * L - h2) - (hip[2] - ank[2]))
    return max(0.0, out)


def fix_pose(pose, frames, dz=0.0, t=0.0):
    """New world rotations for the limb bones of one pose: {bone: q}, plus the hand/foot world rotations to keep.
    dz raises the pelvis: each leg is re-solved from the raised hip to the ankle where it was."""
    get = lambda b: unreal.AnimPoseExtensions.get_bone_pose(pose, b, WORLD)
    new = {}
    for thigh, calf, foot, ball, _ in LEGS:
        hip0, knee0, ank = loc(get(thigh)), loc(get(calf)), loc(get(foot))
        hip = add(hip0, (0.0, 0.0, dz))
        lt, lc = length(sub(knee0, hip0)), length(sub(ank, knee0))
        line0 = unit(sub(ank, hip0))
        pole = perp(sub(knee0, hip0), line0)
        line = unit(sub(ank, hip))
        d = min(length(sub(ank, hip)), 0.9995 * (lt + lc))
        # a knee tracks over its toes: on a standing leg the knee bends toward where the foot points (the retarget bowed
        # the knees outward toward the knee markers on the outside of the knee); on a lifted leg (chamber, spin), where
        # the toes say nothing about the knee, the captured bend is kept
        toes_p = perp(sub(loc(get(ball)), ank), line)
        cap = unit(perp(pole, line)) if length(pole) > 1e-6 else unit(toes_p)
        wt = smooth((abs(line[2]) - 0.5) / 0.3)
        pole = unit(add(mul(unit(toes_p), wt), mul(cap, 1 - wt))) if length(toes_p) > 1e-6 else cap
        a = (lt * lt - lc * lc + d * d) / (2 * d)
        knee = add(add(hip, mul(line, a)), mul(pole, math.sqrt(max(0.0, lt * lt - a * a))))
        at, ac = unit(sub(knee, hip)), unit(sub(ank, knee))
        bendv = perp(sub(knee, hip), line)
        bend = length(bendv)
        toes = unit(perp(sub(loc(get(ball)), ank), line))
        w = smooth((bend - 1.0) / 3.0)   # cm off the hip-ankle line: under 1 cm the toes decide, over 4 cm the bend
        front = unit(add(mul(unit(bendv), w), mul(toes, 1 - w))) if bend > 1e-6 else toes
        if dot(front, toes) < -0.2 and w < 1:   # never let the straight-leg fallback flip the knee backwards
            front = toes
        qt = frame_rotation(frames[thigh][0], frames[thigh][1], at, front)
        qc = frame_rotation(frames[calf][0], frames[calf][1], ac, front)
        new[thigh], new[calf] = qt, qc
        new[foot] = q_of(get(foot))   # the foot keeps its captured world rotation
    for upper, lower, hand, _ in ARMS:
        sh, el, wr = loc(get(upper)), loc(get(lower)), loc(get(hand))
        tgt, wfn = frames.get("_hand_target"), frames.get("_hand_target_w")
        w_t = wfn(t) if wfn else 0.0
        if tgt and w_t > 0:
            side = 1.0 if hand.endswith("_l") else -1.0     # the fighter's left is +X here, forward +Y
            pel = loc(get("pelvis"))
            goal = (pel[0] + side * tgt[0], pel[1] + tgt[1], pel[2] + tgt[2])
            lu, ll = length(sub(el, sh)), length(sub(wr, el))
            goal = add(mul(wr, 1 - w_t), mul(goal, w_t))
            line = unit(sub(goal, sh))
            d = min(length(sub(goal, sh)), 0.98 * (lu + ll))
            pole = unit(perp(add(mul(unit(perp(sub(el, sh), line)), 1 - w_t), mul((side * 0.5, -1.0, 0.0), w_t)), line))
            wr = add(sh, mul(line, d))
            a_ = (lu * lu - ll * ll + d * d) / (2 * d)
            el = add(add(sh, mul(line, a_)), mul(pole, math.sqrt(max(0.0, lu * lu - a_ * a_))))
        if frames.get("_hang_arms"):
            # arms that hung straight in the capture: reach the hand down the same line to near the full arm length,
            # the elbow bending in the plane it already bent in (the retarget had them folded onto the hips)
            lu, ll = length(sub(el, sh)), length(sub(wr, el))
            line = unit(sub(wr, sh))
            pole = perp(sub(el, sh), line)
            d = HANG_REACH * (lu + ll)
            wr = add(sh, mul(line, d))
            a_ = (lu * lu - ll * ll + d * d) / (2 * d)
            el = add(add(sh, mul(line, a_)), mul(unit(pole) if length(pole) > 1e-6 else (0.0, 0.0, 0.0), math.sqrt(max(0.0, lu * lu - a_ * a_))))
        au, al = unit(sub(el, sh)), unit(sub(wr, el))
        line = unit(sub(wr, sh))
        # the crease is on the side the forearm folds to: away from where the elbow sits off the shoulder-wrist line
        crease = mul(perp(sub(el, sh), line), -1.0)
        bend = length(crease)
        old_front = qrot(q_of(get(upper)), frames[upper][1])
        w = smooth((bend - 1.0) / 3.0)
        front = unit(add(mul(unit(crease), w), mul(unit(perp(old_front, au)), 1 - w))) if bend > 1e-6 else unit(perp(old_front, au))
        qu = frame_rotation(frames[upper][0], frames[upper][1], au, front)
        ql = frame_rotation(frames[lower][0], frames[lower][1], al, front)
        # a fighter's wrist is straight: the hand sits on the forearm as in the bind pose, turned about the forearm by
        # the clip's pronation (the capture's wrist markers were re-stuck mid-session, so its hand roll is not trusted)
        tw = frames["_twist"]
        axis_l = frames[lower][0]
        sgn = frames["_pron_sign"][hand]
        hand_local = qmul(qaxis(axis_l, sgn * math.radians(frames["_pronation"])), tw[hand + "_ref"])
        new[upper], new[lower], new[hand] = qu, ql, qmul(ql, hand_local)
    return new


# Twist bones spread a hand's turn about the forearm (pronation) and a foot's turn about the shin along the limb, as
# the MetaHuman rig does: each takes the share of the turn its place between the joints gives it.
TWIST = [("lowerarm_l", "hand_l", ("lowerarm_twist_01_l", "lowerarm_twist_02_l")), ("lowerarm_r", "hand_r", ("lowerarm_twist_01_r", "lowerarm_twist_02_r")),
         ("calf_l", "foot_l", ("calf_twist_01_l", "calf_twist_02_l")), ("calf_r", "foot_r", ("calf_twist_01_r", "calf_twist_02_r"))]


def twist_setup(ref):
    """Per twist bone: its reference local rotation, the limb axis in its own frame, and its share (0 at the upper joint,
    1 at the lower). Also each end bone's reference local rotation."""
    out = {}
    for upper, end, bones in TWIST:
        ln = length(loc(unreal.AnimPoseExtensions.get_bone_pose(ref, end, LOCAL)))
        axis_u = unit(loc(unreal.AnimPoseExtensions.get_bone_pose(ref, end, LOCAL)))
        for b in bones:
            xf = unreal.AnimPoseExtensions.get_bone_pose(ref, b, LOCAL)
            share = max(0.0, min(1.0, dot(loc(xf), axis_u) / ln))
            out[b] = (q_of(xf), qrot(qinv(q_of(xf)), axis_u), share, upper, end)
        out[end + "_ref"] = q_of(unreal.AnimPoseExtensions.get_bone_pose(ref, end, LOCAL))
        out[end + "_axis"] = qrot(qinv(out[end + "_ref"]), axis_u)
    return out


# Pronation (degrees from the thumb-up handshake turn toward palm-down) per clip: the fighting fist is held near vertical
# (thumb on top, palms facing; turned further, the closed fingers hang under the forearm like a hook), palms in for
# joon-bi, hands hanging neutral at attention and in the bow.
PRONATION = {"Charyeot": 0.0, "Bow": 0.0, "Joonbi": 70.0, "Joonbi_ToGuard": 60.0}
PRONATION_DEFAULT = 10.0


def pronation_signs(ref, frames):
    """Which way about the forearm (+ or -) turns each hand's thumb toward the body's midline (pronation)."""
    out = {}
    W_ = lambda b: unreal.AnimPoseExtensions.get_bone_pose(ref, b, WORLD)
    for _, lower, hand, _ in ARMS:
        side = hand[-1]
        el, wr = loc(W_(lower)), loc(W_(hand))
        axis = unit(sub(wr, el))
        thumb = unit(perp(sub(loc(W_(f"index_metacarpal_{side}")), loc(W_(f"pinky_metacarpal_{side}"))), axis))
        medial = unit(perp((-wr[0], 0.0, 0.0), axis))   # toward the body's centre line (x = 0)
        turned = qrot(qaxis(axis, math.radians(20)), thumb)
        # the same turn expressed about the forearm's own axis in its frame is applied in the bone's frame below
        out[hand] = 1.0 if dot(turned, medial) > dot(thumb, medial) else -1.0
    return out


PARENT = {"thigh_l": "pelvis", "calf_l": "thigh_l", "foot_l": "calf_l", "thigh_r": "pelvis", "calf_r": "thigh_r", "foot_r": "calf_r",
          "upperarm_l": "clavicle_l", "lowerarm_l": "upperarm_l", "hand_l": "lowerarm_l",
          "upperarm_r": "clavicle_r", "lowerarm_r": "upperarm_r", "hand_r": "lowerarm_r"}
ORDER = ["thigh_l", "calf_l", "foot_l", "thigh_r", "calf_r", "foot_r", "upperarm_l", "lowerarm_l", "hand_l", "upperarm_r", "lowerarm_r", "hand_r"]

# The capture has no finger markers, so the hands came through open and splayed. Hands are open (a light curl of the
# closed fist) unless the guard is a fist: the High and Mixed guards are held with fists, the Low and Cross guards open,
# and joon-bi with fists; a guard change opens or closes the hands over its own change (its captured timing in the
# prepared JSON). Footwork, switches and the ceremony's attention and bow are open. (Punches are the placeholder
# technique clips, which key their own fists.)
OPEN = 0.15        # share of the fist an open hand is curled by
FIST_GUARDS = ("High", "Mixed")
FIST_CLIPS = ("Guard_High", "Guard_Mixed", "Joonbi", "Punch_Trunk", "Punch_Lead", "Punch_ClinchBreak")   # punches are fists (user, 2026-11-26)
SESSION = f"{REPO}/Resources/Mocap/Session_2026-11-23/Prepared"


def change_windows():
    """Guard change clip -> (start, end) seconds of the hands moving, from both prepare scripts' JSON."""
    import json
    out = {}
    for f in ("prepared.json", "prepared_takes.json"):
        try:
            clips = json.load(open(f"{SESSION}/{f}", encoding="utf-8"))["clips"]
        except OSError:
            continue
        for c, info in clips.items():
            ev = info.get("change_frames") or info.get("event_frames")
            if ev:
                s0 = info["frames"][0]
                out[c] = ((ev[0] - s0) / 120.0, (ev[1] - s0) / 120.0)
    return out


CHANGES = None


def hand_schedule(name, length):
    """t -> 0 (open) .. 1 (fist) for the clip."""
    global CHANGES
    if CHANGES is None:
        CHANGES = change_windows()
    clip = name[len("AS_Mocap_"):]
    clip = clip[:-len("_Mirror")] if clip.endswith("_Mirror") else clip
    if clip in FIST_CLIPS:
        return lambda t: 1.0
    a = b = None
    if clip.startswith("GuardChange_") and "To" in clip:
        src, dst = clip[len("GuardChange_"):].split("To")
        a, b = float(src in FIST_GUARDS), float(dst in FIST_GUARDS)
    elif clip == "Joonbi_ToGuard":
        a, b = 1.0, 0.0   # joon-bi's fists open into the starting (Low) guard
    if a is None or a == b:
        return (lambda t: a) if a is not None else (lambda t: 0.0)
    t0, t1 = CHANGES.get(clip, (0.3 * length, 0.7 * length))
    return lambda t: a + (b - a) * smooth((t - t0) / max(t1 - t0, 1e-3))


FIST_SOURCE = "/Game/Animation/Moves/Placeholder/AS_Placeholder_Stance"


def slerp_q(a, b, t):
    d = sum(x * y for x, y in zip(a, b))
    if d < 0:
        b, d = tuple(-x for x in b), -d
    if d > 0.9995:
        r = tuple(x + (y - x) * t for x, y in zip(a, b))
    else:
        th = math.acos(d)
        r = tuple((math.sin((1 - t) * th) * x + math.sin(t * th) * y) / math.sin(th) for x, y in zip(a, b))
    n = math.sqrt(sum(x * x for x in r))
    return tuple(x / n for x in r)


def finger_bones():
    return [(f"{f}_{j:02d}_{s}", f, j - 1) for f in ("index", "middle", "ring", "pinky", "thumb") for j in (1, 2, 3) for s in "lr"]


# The character's legs are ~10% longer than the performer's, but the retarget keeps the performer's hip height, so
# every clip crouched (knees 50 degrees bent at attention, 60+ in the guard) and narrow stances folded the knees in.
# The pelvis rises by its height times (HIP_RATIO - 1), never past a leg straightening to LEG_REACH of its length; a
# curve on the clip (HIP_CURVE, the raise in cm) marks it done, so a rerun does not raise it again.
HIP_RATIO = 1.10
# Clips where the performer's arms hung straight at the sides (attention, the bow): the wrist markers sit a full arm's
# length below the shoulders, but the retarget folded the character's elbows 60-70 degrees and put the hands on the hips.
HANG_ARMS = ("Charyeot", "Bow")
HANG_REACH = 0.97
# Joon-bi: the performer held the fists low in front of the thighs (wrist markers ~21 cm to each side, 4-10 cm forward,
# 12 cm below the pelvis centre); the retarget folded the elbows and put the hands on the hip bones. The wrists are
# reached to those places (cm from the pelvis: out to the side, forward, up), elbows hanging back and a little out;
# in Joonbi_ToGuard only until the step into the guard (it then eases back to the captured arms over 0.35 s).
HAND_TARGETS = {"Joonbi": (21.0, 10.0, -12.0), "Joonbi_ToGuard": (21.0, 4.0, -12.0)}
LEG_REACH = 0.995
HIP_CURVE = "MocapHipRaise"


def fix_clip(name, frames_cache):
    anim = EAL.load_asset(f"{FOLDER}/{name}")
    skel = anim.get_skeleton()
    key = skel.get_path_name()
    if key not in frames_cache:
        ref = unreal.AnimPoseExtensions.get_reference_pose(skel)
        frames_cache[key] = local_frames(ref)
        names_ref = [str(n) for n in unreal.AnimPoseExtensions.get_bone_names(ref)]
        frames_cache[key]["_ref_local"] = {b: q_of(unreal.AnimPoseExtensions.get_bone_pose(ref, b, LOCAL))
                                           for b, _, _ in finger_bones() if b in names_ref}
        frames_cache[key]["_twist"] = twist_setup(ref)
        # the tested closed fist the placeholder techniques key on every frame (Tools/Blender/build_placeholder_techniques.py)
        stance = EAL.load_asset(FIST_SOURCE)
        if stance:
            sp = unreal.AnimPoseExtensions.get_anim_pose_at_time(stance, 0.0, unreal.AnimPoseEvaluationOptions())
            sn = [str(n) for n in unreal.AnimPoseExtensions.get_bone_names(sp)]
            fist_bones = [n for n in sn if n.split("_")[0] in ("thumb", "index", "middle", "ring", "pinky") and n[-2:] in ("_l", "_r") and n in names_ref]
            frames_cache[key]["_fist"] = {b: q_of(unreal.AnimPoseExtensions.get_bone_pose(sp, b, LOCAL)) for b in fist_bones}
            for b in fist_bones:
                frames_cache[key]["_ref_local"][b] = q_of(unreal.AnimPoseExtensions.get_bone_pose(ref, b, LOCAL))
            log(f"fist from {FIST_SOURCE}: {len(fist_bones)} finger bones")
        frames_cache[key]["_pron_sign"] = pronation_signs(ref, frames_cache[key])
    frames = frames_cache[key]
    base = name[len("AS_Mocap_"):].replace("_Mirror", "")
    frames["_hand_target"] = HAND_TARGETS.get(base)
    if base == "Joonbi_ToGuard":
        ev = change_windows().get(base, (0.5, 1.3))[0]
        frames["_hand_target_w"] = lambda t, ev=ev: 1.0 - smooth((t - ev) / 0.35)
    else:
        frames["_hand_target_w"] = (lambda t: 1.0) if base in HAND_TARGETS else None
    frames["_hang_arms"] = any(name in (f"AS_Mocap_{c}", f"AS_Mocap_{c}_Mirror") for c in HANG_ARMS)
    frames["_pronation"] = next((v for k, v in PRONATION.items() if name in (f"AS_Mocap_{k}", f"AS_Mocap_{k}_Mirror")), PRONATION_DEFAULT)
    nkeys = unreal.AnimationLibrary.get_num_keys(anim)
    length = anim.get_play_length()
    opts = unreal.AnimPoseEvaluationOptions()
    tw = frames["_twist"]
    twist_bones = [b for b in tw if not b.endswith(("_ref", "_axis"))]
    tracks = {b: ([], [], []) for b in ORDER + twist_bones}
    worst = {b: 0.0 for b in ("calf_l", "calf_r", "lowerarm_l", "lowerarm_r")}
    raised = unreal.AnimationLibrary.does_curve_exist(anim, HIP_CURVE, unreal.RawCurveTrackTypes.RCT_FLOAT)
    dzs = [0.0] * nkeys
    if not raised:
        for i in range(nkeys):
            pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(anim, min(length, length * i / max(nkeys - 1, 1)), opts)
            pz = loc(unreal.AnimPoseExtensions.get_bone_pose(pose, "pelvis", WORLD))[2]
            dzs[i] = min(pz * (HIP_RATIO - 1.0), hip_raise_limit(pose))
        # smooth the limit's corners (5 frames each way), never above any frame's own limit
        sm = []
        for i in range(nkeys):
            win = dzs[max(0, i - 5):i + 6]
            sm.append(min(sum(win) / len(win), min(win) + 0.5 * (sum(win) / len(win) - min(win))))
        dzs = sm
    for i in range(nkeys):
        t = min(length, length * i / max(nkeys - 1, 1))
        pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(anim, t, opts)
        new_w = fix_pose(pose, frames, dzs[i], t)
        new_local = {}
        for b in ORDER:
            pw = new_w.get(PARENT[b])
            if pw is None:
                pw = q_of(unreal.AnimPoseExtensions.get_bone_pose(pose, PARENT[b], WORLD))
            ql = qmul(qinv(pw), new_w[b])
            old = unreal.AnimPoseExtensions.get_bone_pose(pose, b, LOCAL)
            if b in worst:
                d = qmul(qinv(q_of(old)), ql)
                worst[b] = max(worst[b], math.degrees(2 * math.acos(min(1.0, abs(d[0])))))
            pos, sc = old.translation, old.scale3d
            tracks[b][0].append(unreal.Vector(pos.x, pos.y, pos.z))
            tracks[b][1].append(unreal.Quat(ql[1], ql[2], ql[3], ql[0]))
            tracks[b][2].append(unreal.Vector(sc.x, sc.y, sc.z))
            new_local[b] = ql
        # the end bone's turn about the limb, against its reference, shared out along the twist bones
        for b in twist_bones:
            rq, axis_b, share, upper, end = tw[b]
            d = qmul(qinv(tw[end + "_ref"]), new_local[end])
            turn = twist_about(d, tw[end + "_axis"])
            turn = (turn + math.pi) % (2 * math.pi) - math.pi
            q = qmul(rq, qaxis(axis_b, share * turn))
            old = unreal.AnimPoseExtensions.get_bone_pose(pose, b, LOCAL)
            tracks[b][0].append(unreal.Vector(old.translation.x, old.translation.y, old.translation.z))
            tracks[b][1].append(unreal.Quat(q[1], q[2], q[3], q[0]))
            tracks[b][2].append(unreal.Vector(1, 1, 1))
    fist = frames["_fist"]
    closed = hand_schedule(name, length)
    pose0 = unreal.AnimPoseExtensions.get_anim_pose_at_time(anim, 0.0, opts)
    times = [length * i / max(nkeys - 1, 1) for i in range(nkeys)]
    shares = [OPEN + (1.0 - OPEN) * closed(t) for t in times]
    for b in fist:
        p0 = unreal.AnimPoseExtensions.get_bone_pose(pose0, b, LOCAL).translation
        rots = []
        for sh in shares:
            q = slerp_q(frames["_ref_local"].get(b, fist[b]), fist[b], sh)
            rots.append(unreal.Quat(q[1], q[2], q[3], q[0]))
        tracks[b] = ([unreal.Vector(p0.x, p0.y, p0.z)] * nkeys, rots, [unreal.Vector(1, 1, 1)] * nkeys)
    if not raised:
        pel = ([], [], [])
        for i in range(nkeys):
            pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(anim, min(length, length * i / max(nkeys - 1, 1)), opts)
            xf = unreal.AnimPoseExtensions.get_bone_pose(pose, "pelvis", LOCAL)
            pel[0].append(unreal.Vector(xf.translation.x, xf.translation.y, xf.translation.z + dzs[i]))
            r_ = xf.rotation
            pel[1].append(unreal.Quat(r_.x, r_.y, r_.z, r_.w))
            pel[2].append(unreal.Vector(xf.scale3d.x, xf.scale3d.y, xf.scale3d.z))
        tracks["pelvis"] = pel
    log(f"{name:42s} hips raised {'(already)' if raised else f'{min(dzs):.1f}..{max(dzs):.1f} cm'} | keys {nkeys} hands {'fist' if shares[0] > 0.9 else 'open'}->{'fist' if shares[-1] > 0.9 else 'open'} | largest change: calf {worst['calf_l']:.0f}/{worst['calf_r']:.0f} lowerarm {worst['lowerarm_l']:.0f}/{worst['lowerarm_r']:.0f} deg")
    if DRY:
        return True
    ctrl = anim.controller
    ctrl.open_bracket(unreal.Text("Fix mocap twist"), False)
    for b, (p, r, s) in tracks.items():
        ctrl.set_bone_track_keys(b, p, r, s, False)
    ctrl.close_bracket(False)
    if not raised and not DRY:
        unreal.AnimationLibrary.add_curve(anim, HIP_CURVE, unreal.RawCurveTrackTypes.RCT_FLOAT, False)
        unreal.AnimationLibrary.add_float_curve_keys(anim, HIP_CURVE, [length * i / max(nkeys - 1, 1) for i in range(nkeys)], dzs)
    if not EAL.save_asset(f"{FOLDER}/{name}", only_if_is_dirty=False):
        log(name, "SAVE FAILED (read-only? check it out in Perforce)")
        return False
    return True


try:
    reg = unreal.AssetRegistryHelpers.get_asset_registry()
    names = sorted(str(a.asset_name) for a in reg.get_assets_by_path(FOLDER, recursive=False) if str(a.asset_class_path.asset_name) == "AnimSequence")
    if ARGS:
        names = [n for n in names if n.replace("AS_Mocap_", "").replace("_Mirror", "") in ARGS]
    names = [n for n in names if n != "AS_Mocap_Test_Movement1"]   # the first test take: read-only in Perforce, unused
    cache = {}
    ok = [fix_clip(n, cache) for n in names]
    log(f"{sum(ok)} of {len(ok)} clips {'checked' if DRY else 'fixed'}")
    log("DONE")
except Exception:
    log("ERROR\n" + traceback.format_exc())
finally:
    LOG.close()
    if "quit" in sys.argv[1:]:
        unreal.SystemLibrary.quit_editor()
