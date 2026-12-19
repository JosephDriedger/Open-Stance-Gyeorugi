"""Give the MetaHuman fighters hair, eyebrows and eyelashes: MetaHuman grooms bound to each fighter's own head.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/make_fighter_grooms.py [Key ...] quit"

The fighters' MetaHuman heads (create_fighter_metahumans.py: /Game/Characters/Fighters/MetaHumans/Export/
MH_Fighter_<Key>_Head) are made with no hair. For each fighter and slot this makes a binding of a MetaHuman groom to that
head (the binding is the hard reference that cooks the groom) and the fighter's hair colour as material instances of the
groom's materials:
    /Game/Characters/Fighters/MetaHumans/Grooms/<Key>/GB_Fighter_<Key>_<Slot>
    /Game/Characters/Fighters/MetaHumans/Grooms/<Key>/MI_Fighter_<Key>_<Slot>_<index>
As for the referees (make_referee_grooms.py), the bindings' transfer does not take on Creator's heads, so each groom rides
the head bone rigidly, fitted from the head it is authored on (MetaHuman's older groom head or Creator's default head)
onto the fighter's (fit: the authoring head's skull mapped onto the fighter's axis by axis). The fighter's head is the one
the game shows, measured from its vertices by export_metahuman_fighter.py (SK_Fighter_<Key>_head.json), on the game
mesh's own head bone (OS_PIECES_DEST, OS_PIECES_SOURCE as for import_fighter_pieces.py). The fit, relative to the head
bone at the bind pose, goes to Config/DefaultGame.ini [OpenStance.FighterGrooms] <Key>_<Slot>=x y z qx qy qz qw sx sy sz (per-axis scale).

Styles are in STYLES: short or tied back, as fighters wear their hair under a helmet; colour is the MetaHuman hair shader's
melanin (dark 1 .. light 0) and redness only (natural colours, no dye). The hair is for the shots without a helmet (bows,
menus, the creation suite); the eyebrows and eyelashes always show. Log: Saved/Logs/make_fighter_grooms.txt.
"""
import json
import os
import sys
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
GROOMS = "/MetaHumanCharacter/Optional/Grooms/GroomAssets"
SOURCE_HEAD = "/MetaHumanCharacter/Optional/Grooms/GroomMesh/SKM_Groom_Head_Legacy01"
PACKAGE = "/Game/Characters/Fighters/MetaHumans"
SLOTS = ("Hair", "Eyebrows", "Eyelashes")
# The fighter as the game shows it (import_fighter_pieces.py) and its head as exported (export_metahuman_fighter.py writes
# SK_Fighter_<Key>_head.json: the eyes' midpoint and the crown, from the vertices, in the mesh's space)
PIECES_DEST = os.environ.get("OS_PIECES_DEST", "/Game/Characters/Fighters/Pieces")
PIECES_SOURCE = os.environ.get("OS_PIECES_SOURCE", f"{REPO}/Resources/Models/FinalRefinement/MetaHuman/Pieces")

# The authoring heads' eye midpoint and crown (cm), as in OpenStanceCombatDebugSubsystem::BuildReferee
# The heads MetaHuman's grooms are authored on, measured from their vertices as the fighters' heads are (eyes' midpoint
# front to back and height, crown, and the skull 6 cm above the eyes: width, depth, centre front to back; cm): the older
# groom head (SKM_Groom_Head_Legacy01) and MetaHuman Creator's default head (a new character's exported head).
AUTHORED = {
    "Legacy": {"eyes_y": 8.26, "eyes_z": 149.01, "crown": 159.91, "width": 14.06, "depth": 17.23, "centre_y": 1.51},
    "Creator": {"eyes_y": 9.70, "eyes_z": 160.93, "crown": 171.99, "width": 14.97, "depth": 18.04, "centre_y": 2.09},
}

