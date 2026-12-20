"""Import the placeholder sounds (Tools/Audio/generate_placeholder_sfx.py, generate_placeholder_venue_audio.py) as SoundWaves.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/import_placeholder_sfx.py [SW_Voice SW_Crowd ...] quit"

Reads Resources/Audio/Placeholder/SW_<Cue>_<NN>.wav and writes /Game/Audio/Placeholder/SW_<Cue>_<NN>, which is where
UOpenStanceAudioSettings looks for them by default. Existing sounds are replaced. Name prefixes as arguments import only
the files that start with one (SW_Voice SW_Crowd SW_Bed SW_Music for the venue audio, SW_Coach for the corner
coaches). The venue beds, the music, the tired breathing and the coaches' break murmur are imported looping. Check out
(or p4 add) Content/Audio/Placeholder in Perforce first, or the saves fail silently. Log: Saved/Logs/import_placeholder_sfx.txt.
"""
import glob
import os
import sys
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
DEST = "/Game/Audio/Placeholder"
EAL = unreal.EditorAssetLibrary
PREFIXES = [a for a in sys.argv[1:] if a.startswith("SW_")]
LOOPS = ("SW_Bed_", "SW_Music_")


def loops(name):
    return name.startswith(LOOPS) or "_BreathTired_" in name or "_BreakMurmur_" in name

LOG = open(f"{REPO}/Saved/Logs/import_placeholder_sfx.txt", "w", encoding="utf-8")
try:
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    wavs = sorted(glob.glob(f"{REPO}/Resources/Audio/Placeholder/SW_*.wav"))
    if PREFIXES:
        wavs = [w for w in wavs if os.path.basename(w).startswith(tuple(PREFIXES))]
    if not wavs:
        LOG.write("FAILED no wavs; run Tools/Audio/generate_placeholder_sfx.py first\n")
    ok = 0
    for wav in wavs:
        name = os.path.splitext(os.path.basename(wav))[0]
        task = unreal.AssetImportTask()
        task.filename, task.destination_path, task.destination_name = wav, DEST, name
        task.automated, task.replace_existing, task.save = True, True, False
        tools.import_asset_tasks([task])
        sound = EAL.load_asset(f"{DEST}/{name}")
        if not isinstance(sound, unreal.SoundWave):
            LOG.write(f"FAILED {name}\n")
            continue
        if loops(name):
            sound.set_editor_property("looping", True)
        saved = EAL.save_asset(f"{DEST}/{name}", only_if_is_dirty=False)
        ok += 1 if saved else 0
        LOG.write(f"imported {name} {sound.get_editor_property('duration'):.2f}s"
                  f"{' looping' if sound.get_editor_property('looping') else ''} saved={saved}\n")
    LOG.write(f"DONE {ok}/{len(wavs)} saved\n")
except Exception:
    LOG.write("ERROR\n" + traceback.format_exc())
finally:
    LOG.close()
    if "quit" in sys.argv[1:]:
        unreal.SystemLibrary.quit_editor()
