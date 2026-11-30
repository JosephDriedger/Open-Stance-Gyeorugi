"""Give the referees hair, eyebrows and (Jorge) a moustache: MetaHuman grooms bound to each referee's own head.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/make_referee_grooms.py [Name ...] quit"

The referee characters (/Game/Characters/Officials/MH_Referee_<Name>) were made with no hair or eyebrows. The MetaHuman
plugin's grooms (/MetaHumanCharacter/Optional/Grooms) come with bindings to its default head (SKM_Groom_Head_Legacy01),
so for each referee and groom this makes a binding to the referee's own head, /Game/Characters/Officials/Export/
MH_Referee_<Name>_Head, transferred from the default head (same topology):
    /Game/Characters/Officials/Grooms/<Name>/GB_Referee_<Name>_<Slot>
and the referee's hair colour as material instances of each of the groom's materials (strands, cards, helmet):
    /Game/Characters/Officials/Grooms/<Name>/MI_Referee_<Name>_<Slot>_<index>
The bindings' transfer from the default head does not take (the referees' heads are MetaHuman Creator's newer head,
with the neck and shoulders, not the default head's topology), so the game shows each groom rigidly, on the head bone,
fitted from the head the groom is authored on to the referee's: anchored between the eyes and scaled by the height from
the eyes to the crown. MetaHuman's grooms are authored on one of two heads (the older groom head or Creator's default
head, about 11 cm taller), so this classifies each by its bounds (groom_space) and writes it to Config/DefaultGame.ini
[OpenStance.RefereeGrooms] <Name>_<Slot>=Legacy|Creator; the bindings are kept as the hard references that cook each
groom. The game (UOpenStanceCombatDebugSubsystem::BuildReferee) puts a groom component on the referee's head for every
binding it finds by those names. Styles are in STYLES: neat, as WT referees wear their hair; colour is the MetaHuman hair
shader's melanin (dark 1 .. light 0) and redness. Log: Saved/Logs/make_referee_grooms.txt.
"""
import sys
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
GROOMS = "/MetaHumanCharacter/Optional/Grooms/GroomAssets"
SOURCE_HEAD = "/MetaHumanCharacter/Optional/Grooms/GroomMesh/SKM_Groom_Head_Legacy01"
OFFICIALS = "/Game/Characters/Officials"
SLOTS = ("Hair", "Eyebrows", "Mustache", "Beard")

# Name: ({slot: groom path under GROOMS}, melanin, redness)
STYLES = {
    "Bo": ({"Hair": "Hair/Hair_S_Updo/Hair_S_Updo", "Eyebrows": "Eyebrows/Eyebrows_M_Natural/Eyebrows_M_Natural"}, 0.90, 0.10),
    "Jorge": ({"Hair": "Hair/Hair_S_Clean/Hair_S_Clean", "Eyebrows": "Eyebrows/Eyebrows_M_Thick/Eyebrows_M_Thick",
               "Mustache": "Mustaches/Mustache_S_Full/Mustache_S_Full"}, 0.88, 0.15),
    "Kelvin": ({"Hair": "Hair/Hair_S_Casual/Hair_S_Casual", "Eyebrows": "Eyebrows/Eyebrows_M_Fine/Eyebrows_M_Fine"}, 0.92, 0.05),
    "Omari": ({"Hair": "Hair/Hair_S_CoilBuzzCut/Hair_S_CoilBuzzCut", "Eyebrows": "Eyebrows/Eyebrows_M_Dense/Eyebrows_M_Dense"}, 0.95, 0.05),
    "Vivian": ({"Hair": "Hair/Hair_S_LowPonytail/Hair_S_LowPonytail",
                "Eyebrows": "Eyebrows/Eyebrows_M_SlightArch/Eyebrows_M_SlightArch"}, 0.62, 0.35),
    "Walter": ({"Hair": "Hair/Hair_S_RecedeMessy/Hair_S_RecedeMessy",
                "Eyebrows": "Eyebrows/Eyebrows_M_Scraggly/Eyebrows_L_Scraggly"}, 0.25, 0.05),
}
NAMES = [a for a in sys.argv[1:] if a != "quit"] or list(STYLES)
SPACES = {}
EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
LOG = open(f"{REPO}/Saved/Logs/make_referee_grooms.txt", "w", encoding="utf-8")


