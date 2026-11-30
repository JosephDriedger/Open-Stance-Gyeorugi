"""Import one referee's voice lines (GDD 8.5, 11.2; Docs/Open_Stance_Audio_Recording_List.docx, REF-01 to REF-14).

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/import_referee_voice.py Kelvin [Jorge ...] quit"

Reads Resources/Audio/Referee/<Referee>/<Cue>.wav (48 kHz mono, one file per cue, named as OpenStanceReferee.cpp
names the cues, e.g. ShiJak, ChungGamJeom, Count3) and writes /Game/Audio/Referee/<Referee>/<Cue> as SoundWaves,
which is where the referee loads them. Existing sounds are replaced. Check out Content/Audio/Referee/<Referee> in
Perforce first if it already exists, or the saves fail silently. Log: Saved/Logs/import_referee_voice.txt.
"""
import glob
import os
import sys
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
EAL = unreal.EditorAssetLibrary
LOG = open(f"{REPO}/Saved/Logs/import_referee_voice.txt", "w", encoding="utf-8")
try:
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    for referee in [a for a in sys.argv[1:] if a != "quit"]:
        dest = f"/Game/Audio/Referee/{referee}"
        wavs = sorted(glob.glob(f"{REPO}/Resources/Audio/Referee/{referee}/*.wav"))
        if not wavs:
            LOG.write(f"FAILED no wavs for {referee}\n")
        for wav in wavs:
            cue = os.path.splitext(os.path.basename(wav))[0]
            task = unreal.AssetImportTask()
            task.filename, task.destination_path, task.destination_name = wav, dest, cue
            task.automated, task.replace_existing, task.save = True, True, False
            tools.import_asset_tasks([task])
            sound = EAL.load_asset(f"{dest}/{cue}")
            if not isinstance(sound, unreal.SoundWave):
                LOG.write(f"FAILED {referee}/{cue}\n")
                continue
            saved = EAL.save_asset(f"{dest}/{cue}", only_if_is_dirty=False)
            LOG.write(f"imported {referee}/{cue} {sound.get_editor_property('duration'):.2f}s saved={saved}\n")
    LOG.write("DONE\n")
except Exception:
    LOG.write("ERROR\n" + traceback.format_exc())
finally:
    LOG.close()
    if "quit" in sys.argv[1:]:
        unreal.SystemLibrary.quit_editor()
