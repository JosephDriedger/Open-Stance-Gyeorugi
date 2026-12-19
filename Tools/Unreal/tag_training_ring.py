"""Tag the training dojang's ring lines so the match finds the ring in a packaged build.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecutePythonScript="D:/Open-Stance-Gyeorugi/Tools/Unreal/tag_training_ring.py"

The match centres itself on the octagon mat (OpenStanceArenaMat::Find); the dojang has no octagon, so it uses the box
around the actors tagged OpenStance.Ring. Actor labels (Mat_Square_N, _S, _E, _W) are editor-only and do not survive
cooking, which is why it is a tag. build_arenas.py tags them when it builds the dojang; this tags the saved level.
Check the level out in Perforce first. Log: Saved/Logs/tag_training_ring.txt.
"""
import unreal

LEVEL = "/Game/Maps/L_TrainingDojang"
TAG = "OpenStance.Ring"
LOG = "D:/Open-Stance-Gyeorugi/Saved/Logs/tag_training_ring.txt"

levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

with open(LOG, "w", encoding="utf-8") as log:
    levels.load_level(LEVEL)
    ring = [a for a in actors.get_all_level_actors() if a.get_actor_label().startswith("Mat_Square")]
    for a in ring:
        tags = list(a.get_editor_property("tags"))
        if TAG not in [str(t) for t in tags]:
            a.set_editor_property("tags", tags + [unreal.Name(TAG)])
        log.write(f"{a.get_actor_label()} ({a.get_name()}): {[str(t) for t in a.get_editor_property('tags')]}\n")
    saved = levels.save_current_level() if len(ring) == 4 else False
    log.write(f"{len(ring)} ring lines, saved {saved}\n")
