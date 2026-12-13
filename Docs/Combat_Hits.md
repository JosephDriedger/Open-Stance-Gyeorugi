# Hit registration

Code: `Source/OpenStance/{Public,Private}/Combat/OpenStanceHit` (GDD 6.4, 8.3, 8.10, 11.3). Tests: `OpenStance.Hit.*`.
The tests throw real techniques through the combat state machine and trace a tip against a defender, with no actors.

## What is traced

Each frame the attacker's limb sweep (`FOpenStanceLimbTrace`, foot guard or glove) is tested against the defender's
zones, but only when `FOpenStanceCombatMachine::CanScore` is true: a real technique's Attack Active phase with play
live. Startup, recovery, fakes, stopped play and a finished match are never traced.

Zones are vertical cylinders sized from the defender's height (so every body type uses the same layout):

| Zone | Height | Radius |
| --- | --- | --- |
| Head | 82% to 100% | 7% |
| Trunk | belt line (55%) to 82% | 11% |
| Below belt | floor to the belt line | 10% |

A sweep is sampled 16 times, so a fast foot cannot skip a zone between frames. The height of a sample picks the zone; the
limb's own radius and the alignment tolerance widen it sideways.

## What registers

| Contact | Result |
| --- | --- |
| Kick on the trunk at or above the impact threshold (30) | Score: body kick 2, spinning 4 |
| Kick on the trunk below the threshold | `WeakImpact`: contact, no score |
| Kick on the head | Score: 3, spinning 6; valid contact is enough |
| Punch on the trunk | Score: 1 |
| Punch on the head | `PunchToHead`: illegal, 0 points, for the referee |
| Kick below the belt line | `KickBelowBelt`: foul, 0 points, for the referee |
| Punch below the belt line | nothing |

Impact is the row's `Impact` times the machine's stamina scale (0.8 below 25 stamina). The zone touched sets the points,
so a trunk kick that lands on the head is worth 3. Each technique registers one contact: later traces of the same
attack (matched by the machine's attack serial) are ignored; the next technique starts fresh.

## Range

The move's reach (`ReachCm` scaled by the attacker's height) bounds the contact: beyond reach plus the defender's trunk
radius plus the alignment tolerance (8 cm) nothing connects, whatever the trace does. The tolerance is the only
correction; it nudges a near miss into contact and never pulls an out-of-range attack in (GDD 1.7).

## Scoring by collision

With fighters on screen, points come from where the bodies really are, not from a predicted strike path. Each frame
before the match steps, the greybox (`UOpenStanceCombatDebugSubsystem::PushFighterPoses`) hands the match each fighter's
animated skeleton (`FOpenStanceMatchSim::SetFighterPose`, `FOpenStanceFighterPose`): the foot guards (between the foot and
ball bones), the gloves (over the knuckles), the head, the spine and clavicles, and the arms. Then:

- the strike sweeps along the animated foot guard of the throwing leg, or the glove further out toward the opponent;
- the defender's head zone is a ball on the real head (the head bone, a little up the neck line, radius 7% of the height),
  and the protector's shell sits on the real spine and clavicles, so a lean, sway or duck moves what can be hit;
