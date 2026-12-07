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
| 6b. Bow | `... -ExecCmds="py Tools/Unreal/fix_bow_arms.py quit"` (Bow, Bow_Mirror; safe to rerun) | lean eased to 27 degrees, arms along the sides to the outer thighs |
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

Every take refers back to the calibration pose (2026-11-30, for the CHM/DEF/HIT/KCK/PNF takes, which Nexus left with no
labels at all):

- **Re-stuck markers, from the take's own calibration pose** (`own_calibration`). A marker still unlabelled after the
  growing is predicted in the take's opening T-pose from its rigid partners in the session calibration
  (`Subject 2_TPose01`); the unlabelled trajectory sitting on that prediction (within 120 mm, clearly nearest, riding
  the marker's bone) takes the label, and its own bone distances are learnt. RTIB was re-stuck ~70 mm down the shin
  after the FTW takes and was being thrown away and filled; it is now the captured marker in 70 takes.
- **Rigid groups held to their calibration shape** (`rematch_groups`). Each foot (ANK/HEE/TOE/MT5), hand
  (WRA/WRB/FIN), the head and the pelvis are fitted frame by frame to their shape in the take's own T-pose; where the
  labels do not fit (after a jump kick lands, the ankle marker had been taken as the toe and the real heel, toe and
  MT5 lay unlabelled on the floor) or are missing, the group is labelled again from the points near it that fit the
  shape best (RMS under 12 mm).
- **Markers that came off** (STRN and C7 later in the session, LANK in PNF-01) are rebuilt for the whole take from the
  calibration pose's shape carried by their partners; a gap the neighbouring frames cannot bridge falls back to the
  calibration shape too, moved to meet the seen samples at both ends, before the last-resort cubic.

`label_report.json` lists per take `own_calibration` (what was found, how far from the session calibration) and
`rematched` (samples re-picked per marker).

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

## Subject 2's techniques (2026-11-30 zips: CHM, DEF, HIT, KCK, PNF)

These replace the Subject 1 test kick: `Roundhouse_Trunk` is now Subject 2's rear-leg body roundhouse (KCK-01). Every
DT_MoveData row with a capture is cut as kind `kick` with `move=<row>`: retimed to the row's startup/active/recovery
from `Data/Combat/DT_MoveData.csv`, the impact in the middle of the active phase. Spins and jumps start 0.35-0.45 s
before the kicking foot lifts (their wind-up). Kicks whose support foot travels over 15 cm (tornado, the skip axe kick,
jump kicks) keep the steps and take the hips' travel out as root curves instead of pinning the support foot. The punch
(PNF-01, rear hand) is retimed the same way on the punching wrist's reach.

The game throws the lead leg by default and the back leg with RT, so a row can now hold both captures:
`<Leg>LegMontage` is the back-leg throw and the new `<Leg>LegLeadMontage` the lead-leg throw (FOpenStanceMoveRow;
without one the leg's montage plays, as before). `import_mocap_takes.py` names a technique's montages from the cut
(`prepared_takes.json` `montages`): `AM_<Row>_<Leg>` or `AM_<Row>_Lead_<Leg>`, `<Leg>` being the leg that throws in
that clip (its `_Mirror` throws the other). A punch is named for the stance's lead leg (the game passes it for
punches). A montage that already plays a different clip is made again.

| Row | Back leg (take) | Lead leg (take) |
|---|---|---|
| Roundhouse_Trunk / _Head | KCK-01_2 / KCK-04 | KCK-01_1 / KCK-03 |
| SideKick_Trunk / _Head | KCK-09_03 / KCK-09_04 (from left lead) | KCK-09_01 / KCK-09_02 |
| Hook_Trunk / _Head | KCK-13_02 / KCK-13_04 (from left lead) | KCK-13_01 / KCK-13_03 |
| Axe_Head | KCK-12_03 | KCK-12_01 (from left lead) |
| SpinSide_Trunk / _Head | KCK-14 / KCK-15 (the counter, foot at head height) | - |
| SpinHook_Trunk / _Head | KCK-16_01 / KCK-16_02 | - |
| Tornado_Trunk / _Head | KCK-23_01 / KCK-23_02 | - |
| Roundhouse_Trunk_Jump / Roundhouse_Head_Jump | KCK-26_03 / KCK-26_04 | KCK-26_01 / - |
| SideKick_Trunk_Jump, Hook_Trunk_Jump, Axe_Head_Jump | KCK-32_02, KCK-33_02, KCK-34_02 | KCK-32_01, KCK-33_01, KCK-34_01 |
| SpinHook_Trunk_Jump | KCK-25 | - |
| Punch_Trunk | PNF-01_01 | - |

KCK-03 and KCK-04 were captured the other way round from the shot list (KCK-03 is the lead leg). Not in DT_MoveData
yet, cut as clips for later: chambers (CHM-01/04/07_01/08/14), the skip, step-back counter and switch roundhouses,
jumping back kick, the miss recoveries, lead punch, clinch-break punch, the feints (PNF-06 to 10), blocks, cover,
parry, leg check, evasions, clinch entry, turn away (DEF), hit reactions (HIT-01 to 06 from the front, hit while
chambered, groin), the counter-clockwise turn, boundary check, walk and jog in place. Alternate takes not cut:
KCK-12_02/12_04, KCK-26_02, KCK-09/13 duplicates, HIT-13_02, PNF-01_02, PNF-02_02, CHM-07_02 re-export (Chamber_High_Rear
unchanged), FTW-30 (walk turns; 61% of its markers labelled, no T-pose).
