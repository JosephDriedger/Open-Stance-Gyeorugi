"""Check each venue's contest area against GDD 6.3 (issue #20), with no editor window.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/check_venues.py [dojang arena club gym provincial national continental world] [static] [quit]"

Static checks, in the editor world with traces and overlaps:
  mat      the 8 m octagon, probed 3 cm either side of all eight edges, inside the 12 m square
  floor    a 50 cm grid of downward traces over the square: every first hit is a mat piece at the mat's height
  clear    nothing with collision stands on the square up to CLEAR_H (the fighters', referee's and camera's space)
  centre   the centre and floor height the match uses (FindArenaOrigin and OpenStanceArenaMat::Find) against the
           painted mat
  dressing start marks on the mat; officials' tables, scoreboards and coach chairs
Then a Simulate session (skipped with "static"): where the fighters start against the start marks 1 m either side of
the centre, then os.PlayShowcase match sampled every SAMPLE_DT s for SAMPLE_S s: the referee's path on the octagon,
and the game camera inside the square, out of the geometry and with a clear line to both fighters. Shots from the
game camera and from above the mat at SHOT_TIMES.

Output: Saved/VenueChecks/results.json and report.md, images Saved/VenueChecks/<Level>/, log Saved/Logs/check_venues.txt.
Nothing is saved to Content: the capture actors are spawned in the loaded level, which is never saved.
Tools/Unreal/venue_check_sheets.py marks the overhead shots and builds contact sheets from the results.
"""
import json
import math
import os
import sys
import time
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
OUT = f"{REPO}/Saved/VenueChecks"
LOG = f"{REPO}/Saved/Logs/check_venues.txt"
# read now: sys.argv belongs to whichever Python command ran last by the time the ticks finish
ARGS = sys.argv[1:]
QUIT = "quit" in ARGS
STATIC_ONLY = "static" in ARGS
LEVELS = {"dojang": "L_TrainingDojang", "arena": "L_CompetitionArena", "club": "L_ClubDojang", "gym": "L_SchoolGym",
          "provincial": "L_ProvincialHall", "national": "L_NationalArena", "continental": "L_ContinentalArena",
          "world": "L_WorldFinalStage"}

# GDD 6.3, and the values the match uses (keep in step with the C++)
APOTHEM = 400.0       # FOpenStancePenaltyTuning::MatApothemCm: 8 m across the flats
SQUARE_HALF = 600.0   # 12 m x 12 m
START_HALF = 100.0    # start marks 1 m either side of the centre; os.StartDistance defaults to 200
REF_LIMIT = 360.0     # FOpenStanceRefereeTuning::MatLimitCm
CAM_HALF = 580.0      # FOpenStanceCameraDirectorTuning::ArenaHalfCm
CLEAR_H = 400.0

FIRST_SETTLE_S, SETTLE_S = 90.0, 20.0   # wall clock after a load: shaders, meshes and textures compile and stream
SPAWN_TIMEOUT_S = 120.0
SAMPLE_S, SAMPLE_DT = 70.0, 0.25
SHOT_TIMES = (0.0, 12.0, 24.0, 36.0, 48.0, 56.0, 60.0, 69.0)   # 56 s: the fighters reach the camera's corner
W, H = 1280, 720
TOP_PX = 1024          # the overhead shot is square, so the whole 12 m square fits
ASPECT = 16.0 / 9.0
MAT_MESHES = ("SM_MatOctagon", "SM_MatSquareBorder")
DRESSING = ("SM_Scoreboard", "SM_ScoreboardPortable", "SM_ScoreboardGymWall", "SM_JudgeTable", "SM_ChairStackBlue",
            "SM_ChairStackRed")
SCREEN_MI = "MI_ScreenScoreboard"   # UOpenStanceArenaScoreboards::ScreenMaterialName: any material starting so
BOARD_FOV = 40.0
VIS = unreal.TraceTypeQuery.TRACE_TYPE_QUERY1
SOLID = [unreal.ObjectTypeQuery.OBJECT_TYPE_QUERY1, unreal.ObjectTypeQuery.OBJECT_TYPE_QUERY2]   # WorldStatic, WorldDynamic
FEET = ("ball_l", "ball_r", "foot_l", "foot_r")
RING_TAG = "OpenStance.Ring"   # OpenStanceArenaMat::RingTag

levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)


def V(x, y, z):
    return unreal.Vector(x, y, z)


def r1(v):
    return round(float(v), 1)


def label(a):
    return a.get_actor_label() if a else "-"


def mesh_of(a):
    if isinstance(a, unreal.StaticMeshActor):
        m = a.static_mesh_component.static_mesh
        return m.get_name() if m else ""
    return ""


def hit_info(hit):
    """(impact point, actor, initial overlap) of a HitResult, or None for no blocking hit."""
    if hit is None:
        return None
    if isinstance(hit, tuple):   # some builds return (bool, HitResult)
        hit = next((x for x in hit if isinstance(x, unreal.HitResult)), None)
        if hit is None:
            return None
    d = hit.to_dict()
    global _HIT_LOGGED
    if not _HIT_LOGGED:
        _HIT_LOGGED = True
        unreal.log(f"[check_venues] HitResult: {d}")
    if not next((v for k, v in d.items() if "blocking" in k), True):
        return None
    comp = d.get("component") or next((v for v in d.values() if isinstance(v, unreal.PrimitiveComponent)), None)
    actor = next((v for v in d.values() if isinstance(v, unreal.Actor)), None) or (comp.get_owner() if comp else None)
    p = d.get("impact_point") or d.get("location")
    pen = next((bool(v) for k, v in d.items() if "penetrat" in k and isinstance(v, bool)), False)
    return V(p.x, p.y, p.z), actor, pen