- the guard blocks with the arms where the animation holds them: the upper arm from 40% of the way down, the forearm and
  the glove past the wrist to the knuckles. A defence held with LT adds its lifted leg for a leg check (thigh from
  halfway, shin, foot guard) and keeps its modelled cover too (`FOpenStanceHitRegistry::BuildGuard`: the closed guard's
  forearms from 52% to 80% of the height, where body kicks land, the high block's forearms by the face): the captured
  defence clips (the shot list's double-arm cover for LT, held where it passes the chin rather than over the head, a one-arm head block for LT + RS Up) do not cover all of
  it;
- the row's reach no longer gates a posed strike: only touching decides.

A fighter with no skeleton showing (unit tests, a headless match) falls back to `SyntheticTip` and the zones on the root.
The pose is the last evaluated one, so the sweep runs at most one frame behind the picture.

## Knockdowns: falls and get-ups

A knocked-down fighter falls by physics: its ragdoll (`/Game/Characters/Fighters/Ragdoll/PHYS_<mesh>`, built per match
body by `Tools/Unreal/build_ragdolls.py`: 15 capsules, knees and elbows hinged one way) is pushed by the hit away from the
attacker, at the head for a head kick or the chest for a body kick; a failed landing only lets go. It lands on the mat
wherever the hit sends it. Once the get-up has just time to finish as the match stands the fighter up, the landed pose
blends into the get-up for how the body lies (back, front, left or right side: `AS_GetUp_*`, hand-keyed by
`Tools/Blender/build_getups.py` until FAL-11 to FAL-13 are captured), placed on the body; the fighter turns back to the
opponent as it rises and stands where it fell. `os.PlayShowcase falls` shows a knockdown on each fighter.

While a fighter is down, nothing from before the fall carries on: the guard's tuck and arm layer, the kick and punch
reach and the technique a stop cut short are switched off. No ankle goes below 6 cm over the mat in any clip
(`UOpenStanceFighterAnimInstance::FootFloorCm`, two-bone IK on the leg): the keyed get-up from the back took the right
ankle 12 cm under it as the body rocked back.

The kick that scores a knockdown (or any technique a stop in play cuts short while its fighter is unhurt) plays on to
the end of its clip, with the reach and guard arms it had, before the guard comes back: cut, the guard blended the
kicking leg down from head height in a fifth of a second. The captured spinning and tornado kicks still end with the
kicking foot 50 to 100 cm up, and the blend into the guard lands it.

## Head-kick height (Flexibility)

A head kick goes to the defender's real head, never lower: `FOpenStanceHitRegistry::HeadKickHeightCm` puts its peak at
the middle of the defender's head zone (91% of the defender's height) plus an overshoot from the attacker's Flexibility
(GDD 5.4, head-kick height tolerance): 0 at the attribute floor (40), up to `HeadKickOvershootMaxCm` (15 cm) at the
highest rating (108), about 7 cm at the Equal Terms 70. A short fighter kicking a tall one still reaches the head; a
flexible one goes over it. The match sim keeps it per fighter (`FOpenStanceFighterSim::HeadKickHeightCm`, from
`FlexibilityAttribute`, held at 70 under Equal Terms) and aims the head kick's trace there. The fighter's leg is bent to the
same height: `UOpenStanceFighterAnimInstance::SetKickReach` moves the captured head kick's foot by two-bone IK from its
captured height at the impact to this one, easing in 0.3 s before the impact and out 0.35 s after, lifting the hips by a
third of a raise (at most 8 cm) with the support foot kept planted.

## Body-kick height

A body kick goes to the defender's protector, whatever the two fighters' heights: `FOpenStanceHitRegistry::TrunkKickHeightCm`
puts its peak at `TrunkKickAimFraction` (72%) of the defender's height, and `SetKickReach` bends the leg to it the same
way, up for a taller opponent and down for a shorter one. A capture kicks at the kicker's own height, which can be a short
opponent's head or a tall one's belt, and three body kicks were captured at head height (jump hook 96%, back-leg jump
roundhouse 92%, tornado 89% at the impact), so without it they scored as head kicks. Checked on every captured body kick
against opponents 15% shorter to 15% taller: the foot stays between 55% and 75% of the defender's height through the
whole active phase, above the belt line and, with the foot guard's 9 cm, below the head (82%). Test
`OpenStance.Hit.TrunkKickHeight`.

## Kick targets (sockets)

Kicks aim at, and the head scores on, two targets on the defender's animated body
(`UOpenStanceCombatDebugSubsystem::GetKickTargets`): **KickTarget_Head**, the head ball's centre, and **KickTarget_Body**,
the front of the protector. When the fighter's mesh (or its skeleton) has sockets with those names they are used, so an
artist can move a build's aim in the editor with no code change. Without them they come from the same fighter's bones:
5.5% of its height up the neck-to-head line from `head`, and the trunk radius (11% of its height) forward of `spine_04`.
Being on the bones, they follow the lean, the duck and every build's proportions, so a kick reaches each height it can.
(The match fighters share the MetaHuman plugin's `metahuman_base_skel`, which stays unmodified; sockets go on the
fighter meshes.)

The kicking leg's IK (`UOpenStanceFighterAnimInstance`, one two-bone solve per kicking leg, the clip's impact pose
sampled once per kick) brings the foot to the target in three steps around the impact: the height
(`HeadKickHeightCm`/`TrunkKickHeightCm`), the reach (toward the target when the capture falls short, up to
`KickReachMaxCm` 35 cm), and, when the target is out of the leg's reach from the hip, the hips rise by what it takes (up to
`KickReachStretchMaxCm` 16 cm, onto the ball of the support foot). The contact stop then holds the foot on the surface.

