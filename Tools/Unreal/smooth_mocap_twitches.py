"""Smooth the single-frame twitches check_mocap_motion.py finds in the captured clips (/Game/Animation/Mocap/AS_Mocap_*).

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/smooth_mocap_twitches.py [Clip ...] [dry] quit"

Uses check_mocap_motion.py's test (a frame whose acceleration at the pelvis, head, a hand, forearm, foot or shin is far
above the five frames either side of it), on the clip's own keys, and repairs what it finds:
  at the start or end  the clip was cut between two capture frames, so its first keys sit off the path of the keys
                       after them (a hand dipping 5 cm in one frame and coming back): those keys (up to 5, inside the 0.10 s blend into a technique) are
                       re-keyed by carrying the next keys' motion back, straight on or on a curve (rotation vectors and
                       positions), whichever first leaves that end clean
  inside the clip      the joints on the twitching bone's chain (root to that bone) are smoothed over the flagged
                       frames and one either side ([1 2 1] passes, the keys outside fixed): a one-frame spike flattens,
                       a one-frame step becomes a short ramp; the rest of the body is left as captured
Then the test runs again on the result, up to four passes, each a frame wider. Fingers are untouched. Kicks' real snaps
build over several frames, so they do not trip the test. Writes Saved/Logs/smooth_mocap_twitches.txt. With `dry` nothing
is saved. Check the clips out in Perforce first (p4 edit Content/Animation/Mocap/...), or the saves fail.
"""
import math
import os
import sys
import traceback

import unreal

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
LOG = open(os.path.join(REPO, "Saved", "Logs", "smooth_mocap_twitches.txt"), "w", encoding="utf-8")
DEST = "/Game/Animation/Mocap"
BONES = ("pelvis", "head", "hand_l", "hand_r", "lowerarm_l", "lowerarm_r", "foot_l", "foot_r", "calf_l", "calf_r")
CHAIN = {"pelvis": "root", "spine_01": "pelvis", "spine_02": "spine_01", "spine_03": "spine_02", "spine_04": "spine_03",
         "spine_05": "spine_04", "neck_01": "spine_05", "neck_02": "neck_01", "head": "neck_02",
         "clavicle_l": "spine_05", "upperarm_l": "clavicle_l", "lowerarm_l": "upperarm_l", "hand_l": "lowerarm_l",
         "clavicle_r": "spine_05", "upperarm_r": "clavicle_r", "lowerarm_r": "upperarm_r", "hand_r": "lowerarm_r",
         "thigh_l": "pelvis", "calf_l": "thigh_l", "foot_l": "calf_l", "thigh_r": "pelvis", "calf_r": "thigh_r",
         "foot_r": "calf_r"}
ARGS = [a for a in sys.argv[1:] if a not in ("quit", "dry")]
DRY = "dry" in sys.argv[1:]
AL = unreal.AnimationLibrary
EAL = unreal.EditorAssetLibrary


def log(*parts):
    LOG.write(" ".join(str(p) for p in parts) + "\n")
    LOG.flush()


def chain_of(bone):
    names = [bone]
    while CHAIN.get(names[-1]):
        names.append(CHAIN[names[-1]])
    return names


# --- quaternions as (w, x, y, z) ---
def qmul(a, b):
    return (a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3],
            a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2],
            a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1],
            a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0])


def qrot(q, v):
    r = qmul(qmul(q, (0.0, v[0], v[1], v[2])), (q[0], -q[1], -q[2], -q[3]))
    return (r[1], r[2], r[3])


def slerp(a, b, t):
    """Slerp from a to b; t outside 0..1 extrapolates along the same arc."""
    d = sum(x * y for x, y in zip(a, b))
    if d < 0:
        b, d = tuple(-x for x in b), -d
    d = min(1.0, d)
    th = math.acos(d)
    if th < 1e-6:
        r = tuple(x + (y - x) * t for x, y in zip(a, b))
    else:
        r = tuple((math.sin((1 - t) * th) * x + math.sin(t * th) * y) / math.sin(th) for x, y in zip(a, b))
    n = math.sqrt(sum(x * x for x in r))
    return tuple(x / n for x in r)


def qang(a, b):
    return math.degrees(2 * math.acos(min(1.0, abs(sum(x * y for x, y in zip(a, b))))))


def qlog(q):
    """Rotation vector (axis * angle) of a unit quaternion (w, x, y, z), shortest way."""
    if q[0] < 0:
        q = tuple(-x for x in q)
    s = math.sqrt(q[1] ** 2 + q[2] ** 2 + q[3] ** 2)
    if s < 1e-9:
        return (0.0, 0.0, 0.0)
    a = 2 * math.atan2(s, q[0])
    return (q[1] / s * a, q[2] / s * a, q[3] / s * a)


def qexp(v):
    a = math.sqrt(sum(x * x for x in v))
    if a < 1e-9:
        return (1.0, 0.0, 0.0, 0.0)
    s = math.sin(a / 2) / a
    return (math.cos(a / 2), v[0] * s, v[1] * s, v[2] * s)


