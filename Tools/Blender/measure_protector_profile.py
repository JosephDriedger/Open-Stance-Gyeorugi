"""Measure each match body's chest protector as stacked slices, for the game's arm-on-protector contact.

    blender.exe -b --factory-startup --python-exit-code 1 -P measure_protector_profile.py [-- <Kind>_<Sex>[=<blend>] ...]

For every Resources/Models/FinalRefinement/Match/<Kind>_<Sex>/Candidate.blend, at rest. The torso frame is built from
bone positions only, so it reads the same in Blender and in Unreal whatever the bone axes:
  - origin: spine_04
  - Up: from spine_03 to spine_05
  - Lateral: from clavicle_l to clavicle_r, made square to Up
  - Forward: square to both, pointing away from the protector's back lacing
The worn protector's padded shell is cut into SLICES bands along Up. Each band gives its height and the shell's outer
radius from the spine axis in BINS directions, counter-clockwise from Lateral towards Forward, in cm; 0 means no shell
there (the back opening, the armholes, a hem that is front only). Also measured: the jacket sleeve's mean radius around
the upper arm and around the forearm, and the jacket's shoulder-fold reference directions
(add_jacket_shoulder_correctives.py).

Writes Saved/Logs/protector_profile.json and the game's table, Source/OpenStance/Private/Combat/OpenStanceProtectorProfiles.cpp
(used by OpenStanceFighterAnimInstance.cpp).
"""
import json
import math
import sys
from pathlib import Path

import bmesh
import bpy
from mathutils import Vector

ROOT = Path(__file__).resolve().parents[2]
CPP = ROOT / 'Source/OpenStance/Private/Combat/OpenStanceProtectorProfiles.cpp'
MATCH = ROOT / 'Resources/Models/FinalRefinement/Match'
ARGS = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
FILES = dict(a.split('=', 1) for a in ARGS if '=' in a)      # <Kind>_<Sex>=<blend> measures another file for that body
ONLY = [a.split('=', 1)[0] for a in ARGS]
BODIES = [f'{k}_{s}' for k in ('Compact', 'LeanTall', 'Stocky', 'Tall', 'Medium') for s in ('Male', 'Female')]
SLICES, BINS = 9, 24
COLLISION_TRIS = 900

result = {}
for body in BODIES:
    if ONLY and body not in ONLY:
        continue
    bpy.ops.wm.open_mainfile(filepath=FILES.get(body, str(MATCH / body / 'Candidate.blend')))
    rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE' and o.name.startswith('RIG_Body_'))
    rig.data.pose_position = 'REST'
    bpy.context.view_layer.update()
    head = lambda b: rig.matrix_world @ rig.data.bones[b].head_local
    world = lambda o: (o.parent.matrix_world @ o.matrix_parent_inverse @ o.matrix_basis) if o.parent else o.matrix_world
    origin = head('spine_04')
    up = (head('spine_05') - head('spine_03')).normalized()
    lat = head('clavicle_r') - head('clavicle_l')
    lat = (lat - up * lat.dot(up)).normalized()
    fwd = up.cross(lat).normalized()
    worn = [o for o in bpy.data.objects if o.type == 'MESH' and o.name.startswith('Quilted_Lace_Back__')]
    lacing = [o for o in worn if 'Lacing' in o.name]
    back = sum((world(o) @ v.co for o in lacing for v in o.data.vertices), Vector()) / sum(len(o.data.vertices) for o in lacing)
    if (back - origin).dot(fwd) > 0:
        fwd = -fwd
    shell = next(o for o in worn if 'Padded_Torso_Shell' in o.name)
    mw = world(shell)
    pts = []
    for v in shell.data.vertices:
        d = (mw @ v.co - origin) * 100
        pts.append((d.dot(lat), d.dot(fwd), d.dot(up)))
    lo, hi = min(p[2] for p in pts), max(p[2] for p in pts)
    slices = []
    for k in range(SLICES):
        u = lo + (hi - lo) * (k + .5) / SLICES
        band = [p for p in pts if abs(p[2] - u) <= (hi - lo) / SLICES * .6]
        radius = [0.0] * BINS
        for x, y, _ in band:
            b = int(round(math.atan2(y, x) / (2 * math.pi) * BINS)) % BINS
            radius[b] = max(radius[b], math.hypot(x, y))
        slices.append([round(u, 1)] + [round(r, 1) for r in radius])
    jacket = bpy.data.objects['Jacket']
    radii = {}
    for bone, end in (('upperarm_l', 'lowerarm_l'), ('lowerarm_l', 'hand_l')):
        # The segment's own bone and its twist bones (the cut-pattern jacket's sleeves take the body's twist weights).
        seg = {x.index for x in jacket.vertex_groups if x.name == bone or (x.name.startswith(bone.split('_')[0] + '_twist') and x.name.endswith('_l'))}
        a, b = head(bone), head(end)          # bone tails are not the next joint on this rig
        axis = (b - a).normalized()
        ds = []
        for v in jacket.data.vertices:
            if sum(x.weight for x in v.groups if x.group in seg) > .8:
                p = jacket.matrix_world @ v.co - a
                t = p.dot(axis)
                if 0 < t < (b - a).length:
                    ds.append((p - axis * t).length * 100)
        radii[bone.split('_')[0]] = round(sum(ds) / len(ds), 1)
    ref = {}
    for side in ('l', 'r'):
        v = jacket.get('ShoulderFoldRef_' + side)
        ref[side] = [float(x) for x in v] if v is not None else [0.0, 0.0, 0.0]
    # The collision mesh: the padded shell (its rest shape, no dents), reduced to about COLLISION_TRIS triangles, in the
    # torso frame (cm). Hit registration tests gloves and foot guards against it, the arms rest on it.
    bm = bmesh.new()
    bm.from_mesh(shell.data)            # vertex positions are the basis shape
    for layer in list(bm.verts.layers.shape):
        bm.verts.layers.shape.remove(layer)
    col_me = bpy.data.meshes.new('ProtectorCollision')
    bm.to_mesh(col_me)
    bm.free()
    col = bpy.data.objects.new('ProtectorCollision', col_me)
    bpy.context.scene.collection.objects.link(col)
    dec = col.modifiers.new('Decimate', 'DECIMATE')
    dec.ratio = min(1.0, COLLISION_TRIS / max(1, sum(len(p.vertices) - 2 for p in col_me.polygons)))
    tri = col.modifiers.new('Triangulate', 'TRIANGULATE')
    dg = bpy.context.evaluated_depsgraph_get()
    ev = col.evaluated_get(dg).to_mesh()
    cverts = []
    for v in ev.vertices:
        d = (mw @ v.co - origin) * 100
        cverts.append([round(d.dot(lat), 2), round(d.dot(fwd), 2), round(d.dot(up), 2)])
    ctris = [list(p.vertices) for p in ev.polygons if len(p.vertices) == 3]
    col.evaluated_get(dg).to_mesh_clear()
    bpy.data.objects.remove(col, do_unlink=True)
    result[body] = {'slices': slices, 'sleeve_cm': radii, 'shoulder_fold_ref': ref,
                    'collision': {'verts': cverts, 'tris': ctris}}
    print('MEASURED', body, json.dumps(radii), 'collision', len(cverts), 'verts', len(ctris), 'tris', flush=True)

