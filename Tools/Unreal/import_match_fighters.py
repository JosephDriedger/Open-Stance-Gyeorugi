"""Import the match fighters: every premade fighter in the layered dobok with its sparring gear, per side.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/import_match_fighters.py [Key_Side ...] quit"

Reads Resources/Models/FinalRefinement/Match/Roster/<Key>_<Chung|Hong>/SK_Match_<Key>_<Side>.fbx
(Tools/Blender/build_match_fighters.sh) and writes /Game/Characters/Fighters/Match/<Key>_<Side>/SK_Match_<Key>_<Side> on the
production fighter skeleton (the placeholder clips' skeleton), with cloth on the belt tails, jacket skirt and trouser hems
(setup_match_cloth.py). The greybox match shows the chosen fighters with these.
With Key_Side names (MarcusBell_Chung ...) only those are imported. Existing assets are replaced. Log: Saved/Logs/import_match_fighters.txt.
"""
import json
import os
import sys
import traceback

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import setup_match_cloth  # noqa: E402
from matte_materials import matte_folder  # noqa: E402

REPO = "D:/Open-Stance-Gyeorugi"
SOURCE = f"{REPO}/Resources/Models/FinalRefinement/Match/Roster"
DEST = "/Game/Characters/Fighters/Match"
SKELETON_FROM = "/Game/Characters/Fighters/Export/MH_FighterBase_Body"
KEYS = [f["key"] for f in json.load(open(f"{REPO}/Tools/Blender/portrait_roster.json"))["fighters"]]
EAL = unreal.EditorAssetLibrary
ONLY = [a for a in sys.argv[1:] if a != "quit"]
LOG = open(f"{REPO}/Saved/Logs/import_match_fighters.txt", "w", encoding="utf-8")


def log(*parts):
    LOG.write(" ".join(str(p) for p in parts) + "\n")
    LOG.flush()


try:
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX 0")
    skeleton = EAL.load_asset(SKELETON_FROM).get_editor_property("skeleton")
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    for key in KEYS:
        for side in ("Chung", "Hong"):
            name = f"{key}_{side}"
            if ONLY and name not in ONLY:
                continue
            fbx = f"{SOURCE}/{name}/SK_Match_{name}.fbx"
            if not os.path.exists(fbx):
                log("missing", fbx)
                continue
            # Replacing an asset re-imports it with the settings stored on it, not these: switch its stored morph target
            # import on, or the protector's dents never arrive.
            existing = EAL.load_asset(f"{DEST}/{name}/SK_Match_{name}") if EAL.does_asset_exist(f"{DEST}/{name}/SK_Match_{name}") else None
            if isinstance(existing, unreal.SkeletalMesh):
                existing.get_editor_property("asset_import_data").set_editor_property("import_morph_targets", True)
            ui = unreal.FbxImportUI()
            ui.import_mesh = True
            ui.import_as_skeletal = True
            ui.mesh_type_to_import = unreal.FBXImportType.FBXIT_SKELETAL_MESH
            ui.automated_import_should_detect_type = False
            ui.import_animations = False
            ui.import_materials = True
            ui.import_textures = True
            ui.create_physics_asset = False
            ui.skeleton = skeleton
            # The chest protector's arm-press dents (add_protector_dents.py) and hem fold come in as morph targets; the game
            # drives the dents (OpenStanceFighterAnimInstance).
            ui.skeletal_mesh_import_data.set_editor_property("import_morph_targets", True)
            ui.skeletal_mesh_import_data.set_editor_property("normal_import_method", unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS)
            task = unreal.AssetImportTask()
            task.filename, task.destination_path, task.destination_name = fbx, f"{DEST}/{name}", f"SK_Match_{name}"
            task.automated, task.replace_existing, task.save, task.options = True, True, True, ui
            tools.import_asset_tasks([task])
            mesh = EAL.load_asset(f"{DEST}/{name}/SK_Match_{name}")
            if not isinstance(mesh, unreal.SkeletalMesh):
                log("import failed", name)
                continue
            matte_folder(f"{DEST}/{name}", log)   # the FBX import drops roughness: matte dobok, belt, lashes
            # Re-importing drops cloth: put the belt tails, jacket skirt and trouser hems back (setup_match_cloth.py).
            try:
                setup_match_cloth.setup(mesh, log)
            except Exception as error:   # an editor without the cloth helper built: import anyway, set up later
                log("cloth not set up", name, error)
            for path in EAL.list_assets(f"{DEST}/{name}", recursive=True):
                EAL.save_asset(path, only_if_is_dirty=True)
            dents = sum(1 for n in mesh.get_all_morph_target_names() if str(n).startswith("ArmPress_"))
            log("imported", name, "height %.1f cm" % (mesh.get_bounds().box_extent.z * 2), "arm-press morphs", dents)
    log("DONE")
except Exception:
    log("ERROR\n" + traceback.format_exc())
finally:
    LOG.close()
    if "quit" in sys.argv[1:]:
        unreal.SystemLibrary.quit_editor()
