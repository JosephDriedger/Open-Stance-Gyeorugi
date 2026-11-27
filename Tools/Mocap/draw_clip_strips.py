"""Visual pass over the imported mocap clips: a filmstrip per clip, drawn from the bone positions that
Tools/Unreal/import_mocap_takes.py samples off the Unreal assets, with the root curves applied.

    py -I Tools/Mocap/draw_clip_strips.py [Clip ...]

For each clip (and its _Mirror) Saved/Screenshots/MocapClips/<Clip>.png shows, left side blue and right side red:
  row 1  the fighter from the front at 8 times through the clip (in place, as the asset holds it);
  row 2  the same times from the side, placed where the root curves move the fighter (so the travel shows);
  row 3  from above: both feet's paths over the floor with the root applied (dots where the foot is planted), the
         pelvis path, and the clip's start and end facing.
Also measures foot slide: while a ball bone is within 2 cm of the floor, how fast it moves over the floor once the
root is applied (the game moves the fighter by the root curves, so a planted foot should stay still). Prints and
writes Saved/Screenshots/MocapClips/slide_report.json: median and 90th percentile cm/s per clip.
"""
import json
import math
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
POSES = ROOT / 'Saved/Logs/mocap_takes_poses'
OUT = ROOT / 'Saved/Screenshots/MocapClips'
PREP = ROOT / 'Resources/Mocap/Session_2026-11-23/Prepared/prepared_takes.json'
LINKS = [('pelvis', 'spine_05'), ('spine_05', 'neck_01'), ('neck_01', 'head')]
for s in 'lr':
    LINKS += [('spine_05', f'clavicle_{s}'), (f'clavicle_{s}', f'upperarm_{s}'), (f'upperarm_{s}', f'lowerarm_{s}'),
              (f'lowerarm_{s}', f'hand_{s}'), ('pelvis', f'thigh_{s}'), (f'thigh_{s}', f'calf_{s}'), (f'calf_{s}', f'foot_{s}'),
              (f'foot_{s}', f'ball_{s}')]
REST_BALL = 1.05


def load(name):
    d = json.loads((POSES / f'{name}.json').read_text(encoding='utf-8'))
    return np.array(d['times']), {b: np.array(v) for b, v in d['bones'].items()}


def left_sign():
    """Which way the fighter's left lies along the asset's X: from the square-on Charyeot (thighs side by side)."""
    _, B = load('AS_Mocap_Charyeot')
    return 1.0 if (B['thigh_l'][:, 0] - B['thigh_r'][:, 0]).mean() > 0 else -1.0


def to_fighter(B, ls):
    """Asset component space (cm) to the fighter's frame: forward (+Y), left, up."""
    return {b: np.stack([v[:, 1], ls * v[:, 0], v[:, 2]], 1) for b, v in B.items()}


def root_at(info, times, mirror):
    """Root forward, left (cm) and turn-left (rad) at the sample times, from the 120 Hz prepared curves."""
    n = len(times)
    if 'root' not in info:
        return np.zeros(n), np.zeros(n), np.zeros(n)
    r = info['root']
    t120 = np.arange(len(r['forward_cm'])) / 120.0
    t = times * (t120[-1] / max(times[-1], 1e-6))
    sgn = -1.0 if mirror else 1.0
    fw = np.interp(t, t120, r['forward_cm'])
    left = -sgn * np.interp(t, t120, r['right_cm'])
    yaw = sgn * np.radians(np.interp(t, t120, r['yaw_deg']))
    return fw, left, yaw


def world(F, fw, left, yaw):
    W = {}
    c, s = np.cos(yaw), np.sin(yaw)
    for b, v in F.items():
        x = c * v[:, 0] - s * v[:, 1] + fw
        y = s * v[:, 0] + c * v[:, 1] + left
        W[b] = np.stack([x, y, v[:, 2]], 1)
    return W


def slide(W, times):
    out = []
    dt = np.gradient(times)
    for s in 'lr':
        b = W[f'ball_{s}']
        v = np.linalg.norm(np.gradient(b[:, :2], axis=0), axis=1) / dt
        planted = b[:, 2] < REST_BALL + 2.0
        out += list(v[planted])
    if not out:
        return None, None
    return float(np.median(out)), float(np.percentile(out, 90))