M_LASH, F_LASH = "Eyelashes_S_Fine", "Eyelashes_L_SlightCurl"
# Key: (hair, eyebrows, eyelashes, melanin, redness); each a groom name under GROOMS/<Slot>/<name>/<name>
STYLES = {
    "MinjunPark": ("Hair_S_Casual", "Eyebrows_M_Fine", M_LASH, 0.93, 0.05),
    "DaehoKim": ("Hair_S_BrushCut", "Eyebrows_M_Thick", M_LASH, 0.94, 0.05),
    "MarcusBell": ("Hair_S_AfroFade", "Eyebrows_M_Dense", M_LASH, 0.96, 0.05),
    "TomasSilva": ("Hair_S_Clean", "Eyebrows_M_Natural", M_LASH, 0.90, 0.12),
    "RezaKarimi": ("Hair_S_Messy", "Eyebrows_M_Thick", M_LASH, 0.92, 0.08),
    "DiegoHerrera": ("Hair_S_Messy", "Eyebrows_M_Full", M_LASH, 0.90, 0.12),
    "LukasWeber": ("Hair_S_SideSweptFringe", "Eyebrows_M_Natural", M_LASH, 0.45, 0.25),
    "KwameMensah": ("Hair_S_AfroFade", "Eyebrows_M_Dense", M_LASH, 0.96, 0.05),
    "OliverHughes": ("Hair_S_Messy", "Eyebrows_M_Swept", M_LASH, 0.55, 0.40),
    "IbrahimKone": ("Hair_S_CurlyFade", "Eyebrows_M_Dense", M_LASH, 0.96, 0.05),
    "JackMitchell": ("Hair_S_SideSweptFringe", "Eyebrows_M_Natural", M_LASH, 0.70, 0.20),
    "EmreAydin": ("Hair_S_Clean", "Eyebrows_M_Thick", M_LASH, 0.90, 0.10),
    "SofiaReyes": ("Hair_S_LowPonytail", "Eyebrows_M_SlightArch", F_LASH, 0.85, 0.20),
    "AmaraOkafor": ("Hair_S_Cornrows", "Eyebrows_M_Natural", F_LASH, 0.96, 0.05),
    "AikoTanaka": ("Hair_S_LowPonytail", "Eyebrows_M_Fine", F_LASH, 0.93, 0.05),
    "HanaLee": ("Hair_S_LowPonytail", "Eyebrows_M_Thin", F_LASH, 0.92, 0.06),
    "LeilaHaddad": ("Hair_S_Updo", "Eyebrows_M_Full", F_LASH, 0.90, 0.10),
    "ChloeMartin": ("Hair_S_LowPonytail", "Eyebrows_M_SlightArch", F_LASH, 0.35, 0.45),
    "MeiLin": ("Hair_S_UpdoBuns", "Eyebrows_M_Fine", F_LASH, 0.93, 0.05),
    "IsabelaCosta": ("Hair_S_UpdoBraids", "Eyebrows_M_Natural", F_LASH, 0.85, 0.20),
    "MilicaJovanovic": ("Hair_S_PulledBack", "Eyebrows_M_Shaded", F_LASH, 0.60, 0.30),
    "NattayaSrisuk": ("Hair_S_Pixie", "Eyebrows_M_Thin", F_LASH, 0.93, 0.06),
    "EmmaTremblay": ("Hair_S_LowPonytail", "Eyebrows_M_SlightArch", F_LASH, 0.20, 0.35),
    "YasmineElAmrani": ("Hair_S_Updo", "Eyebrows_M_Thick", F_LASH, 0.90, 0.10),
    "MateoRossi": ("Hair_S_Clean", "Eyebrows_M_Natural", M_LASH, 0.85, 0.15),
    "YoussefMansour": ("Hair_S_BrushCut", "Eyebrows_M_Thick", M_LASH, 0.93, 0.06),
    "DucNguyen": ("Hair_S_Casual", "Eyebrows_M_Fine", M_LASH, 0.94, 0.05),
    "AnaKovac": ("Hair_S_PulledBack", "Eyebrows_M_SlightArch", F_LASH, 0.55, 0.30),
    "PriyaSharma": ("Hair_S_UpdoBraids", "Eyebrows_M_Full", F_LASH, 0.93, 0.06),
    "FatouDiallo": ("Hair_S_Cornrows", "Eyebrows_M_Natural", F_LASH, 0.96, 0.05),
}
KEYS = [a for a in sys.argv[1:] if a != "quit"] or list(STYLES)
FITS = {}
EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
ACTORS = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
LOG = open(f"{REPO}/Saved/Logs/make_fighter_grooms{'_library' if os.environ.get('OS_GROOMS_LIBRARY') == '1' else ''}.txt", "w", encoding="utf-8")


def log(*parts):
    LOG.write(" ".join(str(p) for p in parts) + "\n")
    LOG.flush()


def groom_space(groom, slot):
    """Which head a groom is authored on, from its bounds (as make_referee_grooms.groom_space)."""
    actor = ACTORS.spawn_actor_from_class(unreal.GroomActor, unreal.Vector(0, 0, 0))
    comp = actor.get_editor_property("groom_component")
    comp.set_editor_property("groom_asset", groom)
    origin, extent, _ = unreal.SystemLibrary.get_component_bounds(comp)
    actor.destroy_actor()
    if slot == "Hair":
        return "Legacy" if origin.z + extent.z < 169.0 else "Creator"
    return "Legacy" if origin.z < (157.0 if slot == "Eyebrows" else 151.0) else "Creator"


