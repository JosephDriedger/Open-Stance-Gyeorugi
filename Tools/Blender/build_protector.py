"""Match fighters: model the WT chest protector from scratch, fitted to this build's jacket.

    blender.exe -b <Match/<Kind>_<Sex>/Candidate.blend> -P build_protector.py -- [--save]

Replaces every protector part (both old styles) with one built here, after the WT competition trunk protector (reference:
Asian Games 2018, Grand Prix and Olympic photos):
  - Padded_Torso_Shell: one closed foam shell of THICKNESS, GAP over the jacket, smoothed so the jacket's folds do not
    print through it. Its outline, round the torso: the front panel from the belt up to an even top edge on the upper
    chest (FRONT_TOP above the armpit); the side panels from the belt straight up to just under the armpit; the back
    wings from the belt up to the shoulder blades (BACK_TOP above the armpit), parted over the spine by LACING_GAP.
    The hem sits on the belt all the way round (HEM over its top). Edges are rounded.
  - Bound_Edge: an ivory binding round every edge of the shell.
  - Shoulder_Strap_l/_r (STRAPS): padded white straps over the shoulders, over the dobok, from the front panel's top to
    the back wings, each piped along both edges in the shell's colour (Rio 2016 Olympic reference photo, Daedo hogu).
  - Crossed_Back_Lacing: cords laced across the gap over the spine.
  - Panel_Stitching: two stitched lines across the front panel.
The materials are the old protector's (the shell's colour follows MatchSide). Every part rides spine_04 alone (a rigid
shell, rigid_protector.py keeps it so), except the straps, which also follow the clavicles over the shoulders. Each part
shows with the old ProtectorDesign 0 / Wear_Protector drivers.

Run after refine_match_weights.py, in place of the old fit (snug_protector.py, cut_protector_armholes.py,
extend_protector_hem.py); build_match_fighters.sh does.
"""
import json
import math
import sys

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree

SAVE = '--save' in sys.argv
OLD = ('Quilted_Lace_Back__', 'Smooth_Buckle_Back__')
PREFIX = 'Quilted_Lace_Back__'
# Sizes in metres at 175 cm, scaled by the build's height.
THICKNESS = .016     # the foam
GAP = .007           # over the jacket's outer surface
ARMPIT = .125        # below the shoulder joint
FRONT_TOP = .135     # the front panel's top edge above the armpit (just under the collarbones)
SIDE_TOP = -.012     # the side panels' top edge above the armpit (just under it)
BACK_TOP = .085      # the back wings' top edge above the armpit
HEM = -.035          # the hem relative to the belt's top: below it, lapping over the belt (the hips tip forward in a guard)
LACING_GAP = .085    # the gap over the spine between the back wings
FRONT_HALF = 40.0    # degrees either side of straight ahead: the front panel's straight top edge
FRONT_CURVE = 38.0   # degrees over which it curves down into the armhole
BACK_START = 128.0   # degrees from straight ahead where the back wing starts rising from armpit height
BACK_CURVE = 38.0    # degrees over which it rises to its top, near the lacing
COLUMNS, ROWS = 160, 40
EDGE_ROUND = .004
STRAPS = True
STRAP_WIDTH = .075    # the padded strap, at 175 cm
STRAP_THICK = .010
STRAP_PIPING = .0035  # radius of the coloured piping along each edge

rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE' and o.name.startswith('RIG_Body_'))
pose_position = rig.data.pose_position
rig.data.pose_position = 'REST'
bpy.context.view_layer.update()


def world(obj):
    return (obj.parent.matrix_world @ obj.matrix_parent_inverse @ obj.matrix_basis) if obj.parent else obj.matrix_world


head = lambda b: rig.matrix_world @ rig.data.bones[b].head_local
body, head_obj = bpy.data.objects['Body'], bpy.data.objects['Head']
zs = [(world(o) @ v.co).z for o in (body, head_obj) for v in o.data.vertices]
SCALE = (max(zs) - min(zs)) / 1.75
centre = head('spine_04')
FORWARD = Vector((0.0, -1.0, 0.0))          # the suite's fighters face -Y
shoulder_z = (head('upperarm_l').z + head('upperarm_r').z) / 2
armpit = shoulder_z - ARMPIT * SCALE

