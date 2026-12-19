"""Mark the overhead shots from check_venues.py and build one contact sheet per venue for review.

    py Tools/Unreal/venue_check_sheets.py [L_ClubDojang ...]

Reads Saved/VenueChecks/results.json and the shots beside it. On each overhead shot: the painted octagon (cyan) and
12 m square (white) as the checks measured them, the start marks 1 m either side of the centre (green rings), the
centre the match used (red cross), the fighters where they started (blue Chung, red Hong), the referee's path
(yellow) and the game camera's track on the floor (magenta). Writes <Level>/<shot>_top_marked.png and sheet_<Level>.png.
"""
import json
import math
import os
import sys

from PIL import Image, ImageDraw, ImageFont

OUT = "D:/Open-Stance-Gyeorugi/Saved/VenueChecks"
APOTHEM, SQUARE_HALF, START_HALF = 400.0, 600.0, 100.0


def font(size):
    try:
        return ImageFont.truetype("arial.ttf", size)
    except OSError:
        return ImageFont.load_default()


def projector(view):
    w, ih = view.get("px") or view["w"], view.get("px") or view["img_h"]
    h, fov = view["h"], view["fov"]
    f = (w / 2) / math.tan(math.radians(fov) / 2)   # the capture's FOV is horizontal

    def proj(x, y, z=0.0):
        d = max(h - z, 1.0)
        return w / 2 + x * f / d, ih / 2 + y * f / d   # image right = +X, image down = +Y
    return proj


def mark(r, shot):
    src = f"{OUT}/{r['level']}/{shot}_top.png"
    if not os.path.exists(src) or "top_view" not in r:
        return None
    img = Image.open(src).convert("RGB")
    d = ImageDraw.Draw(img)
    P = projector(r["top_view"])
    rad = APOTHEM / math.cos(math.radians(22.5))
    octo = [P(rad * math.cos(math.radians(22.5 + 45 * k)), rad * math.sin(math.radians(22.5 + 45 * k))) for k in range(9)]
    d.line(octo, fill=(0, 230, 255), width=2)
    sq = [P(sx * SQUARE_HALF, sy * SQUARE_HALF) for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1), (-1, -1))]
    d.line(sq, fill=(255, 255, 255), width=2)
    for sx in (-1, 1):
        x, y = P(sx * START_HALF, 0)
        d.ellipse((x - 9, y - 9, x + 9, y + 9), outline=(40, 255, 40), width=3)
    o = r.get("origin") or r["origin_editor"]
    cx, cy, _ = r["centre"]
    x, y = P(o["x"] - cx, o["y"] - cy)
    d.line((x - 12, y - 12, x + 12, y + 12), fill=(255, 30, 30), width=4)
    d.line((x - 12, y + 12, x + 12, y - 12), fill=(255, 30, 30), width=4)
    samples = r.get("samples") or []
    ref = [P(*s["referee"]["pos"]) for s in samples if s.get("referee")]
    if len(ref) > 1:
        d.line(ref, fill=(255, 230, 0), width=2)
    cam = [P(*s["camera"]["pos"][:2]) for s in samples if s.get("camera")]   # its track on the floor, not its height
    if len(cam) > 1:
        d.line(cam, fill=(255, 0, 255), width=2)
    st = (r.get("start") or {}).get("fighters", [])
    for f, colour in zip(st, ((40, 110, 255), (255, 40, 40))):
        x, y = P(*f["pos"], 0) if "pos" in f else P(*f["pelvis"], 100)
        d.ellipse((x - 8, y - 8, x + 8, y + 8), fill=colour, outline=(0, 0, 0))
    d.rectangle((0, 0, 560, 74), fill=(0, 0, 0))
    d.text((8, 4), "cyan octagon, white 12 m square (as measured)   green: start marks", fill=(255, 255, 255), font=font(16))
    d.text((8, 26), "red X: centre the match used   dots: fighters at the start", fill=(255, 255, 255), font=font(16))
    d.text((8, 48), "yellow: referee path   magenta: game camera (floor track)", fill=(255, 255, 255), font=font(16))
    dst = f"{OUT}/{r['level']}/{shot}_top_marked.png"
    img.save(dst)
    return dst


def sheet(r):
    folder = f"{OUT}/{r['level']}"
    marked = mark(r, "start")
    for shot in r.get("shots", []):
        if shot != "start":
            mark(r, shot)
    game = [s for s in r.get("shots", []) if os.path.exists(f"{folder}/{s}_game.png")]
    cols, tw, th = 3, 640, 360
    rows = math.ceil(len(game) / cols)
    top_size = 720
    W = max(cols * tw, top_size + 2 * tw)
    canvas = Image.new("RGB", (W, top_size + rows * (th + 28) + 40), (18, 18, 18))
    d = ImageDraw.Draw(canvas)
    d.text((8, 8), r["level"], fill=(255, 255, 255), font=font(22))
    if marked:
        canvas.paste(Image.open(marked).resize((top_size - 40, top_size - 40)), (0, 40))
    for i, s in enumerate(game):
        im = Image.open(f"{folder}/{s}_game.png").convert("RGB").resize((tw, th))
        x, y = (i % cols) * tw, top_size + (i // cols) * (th + 28)
        canvas.paste(im, (x, y + 24))
        d.text((x + 6, y + 2), f"game camera {s}", fill=(220, 220, 220), font=font(18))
    dst = f"{OUT}/sheet_{r['level']}.png"
    canvas.save(dst)
    return dst


if __name__ == "__main__":
    results = json.load(open(f"{OUT}/results.json", encoding="utf-8"))
    want = sys.argv[1:]
    for r in results:
        if not want or r["level"] in want:
            print(sheet(r))
