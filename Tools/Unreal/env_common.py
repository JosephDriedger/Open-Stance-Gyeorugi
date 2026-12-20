"""Shared helpers for the venue level scripts (build_arenas.py, build_venues.py).

Layout units are metres; Unreal is centimetres (M() converts). Blender props face -Y in Blender, which is
+Y in Unreal; a prop's front after a yaw is (-sin yaw, cos yaw).
"""
import math
import os

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
TEX_SRC = f"{REPO}/Resources/Environment/Textures"
MESH_SRC = f"{REPO}/Resources/Environment/Meshes"
ENV = "/Game/Environment"
EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)

_log = {"file": None, "tag": "env"}


def open_log(name):
    """Logs go to Saved/Logs/<name>.txt and the Output Log."""
    _log["file"] = open(f"{REPO}/Saved/Logs/{name}.txt", "w", encoding="utf-8")
    _log["tag"] = name
    return log


def close_log():
    if _log["file"]:
        _log["file"].close()
        _log["file"] = None


def log(*a):
    msg = " ".join(str(x) for x in a)
    if _log["file"]:
        _log["file"].write(msg + "\n")
        _log["file"].flush()
    unreal.log(f"[{_log['tag']}] {msg}")


def M(v):
    return v * 100.0


def vec(x, y, z):
    return unreal.Vector(M(x), M(y), M(z))


def srgb(r, g, b):
    def lin(c):
        c /= 255.0
        return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4
    return unreal.LinearColor(lin(r), lin(g), lin(b), 1.0)


def grey(v):
    return unreal.LinearColor(v, v, v, 1.0)


def face_yaw(x, y, tx=0.0, ty=0.0):
    """Yaw (degrees) that turns a prop at (x, y) to face the point (tx, ty)."""
    return math.degrees(math.atan2(-(tx - x), ty - y))


# ------------------------------------------------------------------ assets
def import_task(filename, dest, name, options=None):
    t = unreal.AssetImportTask()
    t.filename, t.destination_path, t.destination_name = filename, dest, name
    t.automated, t.replace_existing, t.save = True, True, True
    if options:
        t.options = options
    tools.import_asset_tasks([t])
    return EAL.load_asset(f"{dest}/{name}")


def asset_file(path):
    """/Game/X/Y -> Content/X/Y.uasset on disk."""
    return f"{REPO}/Content/{path[len('/Game/'):]}.uasset"


def is_locked(path):
    """True for an existing asset whose file is read-only (Perforce: synced, not checked out)."""
    f = asset_file(path)
    return os.path.exists(f) and not os.access(f, os.W_OK)


def expr(m, cls, x, y, **props):
    e = MEL.create_material_expression(m, cls, x, y)
    for k, v in props.items():
        e.set_editor_property(k, v)
    return e


def new_material(name):
    path = f"{ENV}/Materials/{name}"
    if EAL.does_asset_exist(path):
        m = EAL.load_asset(path)
        MEL.delete_all_material_expressions(m)
    else:
        m = tools.create_asset(name, f"{ENV}/Materials", unreal.Material, unreal.MaterialFactoryNew())
    return m


def finish_material(m):
    MEL.recompile_material(m)
    EAL.save_asset(m.get_path_name())


