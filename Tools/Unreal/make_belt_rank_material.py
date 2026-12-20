"""Builds M_Belt_Rank: the dobok belt in a gup rank's colour (GDD 5.3), for the created Career fighter.

The belts the dobok pipeline imports (Belt_Black_Woven in each build's folder) are black and take no parameters. A fighter
below 1st dan wears its rank's belt instead: this material is the same cotton weave (the build's Cotton_Normal, with the
black belt's roughness and specular) in the colour OpenStanceCreatedFighter::ApplyRank sets on its BeltColour parameter.
Dan ranks keep the black belt.

Run headless, no window:
  UnrealEditor-Cmd.exe <project> -nullrhi -unattended -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/make_belt_rank_material.py"
The log goes to Saved/Logs/make_belt_rank_material.txt. The new asset needs a Perforce add (Content is under Perforce).
"""
import os
import traceback

import unreal

FOLDER = "/Game/Characters/Fighters/Pieces/Dobok"
NAME = "M_Belt_Rank"
NORMAL = FOLDER + "/Medium_Male/Cotton_Normal"
LOG = os.path.join(unreal.Paths.project_saved_dir(), "Logs", "make_belt_rank_material.txt")

lines = []


def log(text):
    lines.append(text)
    unreal.log(text)


def build():
    mel = unreal.MaterialEditingLibrary
    path = FOLDER + "/" + NAME
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        material = unreal.EditorAssetLibrary.load_asset(path)
        mel.delete_all_material_expressions(material)
        log("rebuilding " + path)
    else:
        tools = unreal.AssetToolsHelpers.get_asset_tools()
        material = tools.create_asset(NAME, FOLDER, unreal.Material, unreal.MaterialFactoryNew())
        log("created " + path)
    material.set_editor_property("two_sided", True)   # as the black belt: its tails show both faces

    colour = mel.create_material_expression(material, unreal.MaterialExpressionVectorParameter, -500, -100)
    colour.set_editor_property("parameter_name", "BeltColour")
    colour.set_editor_property("default_value", unreal.LinearColor(0.75, 0.74, 0.70, 1.0))
    mel.connect_material_property(colour, "", unreal.MaterialProperty.MP_BASE_COLOR)

    roughness = mel.create_material_expression(material, unreal.MaterialExpressionConstant, -500, 100)
    roughness.set_editor_property("r", 0.88)
    mel.connect_material_property(roughness, "", unreal.MaterialProperty.MP_ROUGHNESS)

    specular = mel.create_material_expression(material, unreal.MaterialExpressionConstant, -500, 200)
    specular.set_editor_property("r", 0.2)
    mel.connect_material_property(specular, "", unreal.MaterialProperty.MP_SPECULAR)

    weave = mel.create_material_expression(material, unreal.MaterialExpressionTextureSampleParameter2D, -500, 350)
    weave.set_editor_property("parameter_name", "WeaveNormal")
    weave.set_editor_property("texture", unreal.EditorAssetLibrary.load_asset(NORMAL))
    weave.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    mel.connect_material_property(weave, "RGB", unreal.MaterialProperty.MP_NORMAL)

    mel.recompile_material(material)
    saved = unreal.EditorAssetLibrary.save_asset(path, only_if_is_dirty=False)
    log("saved %s: %s" % (path, saved))
    log("vector parameters %s" % [str(n) for n in mel.get_vector_parameter_names(material)])


try:
    build()
except Exception:
    log(traceback.format_exc())
with open(LOG, "w") as out:
    out.write("\n".join(lines) + "\n")
unreal.SystemLibrary.quit_editor()
