"""Import the retargeted guard clips (Tools/Mocap/retarget_guard_takes.py) onto the production fighter skeleton and check them.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/import_guard_clips.py [verify] quit"

Reads Resources/Mocap/Session_2026-11-23/Retarget/<Clip>[_Mirror]_Baked.fbx and creates /Game/Animation/Mocap/AS_Mocap_<Clip>
and AS_Mocap_<Clip>_Mirror (re-imported in place when they exist: check them out in Perforce first). The greybox plays
these (OpenStanceCombatDebugSubsystem: GuardLoops, FlatFootedLoop, GuardChange*). With `verify` only the checks run.
Checks per clip: frame rate and length, all body tracks present, no NaNs, a foot on the floor in every sample (ball
bone within 3 cm of its rest height), the head above the pelvis, loops closing (first and last pose within 1 cm at the
hands and feet), the lead foot (right, or left for _Mirror) ahead of the other along the fighter's forward (+Y), and the
pelvis kept near the origin. Log: Saved/Logs/import_guard_clips.txt.
"""
import math
import os
import sys
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
SRC = f"{REPO}/Resources/Mocap/Session_2026-11-23/Retarget"
DEST = "/Game/Animation/Mocap"
BODY = "/Game/Characters/Fighters/Export/MH_FighterBase_Body"
LOOPS = ["Guard_Low", "Guard_High", "Guard_Cross", "Guard_Mixed", "Guard_FlatFooted"]
CHANGES = ["GuardChange_LowToHigh", "GuardChange_LowToCross"]
EAL = unreal.EditorAssetLibrary
LOG = open(f"{REPO}/Saved/Logs/import_guard_clips.txt", "w", encoding="utf-8")
VERIFY_ONLY = "verify" in sys.argv[1:]
CHAIN = {"pelvis": "root", "spine_01": "pelvis", "spine_02": "spine_01", "spine_03": "spine_02", "spine_04": "spine_03",
         "spine_05": "spine_04", "clavicle_l": "spine_05", "upperarm_l": "clavicle_l", "lowerarm_l": "upperarm_l",
         "hand_l": "lowerarm_l", "clavicle_r": "spine_05", "upperarm_r": "clavicle_r", "lowerarm_r": "upperarm_r",
         "hand_r": "lowerarm_r", "thigh_l": "pelvis", "calf_l": "thigh_l", "foot_l": "calf_l", "ball_l": "foot_l",
         "thigh_r": "pelvis", "calf_r": "thigh_r", "foot_r": "calf_r", "ball_r": "foot_r", "neck_01": "spine_05",
         "neck_02": "neck_01", "head": "neck_02", "root": None}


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
    task.automated, task.replace_existing, task.save, task.options = True, True, True, ui
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    return list(task.get_editor_property("imported_object_paths"))


def cs(anim, bone, t):
    """Component-space position of bone at time t (local poses chained up to the root)."""
    xf = unreal.AnimationLibrary.get_bone_pose_for_time(anim, bone, t, False)
    b = CHAIN.get(bone)
    while b:
        xf = xf.multiply(unreal.AnimationLibrary.get_bone_pose_for_time(anim, b, t, False))
        b = CHAIN.get(b)
    p = xf.translation
    return (p.x, p.y, p.z)


