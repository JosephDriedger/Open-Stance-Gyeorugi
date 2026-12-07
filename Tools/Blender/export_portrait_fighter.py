"""Export a menu portrait fighter (prepare_portrait_fighter.py, then build_traditional_dobok.py --upto=belt) for Unreal.

    blender.exe -b <Portrait/<Kind>_<Sex>/Candidate.blend> -P export_portrait_fighter.py -- <out.fbx> [SkinTone=N ...]

Body, head, hair, eyebrows and the dobok with its belt; no sparring gear and no animation. The belt tails' Solidify is
baked into the mesh first (single-sided strips are back-face culled in Unreal, see add_belt_chain_layer.py). The
armature is exported as `root` for import onto the production fighter skeleton, which the placeholder clips use. With
look arguments (a premade fighter from portrait_roster.json) the rig selectors are set first and the chosen skin tone
and hair colour are baked into what the export carries.
"""
import math
import sys
from pathlib import Path

import bpy

sys.path.insert(0, str(Path(__file__).parent))
import rebuild_updated_characters as build

args = sys.argv[sys.argv.index('--') + 1:]
out = Path(args[0])
out.parent.mkdir(parents=True, exist_ok=True)
# Optional look for one premade fighter (portrait_roster.json): SkinTone=, HairStyle=, HairColor=, EyeColor=, EyebrowStyle=, HeadStyle=
LOOK = {a.split('=')[0]: int(a.split('=')[1]) for a in args[1:] if '=' in a and not a.startswith('--')}
# --gear: the match fighter (FinalRefinement/Match, build_match_fighters.sh) wears its sparring gear, coloured for the side
# MatchSide= gives (0 Chung blue, 1 Hong red); without it the menu portrait is in uniform only.
GEAR = '--gear' in args
rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE' and o.name.startswith('RIG_Body_'))
for key in ('Wear_Helmet', 'Wear_Protector', 'Wear_Gloves', 'Wear_FootGuards'):
    rig[key] = GEAR
rig['BlenderCloth'] = False
for key, value in LOOK.items():
    rig[key] = value
build.refresh(rig)
bpy.context.view_layer.update()


def srgb_to_linear(c):
    return c / 12.92 if c <= .04045 else ((c + .055) / 1.055) ** 2.4


# Hair and eyebrow colour is a driven multiply node in front of the shader, which the export's simple materials do not
# carry (they take the shader's own colour): bake the chosen colour into the shader.
for mat in bpy.data.materials:
    name = mat.name.lower()
    if not mat.use_nodes or not ('hair' in name or 'brow' in name):
        continue
    nodes, links = mat.node_tree.nodes, mat.node_tree.links
    bsdf = next((n for n in nodes if n.type == 'BSDF_PRINCIPLED'), None)
    if bsdf is None or not bsdf.inputs['Base Color'].is_linked:
        continue
    tint = bsdf.inputs['Base Color'].links[0].from_node
    if tint.type not in ('MIX_RGB', 'MIX') or tint.inputs[1].is_linked:
        continue
    base, factor = tint.inputs[1].default_value, tint.inputs[2].default_value
    links.remove(bsdf.inputs['Base Color'].links[0])
    bsdf.inputs['Base Color'].default_value = (base[0] * factor[0], base[1] * factor[1], base[2] * factor[2], 1.0)

