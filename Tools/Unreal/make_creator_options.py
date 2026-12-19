"""Gather what the Fighter Creator offers from the MetaHuman fighters already built, for the game to mix at runtime.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/make_creator_options.py quit"

A created fighter (GDD 5.4, Docs/Character_Customization.md) is made from the premade MetaHuman fighters' parts: the
body and face of one of its build's three fighters (Pieces/<Key>/SK_Fighter_<Key>_Body), the skin of any fighter (all
MetaHuman heads share one UV layout, so a head's skin textures fit every head), one of the hairstyles in HAIR (a MetaHuman
groom riding the head bone, as make_fighter_grooms.py fits them) and natural hair and eye colours set on the materials.
MetaHuman faces cannot be blended in the game (that needs MetaHuman Creator), so the faces are the ones built.

This writes to Config/DefaultGame.ini:
  [OpenStance.CreatorHairFits] <Key>_<Space>=x y z qx qy qz qw sx sy sz
      a groom authored on the Legacy or the Creator head (make_fighter_grooms.AUTHORED) fitted onto the fighter's head,
      relative to its head bone at the bind pose: every hairstyle on every face.
  [OpenStance.CreatorHair] +Style=<Name>|<groom path>|<Space>, in the creator's order
and exports each fighter's head skin colour texture to Saved/Creator/Skin/<Key>.tga, from which
Tools/Unreal/creator_skin_swatches.py takes the swatch the creator shows. Log: Saved/Logs/make_creator_options.txt.
The hairstyles' folders are cooked (DefaultGame.ini DirectoriesToAlwaysCook) so the packaged game can load any of them.
"""
import json
import os
import re
import sys
import traceback

os.environ["OS_GROOMS_LIBRARY"] = "1"
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import unreal  # noqa: E402
import make_fighter_grooms as G  # noqa: E402

REPO = G.REPO
QUIT = "quit" in sys.argv[1:]
LOOKS = json.load(open(f"{REPO}/Tools/Unreal/fighter_metahuman_looks.json", encoding="utf-8"))
SKIN_OUT = f"{REPO}/Saved/Creator/Skin"
LOG = open(f"{REPO}/Saved/Logs/make_creator_options.txt", "w", encoding="utf-8")
# The creator's hairstyles: all short or tied back, as fighters wear their hair under a helmet (the premade fighters' own).
HAIR = [
    ("Brush Cut", "Hair_S_BrushCut"), ("Clean", "Hair_S_Clean"), ("Casual", "Hair_S_Casual"), ("Messy", "Hair_S_Messy"),
    ("Side-Swept", "Hair_S_SideSweptFringe"), ("Afro Fade", "Hair_S_AfroFade"), ("Curly Fade", "Hair_S_CurlyFade"),
    ("Pixie", "Hair_S_Pixie"), ("Cornrows", "Hair_S_Cornrows"), ("Low Ponytail", "Hair_S_LowPonytail"),
    ("Pulled Back", "Hair_S_PulledBack"), ("Updo", "Hair_S_Updo"), ("Buns", "Hair_S_UpdoBuns"), ("Braided Updo", "Hair_S_UpdoBraids"),
]


def log(*parts):
    LOG.write(" ".join(str(p) for p in parts) + "\n")
    LOG.flush()


def write_section(text, head, lines):
    """Replace (or add) one ini section."""
    block = "\n".join([head] + lines) + "\n"
    # Only a header at the start of a line: a comment may name the section too (the cook list does).
    match = re.search(rf"^{re.escape(head)}[ \t]*$", text, re.M)
    if match:
        start = match.start()
        end = text.find("\n[", start + 1)
        return text[:start] + block + (text[end:] if end >= 0 else "")
    return text.rstrip("\n") + "\n\n" + block


def main():
    fits, styles = {}, []
    for name, groom_name in HAIR:
        path = f"{G.GROOMS}/Hair/{groom_name}/{groom_name}"
        groom = G.EAL.load_asset(path)
        if not groom:
            log("NO GROOM", path)
            continue
        space = G.groom_space(groom, "Hair")
        styles.append(f"+Style={name}|{path}.{groom_name}|{space}")
        log("style", name, space)
    os.makedirs(SKIN_OUT, exist_ok=True)
    for key in LOOKS["fighters"]:
        measured = f"{G.PIECES_SOURCE}/{key}/SK_Fighter_{key}_head.json"
        body_path = f"{G.PIECES_DEST}/{key}/SK_Fighter_{key}_Body"
        if not os.path.exists(measured) or not G.EAL.does_asset_exist(body_path):
            log(key, "NO MEASURED HEAD OR BODY")
            continue
        head = json.load(open(measured, encoding="utf-8"))
        body = G.EAL.load_asset(body_path)
        head_bind = G.bone_bind(body, "head")
        for space in G.AUTHORED:
            fits[f"{key}_{space}"] = G.fit(space, head, head_bind, "Hair")
        slots = [(m.get_editor_property("material_slot_name"), m.get_editor_property("material_interface")) for m in body.get_editor_property("materials")]
        log(key, "slots", [(str(n), mi.get_path_name() if mi else None) for n, mi in slots])
        texture = G.EAL.load_asset(f"/Game/Characters/Fighters/MetaHumans/Materials/{key}/T_Fighter_{key}_Basecolor")
        if texture:
            task = unreal.AssetExportTask()
            task.object = texture
            task.filename = f"{SKIN_OUT}/{key}.tga"
            task.automated = True
            task.replace_identical = True
            task.prompt = False
            log(key, "skin exported", unreal.Exporter.run_asset_export_task(task))
    path = f"{REPO}/Config/DefaultGame.ini"
    text = open(path, encoding="utf-8").read()
    text = write_section(text, "[OpenStance.CreatorHairFits]",
                         ["; Tools/Unreal/make_creator_options.py: a hairstyle authored on the Legacy or Creator groom head, fitted onto",
                          "; each fighter's head (relative to its head bone at the bind pose): <Key>_<Space>=x y z qx qy qz qw sx sy sz"]
                         + [f"{k}={v}" for k, v in sorted(fits.items())])
    text = write_section(text, "[OpenStance.CreatorHair]",
                         ["; Tools/Unreal/make_creator_options.py: the Fighter Creator's hairstyles, <Name>|<groom>|<authoring head>"] + styles)
    open(path, "w", encoding="utf-8", newline="\n").write(text)
    log("DONE", len(fits), "fits", len(styles), "styles")


try:
    main()
except Exception:
    log("ERROR\n" + traceback.format_exc())
finally:
    LOG.close()
    if QUIT:
        unreal.SystemLibrary.quit_editor()
