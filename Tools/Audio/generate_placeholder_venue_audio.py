"""Synthesize placeholder fighter voices, crowds, venue beds and music until the real ones are recorded and composed.

    py Tools/Audio/generate_placeholder_venue_audio.py

Writes, into Resources/Audio/Placeholder (16-bit mono):

    SW_Voice<Set>_<Cue>_<NN>.wav   four fighter voice sets (MaleA, MaleB, FemaleA, FemaleB): FVO-01 to 08
    SW_Crowd<Size>_<Cue>_<NN>.wav  crowd reactions for a Small, Medium and Large crowd: CRD-09 to 12
    SW_Bed_<Venue>_01.wav          each venue's looping bed or room tone: CRD-01 to 08
    SW_Music_<Cue>_01.wav          looping music cues: MUS-01, 03, 04 and 05

Tools/Unreal/import_placeholder_sfx.py imports them as /Game/Audio/Placeholder/SW_*, where UOpenStanceAudioSettings
finds them by default; the loops (beds, music, the tired breathing) are imported looping. Everything is generated from
noise and oscillators, so there is no licence to log, and the output is seeded, so a rerun gives the same files.

These are stand-ins with the right timing, length and loudness, not the sound of the game. The recordings in
Docs/Open_Stance_Audio_Recording_List.docx (voice and crowd libraries, the commissioned score) replace them in Project
Settings > Game > Open Stance Audio, or by importing over the same asset names. Keep the variant counts here in step
with OpenStanceAudioSettings.cpp.
"""
import os
import wave

import numpy as np
from scipy import signal

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(REPO, "Resources", "Audio", "Placeholder")

VOICE_SR, CROWD_SR, BED_SR, MUSIC_SR = 48000, 32000, 24000, 32000

# Variants per voice cue and the crowd's (OpenStanceAudioSettings.cpp: PlaceholderVoiceVariants, PlaceholderCrowdVariants).
VOICE_VARIANTS = {"KihapShort": 3, "KihapLong": 2, "KickExhale": 3, "PunchExhale": 3, "HitLight": 3, "HitHeavy": 2,
                  "FallEffort": 2, "BreathTired": 1}
CROWD_VARIANTS = 2

# The voice sets: pitch (Hz) and formant scale. Two men's and two women's, each clearly its own (GDD 1.10).
VOICES = {"MaleA": (108.0, 1.0), "MaleB": (138.0, 1.07), "FemaleA": (205.0, 1.17), "FemaleB": (245.0, 1.24)}

# Vowel formants (Hz) for an adult male voice; scaled up for the others.
VOWELS = {"a": (730, 1090, 2440, 3400), "uh": (640, 1190, 2390, 3300), "o": (570, 840, 2410, 3300),
          "e": (530, 1840, 2480, 3500), "u": (300, 870, 2240, 3200), "i": (270, 2290, 3010, 3700)}


# --- building blocks -------------------------------------------------------------------------------------------------

def write_wav(path, x, sr, peak_db=None):
    if peak_db is not None:
        x = level(x, peak_db)
    pcm = (np.clip(x, -1.0, 1.0) * 32767).astype("<i2")
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(sr)
        w.writeframes(pcm.tobytes())


def level(x, peak_db):
    peak = np.max(np.abs(x)) or 1.0
    return x / peak * 10 ** (peak_db / 20.0)


def band(x, lo, hi, sr, order=2):
    hi = min(hi, sr / 2 * 0.95)
    sos = signal.butter(order, [lo, hi], btype="bandpass", fs=sr, output="sos")
    return signal.sosfilt(sos, x)


def lowpass(x, hz, sr, order=2):
    return signal.sosfilt(signal.butter(order, min(hz, sr / 2 * 0.95), btype="lowpass", fs=sr, output="sos"), x)


def highpass(x, hz, sr, order=2):
    return signal.sosfilt(signal.butter(order, hz, btype="highpass", fs=sr, output="sos"), x)