# Skin tone: the export uses the suite's baked skin textures. Each is tinted so its median skin colour becomes the tone's
# albedo (per linear channel), keeping the texture's own detail, and the export points at the tinted copies. The albedos
# are real skin (light to deep), spanning the game's own presets (OpenStanceMenuContent::GetSkinPresets: F1D3B8, D9A97F,
# B9825A, 8A5A3A, 5A3A26 are tones 0, 2, 4, 6, 8). (The rig's chart, build_character_suite.palette, runs from near white,
# and multiplying by it over its tone-5 entry blew light tones out to white in the game.)
SKIN_ALBEDO = ['F1D3B8', 'E8C3A2', 'D9A97F', 'CB9670', 'B9825A', 'A26F4B', '8A5A3A', '72492F', '5A3A26', '452B1C']
LASH_DARKEN = .45          # the lashes' colour, times this
# Natural iris colours (build_character_suite.palette): dark brown, brown, amber, hazel, green, blue, grey
EYE_CHART = ['25180F', '573620', '9B6B25', '787038', '426344', '426B85', '7B8588']
tone = LOOK.get('SkinTone', 5)
eyes = LOOK.get('EyeColor')  # any roster fighter: the eye texture is rebuilt (the baked one has near-black irises)
if True:
    import shutil
    import numpy as np

    def linear_rgb(hex_colour):
        return np.array([srgb_to_linear(int(hex_colour[i:i + 2], 16) / 255) for i in (0, 2, 4)])

    def to_linear(rgb):
        return np.where(rgb <= .04045, rgb / 12.92, ((rgb + .055) / 1.055) ** 2.4)

    def to_srgb(linear):
        linear = np.clip(linear, 0, 1)
        return np.where(linear <= .0031308, linear * 12.92, 1.055 * linear ** (1 / 2.4) - .055)

    def eye_texture(target):
        # M_Eye: the sclera image, with the iris image (scaled 4.7619 about the centre, clipped) times the eye colour
        # inside a circle of radius 0.1008-0.1092 UV round the centre; mixed in linear light, as the shader does.
        sclera_image, iris_image = bpy.data.images['T_TF_Eye_Sclera'], bpy.data.images['T_TF_Eye_Iris']
        w, h = sclera_image.size
        sclera = to_linear(np.array(sclera_image.pixels[:], dtype=np.float32).reshape(h, w, 4)[:, :, :3])
        iw, ih = iris_image.size
        iris = to_linear(np.array(iris_image.pixels[:], dtype=np.float32).reshape(ih, iw, 4)[:, :, :3])
        v, u = np.mgrid[0:h, 0:w]
        u, v = (u + .5) / w - .5, (v + .5) / h - .5
        r = np.hypot(u, v)
        fac = np.clip((r - .1092) / (.1008 - .1092), 0, 1)[:, :, None]
        iu, iv = u * 4.7619 + .5, v * 4.7619 + .5
        inside = (iu >= 0) & (iu < 1) & (iv >= 0) & (iv < 1)
        sample = iris[np.clip((iv * ih).astype(int), 0, ih - 1), np.clip((iu * iw).astype(int), 0, iw - 1)]
        sample = np.where(inside[:, :, None], sample, 0)
        # The suite's iris image is nearly black, so the shader's multiply leaves every chart colour reading as black
        # at portrait size. Use it as detail instead: scaled so the iris ring's typical brightness (70th percentile,
        # pupil excluded) comes out at the chart colour, keeping the pupil and the fibre pattern.
        luminance = sample @ np.array([.2126, .7152, .0722])
        ring = (r > .045) & (r < .1)
        reference = max(float(np.percentile(luminance[ring], 70)), 1e-4)
        sample = np.clip(luminance / reference, 0, 1.6)[:, :, None] * linear_rgb(EYE_CHART[eyes])
        out_rgb = to_srgb(sclera * (1 - fac) + sample * fac)
        image = bpy.data.images.new('EyeExport', w, h, alpha=True)
        image.pixels = np.concatenate([out_rgb, np.ones((h, w, 1), dtype=np.float32)], axis=2).ravel()
        image.filepath_raw = str(target)
        image.file_format = 'PNG'
        image.save()
        bpy.data.images.remove(image)

    def clean_upper_lids(linear, w, h):
        """The upper eyelids as clean skin. The scan's texture there is pale with the crease's shadows baked in, hidden
        in the fold while the eye is open; a blink (add_blink_shapes.py) stretches that lid down over the eye. Inside the
        lids' UV area (the faces the Blink_l/_r keys move) the colour becomes the surrounding skin's (a blur that leaves
        the lids out), keeping only the fine grain of the original; the edge is feathered."""
        head = bpy.data.objects.get('Head')
        keys = head.data.shape_keys.key_blocks if head and head.data.shape_keys else None
        uv = head.data.uv_layers.get('DiffuseUV') if head else None
        if not keys or not uv or 'Blink_l' not in keys:
            return linear
        basis = keys[0]
        moved = set()
        for name in ('Blink_l', 'Blink_r'):
            kb = keys.get(name)
            if kb:
                moved.update(i for i, (a, b) in enumerate(zip(kb.data, basis.data)) if (a.co - b.co).length > 0.05)
        rim = head.vertex_groups.get('BlinkRim')
        if rim is not None:
            moved.update(v.index for v in head.data.vertices if any(g.group == rim.index for g in v.groups))
        lash = {i for i, m in enumerate(head.data.materials) if m and 'lash' in m.name.lower()}
        eye = {i for i, m in enumerate(head.data.materials) if m and m.name.startswith('M_Eye')}
        mask = np.zeros((h, w), dtype=np.float32)
        tile = (math.floor(min(d.uv.x for d in uv.data)), math.floor(min(d.uv.y for d in uv.data)))
        for p in head.data.polygons:
            if p.material_index in lash or p.material_index in eye or not any(v in moved for v in p.vertices):
                continue
            pts = np.array([((uv.data[li].uv.x - tile[0]) * w, (uv.data[li].uv.y - tile[1]) * h) for li in p.loop_indices])
            x0, y0 = np.floor(pts.min(0)).astype(int)
            x1, y1 = np.ceil(pts.max(0)).astype(int)
            x0, y0, x1, y1 = max(x0, 0), max(y0, 0), min(x1, w - 1), min(y1, h - 1)
            if x1 < x0 or y1 < y0:
                continue
            yy, xx = np.mgrid[y0:y1 + 1, x0:x1 + 1]
            px, py = xx + .5, yy + .5
            inside = np.zeros_like(px, dtype=bool)
            for k in range(1, len(pts) - 1):        # the polygon as a fan of triangles
                a, b, c = pts[0], pts[k], pts[k + 1]
                d = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1])
                if abs(d) < 1e-9:
                    continue
                l1 = ((b[1] - c[1]) * (px - c[0]) + (c[0] - b[0]) * (py - c[1])) / d
                l2 = ((c[1] - a[1]) * (px - c[0]) + (a[0] - c[0]) * (py - c[1])) / d
                inside |= (l1 >= -.02) & (l2 >= -.02) & (1 - l1 - l2 >= -.02)
            mask[y0:y1 + 1, x0:x1 + 1] = np.maximum(mask[y0:y1 + 1, x0:x1 + 1], inside.astype(np.float32))
        if mask.sum() == 0:
            return linear

        def box(a, r):
            """Box blur of a (h, w[, c]) array with radius r, by summed-area table."""
            pad = np.pad(a, ((r + 1, r), (r + 1, r)) + ((0, 0),) * (a.ndim - 2), mode='edge')
            s = pad.cumsum(0).cumsum(1)
            return (s[2 * r + 1:, 2 * r + 1:] - s[:-2 * r - 1, 2 * r + 1:] - s[2 * r + 1:, :-2 * r - 1] + s[:-2 * r - 1, :-2 * r - 1]) / (2 * r + 1) ** 2

        img = linear.reshape(h, w, 3)
        grow = np.clip(box(mask, 6) * 4, 0, 1)                  # the lids grown a little, then feathered
        keep = 1.0 - np.clip(box(mask, 3) * 2, 0, 1)
        r = 40
        num = box(img * keep[:, :, None], r)
        den = box(keep, r)[:, :, None]
        surround = num / np.maximum(den, 1e-4)                   # the skin around the lids
        grain = img - box(img, 3)                                # fine detail only
        clean = surround + np.clip(grain, -.03, .03)
        fe = box(box(grow, 8), 8)[:, :, None]
        out = img * (1 - fe) + clean * fe
        return np.clip(out, 0, 1).reshape(-1, 3)

    def skin_gain(rgb_linear):
        """Per channel: the tone's albedo over the texture's median skin colour (pixels that are not background)."""
        lum = rgb_linear @ np.array([.2126, .7152, .0722])
        skin = rgb_linear[lum > .02]
        median = np.median(skin, axis=0) if len(skin) else np.full(3, .5)
        return linear_rgb(SKIN_ALBEDO[tone]) / np.maximum(median, 1e-4)

    def fill_unpainted(linear, w, h):
        """The suite's body texture is painted only where the uniform left skin showing (hands, feet, neck); the rest is
        black. The bare body (--pieces) shows all of it: the unpainted texels take the fighter's median skin colour (the
        tone's albedo after skin_gain), and the painted islands lose their dark anti-aliased rims and are feathered into it
        over a few texels, so no seam or dark band shows where an island ends."""
        def box(a, r):
            pad = np.pad(a, ((r + 1, r), (r + 1, r)) + ((0, 0),) * (a.ndim - 2), mode='edge')
            s = pad.cumsum(0).cumsum(1)
            return (s[2 * r + 1:, 2 * r + 1:] - s[:-2 * r - 1, 2 * r + 1:] - s[2 * r + 1:, :-2 * r - 1] + s[:-2 * r - 1, :-2 * r - 1]) / (2 * r + 1) ** 2
        img = linear.reshape(h, w, 3)
        lum = img @ np.array([.2126, .7152, .0722])
        skin = lum > .02
        median = np.median(img[skin], axis=0) if skin.any() else np.full(3, .5)
        painted = lum > .6 * float(median @ np.array([.2126, .7152, .0722]))
        core = box(painted.astype(np.float32), 3) > .999           # the island shrunk by its rim
        weight = np.clip(box(core.astype(np.float32), 4) * 2.0, 0, 1) * core   # feathered inside the island
        weight = box(weight, 2)
        out = img * weight[:, :, None] + median * (1 - weight[:, :, None])
        print('SKIN FILLED', round(float(1 - painted.mean()), 3), 'of the body texture', flush=True)
        return out.reshape(-1, 3)

    textures = out.parent / 'ExportTextures'
    (textures / 'Textures').mkdir(parents=True, exist_ok=True)
    for png in (build.OUT / 'Textures').glob('*.png'):
        target = textures / 'Textures' / png.name
        if png.stem == 'M_Eye' and eyes is not None:
            eye_texture(target)
        elif png.stem.startswith('M_Skin'):
            image = bpy.data.images.load(str(png))
            pixels = np.array(image.pixels[:], dtype=np.float32).reshape(-1, 4)
            rgb = pixels[:, :3]
            linear = np.where(rgb <= .04045, rgb / 12.92, ((rgb + .055) / 1.055) ** 2.4)
            if png.stem == 'M_Skin_Head':
                linear = clean_upper_lids(linear, image.size[0], image.size[1])
            linear = linear * skin_gain(linear)
            if png.stem == 'M_Skin_Body' and '--pieces' in args:
                linear = fill_unpainted(linear, image.size[0], image.size[1])
            linear = np.clip(linear, 0, 1)
            pixels[:, :3] = np.where(linear <= .0031308, linear * 12.92, 1.055 * linear ** (1 / 2.4) - .055)
            image.pixels = pixels.ravel()
            image.filepath_raw = str(target)
            image.file_format = 'PNG'
            image.save()
            bpy.data.images.remove(image)
        elif png.stem == 'M_Eyelashes':
            # Near black-brown: the lower lashes' cards face up into the light and read grey otherwise.
            image = bpy.data.images.load(str(png))
            pixels = np.array(image.pixels[:], dtype=np.float32).reshape(-1, 4)
            pixels[:, :3] *= LASH_DARKEN
            image.pixels = pixels.ravel()
            image.filepath_raw = str(target)
            image.file_format = 'PNG'
            image.save()
            bpy.data.images.remove(image)
        else:
            shutil.copyfile(png, target)
    build.OUT = textures
