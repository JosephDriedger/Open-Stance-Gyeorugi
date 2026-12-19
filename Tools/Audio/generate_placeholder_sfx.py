"""Synthesize the placeholder sound effects the match and menus play until the real ones are sourced.

    py Tools/Audio/generate_placeholder_sfx.py

Writes Resources/Audio/Placeholder/SW_<Cue>_<NN>.wav (48 kHz, 16-bit, mono), ready for
Tools/Unreal/import_placeholder_sfx.py, which makes /Game/Audio/Placeholder/SW_<Cue>_<NN>. Everything is generated
here from noise and oscillators, nothing is downloaded, so there is no licence to log. The cues follow the item IDs in
Docs/Open_Stance_Audio_Recording_List.docx; items the game plays more than once a round get 5 variants (10 for steps)
so the game can pick at random without repeats.

Each cue is a stand-in: the game finds its sounds through UOpenStanceAudioSettings (Project Settings > Game > Open
Stance Audio), so a final recording replaces a placeholder there (or by importing it over the same asset name) without
code changes. Output is seeded, so running the script again gives the same files.
"""
import os
import wave

import numpy as np
from scipy import signal

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(REPO, "Resources", "Audio", "Placeholder")
SR = 48000


# --- building blocks -------------------------------------------------------------------------------------------------

def t_axis(seconds):
    return np.arange(int(seconds * SR)) / SR


def env_exp(seconds, decay, attack=0.002):
    """A fast attack and an exponential decay (decay = time to fall to 1/e)."""
    t = t_axis(seconds)
    a = np.clip(t / max(attack, 1e-5), 0.0, 1.0)
    return a * np.exp(-t / decay)


def env_hump(seconds, peak=0.5, shape=2.0):
    """Rises to its peak at peak * seconds and falls back to zero: a swish's shape."""
    t = t_axis(seconds) / seconds
    up = np.clip(t / peak, 0, 1) ** shape
    down = np.clip((1 - t) / (1 - peak), 0, 1) ** shape
    return np.minimum(up, down)


def noise(rng, seconds):
    return rng.standard_normal(int(seconds * SR))


def band(x, lo, hi, order=2):
    sos = signal.butter(order, [lo, hi], btype="bandpass", fs=SR, output="sos")
    return signal.sosfilt(sos, x)


def lowpass(x, hz, order=2):
    return signal.sosfilt(signal.butter(order, hz, btype="lowpass", fs=SR, output="sos"), x)


def highpass(x, hz, order=2):
    return signal.sosfilt(signal.butter(order, hz, btype="highpass", fs=SR, output="sos"), x)


def sweep_sine(seconds, f0, f1, curve=8.0):
    """A sine whose pitch falls (or rises) exponentially from f0 to f1: the body of a thump."""
    t = t_axis(seconds)
    f = f1 + (f0 - f1) * np.exp(-t * curve)
    return np.sin(2 * np.pi * np.cumsum(f) / SR)


def tone(seconds, hz, harmonics=((1, 1.0),), attack=0.004, release=0.03):
    t = t_axis(seconds)
    y = sum(a * np.sin(2 * np.pi * hz * k * t) for k, a in harmonics)
    n = len(t)
    e = np.ones(n)
    na, nr = max(1, int(attack * SR)), max(1, int(release * SR))
    e[:na] = np.linspace(0, 1, na)
    e[-nr:] *= np.linspace(1, 0, nr)
    return y * e


def moving_band(x, centres, q=2.0, block=256):
    """Band-pass noise whose centre follows `centres` (one value per sample): the moving air of a swish."""
    y = np.zeros_like(x)
    zi = None
    for start in range(0, len(x), block):
        c = float(np.clip(centres[min(start, len(centres) - 1)], 80, SR / 2 - 2000))
        lo, hi = c / (1 + 1 / (2 * q)), c * (1 + 1 / (2 * q))
        sos = signal.butter(2, [lo, hi], btype="bandpass", fs=SR, output="sos")
        if zi is None:
            zi = np.zeros((sos.shape[0], 2))
        y[start:start + block], zi = signal.sosfilt(sos, x[start:start + block], zi=zi)
    return y


def mix(*parts):
    n = max(len(p) for p in parts)
    y = np.zeros(n)
    for p in parts:
        y[:len(p)] += p
    return y


def delay(x, seconds):
    return np.concatenate([np.zeros(int(seconds * SR)), x])


def fade_tail(x, seconds=0.01):
    n = min(len(x), int(seconds * SR))
    x = x.copy()
    x[-n:] *= np.linspace(1, 0, n)
    return x


