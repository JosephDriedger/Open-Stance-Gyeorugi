"""Chaos cloth on the match fighters (one merged skeletal mesh per fighter; C++ helper: Source/OpenStanceEditorTools).

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/setup_match_cloth.py [Key_Side ...] quit"

import_match_fighters.py runs this on each fighter it imports (re-importing a mesh drops its cloth). Like
setup_cloth.py for the separate-garment fighters, each rule pins the garment where it is held and lets it move lower
down, with Max Distance fading in between; collisions come from the MetaHuman body physics asset. Heights come from
the fighter's own belt section, since every build's dobok sits the same way on it:
  belt (Belt_Black_Woven): the band stays on the waist; the knot and tails below it swing up to 10 cm.
  jacket skirt (in Dobok_White_Cotton, merged with the jacket and trousers): from just under the band down to the
      hem, HEM_BELOW_BELT_TOP under the belt top, within the waist's width, it sways up to 4 cm.
  trouser hems (same section): the lowest 30% of the legs flap up to 3 cm.
  Both dobok rules have a backstop: the cloth swings out from where the skinning puts it but never sinks behind it
  (cloth cannot collide with the trousers in the same merged mesh, so the skirt sagged into them and its hem read as torn).
Everything else (jacket body and sleeves, protector, helmet, gloves, foot guards) stays skinned.
"""
import sys
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
DEST = "/Game/Characters/Fighters/Match"
PHYS = "/MetaHumanCharacter/Body/IdentityTemplate/PHYS_Body"
EAL = unreal.EditorAssetLibrary
Cloth = unreal.OpenStanceClothLibrary
BAND_DEPTH = 4.5          # cm: the belt band (Resources/Models/FinalRefinement/Match/*: 4.4-4.8)
HEM_BELOW_BELT_TOP = 17.8  # cm: the jacket hem under the belt top (all builds 17.6-18.2)
BIG = 1.0e5


def rule(pin_z, free_z, max_cm, box_min=(-BIG, -BIG, -BIG), box_max=(BIG, BIG, BIG), backstop=False):
    r = unreal.OpenStanceClothRule()
    r.pin_z, r.free_z, r.max_distance = pin_z, free_z, max_cm
    r.backstop = backstop
    r.box_min, r.box_max = unreal.Vector(*box_min), unreal.Vector(*box_max)
    return r


def setup(mesh, log=print):
    """Puts the belt and dobok cloth on one match fighter mesh; returns True when both sections were set up."""
    phys = EAL.load_asset(PHYS)
    belt = Cloth.find_section_for_material_slot(mesh, "Belt_Black_Woven")
    dobok = Cloth.find_section_for_material_slot(mesh, "Dobok_White_Cotton")
    if belt < 0 or dobok < 0:
        log("cloth: sections not found", mesh.get_name(), belt, dobok)
        return False
    b = Cloth.get_section_bounds(mesh, belt)
    d = Cloth.get_section_bounds(mesh, dobok)
    belt_top, belt_low = b.max.z, b.min.z
    band_bottom = belt_top - BAND_DEPTH
    hem = belt_top - HEM_BELOW_BELT_TOP
    half_waist = (b.max.x - b.min.x) / 2 + 2.0
    centre_x = (b.max.x + b.min.x) / 2
    trousers_low = d.min.z
    flap_top = trousers_low + 0.30 * (belt_top - trousers_low)
    r1 = Cloth.setup_section_cloth_rules(mesh, belt, phys, [rule(band_bottom, belt_low, 10.0)])
    r2 = Cloth.setup_section_cloth_rules(mesh, dobok, phys, [
        rule(band_bottom - 1.0, hem, 4.0, (centre_x - half_waist, -BIG, hem - 1.0), (centre_x + half_waist, BIG, BIG), backstop=True),
        rule(flap_top, trousers_low, 3.0, (-BIG, -BIG, -BIG), (BIG, BIG, flap_top), backstop=True),
    ])
    log("cloth", mesh.get_name(), f"belt top {belt_top:.1f} band bottom {band_bottom:.1f} tails to {belt_low:.1f} hem {hem:.1f}"
        f" waist +-{half_waist:.1f} trousers {trousers_low:.1f}-{flap_top:.1f} | belt: {r1} | dobok: {r2}")
    return not str(r1).startswith("ERROR") and not str(r2).startswith("ERROR")


if __name__ == "__main__":
    out = open(f"{REPO}/Saved/Logs/setup_match_cloth.txt", "w", encoding="utf-8")
    log = lambda *a: (out.write(" ".join(str(x) for x in a) + "\n"), out.flush())
    try:
        only = [a for a in sys.argv[1:] if a != "quit"]
        for path in EAL.list_assets(DEST, recursive=True):
            name = path.rsplit("/", 1)[-1].split(".")[0]
            if not name.startswith("SK_Match_") or (only and name[len("SK_Match_"):] not in only):
                continue
            mesh = EAL.load_asset(path)
            if isinstance(mesh, unreal.SkeletalMesh) and setup(mesh, log):
                EAL.save_asset(path, only_if_is_dirty=False)
        log("DONE")
    except Exception:
        log("ERROR\n" + traceback.format_exc())
    finally:
        out.close()
        if "quit" in sys.argv[1:]:
            unreal.SystemLibrary.quit_editor()
