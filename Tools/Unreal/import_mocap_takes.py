"""Import the clips retargeted by Tools/Mocap/retarget_takes.py onto the production fighter skeleton, add their root
curves, and check them.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/import_mocap_takes.py [verify] [session=<dir>] [Clip ...] quit"

Reads Resources/Mocap/Session_2026-11-23/Prepared/prepared_takes.json and Retarget/<Clip>[_Mirror]_Baked.fbx, and
creates /Game/Animation/Mocap/AS_Mocap_<Clip> and AS_Mocap_<Clip>_Mirror (re-imported in place when they exist: check
them out in Perforce first). With `verify` only the checks run.

Root curves (clips that travel or turn; the clip is in place, see Tools/Mocap/prepare_takes.py): float curves
RootForward and RootRight (cm, towards the opponent and to the fighter's right) and RootYaw (degrees, turned left +),
each from 0 at the clip's first frame, keyed at 60 fps. The _Mirror clip (left lead) has RootRight and RootYaw negated.

Checks per clip: 60 fps and the prepared length, all body tracks, no NaNs, a foot at the floor (ball bone within 1 cm of
rest height at some point, and, for clips that never leave the floor, within 6 cm all through), the head above the
pelvis, loops closing (first and last pose within 1 cm at hands, feet and pelvis), the lead foot (right, or left for
_Mirror) ahead along the fighter's forward (+Y) at the start and, for clips that change stance, the other foot at the
end, and the pelvis kept near the origin. Re-imported Mixed guard clips get their guard arm lowered again
(lower_guard_arm.py). Log: Saved/Logs/import_mocap_takes.txt. The sampled bone positions go to
Saved/Logs/mocap_takes_poses/<asset>.json for the visual pass (Tools/Mocap/draw_clip_strips.py).
"""
import json
import math
import os
import sys
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
# session=Resources/Mocap/TestSession_2026-11-10 for Subject 1's test takes (the kick)
SESSION = next((f"{REPO}/{a[8:]}" for a in sys.argv[1:] if a.startswith("session=")), f"{REPO}/Resources/Mocap/Session_2026-11-23")
SRC = f"{SESSION}/Retarget"
DEST = "/Game/Animation/Mocap"
MOVES = "/Game/Animation/Moves"   # captured technique montages (Docs/Combat_Data.md), beside Moves/Placeholder
BODY = "/Game/Characters/Fighters/Export/MH_FighterBase_Body"
EAL = unreal.EditorAssetLibrary
LOG = open(f"{REPO}/Saved/Logs/import_mocap_takes.txt", "w", encoding="utf-8")
VERIFY_ONLY = "verify" in sys.argv[1:]
REST_BALL = 1.05   # cm, OpenStance_Medium_Sparring characterization stance (retarget_c3d.py rest_ball_height_cm)
# Clips that leave the floor (hops, spins) or end in the other stance
AIRBORNE = ("StanceSwitch", "StanceSwitch_Advance", "StanceSwitch_Retreat", "StanceSwitch_Hop", "ChamberHop_Back",
            "Hit_DuringSpin", "Chamber_High_Rear", "TurnAround", "Roundhouse_Trunk")
SWITCHES = ("StanceSwitch", "StanceSwitch_Advance", "StanceSwitch_Retreat", "Chamber_High_Rear")
# Kicks (Tools/Mocap/prepare_takes.py kind 'kick'): thrown with the right (rear) leg from left lead, so the left foot
# leads at the start; they end with the kicking foot back down (prepare_takes.kick_window)
KICKS = ("Roundhouse_Trunk",) if "TestSession" in SESSION else ()   # Subject 1's test kick; Subject 2's techniques are checked from their cut (below)
# clips cut before 2026-11-30, checked as they always were
LEGACY = ("Guard_LowCompact", "GuardChange_CrossToLow", "GuardChange_HighToCross", "GuardChange_CrossToHigh",
          "GuardChange_LowToMixed", "GuardChange_MixedToLow", "StanceSwitch_Hop", "Joonbi_ToGuard", "Charyeot", "Joonbi",
          "Bow", "Step_Forward", "Step_Back", "Advance", "Retreat", "Step_ForwardLong", "Step_BackLong", "SideStep_Left",
          "SideStep_Right", "Strafe_Left", "Strafe_Right", "Circle_Left", "Circle_Right", "Step_ForwardLeft",
          "Step_ForwardRight", "Step_BackLeft", "Step_BackRight", "Pivot45_Right", "Pivot45_Left", "Pivot90_Right",
          "Pivot90_Left", "TurnAround", "ChamberHop_Back", "Hit_DuringSpin")
