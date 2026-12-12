"""Build the competition V-neck dobok from clean quad panels, the way it is cut and sewn, and swap it onto the fighter.

    blender.exe -b <fighter Work.blend> -P build_pattern_dobok.py -- <out folder>

Replaces the old builders (build_traditional_trousers/jacket_top/jacket_skirt/collar.py), whose garments were pushed
out from a fitted jacket and draped into crumples: the muscles read through the jacket and the trousers came out lumpy
with ragged backs. Every piece here is built as panels on the bind-pose body, sized from the body's measurements plus
pattern ease, and shaped by one rule of hanging cloth: below the widest point that holds it up (chest and shoulder
blades for the jacket, seat and thigh for the trousers, hips for the skirt) fabric falls straight. Nothing is draped.

  Pants          seat tube from the waistband to a dropped crotch seam, splitting into two straight leg tubes round
                 the hip-knee-ankle line, tapering a little to a hem just above the ankle.
  Jacket         V-neck pullover top (a competition dobok): a torso tube from just under the belt up to the armpits,
                 then over-the-shoulder strips front to back (each a vertical slice of the body plus ease) with the
                 neck opening cut as clean rows (V in front, a shallow scoop behind), and straight sleeves set into
                 real armholes, sagging onto the top of the arm, to the wrist.
  Jacket_Skirt   the jacket body carried on below the belt to the crotch, hanging over the trousers, with side slits.
  Jacket_Collar  the collar band round the neck opening, in its own material (Dobok_Collar: black for the premade
                 fighters' dan rank; rank colours follow the GDD's collar rule).
The belt is not built here: it is its own layer (build_dobok_belt.py), fitted over the finished dobok.

Skin weights come from the body surface under each garment vertex, then are smoothed across the garment so loose cloth
moves with the limb and not with each muscle; the skirt takes the trousers' weights (so the gap between them holds).
The objects keep their names, modifiers and drivers (Jacket_Back becomes Jacket_Skirt, as before), so every later layer
(belt fit, protector, hidden layers, export) works on them unchanged. Saves <out>/Candidate.blend and dobok_report.json.
"""
import json
import math
import sys
from collections import defaultdict
from pathlib import Path

import bmesh
import bpy
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree

OUT = Path(sys.argv[sys.argv.index('--') + 1]) if '--' in sys.argv and len(sys.argv) > sys.argv.index('--') + 1 else None
sys.path.insert(0, str(Path(__file__).resolve().parent))
from garment_normals import face_outward  # noqa: E402

scene = bpy.context.scene
rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE' and o.name.startswith('RIG_Body_'))
body = bpy.data.objects['Body']
head_obj = bpy.data.objects.get('Head')
W = rig.matrix_world
report = {}

# --- pattern ---------------------------------------------------------------------------------------------------------
STEP = .02                  # m between rings and rows
TORSO_EASE = .016           # m off the hanging torso (the guard tucks the rear forearm against the chest)
SHOULDER_EASE = .012        # m off the shoulders and upper back, where the jacket rests
SLEEVE_TOP_GIRTH, SLEEVE_CUFF_GIRTH = .42, .31   # m round
SLEEVE_TOP_EASE = .008      # m between the sleeve's top and the arm it rests on
CUFF_ABOVE_WRIST = .015     # m
HEM_BELOW_BELT_TOP = .178   # m (Tools/Unreal/setup_match_cloth.py reads the same)
SLIT = .10                  # m side slits up from the hem
SKIRT_GAP = .010            # m between the skirt and the trousers
V_DEPTH = .19               # m from the side neck point down to the bottom of the V
NECK_EASE = .018            # m of opening beyond the neck
BACK_NECK_DROP = .012       # m the back neckline sits below the neck base
COLLAR_WIDTH, COLLAR_LIFT = .036, .003
SEAT_EASE = .018            # m off the hanging seat
WAIST_EASE = .010
CROTCH_DROP = .045          # m below the body's crotch
THIGH_OPENING = 1.16        # leg opening at the crotch / the thigh's girth there
KNEE_TAPER, HEM_TAPER = .93, .84   # leg radius at the knee and hem, of its radius at the crotch
HEM_ABOVE_ANKLE = .025
SEAT_RING = 72
SEAM = 13
ANGLE_BINS = 144
FRONT_COLUMNS_NECK, FRONT_COLUMNS_SHOULDER, SIDE_SECTOR = 5, 4, 7
SLEEVE_RING_TRANSITION = 4
ARMHOLE_RELAX = 15                      # extra Taubin passes rounding the armhole's corners
ARMHOLE_RINGS, ARMHOLE_SMOOTH = 5, 12   # edge rings each side of the armhole seam, extra passes there (a seam tore in guard)
JACKET_WEIGHT_SMOOTH = 3    # passes: the jacket follows the skin under it closely (heavier smoothing folded the back)


def bone_head(name):
    return W @ rig.data.bones[name].head_local


def bone_tail(name):
    return W @ rig.data.bones[name].tail_local


def smoothstep(t):
    t = max(0.0, min(1.0, t))
    return t * t * (3 - 2 * t)


# --- body in the bind pose -------------------------------------------------------------------------------------------
pose_position = rig.data.pose_position
rig.data.pose_position = 'REST'
bpy.context.view_layer.update()
bone_names = set(rig.data.bones.keys())


def skin_samples(obj, keep=None):
    """World points, dominant bone and bone weights of each vertex of obj (rest pose = its mesh)."""
    names = {g.index: g.name for g in obj.vertex_groups}
    out = []
    for v in obj.data.vertices:
        ws = {names[g.group]: g.weight for g in v.groups if names[g.group] in bone_names and g.weight > 0}
        if not ws:
            continue
        dominant = max(ws, key=ws.get)
        if keep and not keep(dominant, ws):
            continue
        out.append((obj.matrix_world @ v.co, dominant, ws))
    return out


body_samples = skin_samples(body)
# The head mesh carries the neck and the shoulder tops (the body stops below them): its skin off the head bone counts.
head_samples = skin_samples(head_obj, lambda d, ws: ws.get('head', 0) < .5) if head_obj else []


def category(dominant):
    side = dominant[-2:] if dominant[-2:] in ('_l', '_r') else ''
    if dominant.startswith(('upperarm', 'lowerarm')):
        return 'arm' + side
    if dominant.startswith('hand') or any(dominant.startswith(f) for f in ('thumb', 'index', 'middle', 'ring', 'pinky', 'wrist')):
        return 'hand' + side
    if dominant.startswith(('thigh', 'calf')):
        return 'leg' + side
    if dominant.startswith(('foot', 'ball')):
        return 'foot' + side
    return 'trunk'   # pelvis, spine, clavicle, neck


points = defaultdict(list)
# MetaHuman bodies put much of the chest and shoulder-blade skin on the shoulder's helper bones (upperarm_twistCor_01,
# upperarm_in, ...): by name that is arm, and the torso cut missed the pecs by up to 4.5 cm. Skin inside the shoulder
# line (3 cm in from the shoulder joint) is trunk whatever bone carries it. (The suite bodies have no arm skin there.)
_arm_inner_x = abs(bone_head('upperarm_l').x) - .03
for p, d, _ in body_samples + head_samples:
    c = category(d)
    if c.startswith('arm') and abs(p.x) < _arm_inner_x:
        c = 'trunk'
    points[c].append(p)
trunk = points['trunk']
legs = {s: points['leg_' + s] for s in 'lr'}
arms = {s: points['arm_' + s] for s in 'lr'}

band = bpy.data.objects['Belt_Waistband']
band_z = [(band.matrix_world @ v.co).z for v in band.data.vertices]
belt_low, belt_high = min(band_z), max(band_z)
belt_mid = (belt_low + belt_high) / 2
hem_z = belt_high - HEM_BELOW_BELT_TOP
neck_base = bone_head('neck_01').z
shoulder_l = bone_head('upperarm_l')
crotch_z = min(p.z for p in trunk if abs(p.x) < .025 and p.z < belt_low)
# Armpit: the lowest point where the arm meets the trunk.
armpit_z = min(p.z for p in arms['l'] if p.x < shoulder_l.x + .01) + .0
armhole_z = armpit_z - .035          # a loose sleeve's armhole sits under the armpit
report.update(belt=[round(belt_low, 3), round(belt_high, 3)], hem_z=round(hem_z, 3), crotch_z=round(crotch_z, 3),
              armpit_z=round(armpit_z, 3), neck_base=round(neck_base, 3))


