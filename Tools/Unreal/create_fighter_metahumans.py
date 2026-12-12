"""Make the premade fighters' human layer from MetaHuman Creator: one body per build, each fighter's own face and skin.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/create_fighter_metahumans.py [Key ...] quit"

The looks are in Tools/Unreal/fighter_metahuman_looks.json:
  builds.<Kind>_<Sex>: the MetaHuman preset whose body the build starts from (the right sex and an athletic build), and
      the build's height and weight (GDD 5.4.2). The body is set with MetaHuman's body constraints: height, then the
      trunk and limb girths scaled by sqrt(BMI / 22.2) (as create_body_types.py does).
  fighters.<Key>: the preset whose face, skin and eyes the fighter takes (fighters are free to differ from it later:
      every option is a MetaHuman Creator setting, the creation suite's controls).
Per build <B>  /Game/Characters/Fighters/MetaHumans/MH_FighterBody_<B>             (the build's body)
Per fighter    /Game/Characters/Fighters/MetaHumans/MH_Fighter_<Key>                (a copy of its build's body with
                   the face model coefficients, skin and eye settings of its face preset; the body never changes, so
                   every fighter of a build wears the same garments and gear)
               /Game/Characters/Fighters/MetaHumans/Export/MH_Fighter_<Key>_{Body,Head}   exported geometry
               Resources/Models/MetaHuman/Fighters/MH_Fighter_<Key>_{Body,Head}.fbx      for Tools/Blender/metahuman_donor.py
               /Game/Characters/Fighters/MetaHumans/Materials/<Key>/MI_Fighter_<Key>_<slot> and T_Fighter_<Key>_<map>
                   the Creator preview's skin, eye and teeth materials with the locally synthesized face textures
                   (make_referee_materials.py's method), keyed by material slot name for import_fighter_pieces.py.
No cloud requests (no face rig, no high-resolution texture download). Log: Saved/Logs/create_fighter_metahumans.txt.
"""
import json
import math
import os
import sys
import traceback

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

REPO = "D:/Open-Stance-Gyeorugi"
LOOKS = json.load(open(f"{REPO}/Tools/Unreal/fighter_metahuman_looks.json", encoding="utf-8"))
PACKAGE = "/Game/Characters/Fighters/MetaHumans"
EXPORT_PATH = f"{PACKAGE}/Export"
OUT_DIR = f"{REPO}/Resources/Models/MetaHuman/Fighters"
MEDIUM_BMI = 68.0 / 1.75 ** 2
GIRTHS = ["Chest", "Waist", "Hip", "High Hip", "Thigh", "Knee", "Calf", "Bicep", "Forearm", "Neck"]
EAL = unreal.EditorAssetLibrary
ARGS = [a for a in sys.argv[1:] if a != "quit"]
os.makedirs(OUT_DIR, exist_ok=True)
LOG = open(f"{REPO}/Saved/Logs/create_fighter_metahumans.txt", "w", encoding="utf-8")


def log(*parts):
    LOG.write(" ".join(str(p) for p in parts) + "\n")
    LOG.flush()


import make_referee_materials as mrm  # noqa: E402  (its texture/material savers; its own run is guarded below)


def export_fbx(asset, filename):
    task = unreal.AssetExportTask()
    task.object, task.filename = asset, filename
    task.automated, task.prompt, task.replace_identical = True, False, True
    opts = unreal.FbxExportOption()
    opts.export_morph_targets = True
    opts.export_preview_mesh = False
    opts.level_of_detail = False
    opts.collision = False
    opts.vertex_color = True
    opts.fbx_export_compatibility = unreal.FbxExportCompatibility.FBX_2020
    task.options = opts
    ok = unreal.Exporter.run_asset_export_task(task)
    log("export", asset.get_path_name(), "->", filename, "ok" if ok else "FAILED")
    return ok


def copy_of(source, path):
    if not EAL.does_asset_exist(path) and not EAL.duplicate_asset(source, path):
        raise RuntimeError(f"could not copy {source} -> {path}")
    return EAL.load_asset(path)


class Editing:
    def __init__(self, sub, character):
        self.sub, self.character = sub, character

    def __enter__(self):
        if not self.sub.try_add_object_to_edit(self.character):
            raise RuntimeError(f"could not open {self.character.get_path_name()} for editing")
        return self.character

    def __exit__(self, *exc):
        if self.sub.is_object_added_for_editing(self.character):
            self.sub.remove_object_to_edit(self.character)


def body_for(sub, build):
    spec = LOOKS["builds"][build]
    path = f"{PACKAGE}/MH_FighterBody_{build}"
    fresh = not EAL.does_asset_exist(path)
    character = copy_of(f"/MetaHumanCharacter/Optional/Presets/{spec['preset']}", path)
    if not fresh:
        return character
    height, weight = spec["height"], spec["weight"]
    with Editing(sub, character):
        cons = {str(c.name): c for c in sub.get_body_constraints(character)}
        cons["Height"].is_active = True
        cons["Height"].target_measurement = height
        sub.set_body_constraints(character, list(cons.values()))
        sub.commit_body_state(character)
        cons = {str(c.name): c for c in sub.get_body_constraints(character)}
        factor = math.sqrt(weight / (height / 100.0) ** 2 / MEDIUM_BMI) * spec.get("girth", 1.0)
        for g in GIRTHS:
            c = cons[g]
            c.is_active = True
            c.target_measurement = min(c.max_measurement, max(c.min_measurement, c.target_measurement * factor))
        sub.set_body_constraints(character, list(cons.values()))
        sub.commit_body_state(character)
    EAL.save_asset(path, only_if_is_dirty=False)
    log(build, "body from", spec["preset"], f"{height} cm {weight} kg girth x{factor:.3f}")
    return character