NO_LEAD = ("Charyeot", "Joonbi", "Bow", "Joonbi_ToGuard", "Hit_DuringSpin")   # feet level, or the spin starts mid-turn
CHAIN = {"pelvis": "root", "spine_01": "pelvis", "spine_02": "spine_01", "spine_03": "spine_02", "spine_04": "spine_03",
         "spine_05": "spine_04", "clavicle_l": "spine_05", "upperarm_l": "clavicle_l", "lowerarm_l": "upperarm_l",
         "hand_l": "lowerarm_l", "clavicle_r": "spine_05", "upperarm_r": "clavicle_r", "lowerarm_r": "upperarm_r",
         "hand_r": "lowerarm_r", "thigh_l": "pelvis", "calf_l": "thigh_l", "foot_l": "calf_l", "ball_l": "foot_l",
         "thigh_r": "pelvis", "calf_r": "thigh_r", "foot_r": "calf_r", "ball_r": "foot_r", "neck_01": "spine_05",
         "neck_02": "neck_01", "head": "neck_02", "root": None}


# Bones sampled for the checks, and written to POSES for Tools/Mocap/draw_clip_strips.py (component space, cm)
POSE_BONES = ("pelvis", "spine_05", "neck_01", "head", "clavicle_l", "upperarm_l", "lowerarm_l", "hand_l", "clavicle_r",
              "upperarm_r", "lowerarm_r", "hand_r", "thigh_l", "calf_l", "foot_l", "ball_l", "thigh_r", "calf_r", "foot_r", "ball_r")
POSES = f"{REPO}/Saved/Logs/mocap_takes_poses"


def log(*parts):
    LOG.write(" ".join(str(p) for p in parts) + "\n")
    LOG.flush()


def import_clip(fbx, name, skeleton):
    ui = unreal.FbxImportUI()
    ui.import_mesh = False
    ui.import_animations = True
    ui.import_as_skeletal = True
    ui.mesh_type_to_import = unreal.FBXImportType.FBXIT_ANIMATION
    ui.automated_import_should_detect_type = False
    ui.import_materials = False
    ui.import_textures = False
    ui.skeleton = skeleton
    ad = ui.anim_sequence_import_data
    ad.set_editor_property("animation_length", unreal.FBXAnimationLengthImportType.FBXALIT_EXPORTED_TIME)
    ad.set_editor_property("remove_redundant_keys", False)
    ad.set_editor_property("import_bone_tracks", True)
    task = unreal.AssetImportTask()
    task.filename, task.destination_path, task.destination_name = fbx, DEST, name
    task.automated, task.replace_existing, task.save, task.options = True, True, False, ui
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    return list(task.get_editor_property("imported_object_paths"))


def add_root_curves(anim, root, mirror):
    """RootForward / RootRight / RootYaw from the 120 Hz prepared curves, keyed at 60 fps."""
    sign = {"forward_cm": 1.0, "right_cm": -1.0 if mirror else 1.0, "yaw_deg": -1.0 if mirror else 1.0}
    names = {"forward_cm": "RootForward", "right_cm": "RootRight", "yaw_deg": "RootYaw"}
    for key, curve in names.items():
        vals = root[key][::2]
        times = [i / 60.0 for i in range(len(vals))]
        if unreal.AnimationLibrary.does_curve_exist(anim, curve, unreal.RawCurveTrackTypes.RCT_FLOAT):
            unreal.AnimationLibrary.remove_curve(anim, curve, False)
        unreal.AnimationLibrary.add_curve(anim, curve, unreal.RawCurveTrackTypes.RCT_FLOAT, False)
        unreal.AnimationLibrary.add_float_curve_keys(anim, curve, times, [sign[key] * v for v in vals])


def cs(anim, bone, t):
    """Component-space position of bone at time t (local poses chained up to the root)."""
    xf = unreal.AnimationLibrary.get_bone_pose_for_time(anim, bone, t, False)
    b = CHAIN.get(bone)
    while b:
        xf = xf.multiply(unreal.AnimationLibrary.get_bone_pose_for_time(anim, b, t, False))
        b = CHAIN.get(b)
    p = xf.translation
    return (p.x, p.y, p.z)


def montage_source(montage):
    try:
        for track in montage.get_editor_property("slot_anim_tracks"):
            for seg in track.get_editor_property("anim_track").get_editor_property("anim_segments"):
                ref = seg.get_editor_property("anim_reference")
                if ref:
                    return ref.get_path_name()
    except Exception:
        return None
    return None


