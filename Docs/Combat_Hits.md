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
- in the plain guard posture the arms block where the animation holds them (upper arm and forearm capsules); the active
  covers (closed guard, high block, leg check) keep their modelled limbs until they are animated;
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

## Contact stop and technique travel

A kick never goes into or through the opponent. While a kick's clip shows, `UOpenStanceFighterAnimInstance::SetKickContact`
gives the leg IK the opponent's protector (a vertical cylinder on their animated `spine_04`, from the belt line to the
head zone, radius `TrunkRadiusFraction` of their height plus half the foot guard) and head ball. A kicking foot that
would go inside stops where the line from the hip first meets them, and the knee bends to it; below the belt nothing is
stopped. The foot guard still touches the zone, so the kick scores as before.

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