_HIT_LOGGED = False


def trace(world, a, b, ignore=()):
    return hit_info(unreal.SystemLibrary.line_trace_single(world, a, b, VIS, False, list(ignore),
                                                          unreal.DrawDebugTrace.NONE, True))


def overlaps(world, centre, extent, ignore=()):
    r = unreal.SystemLibrary.box_overlap_actors(world, centre, extent, SOLID, None, list(ignore))
    if isinstance(r, tuple):
        r = next((x for x in r if not isinstance(x, bool)), None)
    return list(r or [])


def solid(a):
    """Level geometry that would stop a fighter, the referee or the camera."""
    if isinstance(a, (unreal.Volume, unreal.PlayerStart, unreal.Light, unreal.SkyLight, unreal.ExponentialHeightFog,
                      unreal.SceneCapture2D, unreal.CameraActor)):
        return False
    return True


def box_of(group):
    lo, hi = None, None
    for a in group:
        o, e = a.get_actor_bounds(False)
        a_lo, a_hi = o - e, o + e
        lo = a_lo if lo is None else V(min(lo.x, a_lo.x), min(lo.y, a_lo.y), min(lo.z, a_lo.z))
        hi = a_hi if hi is None else V(max(hi.x, a_hi.x), max(hi.y, a_hi.y), max(hi.z, a_hi.z))
    return lo, hi


def overhang(dx, dy):
    """How far past the octagon's edge a point is (negative inside), as FOpenStancePenaltyTuning::GetOverhangCm."""
    return max(dx * math.cos(k * math.pi / 4) + dy * math.sin(k * math.pi / 4) for k in range(8)) - APOTHEM


