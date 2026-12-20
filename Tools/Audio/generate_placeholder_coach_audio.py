"""Make placeholder corner-coach sounds until the library recordings (COA-01 to 07) are in.

    py Tools/Audio/generate_placeholder_coach_audio.py

Writes, into Resources/Audio/Placeholder (16-bit mono, 48 kHz):

    SW_Coach<Set>_<Cue>_<NN>.wav     each coach's voice (CoachA a man's, CoachB a woman's): the shouts "Go!", "Again!",
                                     "Distance!", "Watch the clock!", "Good!" (COA-01), "Yes!" with claps (COA-03), a
                                     wordless breath out (COA-04) and the break's mumbled advice, a 24 s loop (COA-05)
    SW_CoachCorner_<Cue>_<NN>.wav    the corner's foley, which both coaches share: claps (COA-02), the water bottle and
                                     towel (COA-06), the chair (COA-07)

Tools/Unreal/import_placeholder_sfx.py SW_Coach quit imports them (the murmur loops). Keep the variant counts in step
with OpenStanceAudioSettings.cpp (PlaceholderCoachVariants).

The words are spoken by Windows' own text-to-speech voices (Microsoft David and Zira, System.Speech), written straight
to a file, never played, then pitched up, brightened, pushed and set a few metres away so they read as shouts from the
corner chair. They are stand-ins for timing and level only: Windows' voices are not cleared for shipping in a game,
so the library recordings must replace them before any release. The rest is synthesized from noise, as in
generate_placeholder_venue_audio.py, and seeded, so a rerun gives the same files.
"""
import os
import subprocess
import sys
import tempfile
import wave

import numpy as np
from scipy import signal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from generate_placeholder_venue_audio import (OUT, adsr, band, breath_noise, highpass, level, loop_seamless, lowpass,  # noqa: E402
                                               reverb, voiced, write_wav)

SR = 48000

# Variants per cue (OpenStanceAudioSettings.cpp: PlaceholderCoachVariants).
SHOUTS = {"Go": "Go!", "Again": "Again!", "Distance": "Distance!", "WatchClock": "Watch the clock!", "Good": "Good!"}
SHOUT_VARIANTS = 3
CELEBRATE_VARIANTS = 2
FRUSTRATED_VARIANTS = 2
CLAP_VARIANTS, BOTTLE_VARIANTS, CHAIR_VARIANTS = 3, 2, 3

# The two coaches: the Windows voice, how far each variant is pitched up (semitones: urgency), and the breath's pitch.
COACHES = {"CoachA": ("Microsoft David Desktop", (2.0, 3.0, 2.5), 120.0, 1.0),
           "CoachB": ("Microsoft Zira Desktop", (1.5, 2.5, 2.0), 210.0, 1.17)}

# What the coaches murmur in the break: unintelligible once filtered, so it only has to sound like advice.
MURMUR = ("Okay, listen. Breathe. You are doing well, keep your guard up and your hands high. He drops his rear "
          "hand every time he kicks, so wait for it, then counter with the back leg. Watch the distance, do not "
          "chase him to the edge. Use the front leg cut kick to stop him coming in. Stay calm, stay low, small steps. "
          "When he switches, you switch. Two more points and we are clear. Short combinations, then out. Good, drink "
          "some water. Look at me. You know this. One more round, all right? Hands up, chin down, and move.")


# --- the Windows voices ----------------------------------------------------------------------------------------------

