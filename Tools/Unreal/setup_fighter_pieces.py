"""Cloth and mesh collision for the fighter pieces (import_fighter_pieces.py; C++ helper: Source/OpenStanceEditorTools).

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/setup_fighter_pieces.py [Kind_Sex ...] quit"

The animation drives only the bare body. Each garment and the trunk protector is cloth over it: every particle may move a
few cm from where the skinning puts it and is pulled back by an anim drive, and its physics asset holds skinned triangle
mesh colliders built from the real triangles of the pieces it must not pass through (CreateMeshCollisionAsset), so an
arm that presses in pushes the surface aside instead of going through it:
  trousers  <- body, belt (inside)                              free 2.5 cm, waistband held, hems 8 cm
  jacket    <- body, trousers, gloves, protector and belt (inside)  free 4 cm, held at the neck, skirt 5 cm;
                                                                collar 1 cm
  belt      <- body, trousers, jacket, protector (inside)       band 0.5 cm, knot and tails 12 cm
  protector <- body, jacket, gloves                             stiff foam: 0.1 cm (OS_PROTECTOR_CM), shoulder straps held
The colliders follow each piece's skinned (animated) shape. The helmet, gloves and foot guards stay skinned.
The protector and the belt band are closed pieces with thickness, and the collision is one-sided: their outside faces
pushed the jacket under them out through the foam, so the layers under them collide with their inside faces only.
Needs p.ChaosCloth.UseLegacyEvolution=0 (Config/DefaultEngine.ini): the legacy solver ignores mesh colliders.
The arms are pushed off the protector by physics (UOpenStanceArmPush, setup_arm_push): per build the protector's rigid
shell as a static collider (SM_Gear_<Build>_ProtectorShell, its outside faces in spine_04's space) and the arms' bodies
(PA_Gear_<Build>_ArmBodies: the ragdoll's, the arm capsules grown by the sleeve and glove). `armonly` makes only those.
"""
import json
import os
import sys
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
DEST = os.environ.get("OS_PIECES_DEST", "/Game/Characters/Fighters/Pieces")   # OS_PIECES_DEST: import elsewhere (PiecesMH)
ROSTER = json.load(open(f"{REPO}/Tools/Blender/portrait_roster.json"))["fighters"]
GARMENTS = ("Trousers", "Jacket", "Belt")
GEAR = ("Protector", "Helmet", "Gloves", "FootGuards")
SKIP_SLOTS = ["Hair", "Brow", "Lash", "Eye", "Teeth", "Tongue", "Mouth"]   # cards and insides: nothing a garment touches
EAL = unreal.EditorAssetLibrary
Cloth = unreal.OpenStanceClothLibrary
BAND_DEPTH = 4.5           # cm: the belt band
HEM_BELOW_BELT_TOP = 17.8  # cm: the jacket hem under the belt top
BIG = 1.0e5
# Closed pieces with thickness worn over another: only their inside faces collide (see CreateMeshCollisionAsset).
INSIDE_ONLY = ("Protector", "Belt")
COLLIDES_WITH = {
    "Trousers": ("Body", "Belt"),
    "Jacket": ("Body", "Trousers", "Gloves", "Protector", "Belt"),
    "Belt": ("Body", "Trousers", "Jacket", "Protector"),
    "Protector": ("Body", "Jacket", "Gloves"),
}


