"""Build the fighters' knockdown ragdolls: one physics asset per match body, sized from that body's own skeleton.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/build_ragdolls.py quit"

For MH_FighterBase_Body and every /Game/Characters/Fighters/Match/*/SK_Match_*_Body it (re)builds
/Game/Characters/Fighters/Ragdoll/PHYS_<mesh> with UOpenStanceBeltChainLibrary.build_fighter_ragdoll: 15 capsules and
hinged knees and elbows (the meshes are not changed; the greybox sets the ragdoll on a fighter as it falls,
UOpenStanceCombatDebugSubsystem::StartRagdoll). Check the Ragdoll folder out in Perforce first. Log:
Saved/Logs/build_ragdolls.txt.
"""
import sys
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
DEST = "/Game/Characters/Fighters/Ragdoll"
EAL = unreal.EditorAssetLibrary
LOG = open(f"{REPO}/Saved/Logs/build_ragdolls.txt", "w", encoding="utf-8")


def log(*parts):
    LOG.write(" ".join(str(p) for p in parts) + "\n")
    LOG.flush()


try:
    meshes = ["/Game/Characters/Fighters/Export/MH_FighterBase_Body"]
    for path in EAL.list_assets("/Game/Characters/Fighters/Match", recursive=True, include_folder=False):
        name = path.rsplit("/", 1)[1].split(".")[0]
        if name.startswith("SK_Match_") and name.endswith("_Body"):
            meshes.append(path.split(".")[0])
    made = failed = 0
    for path in meshes:
        mesh = EAL.load_asset(path)
        if not isinstance(mesh, unreal.SkeletalMesh):
            log(path, "not a skeletal mesh")
            failed += 1
            continue
        name = "PHYS_" + path.rsplit("/", 1)[1]
        asset_path = f"{DEST}/{name}"
        physics = EAL.load_asset(asset_path) if EAL.does_asset_exist(asset_path) else \
            unreal.OpenStanceBeltChainLibrary.create_empty_physics_asset(DEST, name)
        result = unreal.OpenStanceBeltChainLibrary.build_fighter_ragdoll(mesh, physics)
        saved = EAL.save_asset(asset_path, only_if_is_dirty=False)
        log(asset_path, result, "saved" if saved else "SAVE FAILED (check it out in Perforce)")
        if result.startswith("ERROR") or not saved:
            failed += 1
        else:
            made += 1
    log(f"{made} ragdolls, {failed} failed")
    log("DONE")
except Exception:
    log("ERROR\n" + traceback.format_exc())
finally:
    LOG.close()
    if "quit" in sys.argv[1:]:
        unreal.SystemLibrary.quit_editor()