# Matte lashes: no highlight on cards that face the light (the export copies each material's roughness and specular).
for mat in bpy.data.materials:
    if 'lash' in mat.name.lower() and mat.use_nodes:
        for node in mat.node_tree.nodes:
            if node.type == 'BSDF_PRINCIPLED':
                node.inputs['Roughness'].default_value = 1.0
                node.inputs['Specular IOR Level'].default_value = 0.0
pose_position = rig.data.pose_position
rig.data.pose_position = 'REST'
for name in ('Belt_Tail_Left', 'Belt_Tail_Right'):
    tail = bpy.data.objects.get(name)
    solidify = next((m for m in tail.modifiers if m.type == 'SOLIDIFY'), None) if tail else None
    if solidify is not None:
        with bpy.context.temp_override(object=tail, active_object=tail):
            bpy.ops.object.modifier_apply(modifier=solidify.name)
# The jacket is one garment: its lower part (built as Jacket_Skirt so the game can simulate it as cloth) joins the
# jacket body here, where nothing simulates it.
jacket, skirt = bpy.data.objects.get('Jacket'), bpy.data.objects.get('Jacket_Skirt')
if jacket and skirt:
    for o in bpy.context.view_layer.objects:
        o.select_set(o in (jacket, skirt))
    bpy.context.view_layer.objects.active = jacket
    with bpy.context.temp_override(active_object=jacket, selected_editable_objects=[jacket, skirt]):
        bpy.ops.object.join()
