"""Set the MorphTargets usage flag on every material that a fighter mesh with morph targets uses.

    UnrealEditor-Cmd OpenStance.uproject -ExecCmds="py Tools/Unreal/fix_morph_material_usage.py [dry] [quit]"

Without the flag the game draws such a material with the engine's grey default checker ("missing usage flag
MorphTargets! Default Material will be used in game"): the match fighters' Dobok_White_Cotton did, so the doboks showed
as grey checks in the showcases. The editor viewport compiles the missing usage on the fly, so it looks right there.
With `dry` it only lists the materials. Log: Saved/Logs/fix_morph_material_usage.txt (one asset file path per line
after FILES, for checking them out in Perforce first). Saves each changed material.
"""
import os
import sys
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
ROOTS = ["/Game/Characters/Fighters"]
LOG = open(f"{REPO}/Saved/Logs/fix_morph_material_usage.txt", "w", encoding="utf-8")
DRY = "dry" in sys.argv[1:]
EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary


def log(*parts):
    line = " ".join(str(p) for p in parts)
    LOG.write(line + "\n")
    LOG.flush()
    unreal.log(line)


try:
    need = {}
    meshes = 0
    for root in ROOTS:
        for path in EAL.list_assets(root, recursive=True):
            data = EAL.find_asset_data(path)
            if str(data.asset_class_path.asset_name) != "SkeletalMesh":
                continue
            mesh = EAL.load_asset(path)
            if not mesh.get_editor_property("morph_targets"):
                continue
            meshes += 1
            for slot in mesh.get_editor_property("materials"):
                mi = slot.get_editor_property("material_interface")
                if not mi:
                    continue
                base = mi.get_base_material()
                if base and not base.get_editor_property("used_with_morph_targets"):
                    need[base.get_path_name()] = base
    log(f"{meshes} fighter meshes with morph targets; {len(need)} materials missing the MorphTargets usage")
    log("FILES")
    for p in sorted(need):
        pkg = p.split(".")[0]
        log(f"{REPO}/Content/{pkg[len('/Game/'):]}.uasset")
    if not DRY:
        changed = 0
        for p, mat in sorted(need.items()):
            mat.set_editor_property("used_with_morph_targets", True)   # post-edit recompiles it with the usage
            if EAL.save_loaded_asset(mat, False):
                changed += 1
            else:
                log("NOT SAVED", p)
        log(f"{changed} of {len(need)} materials flagged and saved")
    log("DONE")
except Exception:
    log("ERROR", traceback.format_exc())
LOG.close()
if "quit" in sys.argv[1:]:
    unreal.SystemLibrary.quit_editor()