def extend(keys, name, m, step, ts, curve):
    """Keys at m + t * step for each t in ts (negative: before m), continuing key m's motion: straight on at the speed
    from key m to m+step, or (curve) on the quadratic through keys m, m+step and m+2*step; in rotation vectors about key
    m's rotation, and in positions."""
    q0, p0 = keys[m][name][0], keys[m][name][1]
    inv = (q0[0], -q0[1], -q0[2], -q0[3])
    v1 = qlog(qmul(inv, keys[m + step][name][0]))
    v2 = qlog(qmul(inv, keys[m + 2 * step][name][0]))
    d1 = tuple(x - y for x, y in zip(keys[m + step][name][1], p0))
    d2 = tuple(x - y for x, y in zip(keys[m + 2 * step][name][1], p0))
    out = []
    for t in ts:
        # f(t) = a t + b t^2 with f(1) = x1 and f(2) = x2
        c = (lambda x1, x2: (2 * x1 - x2 / 2) * t + (x2 / 2 - x1) * t * t) if curve else (lambda x1, x2: x1 * t)
        v = tuple(c(x1, x2) for x1, x2 in zip(v1, v2))
        out.append((qmul(q0, qexp(v)), tuple(p + c(x1, x2) for p, x1, x2 in zip(p0, d1, d2))))
    return out


def lerp(a, b, t):
    return tuple(x + (y - x) * t for x, y in zip(a, b))


