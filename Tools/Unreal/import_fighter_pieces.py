"""Import the fighters as separate pieces and make the uniform and trunk protector cloth that collides with what is under it.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/import_fighter_pieces.py [Kind_Sex ...] [setuponly] quit"

Reads Resources/Models/FinalRefinement/Match/Pieces (Tools/Blender/build_match_pieces.sh), all on one skeleton:
  <Key>/SK_Fighter_<Key>_Body.fbx                     -> /Game/Characters/Fighters/Pieces/<Key>/SK_Fighter_<Key>_Body
      the bare body with the fighter's head, hair and skin: the only piece the animation drives.
  Dobok/<Build>/SK_Dobok_<Build>_<Part>.fbx           -> Pieces/Dobok/<Build>/   Trousers, Jacket (with skirt and collar), Belt
  Gear/<Build>/Chung/SK_Gear_<Build>_<Part>.fbx       -> Pieces/Gear/<Build>/    Protector, Helmet, Gloves, FootGuards
  Gear/<Build>/Hong/SK_Gear_<Build>_<Part>.fbx        -> Pieces/Gear/<Build>/Hong/SK_Gear_<Build>_<Part>_Hong   Protector, Helmet
Every face of every piece is kept (no masks, nothing hidden). Then per build (setup_fighter_pieces.setup_build): each
garment and the protector become cloth whose physics asset holds skinned triangle mesh colliders made from the real
surfaces under it, so an arm pushes the protector and the jacket aside instead of passing through them.
With builds given only those; setuponly skips the import. Log: Saved/Logs/import_fighter_pieces.txt.
"""
import json
import os
import sys
import traceback

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import setup_fighter_pieces  # noqa: E402
from matte_materials import matte_folder  # noqa: E402

REPO = "D:/Open-Stance-Gyeorugi"
# OS_PIECES_SOURCE=<dir>: import another build's pieces, e.g. the MetaHuman fighters
# (Resources/Models/FinalRefinement/MetaHuman/Pieces, Tools/Blender/build_metahuman_fighters.sh).
SOURCE = os.environ.get("OS_PIECES_SOURCE", f"{REPO}/Resources/Models/FinalRefinement/Match/Pieces")
MH_LOOKS = f"{REPO}/Resources/Models/MetaHuman/Fighters"
DEST = setup_fighter_pieces.DEST
SKELETON_FROM = "/Game/Characters/Fighters/Export/MH_FighterBase_Body"
ROSTER = json.load(open(f"{REPO}/Tools/Blender/portrait_roster.json"))["fighters"]
EAL = unreal.EditorAssetLibrary
ARGS = [a for a in sys.argv[1:] if a != "quit"]
ONLY = [a for a in ARGS if "_" in a]
LOG = open(f"{REPO}/Saved/Logs/import_fighter_pieces.txt", "w", encoding="utf-8")


def log(*parts):
    LOG.write(" ".join(str(p) for p in parts) + "\n")
    LOG.flush()


def import_mesh(fbx, folder, name, skeleton, tools):
    """A fresh import (the old asset deleted first), so the material slots and morph targets come from the FBX alone."""
    path = f"{folder}/{name}"
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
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
    mesh = EAL.load_asset(path) if EAL.does_asset_exist(path) else None
    return mesh if isinstance(mesh, unreal.SkeletalMesh) else None


TINTED = ("M_Skin_Body", "M_Skin_Head", "M_Eye", "M_Eyelashes")


def reimport_textures(source, folder, tools):
    """The fighter's tinted textures over the same-named assets the FBX import kept (colour, sRGB)."""
    tasks = []
    for name in TINTED:
        png = f"{source}/{name}.png"
        if os.path.exists(png):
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


