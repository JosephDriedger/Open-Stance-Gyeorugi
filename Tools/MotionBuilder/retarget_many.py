"""Run with mobupy.exe. Run many Tools/MotionBuilder/retarget_c3d.py solves in one MotionBuilder session.

  mobupy.exe Tools/MotionBuilder/retarget_many.py --jobs <jobs.json> [--skeleton-fighter <out.fbx>]

MotionBuilder's start-up and the full fighter's open (mesh, textures) cost far more than a solve, so starting it once
per clip is slow. This starts it once and runs each job's retarget_c3d.py command line in turn (the script begins with
FileNew, so every job starts clean). <jobs.json> is a list of {"name": <stem>, "args": [retarget_c3d.py arguments],
"log": <log file>}; each job's printout goes to its log, and its report and FBX files are written as by a lone run.

--skeleton-fighter first writes a copy of the fighter with its meshes removed (the characterized skeleton is all a
solve needs; the baked FBX is skeleton-only anyway) and passes it to every job as --fighter, so each job's open is
quick. The source fighter is opened read-only and never saved over.
"""
import argparse
import contextlib
import io
import json
import runpy
import sys
import time
import traceback
from pathlib import Path

import pyfbstandalone
pyfbstandalone.initialize()
pyfbstandalone.initialize = lambda *a, **k: None   # retarget_c3d.py initializes again on each run
from pyfbsdk import FBApplication, FBSystem, FBModelSkeleton, FBModelNull, FBModelRoot, FBFbxOptions

ROOT = Path(__file__).resolve().parents[2]
SCRIPT = ROOT / 'Tools/MotionBuilder/retarget_c3d.py'
DEFAULT_FIGHTER = 'Resources/Models/Animation/MotionBuilder/Medium/OpenStance_Medium_Sparring.fbx'

ap = argparse.ArgumentParser()
ap.add_argument('--jobs', required=True)
ap.add_argument('--fighter', default=DEFAULT_FIGHTER)
ap.add_argument('--skeleton-fighter', default=None)
a = ap.parse_args()
jobs = json.loads(Path(a.jobs).read_text(encoding='utf-8'))
T0 = time.time()


def say(*parts):
    print(f'[{time.time() - T0:7.1f}s]', *parts, flush=True)


def skeleton_fighter(src, dst):
    """Copy the fighter keeping only the character, its skeleton and the nulls above it."""
    app, sysm = FBApplication(), FBSystem()
    app.FileNew()
    assert app.FileOpen(str(src), False), f'cannot open {src}'
    chars = list(sysm.Scene.Characters)
    assert len(chars) == 1, 'fighter must hold one character'
    keep = (FBModelSkeleton, FBModelNull, FBModelRoot)
    gone = [m for m in sysm.Scene.Components if hasattr(m, 'Geometry') and m.Geometry is not None
            and not isinstance(m, keep)]
    for m in gone:
        m.FBDelete()
    for coll in (sysm.Scene.Materials, sysm.Scene.Textures, sysm.Scene.VideoClips, sysm.Scene.Shaders):
        for c in list(coll):
            with contextlib.suppress(Exception):
                c.FBDelete()
    sysm.Scene.Evaluate()
    dst.parent.mkdir(parents=True, exist_ok=True)
    assert app.FileSave(str(dst), FBFbxOptions(False)), f'cannot save {dst}'
    return len(gone)


fighter = a.fighter
if a.skeleton_fighter:
    dst = Path(a.skeleton_fighter).resolve()
    say('skeleton fighter: removed', skeleton_fighter((ROOT / a.fighter).resolve(), dst), 'meshes ->', dst)
    fighter = str(dst)

results = {}
for job in jobs:
    t = time.time()
    argv = list(job['args'])
    if '--fighter' not in argv:
        argv += ['--fighter', fighter]
    sys.argv = [str(SCRIPT)] + argv
    log = open(job['log'], 'w', encoding='utf-8')
    ok = True
    try:
        with contextlib.redirect_stdout(log), contextlib.redirect_stderr(log):
            runpy.run_path(str(SCRIPT), run_name='__main__')
    except BaseException:   # the script re-raises after writing its report; SystemExit from argparse too
        ok = False
        log.write(traceback.format_exc())
    finally:
        log.close()
    results[job['name']] = ok
    say(job['name'], 'ok' if ok else 'FAILED', f'{time.time() - t:.0f}s')
say('DONE', sum(results.values()), 'of', len(results), 'ran without error')
