"""Put the Chung and Hong start marks on every mat of the saved venue levels, without rebuilding them.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecutePythonScript="D:/Open-Stance-Gyeorugi/Tools/Unreal/place_start_marks.py"

The same marks build_arenas.py and build_venues.py make (env_common.start_marks): 1 m either side of each mat's centre
on the centre line (GDD 6.3). Every octagon gets a pair (the provincial hall has three courts); the training dojang's
pair goes on its ring (the actors tagged OpenStance.Ring), on the blue field. Marks already there are replaced, so it can
run again. Check the levels out in Perforce first. Log: Saved/Logs/place_start_marks.txt.
"""
import sys

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
sys.path.insert(0, f"{REPO}/Tools/Unreal")
import env_common
from env_common import ENV, START_MARK_PARTS, START_MARK_FILL, START_MARK_TAGS, Placer, start_marks

LEVELS = ("L_TrainingDojang", "L_CompetitionArena", "L_ClubDojang", "L_SchoolGym", "L_ProvincialHall", "L_NationalArena",
          "L_ContinentalArena", "L_WorldFinalStage")
LOG = f"{REPO}/Saved/Logs/place_start_marks.txt"

levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
names = {m for _, _, _, _, m in START_MARK_PARTS if m} | set(START_MARK_FILL.values())
mi = {n: unreal.EditorAssetLibrary.load_asset(f"{ENV}/Materials/{n}") for n in names}


def tags(a):
    return [str(t) for t in a.get_editor_property("tags")]


def mesh_name(a):
    comp = a.static_mesh_component if isinstance(a, unreal.StaticMeshActor) else None
    mesh = comp.static_mesh if comp else None
    return mesh.get_name() if mesh else ""


def box_of(group):
    lo, hi = None, None
    for a in group:
        o, e = a.get_actor_bounds(False)
        a_lo, a_hi = o - e, o + e
        lo = a_lo if lo is None else unreal.Vector(min(lo.x, a_lo.x), min(lo.y, a_lo.y), min(lo.z, a_lo.z))
        hi = a_hi if hi is None else unreal.Vector(max(hi.x, a_hi.x), max(hi.y, a_hi.y), max(hi.z, a_hi.z))
    return lo, hi


with open(LOG, "w", encoding="utf-8") as log:
    if any(v is None for v in mi.values()):
        log.write(f"ERROR missing materials {mi}\n")
        raise SystemExit
    for lvl in LEVELS:
        levels.load_level(f"/Game/Maps/{lvl}")
        everything = actor_sub.get_all_level_actors()
        old = [a for a in everything if set(tags(a)) & set(START_MARK_TAGS.values())]
        for a in old:
            a.destroy_actor()
        everything = actor_sub.get_all_level_actors()
        p = Placer({}, mi)
        mats = []   # (centre x, y, top z in metres, folder, label prefix)
        for a in everything:
            if mesh_name(a) == "SM_MatOctagon":
                o, e = a.get_actor_bounds(False)
                label = a.get_actor_label()
                prefix = f"{label.split('_')[0]}_StartMark" if label.startswith("Court") else "StartMark"
                mats.append((o.x / 100, o.y / 100, (o.z + e.z) / 100, str(a.get_folder_path()), prefix))
        if not mats:
            ring = [a for a in everything if "OpenStance.Ring" in tags(a)]
            field = [a for a in everything if a.get_actor_label() == "Mat_Blue"]
            if ring and field:
                lo, hi = box_of(ring)
                o, e = field[0].get_actor_bounds(False)
                mats.append(((lo.x + hi.x) / 200, (lo.y + hi.y) / 200, (o.z + e.z) / 100, str(ring[0].get_folder_path()),
                             "StartMark"))
        for cx, cy, top, folder, prefix in mats:
            start_marks(p, cx, cy, top, folder, prefix)
            log.write(f"{lvl}: marks on the mat at ({cx * 100:.1f}, {cy * 100:.1f}) cm, top {top * 100:.2f} cm, "
                      f"folder {folder}, {prefix}\n")
        saved = levels.save_current_level() if mats else False
        log.write(f"{lvl}: removed {len(old)}, placed {p.count}, saved {saved}\n")
        log.flush()
    log.write("DONE\n")
