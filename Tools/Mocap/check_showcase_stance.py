"""Check a showcase recording's pose trace against what the match says each fighter is doing.

    py -I Tools/Mocap/check_showcase_stance.py [Saved/Logs/MocapShowcase.log]

Reads the `ShowcasePose` lines os.PlayShowcase logs every frame (UOpenStanceCombatDebugSubsystem::Tick): the traced bones,
then the clip, its blend, whether the body is flipped, and the match's stance (R/L), combat state, guard, switching flag
and facing. Reports, as runs of frames with the clip that was showing:

- stance: the foot in front (along the facing) is not the lead foot of the match's stance, outside a side switch, an
  attack (back-leg and spinning kicks change feet on purpose), a knockdown or a ragdoll. A clip played for the wrong
  stance, or its mirror picked the wrong way, shows here.
- arms: a hand far out of the guard (more than ARM_SIDE_CM to the side of the head, or below the pelvis) while the
  fighter is in guard, moving or kicking. Punches, hit reactions, blocks, knockdowns and the opening ceremony move the
  arms on purpose and are skipped.
"""
import math
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LOG = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'Saved/Logs/MocapShowcase.log'
BONES = ['pelvis', 'head', 'hand_l', 'hand_r', 'lowerarm_l', 'lowerarm_r', 'foot_l', 'foot_r', 'calf_l', 'calf_r']
B = {n: i for i, n in enumerate(BONES)}
MIN_RUN = 4            # frames: shorter runs are blends
STANCE_MARGIN_CM = 8   # the other foot must be this far ahead to count as the wrong lead
ARM_SIDE_CM = 42
GUARD_STATES = {'IdleMovement', 'AttackStartup', 'AttackActive', 'AttackRecovery', 'Guarding', 'Feint'}
STANCE_STATES = {'IdleMovement', 'Guarding'}


def parse():
    seq = {0: [], 1: []}
    captions = []
    for line in LOG.read_text(encoding='utf-8', errors='replace').splitlines():
        m = re.search(r'ShowcasePose (\d+) (\d) (.*)$', line)
        if m:
            v = m.group(3).split()
            n = 3 * len(BONES)
            if len(v) < n + 11:
                continue   # a trace from before the stance fields
            pts = [tuple(float(x) for x in v[3 * k:3 * k + 3]) for k in range(len(BONES))]
            rag, step, clip, blend, flip, stance, state, guard, sw, fx, fy = v[n:n + 11]
            seq[int(m.group(2))].append(dict(frame=int(m.group(1)), p=pts, rag=rag == '1', clip=clip, blend=float(blend),
                                              flip=flip == 'flipped', stance=stance, state=state, guard=guard,
                                              sw=sw == '1', facing=(float(fx), float(fy))))
            continue
        m = re.search(r'Showcase caption: (.*)$', line)
        if m and seq[0]:
            captions.append((seq[0][-1]['frame'], m.group(1)[:70]))
    return seq, captions


def runs(seq, bad):
    out, start = [], None
    for i, f in enumerate(seq):
        if bad(f):
            start = i if start is None else start
        elif start is not None:
            out.append((start, i - 1)); start = None
    if start is not None:
        out.append((start, len(seq) - 1))
    return [r for r in out if r[1] - r[0] + 1 >= MIN_RUN]


def main():
    seq, captions = parse()
    if not seq[0]:
        print('no ShowcasePose lines with stance fields in', LOG)
        return

    def caption(frame):
        text = ''
        for f0, c in captions:
            if f0 <= frame:
                text = c
        return text

    def frame_axes(f):
        fx, fy = f['facing']
        n = math.hypot(fx, fy) or 1.0
        fwd = (fx / n, fy / n)
        return fwd, (-fwd[1], fwd[0])   # Unreal is left-handed: right of the facing

    def ahead(f):
        fwd, _ = frame_axes(f)
        l, r = f['p'][B['foot_l']], f['p'][B['foot_r']]
        return (r[0] - l[0]) * fwd[0] + (r[1] - l[1]) * fwd[1]   # > 0: right foot in front

    def wrong_stance(f):
        if f['rag'] or f['sw'] or f['state'] not in STANCE_STATES:
            return False
        a = ahead(f)
        return a < -STANCE_MARGIN_CM if f['stance'] == 'R' else a > STANCE_MARGIN_CM

    def arm_out(f):
        if f['rag'] or f['state'] not in GUARD_STATES or 'Punch' in f['clip'] or f['clip'].startswith(('AS_Mocap_Hit', 'AS_Mocap_Block', 'AS_GetUp')):
            return ''
        _, right = frame_axes(f)
        head, pelvis = f['p'][B['head']], f['p'][B['pelvis']]
        bad = []
        for side in ('l', 'r'):
            h = f['p'][B['hand_' + side]]
            lateral = abs((h[0] - head[0]) * right[0] + (h[1] - head[1]) * right[1])
            if lateral > ARM_SIDE_CM:
                bad.append(f'hand_{side} {lateral:.0f} cm out')
            elif h[2] < pelvis[2]:
                bad.append(f'hand_{side} below the pelvis')
        return ', '.join(bad)

    total = 0
    for fighter in (0, 1):
        s = seq[fighter]
        for a, b in runs(s, wrong_stance):
            total += 1
            f = s[a]
            clips = sorted({x['clip'] for x in s[a:b + 1]})
            print(f'STANCE fighter {fighter} frames {f["frame"]}-{s[b]["frame"]} ({b - a + 1}) match {f["stance"]} {f["state"]} '
                  f'feet say {"R" if ahead(f) > 0 else "L"} ({ahead(f):+.0f} cm){" FLIPPED" if f["flip"] else ""} | {", ".join(clips)} | {caption(f["frame"])}')
        for a, b in runs(s, lambda f: bool(arm_out(f))):
            total += 1
            f = s[a]
            worst = max(s[a:b + 1], key=lambda x: len(arm_out(x)))
            clips = sorted({x['clip'] for x in s[a:b + 1]})
            print(f'ARMS   fighter {fighter} frames {f["frame"]}-{s[b]["frame"]} ({b - a + 1}) {f["state"]} {f["stance"]} {f["guard"]}'
                  f'{" FLIPPED" if f["flip"] else ""}: {arm_out(worst)} | {", ".join(clips)} | {caption(f["frame"])}')
    print(f'{total} problems in {len(seq[0])} frames')


if __name__ == '__main__':
    main()