# --- cross-section tools ---------------------------------------------------------------------------------------------
def hull(pts2):
    pts = sorted({(round(a, 4), round(b, 4)) for a, b in pts2})
    if len(pts) < 3:
        return pts

    def cross(o, a, b):
        return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])
    lower, upper = [], []
    for p in pts:
        while len(lower) >= 2 and cross(lower[-2], lower[-1], p) <= 0:
            lower.pop()
        lower.append(p)
    for p in reversed(pts):
        while len(upper) >= 2 and cross(upper[-2], upper[-1], p) <= 0:
            upper.pop()
        upper.append(p)
    return lower[:-1] + upper[:-1]


def ray_hull(h, centre, d):
    best = 0.0
    for i in range(len(h)):
        a, b = h[i], h[(i + 1) % len(h)]
        ex, ey = b[0] - a[0], b[1] - a[1]
        den = d[0] * ey - d[1] * ex
        if abs(den) < 1e-12:
            continue
        ax, ay = a[0] - centre[0], a[1] - centre[1]
        t = (ax * ey - ay * ex) / den
        s = (ax * d[1] - ay * d[0]) / den
        if t > 0 and -1e-9 <= s <= 1 + 1e-9:
            best = max(best, t)
    return best


def theta_dir(theta):
    """Angle 0 = front centre (-y), increasing toward the fighter's left (+x)."""
    return (math.sin(theta), -math.cos(theta))


ANGLES = [2 * math.pi * k / ANGLE_BINS for k in range(ANGLE_BINS)]


def slab_profile(pts, z, centre, band=.012):
    sl = [(p.x, p.y) for p in pts if abs(p.z - z) < band]
    if len(sl) < 6:
        sl = [(p.x, p.y) for p in pts if abs(p.z - z) < band * 3]
    h = hull(sl)
    if len(h) < 3:
        return None
    return [ray_hull(h, centre, theta_dir(a)) for a in ANGLES]


def smooth_ring(values, passes=3):
    n = len(values)
    for _ in range(passes):
        values = [(values[i - 1] + 2 * values[i] + values[(i + 1) % n]) / 4 for i in range(n)]
    return values


def radius_at(profile, theta):
    f = (theta % (2 * math.pi)) / (2 * math.pi) * ANGLE_BINS
    i = int(f) % ANGLE_BINS
    t = f - int(f)
    return profile[i] * (1 - t) + profile[(i + 1) % ANGLE_BINS] * t


def trunk_centre_y(z):
    sl = [p.y for p in trunk if abs(p.z - z) < .015]
    return (min(sl) + max(sl)) / 2 if sl else 0.0


# =====================================================================================================================
# TROUSERS
# =====================================================================================================================
waist_z = belt_high + .012
seam_z = crotch_z - CROTCH_DROP
leg_hem_z = bone_head('foot_l').z + HEM_ABOVE_ANKLE
seat_centre_y = trunk_centre_y(crotch_z + .08)
seat_pts = trunk + legs['l'] + legs['r']
bm = bmesh.new()
half = SEAT_RING // 2
seat_angles = [2 * math.pi * k / SEAT_RING for k in range(SEAT_RING)]   # 0 front centre, half = back centre

# Hanging seat: each angle's reach is the widest at that angle from the waist down to this height.
seat_heights = []
z = waist_z
while z > seam_z + STEP * .5:
    seat_heights.append(z)
    z -= STEP
seat_heights.append(seam_z)
profiles = []
for z in seat_heights:
    pr = slab_profile(seat_pts if z < crotch_z + .12 else trunk, max(z, crotch_z + .015), (0, seat_centre_y))
    profiles.append(pr or profiles[-1])
hang = []
running = None
for k, (z, pr) in enumerate(zip(seat_heights, profiles)):
    if k == 0:
        running = [r + WAIST_EASE for r in pr]
    else:
        running = [max(a, b + SEAT_EASE) for a, b in zip(running, pr)]
    hang.append(smooth_ring(running, 4))
seat_rings = []
for z, pr in zip(seat_heights, hang):
    ring = []
    for a in seat_angles:
        r = max(radius_at(pr, a), .05)
        d = theta_dir(a)
        ring.append(bm.verts.new((r * d[0], seat_centre_y + r * d[1], z)))
    seat_rings.append(ring)
for a, b in zip(seat_rings, seat_rings[1:]):
    for i in range(SEAT_RING):
        bm.faces.new((a[i], a[(i + 1) % SEAT_RING], b[(i + 1) % SEAT_RING], b[i]))
bottom = seat_rings[-1]
front_v, back_v = bottom[0], bottom[half]
seam = []
for k in range(1, SEAM):
    t = k / SEAM
    co = back_v.co.lerp(front_v.co, t)
    co.z -= .01 * math.sin(math.pi * t)
    seam.append(bm.verts.new(co))
leg_info = {}


def build_leg(side):
    if side == 'l':
        first = bottom[0:half + 1] + seam
    else:
        first = [bottom[half]] + bottom[half + 1:] + [bottom[0]] + list(reversed(seam))
    sign = 1 if side == 'l' else -1
    hip, knee, ankle = bone_head('thigh_' + side), bone_head('calf_' + side), bone_head('foot_' + side)
    thigh_slab = [p for p in legs[side] if abs(p.z - (seam_z + .01)) < .02]
    cx = sum(p.x for p in thigh_slab) / len(thigh_slab)
    cy = sum(p.y for p in thigh_slab) / len(thigh_slab)
    h = hull([(p.x, p.y) for p in thigh_slab])
    perimeter = sum(math.dist(h[i], h[(i + 1) % len(h)]) for i in range(len(h)))
    thigh_r = perimeter * THIGH_OPENING / (2 * math.pi)
    axis_seam = hip.lerp(knee, (hip.z - seam_z) / (hip.z - knee.z))
    offset = Vector((cx, cy)) - axis_seam.to_2d()

    def axis_at(zz):
        a, b = (hip, knee) if zz > knee.z else (knee, ankle)
        p = a.lerp(b, (a.z - zz) / (a.z - b.z)).to_2d()
        return p + offset * max(0.0, min(1.0, (zz - ankle.z) / (seam_z - ankle.z)))
    angles = [math.atan2(v.co.y - cy, v.co.x - cx) for v in first]
    # Each ring is no narrower than the leg it hangs from at any height above (a straight-hanging leg).
    rings = [first]
    z = seam_z - STEP
    while True:
        zz = max(z, leg_hem_z)
        c = axis_at(zz)
        if zz > knee.z:
            r = thigh_r * (1 + (KNEE_TAPER - 1) * (seam_z - zz) / (seam_z - knee.z))
        else:
            r = thigh_r * (KNEE_TAPER + (HEM_TAPER - KNEE_TAPER) * (knee.z - zz) / (knee.z - leg_hem_z))
        blend = smoothstep((seam_z - zz) / .12)
        ring = []
        for a, start in zip(angles, first):
            x, y = c.x + r * math.cos(a), c.y + r * math.sin(a)
            if sign * x < .018:   # legs hang apart at the inseam
                x = sign * .018 - (sign * .018 - x) * .25
            ring.append(bm.verts.new((start.co.x + (x - start.co.x) * blend, start.co.y + (y - start.co.y) * blend, zz)))
        rings.append(ring)
        if zz <= leg_hem_z + 1e-6:
            break
        z -= STEP
    n = len(first)
    for a, b in zip(rings, rings[1:]):
        for i in range(n):
            bm.faces.new((a[i], a[(i + 1) % n], b[(i + 1) % n], b[i]))
    leg_info[side] = {'thigh_r_cm': round(thigh_r * 100, 1), 'rings': len(rings)}


