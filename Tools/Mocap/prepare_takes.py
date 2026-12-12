"""Cut the labelled Subject 2 takes (Tools/Mocap/label_takes.py) into game clips for Tools/MotionBuilder/retarget_c3d.py.

    py -I Tools/Mocap/prepare_takes.py [--session Resources/Mocap/Session_2026-11-23] [Clip ...]

Reads <session>/Labelled/<Take>.c3d and writes <session>/Prepared/<Clip>.c3d and <Clip>_Mirror.c3d (left lead: left
and right swapped across the opponent line), plus prepared_takes.json with each clip's frame range, its calibration
(file and frame) and, for clips that travel or turn, its root curves. (The first guard clips, IDL-01 to IDL-09_1, stay
with Tools/Mocap/prepare_guard_takes.py.)

Every clip is played in place: the greybox puts the fighter where the match simulation says and plays the pose on
top. So travel and turning are taken out of the markers into root curves, sampled per 120 Hz frame from the clip's
first frame: forward_cm (towards the opponent), right_cm (the fighter's right), yaw_deg (turned to the left, +).
The game moves the fighter by these to keep the feet planted.

Each take calibrates its own actor on its opening T-pose (markers were re-stuck during the session, so the first
T-pose take no longer fits all of them); a take without one borrows the T-pose of the take whose bone distances
match its own best. The clip is turned and moved so the fighter faces down the opponent line the way that T-pose
faces, centred on its hip centre, as prepare_guard_takes.py does with the session calibration.

Clip kinds:
  loop         in-place guard bounce loop (prepare_guard_takes.choose_loop / make_loop)
  hold         still stance held (joon-bi, charyeot): the stillest stretch made into a loop
  change       guard change in place (prepare_guard_takes.change_window)
  travel_loop  advance, retreat, strafe, circle: a loop whose pose (in the body's own frame) closes; the travel and
               turn between its ends become a straight, even root curve
  oneshot      one event (step, pivot, switch, chamber, hit, bow): from 0.5 s before to 0.8 s after it; the root
               follows the pelvis (low-passed to 1.5 Hz) and turns from the facing before to the facing after
Only clips marked `turns` (pivots, turn-around, the spin, circling) keep a yaw curve: the others face the opponent
throughout in the game, so a small turn of the performer's (or joon-bi taken facing the T-pose way before turning to
fight) is taken out of the pose and not reported. Travel loops' roots also follow the pelvis's step rhythm about the
even travel, so the feet stay planted.
"""
import argparse
import json
import sys
from pathlib import Path

import numpy as np
from scipy.interpolate import CubicHermiteSpline, PchipInterpolator
from scipy.signal import butter, filtfilt