# ------------------------------------------------------------------ static checks
def static_checks(world, lvl):
    everything = list(unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor))
    by_mesh = {}
    for a in everything:
        by_mesh.setdefault(mesh_of(a), []).append(a)
    starts = [a for a in everything if isinstance(a, unreal.PlayerStart)]
    r = {"level": lvl, "player_starts": [[r1(c) for c in (p.get_actor_location().x, p.get_actor_location().y,
                                                         p.get_actor_location().z)] for p in starts]}

    def tagged(a):
        return RING_TAG in [str(t) for t in a.get_editor_property("tags")]

    def match_origin():
        # OpenStanceCombatDebugSubsystem::FindArenaOrigin, with OpenStanceArenaMat::Find: from the player's start, the
        # octagon nearest it at its top, else the box round the actors tagged OpenStance.Ring, else the floor under the
        # start. Tags and mesh names survive cooking, so a packaged build finds the same.
        s = starts[0].get_actor_location() if starts else V(0, 0, 0)
        octs = by_mesh.get("SM_MatOctagon", [])
        if octs:
            a = min(octs, key=lambda a: (a.get_actor_location().x - s.x) ** 2 + (a.get_actor_location().y - s.y) ** 2)
            o, e = a.get_actor_bounds(False)
            return {"from": "octagon", "x": r1(o.x), "y": r1(o.y), "z": r1(o.z + e.z)}
        ring = [a for a in everything if tagged(a)]
        if ring:
            lo, hi = box_of(ring)
            return {"from": f"{len(ring)} tagged ring lines", "x": r1((lo.x + hi.x) / 2), "y": r1((lo.y + hi.y) / 2), "z": r1(hi.z)}
        h = trace(world, s + V(0, 0, 50), s - V(0, 0, 2000))
        return {"from": "PlayerStart", "x": r1(s.x), "y": r1(s.y), "z": r1(h[0].z if h else s.z),
                "floor_hit": label(h[1]) if h else None}

    r["origin"] = match_origin()
    r["ring_lines"] = {label(a): {"name": a.get_name(), "tagged": tagged(a)} for a in everything if label(a).startswith("Mat_Square")}

    # the painted mat: the octagon nearest the match's centre, else (training dojang) the square of red lines
    oe = r["origin"]
    octagons = by_mesh.get("SM_MatOctagon", [])
    mat_set = set(octagons) | set(by_mesh.get("SM_MatSquareBorder", []))
    mat_set |= {a for a in everything if label(a).startswith(("Mat_", "TrainingMat", "Mat"))}
    if octagons:
        oct_actor = min(octagons, key=lambda a: (a.get_actor_location().x - oe["x"]) ** 2 + (a.get_actor_location().y - oe["y"]) ** 2)
        o, e = oct_actor.get_actor_bounds(False)
        cx, cy = o.x, o.y
        r["mat_kind"] = "octagon"
        r["octagon_count"] = len(octagons)
        r["octagon_size_cm"] = [r1(2 * e.x), r1(2 * e.y)]
        borders = by_mesh.get("SM_MatSquareBorder", [])
        border = min(borders, key=lambda a: (a.get_actor_location().x - cx) ** 2 + (a.get_actor_location().y - cy) ** 2) if borders else None
        if border:
            bo, be = border.get_actor_bounds(False)
            r["square_size_cm"] = [r1(2 * be.x), r1(2 * be.y)]
            r["square_centre_offset_cm"] = r1(math.hypot(bo.x - cx, bo.y - cy))
    else:
        ring = [a for a in everything if label(a).startswith("Mat_Square")]
        lo, hi = box_of(ring)
        cx, cy = (lo.x + hi.x) / 2, (lo.y + hi.y) / 2
        r["mat_kind"] = "training square"
        r["training_square_cm"] = [r1(hi.x - lo.x), r1(hi.y - lo.y)]
        oct_actor, border = None, None
        o, e = V(0, 0, (lo.z + hi.z) / 2), V(0, 0, (hi.z - lo.z) / 2)
    # from just over the mat: a trace from high up would land on a ceiling or a truss
    h = trace(world, V(cx, cy, o.z + e.z + 50), V(cx, cy, o.z - e.z - 500))
    top = h[0].z if h else 0.0
    r["centre"] = [r1(cx), r1(cy), r1(top)]
    r["centre_hit"] = label(h[1]) if h else None

    # the match's centre against the painted one
    for key in ("origin",):
        o = r[key]
        o["offset_cm"] = r1(math.hypot(o["x"] - cx, o["y"] - cy))
        o["dz_cm"] = r1(o["z"] - top)

    def down(x, y):
        return trace(world, V(x, y, top + 300), V(x, y, top - 100))

    # edges: 3 cm inside each octagon edge is the octagon, 3 cm outside is the red border
    if oct_actor:
        edges = []
        for k in range(8):
            a = k * math.pi / 4
            hin, hout = down(cx + math.cos(a) * (APOTHEM - 3), cy + math.sin(a) * (APOTHEM - 3)), \
                down(cx + math.cos(a) * (APOTHEM + 3), cy + math.sin(a) * (APOTHEM + 3))
            ok = bool(hin and hin[1] == oct_actor and hout and mesh_of(hout[1]) == "SM_MatSquareBorder")
            edges.append({"deg": k * 45, "ok": ok, "inside": label(hin[1]) if hin else None,
                          "outside": label(hout[1]) if hout else None})
        r["octagon_edges"] = edges
        sq = []
        for sx, sy in ((1, 0), (-1, 0), (0, 1), (0, -1), (1, 1), (1, -1), (-1, 1), (-1, -1)):
            hin = down(cx + sx * (SQUARE_HALF - 3), cy + sy * (SQUARE_HALF - 3))
            hout = down(cx + sx * (SQUARE_HALF + 3), cy + sy * (SQUARE_HALF + 3))
            ok = bool(hin and mesh_of(hin[1]) == "SM_MatSquareBorder" and not (hout and mesh_of(hout[1]) == "SM_MatSquareBorder"))
            sq.append({"dir": [sx, sy], "ok": ok, "inside": label(hin[1]) if hin else None,
                       "outside": label(hout[1]) if hout else None})
        r["square_edges"] = sq

    # floor: a 50 cm grid over the square; the first hit from above is a mat piece at the mat's height
    holes, uneven, covered = [], [], {}
    for i in range(24):
        for j in range(24):
            x, y = cx - 575 + 50 * i, cy - 575 + 50 * j
            hh = down(x, y)
            if not hh:
                holes.append([r1(x - cx), r1(y - cy)])
            elif hh[1] in mat_set:
                if abs(hh[0].z - top) > 1.5:
                    uneven.append([r1(x - cx), r1(y - cy), r1(hh[0].z - top), label(hh[1])])
            else:
                covered.setdefault(label(hh[1]), []).append([r1(x - cx), r1(y - cy), r1(hh[0].z - top)])
    r["floor"] = {"points": 576, "holes": holes, "uneven": uneven,
                  "covered": {k: {"n": len(v), "first": v[0]} for k, v in covered.items()}}

    # clearance: anything solid standing on the square, from 2 cm over the mat to CLEAR_H
    def standing(centre_x, centre_y, half):
        hz = (CLEAR_H - 2) / 2
        found = []
        for a in overlaps(world, V(centre_x, centre_y, top + 2 + hz), V(half, half, hz)):
            if a in mat_set or not solid(a):
                continue
            o, e = a.get_actor_bounds(True)
            nx = min(max(cx, o.x - e.x), o.x + e.x) - cx      # its nearest point to the centre, in the mat's frame
            ny = min(max(cy, o.y - e.y), o.y + e.y) - cy
            found.append({"actor": label(a), "mesh": mesh_of(a), "class": a.get_class().get_name(),
                          "centre": [r1(o.x - cx), r1(o.y - cy), r1(o.z - top)], "half": [r1(e.x), r1(e.y), r1(e.z)],
                          "on_octagon": overhang(nx, ny) < 0})
        return found

    r["clear_square"] = standing(cx, cy, SQUARE_HALF)
    oe = r["origin"]
    if oe["offset_cm"] > 5:
        # where the referee and the camera are actually kept when the match's centre is elsewhere
        r["clear_match_space"] = standing(oe["x"], oe["y"], CAM_HALF)

    # ceiling over the centre: the overhead shot sits under it
    hc = trace(world, V(cx, cy, top + 50), V(cx, cy, top + 3000))
    r["ceiling_cm"] = r1(hc[0].z - top) if hc else None
    r["ceiling_hit"] = label(hc[1]) if hc else None

    # exposure: one unbound post-process volume per level (several of equal priority blend in actor order)
    r["post_process_volumes"] = [
        {"label": label(a), "unbound": a.get_editor_property("unbound"), "priority": a.get_editor_property("priority"),
         "ev100": [r1(a.get_editor_property("settings").get_editor_property(k)) for k in
                   ("auto_exposure_min_brightness", "auto_exposure_max_brightness")]}
        for a in everything if isinstance(a, unreal.PostProcessVolume)]

    # dressing: start marks drawn on the mat, officials, scoreboards and coach chairs
    # the start marks (env_common.start_marks): tagged pieces, where they lie against this mat's centre and surface
    r["start_marks"] = []
    for a in everything:
        side = next((t.rsplit(".", 1)[1] for t in (str(x) for x in a.get_editor_property("tags"))
                     if t.startswith("OpenStance.StartMark.")), None)
        if side:
            mo, me = a.get_actor_bounds(False)
            r["start_marks"].append({"label": label(a), "side": side, "x": r1(mo.x - cx), "y": r1(mo.y - cy),
                                     "bottom_dz": r1(mo.z - me.z - top),
                                     "collision": str(a.static_mesh_component.get_collision_enabled()).split(".")[-1].split(":")[0]})
    here = [m for m in r["start_marks"] if abs(m["x"]) < 2 * START_HALF and abs(m["y"]) < 50]
    r["start_marks_ok"] = all(any(m["side"] == side and abs(m["x"] - sx * START_HALF) < 1 and abs(m["y"]) < 1
                                  and abs(m["bottom_dz"]) < 0.5 and m["collision"] == "NO_COLLISION" for m in here)
                              for side, sx in (("Chung", -1), ("Hong", 1)))
    r["dressing"] = {}
    for m in DRESSING:
        group = by_mesh.get(m, [])
        r["dressing"][m] = [[r1((a.get_actor_location().x - cx) / 100), r1((a.get_actor_location().y - cy) / 100)] for a in group]
    # live scoreboards (UOpenStanceArenaScoreboards): every MI_ScreenScoreboard slot shows the match if the mat nearest it
    # is the match's; a screen over the octagon is a centre-hung video cube, not one of GDD 6.3's four
    mats = [(a.get_actor_bounds(False)[0].x, a.get_actor_bounds(False)[0].y) for a in octagons] or [(cx, cy)]
    r["scoreboards"] = []
    for a in everything:
        for comp in a.get_components_by_class(unreal.StaticMeshComponent):
            if not any(comp.get_material(i) and comp.get_material(i).get_name().startswith(SCREEN_MI) for i in range(comp.get_num_materials())):
                continue
            loc = comp.get_world_location()
            near = min(mats, key=lambda m: (m[0] - loc.x) ** 2 + (m[1] - loc.y) ** 2)
            bo, be = a.get_actor_bounds(False)
            r["scoreboards"].append({"label": label(a), "x": r1(loc.x - cx), "y": r1(loc.y - cy), "z": r1(bo.z),
                                     "centre": [r1(bo.x), r1(bo.y), r1(bo.z)], "half": [r1(be.x), r1(be.y), r1(be.z)],
                                     "live": math.hypot(near[0] - cx, near[1] - cy) < 1.0,
                                     "over_mat": math.hypot(loc.x - cx, loc.y - cy) < APOTHEM})
    r["_mat"] = (cx, cy, top)
    r["_venue_labels"] = {label(a) for a in everything}
    return r


