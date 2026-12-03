"""Cut one referee's recording session into per-cue voice lines, three takes each.

    py Tools/Audio/split_referee_takes.py <recording.wav> <Referee> [--drop 0,61]

The recording is one continuous take of the referee list read in the order below (the order of the Cakewalk Sonar
project OpenStance_RefCommands), each command three times in a row. Every spoken call is found by its level above the
room noise; --drop removes calls by their index (a click, a fluffed or extra take) so exactly three remain per command.
Run with --list first to see the indices, lengths and levels.

Writes Resources/Audio/Referee/<Referee>/<Cue>.wav, <Cue>_2.wav and <Cue>_3.wav, plus the side-and-call lines the game
plays as one cue (ChungGamJeom, HongGamJeom, ChungSeung, HongSeung), each made from the side and the call of the same
take. Output is 48 kHz 16-bit mono, high-passed at 70 Hz, every take brought to the same loudness as the Kelvin set
(-19 dBFS over its loud part) and peak-limited to -1 dBFS. Import with Tools/Unreal/import_referee_voice.py.
"""
import argparse
import os
import wave

import numpy as np
from scipy import signal

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ROOT = os.path.join(REPO, "Resources", "Audio", "Referee")
ORDER = ["Charyeot", "Kyeongrye", "JoonBi", "ShiJak", "KalYeo", "KyeSok", "KeuMan", "GamJeom",
         "Count1", "Count2", "Count3", "Count4", "Count5", "Count6", "Count7", "Count8",
         "Chung", "Hong", "Seung", "KyeShi"]
JOINED = {"ChungGamJeom": ("Chung", "GamJeom"), "HongGamJeom": ("Hong", "GamJeom"),
          "ChungSeung": ("Chung", "Seung"), "HongSeung": ("Hong", "Seung")}
TAKES = 3
TARGET_DB = -19.0
JOIN_GAP = 0.10  # seconds between the side and the call


def read(path):
    w = wave.open(path)
    sr, ch, width = w.getframerate(), w.getnchannels(), w.getsampwidth()
    if width != 2:
        raise SystemExit(f"{path}: expected 16-bit PCM")
    x = np.frombuffer(w.readframes(w.getnframes()), dtype=np.int16).astype(np.float64).reshape(-1, ch).mean(1) / 32768.0
    return sr, x


def write(path, sr, x):
    o = wave.open(path, "wb")
    o.setnchannels(1)
    o.setsampwidth(2)
    o.setframerate(sr)
    o.writeframes(np.clip(np.round(x * 32767.0), -32768, 32767).astype(np.int16).tobytes())
    o.close()


def calls(sr, x, rise=15.0, keep=10.0, merge=0.30, shortest=0.12):
    """Spoken calls as (start, end, peak dB) sample ranges: 10 ms frames rising 15 dB over the room noise, gaps under
    0.3 s merged, then widened while the level stays 10 dB over the noise, with a little pre- and post-roll."""
    hop = sr // 100
    level = 20 * np.log10(np.sqrt(np.convolve(x ** 2, np.ones(hop) / hop, "same")[::hop]) + 1e-9)
    floor = np.percentile(level, 20)
    edges = np.flatnonzero(np.diff(np.r_[0, (level > floor + rise).astype(int), 0])).reshape(-1, 2)
    merged = []
    for a, b in edges:
        if merged and a - merged[-1][1] < merge * 100:
            merged[-1][1] = b
        else:
            merged.append([a, b])
    out = []
    for a, b in merged:
        if b - a < shortest * 100:
            continue
        peak = level[a:b].max()
        while a > 0 and level[a - 1] > floor + keep:
            a -= 1
        while b < len(level) and level[b] > floor + keep:
            b += 1
        out.append((max(0, a - 5) * hop, min(len(level), b + 8) * hop, peak))
    return out


def loud_rms(v):
    e = np.abs(v)
    return np.sqrt(np.mean(v[e > 0.1 * e.max()] ** 2))


def finish(y, sr):
    y = y * (10 ** (TARGET_DB / 20) / max(loud_rms(y), 1e-9))
    fade = int(0.01 * sr)
    ramp = np.linspace(0, 1, fade)
    y[:fade] *= ramp
    y[-fade:] *= ramp[::-1]
    limit = 10 ** (-1 / 20)
    peak = np.abs(y).max()
    return y * (limit / peak) if peak > limit else y


def main():
    p = argparse.ArgumentParser()
    p.add_argument("recording")
    p.add_argument("referee")
    p.add_argument("--drop", default="", help="comma-separated call indices to leave out")
    p.add_argument("--list", action="store_true", help="only print the calls found")
    a = p.parse_args()

    sr, x = read(a.recording)
    x = signal.sosfiltfilt(signal.butter(2, 70, "highpass", fs=sr, output="sos"), x)
    found = calls(sr, x)
    if a.list:
        for i, (s, e, pk) in enumerate(found):
            print(f"{i:3d} {s / sr:7.2f}s  {(e - s) / sr:.2f}s  peak {pk:6.1f} dB")
        return
    drop = {int(i) for i in a.drop.split(",") if i.strip()}
    kept = [c for i, c in enumerate(found) if i not in drop]
    if len(kept) != TAKES * len(ORDER):
        raise SystemExit(f"{len(kept)} calls after dropping {sorted(drop)}; need {TAKES * len(ORDER)}. Run --list.")

    out_dir = os.path.join(ROOT, a.referee)
    os.makedirs(out_dir, exist_ok=True)
    raw = {}
    for n, (s, e, _) in enumerate(kept):
        cue, take = ORDER[n // TAKES], n % TAKES
        raw[cue, take] = x[s:e].copy()
    gap = np.zeros(int(JOIN_GAP * sr))
    for take in range(TAKES):
        suffix = "" if take == 0 else f"_{take + 1}"
        for cue in ORDER:
            write(os.path.join(out_dir, f"{cue}{suffix}.wav"), sr, finish(raw[cue, take], sr))
        for cue, (side, call) in JOINED.items():
            # each part at the target loudness first, so the side is not lost under a loud call
            s, c = finish(raw[side, take], sr), finish(raw[call, take], sr)
            write(os.path.join(out_dir, f"{cue}{suffix}.wav"), sr, finish(np.concatenate([s, gap, c]), sr))
    print(f"{a.referee}: {len(ORDER) + len(JOINED)} cues x {TAKES} takes -> {out_dir}")


if __name__ == "__main__":
    main()