def level(x, peak_db):
    """Scales to a peak level, so the loudness tiers stay in order (a 6 bigger than a 2)."""
    p = np.max(np.abs(x)) or 1.0
    return fade_tail(x / p * 10 ** (peak_db / 20))


# --- cues ------------------------------------------------------------------------------------------------------------

def protector_hit(rng, weight, brightness, length):
    """A kick or punch on the trunk protector: a low thump, a snappy slap off the shell and a soft cloth hit."""
    f0 = rng.uniform(120, 150) * (1.15 - 0.3 * weight)
    thump = sweep_sine(length, f0, f0 * 0.45, curve=14) * env_exp(length, 0.05 + 0.08 * weight)
    slap = band(noise(rng, length), 900 * brightness, 4200 * brightness) * env_exp(length, 0.012 + 0.01 * weight, 0.0008)
    cloth = band(noise(rng, length), 250, 1400) * env_exp(length, 0.04 + 0.04 * weight, 0.003)
    shell = sweep_sine(length, 330 * brightness, 260 * brightness, curve=30) * env_exp(length, 0.03)
    return mix(thump * (0.9 + 0.5 * weight), slap * 0.55, cloth * 0.35, shell * 0.25)


def helmet_hit(rng, weight, length):
    """A kick to the helmet: higher and hollower than the trunk, a ringing foam shell over a smaller thump."""
    f = rng.uniform(520, 640)
    ring = sum(a * np.sin(2 * np.pi * f * k * t_axis(length) + rng.uniform(0, 6)) for k, a in ((1, 1.0), (1.47, 0.5), (2.09, 0.25)))
    ring = ring * env_exp(length, 0.05 + 0.05 * weight)
    thump = sweep_sine(length, 180, 90, curve=18) * env_exp(length, 0.04 + 0.06 * weight)
    slap = band(noise(rng, length), 1500, 6500) * env_exp(length, 0.01 + 0.006 * weight, 0.0005)
    return mix(ring * 0.45, thump * (0.6 + 0.5 * weight), slap * 0.6)


def kick_body(rng):
    return level(protector_hit(rng, 0.55, rng.uniform(0.95, 1.1), 0.45), -3)


def punch_body(rng):
    # duller and lighter than a kick: less slap, a shorter thump
    x = protector_hit(rng, 0.2, rng.uniform(0.6, 0.75), 0.3)
    return level(lowpass(x, 2500), -7)


def kick_head(rng):
    return level(helmet_hit(rng, 0.5, 0.5), -3)


def spin_body(rng):
    # heavier and fuller than a 2-point kick: a sub layer and a second, later body hit
    x = protector_hit(rng, 1.0, rng.uniform(0.9, 1.0), 0.7)
    sub = sweep_sine(0.7, 70, 38, curve=6) * env_exp(0.7, 0.18)
    return level(mix(x, sub * 0.8, delay(protector_hit(rng, 0.4, 0.8, 0.3) * 0.3, 0.018)), -1)


def spin_head(rng):
    # the biggest impact in the game
    x = helmet_hit(rng, 1.0, 0.8)
    sub = sweep_sine(0.8, 90, 40, curve=5) * env_exp(0.8, 0.22)
    crack = highpass(noise(rng, 0.8), 3000) * env_exp(0.8, 0.006, 0.0003)
    return level(mix(x, sub * 0.9, crack * 0.5), -0.5)


def light_contact(rng):
    # clearly weaker than a score, so players hear it did not count
    x = protector_hit(rng, 0.0, 0.7, 0.18)
    return level(lowpass(x, 1800), -16)


def foul_contact(rng):
    # a kick on the thigh or a glove on the helmet: a flat slap, no protector sound
    length = 0.25
    slap = band(noise(rng, length), 500, 2500) * env_exp(length, 0.02, 0.001)
    thud = sweep_sine(length, 140, 80) * env_exp(length, 0.04)
    return level(mix(slap * 0.6, thud), -8)


def block(rng, high):
    """Forearm and glove absorbing a kick: muffled thud, a leathery slap, a sleeve rustle."""
    length = 0.35
    thud = sweep_sine(length, 170 if high else 130, 70, curve=16) * env_exp(length, 0.06)
    slap = band(noise(rng, length), 700, 2600 if high else 2000) * env_exp(length, 0.015, 0.001)
    rustle = band(noise(rng, length), 1500, 6000) * env_exp(length, 0.08, 0.01)
    return level(lowpass(mix(thud, slap * 0.5, rustle * 0.15), 3500), -6)