# --- what the old protector carried: materials, its show/hide driver, parent and collections ----------------------
old = [o for o in bpy.data.objects if o.type == 'MESH' and o.name.startswith(OLD)]
old_shell = next(o for o in old if o.name == PREFIX + 'Padded_Torso_Shell')
mats = {m.name.split('.')[0]: m for o in old for m in o.data.materials if m}
LEATHER = old_shell.data.materials[0]
BINDING = mats.get('Protector_Ivory_Binding', LEATHER)
STITCH = mats.get('V2_Tonal_Blue_Stitch') or mats.get('Protector_Seam_Thread') or BINDING
collections = list(old_shell.users_collection)
driver_src = old_shell.animation_data.drivers if old_shell.animation_data else []
driver_spec = [(d.data_path, d.driver.expression, [(v.name, v.targets[0].id, v.targets[0].data_path) for v in d.driver.variables])
               for d in driver_src]
for o in old:
    me = o.data
    bpy.data.objects.remove(o, do_unlink=True)
    if me.users == 0:
        bpy.data.meshes.remove(me)

# --- the jacket's torso surface: farthest hit out from the spine axis, the sleeves left out --------------------------
jacket = bpy.data.objects['Jacket']
jw = world(jacket)
jme = jacket.data
jme.calc_loop_triangles()
arm = {g.index for g in jacket.vertex_groups if g.name.startswith(('upperarm', 'lowerarm', 'hand'))}
arm_share = [sum(g.weight for g in v.groups if g.group in arm) for v in jme.vertices]
tris = [tuple(t.vertices) for t in jme.loop_triangles if max(arm_share[i] for i in t.vertices) < .3]
skirt = bpy.data.objects.get('Jacket_Skirt')
co = [jw @ v.co for v in jme.vertices]
if skirt:
    sw_, n0 = world(skirt), len(co)
    skirt.data.calc_loop_triangles()
    co += [sw_ @ v.co for v in skirt.data.vertices]
    tris += [tuple(n0 + i for i in t.vertices) for t in skirt.data.loop_triangles]
# The belt too: the hem laps over its top edge, so the shell must clear it.
for bname in ('Belt_Waistband', 'Belt'):
    bo = bpy.data.objects.get(bname)
    if bo is not None and not bo.hide_render:
        bw_, n0 = world(bo), len(co)
        bo.data.calc_loop_triangles()
        co += [bw_ @ v.co for v in bo.data.vertices]
        tris += [tuple(n0 + i for i in t.vertices) for t in bo.data.loop_triangles]
jbvh = BVHTree.FromPolygons(co, tris, all_triangles=True)
belt = bpy.data.objects.get('Belt_Waistband') or bpy.data.objects['Belt']
bw = world(belt)
belt_pts = [bw @ v.co for v in belt.data.vertices]
bbvh_pts = belt_pts


def direction(theta):
    """theta: radians round from straight ahead, positive towards the fighter's left (+X here)."""
    return Vector((math.sin(theta), -math.cos(theta), 0.0))


def jacket_radius(theta, z):
    d = direction(theta)
    origin = Vector((centre.x, centre.y, z))
    r, start = None, 0.0
    for _ in range(10):
        hit = jbvh.ray_cast(origin + d * (start + 1e-4), d, .6)
        if hit[0] is None:
            break
        start = (hit[0] - origin).dot(d)
        r = start
    return r


def belt_top(theta):
    d = direction(theta)
    best = [p.z for p in belt_pts if (Vector((p.x - centre.x, p.y - centre.y, 0)).normalized().dot(d)) > math.cos(math.radians(8))]
    return max(best) if best else max(p.z for p in belt_pts)


def ease(a, b, t):
    t = max(0.0, min(1.0, t))
    t = t * t * (3 - 2 * t)
    return a + (b - a) * t


