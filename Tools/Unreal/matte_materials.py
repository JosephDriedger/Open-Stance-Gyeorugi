"""Matte the cloth and lash materials an FBX import makes.

The FBX import drops roughness and specular, so every material it creates comes out with the engine's default shine:
the dobok and belt read as satin under the arena lights, and the lower lash cards as a pale band under the eye. Call
matte_folder(folder) after importing a fighter; it sets constant specular and roughness on the materials whose names
match, and leaves a material it has already set alone (re-running adds no nodes).
"""
import unreal

EAL = unreal.EditorAssetLibrary
# (words in the material name, specular, roughness)
RULES = (
    (("Eyelashes",), 0.0, 1.0),
    (("Dobok", "Collar"), 0.25, 0.92),   # cotton twill: a soft sheen at grazing angles, no highlight
    (("Belt",), 0.2, 0.88),              # woven cotton belt, a touch denser
)


def _rule(name):
    for words, spec, rough in RULES:
        if any(w in name for w in words):
            return spec, rough
    return None


def _constant_on(mat, prop):
    node = unreal.MaterialEditingLibrary.get_material_property_input_node(mat, prop)
    return node.get_editor_property("r") if isinstance(node, unreal.MaterialExpressionConstant) else None


def matte_folder(folder, log=print, recursive=False):
    MEL = unreal.MaterialEditingLibrary
    for path in EAL.list_assets(folder, recursive=recursive):
        name = path.rsplit("/", 1)[-1].split(".")[0]
        rule = _rule(name)
        if not rule:
            continue
        mat = EAL.load_asset(path)
        if not isinstance(mat, unreal.Material):
            continue
        spec, rough = rule
        changed = False
        for prop, value, y in ((unreal.MaterialProperty.MP_SPECULAR, spec, 300), (unreal.MaterialProperty.MP_ROUGHNESS, rough, 400)):
            current = _constant_on(mat, prop)
            if current is not None and abs(current - value) < 1e-4:
                continue
            node = MEL.create_material_expression(mat, unreal.MaterialExpressionConstant, -300, y)
            node.set_editor_property("r", value)
            MEL.connect_material_property(node, "", prop)
            changed = True
        # Cloth is a sheet with two sides: where a simulated fold turns the dobok or belt over, its back is drawn (culled,
        # the fold read as a hole).
        if any(w in name for w in ("Dobok", "Collar", "Belt")) and not mat.get_editor_property("two_sided"):
            mat.set_editor_property("two_sided", True)
            changed = True
        if changed:
            MEL.recompile_material(mat)
            EAL.save_loaded_asset(mat)
            log("matte", name, "specular", spec, "roughness", rough)
