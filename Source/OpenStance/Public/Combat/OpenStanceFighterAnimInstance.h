#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "OpenStanceFighterAnimInstance.generated.h"

class UAnimSequenceBase;
struct FOpenStanceProtectorProfile;

/**
 * Plays one clip at a time the greybox scrubs (guard loops, guard changes, techniques), crossfading from the pose that
 * was showing whenever the clip changes, so a new guard, a stance switch or a technique starting from a different pose
 * blends in instead of popping. No animation graph: the pose is evaluated natively.
 *
 * With the fighter's chest protector profile set, the arms then rest on the protector instead of passing through it.
 * The captured guards tuck the rear arm in against the chest, and the protector adds a few cm of foam. Where a sleeve
 * presses into the protector, the foam gives first: the protector's arm-press morph targets (ArmPress_*, from
 * Tools/Blender/add_protector_dents.py) dent it in under the arm, up to 5 cm. Whatever the foam cannot take, the arm
 * lifts off: the upper arm turns at the shoulder, and the wrist end bends at the elbow. The elbow and hand never move
 * more than ArmContactCapCm from where the clip put them, so a guard keeps its shape.
 *
 * The jacket's shoulder-fold correctives (ShoulderFold_*) fade in as each upper arm nears its guard direction, so the
 * jacket does not fold over itself at the back of the shoulder.
 */
