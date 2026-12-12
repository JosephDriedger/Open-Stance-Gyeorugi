"""Give the referees their skin: save each referee's MetaHuman Creator preview materials as real assets.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/make_referee_materials.py [Name ...] quit"

The referees (/Game/Characters/Officials/MH_Referee_<Name>, MetaHuman Character assets) were exported on Creator's grey
preview ("clay") materials: their high-resolution textures and face rig need MetaHuman's cloud services, which have
not been run. Opened for editing, though, a character synthesizes its face textures locally (1K base colour, normal
and cavity, with the animated deltas) and its preview actor wears the full skin, eye, teeth and lash materials. This
script opens each referee, spawns that preview actor, and for every face and body material slot saves:
  - a MaterialInstanceConstant under /Game/Characters/Officials/Materials/<Name>/ with the preview's own parent and
    every parameter it overrides (MI_Referee_<Name>_<slot>);
  - the synthesized base colour and normal textures it uses, saved into that folder (T_Referee_<Name>_<Map>):
    a transient texture cannot be saved or exported directly, so each is drawn through a copy material into a render
    target, written to Saved/RefereeTextures/<Name>/<Map>.png and imported (the animated wrinkle deltas are left to the
    parent's defaults: the referee's face does not animate; the synthesized cavity map comes out empty, so the
    parent's default is kept for it too);
and puts the materials on /Game/Characters/Officials/Export/MH_Referee_<Name>_Body and _Head, which the game shows
(the merged _FullBody has one material slot for face and body, so it cannot carry both skins).
Perforce: check the Export meshes out first. Log: Saved/Logs/make_referee_materials.txt.
"""
import os
import sys
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
NAMES = [a for a in sys.argv[1:] if a != "quit"] or ["Bo", "Jorge", "Kelvin", "Omari", "Vivian", "Walter"]
OFFICIALS = "/Game/Characters/Officials"
EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
# Also imported by create_fighter_metahumans.py for save_material / persistent_texture: the referee run is under __main__.
LOG = open(f"{REPO}/Saved/Logs/make_referee_materials.txt", "w", encoding="utf-8") if __name__ == "__main__" else None


def log(*parts):
    if LOG:
        LOG.write(" ".join(str(p) for p in parts) + "\n")
        LOG.flush()


COPY_FOLDER = f"{OFFICIALS}/Materials/Tools"
SAMPLERS = {"Color": unreal.MaterialSamplerType.SAMPLERTYPE_COLOR,
            "Linear": unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR,
            "Normal": unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL,
            "Gray": unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE,
            "GraySRGB": unreal.MaterialSamplerType.SAMPLERTYPE_GRAYSCALE}
SAVED_MAPS = ("Basecolor", "Normal")   # the synthesized maps saved; not the animated deltas, nor the cavity (it comes out empty)