sys.path.insert(0, str(Path(__file__).resolve().parent))
from c3d_io import write_points  # noqa: E402
from label_takes import anatomical  # noqa: E402
import prepare_guard_takes as pg  # noqa: E402
from prepare_guard_takes import RATE, SEAM, Take, angle, change_window, choose_loop, guard_section, make_loop, mirror, rotz  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
P_ = 'Subject 2_'
# Take -> clip. Names are what the performer did; the shot-list row is in `row` (the session's take numbers drift from
# the shot list after IDL-15: what each take holds was read off the markers).
CLIPS = [
    # guards and guard changes (right lead)
    dict(take='IDL-20', clip='Guard_LowCompact', kind='loop', row='IDL-19 Low guard bounce'),
    dict(take='IDL-09_2', clip='GuardChange_CrossToLow', kind='change', row='IDL-09'),
    dict(take='IDL-10_1', clip='GuardChange_HighToCross', kind='change', row='IDL-10'),
    dict(take='IDL-10_2', clip='GuardChange_CrossToHigh', kind='change', row='IDL-10'),
    dict(take='IDL-11_1', clip='GuardChange_LowToMixed', kind='change', row='IDL-11'),
    dict(take='IDL-11_2', clip='GuardChange_MixedToLow', kind='change', row='IDL-11'),
    # stance switches: start right lead, end left lead (the _Mirror goes left to right)
    dict(take='IDL-12', clip='StanceSwitch', kind='oneshot', row='IDL-12'),
    dict(take='IDL-13', clip='StanceSwitch_Advance', kind='oneshot', row='IDL-13'),
    dict(take='IDL-14', clip='StanceSwitch_Retreat', kind='oneshot', row='IDL-14'),
    dict(take='IDL-15', clip='StanceSwitch_Hop', kind='oneshot', row='IDL-15 (double switch: ends right lead)'),
    # ceremony
    dict(take='IDL-16', clip='Joonbi_ToGuard', kind='oneshot', row='TRN-11 (captured as IDL-16)', act='body'),
    dict(take='IDL-17', clip='Charyeot', kind='hold', row='IDL-17 / CER-02'),
    dict(take='IDL-18', clip='Joonbi', kind='hold', row='IDL-16 / CER-05 (captured as IDL-18)'),
    dict(take='IDL-19', clip='Bow', kind='oneshot', row='CER-03 (captured as IDL-19)', act='head'),
    # footwork (right lead)
    dict(take='FTW_01', clip='Step_Forward', kind='oneshot', row='FTW-01'),
    dict(take='FTW_02', clip='Step_Back', kind='oneshot', row='FTW-02'),
    dict(take='FTW_03', clip='Advance', kind='travel_loop', row='FTW-03'),
    dict(take='FTW_04', clip='Retreat', kind='travel_loop', row='FTW-04'),
    dict(take='FTW_05', clip='Step_ForwardLong', kind='oneshot', row='FTW-05'),
    dict(take='FTW_06', clip='Step_BackLong', kind='oneshot', row='FTW-06'),
    dict(take='FTW_07', clip='SideStep_Left', kind='oneshot', row='FTW-07'),
    dict(take='FTW_08', clip='SideStep_Right', kind='oneshot', row='FTW-08'),
    dict(take='FTW_09', clip='Strafe_Left', kind='travel_loop', row='FTW-09'),
    dict(take='FTW_10', clip='Strafe_Right', kind='travel_loop', row='FTW-10'),
    dict(take='FTW_11', clip='Circle_Left', kind='travel_loop', turns=True, row='FTW-11'),
    dict(take='FTW_12', clip='Circle_Right', kind='travel_loop', turns=True, row='FTW-12'),
    dict(take='FTW_13_1', clip='Step_ForwardLeft', kind='oneshot', row='FTW-13'),
    dict(take='FTW_13_2', clip='Step_ForwardRight', kind='oneshot', row='FTW-13'),
    dict(take='FTW_14_1', clip='Step_BackLeft', kind='oneshot', row='FTW-14'),
    dict(take='FTW_14_2', clip='Step_BackRight', kind='oneshot', row='FTW-14'),
    dict(take='FTW_20_1', clip='Pivot45_Right', kind='oneshot', turns=True, row='FTW-20'),
    dict(take='FTW_20_2', clip='Pivot45_Left', kind='oneshot', turns=True, row='FTW-20'),
    dict(take='FTW_21_1', clip='Pivot90_Right', kind='oneshot', turns=True, row='FTW-21'),
    dict(take='FTW_21_2', clip='Pivot90_Left', kind='oneshot', turns=True, row='FTW-21'),
    dict(take='FTW_22_1', clip='TurnAround', kind='oneshot', turns=True, row='FTW-22'),
    # chambers and hits
    dict(take='CHM_07_02', clip='Chamber_High_Rear', kind='oneshot', act='knee', row='CHM-07 (rear leg; lands forward in left lead)'),
    dict(take='CHM_09', clip='ChamberHop_Back', kind='travel_loop', section='knee', row='CHM-09'),
    dict(take='HIT_09', clip='Hit_DuringSpin', kind='oneshot', spin=True, row='HIT-09'),
    # --- 2026-11-30 zips (CHM, DEF, HIT, KCK, PNF, FTW-22_2/28-31). What each take holds was read off the markers;
    # right lead unless said. KCK-03 and KCK-04 came out the other way round from the shot list (KCK-03 lead leg).
    # more chambers
    dict(take='CHM_01', clip='Chamber_Lead', kind='oneshot', act='knee', row='CHM-01'),
    dict(take='CHM_04', clip='Chamber_Rear', kind='oneshot', act='knee', row='CHM-04 (lands forward in left lead)'),
    dict(take='CHM_07_01', clip='Chamber_High_Lead', kind='oneshot', act='knee', row='CHM-07 (lead leg)'),
    dict(take='CHM_08_01', clip='ChamberHop_Forward', kind='travel_loop', section='knee', row='CHM-08 (lead leg)'),
    dict(take='CHM_08_02', clip='ChamberHop_Forward_Rear', kind='travel_loop', section='knee', row='CHM-08 (rear leg)'),
    dict(take='CHM_14', clip='SpinChamber', kind='oneshot', act='knee', spin=True, turns=True, row='CHM-14'),
    # captured techniques for DT_MoveData (kind 'kick', retimed to the row's phases). `leg` throws; `lead` marks the
    # lead-leg capture (the row's <Leg>LegLeadMontage), the rest are the back-leg throw (<Leg>LegMontage).
    dict(take='KCK_01_2', clip='Roundhouse_Trunk', kind='kick', move='Roundhouse_Trunk', leg='L', row='KCK-01 rear leg'),
    dict(take='KCK_01_1', clip='Roundhouse_Trunk_Lead', kind='kick', move='Roundhouse_Trunk', leg='R', lead=True, row='KCK-01 lead leg'),
    dict(take='KCK_04', clip='Roundhouse_Head', kind='kick', move='Roundhouse_Head', leg='L', row='KCK-03 rear leg (captured as KCK-04)'),
    dict(take='KCK_03', clip='Roundhouse_Head_Lead', kind='kick', move='Roundhouse_Head', leg='R', lead=True, row='KCK-04 lead leg (captured as KCK-03)'),
    dict(take='KCK_09_03', clip='SideKick_Trunk', kind='kick', move='SideKick_Trunk', leg='R', row='KCK-09 rear leg, from left lead'),
    dict(take='KCK_09_01', clip='SideKick_Trunk_Lead', kind='kick', move='SideKick_Trunk', leg='R', lead=True, row='KCK-09 lead leg'),
    dict(take='KCK_09_04', clip='SideKick_Head', kind='kick', move='SideKick_Head', leg='R', row='KCK-09 rear leg head, from left lead'),
    dict(take='KCK_09_02', clip='SideKick_Head_Lead', kind='kick', move='SideKick_Head', leg='R', lead=True, row='KCK-09 lead leg head'),
    dict(take='KCK_13_02', clip='Hook_Trunk', kind='kick', move='Hook_Trunk', leg='R', row='KCK-13 rear leg, from left lead'),
    dict(take='KCK_13_01', clip='Hook_Trunk_Lead', kind='kick', move='Hook_Trunk', leg='R', lead=True, row='KCK-13 lead leg'),
    dict(take='KCK_13_04', clip='Hook_Head', kind='kick', move='Hook_Head', leg='R', row='KCK-13 rear leg head, from left lead'),
    dict(take='KCK_13_03', clip='Hook_Head_Lead', kind='kick', move='Hook_Head', leg='R', lead=True, row='KCK-13 lead leg head'),
    dict(take='KCK_12_03', clip='Axe_Head', kind='kick', move='Axe_Head', leg='L', row='KCK-12 rear leg'),
    dict(take='KCK_12_01', clip='Axe_Head_Lead', kind='kick', move='Axe_Head', leg='L', lead=True, row='KCK-12 lead leg, from left lead'),
    dict(take='KCK_14', clip='SpinSide_Trunk', kind='kick', move='SpinSide_Trunk', leg='L', pre=0.35, row='KCK-14'),
    dict(take='KCK_15', clip='SpinSide_Head', kind='kick', move='SpinSide_Head', leg='R', pre=0.35, row='KCK-15 (counter, foot at head height), from left lead'),
    dict(take='KCK_16_01', clip='SpinHook_Trunk', kind='kick', move='SpinHook_Trunk', leg='R', pre=0.35, row='KCK-16, from left lead'),
    dict(take='KCK_16_02', clip='SpinHook_Head', kind='kick', move='SpinHook_Head', leg='R', pre=0.35, row='KCK-16 head, from left lead'),
    dict(take='KCK_23_01', clip='Tornado_Trunk', kind='kick', move='Tornado_Trunk', leg='R', pre=0.45, row='KCK-23'),
    dict(take='KCK_23_02', clip='Tornado_Head', kind='kick', move='Tornado_Head', leg='R', pre=0.45, row='KCK-23 head'),
    dict(take='KCK_26_03', clip='Roundhouse_Trunk_Jump', kind='kick', move='Roundhouse_Trunk_Jump', leg='R', pre=0.35, row='KCK-26 rear leg, from left lead'),
    dict(take='KCK_26_01', clip='Roundhouse_Trunk_Jump_Lead', kind='kick', move='Roundhouse_Trunk_Jump', leg='R', lead=True, pre=0.35, row='KCK-26 lead leg'),
    dict(take='KCK_26_04', clip='Roundhouse_Head_Jump', kind='kick', move='Roundhouse_Head_Jump', leg='R', pre=0.35, row='KCK-26 rear leg head, from left lead'),
    dict(take='KCK_32_02', clip='SideKick_Trunk_Jump', kind='kick', move='SideKick_Trunk_Jump', leg='R', pre=0.35, row='KCK-32 rear leg, from left lead'),
    dict(take='KCK_32_01', clip='SideKick_Trunk_Jump_Lead', kind='kick', move='SideKick_Trunk_Jump', leg='R', lead=True, pre=0.35, row='KCK-32 lead leg'),
    dict(take='KCK_33_02', clip='Hook_Trunk_Jump', kind='kick', move='Hook_Trunk_Jump', leg='R', pre=0.35, row='KCK-33 rear leg, from left lead'),
    dict(take='KCK_33_01', clip='Hook_Trunk_Jump_Lead', kind='kick', move='Hook_Trunk_Jump', leg='R', lead=True, pre=0.35, row='KCK-33 lead leg'),
    dict(take='KCK_34_02', clip='Axe_Head_Jump', kind='kick', move='Axe_Head_Jump', leg='L', pre=0.35, row='KCK-34 rear leg'),
    dict(take='KCK_34_01', clip='Axe_Head_Jump_Lead', kind='kick', move='Axe_Head_Jump', leg='L', lead=True, pre=0.35, row='KCK-34 lead leg, from left lead'),
    dict(take='KCK_25', clip='SpinHook_Trunk_Jump', kind='kick', move='SpinHook_Trunk_Jump', leg='R', pre=0.45, row='KCK-25, from left lead'),
    # the punch: rear hand from right lead; the game passes the lead leg for a punch, so the clip is the right-lead montage
    dict(take='PNF_01_01', clip='Punch_Trunk', kind='kick', move='Punch_Trunk', leg='R', hand='L', anchor='R', row='PNF-01'),
    # other kicks (not DT_MoveData rows yet)
    dict(take='KCK_05', clip='Roundhouse_Skip', kind='oneshot', row='KCK-05'),
    dict(take='KCK_06', clip='Roundhouse_StepBackCounter', kind='oneshot', row='KCK-06 (lands forward in left lead)'),
    dict(take='KCK_22', clip='Roundhouse_Switch', kind='oneshot', row='KCK-22, from left lead'),
    dict(take='KCK_24', clip='JumpBackKick', kind='oneshot', spin=True, row='KCK-24'),
    dict(take='KCK_30', clip='Kick_MissOvershoot', kind='oneshot', row='KCK-30'),
    dict(take='KCK_31', clip='SpinKick_Miss', kind='oneshot', spin=True, turns=True, row='KCK-31, from left lead'),
    # punches and feints
    dict(take='PNF_02_01', clip='Punch_Lead', kind='oneshot', act='body', row='PNF-02'),
    dict(take='PNF_05', clip='Punch_ClinchBreak', kind='oneshot', act='body', row='PNF-05'),
    dict(take='PNF_06', clip='Feint_LeadLift', kind='oneshot', act='knee', row='PNF-06'),
    dict(take='PNF_07', clip='Feint_RearLift', kind='oneshot', act='knee', row='PNF-07'),
    dict(take='PNF_08', clip='Feint_StepIn', kind='oneshot', row='PNF-08'),
    dict(take='PNF_09', clip='Feint_HipTurn', kind='oneshot', act='body', row='PNF-09'),
    dict(take='PNF_10', clip='Feint_Switch', kind='oneshot', row='PNF-10'),
    # defence and clinch
    dict(take='DEF_01', clip='Block_Body_Lead', kind='oneshot', act='body', row='DEF-01'),
    dict(take='DEF_02', clip='Block_Body_Rear', kind='oneshot', act='body', row='DEF-02'),
    dict(take='DEF_03', clip='Block_Head_Lead', kind='oneshot', act='body', row='DEF-03'),
    dict(take='DEF_04', clip='Block_Head_Rear', kind='oneshot', act='body', row='DEF-04'),
    dict(take='DEF_05', clip='Cover_Double', kind='oneshot', act='body', row='DEF-05'),
    dict(take='DEF_06', clip='Parry', kind='oneshot', act='body', row='DEF-06'),
    dict(take='DEF_07', clip='LegCheck', kind='oneshot', act='knee', row='DEF-07'),
    dict(take='DEF_08', clip='Evade_StepBack', kind='oneshot', row='DEF-08'),
    dict(take='DEF_09', clip='Evade_Sway', kind='oneshot', act='head', row='DEF-09'),
    dict(take='DEF_11', clip='Evade_Duck', kind='oneshot', act='head', row='DEF-11'),
    dict(take='DEF_12', clip='Clinch_Enter', kind='oneshot', act='body', row='DEF-12'),
    dict(take='DEF_16', clip='TurnAway', kind='oneshot', act='head', row='DEF-16'),
    # hit reactions (from the front)
    dict(take='HIT_01', clip='Hit_Minor_Trunk', kind='oneshot', act='head', row='HIT-01'),
    dict(take='HIT_02', clip='Hit_Minor_Head', kind='oneshot', act='head', row='HIT-02'),
    dict(take='HIT_03', clip='Hit_Trunk', kind='oneshot', act='head', row='HIT-03'),
    dict(take='HIT_04', clip='Hit_Head', kind='oneshot', act='head', row='HIT-04'),
    dict(take='HIT_05', clip='Hit_Heavy_Trunk', kind='oneshot', row='HIT-05 (staggers back)'),
    dict(take='HIT_06', clip='Hit_Heavy_Head', kind='oneshot', row='HIT-06 (staggers back)'),
    dict(take='HIT_08_01', clip='Hit_Chambered', kind='oneshot', act='knee', row='HIT-08'),
    dict(take='HIT_08_02', clip='Hit_Chambered_Side', kind='oneshot', act='knee', row='HIT-08 (knocked sideways)'),
    dict(take='HIT_08_03', clip='Hit_Chambered_Back', kind='oneshot', act='knee', row='HIT-08 (knocked back)'),
    dict(take='HIT_13_01', clip='Hit_Groin', kind='oneshot', row='HIT-13'),
    # more footwork
    dict(take='FTW_22_2', clip='TurnAround_CCW', kind='oneshot', turns=True, row='FTW-22 (counter-clockwise)'),
    dict(take='FTW_28', clip='BoundaryCheck', kind='oneshot', act='head', row='FTW-28'),
    dict(take='FTW_29', clip='Walk', kind='travel_loop', facing='travel', row='FTW-29 (no guard)'),
    dict(take='FTW_31', clip='JogInPlace', kind='hold', row='FTW-31 (no guard)'),
]
# Subject 1's test session (Resources/Mocap/TestSession_2026-11-10, --subject "Subject 1"). Its kick is retimed to the
# game's phases (`game`: startup, active, recovery seconds of the DT_MoveData row it plays for).
TEST_CLIPS = [
    dict(take='testkick2', clip='Roundhouse_Trunk', kind='kick', leg='R', game=(0.20, 0.10, 0.40),
         row='Pipeline test kick: rear-leg roundhouse, high to the body (foot at chest height), from left lead (DT_MoveData Roundhouse_Trunk)'),
]
SUBJECT_CLIPS = {'Subject 2': CLIPS, 'Subject 1': TEST_CLIPS}


