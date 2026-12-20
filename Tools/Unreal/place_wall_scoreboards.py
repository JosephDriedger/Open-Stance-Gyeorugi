"""Put the four live scoreboards on the long walls of the saved arena venues, without rebuilding them.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecutePythonScript="D:/Open-Stance-Gyeorugi/Tools/Unreal/place_wall_scoreboards.py"

GDD 6.3 wants four scoreboards around the mat, two on each side. The national arena had one per long wall and the
continental arena and world-final stage had none (their video cubes and wall screens show event art, not the score).
This places the boards build_venues.py now makes (env_common.wall_scoreboards, WALL_SCOREBOARDS) in L_NationalArena,
L_ContinentalArena and L_WorldFinalStage. Boards labelled WallScoreboard_* are replaced, so it can run again. Check the
levels out in Perforce first. Log: Saved/Logs/place_wall_scoreboards.txt.
"""
import sys

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
sys.path.insert(0, f"{REPO}/Tools/Unreal")
from env_common import EAL, ENV, WALL_SCOREBOARDS, Placer, wall_scoreboards

LOG = f"{REPO}/Saved/Logs/place_wall_scoreboards.txt"
levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)


def mesh_name(a):
    comp = a.static_mesh_component if isinstance(a, unreal.StaticMeshActor) else None
    mesh = comp.static_mesh if comp else None
    return mesh.get_name() if mesh else ""


mi = {}
for path in EAL.list_assets(f"{ENV}/Materials", recursive=False):
    asset = EAL.load_asset(path.split(".")[0])
    if isinstance(asset, unreal.MaterialInterface):
        mi[asset.get_name()] = asset
meshes = {"SM_Scoreboard": EAL.load_asset(f"{ENV}/Meshes/SM_Scoreboard")}

with open(LOG, "w", encoding="utf-8") as log:
    if not meshes["SM_Scoreboard"] or "MI_ScreenScoreboard" not in mi:
        log.write("ERROR SM_Scoreboard or MI_ScreenScoreboard missing\n")
        raise SystemExit
    for lvl in WALL_SCOREBOARDS:
        levels.load_level(f"/Game/Maps/{lvl}")
        everything = actor_sub.get_all_level_actors()
        walls = [a for a in everything if a.get_actor_label() == "Wall_N"]
        if not walls:
            log.write(f"{lvl}: ERROR no Wall_N\n")
            continue
        o, e = walls[0].get_actor_bounds(False)
        outer = (o.y - e.y) / 100 - 0.6          # the wall's inner face is the bowl's outer distance + 0.6 m (arena_room)
        old = [a for a in everything if mesh_name(a) == "SM_Scoreboard" and a.get_actor_label().startswith("WallScoreboard")]
        for a in old:
            a.destroy_actor()
        p = Placer(meshes, mi)
        boards = wall_scoreboards(p, lvl, outer)
        for b in boards:
            bo, be = b.get_actor_bounds(False)
            log.write(f"{lvl}: {b.get_actor_label()} centre ({bo.x:.0f}, {bo.y:.0f}, {bo.z:.0f}) half size "
                      f"({be.x:.0f}, {be.y:.0f}, {be.z:.0f}) cm\n")
        saved = levels.save_current_level()
        log.write(f"{lvl}: outer {outer:.2f} m, removed {len(old)}, placed {p.count}, saved {saved}\n")
        log.flush()
    log.write("DONE\n")
unreal.SystemLibrary.quit_editor()
