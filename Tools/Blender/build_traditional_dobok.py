"""Dress a fighter in the dobok and sparring gear, one layer at a time, each fitted over the layers under it.

    blender.exe -b <fighter.blend> -P build_traditional_dobok.py -- <out folder> [--upto=<layer>]

Layers, in dressing order:
  dobok      build_pattern_dobok.py       trousers, V-neck jacket, skirt and collar band, cut as panels on the body
  belt       build_dobok_belt.py          the belt, its own layer: tied over the finished dobok, jacket cinched under it
  protector  fit_protector_over_dobok.py  chest protector and headgear on; hangs over the belt; jacket pressed under
  hiplift    fit_protector_hip_lift.py    hip-driven keys: a raised thigh pushes the protector hem up
  hidden     hide_covered_layers.py       masks what an outer layer always covers, so it cannot show through
  beltchain  add_belt_chain_layer.py      bones for the belt tails (engine physics: the knee pushes them)
--upto=<layer> stops after that layer (the menu portraits stop at belt, the match fighters at hidden).
Start from the fighter's original file every time: changing a layer means rebuilding every layer above it.
Saves <out folder>/Candidate.blend and each layer's report.
"""
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
LAYERS = [('dobok', 'build_pattern_dobok.py'), ('belt', 'build_dobok_belt.py'),
          ('protector', 'fit_protector_over_dobok.py'), ('hiplift', 'fit_protector_hip_lift.py'),
          ('hidden', 'hide_covered_layers.py'), ('beltchain', 'add_belt_chain_layer.py')]
UPTO = next((a.split('=', 1)[1] for a in sys.argv if a.startswith('--upto=')), LAYERS[-1][0])
names = [n for n, _ in LAYERS]
if UPTO not in names:
    raise SystemExit(f'--upto must be one of {names}, not {UPTO!r}')
for name, script in LAYERS[:names.index(UPTO) + 1]:
    print('LAYER', name, script, flush=True)
    path = HERE / script
    exec(compile(path.read_text(encoding='utf-8'), str(path), 'exec'), {'__name__': '__main__', '__file__': str(path)})
print('DOBOK DONE', flush=True)