KICK_DOWN_MM = 60      # a kicking foot this close to its standing height is down (kick_window)
KICK_SETTLE_S = 0.25   # at most this long of the landed stance after it, before the guard blends in
KICK_TRAVEL_MM = 150   # a kick whose support foot moves more than this steps or jumps (see the kick branch)


def montage_names(spec):
    """The DT_MoveData montages a technique clip plays as: {'': clip's, '_Mirror': its mirror's}. A montage is named for
    the leg that throws it (AM_<Move>_<Leg>, the row's <Leg>LegMontage), or AM_<Move>_Lead_<Leg> for a lead-leg capture
    (<Leg>LegLeadMontage). A punch is named for the stance's lead leg, which the game passes for it."""
    if not spec.get('move'):
        return None
    leg = {'L': 'Left', 'R': 'Right'}
    a = spec['leg']
    b = 'L' if a == 'R' else 'R'
    lead = '_Lead' if spec.get('lead') else ''
    return {'': f"AM_{spec['move']}{lead}_{leg[a]}", '_Mirror': f"AM_{spec['move']}{lead}_{leg[b]}"}


def lowpass(x, hz):
    b, a = butter(2, hz / (RATE / 2))
    return filtfilt(b, a, x, axis=0)


def smoothstep(x):
    x = np.clip(x, 0, 1)
    return x * x * (3 - 2 * x)