UCLASS(Transient, NotBlueprintable)
class OPENSTANCE_API UOpenStanceFighterAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	/**
	 * Shows Clip at Time (seconds). When Clip differs from the clip showing, the pose blends from the old clip (held where
	 * it was) to the new one over BlendSeconds; 0 cuts.
	 */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Fighter")
	void ShowClip(UAnimSequenceBase* Clip, float Time, float BlendSeconds);

	/** The protector the arms rest on (OpenStanceProtectorProfiles), or null to leave the arms as the clip has them. */
	void SetProtectorProfile(const FOpenStanceProtectorProfile* Profile);

	/** SetProtectorProfile by build key (<Kind>_<Sex>, e.g. Tall_Male); an unknown key leaves the arms as the clip has them. */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Fighter")
	void SetProtectorBuild(const FString& Build);

	/**
	 * Holds the guard over a kick: while Kick shows (or blends in or out), the arms (each clavicle and everything below
	 * it, in the parent's space, so they ride the chest as the kick leans it) come from Guard at GuardTime, by
	 * GuardArmWeight. Call it every frame the kick shows, with the guard loop the fighter would otherwise show and its
	 * time, so the arms run on unbroken from the guard into the kick and back. Null Kick clears it.
	 */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Fighter")
	void ShowGuardLayer(UAnimSequenceBase* Kick, UAnimSequenceBase* Guard, float GuardTime, bool bOnlyAtEnds = false);

	/**
	 * With bOnlyAtEnds (a kick), the guard's arms hold only while the trunk is upright: fully up to GuardLayerUprightDegrees
	 * from vertical, fading to the kick's own captured arms by GuardLayerLeanDegrees. Laid over the whole kick, the guard's
	 * arms turned with the leaning trunk and crossed the face. The weight eases toward the lean's over GuardLayerEaseSeconds:
	 * a roundhouse leans through the whole fade in about 0.06 s, and the lead hand swung 50 cm in three frames.
	 */
	static constexpr float GuardLayerUprightDegrees = 12.0f;
	static constexpr float GuardLayerLeanDegrees = 30.0f;
	static constexpr float GuardLayerEaseSeconds = 0.2f;

	/**
	 * Brings a kick's foot to the height the match gives it from the defender's body (FOpenStanceHitRegistry::
	 * HeadKickHeightCm: the defender's head, plus what the kicker's Flexibility allows; TrunkKickHeightCm: the defender's
	 * protector), up or down, so a difference in height does not change what it hits. While Kick shows, the kicking leg (bLeftLeg, as the
	 * skeleton has it) is bent by two-bone IK so the foot, which in the capture peaks at its own height at ImpactTime
	 * (clip seconds), peaks at TargetHeightCm above the component instead; the change eases in over
	 * KickReachInSeconds before the impact and out over KickReachOutSeconds after it. A raise also lifts the hips by
	 * KickReachHipShare of it (at most KickReachHipMaxCm), the support foot staying where it was. Null Kick clears it.
	 * Call it every frame the kick shows.
	 */
	void SetKickReach(UAnimSequenceBase* Kick, bool bLeftLeg, float ImpactTime, float TargetHeightCm);

	/**
	 * Brings a punch to the opponent's protector: while Punch shows, the upper body turns at the waist (at most
	 * PunchTurnMaxDegrees) so the punch heads for Target, and the punching arm (the one whose glove is furthest out at
	 * ImpactTime in the capture) is bent by two-bone IK so its glove, at ImpactTime, is at Target (component space: the
	 * opponent's KickTarget_Body, the protector's front) instead of where the capture has it, by at most PunchReachMaxCm,
	 * eased in over PunchReachInSeconds and out over PunchReachOutSeconds. A height difference or a punch thrown from a
	 * little further out then still lands on the protector. Null Punch clears it. Call it every frame the punch shows.
	 */
	void SetPunchReach(UAnimSequenceBase* Punch, float ImpactTime, const FVector& Target);

	static constexpr float PunchReachMaxCm = 25.0f;
	static constexpr float PunchReachInSeconds = 0.2f;
	static constexpr float PunchReachOutSeconds = 0.25f;
	/** The most the upper body turns at the waist to aim the punch at the target (the capture's ended off the line). */
	static constexpr float PunchTurnMaxDegrees = 40.0f;

	/** Where the opponent's body is, for the kick's contact stop (SetKickContact). Component space, cm. */
	struct FKickContact
	{
		bool bValid = false;                      // a kick is showing: the stop and the aim below apply
		bool bLegs = false;                       // Leg, LegRadius, OwnLegRadius and Opponent are filled (whenever the opponent shows, kick or not)
		FVector TrunkAxis = FVector::ZeroVector;   // a point on the protector's vertical axis (the spine)
		float TrunkRadius = 0.0f;                 // protector radius plus the foot guard's
		float BeltZ = 0.0f;                       // below this the foot is not stopped (legs pass legs)
		float HeadBottomZ = 0.0f;                 // above this the head ball stops it instead of the protector
		FVector Head = FVector::ZeroVector;       // the head ball's centre (the KickTarget_Head socket)
		float HeadRadius = 0.0f;                  // head ball radius plus the foot guard's
		FVector BodyAim = FVector::ZeroVector;    // where a body kick aims: the protector's front (KickTarget_Body)
		float AimRadius = 0.0f;                   // how far from BodyAim the ankle stops (half the foot guard)
		FVector Leg[2][4];                        // each leg's thigh, calf, foot and ball bones: below the belt the foot passes beside them
		float ThighRadius = 0.0f;                 // thigh capsule radius plus half the foot guard
		float ShinRadius = 0.0f;                  // shin capsule radius plus half the foot guard
		float LegRadius[3] = {};                  // the opponent's thigh, shin and foot as the dobok trousers make them, from the bones
		float OwnLegRadius[3] = {};               // this fighter's own: two legs stay these two apart (KeepLegClear)
		FVector Opponent = FVector::ZeroVector;   // the opponent's pelvis: a leg in theirs swings back away from it
	};

	/**
	 * The kick's contact stop: while the kick set by SetKickReach shows, a kicking foot that would go inside the opponent's
	 * protector (a vertical cylinder from BeltZ to HeadBottomZ) or head ball stops where the line from the hip to it first
	 * meets them, and the leg bends to it by the same two-bone IK. A kick thrown from too close then lands on the body
	 * instead of passing through it, and never ends up behind the opponent. Call it every frame with the kick; an invalid
	 * Contact turns it off.
	 */
	void SetKickContact(const FKickContact& Contact);

	/**
	 * Tucks the elbows while the arms show the guard (1) or leaves the clip's arms (0); eased over GuardTuckSeconds. Each
	 * elbow points down from the middle of its arm (the captured high guard held them out to the sides, the ribs and the
	 * protector's flanks open), and a hand the clip holds beside or behind the protector's front (the captured low guard's
	 * rear hand on the hip) comes forward to just ahead of it. RearArm is the rear hand's side as the skeleton has it (0
	 * left, 1 right, -1 neither); the lead hand reaches toward the opponent, out past the chest's side, and keeps its place.
	 * Call it every frame.
	 */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Fighter")
	void SetGuardTuck(float Target, int32 RearArm = -1)
	{
		GuardTuckTarget = FMath::Clamp(Target, 0.0f, 1.0f);
		GuardRearArm = RearArm;
	}

	static constexpr float GuardTuckSeconds = 0.15f;
	/** Where a tucked elbow points, from the middle of the shoulder-to-hand line: down, a little forward and out (cm). */
	static constexpr float GuardTuckDownCm = 40.0f;
	static constexpr float GuardTuckForwardCm = 10.0f;
	static constexpr float GuardTuckSideCm = 6.0f;
	/** A guard hand is kept at least this far (cm) past the glove's touch on the protector's front, and at most
	 * GuardHandSideMaxCm to the side of the spine when it has to come forward. */
	static constexpr float GuardHandClearCm = 4.0f;
	static constexpr float GuardHandSideMaxCm = 18.0f;

	/**
	 * Blends from a held pose into whatever shows: LocalPose (local bone transforms, by the mesh's bone index) at first,
	 * fading to the clip over BlendSeconds. A knocked-down fighter gets up from where its ragdoll landed this way.
	 */
	void SetPoseSnapshot(const TArray<FTransform>& LocalPose, float BlendSeconds);

	static constexpr float KickReachInSeconds = 0.30f;
	static constexpr float KickReachOutSeconds = 0.35f;
	static constexpr float KickReachHipShare = 0.30f;
	static constexpr float KickReachHipMaxCm = 8.0f;

	/** How far a kick's foot is carried toward its target when the capture falls short of it (cm), and how far into the
	 * zone it aims (the contact stop then holds it on the surface). */
	static constexpr float KickReachMaxCm = 35.0f;

	/** How far the hips may rise for a target the leg cannot reach from where they are (cm): onto the support foot's ball. */
	static constexpr float KickReachStretchMaxCm = 16.0f;
	static constexpr float KickReachIntoZoneCm = 3.0f;

	/** The reach comes in over this long before the impact (s): the foot rises outside the body, then comes in. */
	static constexpr float KickReachComeInSeconds = 0.12f;

	/** How much of the guard's arm pose a kick keeps (1: the whole guard; the kick's own arm swing shows below 1). */
	static constexpr float GuardArmWeight = 1.0f;

	UAnimSequenceBase* GetShownClip() const { return Current; }

	/** Where in GetShownClip it shows (seconds). */
	float GetShownTime() const { return CurrentTime; }

	/** 0 just after a change to 1 once the new clip has fully blended in. */
	float GetBlendAlpha() const { return BlendDuration > 0.0f ? FMath::Clamp(BlendElapsed / BlendDuration, 0.0f, 1.0f) : 1.0f; }

	/** The lowest an ankle (the foot bone) may go, above the mat (component space, cm): about where it stands flat. */
	static constexpr float FootFloorCm = 6.0f;

	/** How far (cm) a sleeve or glove may sit into the protector before the arm contact moves the arm
	 * (os.ArmContactOverlap overrides it, to compare). None: an arm or glove sunk into the shell reads as a defect. */
	static constexpr float ArmContactOverlapCm = 0.0f;

	/** The most the arm contact moves an elbow or a hand (cm). */
	static constexpr float ArmContactCapCm = 35.0f;

	/** An arm hangs (attention, the bow) when its hand is this far below the protector's front hem (cm) and its elbow below
	 *  the shoulder: it then only swings out sideways off the shell, straight, at most ArmHangSwingMaxDegrees. */
	static constexpr float ArmHangBelowHemCm = 5.0f;
	static constexpr int32 ArmHangSwingMaxDegrees = 15;

	/** The arms' push off the protector eases to each frame's need over about this (seconds), so it cannot step. */
	static constexpr float ArmContactEaseSeconds = 0.05f;
	/** And turns no faster than this (degrees a second; 2.5 a frame at 60 fps, about 1.3 cm at the elbow). */
	static constexpr float ArmContactMaxDegreesPerSecond = 150.0f;

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual void NativePostEvaluateAnimation() override;