def kick_montage(clip, name, mirror, montage_name=None):
    """The DT_MoveData montage the clip plays as: montage_name from the cut (Tools/Mocap/prepare_takes.py
    montage_names: AM_<Move>[_Lead]_<Leg>, named for the throwing leg), or for Subject 1's test kick AM_<Clip>_Right
    (the clip: right leg from left lead) / AM_<Clip>_Left (its _Mirror). An existing montage that plays another clip
    (the leg a name stands for moved to another capture) is made again; otherwise it is kept."""
    path = f"{MOVES}/{montage_name}" if montage_name else f"{MOVES}/AM_{clip}_{'Left' if mirror else 'Right'}"
    source = f"{DEST}/{name}"
    if EAL.does_asset_exist(path):
        had = montage_source(EAL.load_asset(path))
        if had and not had.startswith(source + "."):
            log(name, "montage", path, "played", had, "- made again")
            EAL.delete_asset(path)
    if not EAL.does_asset_exist(path):
        factory = unreal.AnimMontageFactory()
        factory.set_editor_property("source_animation", EAL.load_asset(f"{DEST}/{name}"))
        unreal.AssetToolsHelpers.get_asset_tools().create_asset(path.rsplit("/", 1)[1], MOVES, unreal.AnimMontage, factory)
        EAL.save_asset(path, only_if_is_dirty=False)
    montage = EAL.load_asset(path)
    log(name, "montage", path, f"{montage.get_play_length():.3f}s" if montage else "FAILED")


