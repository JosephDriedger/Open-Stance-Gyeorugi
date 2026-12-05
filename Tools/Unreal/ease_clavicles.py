"""Ease each clavicle back toward rest on the frames where it would roll the jacket out through the chest protector.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/ease_clavicles.py [Clip ...] [dry] [force] quit"

The chest protector is rigid on spine_04 (Tools/Blender/rigid_protector.py) and the jacket it covers rides under it, but
the jacket just outside its armhole follows the clavicle. When a captured clip swings the shoulder hard forward and in
(the rear arm of a body block, a duck, a rear-leg feint, a chamber) that jacket rolls into the shell and shows through
its front and side: a jagged white patch on the blue. Neither the upper arm nor the spine does it; the clavicle alone.

Tools/Blender/measure_armhole_clavicle.py works out, per captured clip and frame, how much of each clavicle's captured
rotation (k: 1 as captured, 0 the rest pose) keeps that jacket off the shell, on several builds, and writes
Saved/Logs/armhole_clavicle/<Build>_*.json. Here, per clip: the smallest k of every build, less MARGIN where it is
below 1, widened over WIDEN frames and smoothed over SMOOTH frames so the shoulder eases in and out instead of
snapping, then each clavicle's local rotation becomes slerp(rest, captured, k), and its upper arm is turned so it keeps
the captured direction: the shoulder joint comes back, the arm points where it did (a block still covers). Nothing
else changes. Clips the table does not list, or where k stays 1, are left alone.

Writes the clavicle tracks and saves (Perforce: check the assets out first), and tags the clip (metadata ClavicleEased)
so a second run skips it; `force` eases it again (from its current keys: only after a re-import). `dry` only reports.
Lost when a clip is re-imported (import_mocap_takes.py): run this again after. Log: Saved/Logs/ease_clavicles.txt.
"""
import glob
import json
import math
import sys
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
FOLDER = "/Game/Animation/Mocap"
TABLES = f"{REPO}/Saved/Logs/armhole_clavicle/*.json"
MARGIN = 0.08      # k taken this much further back than the measured limit, for builds not measured
WIDEN = 3          # captured frames: each eased frame's k spreads this far either side
SMOOTH = 4         # captured frames: then a box average this wide, twice
FLOOR = 0.05       # a measured k below this means the clavicle is not what puts the jacket there
ARGS = sys.argv[1:]
DRY, FORCE = "dry" in ARGS, "force" in ARGS
ONLY = [a for a in ARGS if a not in ("dry", "force", "quit")]
EAL = unreal.EditorAssetLibrary
AL = unreal.AnimationLibrary
LOG = open(f"{REPO}/Saved/Logs/ease_clavicles.txt", "w", encoding="utf-8")


def log(*parts):
    LOG.write(" ".join(str(p) for p in parts) + "\n")
    LOG.flush()


def slerp(a, b, t):
    d = sum(x * y for x, y in zip(a, b))
    if d < 0:
        b, d = tuple(-x for x in b), -d
    if d > 0.9995:
        q = tuple(x + (y - x) * t for x, y in zip(a, b))
    else:
        th = math.acos(d)
        s = math.sin(th)
        q = tuple(x * math.sin((1 - t) * th) / s + y * math.sin(t * th) / s for x, y in zip(a, b))
    n = math.sqrt(sum(x * x for x in q))
    return tuple(x / n for x in q)


def qmul(a, b):
    return (a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3],
            a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2],
            a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1],
            a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0])


def qinv(a):
    return (a[0], -a[1], -a[2], -a[3])


def table():
    """clip -> {'l': [k per captured frame], 'r': [...]}: the smallest k of every build measured."""
    out = {}
    for path in glob.glob(TABLES):
        for clip, row in json.load(open(path)).items():
            have = out.setdefault(clip, {"l": [1.0] * row["frames"], "r": [1.0] * row["frames"]})
            for side in "lr":
                have[side] = [min(a, b) for a, b in zip(have[side], row[side])]
    return out


