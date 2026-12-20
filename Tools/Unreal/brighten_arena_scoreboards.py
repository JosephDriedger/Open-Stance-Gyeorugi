"""Give the arenas' scoreboards a screen bright enough for their broadcast exposure, without rebuilding the levels.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecutePythonScript="D:/Open-Stance-Gyeorugi/Tools/Unreal/brighten_arena_scoreboards.py"

The arenas lock their exposure at EV100 10.6-10.8, where MI_ScreenScoreboard (intensity 3, set for the dojangs' and
halls' auto exposure) reads black: the live score was there but nobody could see it. This makes MI_ScreenScoreboard_Arena
(env_common.ARENA_SCREEN_INTENSITY, the same texture) and puts it on every MI_ScreenScoreboard slot in
env_common.ARENA_LEVELS: the wall boards and the video cubes' score face. It also sets MI_ScreenScoreboard itself to
env_common.SCREEN_INTENSITY for the smaller venues, where 3 read dim. build_arenas.py, build_venues.py and
env_common.wall_scoreboards use it from now on. Check the levels out in Perforce first, and add the new material.
Log: Saved/Logs/brighten_arena_scoreboards.txt.
"""
import sys

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
sys.path.insert(0, f"{REPO}/Tools/Unreal")
from env_common import (ARENA_LEVELS, ARENA_SCREEN_INTENSITY, ARENA_SCREEN_MI, EAL, ENV, MEL, SCREEN_INTENSITY, SCREEN_MI,
                        instance)

LOG = f"{REPO}/Saved/Logs/brighten_arena_scoreboards.txt"
levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

with open(LOG, "w", encoding="utf-8") as log:
    base = EAL.load_asset(f"{ENV}/Materials/{SCREEN_MI}")
    emissive = EAL.load_asset(f"{ENV}/Materials/M_Env_Emissive")
    texture = MEL.get_material_instance_texture_parameter_value(base, "Texture") if base else None
    if not base or not emissive or not texture:
        log.write(f"ERROR {SCREEN_MI} {base}, M_Env_Emissive {emissive}, texture {texture}\n")
        raise SystemExit
    MEL.set_material_instance_scalar_parameter_value(base, "Intensity", SCREEN_INTENSITY)
    EAL.save_asset(f"{ENV}/Materials/{SCREEN_MI}")
    log.write(f"{SCREEN_MI}: intensity {MEL.get_material_instance_scalar_parameter_value(base, 'Intensity')}\n")
    bright = instance(ARENA_SCREEN_MI, emissive, {"Intensity": ARENA_SCREEN_INTENSITY}, None, {"Texture": texture})
    log.write(f"{ARENA_SCREEN_MI}: intensity {MEL.get_material_instance_scalar_parameter_value(bright, 'Intensity')}, "
              f"texture {texture.get_name()}\n")
    for lvl in ARENA_LEVELS:
        levels.load_level(f"/Game/Maps/{lvl}")
        changed = []
        for a in actor_sub.get_all_level_actors():
            for comp in a.get_components_by_class(unreal.StaticMeshComponent):
                for i in range(comp.get_num_materials()):
                    m = comp.get_material(i)
                    if m and m.get_name() == SCREEN_MI:
                        comp.set_material(i, bright)
                        changed.append(f"{a.get_actor_label()}[{i}]")
        saved = levels.save_current_level() if changed else False
        log.write(f"{lvl}: {len(changed)} screen slot(s) {changed}, saved {saved}\n")
        log.flush()
    log.write("DONE\n")
unreal.SystemLibrary.quit_editor()
