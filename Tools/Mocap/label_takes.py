"""Label, repair and gap-fill the Subject 2 capture takes before they are cut into clips.

    py -I Tools/Mocap/label_takes.py [--session Resources/Mocap/Session_2026-11-23] [Take ...]

Many takes left Vicon Nexus only partly labelled: markers drop out into unlabelled `*N` trajectories partway through
(FTW-06 onwards, HIT-09), and the CHM takes have no labels at all. Ghost reflections (some on the ceiling) and several
markers' fragments share the `*` slots. For each take this:
  1. splits every trajectory into fragments (contiguous runs, also broken where a point jumps further than a marker
     can move in one frame);
  2. bootstraps labels where a take has few: the frame with the most points on the body is matched to the calibration
     T-pose (Subject 2_TPose01) by turning and moving it until the most markers line up, then a one-to-one assignment;
  3. checks the existing labels: a labelled fragment that its neighbouring markers place more than 6 cm away is
     treated as unlabelled (a swap or a ghost);
  4. grows the labels: a missing marker is predicted from its most rigid neighbours (learned from the clean takes:
     the markers whose distance to it varies least), carried by a rigid fit from the nearest frame where the marker
     and those neighbours were all seen; the unlabelled fragment that sits on the prediction is given the label;
     repeated until nothing changes;
  5. searches each limb's labels for a whole-take swap (the permutation whose distances best fit the clean takes);
  6. fills the gaps left with the same neighbour prediction from both sides of the gap, crossfaded and matched to
     the gap's edges (or a cubic for short gaps with no neighbours), and reports any still open; then takes out
     one- to few-frame spikes (over 35 mm off their neighbours' midpoint) by a cubic through the samples around.
Markers re-stuck elsewhere during the session are left where they were: each take's own opening T-pose calibrates
the MotionBuilder actor (Tools/Mocap/prepare_takes.py).
Writes <session>/Labelled/<Take>.c3d (a new C3D with just the 42 labelled markers, same rate and frames) and
label_report.json. The source C3Ds are only read.
"""
import argparse
import itertools
import json
import sys
from pathlib import Path

import numpy as np
from scipy.interpolate import CubicSpline
from scipy.optimize import linear_sum_assignment

sys.path.insert(0, str(Path(__file__).resolve().parent))
from c3d_io import read_c3d, write_c3d  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
SUBJECT = 'Subject 2'           # the performer's take-name prefix (--subject)
CALIBRATION = 'Subject 2_TPose01'   # (--calibration)
JUMP = 110          # mm in one frame (13 m/s at 120 Hz): more is a different point
DONORS = 4
MAX_TEMPLATE_GAP = 900
# Markers whose filled samples are written out as gaps (left to the solver) instead of guessed: in the bow (IDL-19) the
# hanging arms hid the hip markers for the whole bend, and a fill carried from upright standing put them where the
# flexed hip is not, so the solve twisted the pelvis to reach them.
LEAVE_GAPS = {'Subject 2_IDL-19': ('RHIP', 'LHIP')}
# Markers on one bone (joint markers on both bones they sit between): the only pairs whose distance holds in any pose.
# The clean takes are guards and steps, where knees and elbows barely bend, so their spreads alone over-trust joints.
SEGMENTS = [('LFHD', 'RFHD', 'LBHD', 'RBHD'), ('C7', 'T10', 'CLAV', 'STRN'),
            ('LASI', 'RASI', 'LPSI', 'RPSI', 'LHIP', 'RHIP')]
for _s in 'LR':
    SEGMENTS += [tuple(_s + m for m in seg) for seg in (('THI', 'KNE'), ('KNE', 'TIB', 'ANK'), ('ANK', 'HEE', 'TOE', 'MT5'),
                                                         ('SHO', 'UPA', 'ELB'), ('ELB', 'FRM', 'WRA', 'WRB'), ('WRA', 'WRB', 'FIN'))]


# Label groups searched for whole-take swaps (a Nexus labelling model that swapped two markers for a whole take)
SWAP_GROUPS = [('LFHD', 'RFHD', 'LBHD', 'RBHD'), ('C7', 'T10', 'CLAV', 'STRN'), ('LASI', 'RASI', 'LPSI', 'RPSI', 'LHIP', 'RHIP')]
for _s in 'LR':
    SWAP_GROUPS += [tuple(_s + m for m in ('THI', 'KNE', 'TIB', 'ANK', 'HEE', 'TOE', 'MT5')),
                    tuple(_s + m for m in ('SHO', 'UPA', 'ELB', 'FRM', 'WRA', 'WRB', 'FIN'))]

# Rigid marker groups re-matched against the take's own calibration-pose shape (Labeller.rematch_groups): the group, the
# marker it is searched around, and how far from it (mm) its markers can be
# (the anchor's distance to the group's first marker must also hold as in the calibration pose: shin, forearm). The
# head and pelvis are left out: their markers are seldom lost, and soft tissue over the hips misleads the fit.
GROUPS = []
for _s in 'LR':
    GROUPS += [((_s + 'ANK', _s + 'HEE', _s + 'TOE', _s + 'MT5'), _s + 'KNE', 650),
               ((_s + 'WRA', _s + 'WRB', _s + 'FIN'), _s + 'FRM', 300)]


def anatomical(l):
    return {m for seg in SEGMENTS if l in seg for m in seg if m != l}


def kabsch(A, B):
    """Rigid transforms taking A (k,3) or (n,k,3) onto B (n,k,3): returns R (n,3,3), t (n,3)."""
    if A.ndim == 2:
        A = np.broadcast_to(A, B.shape)
    ca, cb = A.mean(1), B.mean(1)
    H = np.einsum('nki,nkj->nij', A - ca[:, None], B - cb[:, None])
    U, _, Vt = np.linalg.svd(H)
    d = np.sign(np.linalg.det(np.einsum('nij,njk->nik', U, Vt)))
    D = np.zeros_like(H)
    D[:, 0, 0] = 1
    D[:, 1, 1] = 1
    D[:, 2, 2] = d
    R = np.einsum('nji,njk,nlk->nil', Vt, D, U)   # (U D Vt)^T = V D U^T
    t = cb - np.einsum('nij,nj->ni', R, ca)
    return R, t