def median(v):
    v = sorted(v)
    return v[len(v) // 2] if v else 0.0


def positions(keys):
    """Component-space positions of BONES on every key, from the local keys (as check_mocap_motion.py)."""
    out = []
    for k in keys:
        res = {}
        for bone in BONES:
            q, p = (1.0, 0.0, 0.0, 0.0), (0.0, 0.0, 0.0)
            for b in reversed(chain_of(bone)):   # root first
                lq, lp = k[b][0], k[b][1]
                p = tuple(x + y for x, y in zip(p, qrot(q, lp)))
                q = qmul(q, lq)
            res[bone] = p
        out.append(res)
    return out


def twitches(keys, detail=None):
    P = positions(keys)
    found = {}
    for bone in BONES:
        pts = [p[bone] for p in P]
        acc = [math.dist([c - 2 * b + a for a, b, c in zip(pts[i - 1], pts[i], pts[i + 1])], (0, 0, 0))
               for i in range(1, len(pts) - 1)]
        for i in range(len(acc)):
            local = acc[max(0, i - 6):i - 1] + acc[i + 2:i + 7]
            ref = median(local) if local else 0.0
            if acc[i] > 1.5 and acc[i] > 5 * ref + 0.5:
                found.setdefault(i + 1, []).append(bone)
                if detail is not None:
                    detail.append(f"f{i + 1} {bone} {acc[i]:.1f}/{ref:.2f}")
    return found


def runs(frames):
    """Flagged frames grouped into runs (frames within two of each other)."""
    out = []
    for f in sorted(frames):
        if out and f - out[-1][1] <= 2:
            out[-1][1] = f
        else:
            out.append([f, f])
    return out


def rekey_edge(keys, start, m, curve):
    """A copy of keys with the keys before m (start) or after m (end) carried on from key m's motion."""
    n = len(keys)
    out = [dict(k) for k in keys]
    idx = list(range(m)) if start else list(range(m + 1, n))
    ts = [-(m - i) for i in idx] if start else [-(i - m) for i in idx]
    for name in keys[0]:
        for i, (q, p) in zip(idx, extend(keys, name, m, 1 if start else -1, ts, curve)):
            out[i][name] = (q, p, keys[i][name][2])
    return out


MAX_EDGE_MOVE = 8.0   # cm a re-keyed edge may move any tracked joint from its captured position


def fix_edge(keys, run, start):
    """The clip starts (or ends) off its own path. Candidates: the first 1-4 keys carried on straight or on a curve from
    the keys after them; a clip that starts by accelerating wants the straight one, a hand already sweeping round wants
    the curve. Keeps the first candidate that leaves that end clean, else the one with the fewest flags there."""
    n = len(keys)
    near = (lambda f: f <= run[1] + 6) if start else (lambda f: f >= run[0] - 6)
    orig = positions(keys)
    # the keys as they are compete too: a re-key that leaves the end no better is not worth the change
    detail = []
    flags = [f for f in twitches(keys, detail) if near(f)]
    best = ((len(flags), max((float(d.split()[2].split("/")[0]) for d in detail if near(int(d.split()[0][1:]))),
                              default=0.0)), keys)
    # up to 5 keys: the game blends into a technique over 0.10 s (6 frames), so the first few are mostly hidden anyway
    for extra in range(5):
        m = min(run[1] + extra, 5, n - 3) if start else max(run[0] - extra, n - 6, 2)
        for curve in (False, True):
            cand = rekey_edge(keys, start, m, curve)
            # a carried-on key may not drag a joint far from where it was captured: a hand swung out 48 cm reads as a
            # smooth path to the detector but is a different pose
            if max(math.dist(a[b], c[b]) for a, c in zip(orig, positions(cand)) for b in BONES) > MAX_EDGE_MOVE:
                continue
            detail = []
            flags = [f for f in twitches(cand, detail) if near(f)]
            if not flags:
                return cand
            worst = max(float(d.split()[2].split("/")[0]) for d in detail if near(int(d.split()[0][1:])))
            if (len(flags), worst) < best[0]:
                best = ((len(flags), worst), cand)
    return best[1]


def repair(keys, run, bones, grow):
    """Re-key one run of flagged frames inside the clip; grow widens the window on each later pass. Returns the bones
    changed."""
    n = len(keys)
    a, b = run
    changed = set()
    # inside the clip: smooth the twitching limb's joints over the run and a frame or two either side ([1 2 1] passes,
    # the keys outside the window fixed), so a spike flattens and a one-frame step becomes a short ramp
    lo, hi = max(1, a - 1 - grow), min(n - 2, b + 1 + grow)
    joints = sorted({j for bone in bones for j in chain_of(bone)})
    for name in joints:
        for _ in range(3):
            new = {}
            for i in range(lo, hi + 1):
                q0, q1, q2 = keys[i - 1][name][0], keys[i][name][0], keys[i + 1][name][0]
                p0, p1, p2 = keys[i - 1][name][1], keys[i][name][1], keys[i + 1][name][1]
                new[i] = (slerp(q1, slerp(q0, q2, 0.5), 0.5), lerp(p1, lerp(p0, p2, 0.5), 0.5), keys[i][name][2])
            for i, v in new.items():
                keys[i][name] = v
        changed.add(name)
    return changed


def smooth_clip(name):
    anim = EAL.load_asset(f"{DEST}/{name}")
    if not isinstance(anim, unreal.AnimSequence):
        return
    tracks = [str(t) for t in AL.get_animation_track_names(anim)]
    need = sorted({b for bone in BONES for b in chain_of(bone)})
    missing = [b for b in need if b not in tracks]
    if missing:
        log(f"{name:42s} skipped: no track for {missing}")
        return
    nkeys = AL.get_num_keys(anim)
    keys = []
    for i in range(nkeys):
        xfs = AL.get_bone_poses_for_frame(anim, tracks, i, False)
        frame = {}
        for b, x in zip(tracks, xfs):
            r, t, s = x.rotation, x.translation, x.scale3d
            frame[b] = ((r.w, r.x, r.y, r.z), (t.x, t.y, t.z), (s.x, s.y, s.z))
        keys.append(frame)
    d_before = []
    before = twitches(keys, d_before)
    if not before:
        return
    start_pos = positions(keys)
    changed = set()
    for grow in range(4):
        found = twitches(keys)
        if not found:
            break
        for run in runs(found):
            if run[0] <= 2 or run[1] >= len(keys) - 3:
                fixed = fix_edge(keys, run, run[0] <= 2)
                if fixed is not keys:
                    keys[:] = fixed
                    changed |= set(keys[0])
                continue
            bones = sorted({b for f in range(run[0], run[1] + 1) for b in found.get(f, [])})
            changed |= repair(keys, run, bones, grow)
    d_after = []
    after = twitches(keys, d_after)
    moved = max((math.dist(a[bone], b[bone]), i, bone) for i, (a, b) in enumerate(zip(start_pos, positions(keys))) for bone in BONES)
    log(f"{name:42s} twitch frames {sorted(before)} -> {sorted(after)} | {len(changed)} bone tracks rekeyed | "
        f"most moved {moved[0]:.1f} cm ({moved[2]}, frame {moved[1]})")
    log(f"    before: {'; '.join(d_before[:6])}")
    if d_after:
        log(f"    after:  {'; '.join(d_after[:6])}")
    if DRY or not changed:
        return
    ctrl = anim.controller
    ctrl.open_bracket(unreal.Text("Smooth mocap twitches"), False)
    for b in sorted(changed):
        pos = [unreal.Vector(*k[b][1]) for k in keys]
        rot = [unreal.Quat(k[b][0][1], k[b][0][2], k[b][0][3], k[b][0][0]) for k in keys]
        scl = [unreal.Vector(*k[b][2]) for k in keys]
        ctrl.set_bone_track_keys(b, pos, rot, scl, False)
    ctrl.close_bracket(False)
    if not EAL.save_asset(f"{DEST}/{name}", only_if_is_dirty=False):
        log(name, "SAVE FAILED (read-only? check it out in Perforce)")


try:
    names = sorted(a.split(".")[0].split("/")[-1] for a in EAL.list_assets(DEST, recursive=False) if "/AS_Mocap_" in a)
    if ARGS:
        names = [n for n in names if n[len("AS_Mocap_"):].replace("_Mirror", "") in ARGS]
    log(f"{len(names)} clips{' (dry run)' if DRY else ''}")
    for nm in names:
        smooth_clip(nm)
    log("DONE")
except Exception:
    log("ERROR", traceback.format_exc())
LOG.close()
if "quit" in sys.argv[1:]:
    unreal.SystemLibrary.quit_editor()
