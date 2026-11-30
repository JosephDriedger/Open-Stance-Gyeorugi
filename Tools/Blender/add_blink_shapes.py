"""Fighters: blinking eyelids, so the game can blink them (OpenStanceFighterAnimInstance: morph targets Blink_l/Blink_r).

    blender.exe -b <Portrait|Match/<Kind>_<Sex>/Candidate.blend> -P add_blink_shapes.py -- [--save]

The scanned upper eyelids are too irregular to bend closed: stretched over the eye, the crease came down in pleats and
torn flaps. So each eye of every head style (Head, Head_BroadJaw, Head_NarrowJaw) gets an eyelid of its own, as many
game characters have: a smooth skin cap (BlinkCap, in the head's skin material) on a sphere just outside the eyeball and
cornea. Open, it is gathered into a thin strip tucked under the upper lid's edge; Blink_<side> unrolls it down over the
eye to the lower lid's edge. Its colour comes from the nearest upper-lid skin (export_portrait_fighter.py cleans that
part of the texture of the crease's baked shadows) and its bone weights from the nearest skin. The upper lashes turn
down with it, each strand as a whole about the eye's left-right axis, so they keep their shape. The scanned lids do not
move.

The eye: from the head's M_Eye faces (the eyeball and the cornea), each side's centre and outer radius. The lid's edge:
the roots of the upper lashes; the lower lid's: the lower lashes' roots (or CLOSED below the centre line when there
are none). The head's mask modifiers are applied first (shape keys need a modifier-free mesh to export) and the head is
flagged PreserveExportShapeKeys, so the keys reach Unreal as morph targets. Run again, it replaces its own caps and keys.
"""
import json
import math
import sys

import bmesh
import bpy
from mathutils import Vector
from mathutils.kdtree import KDTree

SAVE = '--save' in sys.argv
CLOSED = math.radians(-24)   # the lower lid's edge when the lower lashes do not say (below the eye's centre line)
LID_GAP = .0026              # m: the cap's radius over the eye's outermost point (the cornea)
OVERLAP = math.radians(4)    # the closed cap reaches this far past the lower lid's edge, and starts this far above the upper's
RIM = .0035                  # m from an upper lash root: the lid's rim, painted as skin
TUCK = math.radians(10)      # open, the cap is folded into this band above the upper lid's edge, under the lid
TUCK_R = .0006               # m over the eyeball's surface: the folded cap's radius (under the lid's skin)
EMERGE = math.radians(5)     # below the upper lid's edge the cap rises to its full radius over this much
COLS, ROWS = 20, 10
HEADS = [o for o in bpy.data.objects if o.type == 'MESH' and (o.name == 'Head' or o.name.startswith('Head_'))]


def islands(bm, faces):
    verts = {v for f in faces for v in f.verts}
    seen, out = set(), []
    for v in verts:
        if v in seen:
            continue
        stack, comp = [v], []
        seen.add(v)
        while stack:
            x = stack.pop()
            comp.append(x)
            for e in x.link_edges:
                y = e.other_vert(x)
                if y in verts and y not in seen:
                    seen.add(y)
                    stack.append(y)
        out.append(comp)
    return out


def fit_sphere(points):
    """Least-squares sphere through points: (centre, radius)."""
    import numpy as np
    P = np.array([p[:] for p in points])
    A = np.c_[2 * P, np.ones(len(P))]
    f = (P * P).sum(1)
    sol = np.linalg.lstsq(A, f, rcond=None)[0]
    centre = sol[:3]
    return Vector(centre.tolist()), float(np.sqrt(sol[3] + centre.dot(centre)))


def smooth(t):
    t = max(0.0, min(1.0, t))
    return t * t * (3 - 2 * t)


def interp(table, x):
    """Linear interpolation in a list of (x, value) sorted by x, clamped at the ends."""
    if x <= table[0][0]:
        return table[0][1]
    for (x0, v0), (x1, v1) in zip(table, table[1:]):
        if x <= x1:
            return v0 + (v1 - v0) * (x - x0) / max(x1 - x0, 1e-9)
    return table[-1][1]


