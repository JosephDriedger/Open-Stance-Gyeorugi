"""Draw the flags that are pure geometry from their official specifications, for the menu (Fighter Select).

    py -3 Tools/Environment/draw_flags.py [CODE ...]

Writes Resources/UI/Flags/<CODE>.png at 320 px wide like the downloaded ones (Tools/Unreal/import_flags.py imports them).
Only flags with no emblem or coat of arms are drawn here, so the drawing is the flag itself:
  ITA  vertical green, white, red thirds (2:3)
  VIE  red field, a yellow five-pointed star centred, its points on a circle of radius 2/5 of the height (2:3)
  SEN  vertical green, yellow, red thirds, a green five-pointed star centred in the yellow band (2:3)
  IND  horizontal saffron, white, green thirds, a navy 24-spoke Ashoka Chakra in the white band, its diameter 3/4 of the
       band's height (2:3)
Colours are the flags' usual sRGB values. Flags with an emblem or coat of arms are not drawn: use a downloaded image.
Drawn at 4x and downsampled for clean edges.
"""
import math
import os
import sys

from PIL import Image, ImageDraw

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(REPO, "Resources", "UI", "Flags")
W, H = 320, 213
S = 4  # supersampling


def star(draw, cx, cy, r, fill):
    points = []
    for i in range(10):
        a = -math.pi / 2 + i * math.pi / 5
        rr = r if i % 2 == 0 else r * math.sin(math.radians(18)) / math.sin(math.radians(126))
        points.append((cx + rr * math.cos(a), cy + rr * math.sin(a)))
    draw.polygon(points, fill=fill)


def vertical(draw, w, h, colours):
    for i, c in enumerate(colours):
        draw.rectangle([i * w / 3, 0, (i + 1) * w / 3, h], fill=c)


def ita(draw, w, h):
    vertical(draw, w, h, ["#009246", "#FFFFFF", "#CE2B37"])


def vie(draw, w, h):
    draw.rectangle([0, 0, w, h], fill="#DA251D")
    star(draw, w / 2, h / 2, h * 2 / 5, "#FFFF00")


def sen(draw, w, h):
    vertical(draw, w, h, ["#00853F", "#FDEF42", "#E31B23"])
    star(draw, w / 2, h / 2, w / 3 * 0.4, "#00853F")


def ind(draw, w, h):
    for i, c in enumerate(["#FF9933", "#FFFFFF", "#138808"]):
        draw.rectangle([0, i * h / 3, w, (i + 1) * h / 3], fill=c)
    navy, cx, cy = "#000080", w / 2, h / 2
    r = h / 3 * 3 / 4 / 2
    rim = r * 0.09
    draw.ellipse([cx - r, cy - r, cx + r, cy + r], fill=navy)
    draw.ellipse([cx - r + rim, cy - r + rim, cx + r - rim, cy + r - rim], fill="#FFFFFF")
    hub = r * 0.18
    draw.ellipse([cx - hub, cy - hub, cx + hub, cy + hub], fill=navy)
    for i in range(24):
        a = i * 2 * math.pi / 24
        tip = (cx + (r - rim) * math.cos(a), cy + (r - rim) * math.sin(a))
        side = r * 0.045
        n = (-math.sin(a), math.cos(a))
        base = (cx + hub * 0.5 * math.cos(a), cy + hub * 0.5 * math.sin(a))
        mid = (cx + r * 0.45 * math.cos(a), cy + r * 0.45 * math.sin(a))
        draw.polygon([base, (mid[0] + n[0] * side, mid[1] + n[1] * side), tip,
                      (mid[0] - n[0] * side, mid[1] - n[1] * side)], fill=navy)


FLAGS = {"ITA": ita, "VIE": vie, "SEN": sen, "IND": ind}

for code in sys.argv[1:] or list(FLAGS):
    big = Image.new("RGB", (W * S, H * S))
    FLAGS[code](ImageDraw.Draw(big), W * S, H * S)
    path = os.path.join(OUT, f"{code}.png")
    big.resize((W, H), Image.LANCZOS).save(path)
    print("drew", path)