# Solver iterations and substeps: the engine's 1 and 1 could not settle the anim drive against the mesh colliders, and
# the garments came out frayed, crumpled and torn at the seams in game (user, 2026-12-06: "the weights on the uniform
# are broken"). OS_CLOTH_ITER / OS_CLOTH_SUBSTEPS override them for trials.
# Cloth cost (Alpha profiling, 2026-12-14, Medium vs Medium showcase in editor -game, frame time; cloth = GameThread
# EventWait/Cloth; the first run after a rebuild is skewed by loading, so each was profiled again):
#   every drawn vertex (~30,000 particles a trouser or jacket), whole-body colliders, 8x2      160 ms a frame (6 fps)
#   jacket alone simulated, every vertex, colliders from reduced copies, 2x1                   28 ms
#   reduced copies of trousers and jacket simulated, reduced colliders, 4x1                    11 ms, but the trouser waistband
#       showed through the jacket skirt and skin through its back: a reduced collider sits inside the real surface
#   now: trousers and protector plain skinned; the jacket simulates a reduced copy (about 6,000 particles, the drawn
#   jacket follows it mesh to mesh over a 10 cm kernel) at 4x1 against full-detail trousers and colliders from a
#   30,000-vertex body, all cropped to the jacket's reach (REACH)                              16 ms (60 fps), cloth 12 ms
# Plain skinned, the jacket showed the body through its chest and shoulder blades and frayed at the elbows: its collisions
# hold the layers apart (they push past FREE's 1 to 4 mm). The trousers and protector look the same skinned. The reduced
# copies (BuildClothProxyLod, about PROXY_VERTS vertices) are removed before saving.
# Env overrides for trials: OS_CLOTH_PROXY=0 (no reduced copies), OS_CLOTH_PROXY_PARTS="Jacket,..." (which parts get
# one), OS_CLOTH_PROXY_VERTS="Part:n,...", OS_CLOTH_SIM_PROXY=0 (simulate every drawn vertex), OS_CLOTH_KINEMATIC=
# "Part:cm,..." (a part's vertices that may move less than that are kinematic; a section with none left is plain skinned),
# OS_CLOTH_REACH="Part:cm,...", OS_CLOTH_ITER / OS_CLOTH_SUBSTEPS.
PROXY_VERTS = {"Body": 30000, "Trousers": 6000, "Jacket": 10000, "Protector": 2500, "Gloves": 1200}
PROXY_VERTS.update({k: int(v) for k, v in (e.split(":") for e in os.environ.get("OS_CLOTH_PROXY_VERTS", "").split(",") if e)})
USE_PROXY = os.environ.get("OS_CLOTH_PROXY", "1") != "0"
PROXY_PARTS = [p for p in os.environ.get("OS_CLOTH_PROXY_PARTS", "Jacket,Gloves,Body").split(",") if p]
SIM_PROXY = os.environ.get("OS_CLOTH_SIM_PROXY", "1") == "1"
KINEMATIC_BELOW_CM = {k: float(v) for k, v in (e.split(":") for e in
                      os.environ.get("OS_CLOTH_KINEMATIC", "Trousers:0.5,Protector:0.5").split(",") if e)}
# The parts that still simulate: (slot word, cm). Their collider keeps only the triangles within that many cm of those
# sections (CreateMeshCollisionAsset's keep box): every collider triangle is skinned each substep, and the whole body and
# every layer cost the collar and belt about 15 ms a frame for two fighters.
REACH = {"Belt": ("", 15.0), "Jacket": ("", 3.0)}
REACH.update({k: ("", float(v)) for k, v in (e.split(":") for e in os.environ.get("OS_CLOTH_REACH", "").split(",") if e)})


def reach_box(mesh, word, margin):
    boxes = [b for slot, _, b in sections(mesh) if word in str(slot)]
    lo = unreal.Vector(min(b.min.x for b in boxes) - margin, min(b.min.y for b in boxes) - margin, min(b.min.z for b in boxes) - margin)
    hi = unreal.Vector(max(b.max.x for b in boxes) + margin, max(b.max.y for b in boxes) + margin, max(b.max.z for b in boxes) + margin)
    return lo, hi
ITERATIONS = int(os.environ.get("OS_CLOTH_ITER", "4"))
SUBSTEPS = int(os.environ.get("OS_CLOTH_SUBSTEPS", "1"))


def feel(edge=1.0, bend=0.15, area=1.0, drive=0.08, thickness=0.4, friction=0.5, damping=0.08, density=0.35):
    f = unreal.OpenStanceClothFeel()
    f.edge_stiffness, f.bending_stiffness, f.area_stiffness = edge, bend, area
    f.anim_drive_stiffness, f.collision_thickness, f.friction, f.damping, f.density = drive, thickness, friction, damping, density
    f.iterations, f.subdivisions = ITERATIONS, SUBSTEPS
    return f


COTTON = feel(bend=0.35, drive=0.4, thickness=0.8)   # twill: follows the body closely, yields where something presses
BELT = feel(bend=0.5, drive=0.05, density=0.5)
FOAM = feel(bend=1.0, drive=0.7, thickness=0.3, damping=0.2, density=0.6)


def rule(pin_z, free_z, max_cm, box_min=(-BIG, -BIG, -BIG), box_max=(BIG, BIG, BIG), limit=False, bones=(), full_weight=0.5):
    r = unreal.OpenStanceClothRule()
    r.pin_z, r.free_z, r.max_distance = pin_z, free_z, max_cm
    r.limit = limit
    r.bone_words, r.full_bone_weight = list(bones), full_weight
    r.box_min, r.box_max = unreal.Vector(*box_min), unreal.Vector(*box_max)
    return r


def everywhere(max_cm):
    return rule(BIG, BIG, max_cm)


def slots(mesh):
    return [str(m.get_editor_property("material_slot_name")) for m in mesh.get_editor_property("materials")]