build_leg('l')
build_leg('r')
report['trousers'] = {'waist_z': round(waist_z, 3), 'seam_z': round(seam_z, 3), 'hem_z': round(leg_hem_z, 3), 'legs': leg_info}


def relax(bm, passes, pinned=lambda v: False, factor=.35):
    """Taubin smoothing on interior vertices (boundary rows kept): removes ring-to-ring ripples without shrinking."""
    links = {v: [e.other_vert(v) for e in v.link_edges] for v in bm.verts}
    fixed = {v for v in bm.verts if v.is_boundary or pinned(v)}
    for _ in range(passes):
        for f in (factor, -factor * 1.04):
            moves = {}
            for v in bm.verts:
                if v in fixed or not links[v]:
                    continue
                c = sum((u.co for u in links[v]), Vector()) / len(links[v])
                moves[v] = v.co + (c - v.co) * f
            for v, co in moves.items():
                v.co = co


relax(bm, 6, pinned=lambda v: v.co.z > waist_z - .03)

# =====================================================================================================================
# JACKET: torso tube, over-the-shoulder strips, sleeves, and the skirt below the belt
# =====================================================================================================================
neck_samples = [p for p, d, _ in head_samples if d.startswith('neck') and abs(p.z - (neck_base + .035)) < .012]
neck_half = (max(p.x for p in neck_samples) - min(p.x for p in neck_samples)) / 2 if neck_samples else .06
neck_open = neck_half + NECK_EASE
shoulder_x = shoulder_l.x - .012
torso_top_profile = slab_profile(trunk, armhole_z + .01, (0, trunk_centre_y(armhole_z)))
torso_half_width = max(radius_at(torso_top_profile, math.pi / 2), radius_at(torso_top_profile, 3 * math.pi / 2))
strip_x = min(shoulder_x, torso_half_width * .93)
neck_cols = FRONT_COLUMNS_NECK
col_x = [neck_open * j / neck_cols for j in range(neck_cols + 1)]
col_x += [neck_open + (strip_x - neck_open) * j / FRONT_COLUMNS_SHOULDER for j in range(1, FRONT_COLUMNS_SHOULDER + 1)]
J = len(col_x) - 1
xs = [-x for x in reversed(col_x[1:])] + col_x           # columns right (-x) to left (+x)
report['jacket'] = {'neck_half_cm': round(neck_half * 100, 1), 'neck_open_cm': round(neck_open * 100, 1), 'strip_x_cm': round(strip_x * 100, 1),
                    'armhole_z': round(armhole_z, 3), 'torso_half_width_cm': round(torso_half_width * 100, 1)}

# Torso ring heights, top (armhole) to bottom (hem); the jacket keeps those down to just below the belt's middle, the
# skirt those from just above it (both edges hide under the band).
torso_z = []
z = armhole_z
while z > hem_z + STEP * .5:
    torso_z.append(z)
    z -= STEP
torso_z.append(hem_z)
split = min(range(len(torso_z)), key=lambda k: abs(torso_z[k] - belt_mid))
jacket_rows = list(range(0, min(len(torso_z), split + 2)))
skirt_rows = list(range(max(0, split - 1), len(torso_z)))

# Pants surface (for the skirt to hang over).
pants_bvh = BVHTree.FromBMesh(bm)
pants_bm = bm
pants_pts = [v.co.copy() for v in bm.verts]

torso_profiles = []
for z in torso_z:
    cy = trunk_centre_y(min(z, armhole_z))
    pr = slab_profile(trunk if z >= belt_low else trunk + legs['l'] + legs['r'], z, (0, cy))
    torso_profiles.append((cy, pr))
# Hang from above: chest and shoulder blades hold the jacket out down to the belt.
hung = []
running = None
for (cy, pr) in torso_profiles:
    base = [r + TORSO_EASE for r in pr]
    running = base if running is None else [max(a, b) for a, b in zip(running, base)]
    hung.append((cy, smooth_ring(running, 4)))
# Below the belt the skirt hangs over the trousers (and hips) from the belt down.
pants_by_z = []
for k, z in enumerate(torso_z):
    if z >= belt_mid:
        continue
    cy = hung[k][0]
    near = [p for p in pants_pts if abs(p.z - z) < .015]
    h = hull([(p.x, p.y) for p in near]) if near else []
    pr = [ray_hull(h, (0, cy), theta_dir(a)) + SKIRT_GAP for a in ANGLES] if len(h) >= 3 else None
    pants_by_z.append((k, pr))
running = None
for k, pr in pants_by_z:
    if pr is None:
        continue
    running = pr if running is None else [max(a, b) for a, b in zip(running, pr)]
    cy, jr = hung[k]
    hung[k] = (cy, smooth_ring([max(a, b) for a, b in zip(running, [r * .0 for r in jr])], 4) if k > split else
               smooth_ring([max(a, b) for a, b in zip(running, jr)], 4))


def ring_point(cy, pr, theta, z):
    r = radius_at(pr, theta)
    d = theta_dir(theta)
    return Vector((r * d[0], cy + r * d[1], z))


def theta_for_x(cy, pr, x, front=True):
    """The angle on the section whose point has this x, on the front (|theta| < 90) or back half."""
    lo, hi = (-math.pi / 2 + 1e-4, math.pi / 2 - 1e-4) if front else (math.pi / 2 + 1e-4, 3 * math.pi / 2 - 1e-4)
    f = lambda t: ring_point(cy, pr, t, 0).x - x
    a, b = lo, hi
    sign_back = -1 if not front else 1
    for _ in range(60):
        m = (a + b) / 2
        if (f(m) * sign_back) < 0:
            a = m
        else:
            b = m
    return (a + b) / 2


def arc_lengths(pts, closed=True):
    out = [0.0]
    for i in range(1, len(pts)):
        out.append(out[-1] + (pts[i] - pts[i - 1]).length)
    total = out[-1] + ((pts[0] - pts[-1]).length if closed else 0)
    return out, total


# Ring layout at the armhole height: front columns (x right to left), left side sector, back columns (x left to
# right), right side sector. The same arc-length fractions carry the columns down every ring below.
cy0, pr0 = hung[0]
front_t = [theta_for_x(cy0, pr0, x, True) for x in xs]
back_t = [theta_for_x(cy0, pr0, x, False) for x in reversed(xs)]   # left (+x) to right
layout_t = []
for t in front_t:
    layout_t.append(t)
for k in range(1, SIDE_SECTOR + 1):                           # left side: front edge -> back edge
    layout_t.append(front_t[-1] + (back_t[0] - front_t[-1]) * k / (SIDE_SECTOR + 1))
for t in back_t:
    layout_t.append(t)
for k in range(1, SIDE_SECTOR + 1):                           # right side: back edge -> front edge (+ 2pi)
    layout_t.append(back_t[-1] + (front_t[0] + 2 * math.pi - back_t[-1]) * k / (SIDE_SECTOR + 1))
N = len(layout_t)
dense = [i * 2 * math.pi / 720 for i in range(720)]


def layout_fractions():
    pts = [ring_point(cy0, pr0, t, 0) for t in dense]
    arcs, total = arc_lengths(pts)
    def frac(t):
        t0 = t - front_t[0]
        i = int((t % (2 * math.pi)) / (2 * math.pi) * 720) % 720
        return arcs[i] / total
    base = frac(layout_t[0])
    return [((frac(t) - base) % 1.0) for t in layout_t]


fractions = layout_fractions()
# Fractions must rise along the layout (front right -> ... -> right side); the last ones wrap past 1.
for i in range(1, N):
    while fractions[i] <= fractions[i - 1]:
        fractions[i] += 1.0


