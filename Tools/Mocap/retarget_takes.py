"""Retarget the clips cut by Tools/Mocap/prepare_takes.py onto the fighter with MotionBuilder, headless.

    py -I Tools/Mocap/retarget_takes.py [--session Resources/Mocap/Session_2026-11-23] [--jobs 4] [Clip ...]

For each clip in <session>/Prepared/prepared_takes.json it runs Tools/MotionBuilder/retarget_c3d.py twice: <Clip>
against its take's calibration (Calibration_<Take>.c3d, the take's own opening T-pose or the one it borrows, fitted on
that T-pose's middle frame) and <Clip>_Mirror against the calibration's mirror, plotting only the clip's frame range.
Runs go `--jobs` at a time. Outputs and pass rule as Tools/Mocap/retarget_guard_takes.py: <session>/Retarget/
<Clip>_Baked.fbx for Unreal, <Clip>_Actor.fbx to edit, <Clip>_report.json, <Clip>_log.txt, and
retarget_takes_summary.json.
"""
import argparse
import json
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MOBUPY = r'C:/Program Files/Autodesk/MotionBuilder 2027/bin/x64/mobupy.exe'


def run(session, out, clip, info, suffix):
    name = clip + suffix
    cal = info['calibration']['prepared'].replace('.c3d', f'{suffix}.c3d')
    cmd = [MOBUPY, str(ROOT / 'Tools/MotionBuilder/retarget_c3d.py'),
           '--calibration', str(session / 'Prepared' / cal), '--cal-frame', str(info['calibration']['frame']),
           '--trial', str(session / f'Prepared/{name}.c3d'),
           '--out-dir', str(out), '--range', str(info['frames'][0]), str(info['frames'][1]), '--name', name]
    with open(out / f'{name}_log.txt', 'w', encoding='utf-8') as log:
        code = subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT, cwd=str(ROOT)).returncode
    rp = out / f'{name}_report.json'
    r = json.loads(rp.read_text(encoding='utf-8')) if rp.exists() else {}
    ok = r.get('passed') or ((out / f'{name}_Baked.fbx').exists() and 'error' not in r and 'baked_fbx' in r)
    d = r.get('bone_vs_marker_distance', {})
    s = dict(ok=bool(ok), exit=code, floor_lift_cm=r.get('floor_lift_cm'), lowest_ball_cm=r.get('lowest_ball_height_cm'),
             **{k: v['median_cm'] for k, v in d.items()}, lr_swaps=r.get('left_right_swapped_samples'),
             error=r.get('error'))
    print(name, json.dumps(s), flush=True)
    return name, s


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--session', default=str(ROOT / 'Resources/Mocap/Session_2026-11-23'))
    ap.add_argument('--jobs', type=int, default=4)
    ap.add_argument('clips', nargs='*')
    a = ap.parse_args()
    session = Path(a.session)
    prep = json.loads((session / 'Prepared/prepared_takes.json').read_text(encoding='utf-8'))
    out = session / 'Retarget'
    out.mkdir(exist_ok=True)
    sp = out / 'retarget_takes_summary.json'
    summary = json.loads(sp.read_text(encoding='utf-8')) if sp.exists() else {}
    jobs = [(clip, info, sfx) for clip, info in prep['clips'].items() if not a.clips or clip in a.clips for sfx in ('', '_Mirror')]
    with ThreadPoolExecutor(a.jobs) as pool:
        for name, s in pool.map(lambda j: run(session, out, *j), jobs):
            summary[name] = s
    sp.write_text(json.dumps(summary, indent=2), encoding='utf-8')
    sys.exit(0 if all(summary[c + s]['ok'] for c, _, s in jobs) else 1)


if __name__ == '__main__':
    main()