def sections(mesh):
    """(slot name, section index, bounds) for each drawn section."""
    out = []
    for slot in slots(mesh):
        index = Cloth.find_section_for_material_slot(mesh, slot)
        if index >= 0:
            out.append((slot, index, Cloth.get_section_bounds(mesh, index)))
    return out


def mesh_bounds(mesh):
    box = None
    for _, _, b in sections(mesh):
        box = b if box is None else unreal.Box(unreal.Vector(min(box.min.x, b.min.x), min(box.min.y, b.min.y), min(box.min.z, b.min.z)),
                                               unreal.Vector(max(box.max.x, b.max.x), max(box.max.y, b.max.y), max(box.max.z, b.max.z)))
    return box


def load(path):
    return EAL.load_asset(path) if EAL.does_asset_exist(path) else None


RAGDOLL = "/Game/Characters/Fighters/Ragdoll/PHYS_MH_FighterBase_Body"
ARM_BONES = ["upperarm", "lowerarm", "hand"]
# Scales the trousers' and the jacket body's free distances (OS_CLOTH_FREE). With the full distances the cloth sank into the
# body and skin showed through the sleeves, back and thighs (the colliders did not hold it out); near-skinned on the body's
# own weights (skin_garment_to_body second pass) it stays whole. User 2026-12-06: "the weights on the uniform are broken".
FREE = float(os.environ.get("OS_CLOTH_FREE", "0.05"))
SKIRT_CM = float(os.environ.get("OS_SKIRT_CM", "0.05"))   # the skirt's free hem: with 10, 5 and 1 cm it crossed the trousers' waistband under the belt and showed as a frayed band
# The protector foam's free distance (OS_PROTECTOR_CM). With 2.5 cm it swung in onto the jacket under it in fast turns
# and the jacket showed through its back in white patches (the M2 match recordings, 2026-12-06), though skinned the jacket
# stays under the shell in every pose: the protector now rides its bone nearly rigid.
PROTECTOR_CM = float(os.environ.get("OS_PROTECTOR_CM", "0.1"))
SLEEVE_CM = 1.5   # the jacket sleeve and the glove's padding over the bare arm
# The shell's collision: its rigid outside faces (default), or with OS_SHELL_HULL=1 their convex hull (closed). The hull
# was tried for the mixed guard's rear arm on the stocky build and made no difference there; the faces stay.
HULL = os.environ.get("OS_SHELL_HULL", "0") == "1"


def setup_arm_push(build, log=print):
    protector = load(f"{DEST}/Gear/{build}/SK_Gear_{build}_Protector")
    if not protector:
        log("arm push: no protector", build)
        return False
    report = Cloth.create_rigid_collision_mesh(f"{DEST}/Gear/{build}/SM_Gear_{build}_ProtectorShell", protector, "spine_04", 0.9, [], HULL)
    log("arm push shell", build, report)
    if str(report).startswith("ERROR"):
        return False
    EAL.save_asset(f"{DEST}/Gear/{build}/SM_Gear_{build}_ProtectorShell", only_if_is_dirty=False)
    pa_path = f"{DEST}/Gear/{build}/PA_Gear_{build}_ArmBodies"
    if EAL.does_asset_exist(pa_path):
        pa = EAL.load_asset(pa_path)     # already grown (a loaded asset cannot always be deleted and copied again)
    else:
        pa = EAL.duplicate_asset(RAGDOLL, pa_path)
        log("arm push bodies", build, Cloth.inflate_capsules(pa, ARM_BONES, SLEEVE_CM))
    log("arm push bodies", build, Cloth.prepare_arm_bodies(pa, ARM_BONES))
    EAL.save_asset(pa_path, only_if_is_dirty=False)
    return True