def copy_material(kind):
    """An unlit material that writes its texture parameter Tex out as it is (a normal map remapped to 0..1)."""
    path = f"{COPY_FOLDER}/M_TextureCopy_{kind}"
    if EAL.does_asset_exist(path):
        return EAL.load_asset(path)
    m = TOOLS.create_asset(path.rsplit("/", 1)[1], COPY_FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    sample = MEL.create_material_expression(m, unreal.MaterialExpressionTextureSampleParameter2D, -600, 0)
    sample.set_editor_property("parameter_name", "Tex")
    sample.set_editor_property("sampler_type", SAMPLERS[kind])
    if kind == "Normal":
        sample.set_editor_property("texture", EAL.load_asset("/Engine/EngineMaterials/DefaultNormal"))
        half = MEL.create_material_expression(m, unreal.MaterialExpressionConstant, -600, 250)
        half.set_editor_property("r", 0.5)
        mul = MEL.create_material_expression(m, unreal.MaterialExpressionMultiply, -350, 0)
        add = MEL.create_material_expression(m, unreal.MaterialExpressionAdd, -200, 0)
        MEL.connect_material_expressions(sample, "RGB", mul, "A")
        MEL.connect_material_expressions(half, "", mul, "B")
        MEL.connect_material_expressions(mul, "", add, "A")
        MEL.connect_material_expressions(half, "", add, "B")
        MEL.connect_material_property(add, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    else:
        sample.set_editor_property("texture", EAL.load_asset("/Engine/EngineResources/DefaultTexture"))
        MEL.connect_material_property(sample, "RGB", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.recompile_material(m)
    EAL.save_asset(path, only_if_is_dirty=False)
    return m


def persistent_texture(tex, folder, name, referee_name, map_name, png_root="RefereeTextures"):
    """The transient texture tex saved as folder/name: drawn into a render target and imported from a PNG."""
    compression = tex.get_editor_property("compression_settings")
    if compression == unreal.TextureCompressionSettings.TC_NORMALMAP:
        kind = "Normal"
    elif compression in (unreal.TextureCompressionSettings.TC_GRAYSCALE, unreal.TextureCompressionSettings.TC_ALPHA):
        kind = "GraySRGB" if tex.get_editor_property("srgb") else "Gray"
    else:
        kind = "Color" if tex.get_editor_property("srgb") else "Linear"
    world = unreal.EditorLevelLibrary.get_editor_world()
    size = max(tex.blueprint_get_size_x(), 16)
    rt = unreal.RenderingLibrary.create_render_target2d(world, size, size,
                                                         unreal.TextureRenderTargetFormat.RTF_RGBA8_SRGB if kind in ("Color", "GraySRGB") else unreal.TextureRenderTargetFormat.RTF_RGBA8)
    mid = unreal.MaterialLibrary.create_dynamic_material_instance(world, copy_material(kind))
    mid.set_texture_parameter_value("Tex", tex)
    unreal.RenderingLibrary.draw_material_to_render_target(world, rt, mid)
    out_dir = f"{REPO}/Saved/{png_root}/{referee_name}"
    os.makedirs(out_dir, exist_ok=True)
    unreal.RenderingLibrary.export_render_target(world, rt, out_dir, f"{map_name}.png")
    png = f"{out_dir}/{map_name}.png"
    if not os.path.exists(png) or os.path.getsize(png) == 0:
        log(referee_name, map_name, "render target export failed")
        return None
    path = f"{folder}/{name}"
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    task = unreal.AssetImportTask()
    task.filename, task.destination_path, task.destination_name = png, folder, name
    task.automated, task.replace_existing, task.save = True, True, False
    TOOLS.import_asset_tasks([task])
    copy = EAL.load_asset(path)
    if isinstance(copy, unreal.Texture2D):
        if kind == "Normal":
            copy.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
            copy.set_editor_property("srgb", False)
        elif kind in ("Linear", "Gray"):
            copy.set_editor_property("srgb", False)
        if kind.startswith("Gray"):
            copy.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_GRAYSCALE)
        EAL.save_asset(path, only_if_is_dirty=False)
    log(referee_name, map_name, kind, compression, size, "->", path)
    return copy


def save_material(mid, folder, name, textures, owner=None, prefix="T_Referee"):
    """A MaterialInstanceConstant that reproduces mid: its parent, and every parameter it overrides. Synthesized
    textures are saved once each (textures caches them) as <prefix>_<owner>_<map> (owner: the referee by default)."""
    path = f"{folder}/{name}"
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    mic = TOOLS.create_asset(name, folder, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mic.set_editor_property("parent", mid.get_editor_property("parent"))
    for p in mid.get_editor_property("scalar_parameter_values"):
        MEL.set_material_instance_scalar_parameter_value(mic, p.parameter_info.name, p.parameter_value)
    for p in mid.get_editor_property("vector_parameter_values"):
        MEL.set_material_instance_vector_parameter_value(mic, p.parameter_info.name, p.parameter_value)
    for p in mid.get_editor_property("texture_parameter_values"):
        tex = p.parameter_value
        if tex and tex.get_path_name().startswith("/Engine/Transient"):
            key = tex.get_name()
            map_name = key.replace("T_Face_Editable_", "").rsplit("_", 1)[0]
            if map_name not in SAVED_MAPS:
                continue   # an animated delta: the parent's default
            if key not in textures:
                referee_name = owner or folder.rsplit("_", 1)[1]
                textures[key] = persistent_texture(tex, folder, f"{prefix}_{referee_name}_{map_name}", referee_name, map_name,
                                                   "RefereeTextures" if prefix == "T_Referee" else "FighterTextures")
            tex = textures[key]
            if not tex:
                continue
        MEL.set_material_instance_texture_parameter_value(mic, p.parameter_info.name, tex)
    MEL.update_material_instance(mic)
    EAL.save_asset(path, only_if_is_dirty=False)
    return mic


def referee(sub, name):
    character = EAL.load_asset(f"{OFFICIALS}/MH_Referee_{name}")
    if not sub.try_add_object_to_edit(character):
        log(name, "could not open for editing")
        return False
    actor = sub.spawn_meta_human_actor(character, True)
    folder = f"{OFFICIALS}/Materials/Referee_{name}"
    textures = {}
    ok = True
    for part, component in (("Body", actor.get_editor_property("body_component")), ("Head", actor.get_editor_property("face_component"))):
        mesh_path = f"{OFFICIALS}/Export/MH_Referee_{name}_{part}"
        mesh = EAL.load_asset(mesh_path)
        slots = mesh.get_editor_property("materials")
        names = [str(n) for n in component.get_material_slot_names()]
        made = 0
        for i, slot in enumerate(slots):
            slot_name = str(slot.get_editor_property("material_slot_name"))
            if slot_name not in names:
                log(name, part, slot_name, "not on the preview actor; kept")
                continue
            source = component.get_material(names.index(slot_name))
            if isinstance(source, unreal.MaterialInstanceDynamic):
                material = save_material(source, folder, f"MI_Referee_{name}_{slot_name.replace('_shader_shader', '')}", textures)
            else:
                material = source   # M_Hide and other plain materials: used as they are
            slot.set_editor_property("material_interface", material)
            slots[i] = slot
            made += 1
        mesh.set_editor_property("materials", slots)
        if not EAL.save_asset(mesh_path, only_if_is_dirty=False):
            log(name, part, "SAVE FAILED (check the mesh out in Perforce)")
            ok = False
        log(name, part, f"{made}/{len(slots)} slots", "textures", sorted(t.get_name() for t in textures.values() if t))
    actor.destroy_actor()
    sub.remove_object_to_edit(character)
    return ok


if __name__ == "__main__":
    try:
        sub = unreal.get_editor_subsystem(unreal.MetaHumanCharacterEditorSubsystem)
        results = {n: referee(sub, n) for n in NAMES}
        log("DONE", results)
    except Exception:
        log("ERROR\n" + traceback.format_exc())
    finally:
        LOG.close()
        if "quit" in sys.argv[1:]:
            unreal.SystemLibrary.quit_editor()
