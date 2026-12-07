"""Match fighters: give the jacket its own shape back wherever the refitted chest protector no longer covers it.

    blender.exe -b <Match/<Kind>_<Sex>/Candidate.blend> -P restore_uncovered_jacket.py -- [--save] [--portrait <Portrait Candidate.blend>]

fit_protector_over_dobok.py pressed the jacket flat under the old, wide protector, and snug_protector.py pulled it in
further. cut_protector_armholes.py then opened deep armholes, which uncovered the jacket at the back and sides of the
shoulders. That jacket showed as crumpled folds in the guards. The gear-free portrait build of the same body
(FinalRefinement/Portrait/<Kind>_<Sex>/Candidate.blend) has the same jacket, vertex for vertex, never pressed. Every
jacket and collar vertex the protector no longer covers takes the portrait's position. The covered set comes from
hide_covered_layers.py's hidden group, grown back by its erosion rings. The change eases in over EASE_RINGS edge
rings past the protector's edge, so the jacket still tucks under it.
With --all (build_match_fighters.sh passes it) the covered jacket takes the portrait's shape too: the old press pinched
the cut-pattern jacket (build_pattern_dobok.py) at the shoulder blades, and rigid_protector.py tucks whatever then pokes
through the new shell back under it by only as much as it pokes.

Run after cut_protector_armholes.py and hide_covered_layers.py, then run hide_covered_layers.py again
(build_match_fighters.sh does).
"""
import json
import sys
from pathlib import Path

import bpy

SAVE = '--save' in sys.argv
HIDDEN_GROUP = 'HiddenUnder_OuterLayer'
ALL = '--all' in sys.argv
COVER_RINGS = 3     # hide_covered_layers.py erodes the covered set by this many rings for the jacket and collar
EASE_RINGS = 4

ARGS = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
here = Path(bpy.data.filepath)
portrait = Path(ARGS[ARGS.index('--portrait') + 1]) if '--portrait' in ARGS else here.parents[2] / 'Portrait' / here.parent.name / 'Candidate.blend'
names = ('Jacket', 'Jacket_Collar')
with bpy.data.libraries.load(str(portrait)) as (src, dst):
    dst.objects = [n for n in names if n in src.objects]
source = {n: o.data for n, o in zip([n for n in names], dst.objects) if o is not None}

report = {}
for name in names:
    obj = bpy.data.objects.get(name)
    ref = source.get(name)
    if obj is None or ref is None or len(ref.vertices) != len(obj.data.vertices):
        report[name] = 'skipped (no matching portrait mesh)'
        continue
    me = obj.data
    group = obj.vertex_groups.get(HIDDEN_GROUP)
    hidden = {v.index for v in me.vertices if group and any(g.group == group.index and g.weight > .5 for g in v.groups)}
    links = {v.index: [] for v in me.vertices}
    for e in me.edges:
        a, b = e.vertices
        links[a].append(b)
        links[b].append(a)
    ring = dict.fromkeys(hidden, 0)
    front = set(hidden)
    for k in range(1, COVER_RINGS + EASE_RINGS + 1):
        front = {j for i in front for j in links[i] if j not in ring}
        for j in front:
            ring[j] = k
    moved = 0
    for v in me.vertices:
        k = ring.get(v.index)
        if k is not None and k <= COVER_RINGS and not ALL:
            continue                                   # still under the protector: stays pressed
        t = 1.0 if k is None or ALL else (k - COVER_RINGS) / (EASE_RINGS + 1)
        target = ref.vertices[v.index].co
        if (target - v.co).length > 1e-5:
            v.co = v.co.lerp(target, t)
            moved += 1
    me.update()
    report[name] = {'restored': moved, 'kept_under_protector': sum(1 for k in ring.values() if k <= COVER_RINGS)}
for o in dst.objects:
    if o is not None:
        data = o.data
        bpy.data.objects.remove(o)
        bpy.data.meshes.remove(data)

print('JACKET RESTORED', json.dumps(report), flush=True)
if SAVE:
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_mainfile(compress=True)
