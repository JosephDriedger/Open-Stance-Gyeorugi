"""Check every technique montage plays the captured clip its name stands for, and re-point the ones that do not.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -unattended -nullrhi -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/fix_kick_montages.py [check] quit"

The names come from Resources/Mocap/Session_2026-11-23/Prepared/prepared_takes.json (`montages`: AM_<Move>[_Lead]_<Leg>,
named for the throwing leg, '' for the clip and '_Mirror' for its mirror). A montage that plays another clip has its
segment pointed at the right one in place, so DT_MoveData's references stay valid (import_mocap_takes.py deletes and
recreates it, which a referenced montage can refuse). With `check` nothing is changed. Check the montages out in
Perforce first. Log: Saved/Logs/fix_kick_montages.txt.

AM_Roundhouse_Trunk_Left and _Right played each other's clip (left from Subject 1's test kick, named the other way):
a back-leg roundhouse kicked with the lead leg while the kick-height IK lifted the other.
"""
import json
import sys

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
TAKES = f"{REPO}/Resources/Mocap/Session_2026-11-23/Prepared/prepared_takes.json"
MOVES = "/Game/Animation/Moves"
MOCAP = "/Game/Animation/Mocap"
EAL = unreal.EditorAssetLibrary
CHECK_ONLY = "check" in [a.lower() for a in sys.argv[1:]]
lines = []


def log(*parts):
    lines.append(" ".join(str(p) for p in parts))


def montage_source(montage):
    """The sequence the montage's first segment plays, as a package path."""
    tracks = montage.get_editor_property("slot_anim_tracks")
    segment = tracks[0].get_editor_property("anim_track").get_editor_property("anim_segments")[0]
    ref = segment.get_editor_property("anim_reference")
    return ref.get_path_name().split(".")[0] if ref else "None"


def main():
    clips = json.load(open(TAKES, encoding="utf-8"))["clips"]
    wrong = fixed = 0
    for clip, info in clips.items():
        for suffix, montage_name in (info.get("montages") or {}).items():
            path = f"{MOVES}/{montage_name}"
            want = f"{MOCAP}/AS_Mocap_{clip}{suffix}"
            if not EAL.does_asset_exist(path) or not EAL.does_asset_exist(want):
                log("MISSING", path if not EAL.does_asset_exist(path) else want)
                continue
            montage = EAL.load_asset(path)
            tracks = montage.get_editor_property("slot_anim_tracks")
            segment = tracks[0].get_editor_property("anim_track").get_editor_property("anim_segments")[0]
            had_path = montage_source(montage)
            if had_path == want:
                continue
            wrong += 1
            log("WRONG", montage_name, "plays", had_path, "- wants", want)
            if CHECK_ONLY:
                continue
            seq = EAL.load_asset(want)
            # Every struct, and every array element, comes back as a copy: set the segment, put it back in its array,
            # the array in the track, the track back in the montage's array, and that array on the montage.
            segment.set_editor_property("anim_reference", seq)
            segment.set_editor_property("anim_start_time", 0.0)
            segment.set_editor_property("anim_end_time", seq.get_play_length())
            track = tracks[0]
            anim_track = track.get_editor_property("anim_track")
            segments = anim_track.get_editor_property("anim_segments")
            segments[0] = segment
            anim_track.set_editor_property("anim_segments", segments)
            track.set_editor_property("anim_track", anim_track)
            tracks[0] = track
            montage.set_editor_property("slot_anim_tracks", tracks)
            now = montage_source(montage)
            if now != want:
                log("NOT CHANGED", montage_name, "still plays", now)
                continue
            if EAL.save_asset(path, only_if_is_dirty=False):
                fixed += 1
                log("FIXED", montage_name, "->", want, f"{montage.get_play_length():.3f}s")
            else:
                log("SAVE FAILED", path, "(checked out in Perforce?)")
    log(f"{wrong} wrong, {fixed} fixed")


try:
    main()
finally:
    with open(f"{REPO}/Saved/Logs/fix_kick_montages.txt", "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    if "quit" in [a.lower() for a in sys.argv[1:]]:
        unreal.SystemLibrary.quit_editor()