private:
	friend struct FOpenStanceFighterAnimProxy;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> Current;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> Previous;

	float CurrentTime = 0.0f;
	float PreviousTime = 0.0f;
	float BlendDuration = 0.0f;
	float BlendElapsed = 0.0f;

	/** ShowGuardLayer: the kick that keeps the guard's arms, and the guard loop and time they come from. */
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> LayerKick;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> LayerGuard;

	float LayerGuardTime = 0.0f;
	bool bLayerOnlyAtEnds = false;

	/** SetKickReach: the head kick whose foot is brought to the match's height, and how. */
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> ReachKick;

	bool bReachLeftLeg = false;
	float ReachImpactTime = 0.0f;
	float ReachTargetCm = 0.0f;
	FKickContact KickContact;

	/** SetPunchReach: the punch whose glove is brought to the protector, when, and where. */
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> ReachPunch;

	float PunchImpactTime = 0.0f;
	FVector PunchTarget = FVector::ZeroVector;
	float GuardTuckTarget = 0.0f;
	int32 GuardRearArm = -1;

	/** SetPoseSnapshot: the held pose and how far its blend has run. */
	TArray<FTransform> Snapshot;
	float SnapshotBlend = 0.0f;
	float SnapshotElapsed = 0.0f;

	const FOpenStanceProtectorProfile* Protector = nullptr;
	/** +1 or -1: which way Cross(Up, Lateral) points relative to the fighter's facing on this mesh. */
	float ForwardSign = 1.0f;

	// Life on top of the clip: blinks (the heads' Blink_l/Blink_r morph targets, Tools/Blender/add_blink_shapes.py) every
	// few seconds at random, now and then twice, and a slow breath in the chest. Each fighter has its own rhythm.
	float LifeTime = 0.0f;
	float NextBlink = 0.0f;
	float BlinkStart = -1.0f;
	bool bDoubleBlink = false;
	float BreathPhase = 0.0f;
	float BlinkWeight = 0.0f;
	FRandomStream LifeRandom;
	bool bLifeSeeded = false;
};
