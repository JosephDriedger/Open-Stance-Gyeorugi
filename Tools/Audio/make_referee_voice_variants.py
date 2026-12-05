"""Make a referee's voice lines from another recorded referee by changing pitch, pace and tone.

    py Tools/Audio/make_referee_voice_variants.py            (Kelvin -> Jorge, Walter; Vivian -> Bo)
    py Tools/Audio/make_referee_voice_variants.py Jorge Bo   (just those)

Reads Resources/Audio/Referee/<Source>/*.wav (every take) and writes the same file names to
Resources/Audio/Referee/<Target>/, ready for Tools/Unreal/import_referee_voice.py. The audio list
(Docs/Open_Stance_Audio_Recording_List.docx, Referee voice) allows one performer to cover several referees by changing
delivery and, lightly, pitch in editing; heavier shifts start to sound processed, so keep each referee within about
three semitones. Kelvin, Omari and Vivian are recorded voices (Tools/Audio/split_referee_takes.py), not made here.

Pitch is shifted with a phase vocoder (stretch, then resample back to length), pace is a plain stretch, and tone is a
gentle low shelf and high shelf. Output is 48 kHz 16-bit mono, loudness-matched to the source line and peak-limited to -1 dBFS.
"""
import glob
import os
import sys
import wave

import numpy as np
from scipy import signal

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ROOT = os.path.join(REPO, "Resources", "Audio", "Referee")

# target: (source, (semitones, pace (>1 slower), low shelf dB at 200 Hz, high shelf dB at 4 kHz, gain dB))
VOICES = {
    "Jorge": ("Kelvin", (+2.0, 0.96, -1.5, +2.0, 0.0)),   # higher, quicker, brighter
    "Walter": ("Kelvin", (-1.5, 1.08, +1.0, -2.5, 0.0)),  # slightly lower, unhurried, darker
    "Bo": ("Vivian", (-2.0, 0.97, +1.5, -1.0, 0.0)),      # lower, a touch quicker, fuller
}


def read(path):
    w = wave.open(path)
    sr = w.getframerate()
    x = np.frombuffer(w.readframes(w.getnframes()), dtype=np.int16).astype(np.float64) / 32768.0
    return sr, x


def write(path, sr, x):
    o = wave.open(path, "wb")
    o.setnchannels(1)
    o.setsampwidth(2)
    o.setframerate(sr)
    o.writeframes(np.clip(np.round(x * 32767.0), -32768, 32767).astype(np.int16).tobytes())
    o.close()