def fighter(sub, key, look):
    build = f"{look['kind']}_{look['sex']}"
    body_for(sub, build)
    name = f"MH_Fighter_{key}"
    path = f"{PACKAGE}/{name}"
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    character = copy_of(f"{PACKAGE}/MH_FighterBody_{build}", path)
    blend = look.get("blend") or [[look["face"], 1.0]]
    coefficients = None
    for preset, weight in blend:
        source = copy_of(f"/MetaHumanCharacter/Optional/Presets/{preset}", f"{PACKAGE}/Scratch/{preset.replace('-', '_')}")
        with Editing(sub, source):
            c = list(sub.get_face_model_coefficients(source))
        coefficients = [weight * x for x in c] if coefficients is None else [a + weight * x for a, x in zip(coefficients, c)]
    skin_preset = copy_of(f"/MetaHumanCharacter/Optional/Presets/{look.get('skin', blend[0][0])}",
                          f"{PACKAGE}/Scratch/{look.get('skin', blend[0][0]).replace('-', '_')}")
    skin = skin_preset.get_editor_property("skin_settings")
    eyes = skin_preset.get_editor_property("eyes_settings")
    makeup = skin_preset.get_editor_property("makeup_settings")
    with Editing(sub, character):
        sub.set_face_model_coefficients(character, coefficients)
        sub.commit_face_state(character)
        if "skin_uv" in look:   # the creation suite's tone chart (U, V): natural tones only
            props = skin.get_editor_property("skin")
            props.set_editor_property("u", look["skin_uv"][0])
            props.set_editor_property("v", look["skin_uv"][1])
            skin.set_editor_property("skin", props)
        sub.commit_skin_settings(character, skin)
        sub.commit_eyes_settings(character, eyes)
        sub.commit_makeup_settings(character, makeup)
        geo = unreal.MetaHumanGeometryExportParams()
        geo.project_path = EXPORT_PATH
        geo.head_skeletal_mesh = True
        geo.body_skeletal_mesh = True
        geo.full_body_skeletal_mesh = False
        geo.overwrite_existing_assets = True
        unreal.MetaHumanCharacterExportBlueprintLibrary.export_geometry(character, geo)
        for part in ("Body", "Head"):   # kept: make_fighter_grooms.py binds and fits the grooms to the head
            if EAL.does_asset_exist(f"{EXPORT_PATH}/{name}_{part}"):
                EAL.save_asset(f"{EXPORT_PATH}/{name}_{part}", only_if_is_dirty=False)
        save_skin(sub, character, key)
    EAL.save_asset(path, only_if_is_dirty=False)
    slot_order = {}
    for part in ("Body", "Head"):
        mesh = EAL.load_asset(f"{EXPORT_PATH}/{name}_{part}")
        if mesh:
            # The FBX names each section after its material (M_GrayTexture_Head, then _<index> for repeats): keep the
            # slot names in order so the Blender build and the import can give each section its saved material.
            slot_order[part] = [[str(s.get_editor_property("material_slot_name")),
                                 s.get_editor_property("material_interface").get_name() if s.get_editor_property("material_interface") else ""]
                                for s in mesh.get_editor_property("materials")]
            export_fbx(mesh, f"{OUT_DIR}/{name}_{part}.fbx")
        else:
            log("missing exported mesh", name, part)
    mats_json = f"{OUT_DIR}/{name}_materials.json"
    data = json.load(open(mats_json, encoding="utf-8")) if os.path.exists(mats_json) else {}
    json.dump({"slots": data, "order": slot_order}, open(mats_json, "w", encoding="utf-8"), indent=1)
    log(key, "done: build", build, "face", blend, "coefficients", len(coefficients))


def save_skin(sub, character, key):
    """The Creator preview actor's materials saved as assets, one per material slot (body and head)."""
    actor = sub.spawn_meta_human_actor(character, True)
    folder = f"{PACKAGE}/Materials/{key}"
    textures, slots = {}, {}
    try:
        for part, component in (("Body", actor.get_editor_property("body_component")),
                                ("Head", actor.get_editor_property("face_component"))):
            for i, slot_name in enumerate(str(n) for n in component.get_material_slot_names()):
                source = component.get_material(i)
                if isinstance(source, unreal.MaterialInstanceDynamic):
                    short = slot_name.replace("_shader_shader", "").replace("_shader", "")
                    mic = mrm.save_material(source, folder, f"MI_Fighter_{key}_{part}_{short}", textures,
                                            owner=key, prefix="T_Fighter")
                    slots[f"{part}:{slot_name}"] = mic.get_path_name() if mic else None
                else:
                    slots[f"{part}:{slot_name}"] = source.get_path_name() if source else None
    finally:
        actor.destroy_actor()
    with open(f"{OUT_DIR}/MH_Fighter_{key}_materials.json", "w", encoding="utf-8") as f:
        json.dump(slots, f, indent=1)   # fighter() wraps this as {"slots": ..., "order": ...} after the export
    log(key, "materials", len(slots), "textures", sorted(t.get_name() for t in textures.values() if t))


try:
    sub = unreal.get_editor_subsystem(unreal.MetaHumanCharacterEditorSubsystem)
    wanted = ARGS or list(LOOKS["fighters"])
    for key in wanted:
        try:
            fighter(sub, key, LOOKS["fighters"][key])
        except Exception:
            log("ERROR", key, "\n" + traceback.format_exc())
    if EAL.does_directory_exist(f"{PACKAGE}/Scratch"):
        EAL.delete_directory(f"{PACKAGE}/Scratch")
    log("DONE")
except Exception:
    log("ERROR\n" + traceback.format_exc())
finally:
    LOG.close()
    if "quit" in sys.argv[1:]:
        unreal.SystemLibrary.quit_editor()
