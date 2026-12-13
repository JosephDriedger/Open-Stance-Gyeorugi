"""The Fighter Creator's skin swatches: each MetaHuman fighter's skin as one colour, lightest to darkest.

    py -3 Tools/Unreal/creator_skin_swatches.py

Reads the head skin textures make_creator_options.py exports (Saved/Creator/Skin/<Key>.tga) and takes the median of the
forehead and both cheeks (MetaHuman head UVs: the face in the middle of the square), so freckles and lips do not tint
it. Skins closer than MIN_DELTA_E (CIE76) to a lighter one already kept are left out, so the swatches read as distinct
tones; every swatch is a real skin from MetaHuman Creator's tone chart (Docs/Character_Customization.md: real skin tones
only). Writes Config/DefaultGame.ini [OpenStance.CreatorSkin] +Skin=<Key>|<RRGGBB>, lightest first.
"""
import glob
import os
import sys

from PIL import Image

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SKIN = os.path.join(REPO, "Saved", "Creator", "Skin")
INI = os.path.join(REPO, "Config", "DefaultGame.ini")
# forehead, left cheek, right cheek (fractions of the texture)
BOXES = [(0.42, 0.20, 0.58, 0.28), (0.24, 0.50, 0.34, 0.60), (0.66, 0.50, 0.76, 0.60)]
MIN_DELTA_E = 2.5


def lab(rgb):
    def lin(c):
        c /= 255.0
        return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4
    r, g, b = (lin(c) for c in rgb)
    x = (0.4124 * r + 0.3576 * g + 0.1805 * b) / 0.95047
    y = 0.2126 * r + 0.7152 * g + 0.0722 * b
    z = (0.0193 * r + 0.1192 * g + 0.9505 * b) / 1.08883
    f = lambda t: t ** (1 / 3) if t > 0.008856 else 7.787 * t + 16 / 116
    return 116 * f(y) - 16, 500 * (f(x) - f(y)), 200 * (f(y) - f(z))


def swatch(path):
    im = Image.open(path).convert("RGB")
    w, h = im.size
    px = []
    for x0, y0, x1, y1 in BOXES:
        px += list(im.crop((int(x0 * w), int(y0 * h), int(x1 * w), int(y1 * h))).get_flattened_data())
    return tuple(sorted(p[i] for p in px)[len(px) // 2] for i in range(3))


def main():
    skins = []
    for path in sorted(glob.glob(os.path.join(SKIN, "*.tga"))):
        rgb = swatch(path)
        skins.append((lab(rgb), os.path.splitext(os.path.basename(path))[0], rgb))
    skins.sort(key=lambda s: -s[0][0])
    kept = []
    for l, key, rgb in skins:
        if all(sum((a - b) ** 2 for a, b in zip(l, k[0])) ** 0.5 >= MIN_DELTA_E for k in kept):
            kept.append((l, key, rgb))
        else:
            print("close to a kept skin, left out:", key)
    lines = ["[OpenStance.CreatorSkin]",
             "; Tools/Unreal/creator_skin_swatches.py: the Fighter Creator's skins (a fighter's skin materials), lightest first,",
             "; with the swatch shown: <Key>|<RRGGBB>"]
    lines += [f"+Skin={key}|{r:02X}{g:02X}{b:02X}" for _, key, (r, g, b) in kept]
    text = open(INI, encoding="utf-8").read()
    head = lines[0]
    block = "\n".join(lines) + "\n"
    if head in text:
        start = text.index(head)
        end = text.find("\n[", start + 1)
        text = text[:start] + block + (text[end:] if end >= 0 else "")
    else:
        text = text.rstrip("\n") + "\n\n" + block
    open(INI, "w", encoding="utf-8", newline="\n").write(text)
    for l, key, rgb in kept:
        print(f"{key:18s} L={l[0]:5.1f} #{rgb[0]:02X}{rgb[1]:02X}{rgb[2]:02X}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