def stretch(x, rate, n_fft=2048, hop=256):
    """Phase-vocoder time stretch with identity phase locking: rate > 1 makes it longer."""
    win = np.hanning(n_fft)
    pad = np.concatenate([np.zeros(n_fft), x, np.zeros(n_fft)])
    frames = 1 + (len(pad) - n_fft) // hop
    spec = np.array([np.fft.rfft(win * pad[i * hop:i * hop + n_fft]) for i in range(frames)])
    out_hop = hop  # fixed synthesis hop; the read position advances 1/rate frames per output frame
    steps = np.arange(0, frames - 1, 1.0 / rate)
    omega = 2 * np.pi * hop * np.arange(n_fft // 2 + 1) / n_fft
    phase = np.angle(spec[0])
    out = np.zeros(int(len(steps) * out_hop + n_fft + 2))
    norm = np.zeros_like(out)
    for k, t in enumerate(steps):
        i = int(t)
        frac = t - i
        a, b = spec[i], spec[i + 1]
        mag = (1 - frac) * np.abs(a) + frac * np.abs(b)
        dphi = np.angle(b) - np.angle(a) - omega
        dphi -= 2 * np.pi * np.round(dphi / (2 * np.pi))
        # identity phase locking: bins follow the phase of their nearest spectral peak
        peaks = signal.argrelmax(mag, order=2)[0]
        if len(peaks):
            nearest = peaks[np.clip(np.searchsorted(peaks, np.arange(len(mag))), 0, len(peaks) - 1)]
            locked = phase[nearest] + (np.angle(a) - np.angle(a[nearest]))
        else:
            locked = phase
        frame = np.fft.irfft(mag * np.exp(1j * locked)) * win
        s = int(round(k * out_hop))
        out[s:s + n_fft] += frame
        norm[s:s + n_fft] += win ** 2
        phase = phase + omega + dphi
    out /= np.maximum(norm, 1e-3)
    start = int(round(n_fft * rate))
    return out[start:start + int(round(len(x) * rate))]


def shelf(x, sr, freq, gain_db, high):
    """RBJ shelving biquad."""
    if abs(gain_db) < 0.05:
        return x
    a_ = 10 ** (gain_db / 40)
    w0 = 2 * np.pi * freq / sr
    alpha = np.sin(w0) / 2 * np.sqrt(2)
    c = np.cos(w0)
    sq = 2 * np.sqrt(a_) * alpha
    if high:
        b = [a_ * ((a_ + 1) + (a_ - 1) * c + sq), -2 * a_ * ((a_ - 1) + (a_ + 1) * c), a_ * ((a_ + 1) + (a_ - 1) * c - sq)]
        a = [(a_ + 1) - (a_ - 1) * c + sq, 2 * ((a_ - 1) - (a_ + 1) * c), (a_ + 1) - (a_ - 1) * c - sq]
    else:
        b = [a_ * ((a_ + 1) - (a_ - 1) * c + sq), 2 * a_ * ((a_ - 1) - (a_ + 1) * c), a_ * ((a_ + 1) - (a_ - 1) * c - sq)]
        a = [(a_ + 1) + (a_ - 1) * c + sq, -2 * ((a_ - 1) + (a_ + 1) * c), (a_ + 1) + (a_ - 1) * c - sq]
    return signal.lfilter(b, a, x)


def make(x, sr, semitones, pace, low_db, high_db, gain_db):
    ratio = 2 ** (semitones / 12.0)
    y = stretch(x, ratio * pace)                     # longer by ratio*pace...
    y = signal.resample_poly(y, 1000, int(round(ratio * 1000)))  # ...then shorter by ratio: pitch * ratio, length * pace
    y = shelf(y, sr, 200.0, low_db, high=False)
    y = shelf(y, sr, 4000.0, high_db, high=True)
    # match the source line's loudness (RMS of its loud part), then apply the voice's own gain
    def loud_rms(v):
        e = np.abs(v)
        return np.sqrt(np.mean(v[e > 0.1 * e.max()] ** 2))
    y *= loud_rms(x) / max(loud_rms(y), 1e-9) * 10 ** (gain_db / 20)
    fade = int(0.01 * sr)
    r = np.linspace(0, 1, fade)
    y[:fade] *= r
    y[-fade:] *= r[::-1]
    peak = np.abs(y).max()
    limit = 10 ** (-1 / 20)
    if peak > limit:
        y *= limit / peak
    return y


def main():
    targets = sys.argv[1:] or list(VOICES)
    for target in targets:
        if target not in VOICES:
            sys.exit(f"no voice settings for {target}; add it to VOICES")
        source, settings = VOICES[target]
        wavs = sorted(glob.glob(os.path.join(ROOT, source, "*.wav")))
        if not wavs:
            sys.exit(f"no WAVs in {os.path.join(ROOT, source)}")
        out_dir = os.path.join(ROOT, target)
        os.makedirs(out_dir, exist_ok=True)
        for old in glob.glob(os.path.join(out_dir, "*.wav")):
            os.remove(old)  # a source that lost a take must not leave a stale one behind
        for wav in wavs:
            sr, x = read(wav)
            y = make(x, sr, *settings)
            write(os.path.join(out_dir, os.path.basename(wav)), sr, y)
        print(f"{target}: {len(wavs)} lines from {source} {settings}")


if __name__ == "__main__":
    main()
