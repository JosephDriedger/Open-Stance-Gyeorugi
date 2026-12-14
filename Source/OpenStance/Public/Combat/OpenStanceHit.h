#pragma once

#include "CoreMinimal.h"
#include "Combat/OpenStanceCombatMachine.h"
#include "Combat/OpenStanceCombatTypes.h"
#include "Menu/OpenStanceMenuTypes.h"

struct FOpenStanceProtectorProfile;

/** Where on a fighter a trace landed (GDD 8.3, 8.4). */
enum class EOpenStanceBodyZone : uint8
{
	None,
	Head,
	Trunk,
	BelowBelt
};

/**
 * Hit registration numbers. Zones are vertical cylinders sized as fractions of the fighter's height so every body type
 * gets the same layout; starting values, checked against the MetaHuman bodies when the colliders are built.
 */
struct OPENSTANCE_API FOpenStanceHitTuning
{
	/** The trunk protector needs a kick at least this strong to register (GDD 8.3). Punches need none. */
	float TrunkImpactThreshold = 30.0f;

	/** The most a trace may be nudged into contact. It never makes an out-of-range attack reach (GDD 1.7). */
	float AlignmentToleranceCm = 8.0f;

	float FootGuardRadiusCm = 9.0f;
	float GloveRadiusCm = 7.0f;

	/** Heights, as a share of the fighter's height: the belt line splits trunk from below-belt, the trunk ends where the head begins. */
	float BeltLineFraction = 0.55f;
	float HeadBottomFraction = 0.82f;

	float HeadRadiusFraction = 0.07f;

	/**
	 * Head kicks (GDD 5.4, Flexibility: head-kick height tolerance): the foot peaks at the defender's head, at the middle
	 * of the head zone, never lower, and a flexible fighter kicks over it by up to this much (cm): 0 at the attribute
	 * floor (40), the whole of it at the highest rating (108).
	 */
	float HeadKickOvershootMaxCm = 15.0f;

	/**
	 * Body kicks: where the foot peaks, as a share of the defender's height (the protector's upper middle). A captured
	 * body kick peaks at the kicker's own height, which a shorter opponent's head or a taller one's belt can be, and some
	 * (the jump hook, the back-leg jump roundhouse, the tornado) were captured at head height; the leg is bent to this
	 * instead, up or down, so the kick lands on the protector whatever the two fighters' heights. Measured on every
	 * captured body kick against opponents 15% shorter to 15% taller, the foot stays between 55% and 75% of the
	 * defender's height through the whole active phase: above the belt line, and clear of the head with the foot guard.
	 */
	float TrunkKickAimFraction = 0.72f;
	float TrunkRadiusFraction = 0.11f;
	float BelowBeltRadiusFraction = 0.10f;

	/** Points tested along each frame's sweep, so a fast foot cannot skip a zone between frames. */
	int32 SamplesPerTrace = 16;
};

/** One arm or leg segment of a fighter's guard, as a capsule in world space: a strike that meets it is blocked. */
struct OPENSTANCE_API FOpenStanceLimbCapsule
{
	FVector A = FVector::ZeroVector;
	FVector B = FVector::ZeroVector;
	float Radius = 6.0f;
};

/** What the guard's limbs are doing beyond the posture itself: Active Defense moves them (GDD 8.8). */
enum class EOpenStanceGuardCover : uint8
{
	/** Only the guard posture's arms (GDD 8.7). */
	Posture,

	/** LT alone: both forearms closed in front of the trunk, elbows at the flanks. */
	Closed,

	/** LT + RS Up: forearms in front of the face, upper arms beside the head. */
	High,

	/** LT + RS Down: the lead leg lifted in front of the trunk, the posture's arms kept. */
	LegCheck
};

/** A fighter's body for hit tests: the floor point under the centre, the height, and the guard's limbs. Centimetres, Z up. */
struct OPENSTANCE_API FOpenStanceFighterBody
{
	FVector Root = FVector::ZeroVector;
	float HeightCm = 175.0f;
	EOpenStanceSide Side = EOpenStanceSide::Chung;

	/** Toward the opponent; the guard's limbs are placed from it. */
	FVector2D Facing = FVector2D(1.0, 0.0);