def tpose_runs(take):
    lw, rw = take.wrists()
    sh = (take.m('LSHO') + take.m('RSHO')) / 2
    span = np.linalg.norm((lw - rw)[:, :2], axis=1)
    armz = (lw[:, 2] + rw[:, 2]) / 2 - sh[:, 2]
    speed = np.linalg.norm(np.gradient(take.P[:, :, :3], axis=0), axis=2).mean(1) * RATE
    ok = (span > 1300) & (np.abs(armz) < 150) & (speed < 120)
    idx = np.flatnonzero(ok)
    if not len(idx):
        return []
    runs = np.split(idx, np.flatnonzero(np.diff(idx) > 1) + 1)
    return [(int(r[0]), int(r[-1])) for r in runs if len(r) >= 36]


def bone_lengths(take):
    out = {}
    for l in take.labels:
        if l.startswith('*'):
            continue
        for m in anatomical(l):
            if m in take.idx and l < m:
                out[(l, m)] = float(np.median(np.linalg.norm(take.m(l) - take.m(m), axis=1)))
    return out


class Calibration:
    """A take's opening T-pose: facing, head-marker bias, hip centre."""

    def __init__(self, take, run):
        a, b = run
        mid = slice(max(a, (a + b) // 2 - 60), min(b, (a + b) // 2 + 60))
        self.take = take
        self.frame = (a + b) // 2
        self.fwd = float(np.median(angle(take.body_fwd()[mid])))
        self.head_bias = float(np.median(np.unwrap(angle(take.head_fwd()[mid]))) - self.fwd)
        hip = take.pelvis()[mid].mean(0)
        self.origin = np.array([hip[0], hip[1], 0.0])


def active_section(take, runs):
    """Frames after the opening T-pose (and the walk out of it) and before any closing T-pose."""
    n = len(take.P)
    first = runs[0][1] + int(0.8 * RATE) if runs and runs[0][0] < RATE else int(0.3 * RATE)
    closing = [r for r in runs if r[0] > n - 4 * RATE and r[0] > first]
    last = closing[0][0] - int(0.8 * RATE) if closing else n - int(0.3 * RATE)
    return first, last


def fight_heading(take, cal):
    return np.unwrap(angle(take.head_fwd())) - cal.head_bias


def activity(take, kind='feet'):
    """mm/s: how fast the feet move over the floor (or the head / arms move about the pelvis)."""
    pel = take.pelvis()
    if kind == 'head':
        h = (take.m('LFHD') + take.m('RFHD') + take.m('LBHD') + take.m('RBHD')) / 4 - pel
        v = np.linalg.norm(np.gradient(lowpass(h, 4), axis=0), axis=1)
    else:
        v = 0
        for s in 'LR':
            for k in ('ANK', 'TOE'):
                x = lowpass(take.m(s + k)[:, :2], 4)
                v = np.maximum(v, np.linalg.norm(np.gradient(x, axis=0), axis=1))
        if kind == 'body':
            lw, rw = take.wrists()
            for w in (lw, rw):
                x = lowpass(w - pel, 4)
                v = np.maximum(v, 0.6 * np.linalg.norm(np.gradient(x, axis=0), axis=1))
    return v * RATE


def knee_section(take, lo, hi, lift=150):
    """The longest stretch with a knee held over `lift` mm above its usual height (a chamber)."""
    k = np.maximum(take.m('LKNE')[:, 2] - np.percentile(take.m('LKNE')[lo:hi, 2], 20),
                   take.m('RKNE')[:, 2] - np.percentile(take.m('RKNE')[lo:hi, 2], 20))
    on = lowpass(k, 3) > lift
    on[:lo] = on[hi:] = False
    idx = np.flatnonzero(on)
    run = max(np.split(idx, np.flatnonzero(np.diff(idx) > int(0.3 * RATE)) + 1), key=len)
    side = 'L' if (take.m('LKNE')[run, 2] - take.m('RKNE')[run, 2]).mean() > 0 else 'R'
    return int(run[0]), int(run[-1]), side


def event_window(take, lo, hi, kind='feet', thr=400, pre=0.5, post=0.8):
    if kind == 'knee':
        a0, b0, _ = knee_section(take, lo, hi)
        # from the start of the lift (knee rising) to the foot back down
        return max(lo, a0 - int(0.8 * RATE)), min(hi, b0 + int(0.9 * RATE)), a0, b0
    a = activity(take, kind)
    base = np.median(a[lo:hi])
    on = a > base + thr
    on[:lo] = False
    on[hi:] = False
    idx = np.flatnonzero(on)
    if not len(idx):
        raise RuntimeError('no event found')
    runs = np.split(idx, np.flatnonzero(np.diff(idx) > int(0.4 * RATE)) + 1)
    run = max(runs, key=lambda r: a[r[0]:r[-1] + 1].sum())
    a0, b0 = int(run[0]), int(run[-1])
    s, e = max(lo, a0 - int(pre * RATE)), min(hi, b0 + int(post * RATE))
    return s, e, a0, b0


def body_frame_features(take, P):
    """Marker positions (mm) and velocities about the pelvis, in the body's own heading frame."""
    pel = (P[:, take.idx['LASI'], :3] + P[:, take.idx['RASI'], :3] + P[:, take.idx['LPSI'], :3] + P[:, take.idx['RPSI'], :3]) / 4
    cols = [i for l, i in take.idx.items() if not l.startswith('*')]
    yaw = np.unwrap(angle(take.body_fwd()))
    rel = P[:, cols, :3] - pel[:, None, :] * np.array([1, 1, 0])
    c, s = np.cos(-yaw)[:, None], np.sin(-yaw)[:, None]
    x, y = rel[..., 0].copy(), rel[..., 1].copy()
    rel[..., 0], rel[..., 1] = c * x - s * y, s * x + c * y
    vel = np.gradient(rel, axis=0)
    return rel, vel, pel, yaw


def choose_travel_loop(take, P, lo, hi, seconds=(1.2, 4.0)):
    rel, vel, pel, yaw = body_frame_features(take, P)
    lmin, lmax = int(seconds[0] * RATE), int(seconds[1] * RATE)
    best = None
    for s in range(lo + SEAM, hi - lmin, 2):
        for e in range(s + lmin, min(hi, s + lmax) + 1, 2):
            dp = np.sqrt(((rel[s] - rel[e]) ** 2).sum(-1)).mean()
            dv = np.sqrt(((vel[s] - vel[e]) ** 2).sum(-1)).mean() * 10
            cost = dp + dv - 3.0 * (e - s) / RATE
            if best is None or cost < best[0]:
                best = (cost, s, e, dp, dv)
    return best


def treadmill(take, P, root_xy, yaw, about):
    """Take the root's travel and turn out: frame i moved by -(root_xy[i]) and turned by -yaw[i] about `about`."""
    Q = P.copy()
    for i in range(len(P)):
        Q[i, :, :2] -= root_xy[i]
        Q[i, :, :3] = rotz(Q[i, :, :3], -yaw[i], about)
    return Q


def curves(root_xy, yaw, fwd_ang, s, e):
    f = np.array([np.cos(fwd_ang), np.sin(fwd_ang)])
    r = np.array([f[1], -f[0]])
    d = root_xy[s:e + 1] - root_xy[s]
    return dict(forward_cm=(d @ f / 10).round(2).tolist(), right_cm=(d @ r / 10).round(2).tolist(),
                yaw_deg=np.degrees(yaw[s:e + 1] - yaw[s]).round(2).tolist())


def lead_foot(take, s, e, fwd_ang):
    f = np.array([np.cos(fwd_ang), np.sin(fwd_ang)])
    d = ((take.m('RANK')[:, :2] - take.m('LANK')[:, :2]) @ f)
    k = int(0.15 * RATE)
    return round(float(d[s:s + k].mean()), 1), round(float(d[e - k:e].mean()), 1)


def move_timing(row):
    """(startup, active, recovery) seconds of a DT_MoveData row, from the reviewed CSV."""
    import csv
    with open(ROOT / 'Data/Combat/DT_MoveData.csv', encoding='utf-8') as f:
        for r in csv.DictReader(f):
            if r['---'] == row:
                return float(r['StartupSeconds']), float(r['ActiveSeconds']), float(r['RecoverySeconds'])
    raise KeyError(row)


def kick_window(take, lo, hi, leg, game, hand=None, pre=0.15, fwd=None):
    """A kick retimed to the game's phases: (source frames before the lift, at the impact, at the end) and the
    source frame (float) for each 120 Hz frame of the game's startup + active + recovery, so the foot's highest point
    (the impact) falls in the middle of the active phase. The clip ends with the kicking foot back down (within
    KICK_DOWN_MM of where it stands) and, where the game's time after the impact is longer than the capture's landing,
    up to KICK_SETTLE_S on into the landed stance, so the recovery plays near its captured speed. It used to end in the
    rechamber, stretched over the whole recovery: the foot still 30-120 cm up and the leg turned over (the kneecap to
    the floor, the shin level, which reads as a knee bent backwards), left for the guard blend to bring down.
    With `hand` (a punch) the same on the wrist's reach forward of the pelvis: from the hand starting out, the full
    extension at the impact, to the hand back at the guard. `pre` is the lead-in before the lift (longer for jumps and
    spins, whose wind-up starts before the kicking foot leaves the floor)."""
    pel = lowpass(take.pelvis(), 6)
    if hand:
        lw, rw = take.wrists()
        w = lowpass(lw if hand == 'L' else rw, 6)
        f = np.array([np.cos(fwd), np.sin(fwd)])
        z = (w - pel)[:, :2] @ f
        base = float(np.percentile(z[lo:hi], 30))
        peak = lo + int(np.argmax(z[lo:hi]))
        lift = peak
        while lift > lo and z[lift] > base + 40:
            lift -= 1
        a0 = max(lo, lift - int(pre * RATE))
        back = np.arange(peak + int(0.05 * RATE), min(hi, peak + int(0.8 * RATE)))
        home = back[z[back] < base + 0.25 * (z[peak] - base)]
        e0 = int(home[0]) if len(home) else peak + int(0.25 * RATE)
        st, ac, rc = game
        t_imp, total = st + ac / 2, st + ac + rc
        m = int(round(total * RATE)) + 1
        src = PchipInterpolator([0, t_imp, total], [a0, peak, e0])(np.arange(m) / RATE)
        return a0, peak, e0, src, len(src)
    ank = lowpass(take.m(leg + 'ANK'), 6)
    z = ank[:, 2]
    floor = float(np.median(z[lo:hi]))
    peak = lo + int(np.argmax(z[lo:hi]))
    lift = peak
    while lift > lo and z[lift] > floor + 40:
        lift -= 1
    a0 = max(lo, lift - int(pre * RATE))
    reach = np.linalg.norm((ank - pel)[:, :2], axis=1)
    knee = lowpass(take.m(leg + 'KNE')[:, 2], 6)
    after = np.arange(peak + int(0.1 * RATE), min(hi, peak + int(0.8 * RATE)))
    after = after[knee[after] > np.percentile(knee[lo:hi], 20) + 350]
    e0 = int(after[np.argmin(reach[after])]) if len(after) else peak + int(0.4 * RATE)
    st, ac, rc = game
    t_imp, total = st + ac / 2, st + ac + rc
    m = int(round(total * RATE)) + 1
    t = np.arange(m) / RATE
    # the kick through the end of its active phase is timed as it always was (to the rechamber over the whole
    # recovery), so its reach and contacts don't change; only the recovery after it runs on to the landing
    src = PchipInterpolator([0, t_imp, total], [a0, peak, e0])(t)
    rechamber = e0
    down = np.arange(peak, hi)
    down = down[z[down] < floor + KICK_DOWN_MM]
    if len(down):
        land = int(down[0]) + int(0.05 * RATE)
        e0 = min(hi - 1, max(land, min(peak + int(round((total - t_imp) * RATE)), land + int(KICK_SETTLE_S * RATE))))
        j = int(round((st + ac) * RATE))
        if e0 > src[j] and j < m - 1:
            v0 = (src[j + 1] - src[j - 1]) / 2 * RATE
            tail = CubicHermiteSpline([t[j], total], [src[j], e0], [v0, (e0 - src[j]) / (total - t[j])])(t[j:])
            src[j:] = np.maximum.accumulate(np.maximum(tail, src[j]))
    return a0, peak, e0, src, int(np.searchsorted(src, rechamber, side='right'))


def resample(P, src):
    """P sampled at the (float) source frames: positions linear, a gap where either neighbour is one."""
    i0 = np.clip(np.floor(src).astype(int), 0, len(P) - 2)
    w = (src - i0)[:, None, None]
    Q = P[i0] * (1 - w) + P[i0 + 1] * w
    Q[..., 3] = np.minimum(P[i0, :, 3], P[i0 + 1, :, 3])
    return Q


def main():
    global P_
    ap = argparse.ArgumentParser()
    ap.add_argument('--session', default=str(ROOT / 'Resources/Mocap/Session_2026-11-23'))
    ap.add_argument('--subject', default='Subject 2', choices=sorted(SUBJECT_CLIPS), help='the performer (its clip table)')
    ap.add_argument('clips', nargs='*')
    a = ap.parse_args()
    P_ = a.subject + '_'
    session = Path(a.session)
    lab, out = session / 'Labelled', session / 'Prepared'
    out.mkdir(exist_ok=True)
    rp = out / 'prepared_takes.json'
    report = json.loads(rp.read_text(encoding='utf-8')) if rp.exists() else {'clips': {}}
    report['source'] = str(lab)

    # calibrations: every take with an opening T-pose
    cals, lengths, takes = {}, {}, {}

    def load(name):
        if name not in takes:
            takes[name] = Take(lab / f'{P_}{name}.c3d')
        return takes[name]

    todo = [c for c in SUBJECT_CLIPS[a.subject] if not a.clips or c['clip'] in a.clips]
    for spec in todo:
        t = load(spec['take'])
        runs = tpose_runs(t)
        if runs and runs[0][0] < RATE:
            cals[spec['take']] = Calibration(t, runs[0])
    for spec in todo:
        if spec['take'] in cals:
            continue
        # borrow: the T-pose take whose bone distances fit this one best
        mine = bone_lengths(load(spec['take']))
        pool = {}
        for p in sorted(lab.glob(f'{P_}*.c3d')):
            name = p.stem[len(P_):]
            if name == spec['take']:
                continue
            tk = load(name)
            r = tpose_runs(tk)
            if not (r and r[0][0] < RATE):
                continue
            other = lengths.setdefault(name, bone_lengths(tk))
            pool[name] = (np.median([abs(mine[k] - other[k]) for k in mine if k in other]), r[0])
        name = min(pool, key=lambda k: pool[k][0])
        cals[spec['take']] = Calibration(load(name), pool[name][1])
        print(spec['take'], 'borrows the T-pose of', name, f'(bone distances {pool[name][0]:.1f} mm apart)', flush=True)

    for spec in todo:
        take = load(spec['take'])
        cal = cals[spec['take']]
        runs = tpose_runs(take)
        lo, hi = active_section(take, runs)
        head = fight_heading(take, cal)
        kind = spec['kind']
        info = dict(take=P_ + spec['take'], kind=kind, shot_list_row=spec.get('row'), active_frames=[lo, hi],
                    calibration=dict(file=f"Labelled/{cal.take.path.name}", frame=cal.frame,
                                     forward_deg=round(np.degrees(cal.fwd), 1)))
        P = take.P.copy()
        n = len(P)
        root_xy = np.zeros((n, 2))
        yaw = np.zeros(n)
        if kind in ('loop', 'hold', 'change'):
            if kind == 'hold':
                # the stillest part of the section
                act = lowpass(activity(take, 'body'), 1)
                w = int(3 * RATE)
                c = np.convolve(act, np.ones(w) / w, mode='same')
                mid = lo + w // 2 + int(np.argmin(c[lo + w // 2:hi - w // 2]))
                sec = (mid - int(2.5 * RATE), mid + int(2.5 * RATE))
                sec = (max(lo, sec[0]), min(hi, sec[1]))
            else:
                g0, g1, _ = guard_section(take)
                sec = (max(lo, g0), min(hi, g1))
            fight = float(np.median(head[sec[0]:sec[1]]))
            turn = cal.fwd - fight
            centre = take.pelvis()[sec[0]:sec[1]].mean(0)
            P[:, :, :3] = rotz(P[:, :, :3], turn, centre)
            P[:, :, 0] += cal.origin[0] - centre[0]
            P[:, :, 1] += cal.origin[1] - centre[1]
            take.P = P
            if kind == 'change':
                s, e, a0, b0 = change_window(take, sec[0], sec[1])
                info.update(change_frames=[a0, b0])
            else:
                old = pg.LOOP_SECONDS
                if kind == 'hold':
                    pg.LOOP_SECONDS = (2.0, 4.5)
                cost, s, e, dp, dv, drift = choose_loop(take, P, sec[0], sec[1])
                pg.LOOP_SECONDS = old
                P = make_loop(take, P, s, e)
                take.P = P
                info.update(seam_pose_mm=round(dp, 1), seam_velocity=round(dv, 1), drift_removed=round(drift, 1))
        elif kind == 'travel_loop':
            if spec.get('section') == 'knee':
                k0, k1, side = knee_section(take, lo, hi)
                lo, hi = k0 + int(0.4 * RATE), k1 - int(0.4 * RATE)
                info.update(chambered_frames=[k0, k1], chambered_knee=side)
            # the steady part of the travel: where the pelvis moves at over 40% of its typical travel speed
            v = np.linalg.norm(np.gradient(lowpass(take.pelvis()[:, :2], 0.5), axis=0), axis=1) * RATE
            on = v > 0.3 * np.percentile(v[lo:hi], 90)
            on[:lo] = on[hi:] = False
            idx = np.flatnonzero(on)
            rr = np.split(idx, np.flatnonzero(np.diff(idx) > 1) + 1)
            run = max(rr, key=len)
            tlo, thi = int(run[0]) + int(0.4 * RATE), int(run[-1]) - int(0.4 * RATE)
            cost, s, e, dp, dv = choose_travel_loop(take, P, tlo, thi)
            if spec.get('facing') == 'travel':
                # no guard (a plain walk): face the way the walk goes; the head-marker heading only fits fight stance
                d = take.pelvis()[e, :2] - take.pelvis()[s, :2]
                fight = float(np.arctan2(d[1], d[0]))
            else:
                fight = float(np.median(head[s:s + int(0.3 * RATE)]))
            turn = cal.fwd - fight
            centre = take.pelvis()[s].copy()
            P[:, :, :3] = rotz(P[:, :, :3], turn, centre)
            P[:, :, 0] += cal.origin[0] - centre[0]
            P[:, :, 1] += cal.origin[1] - centre[1]
            take.P = P
            pel = take.pelvis()
            byaw = np.unwrap(angle(take.pelvis_fwd()))
            d_pos = pel[e, :2] - pel[s, :2]
            d_yaw = byaw[e] - byaw[s]
            al = np.clip((np.arange(n) - s) / (e - s), 0, 1)
            # make_loop takes out exactly this straight, even travel and turn (and blends the seam)
            P = make_loop(take, P, s, e)
            take.P = P
            # the travel comes in steps: the root also follows the pelvis's step rhythm about the even travel, so the
            # pelvis stays over the root and the feet stay planted (the rhythm closes over the loop)
            res = lowpass(take.pelvis()[:, :2], 1.5) - take.pelvis()[s, :2]
            res -= np.outer(np.clip((np.arange(n) - s) / (e - s), 0, 1), res[e] - res[s]) + res[s]
            res[:s] = 0
            res[e:] = 0
            for i in range(n):
                take.P[i, :, :2] -= res[i]
            P = take.P
            c, sn = np.cos(al * d_yaw), np.sin(al * d_yaw)
            world_res = np.stack([c * res[:, 0] - sn * res[:, 1], sn * res[:, 0] + c * res[:, 1]], 1)
            root_xy = al[:, None] * d_pos + world_res
            yaw = al * d_yaw
            info.update(travel_frames=[tlo, thi], seam_pose_mm=round(dp, 1), seam_velocity=round(dv, 1),
                        speed_cm_s=round(float(np.linalg.norm(d_pos) / 10 / ((e - s) / RATE)), 1),
                        turn_deg_s=round(float(np.degrees(d_yaw) / ((e - s) / RATE)), 1))
        elif kind == 'kick':
            if 'game' not in spec:
                spec['game'] = move_timing(spec['move'])
            # the fight heading before the technique (for a punch's reach)
            h_pre = float(np.median(head[lo:lo + int(0.3 * RATE)]))
            a0, peak, e0, src, n_old = kick_window(take, lo, hi, spec['leg'], spec['game'], hand=spec.get('hand'),
                                            pre=spec.get('pre', 0.15), fwd=h_pre)
            k = int(0.3 * RATE)
            h0 = float(np.median(head[max(lo, a0 - k):a0 + 1]))
            centre = take.pelvis()[a0].copy()
            P[:, :, :3] = rotz(P[:, :, :3], cal.fwd - h0, centre)
            P[:, :, 0] += cal.origin[0] - centre[0]
            P[:, :, 1] += cal.origin[1] - centre[1]
            # the retimed kick written over the take from the lift on (the clip's frame range is just that)
            W = resample(P, src)
            # The game keeps the fighter where the simulation puts it through a technique, so the support foot's slide
            # into the kick is taken out (the foot stays planted; the hips still drive forward over it).
            sup = spec.get('anchor') or ('L' if spec['leg'] == 'R' else 'R')
            foot = sum(W[:, take.idx[sup + k], :2] for k in ('TOE', 'MT5')) / 2   # the ball: the foot pivots on it
            slide = foot - foot[0]
            # judged up to the rechamber: the step down after it is the landing, not travel
            travels = float(np.linalg.norm(slide[:n_old], axis=1).max()) > KICK_TRAVEL_MM
            if travels:
                # a kick that steps or jumps (tornado, skip, jump kicks): pinning the support foot would drag the body
                # back against its own steps, so the hips' travel is taken out instead (low-passed, as the oneshots'
                # root) and kept as root curves; the feet step and land as captured
                pw = (W[:, take.idx['LASI'], :2] + W[:, take.idx['RASI'], :2] + W[:, take.idx['LPSI'], :2] + W[:, take.idx['RPSI'], :2]) / 4
                travel = lowpass(pw, 1.5) - lowpass(pw, 1.5)[0]
                W[:, :, :2] -= travel[:, None, :]
                root_xy[a0:a0 + len(W)] = travel
                root_xy[a0 + len(W):] = travel[-1]
            else:
                W[:, :, :2] -= slide[:, None, :]
            P[a0:a0 + len(W)] = W
            take.P = P
            s, e = a0, a0 + len(W) - 1
            st, ac, rc = spec['game']
            info.update(source_frames=dict(before_lift=a0, impact=peak, landed=e0),
                        source_seconds=round((e0 - a0) / RATE, 3), game_seconds=[st, ac, rc],
                        impact_seconds=round(st + ac / 2, 3), leg=spec['leg'],
                        support_slide_removed_mm=None if travels else round(float(np.linalg.norm(slide[-1])), 1),
                        travels=travels,
                        foot_height_mm=round(float(take.m(spec['leg'] + 'ANK')[a0:e + 1, 2].max()), 1),
                        move=spec.get('move'), lead_capture=bool(spec.get('lead')), hand=spec.get('hand'),
                        montages=montage_names(spec))
        else:   # oneshot
            s, e, a0, b0 = event_window(take, lo, hi, spec.get('act', 'feet'))
            k = int(0.3 * RATE)
            h0 = float(np.median(head[max(lo, a0 - k):a0]))
            h1 = float(np.median(head[b0:min(hi, b0 + k)]))
            turn = cal.fwd - h0
            centre = take.pelvis()[s].copy()
            P[:, :, :3] = rotz(P[:, :, :3], turn, centre)
            P[:, :, 0] += cal.origin[0] - centre[0]
            P[:, :, 1] += cal.origin[1] - centre[1]
            take.P = P
            pel = lowpass(take.pelvis()[:, :2], 1.5)
            root_xy = pel - pel[s]
            root_xy[:s] = 0
            root_xy[e:] = root_xy[e]
            turned = h1 - h0
            if spec.get('spin'):
                # a spin comes back round towards the opponent: only what is left past whole turns is a turn
                turned = (turned + np.pi) % (2 * np.pi) - np.pi
            yaw = turned * smoothstep((np.arange(n) - a0) / max(b0 - a0, 1))
            about = np.array([cal.origin[0], cal.origin[1], 0.0])
            # the turn is about the root, which sits at the calibration hip centre once its travel is out
            P = treadmill(take, P, root_xy, yaw, about)
            take.P = P
            info.update(event_frames=[a0, b0], turn_deg=round(float(np.degrees(h1 - h0)), 1))
            if spec.get('act') == 'knee':
                info['chambered_knee'] = knee_section(take, lo, hi)[2]
        if (e - s) % 2:
            e -= 1
        info.update(frames=[int(s), int(e)], seconds=round((e - s) / RATE, 3))
        if not spec.get('turns'):
            yaw = np.zeros(n)     # taken out of the pose above; the fighter keeps facing the opponent
        c = curves(root_xy, yaw, cal.fwd, s, e)
        if any(abs(v) > 0.5 for v in c['forward_cm'] + c['right_cm']) or any(abs(v) > 1 for v in c['yaw_deg']):
            info['root'] = c
            info['root_end'] = dict(forward_cm=c['forward_cm'][-1], right_cm=c['right_cm'][-1], yaw_deg=c['yaw_deg'][-1])
        info['right_ankle_ahead_mm_start_end'] = lead_foot(take, s, e, cal.fwd)
        pel = take.pelvis()[s:e]
        info['pelvis_from_origin_max_mm'] = round(float(np.linalg.norm(pel[:, :2] - cal.origin[:2], axis=1).max()), 1)
        src = lab / f"{P_}{spec['take']}.c3d"
        write_points(str(src), str(out / f"{spec['clip']}.c3d"), take.P)
        write_points(str(src), str(out / f"{spec['clip']}_Mirror.c3d"), mirror(take, take.P, cal.origin, cal.fwd))
        # the calibration, and its mirror for the _Mirror clip
        cname = f"Calibration_{cal.take.path.stem[len(P_):]}"
        if not (out / f'{cname}.c3d').exists():
            ct = Take(cal.take.path)    # untouched (the cached take may have been turned for a clip)
            write_points(str(ct.path), str(out / f'{cname}.c3d'), ct.P)
            write_points(str(ct.path), str(out / f'{cname}_Mirror.c3d'), mirror(ct, ct.P, cal.origin, cal.fwd))
        info['calibration'].update(prepared=f'{cname}.c3d')
        report['clips'][spec['clip']] = info
        brief = {k: v for k, v in info.items() if k not in ('root',)}
        print(spec['clip'], json.dumps(brief, default=float), flush=True)
    rp.write_text(json.dumps(report, indent=1, default=float), encoding='utf-8')


if __name__ == '__main__':
    main()