def ring_by_fractions(cy, pr, z):
    pts = [ring_point(cy, pr, t, z) for t in dense]
    arcs, total = arc_lengths(pts)
    # start where the layout starts (front right column) on this ring: same angle share as at the armhole
    start_t = layout_t[0]
    i0 = int((start_t % (2 * math.pi)) / (2 * math.pi) * 720) % 720
    out = []
    for f in fractions:
        target = (arcs[i0] + f * total) % total
        # binary search on arcs
        lo, hi = 0, 719
        while lo < hi:
            m = (lo + hi + 1) // 2
            if arcs[m] <= target:
                lo = m
            else:
                hi = m - 1
        a = pts[lo]
        b = pts[(lo + 1) % 720]
        seg = (arcs[lo + 1] if lo + 1 < 720 else total) - arcs[lo]
        t = (target - arcs[lo]) / seg if seg > 1e-9 else 0
        out.append(a.lerp(b, t))
    return out


torso_rings_co = [ring_by_fractions(cy, pr, z) for z, (cy, pr) in zip(torso_z, hung)]
# The top ring sits exactly on the columns' x (the strips start from it).
for j, x in enumerate(xs):
    torso_rings_co[0][j].x = x
    torso_rings_co[0][2 * len(xs) + SIDE_SECTOR - 1 - j].x = x

# --- over-the-shoulder strips: one vertical slice (x = column) from the front armhole ring, over, to the back ----------
STRIP_ROWS = 0
upper_pts = trunk   # (the head mesh's neck and shoulder skin is in the trunk set)
neck_top = neck_base + .03


def strip_curve(x):
    sl = [(p.y, p.z) for p in upper_pts if abs(p.x - x) < .013 and armhole_z - .03 <= p.z <= neck_top]
    h = hull(sl + [(min(q[0] for q in sl), armhole_z - .03), (max(q[0] for q in sl), armhole_z - .03)])
    # the arc from the front bottom over the top to the back bottom: hull points above the floor
    floor = armhole_z - .025
    arc = [q for q in h if q[1] > floor]
    # order front (low y) -> over -> back: sort by angle round the slice's centre
    cyz = (sum(q[0] for q in arc) / len(arc), armhole_z - .05)
    arc.sort(key=lambda q: math.atan2(q[0] - cyz[0], q[1] - cyz[1]))
    # offset outward by the ease (more toward the front and back faces, less over the top)
    out = []
    for i, q in enumerate(arc):
        a, b = arc[max(0, i - 1)], arc[min(len(arc) - 1, i + 1)]
        ty, tz = b[0] - a[0], b[1] - a[1]
        ln = math.hypot(ty, tz) or 1
        ny, nz = tz / ln, -ty / ln          # right normal of the front->back direction: outward
        if ny * (q[0] - cyz[0]) + nz * (q[1] - cyz[1]) < 0:
            ny, nz = -ny, -nz
        e = SHOULDER_EASE + (TORSO_EASE - SHOULDER_EASE) * smoothstep((armhole_z + .08 - q[1]) / .08)
        out.append(Vector((x, q[0] + ny * e, q[1] + nz * e)))
    # resample by arc length
    return out


def resample(poly, n):
    arcs, total = arc_lengths(poly, closed=False)
    res = []
    for k in range(n):
        target = total * k / (n - 1)
        i = max(0, min(len(poly) - 2, next((m for m in range(len(arcs) - 1) if arcs[m + 1] >= target), len(arcs) - 2)))
        seg = arcs[i + 1] - arcs[i]
        t = (target - arcs[i]) / seg if seg > 1e-9 else 0
        res.append(poly[i].lerp(poly[i + 1], t))
    return res


curves = {x: strip_curve(x) for x in xs}
side_neck_z = max(p.z for p in curves[col_x[neck_cols]])
report['jacket']['side_neck_z'] = round(side_neck_z, 3)


def skin_hole_top():
    """The highest point down the breastbone where a ray from the front meets no front-facing skin (the body has no skin
    where older jackets always covered it): the V must stop above it."""
    trees = []
    for obj in [body] + ([head_obj] if head_obj else []):
        trees.append(BVHTree.FromPolygons([obj.matrix_world @ v.co for v in obj.data.vertices],
                                          [tuple(p.vertices) for p in obj.data.polygons]))
    z = side_neck_z - .03
    top = None
    while z > side_neck_z - .3:
        for x in (-.02, 0.0, .02):
            hits = [t.ray_cast(Vector((x, -1.0, z)), Vector((0, 1, 0)), 2.0) for t in trees]
            hits = [h for h in hits if h[0] is not None]
            if not hits:
                continue
            first = min(hits, key=lambda h: h[3])
            if first[1].y > 0:          # the first surface met faces away: the inside of the back
                return z
        z -= .005
    return top


hole_top = skin_hole_top()
v_bottom_z = side_neck_z - V_DEPTH
if hole_top is not None:
    v_bottom_z = max(v_bottom_z, hole_top + .02)
report['jacket'].update(v_bottom_z=round(v_bottom_z, 3), skin_hole_top=round(hole_top, 3) if hole_top else None)
lengths = {x: arc_lengths(c, closed=False)[1] for x, c in curves.items()}
STRIP_ROWS = max(8, int(round(max(lengths.values()) / STEP)) + 1)
if STRIP_ROWS % 2 == 0:
    STRIP_ROWS += 1


def neck_cut(x, curve):
    """Arc parameters (0..1) of the neckline on this column: front (V) and back, or None outside the opening."""
    if abs(x) >= neck_open - 1e-6:
        return None
    pts = curve
    arcs, total = arc_lengths(pts, closed=False)
    top_i = max(range(len(pts)), key=lambda i: pts[i].z)
    zf = side_neck_z - (side_neck_z - v_bottom_z) * (1 - abs(x) / neck_open)
    zb = side_neck_z - BACK_NECK_DROP - .02 * (1 - (abs(x) / neck_open) ** 2)

    def cross(z, front):
        idx = range(0, top_i) if front else range(len(pts) - 1, top_i, -1)
        for i in idx:
            j = i + 1 if front else i - 1
            a, b = pts[i], pts[j]
            if (a.z - z) * (b.z - z) <= 0 and a.z != b.z:
                t = (z - a.z) / (b.z - a.z)
                return (arcs[i] + (arcs[j] - arcs[i]) * t) / total
        return arcs[top_i] / total
    return cross(zf, True), cross(zb, False)


# Rows: every column has STRIP_ROWS nodes; the neck rows K_F..K_B sit on the neckline (front V and back) for the columns
# inside the opening, and gather round the shoulder top for the others, so the opening's edge is a clean row.
K_F = STRIP_ROWS // 2 - 2
K_B = STRIP_ROWS // 2 + 2
strip_nodes = {}
for x in xs:
    c = curves[x]
    arcs, total = arc_lengths(c, closed=False)
    cut = neck_cut(x, c)
    top_u = arcs[max(range(len(c)), key=lambda i: c[i].z)] / total
    if cut is None:
        w = .03 / total
        uf, ub = top_u - w, top_u + w
    else:
        uf, ub = cut
    us = []
    for k in range(STRIP_ROWS):
        if k <= K_F:
            us.append(uf * k / K_F)
        elif k <= K_B:
            us.append(uf + (ub - uf) * (k - K_F) / (K_B - K_F))
        else:
            us.append(ub + (1 - ub) * (k - K_B) / (STRIP_ROWS - 1 - K_B))

    def at(u):
        target = u * total
        i = max(0, min(len(c) - 2, next((m for m in range(len(arcs) - 1) if arcs[m + 1] >= target), len(arcs) - 2)))
        seg = arcs[i + 1] - arcs[i]
        t = (target - arcs[i]) / seg if seg > 1e-9 else 0
        return c[i].lerp(c[i + 1], t)
    strip_nodes[x] = [at(u) for u in us]

# Join the strips to the torso ring: node 0 = front ring vertex, last node = back ring vertex (fade the difference).
front_index = {x: j for j, x in enumerate(xs)}
back_index = {x: 2 * len(xs) + SIDE_SECTOR - 1 - j for j, x in enumerate(xs)}
for x in xs:
    nodes = strip_nodes[x]
    df = torso_rings_co[0][front_index[x]] - nodes[0]
    db = torso_rings_co[0][back_index[x]] - nodes[-1]
    n = len(nodes)
    for k in range(n):
        wf = 1 - smoothstep(k / (n * .35))
        wb = 1 - smoothstep((n - 1 - k) / (n * .35))
        nodes[k] = nodes[k] + df * wf + db * wb
