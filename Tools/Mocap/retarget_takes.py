"""Retarget the clips cut by Tools/Mocap/prepare_takes.py onto the fighter with MotionBuilder, headless.

    py -I Tools/Mocap/retarget_takes.py [--session Resources/Mocap/Session_2026-11-23] [--jobs 4] [Clip ...]

For each clip in <session>/Prepared/prepared_takes.json it runs Tools/MotionBuilder/retarget_c3d.py twice: <Clip>
against its take's calibration (Calibration_<Take>.c3d, the take's own opening T-pose or the one it borrows, fitted on
that T-pose's middle frame) and <Clip>_Mirror against the calibration's mirror, plotting only the clip's frame range.
Runs go `--jobs` at a time, one MotionBuilder per run; with `--sessions N` they are shared out
over N MotionBuilder sessions instead (Tools/MotionBuilder/retarget_many.py), each started once and solving its runs
in turn on a skeleton-only copy of the fighter, which is much faster than starting MotionBuilder and opening the full
fighter for every run. Outputs and pass rule as Tools/Mocap/retarget_guard_takes.py: <session>/Retarget/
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


def solve_args(session, out, clip, info, suffix):
    """retarget_c3d.py arguments for <clip><suffix>."""
    name = clip + suffix
    cal = info['calibration']['prepared'].replace('.c3d', f'{suffix}.c3d')
    return ['--calibration', str(session / 'Prepared' / cal), '--cal-frame', str(info['calibration']['frame']),
            '--trial', str(session / f'Prepared/{name}.c3d'),
            '--out-dir', str(out), '--range', str(info['frames'][0]), str(info['frames'][1]), '--name', name]


def run(session, out, clip, info, suffix):
    name = clip + suffix
    cmd = [MOBUPY, str(ROOT / 'Tools/MotionBuilder/retarget_c3d.py')] + solve_args(session, out, clip, info, suffix)
    with open(out / f'{name}_log.txt', 'w', encoding='utf-8') as log:
        code = subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT, cwd=str(ROOT)).returncode
    return summarise(out, name, code)


def summarise(out, name, code):
    rp = out / f'{name}_report.json'
    r = json.loads(rp.read_text(encoding='utf-8')) if rp.exists() else {}
    ok = r.get('passed') or ((out / f'{name}_Baked.fbx').exists() and 'error' not in r and 'baked_fbx' in r)
    d = r.get('bone_vs_marker_distance', {})
    s = dict(ok=bool(ok), exit=code, floor_lift_cm=r.get('floor_lift_cm'), lowest_ball_cm=r.get('lowest_ball_height_cm'),
             **{k: v['median_cm'] for k, v in d.items()}, lr_swaps=r.get('left_right_swapped_samples'),
             error=r.get('error'))
    print(name, json.dumps(s), flush=True)
    return name, s


def run_session(session, out, index, part):
    """One MotionBuilder session solving the runs in part, in turn."""
    jobs = [dict(name=c + sfx, log=str(out / f'{c}{sfx}_log.txt'), args=solve_args(session, out, c, info, sfx))
            for c, info, sfx in part]
    jp = out / f'retarget_session_{index}.json'
    jp.write_text(json.dumps(jobs, indent=1), encoding='utf-8')
    skeleton = ROOT / f'Saved/MotionBuilder/Fighter_Skeleton_{index}.fbx'
    with open(out / f'retarget_session_{index}_log.txt', 'w', encoding='utf-8') as log:
        code = subprocess.run([MOBUPY, str(ROOT / 'Tools/MotionBuilder/retarget_many.py'), '--jobs', str(jp),
                               '--skeleton-fighter', str(skeleton)],
                              stdout=log, stderr=subprocess.STDOUT, cwd=str(ROOT)).returncode
    return [summarise(out, c + sfx, code) for c, _, sfx in part]


def passed(session, out, name):
    rp, fbx, c3d = out / f'{name}_report.json', out / f'{name}_Baked.fbx', session / f'Prepared/{name}.c3d'
    if not (rp.exists() and fbx.exists() and c3d.exists()) or fbx.stat().st_mtime < c3d.stat().st_mtime:
        return False
    try:
        return bool(json.loads(rp.read_text(encoding='utf-8')).get('passed'))
    except ValueError:
        return False


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--session', default=str(ROOT / 'Resources/Mocap/Session_2026-11-23'))
    ap.add_argument('--jobs', type=int, default=4)
    ap.add_argument('--sessions', type=int, default=0, help='share the runs over this many MotionBuilder sessions')
    ap.add_argument('--skip-passed', action='store_true',
                    help='leave out runs whose report passed and whose baked FBX is newer than the prepared C3D')
    ap.add_argument('clips', nargs='*')
    a = ap.parse_args()
    session = Path(a.session)
    prep = json.loads((session / 'Prepared/prepared_takes.json').read_text(encoding='utf-8'))
    out = session / 'Retarget'
    out.mkdir(exist_ok=True)
    sp = out / 'retarget_takes_summary.json'
    summary = json.loads(sp.read_text(encoding='utf-8')) if sp.exists() else {}
    jobs = [(clip, info, sfx) for clip, info in prep['clips'].items() if not a.clips or clip in a.clips for sfx in ('', '_Mirror')]
    if a.skip_passed:
        jobs = [j for j in jobs if not passed(session, out, j[0] + j[2])]
    print(len(jobs), 'runs', flush=True)
    if a.sessions > 0:
        parts = [jobs[i::a.sessions] for i in range(a.sessions) if jobs[i::a.sessions]]
        with ThreadPoolExecutor(len(parts)) as pool:
            for done in pool.map(lambda ip: run_session(session, out, *ip), enumerate(parts)):
                summary.update(dict(done))
    else:
        with ThreadPoolExecutor(a.jobs) as pool:
            for name, s in pool.map(lambda j: run(session, out, *j), jobs):
                summary[name] = s
    sp.write_text(json.dumps(summary, indent=2), encoding='utf-8')
    sys.exit(0 if all(summary[c + s]['ok'] for c, _, s in jobs) else 1)


if __name__ == '__main__':
    main()