def top_edge(theta):
    """The shell's top edge round the torso: straight across the upper chest, then curving down into an armhole under each
    arm, level under the armpit at the side, and curving back up only near the spine, so the back wings' top corners
    stay clear of an upper arm drawn back in a guard."""
    a = abs(math.degrees(theta))
    front, side, back = armpit + FRONT_TOP * SCALE, armpit + SIDE_TOP * SCALE, armpit + BACK_TOP * SCALE
    if a <= FRONT_HALF:
        return front
    if a <= FRONT_HALF + FRONT_CURVE:
        return ease(front, side, (a - FRONT_HALF) / FRONT_CURVE)
    if a <= BACK_START:
        return side
    if a <= BACK_START + BACK_CURVE:
        return ease(side, back, (a - BACK_START) / BACK_CURVE)
    return back


# The back wings part over the spine: theta within the gap's half-angle of straight back is left open.
r_back = jacket_radius(math.pi, armpit - .1) or .15
gap_half = math.degrees((LACING_GAP * SCALE / 2) / r_back)
span = 180.0 - gap_half
thetas = np.radians(np.linspace(-span, span, COLUMNS))
bottoms = np.array([belt_top(t) + HEM * SCALE for t in thetas])
tops = np.array([top_edge(t) for t in thetas])
# Smooth the hem's line round the torso (the belt is tilted and bumpy at its knot).
k = np.exp(-.5 * (np.arange(-6, 7) / 3.0) ** 2)
k /= k.sum()
bottoms = np.convolve(np.pad(bottoms, 6, mode='edge'), k, mode='valid')

# The shell's inner radius on the (column, row) grid: the jacket plus GAP, its folds smoothed away but never inside it.
raw = np.full((COLUMNS, ROWS), np.nan)
for i, t in enumerate(thetas):
    for j in range(ROWS):
        z = bottoms[i] + (tops[i] - bottoms[i]) * j / (ROWS - 1)
        r = jacket_radius(t, z)
        if r is not None:
            raw[i, j] = r
for j in range(ROWS):                                  # fill misses from the neighbours round the torso
    col = raw[:, j]
    ok = ~np.isnan(col)
    if ok.any():
        raw[~ok, j] = np.interp(np.flatnonzero(~ok), np.flatnonzero(ok), col[ok])
for i in range(COLUMNS):
    row = raw[i]
    ok = ~np.isnan(row)
    if ok.any():
        raw[i, ~ok] = np.interp(np.flatnonzero(~ok), np.flatnonzero(ok), row[ok])


def blur(a, passes):
    for _ in range(passes):
        b = a.copy()
        b[1:-1, :] = (a[:-2, :] + 2 * a[1:-1, :] + a[2:, :]) / 4
        b[:, 1:-1] = (b[:, :-2] + 2 * b[:, 1:-1] + b[:, 2:]) / 4
        a = b
    return a


def dilate(a, cols, rows):
    """Each cell the largest value within cols x rows cells round it (the jacket's bumps spread out)."""
    out = a.copy()
    for di in range(-cols, cols + 1):
        for dj in range(-rows, rows + 1):
            out = np.maximum(out, np.roll(np.roll(np.pad(a, ((cols, cols), (rows, rows)), mode='edge'), di, 0), dj, 1)[cols:-cols, rows:-rows])
    return out


# A rigid shell: smooth everywhere, clear of every bump of the jacket. Spread each bump out, then smooth; the smoothing
# can only dip below a spread bump's top, never below the jacket itself, so no fold prints through.
inner = blur(dilate(raw, 4, 4), 30) + GAP * SCALE
inner = np.maximum(inner, raw + GAP * SCALE * .7)
inner = blur(inner, 4)


def grid_point(i, j, r):
    t = thetas[i]
    z = bottoms[i] + (tops[i] - bottoms[i]) * j / (ROWS - 1)
    d = direction(t)
    return Vector((centre.x, centre.y, z)) + d * r


