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
With `dry` it only reports how much it would change; with `fists` it rewrites only the finger tracks (open hand to fist
by hand_schedule, from AS_Placeholder_Stance), leaving every other bone as it is (after a fist change in the Blender
build: the clips have since had their arms grafted and lowered, Tools/Unreal/graft_guard_arm.py, lower_guard_arm.py).
Log: Saved/Logs/fix_mocap_twist.txt.
"""
import json
import math
import sys
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
FOLDER = "/Game/Animation/Mocap"
LOG = open(f"{REPO}/Saved/Logs/fix_mocap_twist.txt", "w", encoding="utf-8")
ARGS = [a for a in sys.argv[1:] if a not in ("quit", "dry", "fists") and not a.startswith("sign=")]
FISTS_ONLY = "fists" in sys.argv[1:]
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


BEND_TURN_MAX = math.radians(12.0)   # a knee or elbow's bend turns at most this much about the limb a frame (60 fps)


def blend_dir(a, b, w, axis, prev, key):
    """The direction w of the way from a to b, both square to axis, turned about axis (not added: two directions that
    nearly oppose sum through zero, and the knee or elbow flipped round in one frame). The turn is unwrapped against
    the last frame's (prev[key]) so it never jumps the other way round."""
    a, b = unit(perp(a, axis)), unit(perp(b, axis))
    if length(a) < 1e-6:
        return b
    if length(b) < 1e-6:
        return a
    ang = math.atan2(dot(cross(a, b), axis), dot(a, b))
    last = prev.get(key)
    if last is not None:
        while ang - last > math.pi:
            ang -= 2 * math.pi
        while ang - last < -math.pi:
            ang += 2 * math.pi
    prev[key] = ang
    out = unit(qrot(qaxis(axis, ang * w), a))
    # and it turns no faster than BEND_TURN_MAX a frame about the limb: the hand-over from the toes to the captured bend
    # happens in the 2-3 frames a kicking leg takes to lift, which still swung the knee half round in that time
    last_out = prev.get(key + "_out")
    if last_out is not None:
        p = unit(perp(last_out, axis))
        if length(p) > 1e-6:
            d = math.atan2(dot(cross(p, out), axis), dot(p, out))
            if abs(d) > BEND_TURN_MAX:
                out = unit(qrot(qaxis(axis, math.copysign(BEND_TURN_MAX, d)), p))
    prev[key + "_out"] = out
    return out