	/** Arms and legs in the way of a strike. Empty while the fighter is not in guard: attacking, hit or down. */
	TArray<FOpenStanceLimbCapsule> Guard;

	/**
	 * The chest protector the trunk scores on: the fighter's build's measured shell (OpenStanceProtectorProfiles), or null
	 * for the plain trunk cylinder. A trunk point needs a glove or foot guard to touch this shell (GDD 8.3).
	 */
	const FOpenStanceProtectorProfile* Protector = nullptr;

	/** Where the protector sits (FOpenStanceHitRegistry::PlaceProtector): its torso frame in world space. */
	FVector TorsoOrigin = FVector::ZeroVector;
	FVector TorsoUp = FVector::UpVector;
	FVector TorsoLateral = FVector::RightVector;
	FVector TorsoForward = FVector::ForwardVector;

	/** HeightCm over the build's own height: the shell is measured on the build and scaled to the fighter. */
	float ProtectorScale = 1.0f;

	/**
	 * Posed from the fighter's skeleton (FOpenStanceFighterPose): the head zone is a sphere on the real head
	 * (HeadCentre) and the protector's torso frame sits on the real spine and clavicles, so a lean, a sway or a duck moves
	 * what can be hit. False: the zones stand on Root by height, as for a headless match.
	 */
	bool bPosed = false;
	FVector HeadCentre = FVector::ZeroVector;
};

/**
 * Where a fighter's body actually is this frame, read off its animated skeleton by the view that poses it (world space of
 * the match, cm, the floor at Z 0). With it the match scores by collision: the striking foot guard or glove sweeps where
 * the animation put it, into the defender's real head and protector. Without it (no skeleton: tests, headless matches)
 * the strike follows FOpenStanceHitRegistry::SyntheticTip and the zones stand on the root.
 */
