"""Check the labelled takes (Tools/Mocap/label_takes.py): per-marker consistency and a stick-figure sheet per take.

    py -I Tools/Mocap/check_labelled.py [--session Resources/Mocap/Session_2026-11-23] [Take ...]

For every frame and marker, the distances to the other markers on its bone (label_takes.SEGMENTS) are compared with
their median over the take; a marker more than 4 spreads (Labelled/donors.json) off on the median partner counts as
suspect (a swap, a ghost jump or a poor fill). Also listed: markers whose median bone distances in the take differ from
the clean takes by over 25 mm (re-stuck markers, or a label wrong for the whole take). Prints the suspect share per
take and its worst markers, and draws Labelled/Sheets/<Take>.png: 10 frames across the take, front and side views,
left side blue and right side red, filled samples drawn hollow.
"""
import argparse
import json
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from c3d_io import read_c3d  # noqa: E402
from label_takes import anatomical  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
BONES = [('LFHD', 'RFHD'), ('LBHD', 'RBHD'), ('LFHD', 'LBHD'), ('RFHD', 'RBHD'), ('C7', 'T10'), ('CLAV', 'STRN'),
         ('C7', 'LSHO'), ('C7', 'RSHO'), ('CLAV', 'LSHO'), ('CLAV', 'RSHO'),
         ('LASI', 'RASI'), ('LPSI', 'RPSI'), ('LASI', 'LPSI'), ('RASI', 'RPSI')]
for s in 'LR':
    BONES += [(s + a, s + b) for a, b in (('SHO', 'UPA'), ('UPA', 'ELB'), ('ELB', 'FRM'), ('FRM', 'WRA'), ('FRM', 'WRB'),
                                          ('WRA', 'WRB'), ('WRA', 'FIN'), ('WRB', 'FIN'), ('ASI', 'HIP'), ('HIP', 'THI'),
                                          ('THI', 'KNE'), ('KNE', 'TIB'), ('TIB', 'ANK'), ('ANK', 'HEE'), ('HEE', 'TOE'),
                                          ('ANK', 'MT5'), ('MT5', 'TOE'))]


def suspect(P, labels, mu, sd, partners=8):
    """E (frames, markers): median over the marker's bone partners of |distance - this take's median| / spread, and
    the take's median bone lengths' largest offset from the clean takes (mm) per marker."""
    n, m = P.shape[:2]
    E = np.zeros((n, m))
    shift = np.zeros(m)
    for j in range(m):
        order = [labels.index(k) for k in anatomical(labels[j])]
        if len(order) < 2:
            order = [k for k in np.argsort(sd[j]) if k != j and sd[j, k] < 30][:partners]
        D = np.linalg.norm(P[:, order] - P[:, j:j + 1], axis=-1)
        own = np.nanmedian(D, 0)
        shift[j] = np.nanmax(np.abs(own - mu[j, order]))
        E[:, j] = np.median(np.abs(D - own) / np.maximum(sd[j, order], 6), 1)
    return E, shift


def sheet(P, labels, filled, path, title):
    import matplotlib
    matplotlib.use('Agg')
    import matplotlib.pyplot as plt
    idx = {l: i for i, l in enumerate(labels)}
    frames = np.linspace(0, len(P) - 1, 10).astype(int)
    fig, axes = plt.subplots(2, 10, figsize=(30, 7))
    for c, f in enumerate(frames):
        X = P[f]
        cen = np.nanmean(X[[idx[k] for k in ('LASI', 'RASI', 'LPSI', 'RPSI')]], 0)
        for r, (a, b) in enumerate(((0, 2), (1, 2))):
            ax = axes[r, c]
            for u, v in BONES:
                col = 'tab:blue' if u.startswith('L') else 'tab:red' if u.startswith('R') else 'k'
                p, q = X[idx[u]], X[idx[v]]
                ax.plot([p[a] - cen[a], q[a] - cen[a]], [p[b], q[b]], color=col, lw=1.2)
            for i, l in enumerate(labels):
                col = 'tab:blue' if l.startswith('L') else 'tab:red' if l.startswith('R') else 'k'
                ax.scatter(X[i, a] - cen[a], X[i, b], s=10, facecolors='none' if filled[f, i] else col, edgecolors=col)
            ax.set_xlim(-1000, 1000)
            ax.set_ylim(-50, 2000)
            ax.set_aspect('equal')
            ax.set_xticks([])
            ax.set_yticks([])
            if r == 0:
                ax.set_title(f'f{f}', fontsize=9)
    fig.suptitle(title)
    fig.tight_layout()
    fig.savefig(path, dpi=60)
    plt.close(fig)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--session', default=str(ROOT / 'Resources/Mocap/Session_2026-11-23'))
    ap.add_argument('--no-sheets', action='store_true')
    ap.add_argument('--subject', default='Subject 2', help="take-name prefix, e.g. 'Subject 1'")
    ap.add_argument('takes', nargs='*')
    a = ap.parse_args()
    lab = Path(a.session) / 'Labelled'
    d = json.loads((lab / 'donors.json').read_text(encoding='utf-8'))
    mu, sd = np.array(d['mean']), np.array(d['sd'])
    (lab / 'Sheets').mkdir(exist_ok=True)
    report = json.loads((lab / 'label_report.json').read_text(encoding='utf-8'))
    takes = a.takes or [p.stem for p in sorted(lab.glob(f'{a.subject}_*.c3d'))]
    out = {}
    for t in takes:
        t = t if t.startswith(a.subject + '_') else f'{a.subject}_{t}'
        c = read_c3d(str(lab / f'{t}.c3d'))
        labels = c['labels']
        assert labels == d['labels']
        P = c['points'][:, :, :3].astype(float)
        gap = c['points'][:, :, 3] < 0
        P[gap] = np.nan
        E, shift = suspect(P, labels, mu, sd)
        bad = E > 4
        worst = sorted(((float(bad[:, j].mean()), labels[j]) for j in range(len(labels))), reverse=True)[:4]
        moved = sorted(((float(shift[j]), labels[j]) for j in range(len(labels))), reverse=True)[:4]
        out[t] = dict(suspect_share=round(float(np.nanmean(bad)), 4), worst={l: round(v, 3) for v, l in worst if v > 0.01},
                      bone_length_shift_mm={l: round(v) for v, l in moved if v > 25})
        print(t[10:].ljust(10), json.dumps(out[t]), flush=True)
        if not a.no_sheets:
            filled = np.zeros_like(gap)
            filled_labels = report.get(t, {}).get('filled', {})
            sheet(np.nan_to_num(P), labels, filled, lab / 'Sheets' / f'{t}.png', f"{t}  suspect {out[t]['suspect_share']:.3f}  filled {sum(filled_labels.values())}")
    (lab / 'check_report.json').write_text(json.dumps(out, indent=1), encoding='utf-8')


if __name__ == '__main__':
    main()