def head_measure(head):
    """The head's eye midpoint, crown and head bone at its bind pose, in component space."""
    actor = ACTORS.spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(0, 0, 0))
    comp = actor.skeletal_mesh_component
    comp.set_skinned_asset_and_update(head)
    space = unreal.RelativeTransformSpace.RTS_COMPONENT
    left = comp.get_socket_transform("FACIAL_L_Eye", space).translation
    right = comp.get_socket_transform("FACIAL_R_Eye", space).translation
    head_bind = comp.get_socket_transform("head", space)
    actor.destroy_actor()
    bounds = head.get_bounds()
    crown = bounds.origin.z + bounds.box_extent.z
    return (left + right) * 0.5, crown, head_bind


def bone_bind(mesh, bone):
    """A bone's bind pose in a skeletal mesh's component space."""
    actor = ACTORS.spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(0, 0, 0))
    comp = actor.skeletal_mesh_component
    comp.set_skinned_asset_and_update(mesh)
    t = comp.get_socket_transform(bone, unreal.RelativeTransformSpace.RTS_COMPONENT)
    actor.destroy_actor()
    return t


def fit(space, head, head_bind, slot):
    """The groom's transform onto the fighter's head, relative to its head bone at the bind pose: the authoring head's
    skull mapped onto the fighter's, axis by axis (a rigid groom cannot follow a different skull, but it can be sized to
    it: a narrower, shorter skull than the groom's leaves the hair standing off the temples, a wider one pokes through).
    Across and front to back by the skull's width and depth, up by the eyes-to-crown height. The hair sits on the crown
    and is centred on the skull front to back; the eyebrows and eyelashes follow the eyes."""
    a = AUTHORED[space]
    clamp = lambda v: min(max(v, 0.85), 1.2)
    sx = clamp(head["skull_width"] / a["width"])
    sy = clamp(head["skull_depth"] / a["depth"])
    sz = clamp((head["crown"] - head["eyes"][2]) / (a["crown"] - a["eyes_z"]))
    if slot == "Hair":
        ty = head["skull_centre_y"] - a["centre_y"] * sy
        tz = head["crown"] + 0.2 - a["crown"] * sz
    else:
        ty = head["eyes"][1] - a["eyes_y"] * sy
        tz = head["eyes"][2] - a["eyes_z"] * sz
    t = unreal.Transform(unreal.Vector(head["eyes"][0], ty, tz), unreal.Rotator(0, 0, 0), unreal.Vector(sx, sy, sz))
    rel = t.make_relative(head_bind)
    p, q, sc = rel.translation, rel.rotation, rel.scale3d
    return f"{p.x:.4f} {p.y:.4f} {p.z:.4f} {q.x:.6f} {q.y:.6f} {q.z:.6f} {q.w:.6f} {sc.x:.5f} {sc.y:.5f} {sc.z:.5f}"


def write_fits():
    """FITS into Config/DefaultGame.ini [OpenStance.FighterGrooms], keeping entries for fighters not rebuilt now."""
    path = f"{REPO}/Config/DefaultGame.ini"
    text = open(path, encoding="utf-8").read()
    head = "[OpenStance.FighterGrooms]"
    note = ["; Tools/Unreal/make_fighter_grooms.py: each MetaHuman fighter's groom fitted onto its head, relative to the",
            "; head bone at the bind pose: <Key>_<Slot>=x y z qx qy qz qw sx sy sz"]
    old, rest = {}, ""
    if head in text:
        start = text.index(head)
        end = text.find("\n[", start + 1)
        block = text[start:end if end >= 0 else len(text)]
        old = dict(l.split("=", 1) for l in block.splitlines() if "=" in l and not l.startswith(";"))
        rest = text[end + 1:] if end >= 0 else ""
        text = text[:start]
    old.update(FITS)
    text = text.rstrip("\n") + "\n\n" + "\n".join([head] + note + [f"{k}={v}" for k, v in sorted(old.items())]) + "\n"
    if rest:
        text += "\n" + rest
    open(path, "w", encoding="utf-8", newline="\n").write(text)