# The belt tails hang from the knot: skinned partly to the thighs they swung out sideways in the stance. With no chain
# physics here, they follow the pelvis alone.
for name in ('Belt_Tail_Left', 'Belt_Tail_Right'):
    tail = bpy.data.objects.get(name)
    if tail is None:
        continue
    tail.vertex_groups.clear()
    group = tail.vertex_groups.new(name='pelvis')
    group.add([v.index for v in tail.data.vertices], 1.0, 'REPLACE')
rig.data.pose_position = pose_position
rig.name = 'root'
# --split: the match fighter as separate assets on the same skeleton, which the game puts together (the gear follows
# the body's pose): Body (body, head, hair, eyebrows and the dobok with its belt) and each piece of sparring gear. <out>
# then holds {part}, e.g. .../SK_Match_<Key>_{part}.fbx; --parts=Body,Protector,... picks which (default all of them).
PARTS = ('Body', 'Protector', 'Helmet', 'Gloves', 'FootGuards')


def part_of(o):
    n = o.name
    if any(n.startswith(p + '__') for p in build.PROTECTORS):
        return 'Protector'
    if any(n.startswith(h + '__') for h in build.HELMETS):
        return 'Helmet'
    if n.startswith('Gloves'):
        return 'Gloves'
    if n.startswith('FootGuards'):
        return 'FootGuards'
    return 'Body'