# --- the shell: outer and inner surfaces and the rims between them ------------------------------------------------
bm = bmesh.new()
outer_v = [[bm.verts.new(grid_point(i, j, inner[i, j] + THICKNESS * SCALE)) for j in range(ROWS)] for i in range(COLUMNS)]
inner_v = [[bm.verts.new(grid_point(i, j, inner[i, j])) for j in range(ROWS)] for i in range(COLUMNS)]
for i in range(COLUMNS - 1):
    for j in range(ROWS - 1):
        bm.faces.new((outer_v[i][j], outer_v[i + 1][j], outer_v[i + 1][j + 1], outer_v[i][j + 1]))
        bm.faces.new((inner_v[i][j + 1], inner_v[i + 1][j + 1], inner_v[i + 1][j], inner_v[i][j]))
for i in range(COLUMNS - 1):                           # hem and top rims
    bm.faces.new((outer_v[i][0], inner_v[i][0], inner_v[i + 1][0], outer_v[i + 1][0]))
    bm.faces.new((outer_v[i + 1][-1], inner_v[i + 1][-1], inner_v[i][-1], outer_v[i][-1]))
for j in range(ROWS - 1):                              # the rims at the lacing gap
    bm.faces.new((outer_v[0][j + 1], inner_v[0][j + 1], inner_v[0][j], outer_v[0][j]))
    bm.faces.new((outer_v[-1][j], inner_v[-1][j], inner_v[-1][j + 1], outer_v[-1][j + 1]))
bmesh.ops.recalc_face_normals(bm, faces=bm.faces)


def new_object(name, mesh_or_bm, materials):
    me = bpy.data.meshes.new(PREFIX + name)
    if isinstance(mesh_or_bm, bmesh.types.BMesh):
        mesh_or_bm.to_mesh(me)
        mesh_or_bm.free()
    else:
        me = mesh_or_bm
        me.name = PREFIX + name
    for m in materials:
        me.materials.append(m)
    for p in me.polygons:
        p.use_smooth = True
    o = bpy.data.objects.new(PREFIX + name, me)
    for c in collections:
        c.objects.link(o)
    o.parent = rig
    o.matrix_parent_inverse = rig.matrix_world.inverted()
    mod = o.modifiers.new('Deform', 'ARMATURE')
    mod.object = rig
    for path, expr, variables in driver_spec:
        fc = o.driver_add(path)
        fc.driver.type = 'SCRIPTED'
        for name_, ident, data_path in variables:
            v = fc.driver.variables.new()
            v.name, v.type = name_, 'SINGLE_PROP'
            v.targets[0].id, v.targets[0].data_path = ident, data_path
        fc.driver.expression = expr
    o['PreserveExportShapeKeys'] = True
    return o


shell = new_object('Padded_Torso_Shell', bm, [LEATHER])
bev = shell.modifiers.new('Round', 'BEVEL')
bev.width, bev.segments, bev.limit_method = EDGE_ROUND * SCALE, 2, 'ANGLE'
with bpy.context.temp_override(object=shell, active_object=shell):
    bpy.ops.object.modifier_move_to_index(modifier='Round', index=0)
    bpy.ops.object.modifier_apply(modifier='Round')


# --- the binding: a tube round every edge of the shell ----------------------------------------------------------
def tube(name, loops, radius, material, closed=False):
    curve = bpy.data.curves.new(name, 'CURVE')
    curve.dimensions = '3D'
    curve.bevel_depth = radius
    curve.bevel_resolution = 2
    curve.use_fill_caps = True
    for pts in loops:
        spl = curve.splines.new('POLY')
        spl.points.add(len(pts) - 1)
        for p, q in zip(spl.points, pts):
            p.co = (q.x, q.y, q.z, 1.0)
        spl.use_cyclic_u = closed
    tmp = bpy.data.objects.new(name, curve)
    bpy.context.scene.collection.objects.link(tmp)
    dg = bpy.context.evaluated_depsgraph_get()
    me = bpy.data.meshes.new_from_object(tmp.evaluated_get(dg))
    bpy.data.objects.remove(tmp, do_unlink=True)
    bpy.data.curves.remove(curve)
    return new_object(name, me, [material])