def ensure_head(key):
    """The fighter's exported head; exported again from its character (and saved) when it is not in the project."""
    path = f"{PACKAGE}/Export/MH_Fighter_{key}_Head"
    if not EAL.does_asset_exist(path):
        character = EAL.load_asset(f"{PACKAGE}/MH_Fighter_{key}")
        sub = unreal.get_editor_subsystem(unreal.MetaHumanCharacterEditorSubsystem)
        if not character or not sub.try_add_object_to_edit(character):
            return None
        geo = unreal.MetaHumanGeometryExportParams()
        geo.project_path = f"{PACKAGE}/Export"
        geo.head_skeletal_mesh = True
        geo.body_skeletal_mesh = False
        geo.full_body_skeletal_mesh = False
        geo.overwrite_existing_assets = True
        unreal.MetaHumanCharacterExportBlueprintLibrary.export_geometry(character, geo)
        if not EAL.does_asset_exist(path):
            return None
        EAL.save_asset(path, only_if_is_dirty=False)
        log(key, "head exported again")
    return EAL.load_asset(path)


def fighter(key):
    hair, brows, lashes, melanin, redness = STYLES[key]
    folder = f"{PACKAGE}/Grooms/{key}"
    head = ensure_head(key)
    if not head:
        log(key, "NO HEAD (run create_fighter_metahumans.py first)")
        return False
    source = EAL.load_asset(SOURCE_HEAD)
    # The head the game shows, measured from its vertices (the exported head's bounds are not tight: a crown a centimetre
    # low sinks the hair into the scalp), on the game mesh's own head bone.
    measured_head = None
    measured = f"{PIECES_SOURCE}/{key}/SK_Fighter_{key}_head.json"
    body = EAL.load_asset(f"{PIECES_DEST}/{key}/SK_Fighter_{key}_Body") if EAL.does_asset_exist(f"{PIECES_DEST}/{key}/SK_Fighter_{key}_Body") else None
    if os.path.exists(measured) and body:
        m = json.load(open(measured, encoding="utf-8"))
        measured_head = m
        head_bind = bone_bind(body, "head")
        log(key, "measured head on", body.get_path_name(), "head bone", round(head_bind.translation.y, 2), round(head_bind.translation.z, 2))
    else:
        log(key, "NO MEASURED HEAD", measured, "(run build_metahuman_fighters.sh export) or no game mesh")
        return False
    for slot, name in zip(SLOTS, (hair, brows, lashes)):
        groom = EAL.load_asset(f"{GROOMS}/{slot}/{name}/{name}")
        if not groom:
            log(key, slot, name, "NO GROOM")
            continue
        binding_path = f"{folder}/GB_Fighter_{key}_{slot}"
        if EAL.does_asset_exist(binding_path):
            EAL.delete_asset(binding_path)
        binding = unreal.GroomLibrary.create_new_groom_binding_asset_with_path(binding_path, groom, head, 100, source, 0)
        if not binding:
            log(key, slot, "BINDING FAILED")
            continue
        if binding.get_editor_property("groom") != groom:
            # A binding already loaded at this path survives the delete, and creating one there hands it back unchanged
            # (the old style): point it at the new groom.
            binding.set_editor_property("groom", groom)
            log(key, slot, "binding repointed to", name)
        EAL.save_asset(binding_path, only_if_is_dirty=False)
        for i, entry in enumerate(groom.get_editor_property("hair_groups_materials")):
            parent = entry.get_editor_property("material")
            mi_name = f"MI_Fighter_{key}_{slot}_{i}"
            mi_path = f"{folder}/{mi_name}"
            if EAL.does_asset_exist(mi_path):
                EAL.delete_asset(mi_path)
            if not parent:
                continue
            mic = TOOLS.create_asset(mi_name, folder, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
            mic.set_editor_property("parent", parent)
            MEL.set_material_instance_scalar_parameter_value(mic, "hairMelanin", melanin)
            MEL.set_material_instance_scalar_parameter_value(mic, "hairRedness", redness)
            MEL.update_material_instance(mic)
            EAL.save_asset(mi_path, only_if_is_dirty=False)
        space = groom_space(groom, slot)
        FITS[f"{key}_{slot}"] = fit(space, measured_head, head_bind, slot)
        log(key, slot, name, space, FITS[f"{key}_{slot}"])
    return True


def main():
    try:
        results = {k: fighter(k) for k in KEYS}
        write_fits()
        log("DONE", results)
    except Exception:
        log("ERROR\n" + traceback.format_exc())
    finally:
        LOG.close()
        if "quit" in sys.argv[1:]:
            unreal.SystemLibrary.quit_editor()


# make_creator_options.py imports this file for its fits and measurements (OS_GROOMS_LIBRARY=1) without building grooms.
if os.environ.get("OS_GROOMS_LIBRARY") != "1":
    main()