# --pieces: the match fighter as one asset per piece, each built in its own layer and worn over the ones under it: the
# bare Body (body, head, hair, eyebrows; nothing hidden), the Trousers, the Jacket (with its skirt and collar band), the
# Belt and each piece of gear. Every face is kept: no coverage masks, no faces removed; in the game the garments and the
# protector are cloth that collides with the body under them (Tools/Unreal/setup_fighter_pieces.py).
PIECES = ('Body', 'Trousers', 'Jacket', 'Belt', 'Protector', 'Helmet', 'Gloves', 'FootGuards')


def piece_of(o):
    n = o.name
    if n == 'Pants' or n.startswith('Pants_'):
        return 'Trousers'
    if n == 'Jacket' or n.startswith('Jacket_'):
        return 'Jacket'
    if n.startswith('Belt'):
        return 'Belt'
    return part_of(o)


if '--pieces' in args:
    # Removed, not switched off: the coverage masks' show_render is driven by the rig's Wear_* switches, and the drivers
    # turned them back on during export (the bare body came out with only its head, hands and feet). The .blend is not saved.
    for o in bpy.data.objects:
        for m in [m for m in o.modifiers if m.type == 'MASK']:
            if o.animation_data:
                for d in [d for d in o.animation_data.drivers if d.data_path.startswith(f'modifiers["{m.name}"]')]:
                    o.animation_data.drivers.remove(d)
            print('MASK REMOVED', o.name, m.name, flush=True)
            o.modifiers.remove(m)
    bpy.context.view_layer.update()
    wanted = next((a.split('=', 1)[1].split(',') for a in args if a.startswith('--parts=')), PIECES)
    # The bare body was cut along the garments' coverage lines (for the masks): ~800 vertices sit on a twin at the same
    # place, each side of the cut with its own normals, and the cut showed as a dark line across the chest. Welded, with
    # each welded vertex's normal the average of its corners', the skin shades as one surface.
    import bmesh
    body = bpy.data.objects.get('Body')
    if body is not None and body.type == 'MESH' and 'Body' in wanted:
        me = body.data
        bm = bmesh.new()
        bm.from_mesh(me)
        before = len(bm.verts)
        bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.0002)
        welded = before - len(bm.verts)
        bm.to_mesh(me)
        bm.free()
        if welded:
            normals = [v.normal.copy() for v in me.vertices]
            if me.has_custom_normals:
                sums = [n * 0.0 for n in normals]
                for loop in me.loops:
                    sums[loop.vertex_index] += loop.normal
                normals = [s.normalized() if s.length > 1e-8 else n for s, n in zip(sums, normals)]
            me.normals_split_custom_set_from_vertices(normals)
        print('BODY WELDED', welded, 'vertices', flush=True)
    # The pieces that become cloth in Unreal (setup_fighter_pieces.py): its cloth builder refuses a section with a
    # near-zero-area triangle (the protector's shoulder straps had slivers: rings 0.08 mm apart and collinear triangles
    # of thin quads). An object with such triangles is triangulated (as the FBX would be) and the shortest edge of each
    # triangle under 0.02 mm^2 collapsed, until none is left; nothing visible changes.
    import bmesh
    def slivers(bm):
        return [f for f in bm.faces if f.calc_area() < 2e-8]
    for o in bpy.data.objects:
        if o.type != 'MESH' or piece_of(o) not in ('Trousers', 'Jacket', 'Belt', 'Protector') or piece_of(o) not in wanted:
            continue
        bm = bmesh.new()
        bm.from_mesh(o.data)
        before = len(bm.faces)
        bmesh.ops.triangulate(bm, faces=bm.faces, quad_method='BEAUTY', ngon_method='BEAUTY')
        if not slivers(bm):
            bm.free()
            continue
        for _ in range(20):
            bad = slivers(bm)
            if not bad:
                break
            edges = {min(f.edges, key=lambda e: e.calc_length()) for f in bad}
            bmesh.ops.collapse(bm, edges=list(edges), uvs=True)
        left = len(slivers(bm))
        bm.to_mesh(o.data)
        print('SLIVERS REMOVED', o.name, before, '->', len(bm.faces), 'triangles, left', left, flush=True)
        bm.free()
    # The trousers and jacket get one level of simple subdivision (shape unchanged, seams stay closed, weights
    # interpolated): as cloth at the portrait resolution (~3,600 jacket vertices) every fold in the armpit of a raised
    # arm came out as a few jagged facets. The belt and protector keep theirs.
    for o in bpy.data.objects:
        if o.type == 'MESH' and piece_of(o) in ('Trousers', 'Jacket') and piece_of(o) in wanted and not o.hide_render:
            sub = o.modifiers.new('PieceSubdivision', 'SUBSURF')
            sub.subdivision_type = 'SIMPLE'
            sub.levels = sub.render_levels = 1
            while o.modifiers.find(sub.name) > 0:
                o.modifiers.move(o.modifiers.find(sub.name), 0)
            if o.get('PreserveExportShapeKeys'):
                del o['PreserveExportShapeKeys']
    bpy.context.view_layer.update()
    every = build.meshes
    for part in wanted:
        build.meshes = lambda part=part: [o for o in every() if piece_of(o) == part]
        path = Path(str(out).replace('{part}', part))
        path.parent.mkdir(parents=True, exist_ok=True)
        build.export(rig, path, False)
        print('PIECE EXPORTED', part, path, [o.name for o in build.meshes() if not o.hide_render], flush=True)
    build.meshes = every
elif '--split' in args:
    wanted = next((a.split('=', 1)[1].split(',') for a in args if a.startswith('--parts=')), PARTS)
    every = build.meshes
    for part in wanted:
        build.meshes = lambda part=part: [o for o in every() if part_of(o) == part]
        path = Path(str(out).replace('{part}', part))
        path.parent.mkdir(parents=True, exist_ok=True)
        build.export(rig, path, False)
        print('PART EXPORTED', part, path, [o.name for o in build.meshes() if not o.hide_render], flush=True)
    build.meshes = every
else:
    build.export(rig, out, False)
    print('PORTRAIT EXPORTED', out, [o.name for o in build.meshes() if not o.hide_render], flush=True)