def metahuman_materials(mesh, key):
    """A MetaHuman fighter's body: each section takes the material create_fighter_metahumans.py saved for its slot.
    The FBX names a section after its exported material, M_GrayTexture_Head for the first slot that used it and
    M_GrayTexture_Head_<index> for the slots after; the json gives each part's slots in order and their saved materials.
    Returns the number of slots given a material (0: not a MetaHuman fighter)."""
    path = f"{MH_LOOKS}/MH_Fighter_{key}_materials.json"
    if "MetaHuman" not in SOURCE or not os.path.exists(path):
        return 0
    data = json.load(open(path, encoding="utf-8"))
    by_section = {}
    for part, order in data.get("order", {}).items():
        seen = set()
        for index, (slot, material) in enumerate(order):
            name = material if material not in seen else f"{material}_{index}"
            seen.add(material)
            by_section.setdefault(name, data["slots"].get(f"{part}:{slot}"))
    slots = mesh.get_editor_property("materials")
    given = 0
    for i, slot in enumerate(slots):
        name = str(slot.get_editor_property("material_slot_name"))
        target = by_section.get(name)
        material = EAL.load_asset(target) if target else None
        if material:
            slot.set_editor_property("material_interface", material)
            slots[i] = slot
            given += 1
        else:
            log("metahuman", key, "no saved material for section", name)
    mesh.set_editor_property("materials", slots)
    # Setting the property from Python does not mark the package dirty, so save_folder's dirty-only save would skip it.
    EAL.save_loaded_asset(mesh, only_if_is_dirty=False)
    return given


def save_folder(folder):
    for path in EAL.list_assets(folder, recursive=True):
        EAL.save_asset(path, only_if_is_dirty=True)


def main():
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX 0")
    skeleton = EAL.load_asset(SKELETON_FROM).get_editor_property("skeleton")
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    builds = sorted({f"{f['kind']}_{f['sex']}" for f in ROSTER if not ONLY or f"{f['kind']}_{f['sex']}" in ONLY})
    if "setuponly" not in ARGS:
        for f in ROSTER:
            key, build = f["key"], f"{f['kind']}_{f['sex']}"
            fbx = f"{SOURCE}/{key}/SK_Fighter_{key}_Body.fbx"
            if build not in builds or not os.path.exists(fbx):
                continue
            mesh = import_mesh(fbx, f"{DEST}/{key}", f"SK_Fighter_{key}_Body", skeleton, tools)
            if not mesh:
                log("import failed", key)
                continue
            if metahuman_materials(mesh, key):
                log("metahuman materials", key)
            else:
                reimport_textures(f"{SOURCE}/{key}/ExportTextures/Textures", f"{DEST}/{key}", tools)
            matte_folder(f"{DEST}/{key}", log)
            save_folder(f"{DEST}/{key}")
            log("imported body", key, "slots", " ".join(str(m.get_editor_property("material_slot_name")) for m in mesh.get_editor_property("materials")))
        for build in builds:
            for folder, sub, parts, suffix in (
                (f"{DEST}/Dobok/{build}", f"Dobok/{build}", setup_fighter_pieces.GARMENTS, ""),
                (f"{DEST}/Gear/{build}", f"Gear/{build}/Chung", setup_fighter_pieces.GEAR, ""),
                # its own folder: the FBX import reuses a same-named material in the destination, and Chung's are blue
                (f"{DEST}/Gear/{build}/Hong", f"Gear/{build}/Hong", ("Protector", "Helmet"), "_Hong"),
            ):
                kind = "Dobok" if sub.startswith("Dobok") else "Gear"
                for part in parts:
                    fbx = f"{SOURCE}/{sub}/SK_{kind}_{build}_{part}.fbx"
                    if not os.path.exists(fbx):
                        log("missing", fbx)
                        continue
                    mesh = import_mesh(fbx, folder, f"SK_{kind}_{build}_{part}{suffix}", skeleton, tools)
                    log("imported", build, part + suffix, "OK" if mesh else "FAILED", "slots" if mesh else "",
                        " ".join(str(m.get_editor_property("material_slot_name")) for m in mesh.get_editor_property("materials")) if mesh else "")
                matte_folder(folder, log)
                save_folder(folder)
    for build in builds:
        setup_fighter_pieces.setup_build(build, log)


try:
    main()
    log("DONE")
except Exception:
    log("ERROR\n" + traceback.format_exc())
finally:
    LOG.close()
    if "quit" in sys.argv[1:]:
        unreal.SystemLibrary.quit_editor()