def arm_despike(paths):
    """paths: {upper: [(elbow, wrist) relative to the shoulder, per frame]}. The solve sometimes jumps an arm to another
    answer for a few frames (Hit_Head's left hand ~10 cm, there and back): where a joint's acceleration is far above
    the clip's own around it, that stretch is replaced by a Gaussian-smoothed path (sigma 2 frames), eased in and out
    over 4 frames, so the jump becomes a quick move. Returns {frame: {upper: (elbow, wrist)}} for the frames changed."""
    out = {}
    for upper, seq in paths.items():
        n = len(seq)
        if n < 7:
            continue
        flagged = set()
        for j in (0, 1):
            pts = [p[j] for p in seq]
            acc = [0.0] + [length(add(sub(pts[i + 1], pts[i]), sub(pts[i - 1], pts[i]))) for i in range(1, n - 1)] + [0.0]
            for i in range(1, n - 1):
                around = sorted(acc[max(1, i - 7):max(1, i - 1)] + acc[i + 2:min(n - 1, i + 8)])
                ref = around[len(around) // 2] if around else 0.0
                if acc[i] > 1.5 and acc[i] > 5 * ref + 0.5:
                    flagged.add(i)
        if not flagged:
            continue
        gauss = [math.exp(-0.5 * (k / 2.0) ** 2) for k in range(-6, 7)]
        def smoothed(i, j):
            tot, acc_v = 0.0, (0.0, 0.0, 0.0)
            for k, g in zip(range(-6, 7), gauss):
                if 0 <= i + k < n:
                    acc_v = add(acc_v, mul(seq[i + k][j], g)); tot += g
            return mul(acc_v, 1.0 / tot)
        # clusters of flagged frames, each widened by 4 frames, eased in and out
        weight = [0.0] * n
        for i in flagged:
            for k in range(-6, 7):
                if 0 <= i + k < n:
                    weight[i + k] = max(weight[i + k], 1.0 if abs(k) <= 2 else smooth((6 - abs(k)) / 4.0))
        for i in range(n):
            if weight[i] > 0:
                w = weight[i]
                el = add(mul(seq[i][0], 1 - w), mul(smoothed(i, 0), w))
                wr = add(mul(seq[i][1], 1 - w), mul(smoothed(i, 1), w))
                out.setdefault(i, {})[upper] = (el, wr)
    return out


RETARGET = f"{REPO}/Resources/Mocap/Session_2026-11-23/Retarget"


def kabsch(A, B):
    """Rotation (3x3 rows) and translation taking points A onto B (lists of 3-tuples), least squares."""
    n = len(A)
    ca = mul(tuple(map(sum, zip(*A))), 1.0 / n)
    cb = mul(tuple(map(sum, zip(*B))), 1.0 / n)
    H = [[sum((a[i] - ca[i]) * (b[j] - cb[j]) for a, b in zip(A, B)) for j in range(3)] for i in range(3)]
    # the rotation maximising trace(R H): Horn's quaternion method (no numpy in the editor's Python)
    Sxx, Sxy, Sxz = H[0]; Syx, Syy, Syz = H[1]; Szx, Szy, Szz = H[2]
    N = [[Sxx + Syy + Szz, Syz - Szy, Szx - Sxz, Sxy - Syx],
         [Syz - Szy, Sxx - Syy - Szz, Sxy + Syx, Szx + Sxz],
         [Szx - Sxz, Sxy + Syx, -Sxx + Syy - Szz, Syz + Szy],
         [Sxy - Syx, Szx + Sxz, Syz + Szy, -Sxx - Syy + Szz]]
    q = (1.0, 0.0, 0.0, 0.0)
    shift = sum(abs(v) for row in N for v in row) + 1.0
    M = [[N[i][j] + (shift if i == j else 0.0) for j in range(4)] for i in range(4)]
    for _ in range(200):   # power iteration for the largest eigenvector
        q2 = [sum(M[i][j] * q[j] for j in range(4)) for i in range(4)]
        l = math.sqrt(sum(v * v for v in q2))
        q = tuple(v / l for v in q2)
    w, x, y, z = q
    R = [[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
         [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
         [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]]
    Rca = tuple(sum(R[i][j] * ca[j] for j in range(3)) for i in range(3))
    return R, sub(cb, Rca)


def apply_rt(R, T, p):
    return add(tuple(sum(R[i][j] * p[j] for j in range(3)) for i in range(3)), T)


def arm_goals(name, anim, nkeys, clip_len, opts):
    """Where the markers say each hand should be, per key, and how much to pull it there: {frame: {upper: (goal,
    pole, w)}}. From Retarget/<clip>_arms.json (Tools/MotionBuilder/retarget_c3d.py), its MotionBuilder frame fitted
    onto the clip by the fighter's own shoulders, hands and pelvis. Only where a hand strays more than 6 cm beyond its
    usual distance from the markers (full pull at 12 cm), eased over 8 frames either side."""
    path = f"{RETARGET}/{name[len('AS_Mocap_'):]}_arms.json"
    try:
        data = json.load(open(path, encoding="utf-8"))
    except OSError:
        return {}
    rows = data["frames"]
    # MotionBuilder is Y up; the clip in Unreal has the same numbers with Y and Z swapped (a mirror, which the fit below,
    # a rotation, cannot make): swap first, then the fit only has to confirm it
    yz = lambda p: (p[0], p[2], p[1])
    if len(rows) < 3:
        return {}
    pairs_mb, pairs_ue, ue = [], [], []
    for i in range(nkeys):
        t = min(clip_len, clip_len * i / max(nkeys - 1, 1))
        row = min(rows, key=lambda r: abs(r["t"] - t))
        pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(anim, t, opts)
        get = lambda b: loc(unreal.AnimPoseExtensions.get_bone_pose(pose, b, WORLD))
        now = {"pelvis": get("pelvis")}
        for s, side in (("L", "l"), ("R", "r")):
            now[s + "sh"], now[s + "hand"] = get(f"upperarm_{side}"), get(f"hand_{side}")
            pairs_mb += [yz(row[s]["sh"]), yz(row[s]["hand"])]
            pairs_ue += [now[s + "sh"], now[s + "hand"]]
        pairs_mb.append(yz(row["pelvis"])); pairs_ue.append(now["pelvis"])
        ue.append((row, now))
    R, T = kabsch(pairs_mb, pairs_ue)
    resid = sorted(length(sub(apply_rt(R, T, a), b)) for a, b in zip(pairs_mb, pairs_ue))
    fit = resid[len(resid) // 2]
    if fit > 2.0:
        log(f"{name}: arm targets not used, the MotionBuilder frame does not fit the clip (median {fit:.1f} cm)")
        return {}
    out = {}
    for s, upper in (("L", "upperarm_l"), ("R", "upperarm_r")):
        goals = [(apply_rt(R, T, yz(row[s]["want"])), apply_rt(R, (0, 0, 0), yz(row[s]["pole"]))) for row, _ in ue]
        err = [length(sub(now[s + "hand"], g)) for (row, now), (g, _) in zip(ue, goals)]
        usual = sorted(err)[len(err) // 2]
        raw = [smooth((e - usual - 6.0) / 6.0) for e in err]
        if max(raw) <= 0:
            continue
        for i in range(len(raw)):
            w = 0.0
            for j in range(max(0, i - 8), min(len(raw), i + 9)):
                k = abs(i - j) / 9.0
                w = max(w, raw[j] * (1 - k * k * (3 - 2 * k)))
            if w > 0:
                out.setdefault(i, {})[upper] = (goals[i][0], goals[i][1], w, usual)
        log(f"{name}: {upper} pulled to the markers on {sum(1 for r in raw if r > 0)} frames (usual {usual:.1f} cm, worst {max(err):.1f} cm; fit {fit:.1f} cm)")
    return out


def fix_pose(pose, frames, dz=0.0, t=0.0):
    """New world rotations for the limb bones of one pose: {bone: q}, plus the hand/foot world rotations to keep.
    dz raises the pelvis: each leg is re-solved from the raised hip to the ankle where it was."""
    get = lambda b: unreal.AnimPoseExtensions.get_bone_pose(pose, b, WORLD)
    new = {}
    for thigh, calf, foot, ball, _ in LEGS:
        hip0, knee0, ank = loc(get(thigh)), loc(get(calf)), loc(get(foot))
        fixed = frames.get("_arm_fix", {}).get(frames.get("_i"), {}).get(thigh)
        if fixed:   # a jump in the solve, smoothed (arm_despike runs on the legs too)
            knee0, ank = add(hip0, fixed[0]), add(hip0, fixed[1])
        hip = add(hip0, (0.0, 0.0, dz))
        lt, lc = length(sub(knee0, hip0)), length(sub(ank, knee0))
        line0 = unit(sub(ank, hip0))
        pole = perp(sub(knee0, hip0), line0)
        line = unit(sub(ank, hip))
        d = min(length(sub(ank, hip)), 0.9995 * (lt + lc))
        # a lifted leg near full extension reaches softly: at a near-straight knee its offset from the hip-ankle line
        # jumps with the smallest change of reach (the axe kick's knee swung 15 cm out and back in two frames). A foot
        # on the floor is left exact.
        full, start = lt + lc, 0.97 * (lt + lc)
        lift = smooth((ank[2] - 15.0) / 10.0)
        if d > start and lift > 0:
            soft = start + (full - start) * (1 - math.exp(-(d - start) / (full - start)))
            d = d + (soft - d) * lift
        # a knee tracks over its toes: on a standing leg the knee bends toward where the foot points (the retarget bowed
        # the knees outward toward the knee markers on the outside of the knee); on a lifted leg (chamber, spin), where
        # the toes say nothing about the knee, the captured bend is kept
        toes_p = perp(sub(loc(get(ball)), ank), line)
        cap = unit(perp(pole, line)) if length(pole) > 1e-6 else unit(toes_p)
        wt = smooth((abs(line[2]) - 0.5) / 0.3)
        prev = frames.setdefault("_prev", {})
        pole = blend_dir(cap, toes_p, wt, line, prev, thigh + "_pole") if length(toes_p) > 1e-6 else cap
        a = (lt * lt - lc * lc + d * d) / (2 * d)
        knee = add(add(hip, mul(line, a)), mul(pole, math.sqrt(max(0.0, lt * lt - a * a))))
        at, ac = unit(sub(knee, hip)), unit(sub(ank, knee))
        bendv = perp(sub(knee, hip), line)
        bend = length(bendv)
        toes = unit(perp(sub(loc(get(ball)), ank), line))
        w = smooth((bend - 1.0) / 3.0)   # cm off the hip-ankle line: under 1 cm the toes decide, over 4 cm the bend
        front = blend_dir(toes, bendv, w, line, prev, thigh + "_front") if bend > 1e-6 else toes
        qt = frame_rotation(frames[thigh][0], frames[thigh][1], at, front)
        qc = frame_rotation(frames[calf][0], frames[calf][1], ac, front)
        new[thigh], new[calf] = qt, qc
        new[foot] = q_of(get(foot))   # the foot keeps its captured world rotation
    for upper, lower, hand, _ in ARMS:
        sh, el, wr = loc(get(upper)), loc(get(lower)), loc(get(hand))
        fixed = frames.get("_arm_fix", {}).get(frames.get("_i"), {}).get(upper)
        if fixed:   # a jump in the solve, smoothed (arm_despike)
            el, wr = add(sh, fixed[0]), add(sh, fixed[1])
        goal = frames.get("_arm_goal", {}).get(frames.get("_i"), {}).get(upper)
        if goal:
            # a hand the solve let stray from the markers: pulled toward where they put it (arm_goals), keeping the usual
            # offset's worth of slack, the elbow bending toward the performer's elbow
            g, gpole, w_g, usual = goal
            off = sub(wr, g)
            slack = mul(unit(off), min(length(off), usual)) if length(off) > 1e-6 else (0.0, 0.0, 0.0)
            target = add(mul(wr, 1 - w_g), mul(add(g, slack), w_g))
            lu, ll = length(sub(el, sh)), length(sub(wr, el))
            line = unit(sub(target, sh))
            d = min(length(sub(target, sh)), 0.98 * (lu + ll))
            pole0 = perp(sub(el, sh), line)
            pole1 = perp(gpole, line)
            pole = blend_dir(pole0, pole1, w_g, line, frames.setdefault("_prev", {}), upper + "_goalpole") if length(pole0) > 1e-6 else unit(pole1)
            wr = add(sh, mul(line, d))
            a_ = (lu * lu - ll * ll + d * d) / (2 * d)
            el = add(add(sh, mul(line, a_)), mul(pole, math.sqrt(max(0.0, lu * lu - a_ * a_))))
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
        if frames.get("_thigh_hands"):
            # the bow (reference video IMG_3124 4:24, take IDL-19): arms straight, the hands flat on the front and outer
            # side of the thighs, sliding down toward the knees as the trunk bends. The hand goes to the point on the
            # thigh's surface the straight arm reaches; the retarget had the arms folded onto the hips
            side = "_l" if hand.endswith("_l") else "_r"
            hip, knee_j = loc(get("thigh" + side)), loc(get("calf" + side))
            other = loc(get("thigh" + ("_r" if side == "_l" else "_l")))
            along = unit(sub(knee_j, hip))
            outward = unit(perp(sub(hip, other), along))
            front = unit(perp((0.0, 1.0, 0.0), along))
            lu, ll = length(sub(el, sh)), length(sub(wr, el))
            reach = THIGH_HAND_REACH * (lu + ll)   # arms near straight, as in the video
            on = lambda t: add(add(hip, mul(sub(knee_j, hip), t)), add(mul(outward, THIGH_HAND_OUT), mul(front, THIGH_HAND_FRONT)))
            lo, hi = 0.0, 1.25
            if length(sub(on(lo), sh)) >= reach:
                goal = on(lo)
            elif length(sub(on(hi), sh)) <= reach:
                goal = on(hi)
            else:
                for _ in range(30):
                    mid_t = (lo + hi) / 2
                    if length(sub(on(mid_t), sh)) < reach:
                        lo = mid_t
                    else:
                        hi = mid_t
                goal = on((lo + hi) / 2)
            line = unit(sub(goal, sh))
            d = min(length(sub(goal, sh)), 0.995 * (lu + ll))
            pole = perp(sub(el, sh), line)
            pole = unit(pole) if length(pole) > 1e-6 else unit(perp((0.0, -1.0, 0.0), line))   # elbows back
            wr = add(sh, mul(line, d))
            a_ = (lu * lu - ll * ll + d * d) / (2 * d)
            el = add(add(sh, mul(line, a_)), mul(pole, math.sqrt(max(0.0, lu * lu - a_ * a_))))
        elif frames.get("_hang_arms"):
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
        prev = frames.setdefault("_prev", {})
        front = blend_dir(perp(old_front, line), crease, w, line, prev, upper + "_front") if bend > 1e-6 else unit(perp(old_front, au))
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
HANG_ARMS = ("Charyeot",)
THIGH_HANDS = ("Bow",)    # hands on the thighs (fix_pose)
THIGH_HAND_OUT = 6.0      # cm: the wrist off the thigh bone's line, outward and forward (the thigh's surface)
THIGH_HAND_FRONT = 5.0
THIGH_HAND_REACH = 0.995  # of the arm's length: about 11 degrees of elbow bend
HANG_REACH = 0.97
# Joon-bi: the performer held the fists low in front of the thighs (wrist markers ~21 cm to each side, 4-10 cm forward,
# 12 cm below the pelvis centre); the retarget folded the elbows and put the hands on the hip bones. The wrists are
# reached to those places (cm from the pelvis: out to the side, forward, up), elbows hanging back and a little out;
# in Joonbi_ToGuard only until the step into the guard (it then eases back to the captured arms over 0.35 s).
HAND_TARGETS = {"Joonbi": (21.0, 10.0, -12.0), "Joonbi_ToGuard": (21.0, 4.0, -12.0)}
LEG_REACH = 0.995
HIP_CURVE = "MocapHipRaise"


def smooth_rebuilt(ws, frames):
    """The rebuilt limbs, checked frame to frame: where a knee, ankle, elbow or wrist (from the rebuilt bone turns, from
    the hip or shoulder) jumps for a frame or two, far above its motion around it, the limb's bones are turned toward
    their Gaussian-averaged turn there (sigma 2 frames, eased over 4 either side). The hand-over of a knee's bend, the
    soft reach and the hand pull can each turn a limb fast at one frame; this takes that out of the result itself.
    Returns how many frames it changed."""
    n = len(ws)
    if n < 7:
        return 0
    chains = [(t, c, f) for t, c, f, _, _ in LEGS] + [(u, l, h) for u, l, h, _ in ARMS]
    weight = {}
    for upper, lower, end in chains:
        a_u, a_l = frames[upper][0], frames[lower][0]
        pts = []
        for w in ws:
            mid = qrot(w[upper], a_u)
            pts.append((mid, add(mid, qrot(w[lower], a_l))))   # unit-length bones: directions are what jump
        flagged = set()
        for j in (0, 1):
            p = [x[j] for x in pts]
            acc = [0.0] + [length(add(sub(p[i + 1], p[i]), sub(p[i - 1], p[i]))) for i in range(1, n - 1)] + [0.0]
            for i in range(2, n - 2):
                around = sorted(acc[max(1, i - 7):i - 1] + acc[i + 2:min(n - 1, i + 8)])
                ref = around[len(around) // 2] if around else 0.0
                if acc[i] > 0.05 and acc[i] > 5 * ref + 0.01:   # unit bones: 0.05 is ~2 cm on a 40 cm bone
                    flagged.add(i)
        w_ = [0.0] * n
        for i in flagged:
            for k in range(-6, 7):
                if 0 <= i + k < n:
                    w_[i + k] = max(w_[i + k], 1.0 if abs(k) <= 2 else smooth((6 - abs(k)) / 4.0))
        if any(w_):
            weight[(upper, lower)] = w_
    gauss = [math.exp(-0.5 * (k / 2.0) ** 2) for k in range(-6, 7)]
    changed = set()
    hand_of = {l: h for _, l, h, _ in ARMS}
    for (upper, lower), w_ in weight.items():
        before = [w[lower] for w in ws]
        for bone in (upper, lower):
            src = [w[bone] for w in ws]
            for i in range(n):
                if w_[i] <= 0:
                    continue
                q0 = src[i]
                acc_q = (0.0, 0.0, 0.0, 0.0)
                for k, g in zip(range(-6, 7), gauss):
                    if 0 <= i + k < n:
                        q = src[i + k]
                        if sum(x * y for x, y in zip(q, q0)) < 0:
                            q = tuple(-x for x in q)
                        acc_q = tuple(x + g * y for x, y in zip(acc_q, q))
                l = math.sqrt(sum(x * x for x in acc_q))
                avg = tuple(x / l for x in acc_q)
                ws[i][bone] = slerp_q(q0, avg, w_[i])
                changed.add(i)
        hand = hand_of.get(lower)
        if hand:
            # the wrist stays as rebuilt: the hand turns with its forearm
            for i in range(n):
                if w_[i] > 0 and hand in ws[i]:
                    ws[i][hand] = qmul(ws[i][lower], qmul(qinv(before[i]), ws[i][hand]))
    return len(changed)


def finger_tracks(name, anim, frames):
    """The finger bones' tracks: open (OPEN of the fist) or closed by hand_schedule, positions as in the clip."""
    fist = frames["_fist"]
    nkeys = unreal.AnimationLibrary.get_num_keys(anim)
    length = anim.get_play_length()
    closed = hand_schedule(name, length)
    pose0 = unreal.AnimPoseExtensions.get_anim_pose_at_time(anim, 0.0, unreal.AnimPoseEvaluationOptions())
    shares = [OPEN + (1.0 - OPEN) * closed(length * i / max(nkeys - 1, 1)) for i in range(nkeys)]
    tracks = {}
    for b in fist:
        p0 = unreal.AnimPoseExtensions.get_bone_pose(pose0, b, LOCAL).translation
        rots = []
        for sh in shares:
            q = slerp_q(frames["_ref_local"].get(b, fist[b]), fist[b], sh)
            rots.append(unreal.Quat(q[1], q[2], q[3], q[0]))
        tracks[b] = ([unreal.Vector(p0.x, p0.y, p0.z)] * nkeys, rots, [unreal.Vector(1, 1, 1)] * nkeys)
    return tracks, shares


def refist_clip(name, anim, frames):
    tracks, shares = finger_tracks(name, anim, frames)
    log(f"{name:42s} fingers only | {len(tracks)} bones, hands {'fist' if shares[0] > 0.9 else 'open'}->{'fist' if shares[-1] > 0.9 else 'open'}")
    if DRY:
        return True
    ctrl = anim.controller
    ctrl.open_bracket(unreal.Text("Refist mocap clip"), False)
    for b, (p, r, s) in tracks.items():
        ctrl.set_bone_track_keys(b, p, r, s, False)
    ctrl.close_bracket(False)
    if not EAL.save_asset(f"{FOLDER}/{name}", only_if_is_dirty=False):
        log(name, "SAVE FAILED (read-only? check it out in Perforce)")
        return False
    return True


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
    if FISTS_ONLY:
        return refist_clip(name, anim, frames)
    base = name[len("AS_Mocap_"):].replace("_Mirror", "")
    frames["_hand_target"] = HAND_TARGETS.get(base)
    if base == "Joonbi_ToGuard":
        ev = change_windows().get(base, (0.5, 1.3))[0]
        frames["_hand_target_w"] = lambda t, ev=ev: 1.0 - smooth((t - ev) / 0.35)
    else:
        frames["_hand_target_w"] = (lambda t: 1.0) if base in HAND_TARGETS else None
    frames["_hang_arms"] = any(name in (f"AS_Mocap_{c}", f"AS_Mocap_{c}_Mirror") for c in HANG_ARMS)
    frames["_thigh_hands"] = any(name in (f"AS_Mocap_{c}", f"AS_Mocap_{c}_Mirror") for c in THIGH_HANDS)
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
    frames["_prev"] = {}   # blend_dir's turns, carried frame to frame through this clip
    # the arms' paths through the clip, for smoothing jumps in the solve before the hinges are rebuilt
    paths = {u: [] for u, _, _, _ in ARMS}   # and the legs (thigh: knee and ankle from the hip)
    for i in range(nkeys):
        pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(anim, min(length, length * i / max(nkeys - 1, 1)), opts)
        get = lambda b: loc(unreal.AnimPoseExtensions.get_bone_pose(pose, b, WORLD))
        for upper, lower, hand, _ in ARMS:
            sh = get(upper)
            paths[upper].append((sub(get(lower), sh), sub(get(hand), sh)))
        for thigh, calf, foot, _, _ in LEGS:
            hip = get(thigh)
            paths.setdefault(thigh, []).append((sub(get(calf), hip), sub(get(foot), hip)))
    frames["_arm_fix"] = arm_despike(paths)
    frames["_arm_goal"] = arm_goals(name, anim, nkeys, length, opts)
    if frames["_arm_fix"]:
        log(f"{name}: limb jumps smoothed over {len(frames['_arm_fix'])} frames")
    poses, ws = [], []
    for i in range(nkeys):
        t = min(length, length * i / max(nkeys - 1, 1))
        pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(anim, t, opts)
        frames["_i"] = i
        poses.append(pose)
        ws.append(fix_pose(pose, frames, dzs[i], t))
    smoothed = smooth_rebuilt(ws, frames)
    if smoothed:
        log(f"{name}: rebuilt limb jumps smoothed over {smoothed} frames")
    for i in range(nkeys):
        pose, new_w = poses[i], ws[i]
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
    fingers, shares = finger_tracks(name, anim, frames)
    tracks.update(fingers)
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
