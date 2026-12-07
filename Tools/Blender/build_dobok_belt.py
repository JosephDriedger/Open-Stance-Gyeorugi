"""The belt, as its own layer over the finished dobok: tie it on and cinch the jacket in under it.

    blender.exe -b <Candidate.blend with the dobok built> -P build_dobok_belt.py -- <out folder> [--chain]

The belt is never part of the dobok's garments (build_pattern_dobok.py builds none of it): its band, knot and tails are
their own objects (Belt_Waistband, Belt, Belt_Tail_Left/Right) with their own material, so a rank's belt colour, the
tails' chain physics and the dobok can each change without the others. This layer:
  1. fit_belt_over_dobok.py: the band sits on the trousers with the jacket fabric between, the jacket, skirt and collar
     band are gathered in under it, and the knot and tails rest on the cinched front;
  2. with --chain, add_belt_chain_layer.py: bones for the tails, so the engine's physics can swing them (the match
     fighters skip this: their tails use Chaos cloth on the production skeleton).
Saves <out folder>/Candidate.blend (each step's report beside it).
"""
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
STEPS = ['fit_belt_over_dobok.py'] + (['add_belt_chain_layer.py'] if '--chain' in sys.argv else [])
for name in STEPS:
    print('BELT STEP', name, flush=True)
    path = HERE / name
    exec(compile(path.read_text(encoding='utf-8'), str(path), 'exec'), {'__name__': '__main__', '__file__': str(path)})
print('BELT DONE', flush=True)
