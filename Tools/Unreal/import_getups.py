"""Import the keyed get-ups (Tools/Blender/build_getups.py) onto the production fighter skeleton.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/import_getups.py quit"

Reads Resources/Models/Animation/GetUps/GetUp_<Back|Front|Side>[_Mirror].fbx and makes /Game/Animation/GetUps/
AS_GetUp_<...> (re-imported in place when they exist: check them out in Perforce first), which the greybox plays when a
knocked-down fighter gets up (UOpenStanceCombatDebugSubsystem::StartGetUp). Placeholders until FAL-11 to FAL-13 are
captured. Log: Saved/Logs/import_getups.txt (each clip's length and its lowest ball bone, which should not go under
the mat).
"""
import os
import sys
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
SRC = f"{REPO}/Resources/Models/Animation/GetUps"
DEST = "/Game/Animation/GetUps"
BODY = "/Game/Characters/Fighters/Export/MH_FighterBase_Body"
EAL = unreal.EditorAssetLibrary
LOG = open(f"{REPO}/Saved/Logs/import_getups.txt", "w", encoding="utf-8")
NAMES = ["Back", "Front", "Side", "Kneel", "Back_Mirror", "Front_Mirror", "Side_Mirror", "Kneel_Mirror"]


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


try:
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX 0")
    skeleton = EAL.load_asset(BODY).get_editor_property("skeleton")
    ok = True
    for n in NAMES:
        fbx = f"{SRC}/GetUp_{n}.fbx"
        name = f"AS_GetUp_{n}"
        if not os.path.exists(fbx):
            log(name, "no FBX", fbx)
            ok = False
            continue
        log(name, "imported", import_clip(fbx, name, skeleton))
        if not EAL.save_asset(f"{DEST}/{name}", only_if_is_dirty=False):
            log(name, "SAVE FAILED (check it out in Perforce)")
            ok = False
        anim = EAL.load_asset(f"{DEST}/{name}")
        length = anim.get_play_length() if anim else 0
        log(name, f"{length:.3f}s", "frames", unreal.AnimationLibrary.get_num_frames(anim) if anim else 0)
    log("ALL OK" if ok else "CHECK")
    log("DONE")
except Exception:
    log("ERROR\n" + traceback.format_exc())
finally:
    LOG.close()
    if "quit" in sys.argv[1:]:
        unreal.SystemLibrary.quit_editor()