mid = lambda i, j: grid_point(i, j, inner[i, j] + THICKNESS * SCALE * .5)
edge = ([mid(i, 0) for i in range(COLUMNS)] + [mid(COLUMNS - 1, j) for j in range(ROWS)]
        + [mid(i, ROWS - 1) for i in reversed(range(COLUMNS))] + [mid(0, j) for j in reversed(range(ROWS))])
tube('Bound_Edge', [edge], THICKNESS * SCALE * .62, BINDING, closed=True)

# --- the stitched lines across the front panel ---------------------------------------------------------------------
front = [i for i, t in enumerate(thetas) if abs(math.degrees(t)) < FRONT_HALF - 4]
lines = [[grid_point(i, j, inner[i, j] + THICKNESS * SCALE + .0006) for i in front] for j in (ROWS * 2 // 5, ROWS * 3 // 4)]
tube('Panel_Stitching', lines, .0012 * SCALE, STITCH)

# --- the lacing across the gap over the spine: cords crossing between the two back wings -----------------------
holes_l = [grid_point(0, j, inner[0, j] + THICKNESS * SCALE * .5) for j in range(4, ROWS - 3, 7)]
holes_r = [grid_point(COLUMNS - 1, j, inner[-1, j] + THICKNESS * SCALE * .5) for j in range(4, ROWS - 3, 7)]
out_back = -FORWARD * .004
cords = []
for a, b in zip(range(len(holes_l) - 1), range(1, len(holes_l))):
    cords.append([holes_l[a] + out_back, holes_r[b] + out_back])
    cords.append([holes_r[a] + out_back, holes_l[b] + out_back])
tube('Crossed_Back_Lacing', cords, .0028 * SCALE, BINDING)


# --- the shoulder straps: over each shoulder from the front panel's top to the back wings -------------------------
def strap(side):
    sign = 1.0 if side == 'l' else -1.0        # +X is the fighter's left
    x = centre.x + sign * .085 * SCALE
    i_front = int(np.argmin(np.abs(np.degrees(thetas) - sign * 30)))
    i_back = int(np.argmin(np.abs(np.degrees(thetas) - sign * 150)))
    p_front = grid_point(i_front, ROWS - 1, inner[i_front, -1] + THICKNESS * SCALE * .5)
    p_back = grid_point(i_back, ROWS - 1, inner[i_back, -1] + THICKNESS * SCALE * .5)
    # Over the shoulder: points between the two ends, lifted well above the shoulder and dropped straight down onto the
    # jacket (the first surface met from above), then set GAP plus the strap's own thickness off it.
    pts = [p_front]
    for k in range(1, 24):
        t = k / 24
        q = p_front.lerp(p_back, t)
        q.x = x
        hit = jbvh.ray_cast(Vector((q.x, q.y, shoulder_z + .3)), Vector((0, 0, -1)), .6)
        if hit[0] is None:
            continue
        p = hit[0] + hit[1].normalized() * (GAP * SCALE * .5 + .003)
        if p.z > min(p_front.z, p_back.z):
            pts.append(p)
    pts.append(p_back)
    width = STRAP_WIDTH * SCALE
    thick = STRAP_THICK * SCALE
    # the padded strap lies on the jacket: lift its centre line by its thickness so it pads outward, not into the jacket
    pts = [p if k in (0, len(pts) - 1) else p + Vector((0, 0, thick)) for k, p in enumerate(pts)]
    bmw = bmesh.new()
    rows_ = []
    for p in pts:
        rows_.append([bmw.verts.new(p + Vector((s * width / 2, 0, 0))) for s in (-1, 1)])
    for a, b in zip(rows_, rows_[1:]):
        bmw.faces.new((a[0], b[0], b[1], a[1]))
    o = new_object('Shoulder_Strap_' + side, bmw, [BINDING])
    sol = o.modifiers.new('Thick', 'SOLIDIFY')
    sol.thickness, sol.offset, sol.use_rim = thick, -1.0, True
    bev = o.modifiers.new('Round', 'BEVEL')
    bev.width, bev.segments, bev.limit_method = thick * .45, 2, 'ANGLE'
    with bpy.context.temp_override(object=o, active_object=o):
        for name in ('Thick', 'Round'):
            bpy.ops.object.modifier_apply(modifier=name)
    # the side's colour piped along both long edges, as on the panel's top edge
    edges = [[p + Vector((s * width / 2, 0, 0)) for p in pts] for s in (-1, 1)]
    pipe = tube('Shoulder_Strap_Piping_' + side, edges, STRAP_PIPING * SCALE, LEATHER)
    return o, pipe


# Worn over the dobok, in plain view (Rio 2016 reference): padded white straps with coloured piping.
straps = []
if STRAPS:
    for sd in 'lr':
        straps.extend(strap(sd))
strap_sides = [o.name[-1] for o in straps]

# --- weights: spine_04 for all; over the top of the shoulder the straps take the jacket's own weights ---------------
# A strap lies on the jacket, so where it leaves the shell it moves as the jacket under it does (the shoulder there
# follows the upper arm when the lead arm comes up in a guard; clavicle-only straps sank 1-1.5 cm into it).
parts = [o for o in bpy.data.objects if o.type == 'MESH' and o.name.startswith(PREFIX)]
for o in parts:
    o.vertex_groups.clear()
    g = o.vertex_groups.new(name='spine_04')
    g.add([v.index for v in o.data.vertices], 1.0, 'REPLACE')
bones = {b.name for b in rig.data.bones}
jmw = world(jacket)
jgroups = {g.index: g.name for g in jacket.vertex_groups if g.name in bones}
jacket.data.calc_loop_triangles()
jtri = [tuple(t.vertices) for t in jacket.data.loop_triangles]
jco = [jmw @ v.co for v in jacket.data.vertices]
jfull = BVHTree.FromPolygons(jco, jtri, all_triangles=True)


def vertex_weights(i):
    return {jgroups[ge.group]: ge.weight for ge in jacket.data.vertices[i].groups if ge.group in jgroups and ge.weight > 0}


def jacket_weights(p):
    """The jacket's bone weights on its surface nearest p (barycentric over that triangle), normalised."""
    hit, _n, fi, _d = jfull.find_nearest(p)
    if hit is None:
        return {'clavicle_' + side: 1.0}
    a, b, c = (jco[i] for i in jtri[fi])
    v0, v1, v2 = b - a, c - a, hit - a
    d00, d01, d11, d20, d21 = v0.dot(v0), v0.dot(v1), v1.dot(v1), v2.dot(v0), v2.dot(v1)
    den = d00 * d11 - d01 * d01 or 1e-12
    bv = (d11 * d20 - d01 * d21) / den
    bw_ = (d00 * d21 - d01 * d20) / den
    acc = {}
    for i, f in zip(jtri[fi], (1.0 - bv - bw_, bv, bw_)):
        for name, x in vertex_weights(i).items():
            acc[name] = acc.get(name, 0.0) + max(f, 0.0) * x
    total = sum(acc.values())
    return {k: v / total for k, v in acc.items()} if total > 0 else {'clavicle_' + side: 1.0}


for o, side in zip(straps, strap_sides):
    spine = o.vertex_groups['spine_04']
    mw = world(o)
    for v in o.data.vertices:
        p = mw @ v.co
        w = max(0.0, min(1.0, (p.z - (armpit + FRONT_TOP * SCALE)) / (.05 * SCALE)))
        weights = {'spine_04': 1.0 - w}
        if w > 0:
            for name, x in jacket_weights(p).items():
                weights[name] = weights.get(name, 0.0) + w * x
        for name, x in weights.items():
            (o.vertex_groups.get(name) or o.vertex_groups.new(name=name)).add([v.index], x, 'REPLACE')

rig.data.pose_position = pose_position
report = {'parts': [o.name for o in parts], 'shell_vertices': len(shell.data.vertices), 'scale': round(SCALE, 3),
          'armpit_z': round(armpit, 3), 'hem_z': [round(float(bottoms.min()), 3), round(float(bottoms.max()), 3)],
          'lacing_gap_deg': round(2 * gap_half, 1)}
print('BUILT PROTECTOR', json.dumps(report), flush=True)
if SAVE:
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_mainfile(compress=True)