def swish(rng, seconds, f_from, f_to, peak, gain_db, snap=True):
    """Air and cloth moving past: band-passed noise whose pitch follows the limb, ending in a trouser snap."""
    n = int(seconds * SR)
    centres = np.geomspace(f_from, f_to, n) * np.exp(rng.uniform(-0.1, 0.1))
    air = moving_band(noise(rng, seconds), centres, q=1.6) * env_hump(seconds, peak, 1.6)
    parts = [air]
    if snap:
        s = 0.06
        snap_x = band(noise(rng, s), 1200, 5000) * env_exp(s, 0.008, 0.0005)
        parts.append(delay(snap_x * 0.8, seconds * peak))
    return level(mix(*parts), gain_db)


def kick_swish(rng):
    return swish(rng, rng.uniform(0.24, 0.3), 450, 2200, 0.7, -10)


def spin_swish(rng):
    # longer, rising with the turn
    return swish(rng, rng.uniform(0.5, 0.6), 250, 2600, 0.8, -8)


def punch_swish(rng):
    return swish(rng, rng.uniform(0.12, 0.15), 900, 2400, 0.75, -14)


def sway(rng):
    # stepping off the line: a quick foot slide and cloth
    slide = swish(rng, 0.22, 1800, 900, 0.3, -16, snap=False)
    return level(mix(slide, step(rng) * 0.6), -14)


def step(rng):
    """A bare foot on the foam mat: a soft low pat, sometimes a short squeak."""
    length = 0.16
    pat = lowpass(noise(rng, length), 700) * env_exp(length, 0.018, 0.002)
    body = sweep_sine(length, 110, 70) * env_exp(length, 0.025)
    parts = [pat, body * 0.5]
    if rng.random() < 0.4:
        sq = 0.05
        f = rng.uniform(1800, 2800)
        squeak = np.sin(2 * np.pi * np.cumsum(np.linspace(f, f * 1.15, int(sq * SR))) / SR) * env_hump(sq, 0.3)
        parts.append(delay(squeak * 0.12, 0.01))
    return level(mix(*parts), rng.uniform(-22, -19))


def dash(rng):
    # a quick push, a skid and the plant
    skid = band(noise(rng, 0.18), 600, 3000) * env_hump(0.18, 0.2, 1.2)
    return level(mix(skid * 0.4, delay(step(rng), 0.15) * 2.0), -15)


def switch(rng):
    # quick stance-change shuffle: two light steps and a scuff
    scuff = band(noise(rng, 0.12), 800, 3500) * env_hump(0.12, 0.4)
    return level(mix(step(rng), delay(scuff * 0.25, 0.04), delay(step(rng), 0.13)), -17)


def knockdown_fall(rng):
    """A body landing on the mat: a big low thud with gear and dobok, and a smaller second settle."""
    length = 1.0
    thud = sweep_sine(length, 95, 40, curve=7) * env_exp(length, 0.12)
    body = lowpass(noise(rng, length), 500) * env_exp(length, 0.07, 0.003)
    cloth = band(noise(rng, length), 600, 4000) * env_exp(length, 0.15, 0.01)
    settle = (sweep_sine(0.4, 80, 45) * env_exp(0.4, 0.06) + lowpass(noise(rng, 0.4), 400) * env_exp(0.4, 0.04)) * 0.35
    return level(mix(thud, body * 0.7, cloth * 0.2, delay(settle, rng.uniform(0.22, 0.3))), -2)


def buzzer(seconds, hz, gain_db):
    """The scoreboard's buzzer: a band-limited square with a little beating, like a real clock horn."""
    t = t_axis(seconds)
    y = sum(np.sin(2 * np.pi * hz * k * t) / k + 0.5 * np.sin(2 * np.pi * (hz * 1.006) * k * t) / k for k in (1, 3, 5, 7, 9, 11))
    e = np.ones(len(t))
    na, nr = int(0.01 * SR), int(0.04 * SR)
    e[:na] = np.linspace(0, 1, na)
    e[-nr:] = np.linspace(1, 0, nr)
    return level(lowpass(y * e, 4000), gain_db)


def chime(notes, note_len, gain_db, gap=None):
    """Electronic score confirmation: bright two-partial blips, one per note."""
    gap = note_len if gap is None else gap
    out = []
    for i, hz in enumerate(notes):
        b = tone(note_len, hz, ((1, 1.0), (2, 0.35), (3, 0.12)), attack=0.003, release=note_len * 0.6)
        b = b * env_exp(note_len, note_len * 0.6, 0.002)
        out.append(delay(b, i * gap))
    return level(mix(*out), gain_db)