struct OPENSTANCE_API FOpenStanceFighterPose
{
	bool bValid = false;
	FVector HeadCentre = FVector::ZeroVector;
	FVector TorsoOrigin = FVector::ZeroVector;
	FVector TorsoUp = FVector::UpVector;
	FVector TorsoLateral = FVector::RightVector;
	FVector TorsoForward = FVector::ForwardVector;
	/** The foot guards (instep, between the foot and ball bones) and gloves (over the knuckles). */
	FVector FootLeft = FVector::ZeroVector;
	FVector FootRight = FVector::ZeroVector;
	FVector GloveLeft = FVector::ZeroVector;
	FVector GloveRight = FVector::ZeroVector;
	/** The arms as they are (upper arm, elbow, wrist; left then right): the guard that blocks a strike. */
	FVector Shoulder[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector Elbow[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector Wrist[2] = { FVector::ZeroVector, FVector::ZeroVector };
	/** The legs as they are (hip, knee; left then right; the ankles are FootLeft and FootRight): a lifted leg checks a kick. */
	FVector Hip[2] = { FVector::ZeroVector, FVector::ZeroVector };
	FVector Knee[2] = { FVector::ZeroVector, FVector::ZeroVector };
};

/** The path a striking limb swept this frame, in world space. */
struct OPENSTANCE_API FOpenStanceLimbTrace
{
	FVector Start = FVector::ZeroVector;
	FVector End = FVector::ZeroVector;
	EOpenStanceStrikeLimb Limb = EOpenStanceStrikeLimb::FootGuard;
};

enum class EOpenStanceContactType : uint8
{
	/** A valid hit: Points says how many. */
	Score,

	/** A punch reached the head: illegal, scores nothing, a foul (GDD 8.3, 8.4). */
	PunchToHead,

	/** A kick's trace registered below the belt line: a foul (GDD 8.4). */
	KickBelowBelt,

	/** A kick touched the trunk protector below the impact threshold: contact, but no score. */
	WeakImpact,

	/** The strike met an arm or a leg of the defender's guard before the target: nothing registers (GDD 8.7, 8.8). */
	Blocked,

	/** The defender swayed out of line in time: the technique passed by (GDD 8.8). */
	Evaded
};

/** One registered contact, once per technique; the match, the referee and the debug overlay all read it. */
struct OPENSTANCE_API FOpenStanceContact
{
	EOpenStanceContactType Type = EOpenStanceContactType::Score;
	FName Move;
	EOpenStanceTechnique Technique = EOpenStanceTechnique::None;
	EOpenStanceSide Attacker = EOpenStanceSide::Chung;
	EOpenStanceSide Defender = EOpenStanceSide::Hong;
	EOpenStanceBodyZone Zone = EOpenStanceBodyZone::None;
	bool bSpinning = false;

	/** 1, 2, 3, 4 or 6 for a Score, otherwise 0. */
	int32 Points = 0;

	/** Impact after the stamina penalty. */
	float Impact = 0.0f;

	/** The technique's own impact (MoveData), kept with the contact: in a trade the attacker's technique may already be
	 *  cut by the other hit when this one is applied. 0: not known. */
	float TechniqueImpact = 0.0f;

	EOpenStanceReactionSeverity Reaction = EOpenStanceReactionSeverity::Normal;
	FVector Point = FVector::ZeroVector;
};

/** What the overlay shows about the last trace: whether it was looked at, and why it was not counted. */
struct OPENSTANCE_API FOpenStanceTraceDebug
{
	bool bEvaluated = false;
	FString Ignored;
	bool bOutOfRange = false;
	EOpenStanceBodyZone ZoneHit = EOpenStanceBodyZone::None;
	FVector Start = FVector::ZeroVector;
	FVector End = FVector::ZeroVector;
};

struct OPENSTANCE_API FOpenStanceHitContext
{
	/** The technique in flight, or null when there is none. */
	const FOpenStanceAttackRequest* Attack = nullptr;

	/** FOpenStanceCombatMachine::CanScore for the attacker: a real technique's active phase with play live. */
	bool bCanScore = false;

	/** FOpenStanceCombatMachine::GetAttackSerial. */
	int32 AttackSerial = 0;

	/** FOpenStanceCombatMachine::GetImpactScale. */
	float ImpactScale = 1.0f;

	FOpenStanceFighterBody Attacker;
	FOpenStanceFighterBody Defender;
	FOpenStanceLimbTrace Trace;
};

/**
 * PSS-style hit registration for one attacker (GDD 8.3). Each frame the attacker's limb trace is tested against the
 * defender's head, trunk and below-belt zones, but only in a real technique's active phase and only within the move's
 * reach. A technique registers one contact: further traces of the same attack are ignored. A kick aimed at the head that
 * touches below the head first keeps tracing to the end of its active phase: it registers on the head if it gets there,
 * on what it touched first otherwise (appended by the first trace after the active phase).
 */
class OPENSTANCE_API FOpenStanceHitRegistry
{
public:
	FOpenStanceHitTuning Tuning;

	/** Tests one frame's trace and appends at most one contact. Returns true if a contact was appended. */
	bool Trace(const FOpenStanceHitContext& Context, TArray<FOpenStanceContact>& OutContacts);

	/** A head kick's contact below the head is being held to the end of its active phase (registered on the next trace). */
	bool HasPending() const { return bHasPending && !bConsumed; }

	const FOpenStanceTraceDebug& GetLastTrace() const { return Debug; }

	/** Forgets the attack in progress; call when the round restarts. */
	void Reset();

	/** The cylinder of a zone on a body: bottom and top Z (world) and horizontal radius. */
	static void GetZoneBounds(const FOpenStanceFighterBody& Body, EOpenStanceBodyZone Zone, const FOpenStanceHitTuning& Tuning, float& OutBottom, float& OutTop, float& OutRadius);

	/** Where the trace first meets a zone, with Tuning's alignment tolerance and the limb's radius. */
	static EOpenStanceBodyZone FindContact(const FOpenStanceLimbTrace& Trace, const FOpenStanceFighterBody& Body, const FOpenStanceHitTuning& Tuning, FVector& OutPoint);

	/**
	 * The same, with the body's guard limbs: the first thing the sweep touches decides. An arm or leg first sets
	 * bOutBlocked (the zone returned is the one behind it); a zone first is a hit. The alignment tolerance only nudges a
	 * near miss into a zone when no guard limb lies between the strike and the target.
	 */
	static EOpenStanceBodyZone FindContact(const FOpenStanceLimbTrace& Trace, const FOpenStanceFighterBody& Body, const FOpenStanceHitTuning& Tuning, FVector& OutPoint, bool& bOutBlocked);

	/**
	 * Places a guard's arms (and a leg check's leg) on Body from its Root, Facing and HeightCm (GDD 8.7, 8.8): High has both
	 * hands beside the head, Low both forearms at the trunk's flanks, Mixed the lead hand low and the rear hand high, Cross
	 * the rear forearm across the front of the trunk. The middle stays open in every posture, so a straight kick gets
	 * through; kicks that swing in from the side meet the arm on that side. bRightLead says which side is the lead.
	 */
	static void BuildGuard(FOpenStanceFighterBody& Body, EOpenStanceGuard Guard, EOpenStanceGuardCover Cover, bool bRightLead);

	/**
	 * Places Body's chest protector (Body.Protector) on it from its Root, Facing and HeightCm: the torso frame the build
	 * shows in that guard (measured from the captured clip, right lead; mirrored for a left lead). A build without that
	 * guard measured falls back to the plain trunk cylinder (Protector cleared).
	 */
	static void PlaceProtector(FOpenStanceFighterBody& Body, EOpenStanceGuard Guard, bool bRightLead);

	/** Whether a glove or foot guard (a sphere of Radius cm at Point) touches Body's chest protector shell. */
	static bool TouchesProtector(const FOpenStanceFighterBody& Body, const FVector& Point, float Radius);

	/**
	 * The zone a glove or foot guard at Point touches, widened by Tolerance: with a protector, the protector's shell for
	 * the trunk and the head and below-belt cylinders above and below it; without one, the three cylinders by height.
	 */
	static EOpenStanceBodyZone ZoneTouched(const FOpenStanceFighterBody& Body, const FOpenStanceHitTuning& Tuning, const FVector& Point, float LimbRadius, float Tolerance);

	/**
	 * The foot or glove position of a technique that is not driven by a skeleton yet (greybox, placeholder
	 * animation): it travels along the attacker's facing out to the move's scaled reach, at the height of its target.
	 * Progress is 0 to 1 through the active phase. KickHeightCm, when 0 or more, is the kick's peak above the attacker's
	 * root for its target (HeadKickHeightCm or TrunkKickHeightCm); otherwise a share of the attacker's own height.
	 */
	static FVector SyntheticTip(const FOpenStanceFighterBody& Attacker, const FVector& FacingXY, const FOpenStanceMoveRow& Row, float Progress, const FOpenStanceHitTuning& Tuning,
		EOpenStanceLegSide Leg = EOpenStanceLegSide::Right, float KickHeightCm = -1.0f);

	/**
	 * How high above the attacker's root a head kick's foot peaks: the middle of the defender's head zone (its real head
	 * height), plus the overshoot the attacker's Flexibility allows (HeadKickOvershootMaxCm, 0 at 40 to all of it at 108).
	 * Never below the defender's head. SyntheticTip aims head kicks here, and the fighter's leg is bent to reach it.
	 */
	static float HeadKickHeightCm(const FOpenStanceFighterBody& Attacker, const FOpenStanceFighterBody& Defender, int32 Flexibility, const FOpenStanceHitTuning& Tuning);

	/**
	 * How high above the attacker's root a body kick's foot peaks: TrunkKickAimFraction of the defender's height, on the
	 * defender's protector whatever the difference in height. SyntheticTip aims body kicks here, and the fighter's leg
	 * is bent to reach it.
	 */
	static float TrunkKickHeightCm(const FOpenStanceFighterBody& Attacker, const FOpenStanceFighterBody& Defender, const FOpenStanceHitTuning& Tuning);

private:
	int32 Serial = -1;
	bool bConsumed = false;

	/**
	 * A head kick's contact below the head (the protector, or the guard at body height), held until its active phase
	 * ends: a head contact meanwhile replaces it. The rising foot brushed the protector's edge as the active phase began,
	 * so every head kick registered on the trunk a frame or two before it reached the head.
	 */
	bool bHasPending = false;
	FOpenStanceContact Pending;
	FOpenStanceTraceDebug Debug;
};