def smooth_noise(rng, n, sr, hz):
    """Slowly wandering noise, about -1 to 1, changing at around hz."""
    step = max(1, int(sr / hz))
    points = rng.uniform(-1, 1, n // step + 3)
    return np.interp(np.arange(n), np.arange(len(points)) * step, points)


def adsr(n, sr, attack, release, hold_shape=1.0):
    e = np.ones(n)
    na, nr = max(1, int(attack * sr)), max(1, int(release * sr))
    e[:na] = np.linspace(0, 1, na) ** 1.5
    e[-nr:] *= np.linspace(1, 0, nr) ** hold_shape
    return e


def voiced(rng, f0, sr, scale, vowel_from, vowel_to=None, jitter=0.008, breath=0.12, bright=1.0):
    """A voiced sound along the pitch curve f0 (Hz per sample), through the vowel's formants, gliding to vowel_to."""
    n = len(f0)
    wobble = 1.0 + jitter * smooth_noise(rng, n, sr, 30.0)
    phase = np.cumsum(f0 * wobble) / sr
    top = int(min(5500.0 * bright, sr / 2 * 0.9) / max(np.max(f0), 60.0))
    source = sum(np.sin(2 * np.pi * k * phase) / k ** 1.15 for k in range(1, max(top, 2) + 1))
    source = source + breath * rng.standard_normal(n)
    a = np.array(VOWELS[vowel_from], dtype=float) * scale
    b = np.array(VOWELS[vowel_to or vowel_from], dtype=float) * scale
    out = np.zeros(n)
    blocks = 8
    edges = np.linspace(0, n, blocks + 1).astype(int)
    for i in range(blocks):
        s0, s1 = edges[i], edges[i + 1]
        if s1 <= s0:
            continue
        mix = (i + 0.5) / blocks
        fs = a + (b - a) * mix
        seg = np.zeros(s1 - s0)
        for k, (fc, gain) in enumerate(zip(fs, (1.0, 0.7, 0.35, 0.2))):
            bw = 80 + 0.08 * fc
            seg += gain * band(source[max(0, s0 - 512):s1], max(fc - bw, 40), fc + bw, sr)[-(s1 - s0):]
        out[s0:s1] = seg
    return out


def breath_noise(rng, n, sr, lo, hi):
    return band(rng.standard_normal(n), lo, hi, sr)


def pitch_curve(n, start, peak, end, peak_at=0.2):
    t = np.linspace(0, 1, n)
    rise = start + (peak - start) * np.clip(t / peak_at, 0, 1)
    fall = peak + (end - peak) * np.clip((t - peak_at) / (1 - peak_at), 0, 1) ** 1.3
    return np.where(t < peak_at, rise, fall)


def reverb(x, sr, decay, wet, rng, predelay=0.012):
    if decay <= 0 or wet <= 0:
        return x
    n = int(decay * sr)
    t = np.arange(n) / sr
    ir = rng.standard_normal(n) * np.exp(-6.9 * t / decay)
    ir = lowpass(ir, 6000, sr)
    ir[: int(predelay * sr)] = 0
    ir /= np.sqrt(np.sum(ir ** 2)) or 1.0
    tail = signal.fftconvolve(x, ir)[: len(x)]
    return x * (1 - wet) + tail * wet * 1.8


def loop_seamless(x, sr, overlap=1.0):
    """Folds the last overlap seconds into the start, so the clip loops without a click or a step in level."""
    c = int(overlap * sr)
    body = x[:-c].copy()
    ramp = np.linspace(0, 1, c)
    body[:c] = body[:c] * np.sqrt(ramp) + x[-c:] * np.sqrt(1 - ramp)
    return body


# --- fighter voices (FVO) --------------------------------------------------------------------------------------------

def kihap_short(rng, f0, scale):
    sr = VOICE_SR
    length = rng.uniform(0.2, 0.27)
    n = int(length * sr)
    asp = int(0.035 * sr)
    p = pitch_curve(n - asp, f0 * 1.25, f0 * 1.55, f0 * 1.05, 0.25)
    v = voiced(rng, p, sr, scale, "a", "uh", jitter=0.012, breath=0.2, bright=1.2) * adsr(n - asp, sr, 0.012, 0.04)
    h = breath_noise(rng, asp + int(0.02 * sr), sr, 900, 5000) * adsr(asp + int(0.02 * sr), sr, 0.004, 0.02) * 0.5
    out = np.zeros(n + int(0.02 * sr))
    out[: len(h)] += h
    out[asp: asp + len(v)] += v
    return level(out, -3.0)


def kihap_long(rng, f0, scale):
    sr = VOICE_SR
    n = int(rng.uniform(0.55, 0.7) * sr)
    t = np.arange(n) / sr
    p = pitch_curve(n, f0 * 1.3, f0 * 1.6, f0 * 1.15, 0.15) * (1 + 0.012 * np.sin(2 * np.pi * 5.5 * t))
    v = voiced(rng, p, sr, scale, "e", "a", jitter=0.01, breath=0.18, bright=1.2) * adsr(n, sr, 0.03, 0.12)
    h = breath_noise(rng, int(0.05 * sr), sr, 900, 5000) * adsr(int(0.05 * sr), sr, 0.004, 0.03) * 0.4
    out = np.concatenate([h, v])
    return level(out, -2.0)


def kick_exhale(rng, f0, scale):
    sr = VOICE_SR
    n = int(rng.uniform(0.1, 0.15) * sr)
    out = breath_noise(rng, n, sr, 1200 * scale, 6500) * adsr(n, sr, 0.008, 0.07, 2.0)
    return level(out, -9.0)


def punch_exhale(rng, f0, scale):
    sr = VOICE_SR
    n = int(rng.uniform(0.06, 0.09) * sr)
    out = breath_noise(rng, n, sr, 1800 * scale, 7500) * adsr(n, sr, 0.004, 0.05, 2.0)
    return level(out, -9.0)


def hit_light(rng, f0, scale):
    sr = VOICE_SR
    n = int(rng.uniform(0.12, 0.17) * sr)
    p = pitch_curve(n, f0 * 1.15, f0 * 1.2, f0 * 0.85, 0.15)
    v = voiced(rng, p, sr, scale, "uh", jitter=0.02, breath=0.45) * adsr(n, sr, 0.006, 0.07)
    return level(v, -6.0)


def hit_heavy(rng, f0, scale):
    sr = VOICE_SR
    n = int(rng.uniform(0.26, 0.32) * sr)
    p = pitch_curve(n, f0 * 1.05, f0 * 1.15, f0 * 0.75, 0.12)
    v = voiced(rng, p, sr, scale, "o", "uh", jitter=0.05, breath=0.35) * adsr(n, sr, 0.005, 0.12)
    return level(v, -3.5)


def fall_effort(rng, f0, scale):
    sr = VOICE_SR
    nv = int(0.15 * sr)
    p = pitch_curve(nv, f0 * 1.0, f0 * 1.05, f0 * 0.8, 0.2)
    v = voiced(rng, p, sr, scale, "u", "uh", jitter=0.03, breath=0.4) * adsr(nv, sr, 0.006, 0.05)
    nb = int(rng.uniform(0.28, 0.36) * sr)
    b = breath_noise(rng, nb, sr, 400 * scale, 3000) * adsr(nb, sr, 0.03, 0.2) * 0.35
    out = np.concatenate([v, b])
    return level(out, -6.0)


def breath_tired(rng, f0, scale):
    """Six seconds of hard breathing, four breaths in and out, looping cleanly (FVO-08)."""
    sr = VOICE_SR
    cycle = 1.5
    total = int(4 * cycle * sr)
    out = np.zeros(total + int(sr))
    for i in range(5):
        start = int(i * cycle * sr + rng.uniform(-0.04, 0.04) * sr) if i else 0
        ni = int(rng.uniform(0.42, 0.5) * sr)
        inhale = breath_noise(rng, ni, sr, 700 * scale, 4200) * adsr(ni, sr, 0.25, 0.08) * 0.5
        no = int(rng.uniform(0.55, 0.65) * sr)
        p = np.full(no, f0 * 0.85)
        exhale = (breath_noise(rng, no, sr, 300 * scale, 3000) * 0.8
                  + 0.12 * voiced(rng, p, sr, scale, "uh", jitter=0.03, breath=0.6)) * adsr(no, sr, 0.03, 0.35)
        place(out, inhale, start)
        place(out, exhale, start + ni + int(0.06 * sr))
    out = out[: total + int(0.6 * sr)]
    return level(loop_seamless(out, sr, 0.6), -10.0)


VOICE_CUES = {"KihapShort": kihap_short, "KihapLong": kihap_long, "KickExhale": kick_exhale, "PunchExhale": punch_exhale,
              "HitLight": hit_light, "HitHeavy": hit_heavy, "FallEffort": fall_effort, "BreathTired": breath_tired}


# --- crowds (CRD) ----------------------------------------------------------------------------------------------------

def talker(rng, n, sr, vowels, f0_lo, f0_hi, rise=0.0, syllables=4.0, harmonics_hz=3500.0):
    """One crowd voice: a few syllables of a wordless shout or murmur."""
    f0 = rng.uniform(f0_lo, f0_hi) * (1 + rise * np.linspace(0, 1, n) - rise * 0.5 * np.linspace(0, 1, n) ** 2)
    v = voiced(rng, f0, sr, rng.uniform(0.95, 1.25), rng.choice(vowels), rng.choice(vowels), jitter=0.02, breath=0.3,
               bright=harmonics_hz / 5500.0)
    syl = 0.55 + 0.45 * np.sin(2 * np.pi * rng.uniform(0.6, 1.4) * syllables * np.arange(n) / sr + rng.uniform(0, 6.28))
    return v * np.clip(syl, 0, 1)


def roar(rng, n, sr, lo=250, hi=3500, wander=1.5):
    x = band(rng.standard_normal(n), lo, hi, sr)
    return x * (0.75 + 0.25 * smooth_noise(rng, n, sr, wander))


def claps(rng, n, sr, people, rate=4.0, spread=(900, 4500)):
    out = np.zeros(n)
    clap_n = int(0.012 * sr)
    count = int(people * rate * n / sr)
    for _ in range(count):
        at = rng.integers(0, max(1, n - clap_n))
        c = rng.standard_normal(clap_n) * np.exp(-np.arange(clap_n) / (0.0025 * sr))
        centre = rng.uniform(*spread)
        out[at:at + clap_n] += band(c, centre * 0.6, centre * 1.6, sr) * rng.uniform(0.4, 1.0)
    return out


CROWD_SIZE = {"Small": dict(people=8, talkers=5, roar=0.05, decay=0.6, wet=0.2, scale=0.75),
              "Medium": dict(people=60, talkers=14, roar=0.5, decay=1.4, wet=0.3, scale=1.0),
              "Large": dict(people=200, talkers=24, roar=1.0, decay=2.4, wet=0.4, scale=1.3)}


def hump(n, peak=0.25, tail=2.0):
    t = np.linspace(0, 1, n)
    return np.clip(t / peak, 0, 1) ** 0.8 * np.clip((1 - t) / (1 - peak), 0, 1) ** tail


def cheer(rng, size, strength):
    sr = CROWD_SR
    c = CROWD_SIZE[size]
    seconds = (0.9 + 1.3 * strength) * (0.8 + 0.3 * c["scale"])
    n = int(seconds * sr)
    env = hump(n, 0.18, 1.6)
    x = np.zeros(n)
    for _ in range(int(c["talkers"] * (0.6 + 0.6 * strength))):
        delay = int(rng.uniform(0, 0.15) * sr)
        v = talker(rng, n - delay, sr, ["a", "e", "o"], 140, 300, rise=0.25 * strength, syllables=1.5)
        x[delay:] += v * rng.uniform(0.4, 1.0)
    x = x / max(1.0, np.max(np.abs(x))) + c["roar"] * strength * roar(rng, n, sr, 300, 4200) * 0.6
    x += 0.5 * claps(rng, n, sr, c["people"] * 0.3 * strength, 3.0)
    x *= env
    return level(reverb(x, sr, c["decay"], c["wet"], rng), -3.0 - 4.0 * (1 - strength))


def gasp(rng, size):
    sr = CROWD_SR
    c = CROWD_SIZE[size]
    n = int(1.1 * sr)
    x = np.zeros(n)
    intake = int(0.18 * sr)
    x[:intake] += breath_noise(rng, intake, sr, 600, 4000) * np.linspace(0, 1, intake) ** 2 * (0.3 + 0.4 * c["roar"])
    for _ in range(c["talkers"]):
        d = intake + int(rng.uniform(0, 0.06) * sr)
        m = n - d
        v = talker(rng, m, sr, ["o", "u"], 160, 320, rise=-0.35, syllables=0.4)
        x[d:] += v * hump(m, 0.12, 2.5) * rng.uniform(0.4, 1.0)
    return level(reverb(x, sr, c["decay"], c["wet"], rng), -5.0)


def groan(rng, size):
    sr = CROWD_SR
    c = CROWD_SIZE[size]
    n = int(1.2 * sr)
    x = np.zeros(n)
    for _ in range(c["talkers"]):
        d = int(rng.uniform(0, 0.12) * sr)
        m = n - d
        v = talker(rng, m, sr, ["o", "a"], 120, 240, rise=-0.3, syllables=0.3)
        x[d:] += v * hump(m, 0.2, 1.8) * rng.uniform(0.4, 1.0)
    return level(reverb(x, sr, c["decay"], c["wet"], rng), -9.0)


def applause(rng, size):
    sr = CROWD_SR
    c = CROWD_SIZE[size]
    n = int((2.2 + 0.6 * c["scale"]) * sr)
    x = claps(rng, n, sr, c["people"], 4.5) * hump(n, 0.15, 1.4)
    x += 0.15 * c["roar"] * roar(rng, n, sr, 400, 3000) * hump(n, 0.2, 2.0)
    return level(reverb(x, sr, c["decay"], c["wet"], rng), -5.0)


CROWD_CUES = {"CheerSmall": lambda rng, s: cheer(rng, s, 0.35), "CheerMedium": lambda rng, s: cheer(rng, s, 0.65),
              "CheerBig": lambda rng, s: cheer(rng, s, 1.0), "Gasp": gasp, "Groan": groan, "Applause": applause}


# --- venue beds (CRD-01 to 08) ----------------------------------------------------------------------------------------

BED_SECONDS = 16.0


def murmur(rng, n, sr, talkers, f0_lo=100, f0_hi=230):
    x = np.zeros(n)
    for _ in range(talkers):
        v = talker(rng, n, sr, ["a", "e", "o", "uh", "i"], f0_lo, f0_hi, syllables=4.5, harmonics_hz=3000)
        # each talker talks in phrases, with pauses
        on = (smooth_noise(rng, n, sr, 0.5) > rng.uniform(-0.3, 0.3)).astype(float)
        on = lowpass(on, 6.0, sr)
        x += v * np.clip(on, 0, 1) * rng.uniform(0.3, 1.0)
    return x / max(1.0, np.max(np.abs(x)))


def room_tone(rng, n, sr):
    t = np.arange(n) / sr
    hum = 0.08 * np.sin(2 * np.pi * 120 * t) + 0.04 * np.sin(2 * np.pi * 240 * t)
    air = lowpass(rng.standard_normal(n), 2500, sr) * 0.25
    traffic = lowpass(rng.standard_normal(n), 180, sr, 4) * (0.6 + 0.4 * smooth_noise(rng, n, sr, 0.15)) * 2.0
    return hum + air + traffic


def beeps(rng, n, sr, every, hz, length=0.6, gain=0.15):
    out = np.zeros(n)
    m = int(length * sr)
    t = np.arange(m) / sr
    tone = np.sign(np.sin(2 * np.pi * hz * t)) * adsr(m, sr, 0.01, 0.05)
    tone = lowpass(tone, 2500, sr)
    at = rng.uniform(0.5, every)
    while at * sr + m < n:
        s = int(at * sr)
        out[s:s + m] += tone * gain * rng.uniform(0.5, 1.0)
        at += every * rng.uniform(0.7, 1.3)
    return out


def chant(rng, n, sr, people):
    """Wordless 'oh-oh-oh' chanting in time, from part of a big crowd (CRD-07)."""
    beat = 0.5
    out = np.zeros(n)
    m = int(0.32 * sr)
    for b in range(int(n / sr / beat)):
        if b % 8 >= 6:
            continue
        s = int(b * beat * sr)
        group = sum(talker(rng, m, sr, ["o"], 130, 230, syllables=0.2, harmonics_hz=2500) for _ in range(6))
        out[s:s + m] += group * hump(m, 0.15, 1.5)[: len(out[s:s + m])]
    return out / max(1.0, np.max(np.abs(out))) * (0.5 + 0.5 * smooth_noise(rng, n, sr, 0.1) ** 2)


def bed(rng, venue):
    sr = BED_SR
    n = int((BED_SECONDS + 1.0) * sr)
    if venue == "TrainingDojang":
        x = room_tone(rng, n, sr)
        return level(loop_seamless(reverb(x, sr, 0.7, 0.15, rng), sr), -24.0)
    tone = room_tone(rng, n, sr) * 0.3
    if venue == "ClubDojang":
        x = 0.6 * murmur(rng, n, sr, 6) + 0.35 * claps(rng, n, sr, 1.5, 0.4) + tone
        decay, wet, peak = 0.9, 0.2, -18.0
    elif venue == "SchoolGym":
        x = 0.7 * murmur(rng, n, sr, 14) + 0.25 * roar(rng, n, sr, 300, 2500) + 0.2 * claps(rng, n, sr, 3, 0.4) + tone
        decay, wet, peak = 1.8, 0.4, -15.0
    elif venue == "ProvincialHall":
        x = (0.6 * murmur(rng, n, sr, 16) + 0.4 * roar(rng, n, sr, 300, 3000) + beeps(rng, n, sr, 5.0, 880)
             + 0.2 * claps(rng, n, sr, 4, 0.5) + tone)
        decay, wet, peak = 2.0, 0.4, -14.0
    elif venue == "CompetitionArena":
        x = 0.6 * murmur(rng, n, sr, 12) + 0.35 * roar(rng, n, sr, 300, 3000) + tone
        decay, wet, peak = 1.6, 0.35, -16.0
    elif venue == "NationalArena":
        x = 0.4 * murmur(rng, n, sr, 16) + 0.9 * roar(rng, n, sr, 250, 3500, 0.8) + tone
        decay, wet, peak = 2.4, 0.45, -12.0
    elif venue == "ContinentalArena":
        x = 0.35 * murmur(rng, n, sr, 16) + 1.0 * roar(rng, n, sr, 250, 3800, 0.8) + 0.35 * chant(rng, n, sr, 40) + tone
        decay, wet, peak = 2.8, 0.5, -11.0
    else:  # WorldFinalStage: a full crowd in a darkened arena, waiting
        x = (0.3 * murmur(rng, n, sr, 16) + 1.0 * roar(rng, n, sr, 200, 3200, 0.5)
             + 0.6 * lowpass(rng.standard_normal(n), 220, sr, 4) * (0.7 + 0.3 * smooth_noise(rng, n, sr, 0.1)) + tone)
        decay, wet, peak = 3.2, 0.5, -11.0
    return level(loop_seamless(reverb(x, sr, decay, wet, rng), sr), peak)


VENUES = ["TrainingDojang", "ClubDojang", "SchoolGym", "ProvincialHall", "CompetitionArena", "NationalArena",
          "ContinentalArena", "WorldFinalStage"]


# --- music (MUS): modern electronic with Korean percussion, as a sketch of the brief (GDD 1.10) ------------------------

def note_hz(semitones_from_a4):
    return 440.0 * 2 ** (semitones_from_a4 / 12.0)


def janggu_kung(rng, sr):
    """The janggu's bass head: a low, rounded boom."""
    n = int(0.35 * sr)
    t = np.arange(n) / sr
    f = 70 + 60 * np.exp(-t * 25)
    body = np.sin(2 * np.pi * np.cumsum(f) / sr) * np.exp(-t / 0.12)
    click = lowpass(rng.standard_normal(n), 1500, sr) * np.exp(-t / 0.006) * 0.3
    return body + click


def janggu_deok(rng, sr):
    """The janggu's stick head: a dry, bright crack."""
    n = int(0.12 * sr)
    t = np.arange(n) / sr
    crack = band(rng.standard_normal(n), 1800, 6000, sr) * np.exp(-t / 0.018)
    tone = np.sin(2 * np.pi * 820 * t) * np.exp(-t / 0.03) * 0.4
    return crack + tone


def buk(rng, sr):
    """A barrel drum: deep and short."""
    n = int(0.5 * sr)
    t = np.arange(n) / sr
    f = 52 + 40 * np.exp(-t * 18)
    return np.sin(2 * np.pi * np.cumsum(f) / sr) * np.exp(-t / 0.2) + lowpass(rng.standard_normal(n), 800, sr) * np.exp(-t / 0.01) * 0.2


def kkwaenggwari(rng, sr, gain=1.0):
    """The small gong: bright, inharmonic, ringing."""
    n = int(0.5 * sr)
    t = np.arange(n) / sr
    parts = [(1.0, 1.0), (2.76, 0.6), (5.4, 0.35), (8.93, 0.2)]
    x = sum(a * np.sin(2 * np.pi * 980 * r * t + rng.uniform(0, 6.28)) for r, a in parts) * np.exp(-t / 0.18)
    return x * np.clip(t / 0.002, 0, 1) * gain * 0.35   # a 2 ms strike, so it never clicks


def saw(f, n, sr, detune=0.0):
    t = np.arange(n) / sr
    return sum(2 * ((f * (1 + d) * t) % 1.0) - 1 for d in (-detune, 0.0, detune)) / 3


def pad_chord(notes, n, sr, cutoff=1400):
    x = sum(saw(note_hz(s), n, sr, 0.004) for s in notes) / len(notes)
    return lowpass(x, cutoff, sr, 2) * adsr(n, sr, 0.4, 0.4)


def pluck(f, n, sr, decay=0.25):
    t = np.arange(n) / sr
    x = np.sign(np.sin(2 * np.pi * f * t)) * 0.5 + np.sin(2 * np.pi * f * 2 * t) * 0.3
    return lowpass(x, 3000, sr) * np.exp(-t / decay)


def place(track, clip, at):
    s = int(at)
    e = min(len(track), s + len(clip))
    if s < len(track):
        track[s:e] += clip[: e - s]


def music(rng, cue):
    sr = MUSIC_SR
    # (bpm, chords as semitones from A4, drum and arp density, gong accents)
    if cue == "Menu":
        bpm, chords, drums, arp, gong = 112, [[-7, -4, 0], [-11, -7, -4], [-9, -5, -2], [-12, -9, -5]], 1.0, 1.0, True
    elif cue == "Loading":
        bpm, chords, drums, arp, gong = 112, [[-7, -4, 0], [-9, -5, -2]], 0.3, 0.0, True
    elif cue == "Break":
        bpm, chords, drums, arp, gong = 92, [[-7, -3, 0], [-10, -7, -3], [-5, -2, 2], [-7, -3, 0]], 0.0, 0.6, False
    else:  # Results
        bpm, chords, drums, arp, gong = 112, [[-7, -3, 0], [-12, -8, -5], [-10, -7, -3], [-14, -10, -7]], 0.9, 1.0, True
    beat = 60.0 / bpm
    bars = 8
    n = int((bars * 4 + 4) * beat * sr)
    x = np.zeros(n)
    bar_n = int(4 * beat * sr)
    kung, deok, boom = janggu_kung(rng, sr), janggu_deok(rng, sr), buk(rng, sr)
    for bar in range(bars):
        chord = chords[bar % len(chords)]
        start = bar * 4 * beat * sr
        place(x, 0.35 * pad_chord(chord, bar_n + int(0.4 * sr), sr), start)
        bass = saw(note_hz(chord[0] - 12), bar_n, sr) * adsr(bar_n, sr, 0.01, 0.05)
        place(x, 0.3 * lowpass(bass, 400, sr, 3), start)
        for b in range(4):
            at = start + b * beat * sr
            if drums >= 1.0 or (drums > 0 and b == 0):
                place(x, 0.5 * kung * drums, at)
            if drums > 0.5:
                place(x, 0.3 * deok, at + 0.5 * beat * sr)              # the off-beat crack
                if b == 3:
                    place(x, 0.25 * deok, at + 0.75 * beat * sr)
            if drums == 0.0 and b in (0, 2):
                place(x, 0.35 * boom, at)                                # the break's heartbeat pulse
        if gong and bar % 4 == 0:
            place(x, kkwaenggwari(rng, sr, 0.8 if cue != "Loading" else 0.5), start)
        if cue == "Loading":
            for e in range(8):
                place(x, 0.15 * kkwaenggwari(rng, sr, 0.4), start + e * 0.5 * beat * sr)
        if arp > 0:
            steps = 8 if cue != "Break" else 4
            for s in range(steps):
                f = note_hz(chord[s % 3] + (12 if s >= steps // 2 else 0))
                place(x, 0.12 * arp * pluck(f, int(0.4 * sr), sr, 0.18 if cue != "Break" else 0.35), start + s * (4 * beat / steps) * sr)
    x = reverb(x, sr, 1.6, 0.18, rng)
    loop_len = int(bars * 4 * beat * sr)
    # the last bar's ringing (pad release, reverb) runs past the loop's end: fold it back onto the start
    body = x[:loop_len].copy()
    tail = x[loop_len:]
    body[: len(tail)] += tail
    return level(highpass(body, 30, sr), -2.0)


MUSIC = ["Menu", "Loading", "Break", "Results"]


# --- write -----------------------------------------------------------------------------------------------------------

def main():
    os.makedirs(OUT, exist_ok=True)
    written = 0
    for set_index, (set_name, (f0, scale)) in enumerate(VOICES.items()):
        for cue_index, (cue, count) in enumerate(VOICE_VARIANTS.items()):
            for v in range(1, count + 1):
                rng = np.random.default_rng(1000 * set_index + 37 * cue_index + v)
                x = VOICE_CUES[cue](rng, f0 * rng.uniform(0.97, 1.03), scale)
                write_wav(os.path.join(OUT, f"SW_Voice{set_name}_{cue}_{v:02d}.wav"), x, VOICE_SR)
                written += 1
    for size_index, size in enumerate(CROWD_SIZE):
        for cue_index, (cue, make) in enumerate(CROWD_CUES.items()):
            for v in range(1, CROWD_VARIANTS + 1):
                rng = np.random.default_rng(5000 + 100 * size_index + 10 * cue_index + v)
                write_wav(os.path.join(OUT, f"SW_Crowd{size}_{cue}_{v:02d}.wav"), make(rng, size), CROWD_SR)
                written += 1
    for i, venue in enumerate(VENUES):
        rng = np.random.default_rng(9000 + i)
        write_wav(os.path.join(OUT, f"SW_Bed_{venue}_01.wav"), bed(rng, venue), BED_SR)
        written += 1
        print("bed", venue, flush=True)
    for i, cue in enumerate(MUSIC):
        rng = np.random.default_rng(12000 + i)
        write_wav(os.path.join(OUT, f"SW_Music_{cue}_01.wav"), music(rng, cue), MUSIC_SR)
        written += 1
        print("music", cue, flush=True)
    print(f"wrote {written} placeholder sounds to {OUT}")


if __name__ == "__main__":
    main()