def instance(name, parent, scalars=None, vectors=None, textures=None):
    path = f"{ENV}/Materials/{name}"
    if is_locked(path):   # synced read-only from Perforce: use as is
        return EAL.load_asset(path)
    mi = EAL.load_asset(path) if EAL.does_asset_exist(path) else tools.create_asset(
        name, f"{ENV}/Materials", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    MEL.set_material_instance_parent(mi, parent)
    for k, v in (scalars or {}).items():
        MEL.set_material_instance_scalar_parameter_value(mi, k, float(v))
    for k, v in (vectors or {}).items():
        MEL.set_material_instance_vector_parameter_value(mi, k, v)
    for k, v in (textures or {}).items():
        MEL.set_material_instance_texture_parameter_value(mi, k, v)
    EAL.save_asset(path)
    return mi


# ------------------------------------------------------------------ crowds
# colour slots on the crowd meshes (Tools/Blender/build_venue_meshes.py); materials made by build_venues.py
CROWD_SLOTS = (("MI_CrowdShirt", 8), ("MI_CrowdPants", 3), ("MI_CrowdSkin", 5), ("MI_CrowdHair", 4))


def crowd_overrides(rng, seat_mat):
    """Shuffle the crowd colour slots per block so neighbouring blocks never look copied."""
    o = {"MI_SeatDark": seat_mat}
    for prefix, n in CROWD_SLOTS:
        order = list(range(n))
        rng.shuffle(order)
        for i, j in enumerate(order):
            o[f"{prefix}{i}"] = f"{prefix}{j}"
    return o


# ------------------------------------------------------------------ placement
class Placer:
    def __init__(self, meshes, mi):
        self.meshes, self.mi = meshes, mi
        self.cube = EAL.load_asset("/Engine/BasicShapes/Cube")
        self.cylinder = EAL.load_asset("/Engine/BasicShapes/Cylinder")
        self.count = 0

    def _finish(self, a, label, folder):
        a.set_actor_label(label)
        a.set_folder_path(folder)
        self.count += 1
        return a

    def prop(self, name, x, y, z=0.0, yaw=0.0, folder="Props", overrides=None, scale=1.0, label=None, pitch=0.0, roll=0.0):
        """Blender props face -Y in Blender, which is +Y in Unreal; yaw rotates from there."""
        a = actors.spawn_actor_from_object(self.meshes[name], vec(x, y, z), unreal.Rotator(roll, pitch, yaw))
        comp = a.static_mesh_component
        for slot in comp.get_material_slot_names():
            s = str(slot)
            if overrides and s in overrides:
                comp.set_material(comp.get_material_index(slot), self.mi[overrides[s]])
            elif s in self.mi:
                comp.set_material(comp.get_material_index(slot), self.mi[s])
        if scale != 1.0:
            a.set_actor_scale3d(unreal.Vector(scale, scale, scale) if not isinstance(scale, tuple) else unreal.Vector(*scale))
        return self._finish(a, label or name, folder)

    def box(self, label, sx, sy, sz, cx, cy, cz, material, folder="Architecture", yaw=0.0):
        """Axis-aligned box: size and centre in metres."""
        a = actors.spawn_actor_from_object(self.cube, vec(cx, cy, cz), unreal.Rotator(0, 0, yaw))
        a.set_actor_scale3d(unreal.Vector(sx, sy, sz))
        a.static_mesh_component.set_material(0, self.mi[material])
        return self._finish(a, label, folder)

    def column(self, label, r, h, cx, cy, z0, material, folder="Architecture", axis_rot=None):
        a = actors.spawn_actor_from_object(self.cylinder, vec(cx, cy, z0 + h / 2), axis_rot or unreal.Rotator(0, 0, 0))
        a.set_actor_scale3d(unreal.Vector(r * 2, r * 2, h))
        a.static_mesh_component.set_material(0, self.mi[material])
        return self._finish(a, label, folder)


# ------------------------------------------------------------------ start marks
OCTAGON_T = 0.04                  # SM_MatOctagon's thickness (build_environment_meshes.py): its top is 4 cm over its base
START_MARK_OFFSET = 1.0           # WT Article 3, 2.3 and GDD 6.3: the contestants start 1 m either side of the centre point
START_MARK_TAGS = {"Chung": "OpenStance.StartMark.Chung", "Hong": "OpenStance.StartMark.Hong"}
START_MARK_FILL = {"Chung": "MI_PadBlue", "Hong": "MI_MatRed"}
# (part, width along the centre line, length across it, height over the mat, material); metres
START_MARK_PARTS = (("Border", 0.10, 0.60, 0.002, "MI_TowelWhite"), ("Fill", 0.05, 0.54, 0.004, None))


def start_marks(p, cx, cy, top, folder, prefix="StartMark"):
    """Chung's (-X) and Hong's (+X) start marks on the centre line of a mat centred on (cx, cy) whose surface is at top
    (metres): a 60 cm line across the centre line, white with the side's colour down the middle, where the match puts
    the fighters (OpenStanceMatchSim, os.StartDistance 200). No collision and no shadow, so the floor is still the mat;
    tagged OpenStance.StartMark.Chung / .Hong so the venue tests find them in a cooked level."""
    marks = []
    for side, sx in (("Chung", -1), ("Hong", 1)):
        for part, w, length, h, mat in START_MARK_PARTS:
            a = p.box(f"{prefix}_{side}_{part}", w, length, h, cx + sx * START_MARK_OFFSET, cy, top + h / 2,
                      mat or START_MARK_FILL[side], folder)
            comp = a.static_mesh_component
            comp.set_collision_profile_name("NoCollision")
            comp.set_editor_property("cast_shadow", False)
            a.set_editor_property("tags", [unreal.Name(START_MARK_TAGS[side])])
            marks.append(a)
    return marks


# ------------------------------------------------------------------ live scoreboards
# GDD 6.3: four scoreboards around the mat, two on each side, as in the competition arena (build_arenas.py). The arena
# venues hang theirs high on the north and south walls, clear of the top row and beside the wall screens; per level the
# boards' x (metres from the centre line), the height of their base and their scale. UOpenStanceArenaScoreboards puts the
# live score on every MI_ScreenScoreboard slot (OpenStance.Venues.MatchScoreboards counts them).
# The arenas lock their exposure for broadcast light (EV100 10.6-10.8, post_process in build_arenas.py and
# build_venues.py), where MI_ScreenScoreboard's glow, set for the dojangs' and halls' auto exposure, reads black. Their
# boards and video cubes use MI_ScreenScoreboard_Arena, as bright as the arenas' LED boards; the live driver takes any
# material whose name starts MI_ScreenScoreboard.
SCREEN_MI, ARENA_SCREEN_MI = "MI_ScreenScoreboard", "MI_ScreenScoreboard_Arena"
SCREEN_INTENSITY = 6.0          # 3 read dim against the club dojang's lit white walls
ARENA_SCREEN_INTENSITY = 1000.0
ARENA_SCREEN = {SCREEN_MI: ARENA_SCREEN_MI}
ARENA_LEVELS = ("L_CompetitionArena", "L_NationalArena", "L_ContinentalArena", "L_WorldFinalStage")

WALL_SCOREBOARDS = {
    "L_NationalArena": ((-14.0, 14.0), 17.0, 2.0),      # stands top out at 14.6 m; the video cube hangs at the centre
    "L_ContinentalArena": ((-16.0, 16.0), 19.0, 2.0),   # stands 17.1 m; event screens span x +-4.2 m at 19-23.4 m
    "L_WorldFinalStage": ((-18.0, 18.0), 20.0, 2.0),    # stands 17.1 m; event screens span x +-5.5 m at 20-25.7 m
}


def wall_scoreboards(p, level, outer, folder="Screens"):
    """The four live scoreboards of a venue in WALL_SCOREBOARDS on its north and south walls; outer is the bowl's outer
    distance (metres), the wall's inner face being outer + 0.6. Mounted like the national arena's first wall boards."""
    xs, z, scale = WALL_SCOREBOARDS[level]
    boards = []
    for sy, side in ((-1, "S"), (1, "N")):
        for x in xs:
            boards.append(p.prop("SM_Scoreboard", x, sy * (outer + 0.2), z, yaw=0 if sy < 0 else 180, folder=folder,
                                 scale=scale, label=f"WallScoreboard_{side}_{x:g}", overrides=ARENA_SCREEN))
    return boards


def light(cls, label, x, y, z, pitch=0.0, yaw=0.0, folder="Lighting"):
    a = actors.spawn_actor_from_class(cls, vec(x, y, z), unreal.Rotator(0, pitch, yaw))
    a.set_actor_label(label)
    a.set_folder_path(folder)
    return a


def set_light(comp, intensity, color=(1.0, 0.96, 0.9), radius=None, cast_shadows=True, units=None, **props):
    """Properties are set directly: the Set* functions are ignored on stationary lights."""
    comp.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)
    if units is not None:
        comp.set_editor_property("intensity_units", units)
    comp.set_editor_property("intensity", intensity)
    comp.set_editor_property("light_color", unreal.Color(r=int(color[0] * 255), g=int(color[1] * 255), b=int(color[2] * 255), a=255))
    if radius is not None:
        comp.set_editor_property("attenuation_radius", M(radius))
    comp.set_editor_property("cast_shadows", cast_shadows)
    for k, v in props.items():
        comp.set_editor_property(k, v)