def shape(ks):
    n = len(ks)
    # below FLOOR even the rest clavicle did not clear it: something else puts the jacket there, so leave the frame be
    k = [max(0.0, x - MARGIN) if FLOOR <= x < 1.0 else 1.0 for x in ks]
    k = [min(k[max(0, i - WIDEN):i + WIDEN + 1]) for i in range(n)]
    for _ in range(2):
        k = [sum(k[max(0, i - SMOOTH):i + SMOOTH + 1]) / len(k[max(0, i - SMOOTH):i + SMOOTH + 1]) for i in range(n)]
    return k


def at(ks, u):
    x = u * (len(ks) - 1)
    i = min(int(x), len(ks) - 2)
    return ks[i] + (ks[i + 1] - ks[i]) * (x - i)


def ease(name, ks):
    anim = EAL.load_asset(f"{FOLDER}/{name}")
    if not isinstance(anim, unreal.AnimSequence):
        log(f"{name:40s} no such clip")
        return
    if EAL.get_metadata_tag(anim, "ClavicleEased") and not FORCE:
        log(f"{name:40s} already eased")
        return
    ref = unreal.AnimPoseExtensions.get_reference_pose(anim.get_skeleton())
    n = AL.get_num_keys(anim)
    bones = ["clavicle_l", "upperarm_l", "clavicle_r", "upperarm_r"]
    keys = [AL.get_bone_poses_for_frame(anim, bones, i, False) for i in range(n)]
    quat = lambda x: (x.rotation.w, x.rotation.x, x.rotation.y, x.rotation.z)
    changed = []
    for s in (0, 2):
        bone, arm = bones[s], bones[s + 1]
        kk = shape(ks[bone[-1]])
        if min(kk) >= 0.999:
            continue
        r = unreal.AnimPoseExtensions.get_bone_pose(ref, bone, unreal.AnimPoseSpaces.LOCAL).rotation
        rest = (r.w, r.x, r.y, r.z)
        tracks = {bone: ([], [], []), arm: ([], [], [])}
        worst = (1.0, 0.0, 0)
        for i in range(n):
            c, u = keys[i][s], keys[i][s + 1]
            q = quat(c)
            k = at(kk, i / max(n - 1, 1))
            e = slerp(rest, q, k)
            # the upper arm keeps its captured direction: only the shoulder joint comes back with the clavicle
            ua = qmul(qmul(qinv(e), q), quat(u))
            d = abs(sum(a * b for a, b in zip(q, e)))
            worst = min(worst, (k, math.degrees(2 * math.acos(min(1.0, d))), i))
            for b, x, nq in ((bone, c, e), (arm, u, ua)):
                tracks[b][0].append(x.translation)
                tracks[b][1].append(unreal.Quat(nq[1], nq[2], nq[3], nq[0]))
                tracks[b][2].append(x.scale3d)
        for b, (pos, rot, scl) in tracks.items():
            changed.append((b, pos, rot, scl))
        eased = sum(1 for i in range(n) if at(kk, i / max(n - 1, 1)) < 0.999)
        log(f"{name:40s} {bone}: eased on {eased}/{n} keys, least k {worst[0]:.2f} (turned back {worst[1]:.1f} deg, key {worst[2]})")
    if not changed:
        log(f"{name:40s} clear as captured")
        return
    if DRY:
        return
    ctrl = anim.controller
    ctrl.open_bracket(unreal.Text("Ease clavicles off the protector"), False)
    for bone, pos, rot, scl in changed:
        ctrl.set_bone_track_keys(bone, pos, rot, scl, False)
    ctrl.close_bracket(False)
    EAL.set_metadata_tag(anim, "ClavicleEased", "1")
    if not EAL.save_loaded_asset(anim, False):
        log(name, "SAVE FAILED (check it out in Perforce)")


try:
    rows = table()
    log(f"{len(rows)} clips in the table ({len(glob.glob(TABLES))} files)")
    for clip in sorted(rows):
        name = f"AS_Mocap_{clip}"
        if ONLY and clip not in ONLY and name not in ONLY:
            continue
        ease(name, rows[clip])
    log("DONE")
except Exception:
    log("ERROR", traceback.format_exc())
LOG.close()
if "quit" in ARGS:
    unreal.SystemLibrary.quit_editor()
