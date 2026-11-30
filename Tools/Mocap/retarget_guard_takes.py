"""Retarget every prepared guard clip (Tools/Mocap/prepare_guard_takes.py) onto the fighter with MotionBuilder, headless.

    py -I Tools/Mocap/retarget_guard_takes.py [--session Resources/Mocap/Session_2026-11-23] [Clip ...]

For each clip in <session>/Prepared/prepared.json it runs Tools/MotionBuilder/retarget_c3d.py twice: <Clip> against
Calibration.c3d and <Clip>_Mirror against Calibration_Mirror.c3d, plotting only the clip's frame range. Outputs go to
<session>/Retarget/ (<Clip>_Baked.fbx for Unreal, <Clip>_Actor.fbx to edit, <Clip>_report.json, <Clip>_log.txt).
mobupy sometimes crashes on exit after the baked file is written; a run counts when its report reached the reopen
check (stage 10) or, failing that, the baked FBX exists and the report has no error.
"""
import argparse
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MOBUPY = r'C:/Program Files/Autodesk/MotionBuilder 2027/bin/x64/mobupy.exe'

ap = argparse.ArgumentParser()
ap.add_argument('--session', default=str(ROOT / 'Resources/Mocap/Session_2026-11-23'))
ap.add_argument('clips', nargs='*')
a = ap.parse_args()
session = Path(a.session)
prep = json.loads((session / 'Prepared/prepared.json').read_text(encoding='utf-8'))
out = session / 'Retarget'
out.mkdir(exist_ok=True)
summary = {}
for clip, info in prep['clips'].items():
    if a.clips and clip not in a.clips:
        continue
    for suffix in ('', '_Mirror'):
        name = clip + suffix
        cmd = [MOBUPY, str(ROOT / 'Tools/MotionBuilder/retarget_c3d.py'),
               '--calibration', str(session / f'Prepared/Calibration{suffix}.c3d'),
               '--trial', str(session / f'Prepared/{name}.c3d'),
               '--out-dir', str(out), '--range', str(info['frames'][0]), str(info['frames'][1]), '--name', name]
        with open(out / f'{name}_log.txt', 'w', encoding='utf-8') as log:
            code = subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT, cwd=str(ROOT)).returncode
        rp = out / f'{name}_report.json'
        r = json.loads(rp.read_text(encoding='utf-8')) if rp.exists() else {}
        ok = r.get('passed') or ((out / f'{name}_Baked.fbx').exists() and 'error' not in r and 'baked_fbx' in r)
        d = r.get('bone_vs_marker_distance', {})
        summary[name] = dict(ok=bool(ok), exit=code, floor_lift_cm=r.get('floor_lift_cm'),
                             lowest_ball_cm=r.get('lowest_ball_height_cm'),
                             **{k: v['median_cm'] for k, v in d.items()}, lr_swaps=r.get('left_right_swapped_samples'))
        print(name, json.dumps(summary[name]), flush=True)
(out / 'retarget_summary.json').write_text(json.dumps(summary, indent=2), encoding='utf-8')
sys.exit(0 if all(s['ok'] for s in summary.values()) else 1)
