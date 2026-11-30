"""Match fighters: skin the chest protector with the jacket's own weights, so it moves with the jacket it is worn over.

    blender.exe -b <Match/<Kind>_<Sex>/Candidate.blend> -P skin_protector_to_jacket.py -- [--save]

The protector used to ride the spine alone while the jacket under it follows the clavicles, shoulders and upper arms.
In a hands-up guard the shoulders rise and roll forward, the jacket moves and the protector does not: the jacket left
around the protector's edges pokes through it, and the jacket hidden under it (hide_covered_layers.py) opens as holes
at the yoke, armholes and back of the shoulders. Blending a few edge rows between the two did not converge.

Here every protector part (shell, yoke, bindings, stitching, lacing, loops; both styles) takes, per vertex, the bone
weights of the nearest point on the jacket's torso (sleeves left out, so the armholes do not follow the arm), read at
rest. All parts sample the same weight field, so parts that touch stay together, and the protector keeps its offset
over the jacket in any pose, so neither the jacket nor its masked holes can show. Weights are cut to the 4 strongest
bones and normalised here (the FBX export keeps 4 per vertex; capping here keeps touching parts identical).
The protector's hip-driven hem keys (fit_protector_hip_lift.py) are shape keys and stay as they are.
Run after refine_match_weights.py (it changes the jacket's weights); build_match_fighters.sh does.
"""
import json
import math
import sys

import bpy
from mathutils.bvhtree import BVHTree
from mathutils.kdtree import KDTree

SAVE = '--save' in sys.argv
PROTECTOR = ('Quilted_Lace_Back__', 'Smooth_Buckle_Back__')
ARM = ('upperarm', 'lowerarm', 'hand')
SLEEVE_ARM_WEIGHT = .7     # a jacket face whose vertices average more arm weight than this is sleeve, not torso
MAX_INFLUENCES = 4

rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE' and o.name.startswith('RIG_Body_'))
bones = {b.name for b in rig.data.bones if b.use_deform}
jacket = bpy.data.objects['Jacket']
parts = [o for o in bpy.data.objects if o.type == 'MESH' and o.name.startswith(PROTECTOR)]


def world_matrix(obj):
    # Hidden objects can carry a stale matrix_world; build it from the parent chain.
    return (obj.parent.matrix_world @ obj.matrix_parent_inverse @ obj.matrix_basis) if obj.parent else obj.matrix_world


pose_position = rig.data.pose_position
rig.data.pose_position = 'REST'
bpy.context.view_layer.update()

# Jacket bone weights per vertex.
jm = jacket.data
names = {g.index: g.name for g in jacket.vertex_groups if g.name in bones}
jw = [{names[g.group]: g.weight for g in v.groups if g.group in names and g.weight > 0} for v in jm.vertices]
jworld = world_matrix(jacket)
jco = [jworld @ v.co for v in jm.vertices]

# Torso triangles only.
jm.calc_loop_triangles()
tris = []
for t in jm.loop_triangles:
    arm = sum(sum(w for b, w in jw[i].items() if b.startswith(ARM)) for i in t.vertices) / 3
    if arm <= SLEEVE_ARM_WEIGHT:
        tris.append(tuple(t.vertices))
tree = BVHTree.FromPolygons(jco, tris, all_triangles=True)

# A foam shell bends smoothly: the jacket's corrective helpers (pec, lat, scapula, shoulder-out) fold into the bone they
# ride on, the thighs (the jacket's lowest rows) into the pelvis (the hem's own hip keys lift it), and the weight field
# is blurred over the torso surface so neighbouring panels cannot wrinkle against each other.
FOLD = {'clavicle_out_l': 'clavicle_l', 'clavicle_scap_l': 'clavicle_l', 'clavicle_pec_l': 'clavicle_l',
        'clavicle_out_r': 'clavicle_r', 'clavicle_scap_r': 'clavicle_r', 'clavicle_pec_r': 'clavicle_r',
        'spine_04_latissimus_l': 'spine_04', 'spine_04_latissimus_r': 'spine_04', 'thigh_l': 'pelvis', 'thigh_r': 'pelvis'}
folded = []
for w in jw:
    f = {}
    for b, x in w.items():
        b = FOLD.get(b, b)
        f[b] = f.get(b, 0.0) + x
    folded.append(f)
torso = sorted({i for t in tris for i in t})
kd = KDTree(len(torso))
for i in torso:
    kd.insert(jco[i], i)
kd.balance()
BLUR = .035   # m, Gaussian sigma; samples out to 2 sigma
jw = list(folded)
for i in torso:
    acc, total = {}, 0.0
    for _co, j, d in kd.find_range(jco[i], 2 * BLUR):
        g = math.exp(-.5 * (d / BLUR) ** 2)
        total += g
        for b, x in folded[j].items():
            acc[b] = acc.get(b, 0.0) + x * g
    jw[i] = {b: x / total for b, x in acc.items()}


