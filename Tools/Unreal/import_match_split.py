"""Import the match fighters as separate assets: each fighter's body (with its dobok) and each build's sparring gear.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/import_match_split.py [Key ...] [gear=<Kind>_<Sex>,...] quit"

Reads Resources/Models/FinalRefinement/Match/Split (Tools/Blender/build_match_fighters.sh, export_portrait_fighter.py
--split):
  - <Key>/SK_Match_<Key>_Body.fbx -> /Game/Characters/Fighters/Match/<Key>/SK_Match_<Key>_Body: body, head, hair and the
    dobok with its belt, the same for both sides; cloth on the belt tails, jacket skirt and trouser hems
    (setup_match_cloth.py).
  - Gear/<Build>/Chung/SK_MatchGear_<Build>_<Part>.fbx -> /Game/Characters/Fighters/Match/Gear/<Build>/SK_MatchGear_<Build>_<Part>
    for Protector, Helmet, Gloves and FootGuards, on the same skeleton; the game has them follow the body's pose.
  - Gear/<Build>/Hong/...: the Hong protector and helmet, imported for their materials only, which stay in
    /Game/Characters/Fighters/Match/Gear/<Build>/Hong; the mesh is deleted. The game swaps each gear slot whose material
    has a same-named one there (the team-coloured foam and shell) for the Hong side.
With keys only those fighters' bodies are imported, with gear=... only those builds' gear (default: every fighter and
build there is a file for). Existing assets are replaced; gear meshes are deleted first, so their material slots come
from the FBX alone. Log: Saved/Logs/import_match_split.txt.
"""
import json
import os
import sys
import traceback

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import setup_match_cloth  # noqa: E402

REPO = "D:/Open-Stance-Gyeorugi"
SOURCE = f"{REPO}/Resources/Models/FinalRefinement/Match/Split"
DEST = "/Game/Characters/Fighters/Match"
SKELETON_FROM = "/Game/Characters/Fighters/Export/MH_FighterBase_Body"
ROSTER = json.load(open(f"{REPO}/Tools/Blender/portrait_roster.json"))["fighters"]
GEAR_PARTS = ("Protector", "Helmet", "Gloves", "FootGuards")
EAL = unreal.EditorAssetLibrary
ARGS = [a for a in sys.argv[1:] if a != "quit"]
ONLY_KEYS = [a for a in ARGS if "=" not in a and a not in ("texturesonly", "gearonly")]
ONLY_GEAR = next((a.split("=", 1)[1].split(",") for a in ARGS if a.startswith("gear=")), [])
LOG = open(f"{REPO}/Saved/Logs/import_match_split.txt", "w", encoding="utf-8")


def log(*parts):
    LOG.write(" ".join(str(p) for p in parts) + "\n")
    LOG.flush()


def import_mesh(fbx, folder, name, skeleton, tools, fresh=False):
    path = f"{folder}/{name}"
    # fresh: the old asset goes first, so the material slots come from the FBX alone. Replacing a mesh keeps its old slot
    # list and matches the faces to it by position: the Tall_Female protector kept a white yoke slot the rebuilt
    # protector no longer has, and its blue shell showed white. (The game loads gear by path, so nothing refers to it.)
    if fresh and EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    # Replacing an asset re-imports it with the settings stored on it: switch its morph target import on, or the
    # protector's and jacket's arm-press dents never arrive.
    if EAL.does_asset_exist(path):
        existing = EAL.load_asset(path)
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
    ui.skeletal_mesh_import_data.set_editor_property("import_morph_targets", True)
    ui.skeletal_mesh_import_data.set_editor_property("normal_import_method", unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS)
    task = unreal.AssetImportTask()
    task.filename, task.destination_path, task.destination_name = fbx, folder, name
    task.automated, task.replace_existing, task.save, task.options = True, True, True, ui
    tools.import_asset_tasks([task])
    mesh = EAL.load_asset(path)
    return mesh if isinstance(mesh, unreal.SkeletalMesh) else None


TINTED = ("M_Skin_Body", "M_Skin_Head", "M_Eye", "M_Eyelashes")


def reimport_textures(source, folder, tools):
    """The fighter's tinted textures over the assets of the same names in its folder (colour, sRGB)."""
    tasks = []
    for name in TINTED:
        png = f"{source}/{name}.png"
        if not os.path.exists(png):
            continue
        task = unreal.AssetImportTask()
        task.filename, task.destination_path, task.destination_name = png, folder, name
        task.automated, task.replace_existing, task.save = True, True, True
        tasks.append(task)
    if tasks:
        tools.import_asset_tasks(tasks)
    for name in TINTED:
        tex = EAL.load_asset(f"{folder}/{name}") if EAL.does_asset_exist(f"{folder}/{name}") else None
        if isinstance(tex, unreal.Texture2D):
            tex.set_editor_property("srgb", True)
            EAL.save_loaded_asset(tex)
    log("textures", folder.rsplit("/", 1)[-1], [t.destination_name for t in tasks])


