"""Measure the venue recordings Tools/Unreal/check_audio_mix.py makes (issue #21).

    py Tools/Audio/measure_audio_checks.py [Saved/AudioChecks]

For each <Level>.wav: its length, the match's integrated loudness (ITU-R BS.1770, LUFS: console loudness guidelines ask
about -24 for a whole mix), the crowd's floor in the match (the quiet tenth of its 100 ms levels: the bed under
everything), how loud the match's events get, and the level after the round ends, where the break music should play.
Writes Saved/AudioChecks/levels.txt and a per-second level strip for each recording. With --reel, also writes
Saved/AudioChecks/venue_reel.wav: the training dojang, club dojang, provincial hall and world final stage back to back,
mono, each after a short beep, raised by the same REEL_GAIN_DB so the reel is easy to hear (their levels against each
other are kept).
"""
import glob
import os
import sys
import wave

import numpy as np

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
MATCH_S = 24.0   # check_audio_mix.py: the match is recorded first, then the break
REEL = ["L_TrainingDojang", "L_ClubDojang", "L_ProvincialHall", "L_WorldFinalStage"]
REEL_SR, REEL_GAIN_DB = 32000, 9.0


def loudness(x, sr):
    """Integrated loudness, ITU-R BS.1770-4: K-weighting, 400 ms blocks, the -70 LUFS and relative -10 LU gates."""
    from scipy import signal
    if sr != 48000:
        x = signal.resample_poly(x, 48000, sr, axis=0)
    shelf = ([1.53512485958697, -2.69169618940638, 1.19839281085285], [1.0, -1.69065929318241, 0.73248077421585])
    high = ([1.0, -2.0, 1.0], [1.0, -1.99004745483398, 0.99007225036621])
    k = signal.lfilter(*high, signal.lfilter(*shelf, x, axis=0), axis=0)
    block, hop = 19200, 4800
    starts = range(0, len(k) - block + 1, hop)
    power = np.array([np.sum(np.mean(k[s:s + block] ** 2, axis=0)) for s in starts])
    lufs = -0.691 + 10 * np.log10(np.maximum(power, 1e-12))
    gated = power[lufs > -70]
    if not len(gated):
        return float("-inf")
    relative = -0.691 + 10 * np.log10(np.mean(gated)) - 10
    return -0.691 + 10 * np.log10(np.mean(power[(lufs > -70) & (lufs > relative)]))


def read(path, channels=False):
    with wave.open(path) as w:
        sr, ch, width = w.getframerate(), w.getnchannels(), w.getsampwidth()
        raw = w.readframes(w.getnframes())
    if width == 2:
        x = np.frombuffer(raw, "<i2").astype(float) / 32768.0
    elif width == 4:
        x = np.frombuffer(raw, "<i4").astype(float) / 2 ** 31
    else:
        x = (np.frombuffer(raw, np.uint8).astype(float) - 128) / 128.0
    x = x.reshape(-1, ch)
    return (x if channels else x.mean(axis=1)), sr


def db(v):
    return 20 * np.log10(max(v, 1e-9))


def write_reel(folder):
    from scipy import signal
    gain = 10 ** (REEL_GAIN_DB / 20)
    beep_t = np.arange(int(0.25 * REEL_SR)) / REEL_SR
    beep = 0.25 * np.sin(2 * np.pi * 1000 * beep_t) * np.minimum(1, np.minimum(beep_t, beep_t[::-1]) / 0.01)
    gap = np.zeros(int(0.75 * REEL_SR))
    parts = []
    for name in REEL:
        path = os.path.join(folder, f"{name}.wav")
        if not os.path.exists(path):
            continue
        x, sr = read(path)
        parts += [beep, gap, signal.resample_poly(x, REEL_SR, sr) * gain, gap]
    reel = np.clip(np.concatenate(parts), -1, 1)
    with wave.open(os.path.join(folder, "venue_reel.wav"), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(REEL_SR)
        w.writeframes((reel * 32767).astype("<i2").tobytes())
    return len(reel) / REEL_SR


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    folder = args[0] if args else os.path.join(REPO, "Saved", "AudioChecks")
    lines = []
    for path in sorted(glob.glob(os.path.join(folder, "L_*.wav"))):
        x, sr = read(path)
        block = int(0.1 * sr)
        rms = np.sqrt(np.mean(x[: len(x) // block * block].reshape(-1, block) ** 2, axis=1))
        split = int(MATCH_S / 0.1)
        match, rest = rms[:split], rms[split + 20:]   # skip the end buzzer's 2 s
        name = os.path.splitext(os.path.basename(path))[0]
        lufs = loudness(read(path, channels=True)[0][: int(MATCH_S * sr)], sr)
        lines.append(f"{name}: {len(x) / sr:.1f} s at {sr} Hz; match {lufs:.1f} LUFS, peak {db(np.abs(x).max()):.1f} dBFS; floor {db(np.percentile(match, 10)):.1f} dBFS, "
                     f"median {db(np.median(match)):.1f}, loudest {db(match.max()):.1f}; "
                     f"after the round {db(np.median(rest)) if len(rest) else float('nan'):.1f} dBFS median")
        per_second = [db(np.sqrt(np.mean(x[s * sr:(s + 1) * sr] ** 2))) for s in range(int(len(x) / sr))]
        lines.append("  per second: " + " ".join(f"{v:.0f}" for v in per_second))
    text = "\n".join(lines) or "no recordings"
    open(os.path.join(folder, "levels.txt"), "w", encoding="utf-8").write(text + "\n")
    print(text)
    if "--reel" in sys.argv:
        print(f"reel: {write_reel(folder):.0f} s in {os.path.join(folder, 'venue_reel.wav')}")


if __name__ == "__main__":
    main()
