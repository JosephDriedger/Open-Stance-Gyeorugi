"""Mark every material under the fighter pieces folder as used with clothing (and skeletal meshes), and save.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/flag_piece_materials.py quit"

The pieces garments are cloth-simulated; a material without bUsedWithClothing renders as the default checker in game
("missing usage flag Clothing! Default Material will be used in game"). Log: Saved/Logs/flag_piece_materials.txt.
"""
import sys
import traceback

import unreal

ROOT = "/Game/Characters/Fighters/Pieces"
LOG = open("D:/Open-Stance-Gyeorugi/Saved/Logs/flag_piece_materials.txt", "w", encoding="utf-8")
EAL = unreal.EditorAssetLibrary
FLAGS = (unreal.MaterialUsage.MATUSAGE_CLOTHING, unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH)


def main():
    fixed = ok = 0
    for path in EAL.list_assets(ROOT, recursive=True, include_folder=False):
        asset = EAL.load_asset(path)
        if not isinstance(asset, unreal.Material):
            continue
        before = (asset.get_editor_property("used_with_clothing"), asset.get_editor_property("used_with_skeletal_mesh"))
        if all(before):
            ok += 1
            continue
        for f in FLAGS:
            unreal.MaterialEditingLibrary.set_material_usage(asset, f)
        unreal.MaterialEditingLibrary.recompile_material(asset)
        saved = EAL.save_asset(path.split(".")[0], only_if_is_dirty=False)
        fixed += 1
        LOG.write(f"{path}: clothing/skeletal {before} -> set, saved {saved}\n")
    LOG.write(f"DONE fixed {fixed}, already flagged {ok}\n")


try:
    main()
except Exception:
    LOG.write("ERROR\n" + traceback.format_exc())
finally:
    LOG.close()
    if "quit" in sys.argv[1:]:
        unreal.SystemLibrary.quit_editor()