# ------------------------------------------------------------------ Simulate samples
def bodies(world):
    out = {"fighters": [], "referee": None}
    for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor):
        for c in a.get_components_by_class(unreal.SkeletalMeshComponent):
            if c.get_name() == "FighterBody":
                out["fighters"].append(c)
            elif c.get_name() == "RefereeBody":
                out["referee"] = c
    return out


def bone(c, name):
    return c.get_socket_location(name) if c.does_socket_exist(name) else c.get_world_location()


def feet_z(c):
    return min(bone(c, b).z for b in FEET if c.does_socket_exist(b)) if any(c.does_socket_exist(b) for b in FEET) else c.get_world_location().z


def game_camera(world):
    cams = [c for c in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.CameraActor)]
    return cams[-1] if cams else None


def in_frame(cam_loc, rot, fov, p):
    d = p - cam_loc
    f, rt, up = (unreal.MathLibrary.get_forward_vector(rot), unreal.MathLibrary.get_right_vector(rot),
                 unreal.MathLibrary.get_up_vector(rot))
    z = d.dot(f)
    if z <= 1:
        return False
    t = math.tan(math.radians(fov) / 2)
    return abs(d.dot(rt) / z) <= t and abs(d.dot(up) / z) <= t / ASPECT


def frame_share(cam_loc, rot, fov, p):
    d = p - cam_loc
    f, rt, up = (unreal.MathLibrary.get_forward_vector(rot), unreal.MathLibrary.get_right_vector(rot),
                 unreal.MathLibrary.get_up_vector(rot))
    z = d.dot(f)
    if z <= 1:
        return None
    t = math.tan(math.radians(fov) / 2)
    return [round(d.dot(rt) / z / t, 2), round(d.dot(up) / z / (t / ASPECT), 2)]