def speak_all(lines):
    """Speaks each (voice, rate, text, path) to a 48 kHz mono wav with System.Speech. Nothing is played."""
    script = ["Add-Type -AssemblyName System.Speech",
              "$fmt = New-Object System.Speech.AudioFormat.SpeechAudioFormatInfo(48000, "
              "[System.Speech.AudioFormat.AudioBitsPerSample]::Sixteen, [System.Speech.AudioFormat.AudioChannel]::Mono)"]
    for voice, rate, text, path in lines:
        script += ["$s = New-Object System.Speech.Synthesis.SpeechSynthesizer",
                   f"$s.SelectVoice('{voice}')",
                   f"$s.Rate = {rate}",
                   "$s.Volume = 100",
                   f"$s.SetOutputToWaveFile('{path}', $fmt)",
                   f"$s.Speak('{text}')",
                   "$s.Dispose()"]
    result = subprocess.run(["powershell", "-NoProfile", "-NonInteractive", "-Command", "-"],
                            input="\n".join(script), capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError(result.stderr)


def read(path):
    with wave.open(path) as w:
        return np.frombuffer(w.readframes(w.getnframes()), "<i2").astype(float) / 32768.0


def trim(x, threshold_db=-40.0, pad=0.02):
    env = np.abs(x)
    on = np.where(env > np.max(env) * 10 ** (threshold_db / 20))[0]
    if not len(on):
        return x
    p = int(pad * SR)
    return x[max(0, on[0] - p): on[-1] + p]


def pitch_up(x, semitones):
    """Up by resampling, which also shortens it: a shout is higher and quicker than speech."""
    factor = 2 ** (semitones / 12.0)
    return signal.resample(x, int(len(x) / factor))


def shout(x, rng, semitones):
    """Speech into a shout from the corner chair: higher, brighter, pushed, a few metres off in the room."""
    x = pitch_up(trim(x), semitones)
    x = highpass(x, 160, SR)
    x = x + 0.9 * band(x, 1800, 4200, SR)           # the presence of a raised voice
    x = np.tanh(3.0 * x / (np.max(np.abs(x)) or 1)) # pushed
    x = lowpass(x, 7500, SR)                        # a few metres away
    x = x * adsr(len(x), SR, 0.004, 0.03)
    x = np.concatenate([x, np.zeros(int(0.35 * SR))])
    return level(reverb(x, SR, 0.8, 0.18, rng, predelay=0.02), -3.0)


# --- synthesized ------------------------------------------------------------------------------------------------------

def clap(rng, gain=1.0):
    n = int(0.03 * SR)
    t = np.arange(n) / SR
    x = band(rng.standard_normal(n), 900, 3200, SR) * np.exp(-t / 0.006)
    return x * gain


def claps(rng, count, gap=0.19):
    n = int((count * gap + 0.3) * SR)
    out = np.zeros(n)
    for k in range(count):
        at = int((k * gap + rng.uniform(-0.01, 0.01)) * SR) + int(0.01 * SR)
        c = clap(rng, rng.uniform(0.8, 1.0))
        out[at:at + len(c)] += c
    return out


def frustrated(rng, f0, scale):
    """A breath out through the nose and mouth, with a little voice under it: no words (COA-04)."""
    n = int(rng.uniform(0.55, 0.7) * SR)
    breath = breath_noise(rng, n, SR, 300 * scale, 2800) * adsr(n, SR, 0.04, 0.35)
    hum = voiced(rng, np.linspace(f0 * 1.05, f0 * 0.8, n), SR, scale, "uh", jitter=0.02, breath=0.5) * adsr(n, SR, 0.06, 0.3)
    x = np.concatenate([0.9 * breath + 0.25 * hum, np.zeros(int(0.25 * SR))])
    return level(reverb(x, SR, 0.8, 0.15, rng), -10.0)


def murmur(x, rng):
    """The break's advice, low and close but mumbled past understanding (COA-05), as a 24 s loop."""
    x = trim(x)
    seconds = 24.0
    reps = int(np.ceil((seconds + 1.0) * SR / len(x)))
    x = np.concatenate([x] * reps)[: int((seconds + 1.0) * SR)]
    x = lowpass(highpass(x, 120, SR), 420, SR, 4)            # the words go, the voice stays
    x = x * (0.75 + 0.25 * np.sin(2 * np.pi * 0.21 * np.arange(len(x)) / SR + rng.uniform(0, 6.28)))
    return level(loop_seamless(x, SR, 1.0), -18.0)


def bottle_towel(rng):
    """The cap clicking open, two squeezes of water, the cap, and the towel over the face (COA-06)."""
    out = np.zeros(int(2.4 * SR))
    def put(clip, at):
        s = int(at * SR)
        out[s:s + len(clip)] += clip[: len(out) - s]
    n = int(0.015 * SR)
    put(band(rng.standard_normal(n), 2500, 7000, SR) * np.exp(-np.arange(n) / (0.002 * SR)) * 0.6, 0.05)
    for k, at in enumerate((0.35, 0.8)):
        m = int(0.32 * SR)
        t = np.arange(m) / SR
        squirt = band(rng.standard_normal(m), 900, 4000, SR) * adsr(m, SR, 0.02, 0.12)
        gulp = np.sin(2 * np.pi * np.cumsum(260 + 90 * np.sin(2 * np.pi * 7 * t)) / SR) * np.exp(-t / 0.08) * 0.25
        put(0.5 * squirt + gulp, at + rng.uniform(-0.03, 0.03))
    put(band(rng.standard_normal(n), 2500, 7000, SR) * np.exp(-np.arange(n) / (0.002 * SR)) * 0.5, 1.3)
    m = int(0.7 * SR)
    wipe = lowpass(rng.standard_normal(m), 1800, SR) * np.sin(np.linspace(0, np.pi, m)) ** 2
    put(0.7 * wipe * (0.7 + 0.3 * np.sin(2 * np.pi * 6 * np.arange(m) / SR)), 1.55)
    return level(reverb(out, SR, 0.8, 0.12, rng), -9.0)


def chair(rng):
    """A metal-framed chair: a scrape on the floor and the weight going onto it (COA-07)."""
    m = int(rng.uniform(0.3, 0.5) * SR)
    t = np.arange(m) / SR
    stick = (np.sin(2 * np.pi * rng.uniform(28, 40) * t) > 0.2).astype(float)   # stick and slip
    scrape = sum(band(rng.standard_normal(m), f * 0.9, f * 1.1, SR) for f in (rng.uniform(600, 800), rng.uniform(1300, 1700)))
    scrape = scrape * lowpass(stick, 300, SR) * np.sin(np.linspace(0, np.pi, m)) ** 0.7
    k = int(0.18 * SR)
    tk = np.arange(k) / SR
    thump = np.sin(2 * np.pi * 95 * tk) * np.exp(-tk / 0.04) + band(rng.standard_normal(k), 1500, 4000, SR) * np.exp(-tk / 0.01) * 0.3
    out = np.zeros(m + k + int(0.3 * SR))
    out[:m] += 0.6 * scrape
    s = m + int(0.05 * SR)
    out[s:s + k] += thump[: len(out) - s]
    return level(reverb(out, SR, 0.8, 0.12, rng), -9.0)


# --- write -----------------------------------------------------------------------------------------------------------

def main():
    os.makedirs(OUT, exist_ok=True)
    tmp = tempfile.mkdtemp(prefix="coach_tts_")
    lines = []
    for name, (voice, _, _, _) in COACHES.items():
        for cue, text in SHOUTS.items():
            for v in range(1, SHOUT_VARIANTS + 1):
                lines.append((voice, 2 + v, text, os.path.join(tmp, f"{name}_{cue}_{v}.wav")))
        for v in range(1, CELEBRATE_VARIANTS + 1):
            lines.append((voice, 2 + v, "Yes!", os.path.join(tmp, f"{name}_Yes_{v}.wav")))
        lines.append((voice, 1, MURMUR, os.path.join(tmp, f"{name}_Murmur.wav")))
    speak_all(lines)

    written = 0
    for set_index, (name, (_, semis, f0, scale)) in enumerate(COACHES.items()):
        for cue_index, cue in enumerate(SHOUTS):
            for v in range(1, SHOUT_VARIANTS + 1):
                rng = np.random.default_rng(20000 + 100 * set_index + 10 * cue_index + v)
                x = shout(read(os.path.join(tmp, f"{name}_{cue}_{v}.wav")), rng, semis[v - 1])
                write_wav(os.path.join(OUT, f"SW_{name}_{cue}_{v:02d}.wav"), x, SR)
                written += 1
        for v in range(1, CELEBRATE_VARIANTS + 1):
            rng = np.random.default_rng(21000 + 100 * set_index + v)
            yes = shout(read(os.path.join(tmp, f"{name}_Yes_{v}.wav")), rng, semis[v - 1] + 1.0)
            hands = 0.5 * claps(rng, 4, 0.16)
            x = np.zeros(max(len(yes), int(0.15 * SR) + len(hands)))
            x[: len(yes)] += yes
            x[int(0.15 * SR): int(0.15 * SR) + len(hands)] += hands
            write_wav(os.path.join(OUT, f"SW_{name}_Celebrate_{v:02d}.wav"), level(x, -3.0), SR)
            written += 1
        for v in range(1, FRUSTRATED_VARIANTS + 1):
            rng = np.random.default_rng(22000 + 100 * set_index + v)
            write_wav(os.path.join(OUT, f"SW_{name}_Frustrated_{v:02d}.wav"), frustrated(rng, f0, scale), SR)
            written += 1
        rng = np.random.default_rng(23000 + set_index)
        write_wav(os.path.join(OUT, f"SW_{name}_BreakMurmur_01.wav"), murmur(read(os.path.join(tmp, f"{name}_Murmur.wav")), rng), SR)
        written += 1
    for v in range(1, CLAP_VARIANTS + 1):
        rng = np.random.default_rng(24000 + v)
        x = claps(rng, 1 + v, rng.uniform(0.17, 0.22))
        write_wav(os.path.join(OUT, f"SW_CoachCorner_Clap_{v:02d}.wav"), level(reverb(x, SR, 0.8, 0.15, rng), -6.0), SR)
        written += 1
    for v in range(1, BOTTLE_VARIANTS + 1):
        write_wav(os.path.join(OUT, f"SW_CoachCorner_BottleTowel_{v:02d}.wav"), bottle_towel(np.random.default_rng(25000 + v)), SR)
        written += 1
    for v in range(1, CHAIR_VARIANTS + 1):
        write_wav(os.path.join(OUT, f"SW_CoachCorner_Chair_{v:02d}.wav"), chair(np.random.default_rng(26000 + v)), SR)
        written += 1
    for f in os.listdir(tmp):
        os.remove(os.path.join(tmp, f))
    os.rmdir(tmp)
    print(f"wrote {written} placeholder coach sounds to {OUT}")


if __name__ == "__main__":
    main()
