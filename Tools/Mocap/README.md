# Mocap pipeline (Vicon C3D to Unreal)

Subject 2 session (Resources/Mocap/Session_2026-11-23: raw takes as exported from Vicon Nexus, 120 Hz, mm, Z up).
Run from the repo root, in this order. Each step only reads the step before it.

| Step | Script | Writes |
|---|---|---|
| 1. Label and clean | `py -I Tools/Mocap/label_takes.py [Take ...]` | `Labelled/<Take>.c3d`, `label_report.json`, `donors.json` |
| 2. Check the labels | `py -I Tools/Mocap/check_labelled.py [Take ...]` | `Labelled/Sheets/<Take>.png`, `check_report.json` |
| 3. Cut clips | `py -I Tools/Mocap/prepare_takes.py [Clip ...]` | `Prepared/<Clip>[_Mirror].c3d`, `Calibration_<Take>[_Mirror].c3d`, `prepared_takes.json` |
| 4. Retarget | `py -I Tools/Mocap/retarget_takes.py [--jobs 6] [Clip ...]` (MotionBuilder 2027 mobupy) | `Retarget/<Clip>[_Mirror]_Baked.fbx`, reports, `retarget_takes_summary.json` |
| 5. Import | `UnrealEditor-Cmd ... -ExecCmds="py Tools/Unreal/import_mocap_takes.py quit"` | `/Game/Animation/Mocap/AS_Mocap_<Clip>[_Mirror]` with root curves |
| 6. Untwist | `... -ExecCmds="py Tools/Unreal/fix_mocap_twist.py quit"` (all AS_Mocap clips, guards too; safe to rerun) | knees and elbows as hinges, twist bones, fists |
| 7. Check twist | `... -ExecCmds="py Tools/Unreal/check_mocap_twist.py quit"` | `Saved/Logs/check_mocap_twist.txt` |
| 8. Look | `import_mocap_takes.py verify` then `py -I Tools/Mocap/draw_clip_strips.py`; `Tools/Unreal/capture_mocap_clips.py [Clip ...] [hands] [tag=x]` | `Saved/Screenshots/MocapClips/` (filmstrips, foot slide, in-engine shots) |
| 9. Video | `py -I Tools/Mocap/make_showcase_video.py --record` (game offscreen, `os.PlayShowcase`, 1080p 60 fps) | `Saved/Videos/Mocap_Showcase.mp4` |

Run one Unreal job at a time (assets and the editor DLL lock), and if a headless editor is still running after its log
says DONE, end that process: they sometimes hang on quit.

The first guard clips (IDL-01 to IDL-09_1) went through the older guard-only scripts, which read the raw takes and
calibrate on `Subject 2_TPose01`: `prepare_guard_takes.py`, `retarget_guard_takes.py`, `Tools/Unreal/import_guard_clips.py`.

## What the cleanup does (label_takes.py)

Nexus left many takes partly labelled (FTW-06 onwards and HIT-09 drop markers into unlabelled `*N` trajectories, and
some labels are wrong for a whole take) and the CHM takes not labelled at all. Ghost reflections share the `*` slots.
The labeller splits every trajectory into fragments, bootstraps unlabelled takes from their opening T-pose, checks
the given labels against the markers on the same bone, grows labels by predicting each missing marker from its rigid
neighbours, searches each limb for whole-take swaps (FTW-08 right ankle/heel, FTW-22_1 left heel/toe, IDL-10_1 right
head markers), fills gaps from the neighbours (or a cubic), and takes out one- to few-frame spikes.

Some markers were re-stuck in a slightly different place during the session (C7 and the right tibia among them), so
each take calibrates its MotionBuilder actor on its own opening T-pose; a take without one borrows the T-pose of the
take whose bone distances match best.

## Clips are in place

The greybox places the fighter where the match simulation says and plays the pose on top, so travel and turning are
taken out of the markers. Clips that travel or turn carry Unreal float curves `RootForward`, `RootRight` (cm) and
`RootYaw` (degrees, left +), each 0 at the first frame; the game moves the fighter by them to keep the feet planted.
Only pivots, the turn-around and circling keep a yaw curve. `_Mirror` is the left-lead version (right and yaw negated).
Stance switches and `Chamber_High_Rear` end in the other stance.

## Twist (fix_mocap_twist.py)

The MotionBuilder retarget leaves every clip's shins rolled 40-60 degrees about their length against the thighs and the
forearms 90-180 degrees against the upper arms (a roll offset from the characterization, not the capture): on the mesh
the knees point off the toes, the feet look rolled and the elbows and wrists wring. The joint positions are right, so
the fix rebuilds thigh/calf and upper arm/forearm as hinges from them (knee and elbow facing where they bend), keeps
the hands' and feet's captured world rotations, and spreads the forearm's and shin's turn along the MetaHuman twist
bones. The capture has no finger markers, so the same pass curls the fingers into fists (relaxed for charyeot and bow).

## The captured kick (Subject 1 test session)

Subject 1's test takes (Resources/Mocap/TestSession_2026-11-10) go through the same steps with `--session` and
`--subject "Subject 1"` (`label_takes.py` also `--calibration calibrationpose`, the session's T-pose take). Only
`testkick2` is cut: a rear-leg roundhouse from left lead, the right foot to 124 cm (chest height on the fighter), so it
plays for DT_MoveData `Roundhouse_Trunk`.

    py -I Tools/Mocap/label_takes.py --session Resources/Mocap/TestSession_2026-11-10 --subject "Subject 1" --calibration calibrationpose calibrationpose testkick2
    py -I Tools/Mocap/prepare_takes.py --session Resources/Mocap/TestSession_2026-11-10 --subject "Subject 1"
    py -I Tools/Mocap/retarget_takes.py --session Resources/Mocap/TestSession_2026-11-10 Roundhouse_Trunk
    UnrealEditor-Cmd ... -ExecCmds="py Tools/Unreal/import_mocap_takes.py session=Resources/Mocap/TestSession_2026-11-10 Roundhouse_Trunk quit"
    UnrealEditor-Cmd ... -ExecCmds="py Tools/Unreal/fix_mocap_twist.py Roundhouse_Trunk Roundhouse_Trunk_Mirror quit"
    UnrealEditor-Cmd ... -ExecCmds="py Tools/Unreal/create_move_data_table.py quit"

`prepare_takes.py` kind `kick` retimes the take to the row's phases (`game`: startup, active, recovery): from 0.15 s
before the foot lifts to the rechamber, with the foot's highest point in the middle of the active phase (a smooth,
monotone time warp), so the montage plays at its own length (`AnimationSeconds` 0.70). The support foot's slide into
the kick is taken out at the ball of the foot (the game keeps the fighter where the simulation puts it); the hips still
drive forward over it. The clip ends in the rechamber and the game blends the guard back in, as the kick does not
switch stance. `import_mocap_takes.py` makes the montages `/Game/Animation/Moves/AM_Roundhouse_Trunk_Right` (the
clip) and `_Left` (its mirror, right lead), which the row's `RightLegMontage` and `LeftLegMontage` name; the game plays
a leg's own montage unmirrored. `os.PlayShowcase` ends with the kick from both stances.

Limits: one performer's test take; the game's timing plays the lift to the impact 2.6x faster than performed (0.66 s to 0.25 s)
and the rechamber a little slower (0.36 s to 0.45 s), which the next capture should match more closely. The spin and jump
test takes are not cut yet (the spin kick's pelvis markers distort, the first kick take is a 0.45 s stub).