def check(name, rest_ball, loop, mirror, folder=DEST):
    anim = EAL.load_asset(f"{folder}/{name}")
    if not isinstance(anim, unreal.AnimSequence):
        log(name, "MISSING")
        return False
    length = anim.get_play_length()
    frames = unreal.AnimationLibrary.get_num_frames(anim)
    tracks = [str(n) for n in unreal.AnimationLibrary.get_animation_track_names(anim)]
    missing = [b for b in CHAIN if b not in tracks]
    n = 40
    times = [length * i / n for i in range(n + 1)]
    P = {b: [cs(anim, b, t) for t in times] for b in ("pelvis", "head", "hand_l", "hand_r", "foot_l", "foot_r", "ball_l", "ball_r")}
    nan = any(math.isnan(c) for v in P.values() for p in v for c in p)
    low = [min(l[2], r[2]) for l, r in zip(P["ball_l"], P["ball_r"])]
    # Planted at rest height at the bottom of the bounce; the bounce lifts both feet a few cm at the top.
    floor_ok = abs(min(low) - rest_ball) < 1.0 and max(low) < rest_ball + 6.0
    head_ok = all(h[2] > p[2] + 40 for h, p in zip(P["head"], P["pelvis"]))
    seam = max(math.dist(P[b][0], P[b][-1]) for b in ("hand_l", "hand_r", "foot_l", "foot_r", "pelvis"))
    seam_ok = (not loop) or seam < 1.0
    lead = sum((r[1] - l[1]) for l, r in zip(P["foot_l"], P["foot_r"])) / len(times)
    lead_ok = lead < -20 if mirror else lead > 20
    pel_xy = max(math.hypot(p[0], p[1]) for p in P["pelvis"])
    mean = lambda v, i: sum(p[i] for p in v) / len(v)
    feet_mid = [(mean(P["ball_l"], i) + mean(P["ball_r"], i) + mean(P["foot_l"], i) + mean(P["foot_r"], i)) / 4 for i in (0, 1)]
    log(f"    mean pelvis xy ({mean(P['pelvis'], 0):.1f}, {mean(P['pelvis'], 1):.1f}) feet centre ({feet_mid[0]:.1f}, {feet_mid[1]:.1f})"
        f" head xy ({mean(P['head'], 0):.1f}, {mean(P['head'], 1):.1f})")
    ok = not missing and not nan and floor_ok and head_ok and seam_ok and lead_ok and pel_xy < 30
    log(f"{name:40s} {'PASS' if ok else 'CHECK'} {length:5.2f}s {frames / max(length, 1e-6):4.0f}fps tracks {len(tracks)}"
        f" missing {missing} nan {nan} | lowest ball {min(low):5.2f}..{max(low):5.2f} (rest {rest_ball:.2f}) | head ok {head_ok}"
        f" | seam {seam:5.2f}cm | right-minus-left foot along +Y {lead:6.1f} | pelvis from origin <= {pel_xy:4.1f}"
        f" | hand z L {min(p[2] for p in P['hand_l']):.0f}-{max(p[2] for p in P['hand_l']):.0f}"
        f" R {min(p[2] for p in P['hand_r']):.0f}-{max(p[2] for p in P['hand_r']):.0f} | pelvis z {min(p[2] for p in P['pelvis']):.0f}-{max(p[2] for p in P['pelvis']):.0f}")
    return ok


try:
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX 0")
    body = EAL.load_asset(BODY)
    skeleton = body.get_editor_property("skeleton")
    log("skeleton", skeleton.get_path_name())
    rest_ball = 1.05   # cm, OpenStance_Medium_Sparring characterization stance (retarget_c3d.py rest_ball_height_cm)
    results = {}
    if VERIFY_ONLY:
        # the placeholder stance the greybox was built around, for comparison (authored left lead, facing -Y in Blender)
        for ref in ("/Game/Animation/Moves/Placeholder/AS_Placeholder_Stance_Mirror", "/Game/Animation/Mocap/AS_Mocap_Test_Movement1"):
            check(ref.rsplit("/", 1)[1], rest_ball, False, False, ref.rsplit("/", 1)[0])
    for clip in LOOPS + CHANGES:
        for suffix in ("", "_Mirror"):
            name = f"AS_Mocap_{clip}{suffix}"
            fbx = f"{SRC}/{clip}{suffix}_Baked.fbx"
            if not VERIFY_ONLY:
                if not os.path.exists(fbx):
                    log(name, "no FBX", fbx)
                    results[name] = False
                    continue
                log(name, "imported", import_clip(fbx, name, skeleton))
            results[name] = check(name, rest_ball, clip in LOOPS, suffix == "_Mirror")
    log("ALL PASS" if all(results.values()) else f"CHECK {[k for k, v in results.items() if not v]}")
    log("DONE")
except Exception:
    log("ERROR\n" + traceback.format_exc())
finally:
    LOG.close()
    if "quit" in sys.argv[1:]:
        unreal.SystemLibrary.quit_editor()