def setup_build(build, log=print):
    body = next((load(f"{DEST}/{f['key']}/SK_Fighter_{f['key']}_Body") for f in ROSTER
                 if f"{f['kind']}_{f['sex']}" == build and load(f"{DEST}/{f['key']}/SK_Fighter_{f['key']}_Body")), None)
    pieces = {p: load(f"{DEST}/Dobok/{build}/SK_Dobok_{build}_{p}") for p in GARMENTS}
    pieces.update({p: load(f"{DEST}/Gear/{build}/SK_Gear_{build}_{p}") for p in GEAR})
    pieces["Body"] = body
    missing = [p for p, m in pieces.items() if m is None]
    if missing:
        log("pieces missing", build, missing)
        return False
    belt = mesh_bounds(pieces["Belt"])
    belt_top, belt_low = belt.max.z, belt.min.z
    band_bottom = belt_top - BAND_DEPTH
    hem = belt_top - HEM_BELOW_BELT_TOP
    half_waist = (belt.max.x - belt.min.x) / 2 + 2.0
    centre_x = (belt.max.x + belt.min.x) / 2

    hong = load(f"{DEST}/Gear/{build}/Hong/SK_Gear_{build}_Protector_Hong")
    proxied = []
    if USE_PROXY:
        for part, verts in PROXY_VERTS.items():
            if PROXY_PARTS and part not in PROXY_PARTS:
                continue
            for mesh in [pieces[part]] + ([hong] if part == "Protector" and hong else []):
                report = Cloth.build_cloth_proxy_lod(mesh, verts)
                log("proxy", mesh.get_name(), report)
                if str(report).startswith("ERROR"):
                    return False
                proxied.append(mesh)
    to_save = []
    ok = True
    for part, sources in COLLIDES_WITH.items():
        folder = f"{DEST}/Gear/{build}" if part == "Protector" else f"{DEST}/Dobok/{build}"
        kind = "Gear" if part == "Protector" else "Dobok"
        pa_path = f"{folder}/PA_{kind}_{build}_{part}_Collision"
        keep = (unreal.Vector(0, 0, 0), unreal.Vector(0, 0, 0))
        if part in REACH:
            keep = reach_box(pieces[part], *REACH[part])
        report = Cloth.create_mesh_collision_asset(pa_path, pieces[part], [pieces[s] for s in sources], SKIP_SLOTS,
                                                   [pieces[s] for s in INSIDE_ONLY if s in sources], *keep)
        log("collision", build, part, report)
        if str(report).startswith("ERROR"):
            ok = False
            continue
        EAL.save_asset(pa_path, only_if_is_dirty=False)
        phys = EAL.load_asset(pa_path)
        targets = [pieces[part]]
        if part == "Protector":
            hong = load(f"{folder}/Hong/SK_Gear_{build}_Protector_Hong")
            targets += [hong] if hong else []
        for mesh in targets:
            top = mesh_bounds(mesh).max.z
            low = mesh_bounds(mesh).min.z
            for slot, index, b in sections(mesh):
                if part == "Trousers":
                    rules = [rule(top - 3.0, top - 10.0, 2.5 * FREE), rule(low + 0.3 * (top - low), low, 8.0 * FREE)]
                    look = COTTON
                elif part == "Jacket" and "Collar" in slot:
                    rules = [everywhere(1.0)]
                    look = COTTON
                elif part == "Jacket":
                    rules = [rule(top - 5.0, top - 15.0, 4.0 * FREE),
                             rule(band_bottom - 1.0, hem, SKIRT_CM, (centre_x - half_waist, -BIG, hem - 1.0), (centre_x + half_waist, BIG, BIG))]
                    look = COTTON
                elif part == "Belt":
                    rules = [everywhere(0.5), rule(band_bottom, belt_low, 12.0)]
                    look = BELT
                else:
                    rules = [rule(top - 2.0, top - 8.0, PROTECTOR_CM)]
                    look = FOAM
                result = Cloth.setup_section_cloth_rules(mesh, index, phys, rules, KINEMATIC_BELOW_CM.get(part, 0.0), SIM_PROXY)
                log("cloth", mesh.get_name(), slot, f"z {b.min.z:.1f}-{b.max.z:.1f}", result)
                ok &= not str(result).startswith("ERROR")
            log("feel", mesh.get_name(), Cloth.configure_cloth_feel(mesh, look))
            to_save.append(mesh)
    # The cloth and colliders keep their own copies of the proxies: drop them before anything is saved or measured
    for mesh in proxied:
        Cloth.remove_cloth_proxy_lod(mesh)
    for mesh in to_save:
        log("saved", mesh.get_name(), Cloth.describe_cloth(mesh))
        EAL.save_asset(mesh.get_path_name().split(".")[0], only_if_is_dirty=False)
    return setup_arm_push(build, log) and ok


if __name__ == "__main__":
    out = open(f"{REPO}/Saved/Logs/setup_fighter_pieces.txt", "w", encoding="utf-8")
    log = lambda *a: (out.write(" ".join(str(x) for x in a) + "\n"), out.flush())
    try:
        only = [a for a in sys.argv[1:] if a not in ("quit", "armonly")]
        for build in sorted({f"{f['kind']}_{f['sex']}" for f in ROSTER}):
            if not only or build in only:
                (setup_arm_push if "armonly" in sys.argv[1:] else setup_build)(build, log)
        log("DONE")
    except Exception:
        log("ERROR\n" + traceback.format_exc())
    finally:
        out.close()
        if "quit" in sys.argv[1:]:
            unreal.SystemLibrary.quit_editor()