# Rising with the points, so a 6 sounds biggest (MAT-01).
def score(points):
    base = 880.0
    notes = {
        1: [base],
        2: [base, base * 1.25],
        3: [base, base * 1.25, base * 1.5],
        4: [base, base * 1.25, base * 1.5, base * 2.0],
        6: [base, base * 1.25, base * 1.5, base * 2.0, base * 2.5, base * 3.0],
    }[points]
    return chime(notes, 0.11, -9 + points * 0.6, gap=0.065)


def ui_click(hz, length, gain_db):
    x = tone(length, hz, ((1, 1.0), (2.01, 0.2)), attack=0.001, release=length * 0.7) * env_exp(length, length * 0.35, 0.001)
    return level(x, gain_db)


def ui_two(hz_a, hz_b, gain_db):
    return level(mix(ui_click(hz_a, 0.05, 0), delay(ui_click(hz_b, 0.07, 0), 0.045)), gain_db)


# (cue name, audio list ID, variants, maker). Makers take a seeded numpy Generator.
CUES = [
    ("KickBody", "IMP-01", 5, kick_body),
    ("PunchBody", "IMP-02", 5, punch_body),
    ("KickHead", "IMP-03", 5, kick_head),
    ("SpinBody", "IMP-04", 5, spin_body),
    ("SpinHead", "IMP-05", 5, spin_head),
    ("LightContact", "IMP-06", 5, light_contact),
    ("FoulContact", "IMP-09/10", 5, foul_contact),
    ("KickSwish", "MOV-01..03", 5, kick_swish),
    ("SpinSwish", "MOV-04", 5, spin_swish),
    ("PunchSwish", "MOV-05", 5, punch_swish),
    ("Step", "FTW-02", 10, step),
    ("Dash", "FTW-04", 5, dash),
    ("Switch", "FTW-06", 5, switch),
    ("KnockdownFall", "FTW-11", 3, knockdown_fall),
    ("BlockBody", "DEF-01", 5, lambda r: block(r, False)),
    ("BlockHigh", "DEF-02", 5, lambda r: block(r, True)),
    ("Sway", "DEF-05", 5, sway),
    ("Score1", "MAT-01", 1, lambda r: score(1)),
    ("Score2", "MAT-01", 1, lambda r: score(2)),
    ("Score3", "MAT-01", 1, lambda r: score(3)),
    ("Score4", "MAT-01", 1, lambda r: score(4)),
    ("Score6", "MAT-01", 1, lambda r: score(6)),
    ("GamJeom", "MAT-04", 1, lambda r: chime([660.0, 494.0], 0.16, -9, gap=0.12)),
    ("RoundStart", "MAT-02", 1, lambda r: buzzer(0.45, 440.0, -6)),
    ("RoundEnd", "MAT-03", 1, lambda r: buzzer(1.3, 220.0, -4)),
    ("UIMove", "UI-01", 1, lambda r: ui_click(1500.0, 0.035, -20)),
    ("UIConfirm", "UI-02", 1, lambda r: ui_two(880.0, 1320.0, -14)),
    ("UIBack", "UI-03", 1, lambda r: ui_two(990.0, 660.0, -16)),
    ("UITab", "UI-04", 1, lambda r: ui_click(1100.0, 0.05, -17)),
    ("UIStep", "UI-05", 1, lambda r: ui_click(2000.0, 0.025, -22)),
    # A soft low thump, not a beep: it sits under the footwork and never sounds like a score (MAT-07).
    ("ClockPulse", "MAT-07", 1, lambda r: level(tone(0.18, 110.0, ((1, 1.0), (2, 0.25)), attack=0.006, release=0.12)
                                                * env_exp(0.18, 0.07, 0.004), -18)),
]


def write_wav(path, x):
    pcm = (np.clip(x, -1.0, 1.0) * 32767).astype("<i2")
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(pcm.tobytes())


def main():
    os.makedirs(OUT, exist_ok=True)
    for old in os.listdir(OUT):
        if old.startswith("SW_") and old.endswith(".wav"):
            os.remove(os.path.join(OUT, old))
    for index, (name, item, variants, make) in enumerate(CUES):
        for v in range(variants):
            rng = np.random.default_rng(1000 * index + v)
            x = make(rng)
            path = os.path.join(OUT, f"SW_{name}_{v + 1:02d}.wav")
            write_wav(path, x)
            print(f"{item:10s} {os.path.basename(path):24s} {len(x) / SR:.2f}s")


if __name__ == "__main__":
    main()