out = ROOT / 'Saved/Logs/protector_profile.json'
old = json.loads(out.read_text()) if out.exists() else {}
old.update(result)
out.write_text(json.dumps(old, indent=1))
# Each build's standing height and its torso frame in each captured guard, measured in engine by
# Tools/Unreal/measure_guard_torso.py (run it after importing the match fighters); zero where not measured.
TORSO = ROOT / 'Saved/Logs/guard_torso.json'
torso = json.loads(TORSO.read_text()) if TORSO.exists() else {}
GUARD_ORDER = ('High', 'Cross', 'Mixed', 'Low')    # EOpenStanceGuard
# Extra radius for cloth folds beyond the mean on the worn, skinned sleeve (upper arm, forearm, cm).
SLEEVE_EASE = {'Tall_Male': (1.4, 0.0), 'LeanTall_Male': (0.8, 0.0), 'LeanTall_Female': (0.0, 1.2)}
rows, arrays = [], []
NL, TAB = chr(10), chr(9)
for key in BODIES:
    if key not in old:
        continue
    r = old[key]
    slices = (',' + NL + TAB + TAB).join('{%s}' % ', '.join(f'{x:.1f}f' for x in sl) for sl in r['slices'])
    ref = r.get('shoulder_fold_ref', {'l': [0, 0, 0], 'r': [0, 0, 0]})
    refs = ', '.join('{%s}' % ', '.join(f'{x:.4f}f' for x in ref[sd]) for sd in ('l', 'r'))
    t = torso.get(key, {})
    vec = lambda v: '{%s}' % ', '.join(f'{x:.4f}f' for x in v)
    guards = []
    for g in GUARD_ORDER:
        m = t.get('guards', {}).get(g)
        guards.append('{%s}' % ', '.join(vec(m[k] if m else [0, 0, 0]) for k in ('origin', 'up', 'lateral', 'forward')))
    c = r.get('collision', {'verts': [], 'tris': []})
    ident = key.replace('-', '_')
    if c['verts'] and c['tris']:
        arrays.append(f'const float Verts_{ident}[][3] = {{' + ', '.join('{%s}' % ', '.join(f'{x:.2f}f' for x in v) for v in c['verts']) + '};')
        arrays.append(f'const int32 Tris_{ident}[][3] = {{' + ', '.join('{%d, %d, %d}' % tuple(t) for t in c['tris']) + '};')
        collision = f'Verts_{ident}, {len(c["verts"])}, Tris_{ident}, {len(c["tris"])}'
    else:
        collision = 'nullptr, 0, nullptr, 0'
    upper_ease, lower_ease = SLEEVE_EASE.get(key, (0.0, 0.0))
    upper = r["sleeve_cm"]["upperarm"] + upper_ease
    lower = r["sleeve_cm"]["lowerarm"] + lower_ease
    rows.append(f'{TAB}{{TEXT("{key}"), {upper:.1f}f, {lower:.1f}f, {{{NL}{TAB}{TAB}{slices}}}, {{{refs}}},'
                f'{NL}{TAB}{TAB}{t.get("height_cm", 0.0):.1f}f, {{{NL}{TAB}{TAB}' + (',' + NL + TAB + TAB).join(guards) + '},'
                f'{NL}{TAB}{TAB}{collision}}}')
CPP.write_text("""// Generated by Tools/Blender/measure_protector_profile.py from the match bodies; do not edit by hand.
// Rebuild the bodies (Tools/Blender/build_match_fighters.sh bodies), then rerun the script.
#include "Combat/OpenStanceProtectorProfiles.h"

namespace
{
// Each build's protector collision mesh: vertices in the torso frame (cm), triangles as vertex indices.
""" + NL.join(arrays) + """

const FOpenStanceProtectorProfile Profiles[] = {
""" + (',' + NL).join(rows) + """
};
}

const FOpenStanceProtectorProfile* OpenStanceProtectorProfiles::Find(const FString& Build)
{
	for (const FOpenStanceProtectorProfile& Profile : Profiles)
	{
		if (Build == Profile.Build)
		{
			return &Profile;
		}
	}
	return nullptr;
}
""", encoding='utf-8')
print('PROFILES WRITTEN', CPP, len(rows), flush=True)
