"""Leave each venue level with the one post-process volume its build script makes.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecutePythonScript="D:/Open-Stance-Gyeorugi/Tools/Unreal/dedupe_post_process.py"

Until 2026-12-19 env_common.new_level kept volumes when it cleared a level for a rebuild (a PostProcessVolume is a
Brush), so every rebuild stacked another unbound volume on the old ones. Unreal blends volumes of equal priority in
registration order, so which exposure the game used came down to actor order, and the venue checks' cameras copied the
first, stale one (the competition arena's exposure was EV100 1, everything white). This keeps the volume whose settings
are the ones build_arenas.py / build_venues.py give the level now and deletes the rest. Other volumes are listed only.
Check the levels out in Perforce first. Log: Saved/Logs/dedupe_post_process.txt.
"""
import unreal

LOG = "D:/Open-Stance-Gyeorugi/Saved/Logs/dedupe_post_process.txt"
# (exposure bias, min EV100, max EV100, bloom, vignette): the post_process(...) call in each level's builder
WANTED = {
    "L_TrainingDojang": (0.5, 4.0, 11.0, 0.45, 0.25),       # build_arenas.build_dojang
    "L_CompetitionArena": (0.0, 10.8, 10.8, 0.5, 0.35),     # build_arenas.build_arena
    "L_ClubDojang": (0.3, 3.0, 10.0, 0.35, 0.25),           # build_venues.build_club
    "L_SchoolGym": (-0.2, 4.0, 11.0, 0.4, 0.25),            # build_venues.build_gym
    "L_ProvincialHall": (0.2, 4.0, 10.0, 0.4, 0.25),        # build_venues.build_provincial
    "L_NationalArena": (0.0, 10.8, 10.8, 0.5, 0.35),        # build_venues.build_national
    "L_ContinentalArena": (0.0, 10.8, 10.8, 0.5, 0.35),     # build_venues.build_continental
    "L_WorldFinalStage": (0.0, 10.6, 10.6, 0.8, 0.45),      # build_venues.build_world
}
KEYS = ("auto_exposure_bias", "auto_exposure_min_brightness", "auto_exposure_max_brightness", "bloom_intensity",
        "vignette_intensity")

levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)


def values(ppv):
    s = ppv.get_editor_property("settings")
    return tuple(round(s.get_editor_property(k), 3) if s.get_editor_property(f"override_{k}") else None for k in KEYS)


with open(LOG, "w", encoding="utf-8") as log:
    for lvl, wanted in WANTED.items():
        levels.load_level(f"/Game/Maps/{lvl}")
        everything = actor_sub.get_all_level_actors()
        ppvs = [a for a in everything if isinstance(a, unreal.PostProcessVolume)]
        others = [f"{type(a).__name__} {a.get_actor_label()}" for a in everything
                  if isinstance(a, unreal.Volume) and not isinstance(a, unreal.PostProcessVolume)]
        found = [values(a) for a in ppvs]
        match = [i for i, v in enumerate(found) if v == tuple(round(x, 3) for x in wanted)]
        log.write(f"{lvl}: {len(ppvs)} post-process volumes {found}; wanted {wanted}; other volumes {others}\n")
        if not match:
            log.write(f"{lvl}: NO volume has the build script's settings, left as it is\n")
            continue
        keep = match[-1]
        for i, a in enumerate(ppvs):
            if i != keep:
                a.destroy_actor()
        saved = levels.save_current_level() if len(ppvs) > 1 else "nothing to do"
        log.write(f"{lvl}: kept volume {keep + 1} of {len(ppvs)} (the last in the level: {keep == len(ppvs) - 1}), "
                  f"saved {saved}\n")
        log.flush()
    log.write("DONE\n")