def smooth_curve(points, bins=12):
    """(x, elevation) points to a smooth curve: the median elevation in each of `bins` slices across, then blurred."""
    points = sorted(points)
    if not points:
        return []
    x0, x1 = points[0][0], points[-1][0]
    out = []
    for k in range(bins):
        a = x0 + (x1 - x0) * k / bins
        b = x0 + (x1 - x0) * (k + 1) / bins
        sl = sorted(e for x, e in points if a <= x <= b)
        if sl:
            out.append(((a + b) / 2, sl[len(sl) // 2]))
    blurred = []
    for i in range(len(out)):
        w = out[max(0, i - 1):i + 2]
        blurred.append((out[i][0], sum(e for _, e in w) / len(w)))
    return blurred


report = {}
for head in HEADS:
    me = head.data
    names = [m.name.split('.')[0] if m else '' for m in me.materials]
    if 'M_Eye' not in names:
        continue
    # Masks off the mesh for good (they hide skin under the collar/helmet; keys need a plain mesh).
    for m in [m for m in head.modifiers if m.type == 'MASK']:
        if head.animation_data:
            for d in list(head.animation_data.drivers):
                if d.data_path.startswith(f'modifiers["{m.name}"]'):
                    head.animation_data.drivers.remove(d)
        m.show_viewport = m.show_render = True
        with bpy.context.temp_override(object=head, active_object=head):
            bpy.ops.object.modifier_move_to_index(modifier=m.name, index=0)
            bpy.ops.object.modifier_apply(modifier=m.name)
    me = head.data
    # Mesh units per metre: the heads are in cm (Head under a 0.01 scale; the other styles share Head's space).
    U = 1.0 / bpy.data.objects['Head'].matrix_world.to_scale().x
    # Earlier runs: their keys and caps go.
    if me.shape_keys:
        for kb in [k for k in me.shape_keys.key_blocks if k.name.startswith('Blink_')]:
            head.shape_key_remove(kb)
        for kb in [k for k in me.shape_keys.key_blocks if k.name.startswith('Blink_')]:
            head.shape_key_remove(kb)
        if len(me.shape_keys.key_blocks) == 1:
            head.shape_key_clear()
    if me.shape_keys:
        raise RuntimeError(f'{head.name} has other shape keys; add_blink_shapes.py expects none')
    old = head.vertex_groups.get('BlinkCap')
    bm = bmesh.new()
    bm.from_mesh(me)
    deform = bm.verts.layers.deform.verify()
    if old is not None:
        bmesh.ops.delete(bm, geom=[v for v in bm.verts if old.index in v[deform]], context='VERTS')
        bm.verts.index_update()
    cap_group = old.index if old is not None else head.vertex_groups.new(name='BlinkCap').index
    bm.verts.ensure_lookup_table()
    bm.faces.ensure_lookup_table()

    eye_i = names.index('M_Eye')
    lash_i = names.index('M_Eyelashes') if 'M_Eyelashes' in names else -1
    skin_i = names.index('M_Skin_Head') if 'M_Skin_Head' in names else 0
    uv_layer = bm.loops.layers.uv.active
    eye_parts = islands(bm, [f for f in bm.faces if f.material_index == eye_i])
    lash_parts = islands(bm, [f for f in bm.faces if f.material_index == lash_i]) if lash_i >= 0 else []
    skin_faces = [f for f in bm.faces if f.material_index == skin_i]
    skin_verts = {v for f in skin_faces for v in f.verts}
    # Skin vertex -> a UV it carries, for the cap's colour.
    skin_uv = {}
    for f in skin_faces:
        for loop in f.loops:
            skin_uv.setdefault(loop.vert.index, loop[uv_layer].uv.copy())

    skin_weights = {v.index: dict(v[deform].items()) for v in skin_verts}
    # Each eye: centre (the larger island's, the eyeball) and the outermost radius of both islands (with the cornea).
    eyes = {}
    for comp in eye_parts:
        c = sum((v.co for v in comp), Vector()) / len(comp)
        side = 'l' if c.x > 0 else 'r'
        eyes.setdefault(side, []).append((len(comp), c, comp))
    per_side = {}
    caps = {}
    rim_ids = set()
    lash_moves = {}
    for side, parts in eyes.items():
        parts.sort(key=lambda t: -t[0])
        c, r_ball = fit_sphere([v.co for v in parts[0][2]])      # the eyeball (its mesh may be only the front)
        near = [comp for _, cc, comp in parts if (cc - c).length < r_ball]     # the eyeball and its cornea
        R = max((v.co - c).length for comp in near for v in comp) + LID_GAP * U

        def elev(p):
            d = p - c
            return math.atan2(d.z, max(-d.y, 1e-6))

        # The lashes on this eye, upper and lower, by where their roots sit.
        upper, lower = [], []
        for comp in lash_parts:
            root = min(comp, key=lambda v: (v.co - c).length)
            if abs(root.co.x - c.x) > R * 2.2 or (root.co - c).length > R * 2.0:
                continue
            (upper if elev(root.co) > 0 else lower).append((root, comp))
        top_edge = smooth_curve([(r.co.x - c.x, elev(r.co)) for r, _ in upper])
        low_edge = smooth_curve([(r.co.x - c.x, elev(r.co)) for r, _ in lower])
        if not top_edge:
            continue
        root_x = [r.co.x - c.x for r, _ in upper]
        x_min, x_max = min(root_x), max(root_x)
        pad = (x_max - x_min) * 0.06              # past the outermost lashes, into the corners
        x_min, x_max = x_min - pad, x_max + pad
        # The upper lid's rim (skin within RIM of a lash root): pale where it turns under, hidden behind the lashes while
        # the eye is open; export_portrait_fighter.py paints it as skin (vertex group BlinkRim), so the closed lid reads
        # as one surface.
        for v in skin_verts:
            if any((v.co - r.co).length < RIM * U for r, _ in upper):
                rim_ids.add(v.index)
        x_mid, half = (x_min + x_max) / 2, (x_max - x_min) / 2

        def sphere(x, e, rad):
            """The point at left-right place x (from the centre) and elevation e on a sphere of radius rad round the eye."""
            ring = math.sqrt(max(rad * rad - x * x, 1e-8))
            return c + Vector((x, -ring * math.cos(e), ring * math.sin(e)))

        # The cap: COLS x ROWS vertices; open (the basis) gathered under the upper lid, closed spread down to the lower lid.
        bm.verts.ensure_lookup_table()
        kd = KDTree(len(skin_verts))
        for v in skin_verts:
            kd.insert(v.co, v.index)
        kd.balance()
        grid_open, grid_closed = [], []
        new_verts = []
        for i in range(COLS):
            x = x_min + (x_max - x_min) * i / (COLS - 1)
            e_top = interp(top_edge, x) + OVERLAP
            e_bot = (interp(low_edge, x) if low_edge else CLOSED) - OVERLAP
            # the eye's corners: the lids meet, so the cap narrows to a point there
            w = min(1.0, abs(x - x_mid) / max(half * 1.06, 1e-6)) ** 6
            corner = (e_top + e_bot) / 2
            e_top, e_bot = e_top + (corner - e_top) * w, e_bot + (corner - e_bot) * w
            r_in = r_ball + TUCK_R * U
            r_out = R + (r_in - R) * w                  # at the corners the cap stays in, under the skin

            def at(e, e_top=e_top, r_out=r_out, r_in=r_in, x=x):
                rad = r_in + (r_out - r_in) * smooth((e_top - e) / EMERGE)
                return sphere(x, e, rad)
            e_mid = (e_top + e_bot) / 2
            col = []
            for j in range(ROWS):
                t = j / (ROWS - 1)
                open_p = at(e_top + TUCK * (1 - t))
                half_p = at(e_top + (e_mid - e_top) * t)
                closed_p = at(e_top + (e_bot - e_top) * t)
                v = bm.verts.new(open_p)
                # weights and colour from the nearest skin (the upper lid near where the cap closes from)
                src = kd.find(sphere(x, e_top - math.radians(6), R + .002 * U))[1]
                v[deform].clear()
                for g, w in skin_weights[src].items():
                    v[deform][g] = w
                v[deform][cap_group] = 1.0
                col.append((v, (half_p, closed_p), skin_uv.get(src)))
            new_verts.append(col)
        bm.verts.index_update()
        bm.verts.ensure_lookup_table()
        faces = []
        for i in range(COLS - 1):
            for j in range(ROWS - 1):
                quad = (new_verts[i][j][0], new_verts[i + 1][j][0], new_verts[i + 1][j + 1][0], new_verts[i][j + 1][0])
                f = bm.faces.new(quad)
                f.material_index = skin_i
                f.smooth = True
                for loop in f.loops:
                    for col in new_verts:
                        for v, _, uv in col:
                            if v is loop.vert and uv is not None:
                                loop[uv_layer].uv = uv
                faces.append(f)
        # Facing out, away from the eye.
        for f in faces:
            f.normal_update()
            if f.normal.dot(f.calc_center_median() - c) < 0:
                f.normal_flip()
        caps[side] = new_verts
        # The upper lashes turn down with the lid: by how far the lid's edge travels at their root.
        for root, comp in upper:
            x = root.co.x - c.x
            delta = ((interp(low_edge, x) if low_edge else CLOSED) - interp(top_edge, x)) * 0.92
            for v in comp:
                d = v.co - c
                fwd, up = -d.y, d.z
                turned = []
                for dl in (delta / 2, delta):
                    cs, sn = math.cos(dl), math.sin(dl)
                    turned.append(c + Vector((d.x, -(fwd * cs - up * sn), fwd * sn + up * cs)))
                lash_moves[v.index] = (side, tuple(turned))
        per_side[side] = {'eyeball_mm': round(r_ball / U * 1000, 1), 'x_span_mm': round((x_max - x_min) / U * 1000, 1),
                          'top_deg': [round(math.degrees(e)) for _, e in top_edge], 'low_deg': [round(math.degrees(e)) for _, e in low_edge],
                          'cap_vertices': COLS * ROWS, 'upper_lashes': len(upper), 'lower_lashes': len(lower),
                          'radius_mm': round(R / U * 1000, 1)}
    bm.to_mesh(me)
    me.update()
    bm.free()
    if not caps:
        continue
    # Indices after to_mesh: the cap vertices are the BlinkCap group's, in creation order.
    cap_ids = [v.index for v in me.vertices if any(g.group == cap_group for g in v.groups)]
    head.shape_key_add(name='Basis', from_mix=False)
    k = 0
    order = []
    for side in caps:
        for col in caps[side]:
            for _, ps, _ in col:
                order.append((side, ps))
    # Two keys per eye: Blink_<side>_Half (half shut) and Blink_<side> (shut). The game blends open -> half -> shut
    # (OpenStanceFighterAnimInstance), so the lid's edge follows the eye's curve instead of cutting through it.
    for side in caps:
        for stage, name in ((0, 'Blink_%s_Half' % side), (1, 'Blink_' + side)):
            kb = head.shape_key_add(name=name, from_mix=False)
            kb.slider_min, kb.slider_max = 0.0, 1.0
            for vid, (s, ps) in zip(cap_ids, order):
                if s == side:
                    kb.data[vid].co = ps[stage]
            for vid, (s, ps) in lash_moves.items():
                if s == side:
                    kb.data[vid].co = ps[stage]
    rim = head.vertex_groups.get('BlinkRim') or head.vertex_groups.new(name='BlinkRim')
    rim.add(sorted(rim_ids), 1.0, 'REPLACE')
    head['PreserveExportShapeKeys'] = True
    report[head.name] = per_side
print('BLINK SHAPES', json.dumps(report), flush=True)
if SAVE:
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_mainfile(compress=True)
