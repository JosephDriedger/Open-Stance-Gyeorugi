"""Clean the guard (IDL) capture takes and cut them into game clips, ready for Tools/MotionBuilder/retarget_c3d.py.

    py -I Tools/Mocap/prepare_guard_takes.py [--src "E:/C3D Exports"] [--out Resources/Mocap/Session_2026-11-23/Prepared]

Every take (Vicon Nexus, 120 Hz, mm, Z up) opens and closes with a T-pose facing +X, and the guard itself is held
facing the opponent along -Y with the right foot leading. For each clip in CLIPS this:
  1. fills short marker gaps (cubic, up to 30 frames) and smooths jitter (zero-phase 12 Hz low-pass);
  2. turns and moves the whole take so the fighter faces down the opponent line (the head's direction, corrected for
     how the head markers sit, measured on the T-pose) the way the calibration T-pose faces, with the pelvis centred
     on the calibration's hip centre; the retarget then puts that at the character's origin facing forward;
  3. loops: finds the start/end pair with the closest pose and motion in the guard section (no T-pose), takes out the
     small drift between them and blends the last 0.2 s into the frames before the start, so the end pose equals the
     start pose; transitions: cuts from 0.35 s before the hands start to move to 0.35 s after they settle;
  4. writes <Clip>.c3d and <Clip>_Mirror.c3d (left and right swapped across the opponent line: the left-lead version),
     with the calibration and its mirror, plus prepared.json listing each clip's frame range for the retarget.
The source C3Ds are only read.
"""
import argparse
import json
import sys
from pathlib import Path

import numpy as np
from scipy.interpolate import CubicSpline
from scipy.signal import butter, filtfilt

sys.path.insert(0, str(Path(__file__).resolve().parent))
from c3d_io import read_c3d, write_points  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
RATE = 120
# Shot list rows (Docs/Open_Stance_Mocap_Shot_List.docx) and the game clip each becomes. The guards are named by what
# the performer held: IDL-01, the "starting guard" row, was held hands low, which is the game's Low guard (GDD 8.7).
CLIPS = [
    dict(take='Subject 2_IDL-01', clip='Guard_Low', kind='loop'),
    dict(take='Subject 2_IDL-04', clip='Guard_High', kind='loop'),
    dict(take='Subject 2_IDL-05', clip='Guard_Cross', kind='loop'),
    dict(take='Subject 2_IDL-06', clip='Guard_Mixed', kind='loop'),
    dict(take='Subject 2_IDL-07', clip='Guard_FlatFooted', kind='loop'),
    dict(take='Subject 2_IDL-08_1', clip='GuardChange_LowToHigh', kind='change'),
    dict(take='Subject 2_IDL-09_1', clip='GuardChange_LowToCross', kind='change'),
]
CALIBRATION = 'Subject 2_TPose01'
LOOP_SECONDS = (3.0, 6.5)    # loop length range
SEAM = 24                    # frames blended at the loop seam (0.2 s)
MAX_GAP = 30


def fill_and_smooth(P):
    """P (frames, markers, 4): fill gaps up to MAX_GAP frames with a cubic through the valid samples, then low-pass."""
    P = P.copy()
    n = len(P)
    t = np.arange(n)
    filled = {}
    for m in range(P.shape[1]):
        ok = P[:, m, 3] >= 0
        if ok.all() or ok.sum() < 10:
            continue   # complete, or a stray with nothing to fill from
        cs = CubicSpline(t[ok], P[ok, m, :3])
        bad = np.where(~ok)[0]
        runs = np.split(bad, np.where(np.diff(bad) > 1)[0] + 1)
        for r in runs:
            if (r[0] == 0 or r[-1] == n - 1) and len(r) <= MAX_GAP:
                # a short run at the take's edge (the T-pose, outside every clip): hold the nearest sample
                P[r, m, :3] = P[r[-1] + 1 if r[0] == 0 else r[0] - 1, m, :3]
            elif r[0] == 0 or r[-1] == n - 1:
                continue   # a long one stays a gap: the solve goes without that marker there
            elif len(r) <= MAX_GAP:
                P[r, m, :3] = cs(r)
            else:
                continue
            P[r, m, 3] = 0
            filled[m] = filled.get(m, 0) + len(r)
    b, a = butter(2, 12 / (RATE / 2))
    for m in range(P.shape[1]):
        ok = P[:, m, 3] >= 0
        if ok.all():
            P[:, m, :3] = filtfilt(b, a, P[:, m, :3], axis=0)
    return P, filled