def matte_lashes(folder):
    """The lash materials matte. FBX import drops roughness and specular, and the lower lash cards face up into the light:
    with the default shine they read as a pale grey band under the eye."""
    MEL = unreal.MaterialEditingLibrary
    for path in EAL.list_assets(folder, recursive=False):
        name = path.rsplit("/", 1)[-1].split(".")[0]
        if "Eyelashes" not in name:
            continue
        mat = EAL.load_asset(path)
        if not isinstance(mat, unreal.Material):
            continue
        for prop, value, y in ((unreal.MaterialProperty.MP_SPECULAR, 0.0, 300), (unreal.MaterialProperty.MP_ROUGHNESS, 1.0, 400)):
            node = MEL.create_material_expression(mat, unreal.MaterialExpressionConstant, -300, y)
            node.set_editor_property("r", value)
            MEL.connect_material_property(node, "", prop)
        MEL.recompile_material(mat)
        EAL.save_loaded_asset(mat)
        log("matte lashes", name)


def save_folder(folder):
    for path in EAL.list_assets(folder, recursive=True):
        EAL.save_asset(path, only_if_is_dirty=True)


try:
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX 0")
    skeleton = EAL.load_asset(SKELETON_FROM).get_editor_property("skeleton")
    tools = unreal.AssetToolsHelpers.get_asset_tools()

    if "texturesonly" in ARGS:
        # Only each fighter's tinted textures (skin, eyes), meshes untouched.
        for f in ROSTER:
            if not ONLY_KEYS or f["key"] in ONLY_KEYS:
                reimport_textures(f"{SOURCE}/{f['key']}/ExportTextures/Textures", f"{DEST}/{f['key']}", tools)
                matte_lashes(f"{DEST}/{f['key']}")
        ROSTER_TO_IMPORT = []
    elif "gearonly" in ARGS:
        ROSTER_TO_IMPORT = []
    else:
        ROSTER_TO_IMPORT = ROSTER
    for f in ROSTER_TO_IMPORT:
        key = f["key"]
        if ONLY_KEYS and key not in ONLY_KEYS:
            continue
        fbx = f"{SOURCE}/{key}/SK_Match_{key}_Body.fbx"
        if not os.path.exists(fbx):
            continue
        # Imported fresh: a re-import over the existing mesh dropped the head's blink morph targets (Blink_l/_r).
        if EAL.does_asset_exist(f"{DEST}/{key}/SK_Match_{key}_Body"):
            EAL.delete_asset(f"{DEST}/{key}/SK_Match_{key}_Body")
        mesh = import_mesh(fbx, f"{DEST}/{key}", f"SK_Match_{key}_Body", skeleton, tools)
        if not mesh:
            log("import failed", key)
            continue
        # The FBX import keeps a texture asset that already exists under the same name, so a fighter's own skin and eye
        # textures (tinted per fighter by export_portrait_fighter.py) are imported over the old ones explicitly.
        reimport_textures(f"{SOURCE}/{key}/ExportTextures/Textures", f"{DEST}/{key}", tools)
        matte_lashes(f"{DEST}/{key}")
        try:
            setup_match_cloth.setup(mesh, log)
        except Exception as error:   # an editor without the cloth helper built: import anyway, set up later
            log("cloth not set up", key, error)
        save_folder(f"{DEST}/{key}")
        dents = sum(1 for n in mesh.get_all_morph_target_names() if str(n).startswith("ArmPress_"))
        blinks = sum(1 for n in mesh.get_all_morph_target_names() if str(n).startswith("Blink_"))  # 4: l, r and their _Half
        log("imported body", key, "height %.1f cm" % (mesh.get_bounds().box_extent.z * 2), "arm-press morphs", dents, "blink morphs", blinks)

    builds = sorted({f"{f['kind']}_{f['sex']}" for f in ROSTER})
    for build in builds:
        if ONLY_GEAR and build not in ONLY_GEAR:
            continue
        if (ONLY_KEYS and not ONLY_GEAR) or "texturesonly" in ARGS:
            continue
        folder = f"{DEST}/Gear/{build}"
        for part in GEAR_PARTS:
            fbx = f"{SOURCE}/Gear/{build}/Chung/SK_MatchGear_{build}_{part}.fbx"
            if not os.path.exists(fbx):
                continue
            mesh = import_mesh(fbx, folder, f"SK_MatchGear_{build}_{part}", skeleton, tools, fresh=True)
            if not mesh:
                log("import failed", build, part)
                continue
            dents = sum(1 for n in mesh.get_all_morph_target_names() if str(n).startswith("ArmPress_"))
            log("imported gear", build, part, "materials", len(mesh.get_editor_property("materials")), "arm-press morphs", dents,
                "slots", " ".join(str(m.get_editor_property("material_slot_name")) for m in mesh.get_editor_property("materials")))
        # Hong: the protector and helmet again in red, as meshes of their own (SK_MatchGear_<Build>_<Part>_Hong), which the
        # game shows for the Hong side. (Swapping materials by name failed: the FBX import renames them at will.)
        for part in ("Protector", "Helmet"):
            fbx = f"{SOURCE}/Gear/{build}/Hong/SK_MatchGear_{build}_{part}.fbx"
            if not os.path.exists(fbx):
                continue
            mesh = import_mesh(fbx, f"{folder}/Hong", f"SK_MatchGear_{build}_{part}_Hong", skeleton, tools, fresh=True)
            log("imported gear", build, part, "Hong" if mesh else "Hong FAILED")
        save_folder(folder)
    log("DONE")
except Exception:
    log("ERROR\n" + traceback.format_exc())
finally:
    LOG.close()
    if "quit" in sys.argv[1:]:
        unreal.SystemLibrary.quit_editor()