def log(*parts):
    LOG.write(" ".join(str(p) for p in parts) + "\n")
    LOG.flush()


def groom_space(groom, slot):
    """Which head a groom is authored on, from its bounds: MetaHuman's grooms come in two spaces, the older groom head
    (SKM_Groom_Head_Legacy01: eyes 149 cm, crown 159.9) and Creator's newer default head (eyes 160, crown 171.6)."""
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    actor = actors.spawn_actor_from_class(unreal.GroomActor, unreal.Vector(0, 0, 0))
    comp = actor.get_editor_property("groom_component")
    comp.set_editor_property("groom_asset", groom)
    origin, extent, _ = unreal.SystemLibrary.get_component_bounds(comp)
    actor.destroy_actor()
    if slot == "Hair":
        legacy = origin.z + extent.z < 169.0          # the top of the hair: about 160-167 on the older head, 174-176 on the newer
    else:
        legacy = origin.z < (157.0 if slot == "Eyebrows" else 151.0)   # brows about 150.8 against 163.5; lips about 144 against 156
    return "Legacy" if legacy else "Creator"


def write_spaces(spaces):
    """Each referee's grooms' spaces into Config/DefaultGame.ini [OpenStance.RefereeGrooms] (<Name>_<Slot>=Legacy|Creator),
    keeping entries for referees not rebuilt now."""
    path = f"{REPO}/Config/DefaultGame.ini"
    text = open(path, encoding="utf-8").read()
    head = "[OpenStance.RefereeGrooms]"
    note = ["; Tools/Unreal/make_referee_grooms.py: the head each referee's groom is authored on (the game fits it from that",
            "; head onto the referee's): Legacy = MetaHuman's older groom head, Creator = MetaHuman Creator's default head"]
    old, rest = {}, ""
    if head in text:
        start = text.index(head)
        end = text.find("\n[", start + 1)
        block = text[start:end if end >= 0 else len(text)]
        old = dict(l.split("=", 1) for l in block.splitlines() if "=" in l and not l.startswith(";") and "_" in l.split("=", 1)[0])
        rest = text[end + 1:] if end >= 0 else ""
        text = text[:start]
    old.update(spaces)
    text = text.rstrip("\n") + "\n\n" + "\n".join([head] + note + [f"{k}={v}" for k, v in sorted(old.items())]) + "\n"
    if rest:
        text += "\n" + rest
    open(path, "w", encoding="utf-8", newline="\n").write(text)


def referee(name):
    slots, melanin, redness = STYLES[name]
    folder = f"{OFFICIALS}/Grooms/{name}"
    head = EAL.load_asset(f"{OFFICIALS}/Export/MH_Referee_{name}_Head")
    source = EAL.load_asset(SOURCE_HEAD)
    for slot in SLOTS:
        binding_path = f"{folder}/GB_Referee_{name}_{slot}"
        if slot not in slots:
            if EAL.does_asset_exist(binding_path):
                EAL.delete_asset(binding_path)   # a style dropped from STYLES
            continue
        groom = EAL.load_asset(f"{GROOMS}/{slots[slot]}")
        if EAL.does_asset_exist(binding_path):
            EAL.delete_asset(binding_path)
        binding = unreal.GroomLibrary.create_new_groom_binding_asset_with_path(binding_path, groom, head, 100, source, 0)
        if not binding:
            log(name, slot, "BINDING FAILED")
            continue
        EAL.save_asset(binding_path, only_if_is_dirty=False)
        for i, entry in enumerate(groom.get_editor_property("hair_groups_materials")):
            parent = entry.get_editor_property("material")
            mi_name = f"MI_Referee_{name}_{slot}_{i}"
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
        SPACES[f"{name}_{slot}"] = groom_space(groom, slot)
        log(name, slot, slots[slot].rsplit("/", 1)[1], SPACES[f"{name}_{slot}"], "bound;", len(groom.get_editor_property("hair_groups_materials")), "materials")
    return True


try:
    results = {n: referee(n) for n in NAMES}
    write_spaces(SPACES)
    log("DONE", results)
except Exception:
    log("ERROR\n" + traceback.format_exc())
finally:
    LOG.close()
    if "quit" in sys.argv[1:]:
        unreal.SystemLibrary.quit_editor()