class Take:
    def __init__(self, path):
        c = read_c3d(str(path))
        self.path = path
        self.labels = [l.upper() for l in c['labels']]
        self.idx = {l: i for i, l in enumerate(self.labels)}
        P = c['points'].copy()
        for i, l in enumerate(self.labels):
            if l.startswith('*'):      # unlabelled strays: left out of the solve
                P[:, i, 3] = -1
        self.P, self.filled = fill_and_smooth(P)

    def m(self, name, P=None):
        return (self.P if P is None else P)[:, self.idx[name], :3]

    def pelvis(self):
        return (self.m('LASI') + self.m('RASI') + self.m('LPSI') + self.m('RPSI')) / 4

    def pelvis_fwd(self):
        v = (self.m('LASI') + self.m('RASI') - self.m('LPSI') - self.m('RPSI'))[:, :2]
        return v / np.linalg.norm(v, axis=1, keepdims=True)

    def body_fwd(self):
        """Facing square to the mean left-right line of the ASIS, shoulder, knee and ankle markers, as
        Tools/MotionBuilder/retarget_c3d.py faces the calibration (the PSIS markers sit off the midline)."""
        lat = 0
        for k in ('ASI', 'SHO', 'KNE', 'ANK'):
            d = (self.m('L' + k) - self.m('R' + k))[:, :2]
            lat = lat + d / np.linalg.norm(d, axis=1, keepdims=True)
        return np.stack([lat[:, 1], -lat[:, 0]], 1) / np.linalg.norm(lat, axis=1, keepdims=True)

    def head_fwd(self):
        v = ((self.m('LFHD') + self.m('RFHD')) - (self.m('LBHD') + self.m('RBHD')))[:, :2]
        return v / np.linalg.norm(v, axis=1, keepdims=True)

    def wrists(self):
        return (self.m('LWRA') + self.m('LWRB')) / 2, (self.m('RWRA') + self.m('RWRB')) / 2

    def tpose(self):
        lw, rw = self.wrists()
        return np.linalg.norm((lw - rw)[:, :2], axis=1) > 1300


def angle(v):
    return np.arctan2(v[..., 1], v[..., 0])


def rotz(P, ang, about):
    c, s = np.cos(ang), np.sin(ang)
    out = P.copy()
    x, y = P[..., 0] - about[0], P[..., 1] - about[1]
    out[..., 0] = c * x - s * y + about[0]
    out[..., 1] = s * x + c * y + about[1]
    return out