A kick's contact below the zone it is aimed at (a rising head kick brushing the protector's edge or the guard at body
height, any kick catching a leg) is held to the end of its active phase (`FOpenStanceHitRegistry`): a contact at the aim
meanwhile replaces it, otherwise it registers then, so a head kick that only reaches the body still scores the body.

## Contact stop and technique travel

A kick never goes into or through the opponent. While a kick's clip shows, `UOpenStanceFighterAnimInstance::SetKickContact`
gives the leg IK the opponent's protector (a vertical cylinder on their animated `spine_04`, from the belt line to the
head zone, radius `TrunkRadiusFraction` of their height plus half the foot guard) and head ball. A kicking foot that
would go inside stops where the line from the hip first meets them, and the knee bends to it; below the belt nothing is
stopped by the protector. The foot guard still touches the zone, so the kick scores as before. Below the belt the foot
passes beside the opponent's legs: their thighs and shins are capsules on their animated leg bones (5% and 3.5% of their
height, plus half the foot guard), and a foot that would be inside one is pushed out sideways (a kick's recovery had come
down through the opponent's thigh). Nothing below the belt scores, so this only keeps the picture right.

Cameras: the side-on and corner shots (the presets on the fighters' midpoint) go on the far side of the line from the
referee on either player's camera (`FOpenStanceCameraDirector::RefereeSideOf`, test `OpenStance.Camera.RefereeNeverInTheWay`);
player 2's split-screen replays had been filmed through the referee. `os.CameraPreset <name>` with
`os.PlayShowcase match from=chung|hong` records the showcase from any preset and either side for review.

Captured back-leg and spinning kicks carry the hips 40 to 63 cm forward. The match follows the hips while a captured
technique shows (`UOpenStanceCombatDebugSubsystem::UpdateTechniqueTravel`, `FOpenStanceMatchSim::MoveFighterWithTechnique`),
stopping 100 cm between centres (contact range 76 + `TechniqueTravelMarginCm` 24), and the mesh is held back by the
clip's step, so the hips go where the match goes and nothing slides back into the guard afterwards. Tests
`OpenStance.Greybox.TechniqueTravel`; the showcase is checked with `Tools/Mocap/check_showcase_stance.py` and by eye.

## Using it

```cpp
FOpenStanceHitContext Context;
Context.Attack = Machine.GetCurrentAttack();
Context.bCanScore = Machine.CanScore(State, Match);
Context.AttackSerial = Machine.GetAttackSerial();
Context.ImpactScale = Machine.GetImpactScale(State);
Context.Attacker = AttackerBody;  // root, height, side
Context.Defender = DefenderBody;
Context.Trace = ...;              // the foot or glove sweep this frame
Registry.Trace(Context, Contacts);
```

A `Score` contact goes to the match model (`AddPoints`) and to the defender's machine (`ApplyHit(Contact.Reaction)`); the
illegal contacts go to the penalty code. `GetLastTrace()` says whether the last trace was looked at and why not, for the
debug overlay. `SyntheticTip` places the foot or glove for greybox and placeholder animation; with a skeleton the
foot-guard and glove sockets supply the sweep instead.

The scores are independent of the menu's sample score events.

## Guard arms

While the arms show the low guard (its clip, or its layer over footwork or a kick), each elbow is tucked
(`UOpenStanceFighterAnimInstance::SetGuardTuck`), eased in and out over 0.15 s: the elbow points down from the middle of
the arm (40 cm down, 10 cm forward, 6 cm out), whatever the hand does, so a high hand's elbow comes down in front of the
ribs and a low hand's hangs by the side. A rear hand the clip holds at the side or behind the protector's front (the
captured low guard rested it on the hip) comes forward to 4 cm past the glove's touch on the shell and within 18 cm of
the middle, at the height the clip has it. The lead hand, reaching toward the opponent past the chest's side, and any
rear hand already in front stay where the clip holds them. The captured high guard held the
elbows 28 cm out to the sides with the ribs and the protector's flanks open; tucked they sit about 15 cm out, so the
posed guard's forearms also cover the body when blocking. The hand keeps the clip's wrist: it turns with the forearm
instead of bending at the wrist. Otherwise the arms are the captured guards', which match the reference footage
(`C:\Users\joeyd\Downloads\Mocap Ref Videos`, IMG_3126 about 4:45 to 6:00): hands low, around the belt and the
stomach, elbows bent and close in. The high, mixed and cross guards are not tucked: their captured elbows already sit
in front of the ribs. The captured mixed and cross guards held the cross-body forearm across the middle of the chest,
inside the protector, so `Tools/Unreal/lower_guard_arm.py` brings it down to the belly in front of the shell, in those
guards' clips and eased in or out of the guard changes into and out of them (the mocap import runs it on them). Left to
the arms' rest on the protector, the cross guard's forearm had been pushed up across the collarbones.

The arms rest on the protector (`os.ArmProtectorContact`) and never go into it: a sleeve or glove that the clip puts
inside the shell is moved out each frame, keeping 1.5 cm from the collision shape (a little inside the drawn shell at
its sides and lower front). An arm in front of the trunk moves its fist first: forward (up to 30 cm), out to its own
side (up to 28 cm) or up (up to 14 cm), a coarse 6 cm grid then a 2 cm one round its best, each fist with the elbow
swung round the shoulder-to-fist line. Scored: clear first, then the elbow low, then the fist moved least (out costs
about twice as much as forward, up three times: on a compact build the elbow only gets down beside the shell
with the fist well out). The glove is checked from the hand to the knuckles (`middle_01`), and also against the neck
with the protector's shoulder straps and the jacket collar (a capsule from `neck_01` to the head, and above the
shell's top edge its front taken as solid out to the edge's radius): the collision shape is the padded shell only, and
the captured high guard's rear fist sat on the collarbone, in the strap. The elbow may not go into the trunk, more than
5 cm behind the shoulder or 12 cm in toward the other side (an elbow found behind the back read as clear of the
shell). The upper sleeve is kept 2 cm further out at the elbow, where the loose dobok sleeve hangs, and its underside
is kept clear too: a 3 cm fold hanging 16 cm off the upper arm three quarters of the way to the elbow, down, in toward
the body and a little back. It lies at the armhole's lower rim, so it is pushed straight out from the spine past the
rim (away from the nearest surface would be further in). The glove is kept 1.3 cm more clear than its radius while the
fist is searched for. The search starts from last frame's fist (a 4 cm step round it) and runs the whole coarse grid
only when nothing there clears; the protector's collision queries only look within the sample's reach, through a
spatial index of its triangles, so the solve costs about what the plain push did. The arm's turns ease toward each
frame's solve over 0.05 s (`ArmContactEaseSeconds`) and turn no faster than 150 degrees a second
(`ArmContactMaxDegreesPerSecond`): a solve that settled somewhere else for a single frame swung a heavy build's Low guard
elbow 8 cm sideways in one frame. With the thick
shell and sleeve there is no room for a low elbow in front of the ribs, so the high guard's rear fist ends by the
cheek, about 14 cm off the middle and 22 cm forward of the spine, the elbow down the shell's side: the fist at the chin
could only clear with the elbow up level with the shoulder. Any overlap (`os.ArmContactOverlap`, default 0) reads as
a defect. `os.GuardTuck 0` turns off the tuck and `os.ArmContactDebug 1` logs each arm's depth, the solver's choice
and its search grid.

A hanging arm (attention, the bow, joon-bi: the hand more than 5 cm, `ArmHangBelowHemCm`, below the protector's front
hem and the elbow below the shoulder) skips the fist search and the push steps: those are made for guards, and they took
a bow's hand on the thigh for a fist in front of the trunk, threw it forward and out and bent the elbow up beside the
body (chicken wings, ~70 degrees of bend). The whole arm instead swings out sideways about the shoulder, its bend as
the clip has it, by the least that clears the shell, at most 15 degrees (`ArmHangSwingMaxDegrees`). A hanging sleeve
falls along the arm, so the elbow droop and the underside fold are not counted, nor the upper arm above three quarters
of the way down (it lies in the armhole and always reads as touching).

`UOpenStanceArmShellCheck::MeasureArmsInShell` checks the result on the meshes as drawn (editor only): it skins the
body, protector and gloves on the CPU and reports how deep the deepest sleeve or glove vertex of each arm is behind
the protector's outer surface, which part, and where. `Tools/Unreal/capture_guard_fighters.py` logs it for every shot
(`armshell <shot> L <cm> <part> (lat fwd up) R ...`).

Over a kick, the guard's layer is full while the trunk is within 12 degrees of upright and gone by 30 degrees: a
roundhouse's lean otherwise swung the guard's arm across the face. The layer's weight eases toward that at most its
full range in 0.2 s (`GuardLayerEaseSeconds`): the roundhouse's lean crosses 12 to 30 degrees in about 0.06 s, and the
lead hand travelled 50 cm in four frames.

A captured guard change only starts from a settled guard: while the arms are still blending (the last change or the
clip's blend not done), a new guard crossfades to its loop instead. Started mid-blend, the reversed low-to-high change
right after the ceremony lifted the hands 40 cm in five frames and dropped them again.

`os.PlayShowcase regress chung=<i> hong=<i> from=<side>` plays the visual regression script: both fighters, twice
(switching stance between), go to the low guard, low to mixed and back, low to high (Chung circling), high to cross
and back, a lead- and a back-leg body roundhouse each, then high to low. The back-leg landing leaves each fighter in the
opposite stance for the second pass. Add `mirror` to play the left-lead pass alone. Use `-benchmark -fps=60 -FixedSeed`
for camera and contact comparisons so clip timing and breathing repeat. The camera presets `InspectFront` and
`InspectSide` (`os.CameraPreset`) follow the fighter being viewed from close in front or beside, hiding the other one.

The held defences rise to their peak in 0.25 s (the high block in the fighter's raise time from its guard, if longer);
the match's cover is up at once, and their captured clips took about 0.7 s. (At 0.15 s the leg check's foot moved 33 cm
in a frame.) Punches, hit reactions and the ceremony keep their own arms.

`os.PlayShowcase blocks` throws every roundhouse (both legs, body and head) and a punch into each guard, then each
defence held with LT, both ways round; every contact is logged with the defender's state and held defence.

## Punch reach

A punch goes to the opponent's protector front (`UOpenStanceFighterAnimInstance::SetPunchReach`, aimed at the
opponent's `KickTarget_Body`): around the impact (the middle of the active phase, eased in over 0.2 s and out over
0.25 s) the upper body turns at the waist, at most 40 degrees, so the punch heads for it, and the punching arm (the glove
furthest out at the impact in the capture) is bent by two-bone IK to carry the glove the rest of the way, at most 25 cm.
The captured rear-hand punch ended 34 cm off the line to the opponent at belly height, so thrown from the showcase's
84 cm it never reached the protector; only the defender's guard arms ever met it. `os.ArmProtectorContact 0` turns off the arms' rest on the
protector, to compare the capture with it.
