"""Find pops (a joint jumping between two frames) in a showcase recording from its pose trace.

    py -I Tools/Mocap/check_showcase_motion.py [Saved/Logs/MocapShowcase.log]

os.PlayShowcase logs `ShowcasePose <engine frame> <fighter> <x y z for each traced bone> <ragdoll> <track step>` every
frame (UOpenStanceCombatDebugSubsystem::Tick). For each fighter and bone this reports the frames whose acceleration is
far above the motion around it, with the caption showing then: those are the jumps a viewer sees, whether the clip, a
blend, the ragdoll hand-off or a get-up caused them. A clean recording lists nothing.
"""
import math
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LOG = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'Saved/Logs/MocapShowcase.log'
BONES = ['pelvis', 'head', 'hand_l', 'hand_r', 'lowerarm_l', 'lowerarm_r', 'foot_l', 'foot_r', 'calf_l', 'calf_r']


def main():
    frames = {0: [], 1: []}
    captions = []
    for line in LOG.read_text(encoding='utf-8', errors='replace').splitlines():
        m = re.search(r'ShowcasePose (\d+) (\d) (.*)$', line)
        if m:
            vals = m.group(3).split()
            pts = [tuple(float(v) for v in vals[3 * k:3 * k + 3]) for k in range(len(BONES))]
            extra = vals[3 * len(BONES) + 2:]
            clip = f'{extra[0]} blend {extra[1]}' + (' FLIPPED' if len(extra) >= 3 and extra[2] == 'flipped' else '') if len(extra) >= 2 else ''
            frames[int(m.group(2))].append((int(m.group(1)), pts, vals[3 * len(BONES)] == '1', int(vals[3 * len(BONES) + 1]), clip))
            continue
        m = re.search(r'Showcase caption: (.*)$', line)
        if m and frames[0]:
            captions.append((frames[0][-1][0], m.group(1)[:60]))

    def caption_at(f):
        text = ''
        for f0, c in captions:
            if f0 <= f:
                text = c
        return text

    total = 0
    for fighter, seq in frames.items():
        n = len(seq)
        for b, bone in enumerate(BONES):
            acc = [0.0] * n
            for i in range(1, n - 1):
                p0, p1, p2 = seq[i - 1][1][b], seq[i][1][b], seq[i + 1][1][b]
                acc[i] = math.dist([p2[k] - 2 * p1[k] + p0[k] for k in range(3)], (0, 0, 0))
            for i in range(2, n - 2):
                around = sorted(acc[max(1, i - 8):i - 1] + acc[i + 2:i + 9])
                ref = around[len(around) // 2] if around else 0.0
                if acc[i] > 2.0 and acc[i] > 5 * ref + 1.0:
                    total += 1
                    f, _, rag, step, clip = seq[i]
                    prev_clip = seq[i - 1][4]
                    print(f'fighter {fighter} {bone:10s} frame {f:5d} step {step:5d} accel {acc[i]:6.1f} cm/f2 (around {ref:4.1f})'
                          f'{" ragdoll" if rag else ""} | {clip}{" (was " + prev_clip + ")" if prev_clip.split(" ")[0] != clip.split(" ")[0] else ""} | {caption_at(f)}')
    print(f'{total} pops in {len(frames[0])} frames')


if __name__ == '__main__':
    main()
