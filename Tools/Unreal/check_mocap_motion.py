"""Run in the editor: find twitches and held (repeated) frames in the imported mocap clips.

    UnrealEditor-Cmd OpenStance.uproject -ExecCmds="py Tools/Unreal/check_mocap_motion.py [clip ...] [quit]"

Samples every frame (60 fps) of each /Game/Animation/Mocap/AS_Mocap_* sequence (or the named clips and their mirrors)
at the hands, forearms, feet, shins, head and pelvis in component space, and reports to
Saved/Logs/check_mocap_motion.txt:
  twitch  a frame whose acceleration is far above the clip's own around it (a pop: a joint jumps and comes back)
  hold    a run of frames where nothing moves between moving frames (a frame repeated in place of the motion)
"""
import math
import os
import sys

import unreal

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
LOG = os.path.join(REPO, "Saved", "Logs", "check_mocap_motion.txt")
DEST = "/Game/Animation/Mocap"
BONES = ("pelvis", "head", "hand_l", "hand_r", "lowerarm_l", "lowerarm_r", "foot_l", "foot_r", "calf_l", "calf_r")
CHAIN = {"pelvis": "root", "spine_01": "pelvis", "spine_02": "spine_01", "spine_03": "spine_02", "spine_04": "spine_03",
         "spine_05": "spine_04", "neck_01": "spine_05", "neck_02": "neck_01", "head": "neck_02",
         "clavicle_l": "spine_05", "upperarm_l": "clavicle_l", "lowerarm_l": "upperarm_l", "hand_l": "lowerarm_l",
         "clavicle_r": "spine_05", "upperarm_r": "clavicle_r", "lowerarm_r": "upperarm_r", "hand_r": "lowerarm_r",
         "thigh_l": "pelvis", "calf_l": "thigh_l", "foot_l": "calf_l", "thigh_r": "pelvis", "calf_r": "thigh_r",
         "foot_r": "calf_r"}
AL = unreal.AnimationLibrary
out = open(LOG, "w", encoding="utf-8")


def log(*parts):
    line = " ".join(str(p) for p in parts)
    out.write(line + "\n")
    out.flush()
    unreal.log(line)


def chain_of(bone):
    names = [bone]
    while CHAIN.get(names[-1]):
        names.append(CHAIN[names[-1]])
    return names


NEED = sorted({b for bone in BONES for b in chain_of(bone)})


def positions(anim, t):
    local = dict(zip(NEED, AL.get_bone_poses_for_time(anim, NEED, t, False)))
    res = {}
    for bone in BONES:
        xf = None
        for b in chain_of(bone):
            xf = local[b] if xf is None else xf.multiply(local[b])
        p = xf.translation
        res[bone] = (p.x, p.y, p.z)
    return res


def median(v):
    v = sorted(v)
    return v[len(v) // 2] if v else 0.0


def scan(name):
    anim = unreal.EditorAssetLibrary.load_asset(f"{DEST}/{name}")
    if not isinstance(anim, unreal.AnimSequence):
        return
    n = AL.get_num_frames(anim)
    length = anim.get_play_length()
    times = [length * i / n for i in range(n + 1)]
    P = [positions(anim, t) for t in times]
    found = []
    for bone in BONES:
        pts = [p[bone] for p in P]
        vel = [math.dist(a, b) for a, b in zip(pts, pts[1:])]
        acc = [math.dist([c - 2 * b + a for a, b, c in zip(pts[i - 1], pts[i], pts[i + 1])], (0, 0, 0))
               for i in range(1, len(pts) - 1)]
        for i in range(len(acc)):
            local = acc[max(0, i - 6):i - 1] + acc[i + 2:i + 7]
            ref = median(local) if local else 0.0
            if acc[i] > 1.5 and acc[i] > 5 * ref + 0.5:
                found.append((i + 1, "twitch", bone, f"accel {acc[i]:.2f} cm/frame2 vs {ref:.2f} around"))
        # held: a frame that does not move while the frames either side move clearly
        for i in range(1, len(vel) - 1):
            if vel[i] < 0.02 and vel[i - 1] > 0.5 and vel[i + 1] > 0.5:
                found.append((i, "hold", bone, f"still {vel[i]:.3f} cm between moves of {vel[i-1]:.2f} and {vel[i+1]:.2f}"))
    frames = {}
    for f, kind, bone, msg in found:
        frames.setdefault((f, kind), []).append(f"{bone} {msg}")
    log(f"{name:42s} {n:4d} frames  twitches {len({f for f, k in frames if k == 'twitch'}):3d}  holds {len({f for f, k in frames if k == 'hold'}):3d}")
    for (f, kind), what in sorted(frames.items()):
        log(f"    frame {f:4d} ({f / 60:5.2f}s) {kind:6s} {'; '.join(what[:3])}{' ...' if len(what) > 3 else ''}")


try:
    wanted = [a for a in sys.argv[1:] if not a.startswith("-") and a != "quit"]
    names = sorted(a.split(".")[0].split("/")[-1] for a in unreal.EditorAssetLibrary.list_assets(DEST, recursive=False)
                   if "/AS_Mocap_" in a)
    if wanted:
        names = [nm for nm in names if nm.replace("AS_Mocap_", "").replace("_Mirror", "") in wanted]
    log(f"{len(names)} clips")
    for nm in names:
        scan(nm)
    log("DONE")
except Exception:
    import traceback
    log("ERROR", traceback.format_exc())
out.close()
if "quit" in sys.argv[1:]:
    unreal.SystemLibrary.quit_editor()