def barycentric(p, a, b, c):
    v0, v1, v2 = b - a, c - a, p - a
    d00, d01, d11, d20, d21 = v0.dot(v0), v0.dot(v1), v1.dot(v1), v2.dot(v0), v2.dot(v1)
    den = d00 * d11 - d01 * d01
    if abs(den) < 1e-12:
        return 1.0, 0.0, 0.0
    v = (d11 * d20 - d01 * d21) / den
    w = (d00 * d21 - d01 * d20) / den
    u = 1.0 - v - w
    # The nearest point lies on the triangle; clamp rounding.
    u, v, w = max(u, 0.0), max(v, 0.0), max(w, 0.0)
    s = u + v + w
    return u / s, v / s, w / s


def sample(p):
    """Protector weights at world point p: the blurred torso field at the nearest torso point, 4 strongest, normalised."""
    loc, _normal, index, dist = tree.find_nearest(p)
    tri = tris[index]
    acc = {}
    for i, f in zip(tri, barycentric(loc, *(jco[i] for i in tri))):
        for b, w in jw[i].items():
            acc[b] = acc.get(b, 0.0) + w * f
    return acc, dist


def capped(acc):
    top = sorted(acc.items(), key=lambda x: -x[1])[:MAX_INFLUENCES]
    total = sum(w for _, w in top) or 1.0
    return {b: w / total for b, w in top if w / total > 1e-4}


def write_weights(obj, targets):
    """targets: {vertex index: {bone: weight}}; those vertices' bone weights are replaced, the rest kept."""
    index = list(targets)
    for g in obj.vertex_groups:
        if g.name in bones:
            g.remove(index)
    for vi, t in targets.items():
        for b, w in t.items():
            g = obj.vertex_groups.get(b) or obj.vertex_groups.new(name=b)
            g.add([vi], w, 'REPLACE')


report = {}
for obj in parts:
    world = world_matrix(obj)
    targets, far = {}, 0.0
    for v in obj.data.vertices:
        acc, dist = sample(world @ v.co)
        far = max(far, dist)
        targets[v.index] = capped(acc)
    for g in list(obj.vertex_groups):
        if g.name in bones:
            obj.vertex_groups.remove(g)
    write_weights(obj, targets)
    report[obj.name] = {'vertices': len(obj.data.vertices), 'bones': sorted({b for t in targets.values() for b in t}),
                        'farthest_cm': round(far * 100, 1)}

# The jacket and collar under the protector (hide_covered_layers.py's hidden set, and the margin rows it leaves drawn
# under the protector's edges) take the protector's weights, so nothing under it can move out through it: near the
# armpit the jacket follows the upper arm, which the protector (torso only) does not. Past the margin the weights blend
# back to the garment's own over BLEND_RINGS edge rings.
GLUE_RINGS, BLEND_RINGS = 1, 2   # narrow: with the deep armholes most of a wider band was visible jacket, sheared into folds
MAX_ISLAND = 30   # vertices; Jacket only (the collar's small drawn pieces sit above the neck opening)
for name in ('Jacket', 'Jacket_Collar'):
    obj = bpy.data.objects.get(name)
    hidden = obj and obj.vertex_groups.get('HiddenUnder_OuterLayer')
    if hidden is None:
        continue
    mesh, world = obj.data, world_matrix(obj)
    own_names = {g.index: g.name for g in obj.vertex_groups if g.name in bones}
    links = {v.index: [] for v in mesh.vertices}
    for e in mesh.edges:
        a, b = e.vertices
        links[a].append(b)
        links[b].append(a)
    hid = {v.index for v in mesh.vertices if any(g.group == hidden.index and g.weight > .5 for g in v.groups)}
    # The mask's ray test leaves a few small drawn islands inside the hidden area (waist front, shoulder tops); they are
    # under the protector, so hide them too.
    seen, filled = set(), 0
    for v in mesh.vertices:
        if v.index in hid or v.index in seen:
            continue
        stack, comp = [v.index], []
        seen.add(v.index)
        while stack:
            i = stack.pop()
            comp.append(i)
            for j in links[i]:
                if j not in hid and j not in seen:
                    seen.add(j)
                    stack.append(j)
        if name == 'Jacket' and len(comp) < MAX_ISLAND:
            hidden.add(comp, 1.0, 'REPLACE')
            hid.update(comp)
            filled += len(comp)
    ring = dict.fromkeys(hid, 0)
    front = set(ring)
    for k in range(1, GLUE_RINGS + BLEND_RINGS + 1):
        front = {j for i in front for j in links[i] if j not in ring}
        for j in front:
            ring[j] = k
    targets = {}
    for vi, k in ring.items():
        t = 1.0 if k <= GLUE_RINGS else 1.0 - (k - GLUE_RINGS) / (BLEND_RINGS + 1)
        glue, _ = sample(world @ mesh.vertices[vi].co)
        glue = capped(glue)
        own = {own_names[g.group]: g.weight for g in mesh.vertices[vi].groups if g.group in own_names}
        mix = {b: t * glue.get(b, 0.0) + (1 - t) * own.get(b, 0.0) for b in set(glue) | set(own)}
        targets[vi] = capped(mix)
    write_weights(obj, targets)
    report[name] = {'islands_hidden': filled, 'glued': sum(1 for k in ring.values() if k <= GLUE_RINGS), 'blended': sum(1 for k in ring.values() if k > GLUE_RINGS)}

rig.data.pose_position = pose_position
print('PROTECTOR SKINNED', json.dumps(report), flush=True)
if SAVE:
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_mainfile(compress=True)