def post_process(label, bias, min_b=2.0, max_b=12.0, bloom=0.4, vignette=0.3):
    """min_b/max_b are EV100 (the project extends the default luminance range)."""
    a = actors.spawn_actor_from_class(unreal.PostProcessVolume, vec(0, 0, 2), unreal.Rotator(0, 0, 0))
    a.set_actor_label(label)
    a.set_folder_path("Lighting")
    a.set_editor_property("unbound", True)
    s = a.get_editor_property("settings")
    for k, v in (("auto_exposure_bias", bias), ("auto_exposure_min_brightness", min_b),
                 ("auto_exposure_max_brightness", max_b), ("bloom_intensity", bloom), ("vignette_intensity", vignette)):
        s.set_editor_property(f"override_{k}", True)
        s.set_editor_property(k, v)
    a.set_editor_property("settings", s)
    return a


def new_level(path):
    """Start an empty level at `path`. An existing map is opened and cleared rather than deleted: deleting a map
    can fail (references, headless editor), and new_level refuses a path that still holds an asset."""
    if EAL.does_asset_exist(path):
        levels.load_level(path)
        # keep the world settings and the level's builder brush only: volumes (post-process, audio...) are brushes too,
        # and keeping them stacked a new post-process volume on the old ones at every rebuild
        actors.destroy_actors([a for a in actors.get_all_level_actors()
                               if not isinstance(a, unreal.WorldSettings)
                               and not (isinstance(a, unreal.Brush) and not isinstance(a, unreal.Volume))])
        log("cleared level", path)
    else:
        levels.new_level(path)
        log("new level", path)