def check(clip, name, info, mirror):
    anim = EAL.load_asset(f"{DEST}/{name}")
    if not isinstance(anim, unreal.AnimSequence):
        log(name, "MISSING")
        return False
    kind = info["kind"]
    loop = kind in ("loop", "hold", "travel_loop")
    length = anim.get_play_length()
    frames = unreal.AnimationLibrary.get_num_frames(anim)
    tracks = [str(n) for n in unreal.AnimationLibrary.get_animation_track_names(anim)]
    missing = [b for b in CHAIN if b not in tracks]
    n = 60
    times = [length * i / n for i in range(n + 1)]
    P = {b: [cs(anim, b, t) for t in times] for b in POSE_BONES}
    os.makedirs(POSES, exist_ok=True)
    json.dump(dict(times=times, bones={b: [[round(c, 2) for c in p] for p in v] for b, v in P.items()}),
              open(f"{POSES}/{name}.json", "w", encoding="utf-8"))
    nan = any(math.isnan(c) for v in P.values() for p in v for c in p)
    low = [min(l[2], r[2]) for l, r in zip(P["ball_l"], P["ball_r"])]
    # a foot reaches the floor; loops and holds stay on it all through (techniques, hops, steps and hits lift a foot)
    strict = kind in ("loop", "hold", "change", "travel_loop") and clip not in AIRBORNE and info.get("section") != "knee"
    floor_ok = abs(min(low) - REST_BALL) < 1.0 and (not strict or max(low) < REST_BALL + 6.0)
    head_ok = all(h[2] > p[2] + 40 for h, p in zip(P["head"], P["pelvis"]))
    seam = max(math.dist(P[b][0], P[b][-1]) for b in ("hand_l", "hand_r", "foot_l", "foot_r", "pelvis"))
    seam_ok = (not loop) or seam < 1.0
    k = max(1, n // 10)
    lead0 = sum(r[1] - l[1] for l, r in zip(P["foot_l"][:k], P["foot_r"][:k])) / k
    lead1 = sum(r[1] - l[1] for l, r in zip(P["foot_l"][-k:], P["foot_r"][-k:])) / k
    want = -1 if mirror else 1
    if clip in KICKS:
        want = -want
    if clip in KICKS or clip in SWITCHES or clip in NO_LEAD or clip in LEGACY:
        lead_ok = clip in NO_LEAD or (clip in KICKS and lead0 * want > 20) or (lead0 * want > 20 and (lead1 * want < -20 if clip in SWITCHES else lead1 * want > 20))
    else:
        # the lead the cut take has at the start (and, unless the feet end level, at the end): right ankle ahead, mm
        s0, s1 = info.get("right_ankle_ahead_mm_start_end", (0, 0))
        w0, w1 = (-s0, -s1) if mirror else (s0, s1)
        lead_ok = (abs(w0) < 60 or lead0 * w0 > 0) and (info.get("kind") == "kick" or abs(w1) < 60 or lead1 * w1 > 0)
    pel_xy = max(math.hypot(p[0], p[1]) for p in P["pelvis"])
    # A back-leg kick lands forward onto the kicking foot (the cut ends with it down), carrying the hips up to ~95 cm: the
    # game holds them at the simulation's position all through the technique.
    pel_ok = pel_xy < (30 if kind in ("loop", "hold", "change") else 100 if clip in KICKS or kind == "kick" else 60)
    want_len = info["seconds"]
    len_ok = abs(length - want_len) < 0.05 and abs(frames / max(length, 1e-6) - 60) < 1.5
    curves = [str(c) for c in unreal.AnimationLibrary.get_animation_curve_names(anim, unreal.RawCurveTrackTypes.RCT_FLOAT)]
    root_ok = ("root" not in info) or all(c in curves for c in ("RootForward", "RootRight", "RootYaw"))
    end = ""
    if "root" in info:
        vals = [unreal.AnimationLibrary.get_float_value_at_time(anim, c, length) if hasattr(unreal.AnimationLibrary, "get_float_value_at_time") else None
                for c in ("RootForward", "RootRight", "RootYaw")]
        end = f" | root end {vals}"
    ok = not missing and not nan and floor_ok and head_ok and seam_ok and lead_ok and pel_ok and len_ok and root_ok
    log(f"{name:40s} {'PASS' if ok else 'CHECK'} {kind:11s} {length:5.2f}s (want {want_len:.2f}) {frames / max(length, 1e-6):4.0f}fps"
        f" missing {missing} nan {nan} | lowest ball {min(low):5.2f}..{max(low):5.2f} | head ok {head_ok}"
        f" | seam {seam:5.2f}cm{'' if loop else ' (n/a)'} | right-minus-left foot along +Y start {lead0:6.1f} end {lead1:6.1f}"
        f" | pelvis from origin <= {pel_xy:4.1f} | curves {curves}{end}")
    return ok


try:
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX 0")
    prep = json.load(open(f"{SESSION}/Prepared/prepared_takes.json", encoding="utf-8"))
    only = [a for a in sys.argv[1:] if a not in ("verify", "quit") and not a.startswith("session=")]
    body = EAL.load_asset(BODY)
    skeleton = body.get_editor_property("skeleton")
    log("skeleton", skeleton.get_path_name())
    results = {}
    for clip, info in prep["clips"].items():
        if only and clip not in only:
            continue
        for suffix in ("", "_Mirror"):
            name = f"AS_Mocap_{clip}{suffix}"
            fbx = f"{SRC}/{clip}{suffix}_Baked.fbx"
            if not VERIFY_ONLY:
                if not os.path.exists(fbx):
                    log(name, "no FBX", fbx)
                    results[name] = False
                    continue
                log(name, "imported", import_clip(fbx, name, skeleton))
                anim = EAL.load_asset(f"{DEST}/{name}")
                # fresh retarget data: fix_mocap_twist.py has not raised its hips yet (a re-import keeps old curves)
                if unreal.AnimationLibrary.does_curve_exist(anim, "MocapHipRaise", unreal.RawCurveTrackTypes.RCT_FLOAT):
                    unreal.AnimationLibrary.remove_curve(anim, "MocapHipRaise", False)
                if "root" in info:
                    add_root_curves(anim, info["root"], suffix == "_Mirror")
                if not EAL.save_asset(f"{DEST}/{name}", only_if_is_dirty=False):
                    log(name, "SAVE FAILED (read-only? check it out in Perforce)")
            results[name] = check(clip, name, info, suffix == "_Mirror")
            if not VERIFY_ONLY and (info.get("montages") or clip in KICKS):
                kick_montage(clip, name, suffix == "_Mirror", (info.get("montages") or {}).get(suffix))
    log("ALL PASS" if all(results.values()) else f"CHECK {[k for k, v in results.items() if not v]}")
    # A re-import brings back the captured guard arm in the Mixed guard and the changes into and out of it: lower it again
    # (Tools/Unreal/lower_guard_arm.py; it leaves a clip already lowered alone). Lost on a re-import before this ran
    # here, the forearm went back through the chest protector.
    if not VERIFY_ONLY:
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        import lower_guard_arm  # noqa: E402
        lowered = [n for n in lower_guard_arm.DEFAULT_CLIPS if n in results]
        if lowered:
            log("guard arm lowered again" if lower_guard_arm.run(lowered) else "GUARD ARM LOWERING FAILED", lowered)
    log("DONE")
except Exception:
    log("ERROR\n" + traceback.format_exc())
finally:
    LOG.close()
    if "quit" in sys.argv[1:]:
        unreal.SystemLibrary.quit_editor()