def sample(world, mat, venue_labels, t):
    cx, cy, top = mat
    b = bodies(world)
    s = {"t": round(t, 2), "fighters": []}
    ignore = [c.get_owner() for c in b["fighters"]] + ([b["referee"].get_owner()] if b["referee"] else [])
    fighters = sorted(b["fighters"], key=lambda c: c.get_world_location().x)
    for i, c in enumerate(fighters):
        # the body component stands where the simulation puts the fighter (its actor stays at the world origin);
        # the mesh faces its local +Y
        a, p, hd = c.get_world_location(), bone(c, "pelvis"), bone(c, "head")
        fwd = c.get_right_vector()
        other = fighters[1 - i].get_world_location() if len(fighters) == 2 else a
        to = V(other.x - a.x, other.y - a.y, 0)
        facing = (fwd.x * to.x + fwd.y * to.y) / max(math.hypot(to.x, to.y) * math.hypot(fwd.x, fwd.y), 1e-3)
        s["fighters"].append({"pos": [r1(a.x - cx), r1(a.y - cy)], "pelvis": [r1(p.x - cx), r1(p.y - cy)],
                              "head_z": r1(hd.z - top), "feet_z": r1(feet_z(c) - top), "facing_dot": round(facing, 3),
                              "overhang": r1(overhang(a.x - cx, a.y - cy))})
    if b["referee"]:
        c = b["referee"]
        p = c.get_owner().get_actor_location()
        s["referee"] = {"pos": [r1(p.x - cx), r1(p.y - cy)], "feet_z": r1(feet_z(c) - top),
                        "overhang": r1(overhang(p.x - cx, p.y - cy))}
    cam = game_camera(world)
    if cam:
        loc, rot = cam.get_actor_location(), cam.get_actor_rotation()
        fov = cam.camera_component.field_of_view
        cs = {"pos": [r1(loc.x - cx), r1(loc.y - cy), r1(loc.z - top)], "rot": [r1(rot.pitch), r1(rot.yaw)], "fov": r1(fov),
              "inside_square": max(abs(loc.x - cx), abs(loc.y - cy)) <= SQUARE_HALF}
        # inside geometry: anything solid within 10 cm of the lens
        inside = [label(a) for a in overlaps(world, loc, V(10, 10, 10), ignore) if solid(a) and label(a) in venue_labels]
        cs["in_geometry"] = inside
        blocked, out_of_frame, missed = [], 0, []
        for i, c in enumerate(fighters):
            for name in ("head", "pelvis"):
                p = bone(c, name)
                h = trace(world, loc, p, ignore)
                if h and label(h[1]) in venue_labels:
                    blocked.append(f"{name}:{label(h[1])}")
                if not in_frame(loc, rot, fov, p):
                    out_of_frame += 1
                    # where it is on the picture: x, y as a share of the half-width and half-height (beyond 1 is out)
                    missed.append({"fighter": i, "bone": name, "at": [r1(p.x - cx), r1(p.y - cy), r1(p.z - top)],
                                   "screen": frame_share(loc, rot, fov, p)})
        cs["blocked"] = blocked
        cs["out_of_frame"] = out_of_frame
        cs["out_of_frame_points"] = missed
        s["camera"] = cs
    return s


def summarise(r):
    sm = r.get("samples") or []
    out = {}
    st = r.get("start")
    if st and len(st["fighters"]) == 2:
        marks = [(-START_HALF, 0.0), (START_HALF, 0.0)]
        out["start_error_cm"] = [r1(math.hypot(f["pos"][0] - m[0], f["pos"][1] - m[1])) for f, m in zip(st["fighters"], marks)]
        out["start_feet_z"] = [f["feet_z"] for f in st["fighters"]]
        mx = (st["fighters"][0]["pos"][0] + st["fighters"][1]["pos"][0]) / 2
        my = (st["fighters"][0]["pos"][1] + st["fighters"][1]["pos"][1]) / 2
        out["match_centre_runtime"] = {"x": r1(mx), "y": r1(my), "offset_cm": r1(math.hypot(mx, my))}
        out["start_facing_dot"] = [f["facing_dot"] for f in st["fighters"]]
        out["start_gap_cm"] = r1(math.hypot(st["fighters"][1]["pos"][0] - st["fighters"][0]["pos"][0],
                                             st["fighters"][1]["pos"][1] - st["fighters"][0]["pos"][1]))
    refs = [s["referee"] for s in sm if s.get("referee")]
    if refs:
        out["referee_samples"] = len(refs)
        out["referee_max_overhang_cm"] = max(x["overhang"] for x in refs)
        out["referee_outside_octagon"] = sum(1 for x in refs if x["overhang"] > -30)   # feet within 30 cm of the line
        out["referee_max_from_centre_cm"] = r1(max(math.hypot(*x["pos"]) for x in refs))
        out["referee_feet_z"] = [min(x["feet_z"] for x in refs), max(x["feet_z"] for x in refs)]
    fs = [f for s in sm for f in s["fighters"]]
    if fs:
        out["fighter_max_overhang_cm"] = max(f["overhang"] for f in fs)
        out["fighter_feet_z"] = [min(f["feet_z"] for f in fs), max(f["feet_z"] for f in fs)]
    cams = [s["camera"] for s in sm if s.get("camera")]
    if cams:
        out["camera_samples"] = len(cams)
        out["camera_outside_square"] = sum(1 for c in cams if not c["inside_square"])
        out["camera_in_geometry"] = sum(1 for c in cams if c["in_geometry"])
        blockers = {}
        for c in cams:
            for b in c["blocked"]:
                blockers[b.split(":", 1)[1]] = blockers.get(b.split(":", 1)[1], 0) + 1
        out["camera_blocked_samples"] = sum(1 for c in cams if c["blocked"])
        out["camera_blockers"] = blockers
        out["camera_out_of_frame_samples"] = sum(1 for c in cams if c["out_of_frame"])
        out["camera_x_range"] = [min(c["pos"][0] for c in cams), max(c["pos"][0] for c in cams)]
        out["camera_y_range"] = [min(c["pos"][1] for c in cams), max(c["pos"][1] for c in cams)]
        out["camera_z_range"] = [min(c["pos"][2] for c in cams), max(c["pos"][2] for c in cams)]
    return out