# --- build the jacket mesh ------------------------------------------------------------------------------------------
jb = bmesh.new()
part_layer = jb.verts.layers.int.new('sleeve_ring')
torso_v = [[jb.verts.new(co) for co in torso_rings_co[r]] for r in jacket_rows]
for a, b in zip(torso_v, torso_v[1:]):
    for i in range(N):
        jb.faces.new((a[i], a[(i + 1) % N], b[(i + 1) % N], b[i]))
top = torso_v[0]
strip_v = {}
for x in xs:
    nodes = strip_nodes[x]
    col = [top[front_index[x]]] + [jb.verts.new(co) for co in nodes[1:-1]] + [top[back_index[x]]]
    strip_v[x] = col
neck_faces = 0
for xa, xb in zip(xs, xs[1:]):
    ca, cb = strip_v[xa], strip_v[xb]
    inside = abs(xa) <= neck_open + 1e-6 and abs(xb) <= neck_open + 1e-6
    for k in range(STRIP_ROWS - 1):
        if inside and K_F <= k < K_B:
            neck_faces += 1
            continue
        jb.faces.new((ca[k], cb[k], cb[k + 1], ca[k + 1]))

# --- sleeves ---------------------------------------------------------------------------------------------------------
sleeve_report = {}


def build_sleeve(side):
    sign = 1 if side == 'l' else -1
    x_edge = xs[-1] if side == 'l' else xs[0]
    col = strip_v[x_edge]
    j_front = front_index[x_edge]
    # Armhole loop: up the outer column (front -> over -> back), then the side sector back -> front at the armhole ring.
    if side == 'l':
        sector = [top[len(xs) - 1 + k] for k in range(1, SIDE_SECTOR + 1)]        # front edge -> back edge
        loop = col[:] + list(reversed(sector))
    else:
        sector = [top[(2 * len(xs) + SIDE_SECTOR - 1) + k] for k in range(1, SIDE_SECTOR + 1)]  # back edge -> front
        loop = col[:] + sector
    L = len(loop)
    shoulder = bone_head('upperarm_' + side)
    elbow = bone_head('lowerarm_' + side)
    wrist = bone_head('hand_' + side)
    arm_pts = arms[side]
    axis_pts = [shoulder, elbow, wrist]
    seg_len = [(elbow - shoulder).length, (wrist - elbow).length]
    total = sum(seg_len) - CUFF_ABOVE_WRIST

    def axis_at(s):
        if s <= seg_len[0]:
            return shoulder.lerp(elbow, s / seg_len[0]), (elbow - shoulder).normalized()
        t = min(1.0, (s - seg_len[0]) / seg_len[1])
        d0, d1 = (elbow - shoulder).normalized(), (wrist - elbow).normalized()
        blend = smoothstep((s - seg_len[0] + .05) / .1)
        return elbow.lerp(wrist, t), (d0.lerp(d1, blend)).normalized()
    loop_centre = sum((v.co for v in loop), Vector()) / L
    s0 = max(.0, (loop_centre - shoulder).dot((elbow - shoulder).normalized()))
    down = Vector((0, 0, -1))

    def frame(d):
        u = (down - d * down.dot(d)).normalized()     # toward the floor, across the arm
        w = d.cross(u).normalized()
        return u, w
    d0 = (elbow - shoulder).normalized()
    u0, w0 = frame(d0)
    phis = []
    for v in loop:
        q = v.co - loop_centre
        phis.append(math.atan2(q.dot(w0), q.dot(u0)))
    # unwrap so they run monotonically round
    for i in range(1, L):
        while phis[i] - phis[i - 1] > math.pi:
            phis[i] -= 2 * math.pi
        while phis[i] - phis[i - 1] < -math.pi:
            phis[i] += 2 * math.pi
    span = phis[-1] - phis[0]
    direction = 1 if span > 0 else -1
    even = [phis[0] + direction * 2 * math.pi * i / L for i in range(L)]
    rings = [loop]
    count = max(SLEEVE_RING_TRANSITION + 2, int((total - s0) / STEP))
    for k in range(1, count + 1):
        s = s0 + (total - s0) * k / count
        c, d = axis_at(s)
        u, w = frame(d)
        frac = (s - s0) / (total - s0)
        girth = SLEEVE_TOP_GIRTH + (SLEEVE_CUFF_GIRTH - SLEEVE_TOP_GIRTH) * frac
        R = girth / (2 * math.pi)
        near = [p for p in arm_pts if abs((p - c).dot(d)) < .015]
        reach = max(((p - c) - d * (p - c).dot(d)).length for p in near) if near else R * .6
        R = max(R, reach + .012)
        # The sleeve rests on top of the arm: its centre sits below the arm's.
        sag = max(0.0, R - reach - SLEEVE_TOP_EASE)
        centre = c + u * sag
        t_mix = smoothstep(k / SLEEVE_RING_TRANSITION)
        ring = []
        for i in range(L):
            phi = phis[i] * (1 - t_mix) + even[i] * t_mix
            p = centre + (u * math.cos(phi) + w * math.sin(phi)) * R
            if k <= SLEEVE_RING_TRANSITION:
                p = loop[i].co.lerp(p, t_mix)
            nv = jb.verts.new(p)
            nv[part_layer] = k
            ring.append(nv)
        rings.append(ring)
    for a, b in zip(rings, rings[1:]):
        for i in range(L):
            jb.faces.new((a[i], a[(i + 1) % L], b[(i + 1) % L], b[i]))
    sleeve_report[side] = {'loop': L, 'rings': len(rings), 'length_cm': round((total - s0) * 100, 1)}
    return rings


sleeve_rings = {s: build_sleeve(s) for s in 'lr'}
report['sleeves'] = sleeve_report
bmesh.ops.remove_doubles(jb, verts=jb.verts[:], dist=1e-5)
relax(jb, 10)
# The armhole is a loop with corners (the shoulder strip's last column meets the side sector square at the back and
# front): round them, relaxing a band ARMHOLE_RINGS rings each side of the seam a while longer.
_seam = {v for v in jb.verts if v[part_layer] == 0 and any(e.other_vert(v)[part_layer] > 0 for e in v.link_edges)}
_band = set(_seam)
for _ in range(ARMHOLE_RINGS):
    _band |= {e.other_vert(v) for v in _band for e in v.link_edges}
relax(jb, ARMHOLE_RELAX, pinned=lambda v: v not in _band)


def clear_body(bmx, clearance, rounds=3):
    """Every vertex at least `clearance` off the skin (body and head, rest pose), pushed out along the skin's normal.
    The panels are cut with ease, but the relax passes shrink a convex bulge, and a MetaHuman body's pecs and shoulder
    blades are sharper than the suite scans': the jacket sat up to 4.5 cm inside them. A vertex already clear is left
    where it is (no inflating); a light relax between rounds keeps the pushed area smooth."""
    skin = [o for o in (body, head_obj) if o is not None]
    verts, tris, off = [], [], 0
    for o in skin:
        me = o.data
        me.calc_loop_triangles()
        verts += [o.matrix_world @ v.co for v in me.vertices]
        tris += [tuple(i + off for i in t.vertices) for t in me.loop_triangles]
        off += len(me.vertices)
    tree = BVHTree.FromPolygons(verts, tris, all_triangles=True)
    moved = 0
    for r in range(rounds):
        touched = set()
        for v in bmx.verts:
            loc, n, _, _ = tree.find_nearest(v.co)
            if loc is None:
                continue
            d = (v.co - loc).dot(n)
            if d < clearance:
                v.co += n * (clearance - d)
                touched.add(v)
        moved = max(moved, len(touched))
        if r < rounds - 1 and touched:
            near = set(touched) | {e.other_vert(v) for v in touched for e in v.link_edges}
            relax(bmx, 1, pinned=lambda v: v not in near, factor=.25)
    return moved