def load(path):
    c = read_c3d(str(path))
    P = c['points'][:, :, :3].astype(np.float64)
    P[c['points'][:, :, 3] < 0] = np.nan
    return [l.upper() for l in c['labels']], P


def donor_table(session, labels):
    """For each label, the other labels ranked by how little their distance to it varies over the clean takes."""
    cache = session / 'Labelled/donors.json'
    if cache.exists():
        d = json.loads(cache.read_text(encoding='utf-8'))
        if d['labels'] == labels and 'reach' in d:
            return d['donors'], np.array(d['mean']), np.array(d['sd']), np.array(d['reach']), [np.array(r) for r in d['tposes']]
    stacks, tposes = [], []
    for f in sorted(session.glob(f'{SUBJECT}_*.c3d')):
        L, P = load(f)
        if sum(not l.startswith('*') for l in L) < 42 or np.isnan(P[:, [L.index(l) for l in labels]]).mean() > 0.01:
            continue
        Q = P[:, [L.index(l) for l in labels]]
        stacks.append(Q[::3])
        # the opening T-pose (wrists far apart) as a bootstrap reference
        wide = np.linalg.norm((Q[:, labels.index('LWRA')] - Q[:, labels.index('RWRA')])[:, :2], axis=1) > 1300
        ok = wide & ~np.isnan(Q[:, :, 0]).any(1)
        if ok[:300].any():
            tposes.append(Q[int(np.where(ok[:300])[0][len(np.where(ok[:300])[0]) // 2])])
    X = np.concatenate(stacks)
    pel = X[:, [labels.index(k) for k in ('LASI', 'RASI', 'LPSI', 'RPSI')]].mean(1)
    reach = np.nanmax(np.linalg.norm(X - pel[:, None], axis=-1), 0)
    D = np.linalg.norm(X[:, :, None] - X[:, None, :], axis=-1)
    sd = np.nanstd(D, 0)
    mean = np.nanmean(D, 0)
    donors = {}
    for i, l in enumerate(labels):
        score = sd[i] + 0.02 * mean[i]
        score[i] = np.inf
        donors[l] = [labels[j] for j in np.argsort(score)[:10]]
    cache.parent.mkdir(parents=True, exist_ok=True)
    cache.write_text(json.dumps(dict(labels=labels, donors=donors, from_frames=int(len(X)), mean=mean.round(1).tolist(),
                                     sd=sd.round(2).tolist(), reach=reach.round(1).tolist(),
                                     tposes=[t.round(1).tolist() for t in tposes]), indent=1), encoding='utf-8')
    return donors, mean, sd, reach, tposes


class Labeller:
    def __init__(self, labels, P, cal, donors, mean, sd, reach, tposes):
        self.labels = labels                     # the 42 target labels
        self.n = len(P)
        self.cal = cal                           # (42,3) calibration pose
        self.tposes = [cal] + list(tposes)       # bootstrap references: every clean take's opening T-pose
        self.mu, self.sd = mean.copy(), sd.copy()
        self.mu0, self.sd0 = mean, sd           # the clean takes' distances, kept for the swap search
        # mm from the pelvis centre: the most a marker (or its other-side twin) gets in the clean takes, + margin
        twin = [labels.index(('R' + l[1:]) if l[0] == 'L' else ('L' + l[1:]) if l[0] == 'R' else l)
                if (('R' + l[1:]) if l[0] == 'L' else ('L' + l[1:]) if l[0] == 'R' else l) in labels else i for i, l in enumerate(labels)]
        self.reach = np.maximum(reach, reach[twin]) + 200
        self.pel_idx = [labels.index(k) for k in ('LASI', 'RASI', 'LPSI', 'RPSI')]
        # prediction donors: the marker's own bone first (by measured spread), then the data's ranking
        self.donors = {}
        for l, ds in donors.items():
            j = labels.index(l)
            anat = sorted(anatomical(l), key=lambda m: sd[j, labels.index(m)])
            self.donors[l] = anat + [d for d in ds if d not in anat]
        self.anat = {l: [labels.index(m) for m in sorted(anatomical(l), key=lambda m: sd[labels.index(l), labels.index(m)])]
                     for l in labels}
        self.known = np.full((self.n, len(labels), 3), np.nan)
        self.src = np.full((self.n, len(labels)), -1)   # which fragment each known sample came from
        self.frags = []
        self.events = []

    # -- fragments -------------------------------------------------------------------------------------------------
    def add_fragments(self, slot_labels, P):
        for s, l in enumerate(slot_labels):
            ok = ~np.isnan(P[:, s, 0])
            idx = np.where(ok)[0]
            if not len(idx):
                continue
            cuts = np.where(np.diff(idx) > 1)[0] + 1
            for run in np.split(idx, cuts):
                X = P[run, s]
                step = np.linalg.norm(np.diff(X, axis=0), axis=1)
                for part in np.split(np.arange(len(run)), np.where(step > JUMP)[0] + 1):
                    fr = run[part]
                    Y = P[fr, s]
                    static = len(fr) > 240 and np.ptp(Y, 0).max() < 8
                    self.frags.append(dict(id=len(self.frags), frames=fr, X=Y, slot=s, given=None if l.startswith('*') else l,
                                           label=None, static=bool(static)))

    def assign(self, F, l, why):
        j = self.labels.index(l)
        free = np.isnan(self.known[F['frames'], j, 0])
        fr = F['frames'][free]
        self.known[fr, j] = F['X'][free]
        self.src[fr, j] = F['id']
        F['label'] = l
        self.events.append((why, l, F['id'], int(F['frames'][0]), int(len(F['frames']))))

    def unassign(self, F):
        j = self.labels.index(F['label'])
        mine = self.src[:, j] == F['id']
        self.known[mine, j] = np.nan
        self.src[mine, j] = -1
        F['label'] = None

    def pelvis(self, frames):
        K = self.known[frames][:, self.pel_idx]
        n = (~np.isnan(K[:, :, 0])).sum(1)
        c = np.nanmean(K, 1)
        c[n < 3] = np.nan
        return c

    def out_of_reach(self, frames, X, j):
        """Share of frames where X is further from the pelvis than marker j ever gets."""
        d = np.linalg.norm(X - self.pelvis(frames), axis=1)
        ok = ~np.isnan(d)
        return float((d[ok] > self.reach[j]).mean()) if ok.any() else 0.0

    def adapt_mu(self, support=300, mad_max=10):
        """Use this take's own bone distances where its given labels agree with themselves: markers were re-stuck
        during the session, so a few sit a little away from where the early takes had them."""
        n = 0
        for j, l in enumerate(self.labels):
            for k in self.anat[l]:
                D = np.linalg.norm(self.known[:, j] - self.known[:, k], axis=1)
                D = D[~np.isnan(D)]
                if len(D) < support:
                    continue
                med = np.median(D)
                mad = np.median(np.abs(D - med))
                if mad < mad_max:
                    self.mu[j, k] = self.mu[k, j] = med
                    self.sd[j, k] = self.sd[k, j] = max(self.sd[j, k], 1.4826 * mad)
                    n += 1
        return n // 2

    # -- prediction ------------------------------------------------------------------------------------------------
    def predict(self, l, frames, g):
        """Position of label l at frames, carried from template frame g (or 'cal') by a rigid fit of its donors."""
        j = self.labels.index(l)
        if g == 'cal':
            T = self.cal
            tl = T[j]
        else:
            T = self.known[g]
            tl = T[j]
        out = np.full((len(frames), 3), np.nan)
        cand = [d for d in self.donors[l] if not np.isnan(T[self.labels.index(d), 0])]
        cov = [(d, (~np.isnan(self.known[frames, self.labels.index(d), 0])).mean()) for d in cand]
        use = [d for d, c in cov if c >= 0.85][:DONORS]
        if len(use) < 3:
            use = [d for d, c in sorted(cov, key=lambda x: -x[1]) if c > 0.3][:DONORS]
        if len(use) < 3:
            return out
        di = [self.labels.index(d) for d in use]
        B = self.known[frames][:, di]
        ok = ~np.isnan(B[:, :, 0]).any(1)
        if not ok.any():
            return out
        R, t = kabsch(T[di], B[ok])
        out[ok] = np.einsum('nij,j->ni', R, tl) + t
        return out

    def templates(self, l, a, b):
        """The nearest frames before a and after b where l was seen."""
        j = self.labels.index(l)
        seen = np.where(~np.isnan(self.known[:, j, 0]))[0]
        before = seen[seen < a]
        after = seen[seen > b]
        out = []
        if len(before) and a - before[-1] <= MAX_TEMPLATE_GAP:
            out.append(int(before[-1]))
        if len(after) and after[0] - b <= MAX_TEMPLATE_GAP:
            out.append(int(after[0]))
        return out

    def cost(self, F, l):
        """Median distance (mm) between fragment F and label l's prediction, near the template end."""
        j = self.labels.index(l)
        fr = F['frames']
        if (~np.isnan(self.known[fr, j, 0])).sum() > 2 or self.out_of_reach(fr, F['X'], j) > 0.05:
            return np.inf, None
        best = (np.inf, None)
        tps = self.templates(l, fr[0], fr[-1])
        for g in tps or ['cal']:
            sel = slice(0, 30) if g == 'cal' or g < fr[0] else slice(-30, None)
            ff = fr[sel]
            pr = self.predict(l, ff, g)
            d = np.linalg.norm(pr - F['X'][sel], axis=1)
            d = d[~np.isnan(d)]
            if len(d) < min(3, len(ff)):
                continue
            gap = 0 if g == 'cal' else (fr[0] - g if g < fr[0] else g - fr[-1])
            c = float(np.median(d)) - min(gap, 600) * 0.0   # reported raw; threshold grows with gap
            lim = 30 + min(gap, 600) * 0.05 if g != 'cal' else 60
            if c < lim and c < best[0]:
                best = (c, g)
        return best

    def dist_cost(self, F, l):
        """How far (in standard deviations) F's distances to the markers seen with it are from l's usual distances."""
        j = self.labels.index(l)
        fr = F['frames']
        if (~np.isnan(self.known[fr, j, 0])).sum() > 2 or self.out_of_reach(fr, F['X'], j) > 0.05:
            return np.inf
        return self.dist_error(F['frames'], F['X'], j)

    def dist_error(self, fr, X, j, partners=8):
        """Median over frames of the median over l's most rigid seen partners of |distance - usual| / spread: the median
        across partners keeps one wrongly labelled partner from deciding."""
        seen = ~np.isnan(self.known[fr][:, :, 0])
        order = [m for m in self.anat[self.labels[j]] if seen[:, m].mean() >= 0.5]
        if len(order) < 2:
            order = [m for m in np.argsort(self.sd[j]) if m != j and self.sd[j, m] < 30 and seen[:, m].mean() >= 0.5][:partners]
        if len(order) < 2:
            return np.inf
        D = np.linalg.norm(self.known[fr][:, order] - X[:, None], axis=-1)
        E = np.abs(D - self.mu[j, order]) / np.maximum(self.sd[j, order], 6)
        return float(np.nanmedian(np.nanmedian(E, 1)))

    # -- passes ----------------------------------------------------------------------------------------------------
    def take_given(self):
        for F in self.frags:
            if F['given'] in self.labels:
                self.assign(F, F['given'], 'given')

    def check_given(self):
        """Unlabel given fragments that their neighbours place far from where they are (swaps, ghosts)."""
        dropped = 0
        # every given fragment against its usual distances to the other markers (robust to a few wrong partners)
        for F in self.frags:
            if F['label'] is None:
                continue
            l = F['label']
            self.unassign(F)
            e = self.dist_error(F['frames'], F['X'], self.labels.index(l))
            if np.isfinite(e) and e > 4.0:
                dropped += 1
                self.events.append(('dropped', l, F['id'], int(F['frames'][0]), int(len(F['frames'])), round(e, 1)))
            else:
                self.assign(F, l, 'given')
        # short given fragments that their neighbours' rigid fit places far away
        for F in sorted(self.frags, key=lambda F: len(F['frames'])):
            if F['label'] is None or len(F['frames']) > 0.6 * self.n:
                continue
            l = F['label']
            self.unassign(F)
            c, g = self.cost(F, l)
            tps = self.templates(l, F['frames'][0], F['frames'][-1])
            if np.isinf(c) and tps:
                dropped += 1
                self.events.append(('dropped', l, F['id'], int(F['frames'][0]), int(len(F['frames']))))
            else:
                self.assign(F, l, 'given')
        return dropped

    def recheck(self, limit=3.5):
        """Unlabel any labelled fragment (given or grown) whose distances to the others no longer fit its label."""
        out = 0
        for F in sorted(self.frags, key=lambda F: len(F['frames'])):
            if F['label'] is None or len(F['frames']) < 5:
                continue
            l = F['label']
            self.unassign(F)
            e = self.dist_error(F['frames'], F['X'], self.labels.index(l))
            if np.isfinite(e) and e > limit:
                out += 1
                self.events.append(('rechecked', l, F['id'], int(F['frames'][0]), int(len(F['frames'])), round(e, 1)))
            else:
                self.assign(F, l, 'kept')
        return out

    def prune(self, limit=5.0, mm=25.0):
        """Drop single samples that their own bone's markers disagree with (a fragment that switched markers without a
        jump, a ghost merged into a trajectory); the fill puts them back from the neighbours."""
        out = 0
        K = self.known
        for j, l in enumerate(self.labels):
            part = self.anat[l]
            if len(part) < 2:
                continue
            D = np.linalg.norm(K[:, part] - K[:, j:j + 1], axis=-1)
            err = np.abs(D - self.mu[j, part])
            E = err / np.maximum(self.sd[j, part], 6)
            n_ok = (~np.isnan(D)).sum(1)
            bad = (n_ok >= 2) & (np.nanmedian(E, 1) > limit) & (np.nanmedian(err, 1) > mm)
            far = np.linalg.norm(K[:, j] - self.pelvis(np.arange(self.n)), axis=1) > self.reach[j]
            bad = (bad | far) & ~np.isnan(K[:, j, 0])
            if bad.any():
                K[bad, j] = np.nan
                self.src[bad, j] = -1
                out += int(bad.sum())
        return out

    def unswap(self, gain=0.6):
        """Search each label group for the permutation of its tracks whose median distances best fit the clean takes;
        apply it when it cuts the misfit by more than (1 - gain)."""
        real = np.where(self.src[:, :, None] >= 0, self.known, np.nan)
        done = []
        for grp in SWAP_GROUPS:
            ix = [self.labels.index(l) for l in grp]
            k = len(ix)
            M = np.full((k, k), np.nan)
            for a in range(k):
                for b in range(k):
                    if a != b:
                        D = np.linalg.norm(real[:, ix[a]] - real[:, ix[b]], axis=1)
                        if (~np.isnan(D)).sum() > 60:
                            M[a, b] = np.nanmedian(D)
            pairs = [(a, b) for a in range(k) for b in range(a + 1, k) if self.sd0[ix[a], ix[b]] < 30]
            if not pairs:
                continue
            A = np.array([p[0] for p in pairs])
            B = np.array([p[1] for p in pairs])
            target = self.mu0[np.array(ix)[A], np.array(ix)[B]]
            w = 1 / np.maximum(self.sd0[np.array(ix)[A], np.array(ix)[B]], 6)
            perms = np.array(list(itertools.permutations(range(k))))
            got = M[perms[:, A], perms[:, B]]
            cost = np.nansum(np.abs(got - target) * w, 1) + np.isnan(got).sum(1) * 5
            best = int(np.argmin(cost))
            ident = 0
            if cost[best] < gain * cost[ident] and cost[ident] - cost[best] > 10:
                perm = perms[best]
                K, S = self.known[:, ix].copy(), self.src[:, ix].copy()
                self.known[:, ix] = K[:, perm]
                self.src[:, ix] = S[:, perm]
                done.append({grp[i]: grp[perm[i]] for i in range(k) if perm[i] != i})
        return done

    def close_gaps(self, longest=120):
        """Last resort for gaps the neighbours could not fill: a cubic through the samples around (up to 1 s)."""
        closed, still = {}, {}
        for j, l in enumerate(self.labels):
            miss = np.isnan(self.known[:, j, 0])
            if not miss.any() or miss.all():
                continue
            t = np.where(~miss)[0]
            cs = CubicSpline(t, self.known[t, j])
            idx = np.where(miss)[0]
            for run in np.split(idx, np.where(np.diff(idx) > 1)[0] + 1):
                if run[0] == 0 or run[-1] == self.n - 1:
                    edge = run[-1] + 1 if run[0] == 0 else run[0] - 1
                    self.known[run, j] = self.known[edge, j]     # take edge (in the T-pose, outside every clip)
                elif len(run) <= longest:
                    self.known[run, j] = cs(run)
                else:
                    still[l] = still.get(l, 0) + len(run)
                    continue
                self.src[run, j] = -2
                closed[l] = closed.get(l, 0) + len(run)
        return closed, still

    def despike(self, limit=35.0, rounds=3):
        """Take out one- to few-frame jumps (a ghost for a frame or two inside a trajectory): samples more than `limit`
        mm off the midpoint of their neighbours, then cubic-fill them from the samples around."""
        total = 0
        for _ in range(rounds):
            n = 0
            for j in range(len(self.labels)):
                X = self.known[:, j]
                ok = ~np.isnan(X[:, 0])
                dev = np.full(self.n, np.nan)
                dev[1:-1] = np.linalg.norm(X[1:-1] - (X[:-2] + X[2:]) / 2, axis=1)
                bad = np.nan_to_num(dev) > limit
                if not bad.any():
                    continue
                bad = bad | np.r_[False, bad[:-1]] | np.r_[bad[1:], False]
                good = ok & ~bad
                t = np.where(good)[0]
                if len(t) < 10:
                    continue
                cs = CubicSpline(t, X[t])
                fix = np.where(bad & ok)[0]
                self.known[fix, j] = cs(fix)
                self.src[fix, j] = -2
                n += len(fix)
            total += n
            if not n:
                break
        return total

    def tpose_frames(self, within=600, span=1300):
        """The take's own opening calibration pose (T-pose: wrists over `span` mm apart), as labelled so far."""
        K = self.known[:min(self.n, within)]
        w = np.linalg.norm((K[:, self.labels.index('LWRA')] - K[:, self.labels.index('RWRA')])[:, :2], axis=1)
        idx = np.flatnonzero(np.nan_to_num(w) > span)
        if not len(idx):
            return None
        run = max(np.split(idx, np.flatnonzero(np.diff(idx) > 1) + 1), key=len)
        return run if len(run) >= 24 else None

    def own_calibration(self, near=120.0, apart=25.0, seen_max=0.5, mad_max=12.0):
        """Label markers re-stuck away from where the session calibration had them, from the take's own opening
        calibration pose: a marker still (mostly) unlabelled is predicted there from its rigid partners in the session
        calibration (Subject 2_TPose01) and given the unlabelled trajectory that sits on that prediction (within `near`
        mm, clearly nearer than any other, not on a labelled marker) and keeps a steady distance to the marker's bone
        partners through the take. Only a marker with nothing there (it came off) is left to be rebuilt from the
        calibration pose by fill()."""
        run = self.tpose_frames()
        if run is None:
            return dict(frame=None, labelled={})
        tf = run[len(run) // 2]
        got = {}
        for j, l in enumerate(self.labels):
            if (~np.isnan(self.known[:, j, 0])).mean() > seen_max:
                continue
            pred = self.predict(l, run, 'cal')
            if np.isnan(pred[:, 0]).all():
                continue
            pred = np.nanmedian(pred, 0)
            labelled = self.known[tf][~np.isnan(self.known[tf, :, 0])]
            cands = []
            for F in self.frags:
                if F['label'] is not None or F['static']:
                    continue
                k = np.searchsorted(F['frames'], tf)
                if k >= len(F['frames']) or F['frames'][k] != tf:
                    continue
                x = F['X'][k]
                if len(labelled) and np.linalg.norm(labelled - x, axis=1).min() < apart:
                    continue
                cands.append((float(np.linalg.norm(x - pred)), F))
            cands.sort(key=lambda c: c[0])
            if not cands or cands[0][0] > near or (len(cands) > 1 and cands[1][0] < 2 * cands[0][0]):
                continue
            d, F = cands[0]
            # it rides the marker's bone: steady distances to its labelled partners over the fragment
            steady = []
            for k in self.anat[l]:
                D = np.linalg.norm(F['X'] - self.known[F['frames'], k], axis=1)
                D = D[~np.isnan(D)]
                if len(D) >= 24:
                    steady.append(np.median(np.abs(D - np.median(D))))
            if not steady or np.median(steady) > mad_max:
                continue
            self.assign(F, l, f'own-calibration:{d:.0f}')
            got[l] = dict(mm_from_session_calibration=round(d, 1), frames=int(len(F['frames'])))
        return dict(frame=int(tf), labelled=got)

    def group_template(self, G):
        """The marker group's shape in the take's own opening calibration pose (markers unseen there: carried from the
        session calibration by their partners), else in the session calibration."""
        run = self.tpose_frames()
        gi = [self.labels.index(l) for l in G]
        if run is None:
            return self.cal[gi].copy()
        T = np.nanmedian(self.known[run][:, gi], 0)
        for k, l in enumerate(G):
            if np.isnan(T[k, 0]):
                p = self.predict(l, run, 'cal')
                T[k] = np.nanmedian(p, 0) if not np.isnan(p[:, 0]).all() else self.cal[gi[k]]
        return T

    def rematch_groups(self, rms_ok=12.0, rms_bad=18.0, passes=4, min_frames=12, reach_mm=60.0, gain=5.0):
        """Rigid marker groups (each foot, each hand, the head, the pelvis) checked frame by frame against their shape
        in the take's own calibration pose. Where the labels do not fit that shape (a marker grabbed by its neighbour's
        label, e.g. the ankle taken as the toe when a kicking foot lands) or are missing while unlabelled points sit
        where the group should be, the group's labels are picked again: the assignment of the group's markers to the
        points near its anchor (labelled group points and unlabelled trajectories) that best fits the calibration
        shape (RMS under `rms_ok` mm, as many markers as fit) is given whole fragments, taking the labels off the
        fragments that had them over those frames."""
        changed = {}
        for G, anchor, radius in GROUPS:
            gi = [self.labels.index(l) for l in G]
            T = self.group_template(G)
            ai = self.labels.index(anchor)
            # the anchor-to-first-marker distance (knee to ankle, forearm to wrist) in the take's calibration pose
            run = self.tpose_frames()
            ref = self.known[run] if run is not None else None
            reach = (float(np.nanmedian(np.linalg.norm(ref[:, ai] - ref[:, gi[0]], axis=1)))
                     if ref is not None and not np.isnan(ref[:, [ai, gi[0]], 0]).all(1).all() else float(self.mu[ai, gi[0]]))
            if np.isnan(reach):
                reach = float(self.mu[ai, gi[0]])
            for _ in range(passes):
                K = self.known[:, gi]
                seen = ~np.isnan(K[:, :, 0])
                rms = np.full(self.n, np.nan)
                ok3 = seen.sum(1) >= 3
                for f in np.flatnonzero(ok3):
                    m = seen[f]
                    R, t = kabsch(T[m], K[f, m][None])
                    rms[f] = np.sqrt(((np.einsum('ij,kj->ki', R[0], T[m]) + t[0] - K[f, m]) ** 2).sum(1).mean())
                bad = (np.nan_to_num(rms, nan=0) > rms_bad) | (seen.sum(1) < len(G))
                bad &= ~np.isnan(self.known[:, ai, 0])
                done_until = -1
                n_fix = 0
                # unlabelled fragments by frame
                for f in np.flatnonzero(bad):
                    if f <= done_until:
                        continue
                    centre = self.known[f, ai]
                    cand = []   # (fragment, point)
                    for j in gi:
                        s = self.src[f, j]
                        if s >= 0 and not np.isnan(self.known[f, j, 0]):
                            cand.append((self.frags[s], self.known[f, j]))
                    for F in self.frags:
                        if F['label'] is not None or F['static']:
                            continue
                        k = np.searchsorted(F['frames'], f)
                        if k < len(F['frames']) and F['frames'][k] == f and np.linalg.norm(F['X'][k] - centre) < radius:
                            cand.append((F, F['X'][k]))
                    if len(cand) < 3:
                        continue
                    X = np.array([c[1] for c in cand])
                    cur_rms = rms[f]
                    consistent = not np.isnan(cur_rms) and cur_rms <= rms_bad
                    held = {q: self.src[f, gi[q]] for q in range(len(G)) if self.src[f, gi[q]] >= 0 and seen[f, q]}
                    best = None
                    # a group that fits keeps its labels (only its missing markers are looked for); one that does not
                    # fit is replaced only by the whole group
                    sizes = range(min(len(G), len(cand)), 2, -1) if consistent else [len(G)] if len(cand) >= len(G) else []
                    for k in sizes:
                        for sub in itertools.combinations(range(len(G)), k):
                            perms = np.array(list(itertools.permutations(range(len(cand)), k)))
                            A = T[list(sub)]
                            B = X[perms]
                            R, t = kabsch(A, B)
                            fit = np.einsum('nij,kj->nki', R, A) + t[:, None]
                            e = np.sqrt(((fit - B) ** 2).sum(-1).mean(-1))
                            # the first marker (ankle, wrist) a shin / forearm from the anchor, as in the calibration
                            if 0 in sub:
                                q0 = list(sub).index(0)
                                d0 = np.linalg.norm(B[:, q0] - centre, axis=1)
                                e = np.where(np.abs(d0 - reach) > reach_mm, np.inf, e)
                            for q in range(len(sub)):
                                F_ = [cand[p][0] for p in perms[:, q]]
                                short = np.array([len(F['frames']) < min_frames and F['label'] is None for F in F_])
                                e = np.where(short, np.inf, e)
                                if consistent and sub[q] in held:
                                    keep = np.array([F['id'] == held[sub[q]] for F in F_])
                                    e = np.where(keep, e, np.inf)
                            if consistent:
                                # every held label kept
                                if any(q not in sub for q in held):
                                    continue
                            i = int(np.argmin(e))
                            if not np.isfinite(e[i]) or e[i] >= rms_ok:
                                continue
                            if not consistent and not np.isnan(cur_rms) and e[i] > cur_rms - gain:
                                continue
                            if best is None or (k, -e[i]) > (best[0], -best[1]):
                                best = (k, float(e[i]), sub, perms[i])
                        if best is not None:
                            break
                    if best is None:
                        continue
                    k, e, sub, perm = best
                    want = {G[s]: cand[p][0] for s, p in zip(sub, perm)}
                    now = {G[q]: self.src[f, gi[q]] for q in range(len(G))}
                    if all(now[l] == F['id'] for l, F in want.items()):
                        continue
                    # give each label its fragment over the fragment's frames
                    span_end = f
                    for l, F in want.items():
                        j = self.labels.index(l)
                        if self.src[f, j] == F['id']:
                            continue
                        if F['label'] is not None and F['label'] != l:
                            self.unassign(F)
                        fr = F['frames']
                        self.known[fr, j] = np.nan
                        self.src[fr, j] = -1
                        # the fragment's frames are taken off whatever else held this label there
                        F['label'] = None
                        self.assign(F, l, f'rematch:{e:.0f}')
                        span_end = max(span_end, int(fr[-1]))
                        changed[l] = changed.get(l, 0) + int(len(fr))
                    # a fragment that lost its frames to another label keeps the label it had elsewhere
                    done_until = span_end
                    n_fix += 1
                if not n_fix:
                    break
        return changed

    def bootstrap(self, min_known=30):
        """Label the frame with the most body points by matching it to the calibration pose."""
        counts = (~np.isnan(self.known[:, :, 0])).sum(1)
        if counts.max() >= min_known:
            return None
        # points per frame from unlabelled, non-static fragments
        at = {}
        for F in self.frags:
            if F['label'] is None and not F['static']:
                for k, f in enumerate(F['frames']):
                    at.setdefault(int(f), []).append((F, k))
        best = None
        for f in range(0, min(self.n, 600), 6):
            pts = at.get(f, [])
            if len(pts) < 30:
                continue
            X = np.array([F['X'][k] for F, k in pts])
            body = (X[:, 2] > 0) & (X[:, 2] < 2100)
            med = np.median(X[body, :2], 0)
            body &= np.linalg.norm(X[:, :2] - med, axis=1) < 1100
            r = None
            for ref in self.tposes:
                m = self.match(X[body], ref)
                if m and (r is None or m[0] < r[0]):
                    r = m
            if r and (best is None or r[0] < best[0]):
                best = (r[0], f, [pts[i] for i in np.where(body)[0]], r[1], r[2])
        if not best:
            return None
        _, f, pts, rows, dist = best
        n = 0
        for (F, _k), j, d in zip([pts[i] for i in rows[0]], rows[1], dist):
            if d < 45 and F['label'] is None and np.isnan(self.known[f, j, 0]):
                self.assign(F, self.labels[j], 'bootstrap')
                n += 1
        return dict(frame=f, matched=n, mean_mm=round(float(best[0]), 1))

    def match(self, X, Y):
        cy = Y[:, :2].mean(0)
        cx = np.median(X[:, :2], 0)
        best = None
        for th in np.radians(np.arange(0, 360, 10)):
            c, s = np.cos(th), np.sin(th)
            Rz = np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])
            t = np.r_[cx - (Rz[:2, :2] @ cy), 0]
            for _ in range(4):
                Yt = Y @ Rz.T + t
                D = np.linalg.norm(Yt[:, None] - X[None], axis=-1)
                r, cidx = linear_sum_assignment(np.minimum(D, 150))
                d = D[r, cidx]
                good = d < 80
                if good.sum() < 10:
                    break
                # refine: yaw + xy only (both stand on the same floor)
                A, B = Y[r[good]], X[cidx[good]]
                ca, cb = A.mean(0), B.mean(0)
                H = (A - ca)[:, :2].T @ (B - cb)[:, :2]
                ang = np.arctan2(H[0, 1] - H[1, 0], H[0, 0] + H[1, 1])
                c, s = np.cos(ang), np.sin(ang)
                Rz = np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])
                t = cb - Rz @ ca
                t[2] = 0
            Yt = Y @ Rz.T + t
            D = np.linalg.norm(Yt[:, None] - X[None], axis=-1)
            r, cidx = linear_sum_assignment(np.minimum(D, 150))
            d = D[r, cidx]
            score = np.minimum(d, 150).mean()
            if best is None or score < best[0]:
                best = (score, (cidx, r), d)
        return best

    def grow(self):
        total = 0
        for rnd in range(40):
            todo = [F for F in self.frags if F['label'] is None and not F['static'] and len(F['frames']) >= 2]
            missing_any = np.isnan(self.known[:, :, 0])
            cands = []
            for F in todo:
                fr = F['frames']
                open_labels = [l for j, l in enumerate(self.labels) if missing_any[fr, j].mean() > 0.8]
                rigid = []
                for l in open_labels:
                    c, g = self.cost(F, l)
                    if np.isfinite(c):
                        rigid.append((c, -len(fr), F['id'], l))
                if rigid:
                    cands += rigid
                    continue
                if len(fr) < 10:
                    continue
                # no rigid prediction (the marker's neighbours are out too): distances to what is seen, with a margin
                dc = sorted((self.dist_cost(F, l), l) for l in open_labels)
                dc = [x for x in dc if np.isfinite(x[0])]
                if dc and dc[0][0] < 1.5 and (len(dc) == 1 or dc[1][0] > 1.8 * dc[0][0]):
                    cands.append((100 + 20 * dc[0][0], -len(fr), F['id'], dc[0][1]))
            if not cands:
                break
            cands.sort()
            taken = set()
            n = 0
            for c, _, fid, l in cands:
                F = self.frags[fid]
                if F['label'] is not None:
                    continue
                j = self.labels.index(l)
                fr = F['frames']
                if (~np.isnan(self.known[fr, j, 0])).sum() > 2 or (fid, l) in taken:
                    continue
                self.assign(F, l, f'grow{rnd}:{c:.0f}')
                taken.add((fid, l))
                n += 1
            total += n
            if not n:
                break
        return total

    def fill(self, rate=120):
        filled, open_gaps = {}, {}
        for j, l in enumerate(self.labels):
            miss = np.isnan(self.known[:, j, 0])
            if not miss.any():
                continue
            if miss.all():
                # never seen in this take (the marker came off): rebuilt from its rigid partners' calibration shape
                X = self.predict(l, np.arange(self.n), 'cal')
                good = ~np.isnan(X[:, 0])
                self.known[good, j] = X[good]
                self.src[good, j] = -3
                filled[l] = int(good.sum())
                if (~good).any():
                    open_gaps[l] = int((~good).sum())
                continue
            idx = np.where(miss)[0]
            for run in np.split(idx, np.where(np.diff(idx) > 1)[0] + 1):
                a, b = int(run[0]), int(run[-1])
                g0 = a - 1 if a > 0 else None
                g1 = b + 1 if b < self.n - 1 else None
                preds = []
                for g in (g0, g1):
                    if g is not None:
                        preds.append((g, self.predict(l, run, g)))
                X = np.full((len(run), 3), np.nan)
                if len(preds) == 2:
                    w = np.linspace(0, 1, len(run) + 2)[1:-1, None]
                    p0, p1 = preds[0][1], preds[1][1]
                    X = np.where(np.isnan(p0), p1, np.where(np.isnan(p1), p0, (1 - w) * p0 + w * p1))
                elif preds:
                    X = preds[0][1]
                if np.isnan(X).any():
                    # the neighbours' shape at the gap's edges was not enough: the calibration pose's shape, moved to
                    # meet the seen samples at the gap's ends
                    C = self.predict(l, run, 'cal')
                    ends = [(g, self.known[g, j] - self.predict(l, np.array([g]), 'cal')[0]) for g in (g0, g1) if g is not None]
                    ends = [(g, o) for g, o in ends if not np.isnan(o).any()]
                    if ends:
                        w = np.linspace(0, 1, len(run) + 2)[1:-1, None]
                        off = ends[0][1] if len(ends) == 1 else (1 - w) * ends[0][1] + w * ends[1][1]
                        C = C + off
                    X = np.where(np.isnan(X), C, X)
                if np.isnan(X).any() and len(run) <= 40 and g0 is not None and g1 is not None:
                    seen = np.where(~miss)[0]
                    near = seen[(seen > a - 20) & (seen < b + 20)]
                    if len(near) >= 4:
                        cs = CubicSpline(near, self.known[near, j])
                        X = np.where(np.isnan(X), cs(run), X)
                if np.isnan(X).any():
                    bad = np.isnan(X[:, 0])
                    open_gaps[l] = open_gaps.get(l, 0) + int(bad.sum())
                good = ~np.isnan(X[:, 0])
                self.known[run[good], j] = X[good]
                self.src[run[good], j] = -2
                filled[l] = filled.get(l, 0) + int(good.sum())
        return filled, open_gaps


def label_take(session, take, labels, cal, donors):
    slot_labels, P = load(session / f'{take}.c3d')
    # Vicon spelt one thigh label two ways in the first session
    slot_labels = ['RTHI' if l == 'RTHi' else l for l in slot_labels]
    L = Labeller(labels, P, cal, *donors)
    L.add_fragments(slot_labels, P)
    L.take_given()
    adapted = L.adapt_mu()
    given = int((~np.isnan(L.known[:, :, 0])).sum())
    boot = L.bootstrap()
    dropped = L.check_given()
    grown = L.grow()
    for _ in range(4):
        if not L.recheck():
            break
        grown += L.grow()
    # markers re-stuck since the session calibration: found in the take's own opening calibration pose, then their
    # own bone distances learnt and the rest of their trajectory grown on
    own_cal = L.own_calibration()
    if own_cal['labelled']:
        adapted += L.adapt_mu(support=120)
        grown += L.grow()
    pruned = L.prune()
    unswapped = L.unswap()
    # rigid groups (feet, hands, head, pelvis) held to their shape in the take's own calibration pose
    rematched = L.rematch_groups()
    if rematched:
        grown += L.grow()
    after_grow = int((~np.isnan(L.known[:, :, 0])).sum())
    # edge smoothing: a filled run joins its neighbours without a step (offset-matched at both ends)
    filled, open_gaps = L.fill()
    closed, open_gaps = L.close_gaps()
    despiked = L.despike()
    # small fill steps at gap edges are taken out by the cut-time low-pass in the prepare scripts
    out = np.full((len(P), len(labels), 4), -1.0, np.float32)
    out[:, :, :3] = np.nan_to_num(L.known)
    out[:, :, 3] = np.where(np.isnan(L.known[:, :, 0]), -1, 0)
    left_as_gaps = {}
    for m in LEAVE_GAPS.get(take, ()):
        j = labels.index(m)
        made = L.src[:, j] < 0          # filled, not seen
        out[made, j, 3] = -1
        out[made, j, :3] = 0
        left_as_gaps[m] = int(made.sum())
    src = read_c3d(str(session / f'{take}.c3d'))
    write_c3d(str(session / 'Labelled' / f'{take}.c3d'), labels, out, src['rate'], src['first_frame'])
    stray = [F for F in L.frags if F['label'] is None and not F['static']]
    rep = dict(left_as_gaps=left_as_gaps, frames=L.n, given_samples=given, bootstrap=boot, own_calibration=own_cal, rematched=rematched, dropped_given=dropped, grown_fragments=grown, pruned_samples=pruned, own_bone_lengths=adapted, unswapped=unswapped, despiked_samples=despiked, cubic_closed=closed,
               labelled_coverage=round(after_grow / (L.n * len(labels)), 4),
               unused_fragment_frames=int(sum(len(F['frames']) for F in stray)),
               unused_fragments_over_60_frames=sum(len(F['frames']) > 60 for F in stray),
               filled=filled, open_gaps=open_gaps)
    return rep, L


def main():
    global SUBJECT, CALIBRATION
    ap = argparse.ArgumentParser()
    ap.add_argument('--session', default=str(ROOT / 'Resources/Mocap/Session_2026-11-23'))
    ap.add_argument('--subject', default='Subject 2', help="take-name prefix, e.g. 'Subject 1'")
    ap.add_argument('--calibration', help='the T-pose take (default <subject>_TPose01)')
    ap.add_argument('takes', nargs='*')
    a = ap.parse_args()
    if a.subject != SUBJECT:
        SUBJECT, CALIBRATION = a.subject, f'{a.subject}_TPose01'
    if a.calibration:
        CALIBRATION = a.calibration if a.calibration.startswith(SUBJECT + '_') else f'{SUBJECT}_{a.calibration}'
    session = Path(a.session)
    (session / 'Labelled').mkdir(exist_ok=True)
    cl, cP = load(session / f'{CALIBRATION}.c3d')
    labels = [l for l in cl if not l.startswith('*')]
    mid = len(cP) // 2
    cal = np.nanmedian(cP[mid - 60:mid + 60, [cl.index(l) for l in labels]], 0)
    donors = donor_table(session, labels)
    rp = session / 'Labelled/label_report.json'
    report = json.loads(rp.read_text(encoding='utf-8')) if rp.exists() else {}
    takes = a.takes or [p.stem for p in sorted(session.glob(f'{SUBJECT}_*.c3d'))]
    for t in takes:
        t = t if t.startswith(SUBJECT + '_') else f'{SUBJECT}_{t}'
        rep, _ = label_take(session, t, labels, cal, donors)
        report[t] = rep
        print(t, json.dumps(rep), flush=True)
    rp.write_text(json.dumps(report, indent=1), encoding='utf-8')


if __name__ == '__main__':
    main()