# ------------------------------------------------------------------ report
def write_report(results):
    os.makedirs(OUT, exist_ok=True)
    with open(f"{OUT}/results.json", "w", encoding="utf-8") as f:
        json.dump(results, f, indent=1)
    lines = ["# Venue checks (GDD 6.3, issue #20)", "",
             "Distances in cm from the painted mat's centre; z from the mat's top. Written by Tools/Unreal/check_venues.py.", ""]
    for r in results:
        s = r.get("summary", {})
        lines.append(f"## {r['level']}")
        if r["mat_kind"] == "octagon":
            bad = [e["deg"] for e in r["octagon_edges"] if not e["ok"]]
            bsq = [e["dir"] for e in r["square_edges"] if not e["ok"]]
            lines.append(f"- Mat: octagon {r['octagon_size_cm']} (count {r['octagon_count']}), square {r.get('square_size_cm')}; "
                         f"edge probes {'all pass' if not bad else 'FAIL at ' + str(bad)}; square probes "
                         f"{'all pass' if not bsq else 'FAIL at ' + str(bsq)}")
        else:
            lines.append(f"- Mat: {r['mat_kind']} {r['training_square_cm']} (no octagon)")
        fl = r["floor"]
        lines.append(f"- Floor: {fl['points']} traces, {len(fl['holes'])} holes, {len(fl['uneven'])} uneven, covered by "
                     f"{ {k: v['n'] for k, v in fl['covered'].items()} or 'nothing'}")
        lines.append(f"- Clear to {CLEAR_H:g} cm over the square: " +
                     (", ".join(f"{c['actor']} at {c['centre'][:2]}{' ON THE OCTAGON' if c['on_octagon'] else ''}" for c in r["clear_square"]) or "yes"))
        o = r["origin"]
        lines.append(f"- Match centre (editor and packaged): from {o['from']}, {o['offset_cm']} cm off the painted centre, floor {o['dz_cm']:+} cm")
        if s.get("match_centre_runtime"):
            lines.append(f"- Match centre in Simulate (midpoint of the fighters at the start): {s['match_centre_runtime']}")
        if "clear_match_space" in r:
            lines.append("- Inside the space the match keeps the referee and camera in (±580 cm round its centre): " +
                         (", ".join(f"{c['actor']} at {c['centre'][:2]}" for c in r["clear_match_space"]) or "nothing"))
        ppv = r.get("post_process_volumes")
        if ppv is not None:
            lines.append(f"- Post-process volumes: {len(ppv)}" + (" (OK)" if len(ppv) == 1 else " STACKED") +
                         ", exposure EV100 " + ", ".join(f"{v['ev100'][0]}-{v['ev100'][1]}" for v in ppv))
        here = [m for m in r.get("start_marks", []) if abs(m["x"]) < 2 * START_HALF and abs(m["y"]) < 50]
        lines.append("- Start marks on the mat: " + ("none" if not here else
                     ("OK, " if r.get("start_marks_ok") else "WRONG, ") +
                     ", ".join(f"{m['side']} {m['label']} at ({m['x']}, {m['y']}) bottom {m['bottom_dz']:+} cm {m['collision']}"
                               for m in here)))
        lines.append("- Dressing: " + ", ".join(f"{k} x{len(v)}" for k, v in r["dressing"].items() if v))
        boards = r.get("scoreboards", [])
        around = [b for b in boards if b["live"] and not b["over_mat"]]
        lines.append(f"- Live scoreboards: {len(around)} around the mat "
                     f"({sum(1 for b in around if b['y'] > 0)} north, {sum(1 for b in around if b['y'] <= 0)} south), "
                     f"{sum(1 for b in boards if b['live'] and b['over_mat'])} over it, "
                     f"{sum(1 for b in boards if not b['live'])} on other courts left printed"
                     + (f"; shots of {', '.join(r['board_shots'].values())}" if r.get("board_shots") else ""))
        if s:
            lines.append(f"- Start: fighters {s.get('start_error_cm')} cm from the marks, gap {s.get('start_gap_cm')} cm, "
                         f"facing each other {s.get('start_facing_dot')} (1 = straight at), feet z {s.get('start_feet_z')}")
            lines.append(f"- Referee: {s.get('referee_samples', 0)} samples, max {s.get('referee_max_from_centre_cm')} cm from the centre, "
                         f"max overhang {s.get('referee_max_overhang_cm')} cm, {s.get('referee_outside_octagon')} within 30 cm of or over the line, feet z {s.get('referee_feet_z')}")
            lines.append(f"- Fighters: max overhang {s.get('fighter_max_overhang_cm')} cm, feet z {s.get('fighter_feet_z')}")
            lines.append(f"- Camera: {s.get('camera_samples', 0)} samples, {s.get('camera_outside_square')} outside the square, "
                         f"{s.get('camera_in_geometry')} in geometry, {s.get('camera_blocked_samples')} blocked {s.get('camera_blockers')}, "
                         f"{s.get('camera_out_of_frame_samples')} with a fighter out of frame; x {s.get('camera_x_range')} y {s.get('camera_y_range')} z {s.get('camera_z_range')}")
        if r.get("error"):
            lines.append(f"- ERROR: {r['error']}")
        lines.append("")
    with open(f"{OUT}/report.md", "w", encoding="utf-8") as f:
        f.write("\n".join(lines))