report['jacket']['cleared_vertices'] = clear_body(jb, .012)

# --- skirt mesh: rings from just above the belt to the hem, side slits ----------------------------------------------
sb = bmesh.new()
slit_rows = {r for r in skirt_rows if torso_z[r] < hem_z + SLIT - 1e-6}
side_cols = {len(xs) - 1 + (SIDE_SECTOR + 1) // 2, 2 * len(xs) + SIDE_SECTOR - 1 + (SIDE_SECTOR + 1) // 2}
skirt_v = []
for r in skirt_rows:
    ring = [sb.verts.new(co) for co in torso_rings_co[r]]
    skirt_v.append(ring)
dup = {}
for ri, r in enumerate(skirt_rows):
    for c in side_cols:
        # a slit row's side vertex is cut in two (the slit's edges meet but are not joined); the row above the slit
        # top keeps it whole
        if r in slit_rows:
            dup[(ri, c)] = sb.verts.new(skirt_v[ri][c].co)
for ri in range(len(skirt_rows) - 1):
    a, b = skirt_v[ri], skirt_v[ri + 1]
    for i in range(N):
        i2 = (i + 1) % N
        va, vb, vc, vd = a[i], a[i2], b[i2], b[i]
        # faces right of a side seam column take its duplicate where the row is slit
        if i in side_cols:
            if (ri, i) in dup:
                va = dup[(ri, i)]
            if (ri + 1, i) in dup:
                vd = dup[(ri + 1, i)]
        sb.faces.new((va, vb, vc, vd))
report['skirt'] = {'rows': len(skirt_rows), 'slit_rows': len(slit_rows)}
relax(sb, 3)


# --- normals outward, UVs --------------------------------------------------------------------------------------------
def finish_mesh(bmx, name):
    bmesh.ops.recalc_face_normals(bmx, faces=bmx.faces[:])
    flipped = face_outward(bmx, body)
    mesh = bpy.data.meshes.new(name)
    bmx.to_mesh(mesh)
    for poly in mesh.polygons:
        poly.use_smooth = True
    return mesh, flipped


def weave_uvs(mesh, chart):
    """UVWeave: metres / 5 cm on a flattening of each panel (chart(p) -> (u, v, period) in metres); UVMap: metres."""
    weave = mesh.uv_layers.new(name='UVWeave')
    plain = mesh.uv_layers.new(name='UVMap')
    for poly in mesh.polygons:
        raw = [(li, chart(mesh.vertices[mesh.loops[li].vertex_index].co, li)) for li in poly.loop_indices]
        period = raw[0][1][2]
        us = [c[1][0] for c in raw]
        if max(us) - min(us) > period / 2:   # wrapped across the chart's seam
            raw = [(li, (u + period if u < min(us) + period / 2 else u, v, pd)) for li, (u, v, pd) in raw]
        corners = [(li, (u, v)) for li, (u, v, _) in raw]
        for li, (u, v) in corners:
            weave.data[li].uv = (u / .05, v / .05)
            plain.data[li].uv = (u, v)
    weave.active_render = True
    mesh.uv_layers.active = weave


def round_chart(centre_y, radius):
    def chart(p, li=None):
        a = math.atan2(p.x, -(p.y - centre_y))
        return (a % (2 * math.pi)) * radius, p.z, 2 * math.pi * radius
    return chart


def jacket_chart(mesh):
    rings = mesh.attributes['sleeve_ring'].data
    torso = round_chart(cy0, .2)
    loops = mesh.loops

    def chart(p, li):
        if rings[loops[li].vertex_index].value == 0:
            return torso(p)
        s = 'l' if p.x > 0 else 'r'
        sh, el = bone_head('upperarm_' + s), bone_head('lowerarm_' + s)
        d = (el - sh).normalized()
        u = (Vector((0, 0, -1)) - d * -d.z).normalized()
        w = d.cross(u)
        q = p - sh
        a = math.atan2(q.dot(w), q.dot(u))
        return (a % (2 * math.pi)) * .065 + (5.0 if s == 'l' else 7.0), q.dot(d), 2 * math.pi * .065
    return chart


pants_mesh, pf = finish_mesh(bm, 'Pants_Pattern')
weave_uvs(pants_mesh, round_chart(seat_centre_y, .16))
jacket_mesh, jf = finish_mesh(jb, 'Jacket_Pattern')
weave_uvs(jacket_mesh, jacket_chart(jacket_mesh))
skirt_mesh, sf = finish_mesh(sb, 'Skirt_Pattern')
weave_uvs(skirt_mesh, round_chart(cy0, .2))
report['normals_flipped'] = [pf, jf, sf]


# --- skin weights ----------------------------------------------------------------------------------------------------
def body_weight_tree(samples_from):
    pts, tris, wts = [], [], []
    for obj, keep in samples_from:
        obj.data.calc_loop_triangles()
        names = {g.index: g.name for g in obj.vertex_groups}
        base = len(pts)
        vw = []
        for v in obj.data.vertices:
            vw.append({names[g.group]: g.weight for g in v.groups if names[g.group] in bone_names and g.weight > 0})
        pts += [obj.matrix_world @ v.co for v in obj.data.vertices]
        wts += vw
        for t in obj.data.loop_triangles:
            if keep(t, vw):
                tris.append(tuple(base + i for i in t.vertices))
    return BVHTree.FromPolygons(pts, tris, all_triangles=True), pts, tris, wts


def dominant_cat(ws):
    return category(max(ws, key=ws.get)) if ws else 'none'


def keep_cats(cats):
    return lambda t, vw: all(dominant_cat(vw[i]) in cats for i in t.vertices)


def weights_from(tree_info, mesh, smooth_passes, cap=4):
    tree, pts, tris, wts = tree_info
    out = []
    for v in mesh.vertices:
        hit, _, face, _ = tree.find_nearest(v.co)
        a, b, c = (pts[i] for i in tris[face])
        v0, v1, v2 = b - a, c - a, hit - a
        d00, d01, d11, d20, d21 = v0.dot(v0), v0.dot(v1), v1.dot(v1), v2.dot(v0), v2.dot(v1)
        den = d00 * d11 - d01 * d01 or 1e-12
        wb, wc = (d11 * d20 - d01 * d21) / den, (d00 * d21 - d01 * d20) / den
        mix = defaultdict(float)
        for i, f in zip(tris[face], (max(0, 1 - wb - wc), max(0, wb), max(0, wc))):
            for name, w in wts[i].items():
                mix[name] += w * f
        out.append(mix)
    return smooth_weights(mesh, out, smooth_passes, cap)


def smooth_weights(mesh, weights, passes, cap=4, fixed=()):
    links = defaultdict(list)
    for e in mesh.edges:
        links[e.vertices[0]].append(e.vertices[1])
        links[e.vertices[1]].append(e.vertices[0])
    for _ in range(passes):
        new = []
        for i, mix in enumerate(weights):
            if i in fixed or not links[i]:
                new.append(mix)
                continue
            blend = defaultdict(float)
            for n, w in mix.items():
                blend[n] += .5 * w
            for j in links[i]:
                for n, w in weights[j].items():
                    blend[n] += .5 * w / len(links[i])
            new.append(blend)
        weights = new
    final = []
    for mix in weights:
        top = sorted(((w, n) for n, w in mix.items() if w > 1e-4), reverse=True)[:cap]
        s = sum(w for w, _ in top) or 1
        final.append({n: w / s for w, n in top})
    return final


every = [(body, lambda t, vw: True)] + ([(head_obj, lambda t, vw: True)] if head_obj else [])
trunk_legs = [(body, keep_cats({'trunk', 'leg_l', 'leg_r'}))]
pants_weights = weights_from(body_weight_tree(trunk_legs), pants_mesh, 8)
# Jacket: torso and strips from the trunk (and shoulder skin of the head mesh); sleeves from their arm, blending into
# the trunk over the armhole rings.
jacket_tree_trunk = body_weight_tree([(body, keep_cats({'trunk', 'arm_l', 'arm_r'}))] +
                                     ([(head_obj, lambda t, vw: True)] if head_obj else []))
arm_trees = {s: body_weight_tree([(body, keep_cats({'arm_' + s}))]) for s in 'lr'}
jacket_weights = weights_from(jacket_tree_trunk, jacket_mesh, 0, cap=8)
ring_of = [d.value for d in jacket_mesh.attributes['sleeve_ring'].data]
for i, v in enumerate(jacket_mesh.vertices):
    s = 'l' if v.co.x > 0 else 'r'
    t = smoothstep(ring_of[i] / (SLEEVE_RING_TRANSITION + 1))
    if t <= 0:
        continue
    tree, pts, tris, wts = arm_trees[s]
    hit, _, face, _ = tree.find_nearest(v.co)
    mix = defaultdict(float)
    for k in tris[face]:
        for n, w in wts[k].items():
            mix[n] += w / 3
    blend = defaultdict(float)
    for n, w in jacket_weights[i].items():
        blend[n] += w * (1 - t)
    total = sum(mix.values()) or 1
    for n, w in mix.items():
        blend[n] += w / total * t
    jacket_weights[i] = blend
jacket_weights = smooth_weights(jacket_mesh, jacket_weights, JACKET_WEIGHT_SMOOTH)
# Round the armhole seam the torso's nearest-skin weights (scapula, back of the armpit) jump between neighbours, and the
# sleeve hands over to the arm: in a guard the arm swings forward and those jumps tore the back of the shoulder open.
# Smooth only that band (ARMHOLE_RINGS rings each side of the seam), everything else held.
_links = defaultdict(list)
for e in jacket_mesh.edges:
    _links[e.vertices[0]].append(e.vertices[1])
    _links[e.vertices[1]].append(e.vertices[0])
band = {i for i, r in enumerate(ring_of) if r == 0 and any(ring_of[j] > 0 for j in _links[i])}
front = set(band)
for _ in range(ARMHOLE_RINGS):
    front = {j for i in front for j in _links[i] if j not in band}
    band |= front
jacket_weights = smooth_weights(jacket_mesh, jacket_weights, ARMHOLE_SMOOTH,
                                fixed={i for i in range(len(jacket_mesh.vertices)) if i not in band})
report['armhole_band_vertices'] = len(band)
jacket_mesh.attributes.remove(jacket_mesh.attributes['sleeve_ring'])

# Skirt: the trousers' weights right under it (both then move alike), pelvis at the band.
pants_tree = BVHTree.FromPolygons([v.co for v in pants_mesh.vertices], [tuple(p.vertices) for p in pants_mesh.polygons])
skirt_weights = []
for v in skirt_mesh.vertices:
    _, _, face, _ = pants_tree.find_nearest(v.co)
    mix = defaultdict(float)
    poly = pants_mesh.polygons[face]
    for i in poly.vertices:
        for n, w in pants_weights[i].items():
            mix[n] += w / len(poly.vertices)
    pel = 1 - smoothstep((belt_low - v.co.z) / .06)
    blend = defaultdict(float)
    blend['pelvis'] += pel
    total = sum(mix.values()) or 1
    for n, w in mix.items():
        blend[n] += (1 - pel) * w / total
    skirt_weights.append(blend)
skirt_weights = smooth_weights(skirt_mesh, skirt_weights, 3)


# --- collar band round the neck opening ------------------------------------------------------------------------------
def collar_mesh():
    """The band: from the neck opening's edge outward across the jacket, COLLAR_WIDTH wide, COLLAR_LIFT proud."""
    jm = jacket_mesh
    jm.calc_loop_triangles()
    jtree = BVHTree.FromPolygons([v.co for v in jm.vertices], [tuple(t.vertices) for t in jm.loop_triangles], all_triangles=True)
    # opening edge: front row K_F across the inside columns (right to left), side column segments, back row K_B
    inside = [x for x in xs if abs(x) <= neck_open + 1e-6]
    edge = []
    edge += [strip_nodes[x][K_F] for x in inside]                       # V: right side neck -> bottom -> left
    xl = inside[-1]
    edge += [strip_nodes[xl][k] for k in range(K_F + 1, K_B)]           # left side of the opening, front -> back
    edge += [strip_nodes[x][K_B] for x in reversed(inside)]             # back neckline, left -> right
    xr = inside[0]
    edge += [strip_nodes[xr][k] for k in range(K_B - 1, K_F, -1)]       # right side, back -> front
    # resample evenly round the closed loop
    pts = edge + [edge[0]]
    arcs, total = arc_lengths(pts, closed=False)
    n = max(48, int(total / .012))
    loop = [pts[0]]
    for k in range(1, n):
        target = total * k / n
        i = next(m for m in range(len(arcs) - 1) if arcs[m + 1] >= target)
        seg = arcs[i + 1] - arcs[i]
        loop.append(pts[i].lerp(pts[i + 1], (target - arcs[i]) / seg if seg > 1e-9 else 0))
    centre = sum(loop, Vector()) / len(loop)
    cb = bmesh.new()
    rows = []
    across = 4
    for i, p in enumerate(loop):
        tangent = (loop[(i + 1) % n] - loop[i - 1]).normalized()
        _, normal, _, _ = jtree.find_nearest(p)
        if normal.dot(Vector((p.x - centre.x, p.y - centre.y, 0))) < 0 and abs(normal.z) < .7:
            normal = -normal
        out = normal.cross(tangent).normalized()
        if out.dot(p - centre) < 0:
            out = -out
        row = []
        for k in range(across + 1):
            q = p + out * (COLLAR_WIDTH * k / across)
            hit, nrm, _, _ = jtree.find_nearest(q)
            if hit is not None:
                if nrm.dot(normal) < 0:
                    nrm = -nrm
                q = hit + nrm * (COLLAR_LIFT + .001 * (1 - k / across))
            if k == 0:
                q += normal * .002
            row.append(cb.verts.new(q))
        rows.append(row)
    # even out the band along its length (the jacket under it is not perfectly smooth)
    for _ in range(6):
        cos = [[v.co.copy() for v in r] for r in rows]
        for i in range(n):
            for k in range(1, across + 1):
                rows[i][k].co = (cos[i - 1][k] + cos[i][k] * 2 + cos[(i + 1) % n][k]) / 4
    for i in range(n):
        a, b = rows[i], rows[(i + 1) % n]
        for k in range(across):
            cb.faces.new((a[k], b[k], b[k + 1], a[k + 1]))
    bmesh.ops.recalc_face_normals(cb, faces=cb.faces[:])
    mesh = bpy.data.meshes.new('Jacket_Collar_Pattern')
    cb.to_mesh(mesh)
    cb.free()
    for poly in mesh.polygons:
        poly.use_smooth = True
    # band UVs: along the band, across it
    weave = mesh.uv_layers.new(name='UVWeave')
    plain = mesh.uv_layers.new(name='UVMap')
    for poly in mesh.polygons:
        for li in poly.loop_indices:
            vi = mesh.loops[li].vertex_index
            i, k = divmod(vi, across + 1)
            u, v = total * i / n, COLLAR_WIDTH * k / across
            if poly.index // across == n - 1 and i == 0:
                u = total
            weave.data[li].uv = (u / .05, v / .05)
            plain.data[li].uv = (u, v)
    weave.active_render = True
    mesh.uv_layers.active = weave
    # Where the opening's edge folds back on itself (the back of a tall, narrow neck) band points can land on top of one
    # another: a degenerate triangle Unreal's cloth refuses ("Failed to generate clothing sim mesh due to degenerate
    # triangle"). Weld points closer than a millimetre (the UVs, per corner, survive) and drop what collapses.
    wb = bmesh.new()
    wb.from_mesh(mesh)
    bmesh.ops.remove_doubles(wb, verts=wb.verts[:], dist=.001)
    bmesh.ops.dissolve_degenerate(wb, edges=wb.edges[:], dist=.0005)
    wb.to_mesh(mesh)
    wb.free()
    # weights: the jacket's under each band point
    weights = []
    for v in mesh.vertices:
        _, _, ti, _ = jtree.find_nearest(v.co)
        tri = jm.loop_triangles[ti]
        mix = defaultdict(float)
        for i in tri.vertices:
            for nme, w in jacket_weights[i].items():
                mix[nme] += w / 3
        weights.append(mix)
    return mesh, smooth_weights(mesh, weights, 1), n


collar, collar_weights, collar_n = collar_mesh()
report['collar'] = {'samples': collar_n}

# =====================================================================================================================
# swap into the fighter's objects
# =====================================================================================================================
rig.data.pose_position = pose_position


def collar_material():
    m = bpy.data.materials.get('Dobok_Collar')
    if m:
        return m
    src = bpy.data.materials.get('Belt_Black_Woven')
    m = src.copy() if src else bpy.data.materials.new('Dobok_Collar')
    m.name = 'Dobok_Collar'
    return m


def install(obj, mesh, weights, pins=None, materials=None):
    old = obj.data
    for g in list(obj.vertex_groups):
        obj.vertex_groups.remove(g)
    if old.shape_keys:
        pass
    obj.data = mesh
    for m in (materials if materials is not None else old.materials):
        mesh.materials.append(m)
    groups = {}
    for i, mix in enumerate(weights):
        for n, w in mix.items():
            if w > 1e-4:
                if n not in groups:
                    groups[n] = obj.vertex_groups.new(name=n)
                groups[n].add([i], min(1.0, w), 'REPLACE')
    for name, fn in (pins or {}).items():
        g = obj.vertex_groups.new(name=name)
        for v in mesh.vertices:
            w = fn(v)
            if w > 0:
                g.add([v.index], w, 'REPLACE')
    if old.users == 0:
        bpy.data.meshes.remove(old)
    return len(groups)


pants = bpy.data.objects['Pants']
jacket = bpy.data.objects['Jacket']
dobok_mat = [m for m in jacket.data.materials if m] or [bpy.data.materials['Dobok_White_Cotton']]
waist_pin = lambda v: 1.0 if v.co.z > waist_z - .035 else 0.0
report['groups'] = {
    'Pants': install(pants, pants_mesh, pants_weights, {'LiveCloth_Pin': lambda v: 1 - smoothstep((waist_z - .05 - v.co.z) / .2),
                                                        'Drape_Waistband': waist_pin}),
    'Jacket': install(jacket, jacket_mesh, jacket_weights, {'LiveCloth_Pin': lambda v: 1.0}, dobok_mat)}
skirt_obj = bpy.data.objects.get('Jacket_Skirt') or bpy.data.objects.get('Jacket_Back')
if skirt_obj is None:
    skirt_obj = bpy.data.objects.new('Jacket_Skirt', bpy.data.meshes.new('tmp'))
    for c in jacket.users_collection:
        c.objects.link(skirt_obj)
    skirt_obj.modifiers.new('Waist attachment', 'ARMATURE').object = rig
skirt_obj.name = 'Jacket_Skirt'
skirt_top = torso_z[skirt_rows[0]]
report['groups']['Jacket_Skirt'] = install(skirt_obj, skirt_mesh, skirt_weights,
                                           {'LiveCloth_Pin': lambda v: max(0.0, min(1.0, (v.co.z - (skirt_top - .05)) / .04))},
                                           dobok_mat)
removed = []
for name in ('Jacket_Front_Left', 'Jacket_Front_Right', 'SIM_Jacket_Back_Collider', 'SIM_Jacket_Front_Left_Collider',
             'SIM_Jacket_Front_Right_Collider'):
    obj = bpy.data.objects.get(name)
    if obj:
        bpy.data.objects.remove(obj, do_unlink=True)
        removed.append(name)
report['removed'] = removed
old_collar = bpy.data.objects.get('Jacket_Collar')
if old_collar:
    old_mesh = old_collar.data
    bpy.data.objects.remove(old_collar, do_unlink=True)
    if old_mesh.users == 0:
        bpy.data.meshes.remove(old_mesh)
collar_obj = bpy.data.objects.new('Jacket_Collar', collar)
for c in jacket.users_collection:
    c.objects.link(collar_obj)
arm = collar_obj.modifiers.new('Deform', 'ARMATURE')
arm.object = rig
solid = collar_obj.modifiers.new('Collar thickness', 'SOLIDIFY')
solid.thickness, solid.offset = .003, 1.0
report['groups']['Jacket_Collar'] = install(collar_obj, collar, collar_weights, None, [collar_material()])
# The collar follows the jacket's visibility (its drivers: worn, style 0).
if jacket.animation_data:
    for d in jacket.animation_data.drivers:
        if d.data_path in ('hide_render', 'hide_viewport'):
            nd = collar_obj.driver_add(d.data_path)
            nd.driver.type = d.driver.type
            for var in d.driver.variables:
                nv = nd.driver.variables.new()
                nv.name, nv.type = var.name, var.type
                for ti, t in enumerate(var.targets):
                    nv.targets[ti].id_type = t.id_type
                    nv.targets[ti].id = t.id
                    nv.targets[ti].data_path = t.data_path
            nd.driver.expression = d.driver.expression
# Old pants proxies used by the belt's Blender cloth: refresh the collider's shape to the new trousers.
sim = bpy.data.objects.get('SIM_Pants_Collider')
if sim:
    sim_old = sim.data
    sim.data = pants_mesh.copy()
    for g in list(sim.vertex_groups):
        sim.vertex_groups.remove(g)
    for g in pants.vertex_groups:
        ng = sim.vertex_groups.new(name=g.name)
    for v in pants.data.vertices:
        for g in v.groups:
            sim.vertex_groups[pants.vertex_groups[g.group].name].add([v.index], g.weight, 'REPLACE')
    if sim_old.users == 0:
        bpy.data.meshes.remove(sim_old)
for name in ('Pants', 'Jacket', 'Jacket_Skirt', 'Jacket_Collar'):
    o = bpy.data.objects[name]
    report.setdefault('vertices', {})[name] = len(o.data.vertices)


# --- the body's coverage masks: skin the new garments always cover is not drawn (it cannot poke through them) ----------
def body_coverage(group_name, garments, erode, reach=.16):
    rig.data.pose_position = 'REST'
    bpy.context.view_layer.update()
    verts, tris = [], []
    for g in garments:
        me = g.data
        me.calc_loop_triangles()
        base = len(verts)
        verts += [g.matrix_world @ v.co for v in me.vertices]
        tris += [tuple(base + i for i in t.vertices) for t in me.loop_triangles]
    tree = BVHTree.FromPolygons(verts, tris, all_triangles=True)
    mw = body.matrix_world
    nm = mw.to_3x3().inverted().transposed()
    covered = set()
    for v in body.data.vertices:
        p = mw @ v.co
        n = (nm @ v.normal).normalized()
        if tree.ray_cast(p + n * .001, n, reach)[0] is not None:
            covered.add(v.index)
    links = defaultdict(list)
    for e in body.data.edges:
        links[e.vertices[0]].append(e.vertices[1])
        links[e.vertices[1]].append(e.vertices[0])
    for _ in range(erode):
        covered = {i for i in covered if all(j in covered for j in links[i])}
    group = body.vertex_groups.get(group_name) or body.vertex_groups.new(name=group_name)
    group.remove(list(range(len(body.data.vertices))))
    group.add(sorted(covered), 1.0, 'REPLACE')
    rig.data.pose_position = pose_position
    return len(covered)


report['body_coverage'] = {
    'CoveredBy_Jacket': body_coverage('CoveredBy_Jacket', [jacket, skirt_obj], 2),
    'CoveredBy_Pants': body_coverage('CoveredBy_Pants', [pants], 2)}
print('PATTERN DOBOK DONE', json.dumps(report), flush=True)
if OUT:
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / 'dobok_report.json').write_text(json.dumps(report, indent=1))
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(OUT / 'Candidate.blend'), compress=True)
result = report