def draw(name, info, mirror, ls):
    import matplotlib
    matplotlib.use('Agg')
    import matplotlib.pyplot as plt
    times, B = load(name)
    F = to_fighter(B, ls)
    fw, left, yaw = root_at(info, times, mirror)
    W = world(F, fw, left, yaw)
    med, p90 = slide(W, times)
    idx = np.linspace(0, len(times) - 1, 8).astype(int)
    fig = plt.figure(figsize=(24, 9.5))
    gs = fig.add_gridspec(3, 8, height_ratios=[1, 1, 1.1])
    col = lambda a, b: 'tab:blue' if a.endswith('_l') or b.endswith('_l') else 'tab:red' if a.endswith('_r') or b.endswith('_r') else 'k'
    for c, i in enumerate(idx):
        ax = fig.add_subplot(gs[0, c])
        for a, b in LINKS:
            # front view: the fighter's left on screen right (as seen facing them)
            ax.plot([-F[a][i, 1], -F[b][i, 1]], [F[a][i, 2], F[b][i, 2]], color=col(a, b), lw=1.6)
        ax.axhline(0, color='0.6', lw=0.8)
        ax.set_xlim(-90, 90)
        ax.set_ylim(-5, 200)
        ax.set_aspect('equal')
        ax.set_xticks([])
        ax.set_yticks([])
        ax.set_title(f'{times[i]:.2f}s', fontsize=9)
    span = (min(W['pelvis'][:, 0].min(), 0) - 90, max(W['pelvis'][:, 0].max(), 0) + 90)
    for c, i in enumerate(idx):
        ax = fig.add_subplot(gs[1, c])
        for a, b in LINKS:
            ax.plot([W[a][i, 0], W[b][i, 0]], [W[a][i, 2], W[b][i, 2]], color=col(a, b), lw=1.6)
        ax.axhline(0, color='0.6', lw=0.8)
        ax.set_xlim(*span)
        ax.set_ylim(-5, 200)
        ax.set_aspect('equal')
        ax.set_xticks([])
        ax.set_yticks([])
    ax = fig.add_subplot(gs[2, 1:7])
    for s, cl in (('l', 'tab:blue'), ('r', 'tab:red')):
        b = W[f'ball_{s}']
        ax.plot(b[:, 0], b[:, 1], color=cl, lw=0.8)
        pl = b[:, 2] < REST_BALL + 2.0
        ax.scatter(b[pl, 0], b[pl, 1], s=8, color=cl)
    ax.plot(W['pelvis'][:, 0], W['pelvis'][:, 1], color='k', lw=1.2)
    for k, tag in ((0, 'start'), (-1, 'end')):
        p = W['pelvis'][k]
        ax.annotate('', (p[0] + 25 * math.cos(yaw[k]), p[1] + 25 * math.sin(yaw[k])), (p[0], p[1]),
                    arrowprops=dict(arrowstyle='->', color='g' if tag == 'start' else 'm'))
    ax.set_aspect('equal')
    ax.set_xlabel('forward (cm, towards the opponent)')
    ax.set_ylabel('left (cm)')
    ax.grid(alpha=0.3)
    end = info.get('root_end', {})
    fig.suptitle(f"{name}   {info['kind']}  {info['seconds']:.2f}s  take {info['take']}  row {info.get('shot_list_row')}"
                 f"   root end {end}   planted-foot slide median {med if med is None else round(med, 1)} cm/s,"
                 f" 90% {p90 if p90 is None else round(p90, 1)} cm/s", fontsize=10)
    fig.tight_layout()
    OUT.mkdir(parents=True, exist_ok=True)
    fig.savefig(OUT / f'{name[len("AS_Mocap_"):]}.png', dpi=55)
    plt.close(fig)
    return med, p90


def main():
    prep = json.loads(PREP.read_text(encoding='utf-8'))['clips']
    only = sys.argv[1:]
    ls = left_sign()
    rep = {}
    for clip, info in prep.items():
        if only and clip not in only:
            continue
        for sfx in ('', '_Mirror'):
            name = f'AS_Mocap_{clip}{sfx}'
            if not (POSES / f'{name}.json').exists():
                print(name, 'no poses (run Tools/Unreal/import_mocap_takes.py)')
                continue
            med, p90 = draw(name, info, sfx == '_Mirror', ls)
            rep[name] = dict(slide_median_cm_s=None if med is None else round(med, 1), slide_p90_cm_s=None if p90 is None else round(p90, 1))
            print(name.ljust(40), rep[name], flush=True)
    (OUT / 'slide_report.json').write_text(json.dumps(rep, indent=1), encoding='utf-8')


if __name__ == '__main__':
    main()