# ------------------------------------------------------------------ driver
class Checker:
    def __init__(self, names):
        os.makedirs(OUT, exist_ok=True)
        self.f = open(LOG, "w", encoding="utf-8")
        self.queue = list(names)
        self.results = []
        self.state, self.until, self.first, self.busy = "next", 0.0, True, False
        self.handle = unreal.register_slate_post_tick_callback(self.tick)

    def log(self, msg):
        self.f.write(f"{time.strftime('%H:%M:%S')} {msg}\n")
        self.f.flush()
        unreal.log(f"[check_venues] {msg}")

    def tick(self, dt):
        if self.busy:
            return
        self.busy = True
        try:
            self.step()
        except Exception:
            self.log("ERROR\n" + traceback.format_exc())
            if self.results:
                self.results[-1]["error"] = traceback.format_exc().splitlines()[-1]
            self.end_sim()
            self.state, self.until = "next", time.time() + 3.0
        finally:
            self.busy = False

    def finish(self):
        unreal.unregister_slate_post_tick_callback(self.handle)
        write_report(self.clean())
        self.log("DONE")
        self.f.close()
        if QUIT:
            unreal.SystemLibrary.quit_editor()

    def clean(self):
        return [{k: v for k, v in r.items() if not k.startswith("_")} for r in self.results]

    def end_sim(self):
        try:
            if editor.get_game_world():
                levels.editor_request_end_play()
        except Exception:
            pass

    def spawn_captures(self):
        # No post-process settings of their own: a scene capture blends the level's post-process volumes for where it
        # stands, as the game camera does. (Copying the first volume once picked a stale one: the arena came out white.)
        world = editor.get_editor_world()
        for name, (w, h) in (("VC_Game", (W, H)), ("VC_Top", (TOP_PX, TOP_PX)), ("VC_Board", (W, H)), ("VC_Other", (W, H))):
            rt = unreal.RenderingLibrary.create_render_target2d(world, w, h, unreal.TextureRenderTargetFormat.RTF_RGBA8_SRGB)
            cam = actors.spawn_actor_from_class(unreal.SceneCapture2D, V(0, 0, 300), unreal.Rotator(0, 0, 0))
            cam.set_actor_label(name)
            cc = cam.capture_component2d
            cc.set_editor_property("texture_target", rt)
            cc.set_editor_property("capture_source", unreal.SceneCaptureSource.SCS_FINAL_COLOR_LDR)
            cc.set_editor_property("capture_every_frame", False)
            cc.set_editor_property("always_persist_rendering_state", True)

    def capture_actor(self, world, name):
        return next((a for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.SceneCapture2D)
                     if label(a) == name), None)

    def place_top(self, world):
        cx, cy, top = self.r["_mat"]
        ceiling = self.r.get("ceiling_cm") or 2000.0
        h = max(min(ceiling - 40.0, 900.0), 250.0)
        fov = max(min(2 * math.degrees(math.atan(690.0 / h)), 125.0), 40.0)
        cam = self.capture_actor(world, "VC_Top")
        cam.set_actor_location_and_rotation(V(cx, cy, top + h), unreal.Rotator(0, -90, -90), False, False)
        cam.capture_component2d.set_editor_property("fov_angle", fov)
        # image right = +X, image down = +Y (Unreal's top view); venue_check_sheets.py projects with these
        self.r["top_view"] = {"h": r1(h), "fov": r1(fov), "px": TOP_PX}

    def place_boards(self, world):
        # in front of a board, square on: a live one around the mat on the south side, the side the match camera faces,
        # and (provincial hall) the nearest board of another court, which keeps its printed face
        cx, cy, _ = self.r["_mat"]
        boards = [b for b in self.r.get("scoreboards", []) if not b["over_mat"]]
        live = sorted((b for b in boards if b["live"]), key=lambda b: (b["y"], abs(b["x"])))
        other = sorted((b for b in boards if not b["live"]), key=lambda b: math.hypot(b["x"], b["y"]))
        self.r["board_shots"] = {}
        for name, pick in (("VC_Board", live[:1]), ("VC_Other", other[:1])):
            cam = self.capture_actor(world, name)
            if not cam or not pick:
                continue
            b = pick[0]
            bx, by, bz = b["centre"]
            dx, dy = cx - bx, cy - by
            n = math.hypot(dx, dy) or 1.0
            width = max(b["half"][0], b["half"][1])
            dist = width / math.tan(math.radians(BOARD_FOV / 2)) / 0.6       # the board about 60% of the frame's width
            # aim at the screen: the whole board on a wall, the top of a portable board's stand
            bz = bz + b["half"][2] - min(b["half"][2], 0.45 * width)
            px, py = bx + dx / n * dist, by + dy / n * dist
            yaw = math.degrees(math.atan2(by - py, bx - px))
            cam.set_actor_location_and_rotation(V(px, py, bz), unreal.Rotator(0, 0, yaw), False, False)
            cam.capture_component2d.set_editor_property("fov_angle", BOARD_FOV)
            self.r["board_shots"][name] = b["label"]

    def follow(self, world):
        cam = game_camera(world)
        cap = self.capture_actor(world, "VC_Game")
        if cam and cap:
            cap.set_actor_location_and_rotation(cam.get_actor_location(), cam.get_actor_rotation(), False, False)
            cap.capture_component2d.set_editor_property("fov_angle", cam.camera_component.field_of_view)
            cap.capture_component2d.capture_scene()
        for name in ("VC_Top", "VC_Board", "VC_Other"):
            other = self.capture_actor(world, name)
            if other and (name == "VC_Top" or name in self.r.get("board_shots", {})):
                other.capture_component2d.capture_scene()

    def shoot(self, world, tag):
        folder = f"{OUT}/{self.r['level']}"
        os.makedirs(folder, exist_ok=True)
        for name, kind in (("VC_Game", "game"), ("VC_Top", "top"), ("VC_Board", "board"), ("VC_Other", "other")):
            cap = self.capture_actor(world, name)
            if cap and (name in ("VC_Game", "VC_Top") or name in self.r.get("board_shots", {})):
                unreal.RenderingLibrary.export_render_target(world, cap.capture_component2d.get_editor_property("texture_target"),
                                                             folder, f"{tag}_{kind}.png")
        self.r.setdefault("shots", []).append(tag)

    def step(self):
        now = time.time()
        world = editor.get_game_world()
        if world and self.state in ("start", "showcase"):
            self.follow(world)
        if now < self.until:
            return
        if self.state == "next":
            if self.results:
                write_report(self.clean())
            for a in unreal.GameplayStatics.get_all_actors_of_class(editor.get_editor_world(), unreal.SceneCapture2D):
                if label(a).startswith("VC_"):
                    actors.destroy_actor(a)
            if not self.queue:
                return self.finish()
            lvl = self.queue.pop(0)
            self.log(f"load {lvl}")
            levels.load_level(f"/Game/Maps/{lvl}")
            self.lvl = lvl
            settle = 5.0 if STATIC_ONLY else FIRST_SETTLE_S if self.first else SETTLE_S   # traces need no shaders
            self.state, self.until = "static", now + settle
            self.first = False
        elif self.state == "static":
            self.r = static_checks(editor.get_editor_world(), self.lvl)
            self.results.append(self.r)
            self.log(f"static {self.lvl}: centre {self.r['centre']} match centre {self.r['origin']}")
            if STATIC_ONLY:
                self.state = "next"
                return
            self.spawn_captures()
            if hasattr(levels, "editor_play_simulate"):
                levels.editor_play_simulate()
            else:
                unreal.EditorLevelLibrary.editor_play_simulate()
            self.state, self.t0 = "spawn", now
        elif self.state == "spawn":
            if world and len(bodies(world)["fighters"]) >= 2 and game_camera(world):
                self.place_top(world)
                self.place_boards(world)
                self.state, self.until = "start", now + 1.5
            elif now - self.t0 > SPAWN_TIMEOUT_S:
                self.r["error"] = "no fighters in Simulate"
                self.log(f"{self.lvl}: no fighters after {SPAWN_TIMEOUT_S:g} s")
                self.end_sim()
                self.state, self.until = "next", now + 3.0
        elif self.state == "start":
            self.r["start"] = sample(world, self.r["_mat"], self.r["_venue_labels"], 0.0)
            self.shoot(world, "start")
            self.log(f"start {self.lvl}: {self.r['start']['fighters']}")
            unreal.SystemLibrary.execute_console_command(world, "os.PlayShowcase match")
            self.state, self.t0, self.next_sample, self.shots = "showcase", now, now, list(SHOT_TIMES)
            self.r["samples"] = []
        elif self.state == "showcase":
            t = now - self.t0
            if now >= self.next_sample:
                self.r["samples"].append(sample(world, self.r["_mat"], self.r["_venue_labels"], t))
                self.next_sample += SAMPLE_DT
            if self.shots and t >= self.shots[0]:
                self.shoot(world, f"t{int(self.shots.pop(0)):02d}")
            if t >= SAMPLE_S:
                self.r["summary"] = summarise(self.r)
                self.log(f"done {self.lvl}: {self.r['summary']}")
                self.end_sim()
                self.state, self.until = "next", now + 4.0


names = [LEVELS[a] for a in ARGS if a in LEVELS] or list(LEVELS.values())
_checker = Checker(names)