def guard_section(take):
    """Frames between the opening and closing T-pose and arm movements (the held guard)."""
    tp = take.tpose()
    lw, rw = take.wrists()
    pel = take.pelvis()
    # arms down near the hips mark the walk in/out of the T-pose: guard is after the first T-pose ends
    first = int(np.argmax(~tp))
    last = len(tp) - 1 - int(np.argmax(~tp[::-1]))
    # trim the turn from the T-pose into the guard and the drop at the end: the head must face the guard direction
    hy = np.unwrap(angle(take.head_fwd()))
    guard_dir = np.median(hy[first + (last - first) // 4: last - (last - first) // 4])
    facing = np.abs(hy - guard_dir) < np.radians(12)
    low_arms = (lw[:, 2] - pel[:, 2] < -60) & (rw[:, 2] - pel[:, 2] < -60)
    ok = facing & ~tp & ~low_arms
    ok[:first] = False
    ok[last:] = False
    idx = np.where(ok)[0]
    # longest contiguous run
    runs = np.split(idx, np.where(np.diff(idx) > 1)[0] + 1)
    run = max(runs, key=len)
    return int(run[0]) + 30, int(run[-1]) - 30, guard_dir


def pose_features(take, P):
    """Pelvis-relative marker positions (mm) and velocities (mm/frame) for loop matching."""
    pel = (P[:, take.idx['LASI'], :3] + P[:, take.idx['RASI'], :3] + P[:, take.idx['LPSI'], :3] + P[:, take.idx['RPSI'], :3]) / 4
    cols = [i for l, i in take.idx.items() if not l.startswith('*')]
    rel = P[:, cols, :3] - pel[:, None, :] * np.array([1, 1, 0])
    vel = np.gradient(P[:, cols, :3], axis=0)
    return rel, vel, pel


def choose_loop(take, P, lo, hi):
    rel, vel, pel = pose_features(take, P)
    fwd = take.pelvis_fwd()
    yaw = np.unwrap(angle(fwd))
    lmin, lmax = int(LOOP_SECONDS[0] * RATE), int(LOOP_SECONDS[1] * RATE)
    best = None
    for s in range(lo + SEAM, hi - lmin, 2):
        for e in range(s + lmin, min(hi, s + lmax) + 1, 2):
            dp = np.sqrt(((rel[s] - rel[e]) ** 2).sum(-1)).mean()
            dv = np.sqrt(((vel[s] - vel[e]) ** 2).sum(-1)).mean() * 10
            drift = np.linalg.norm(pel[e, :2] - pel[s, :2]) + 300 * abs(yaw[e] - yaw[s])
            cost = dp + dv + 0.5 * drift - 2.0 * (e - s) / RATE   # prefer longer loops a little
            if best is None or cost < best[0]:
                best = (cost, s, e, dp, dv, drift)
    return best


def make_loop(take, P, s, e):
    """Remove the drift between s and e (position and heading), then blend the seam so P[e] == P[s]."""
    P = P.copy()
    pel = take.pelvis()
    n = e - s
    yaw = np.unwrap(angle(take.pelvis_fwd()))
    d_pos = pel[e, :2] - pel[s, :2]
    d_yaw = yaw[e] - yaw[s]
    for i in range(len(P)):
        a = np.clip((i - s) / n, 0, 1)
        centre = pel[i]
        P[i, :, :3] = rotz(P[i, :, :3], -a * d_yaw, centre)
        P[i, :, :2] -= a * d_pos
    # seam: blend frames e-SEAM..e towards the frames that lead into s, so playback wraps without a jump
    for k in range(SEAM + 1):
        i = e - SEAM + k
        j = s - SEAM + k
        w = k / SEAM
        w = w * w * (3 - 2 * w)
        P[i, :, :3] = (1 - w) * P[i, :, :3] + w * P[j, :, :3]
    return P


def change_window(take, lo, hi):
    """The guard change: from 0.3 s before the hands leave the first guard to 0.3 s after they reach the second.
    Progress is each wrist's position (relative to the pelvis) along the line from its first-guard to its second-guard
    place, so the bounce, which moves the hands with the body, does not count."""
    lw, rw = take.wrists()
    pel = take.pelvis()
    half = int(0.5 * RATE)
    prog = []
    for w in (lw - pel, rw - pel):
        x0, x1 = w[lo:lo + half].mean(0), w[hi - half:hi].mean(0)
        d = x1 - x0
        if np.linalg.norm(d) > 80:
            prog.append(((w - x0) @ d) / (d @ d))
    p = np.mean(prog, axis=0)
    a = lo + int(np.argmax(p[lo:hi] > 0.1))
    b = a + int(np.argmax(p[a:hi] > 0.95))
    pad = int(0.3 * RATE)
    s, e = max(lo, a - pad), min(hi, b + pad)
    if (e - s) % 2:
        e -= 1
    return s, e, a, b


def mirror(take, P, origin, fwd_ang):
    """Reflect across the vertical plane through origin along fwd_ang, swapping L and R markers."""
    Q = rotz(P, -fwd_ang, origin)
    Q[..., 1] = 2 * origin[1] - Q[..., 1]
    Q = rotz(Q, fwd_ang, origin)
    out = Q.copy()
    for l, i in take.idx.items():
        o = 'R' + l[1:] if l.startswith('L') else 'L' + l[1:] if l.startswith('R') else l
        if o in take.idx:
            out[:, i] = Q[:, take.idx[o]]
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--src', default=str(ROOT / 'Resources/Mocap/Session_2026-11-23'))
    ap.add_argument('--out', default=str(ROOT / 'Resources/Mocap/Session_2026-11-23/Prepared'))
    a = ap.parse_args()
    src, out = Path(a.src), Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    report = {'source': str(src), 'clips': {}}

    cal = Take(src / f'{CALIBRATION}.c3d')
    mid = slice(len(cal.P) // 2 - 60, len(cal.P) // 2 + 60)
    cal_fwd = float(np.median(angle(cal.body_fwd()[mid])))
    head_bias = float(np.median(np.unwrap(angle(cal.head_fwd()[mid]))) - cal_fwd)
    cal_hip = cal.pelvis()[mid].mean(0)
    origin = np.array([cal_hip[0], cal_hip[1], 0.0])
    report['calibration'] = dict(forward_deg=round(np.degrees(cal_fwd), 1), head_marker_bias_deg=round(np.degrees(head_bias), 1),
                                 hip_centre_mm=cal_hip.round(1).tolist(), filled={cal.labels[k]: v for k, v in cal.filled.items()})
    calP = cal.P.copy()
    write_points(str(src / f'{CALIBRATION}.c3d'), str(out / 'Calibration.c3d'), calP)
    write_points(str(src / f'{CALIBRATION}.c3d'), str(out / 'Calibration_Mirror.c3d'), mirror(cal, calP, origin, cal_fwd))

    for spec in CLIPS:
        take = Take(src / f"{spec['take']}.c3d")
        lo, hi, guard_dir = guard_section(take)
        # face the opponent line the way the calibration faces, feet centred on the calibration hip centre
        fight = guard_dir - head_bias
        turn = cal_fwd - fight
        P = take.P.copy()
        # Centre on the pelvis, as the placeholder stance is: the greybox builds the fighter's hit and guard shapes around
        # its position. (The feet are no use: side-on with the weight on the balls, the hips sit ~20 cm toes-ward of the
        # ankle line.)
        centre = take.pelvis()[lo:hi].mean(0)
        P[:, :, :3] = rotz(P[:, :, :3], turn, centre)
        P[:, :, 0] += origin[0] - centre[0]
        P[:, :, 1] += origin[1] - centre[1]
        take.P = P
        info = dict(take=spec['take'], kind=spec['kind'], guard_frames=[lo, hi], fight_dir_deg=round(np.degrees(fight), 1),
                    turned_deg=round(np.degrees(turn), 1), gaps_filled={take.labels[k]: v for k, v in take.filled.items()})
        if spec['kind'] == 'loop':
            cost, s, e, dp, dv, drift = choose_loop(take, P, lo, hi)
            P = make_loop(take, P, s, e)
            take.P = P
            info.update(frames=[s, e], seconds=round((e - s) / RATE, 3), seam_pose_mm=round(dp, 1),
                        seam_velocity=round(dv, 1), drift_removed=round(drift, 1))
        else:
            s, e, a0, b0 = change_window(take, lo, hi)
            info.update(frames=[s, e], seconds=round((e - s) / RATE, 3), change_frames=[a0, b0])
        # stance check: right ankle ahead of the left along the forward axis
        f = np.array([np.cos(cal_fwd), np.sin(cal_fwd)])
        lead = ((take.m('RANK')[s:e, :2] - take.m('LANK')[s:e, :2]) @ f).mean()
        info['right_ankle_ahead_mm'] = round(float(lead), 1)
        ank = (take.m('LANK')[s:e] + take.m('RANK')[s:e]) / 2
        info['feet_centre_offset_mm'] = (ank.mean(0)[:2] - origin[:2]).round(1).tolist()
        pel = take.pelvis()[s:e]
        info['pelvis_centre_offset_mm'] = (pel.mean(0)[:2] - origin[:2]).round(1).tolist()
        write_points(str(src / f"{spec['take']}.c3d"), str(out / f"{spec['clip']}.c3d"), P)
        write_points(str(src / f"{spec['take']}.c3d"), str(out / f"{spec['clip']}_Mirror.c3d"), mirror(take, P, origin, cal_fwd))
        report['clips'][spec['clip']] = info
        print(spec['clip'], json.dumps(info, default=float), flush=True)

    (out / 'prepared.json').write_text(json.dumps(report, indent=2, default=float), encoding='utf-8')


if __name__ == '__main__':
    main()
