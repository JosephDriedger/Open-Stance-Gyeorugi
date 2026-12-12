#include "Combat/OpenStanceFighterAnimInstance.h"

#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimationPoseData.h"
#include "AnimationRuntime.h"
#include "BonePose.h"
#include "Combat/OpenStanceProtectorProfiles.h"
#include "Components/SkeletalMeshComponent.h"
#include "TwoBoneIK.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Misc/Crc.h"

namespace
{
	/** Debug: 0 turns off the arms' rest on the protector (RestArmsOnProtector), to compare the captured guard with it. */
	TAutoConsoleVariable<int32> CVarArmProtectorContact(TEXT("os.ArmProtectorContact"), 1,
		TEXT("1: the arms rest on the fighter's own protector (default); 0: the captured arms as they are, for comparison"));

	/** Debug: 0 turns off the guard's elbow tuck and rear-hand placement (TuckElbows), to compare with the captured guards. */
	/** Debug: 1 logs what the arms' rest on the protector does to each arm every evaluation (elbow and hand, in cm from spine_04). */
	TAutoConsoleVariable<float> CVarArmContactOverlap(TEXT("os.ArmContactOverlap"), UOpenStanceFighterAnimInstance::ArmContactOverlapCm,
		TEXT("How far (cm) a sleeve or glove may sit into the protector before the arm's rest on it moves the arm"));

	TAutoConsoleVariable<int32> CVarArmContactDebug(TEXT("os.ArmContactDebug"), 0,
		TEXT("1: log each arm's elbow and hand before and after the rest on the protector (spammy)"));

	TAutoConsoleVariable<int32> CVarGuardTuck(TEXT("os.GuardTuck"), 1,
		TEXT("1: the guard's elbows tuck and the rear hand comes off the hip (default); 0: the captured guard arms, for comparison"));
}
#include "Engine/SkeletalMesh.h"

namespace
{
	// The jacket sleeve's whole measured radius is kept clear of the protector: neither gives, nothing passes through.
	constexpr float SleeveShare = 1.0f;
	// The gloved fist, around the hand bone and a little past it towards the knuckles.
	constexpr float GloveRadiusCm = 6.0f;
	/** The glove's half-thickness over the knuckles (middle_01): a closed fist is flatter there than round the palm. */
	constexpr float KnuckleRadiusCm = 4.5f;
	/** The glove as the fist search keeps it clear: the thumb side reaches past GloveRadiusCm (a High guard's glove at the
	 *  protector's top edge, "clear" of it, was 0.4 cm into the mesh). */
	constexpr float GloveSearchCm = GloveRadiusCm + 1.3f;
	/** The neck's radius with the protector's straps and the jacket collar over it, kept clear of the glove (cm). */
	constexpr float NeckClearCm = 9.0f;
	/** The loose dobok sleeve hangs this much further from the bone at the elbow (cm; none at the shoulder, eased in along
	 *  the upper arm): with the elbow down against the protector's side, its fold sank into the shell. */
	constexpr float ElbowDroopCm = 2.0f;
	/** Kept between a sleeve or glove and the protector's collision shape (cm): the shape is a little inside the drawn shell
	 *  at its sides and lower front, where a fist or a sleeve fold "just clear" of it showed up to 1.2 cm into the mesh. */
	constexpr float ContactMarginCm = 1.5f;
	/** How far off the upper arm (three quarters of the way to the elbow; down, in toward the body and a little back) the
	 *  loose sleeve's underside hangs, and how thick it is there (cm): with the elbow down the protector's side it lay
	 *  against the shell, where the bone samples did not reach. */
	constexpr float SleeveHangCm = 16.0f;
	constexpr float SleeveFoldCm = 3.0f;
	// The protector is a rigid shell (Tools/Blender/rigid_protector.py): its foam does not dent, the arms rest on it.
	constexpr bool bFoamGives = false;
	// The contact is solved in small turns so the arm slides along the protector instead of jumping off it.
	constexpr int32 ContactSteps = 20;
	constexpr int32 WristSteps = 3;                     // the last steps also bend the wrist end at the elbow
	constexpr float StepRadians = 5.0f * PI / 180.0f;
	// Life: the chest's turn at a full breath (degrees), breaths a minute in guard, and the blink's timing (seconds).
	constexpr float BreathDegrees = 1.2f;
	constexpr float BreathsPerMinute = 16.0f;
	constexpr float BlinkClose = 0.07f, BlinkHold = 0.04f, BlinkOpen = 0.13f;
	constexpr float BlinkGapMin = 1.8f, BlinkGapMax = 5.5f;

	// The protector's arm-press dents (Tools/Blender/add_protector_dents.py; morph targets ArmPress_<l|r>_<i>_<j>): one per
	// spot on a grid around each side of the torso frame. These constants must match that script.
	constexpr float DentHeights[] = { -16.0f, -8.0f, 0.0f, 8.0f, 16.0f };   // cm from spine_04 along Up
	constexpr float DentAngles[] = { -30.0f, 0.0f, 30.0f, 60.0f };          // degrees from straight out at the side, + towards the front
	constexpr float DentDepth = 5.0f;                                        // cm at a dent's centre
	constexpr float DentSigmaUp = 5.0f, DentSigmaAround = 7.0f;              // cm
	constexpr int32 DentRows = UE_ARRAY_COUNT(DentHeights), DentColumns = UE_ARRAY_COUNT(DentAngles);

	/** Angle around the torso (radians from Lateral, the fighter's right, towards Forward) of a dent column on a side. */
	float DentTheta(int32 Side, int32 Column)
	{
		const float A = FMath::DegreesToRadians(DentAngles[Column]);
		return Side == 1 ? A : PI - A;   // 0 = left, 1 = right
	}

	// The jacket's shoulder-fold correctives (Tools/Blender/add_jacket_shoulder_correctives.py; ShoulderFold_<l|r>) fade in
	// as that upper arm comes within this angle of its guard direction.
	constexpr float ShoulderFoldDegrees = 35.0f;

	/** The dent morph target names, side (l, r) then row then column. */
	const TArray<FName>& DentNames()
	{
		static const TArray<FName> Names = []
		{
			TArray<FName> Built;
			for (int32 DentSide = 0; DentSide < 2; ++DentSide)
			{
				for (int32 Row = 0; Row < DentRows; ++Row)
				{
					for (int32 Column = 0; Column < DentColumns; ++Column)
					{
						Built.Add(FName(*FString::Printf(TEXT("ArmPress_%s_%d_%d"), DentSide == 0 ? TEXT("l") : TEXT("r"), Row, Column)));
					}
				}
			}
			return Built;
		}();
		return Names;
	}

	/** A dent's share (0..1) at height U and angle Theta, on a shell of radius Radius. */
	float DentFalloff(int32 Side, int32 Row, int32 Column, float U, float Theta, float Radius)
	{
		const float Around = FMath::UnwindRadians(Theta - DentTheta(Side, Column)) * FMath::Max(Radius, 1.0f);
		const float Along = U - DentHeights[Row];
		return FMath::Exp(-0.5f * (FMath::Square(Along / DentSigmaUp) + FMath::Square(Around / DentSigmaAround)));
	}

	/** Rotation from A to B, at most MaxRadians. */
	FQuat CappedTurn(const FVector& A, const FVector& B, float MaxRadians)
	{
		const FQuat Turn = FQuat::FindBetweenVectors(A, B);
		const float Angle = Turn.GetAngle();
		return Angle > MaxRadians ? FQuat::Slerp(FQuat::Identity, Turn, MaxRadians / Angle) : Turn;
	}

	/**
	 * Like CappedTurn, but about the torso's Up axis only: the bone swings round in a level circle, so an elbow or a hand
	 * keeps its height (a guard held across the trunk slides out onto the protector instead of riding up its front). For a
	 * bone that points nearly along Up (an arm hanging straight down) a level swing does nothing; then the full turn.
	 */
	FQuat LevelTurn(const FVector& A, const FVector& B, const FVector& Up, float MaxRadians)
	{
		const FVector FlatA = A - Up * (A | Up);
		const FVector FlatB = B - Up * (B | Up);
		if (FlatA.Size() < 0.3f * A.Size() || FlatB.SizeSquared() < 1e-6f)
		{
			return CappedTurn(A, B, MaxRadians);
		}
		const float Angle = FMath::Atan2(static_cast<float>(Up | FVector::CrossProduct(FlatA, FlatB)), static_cast<float>(FlatA | FlatB));
		return FQuat(Up, FMath::Clamp(Angle, -MaxRadians, MaxRadians));
	}

	/** The largest fraction (0..1) of Turn that keeps every point within Cap of its start. */
	float TurnWithinCap(const FQuat& Turn, const FVector& Pivot, TConstArrayView<FVector> Points, TConstArrayView<FVector> Starts, float Cap)
	{
		float Fraction = 1.0f;
		for (int32 Attempt = 0; Attempt < 6; ++Attempt)
		{
			const FQuat Partial = FQuat::Slerp(FQuat::Identity, Turn, Fraction);
			bool bWithin = true;
			for (int32 I = 0; I < Points.Num(); ++I)
			{
				if (FVector::Dist(Pivot + Partial.RotateVector(Points[I] - Pivot), Starts[I]) > Cap)
				{
					bWithin = false;
					break;
				}
			}
			if (bWithin)
			{
				return Fraction;
			}
			Fraction *= 0.5f;
		}
		return 0.0f;
	}
}

// FOpenStanceProtectorProfile::RadiusAt (from the protector's collision mesh) is in OpenStanceProtectorMesh.cpp.

/** Copies the clips, times and blend weight on the game thread, then evaluates and blends the two poses on a worker. */
struct FOpenStanceFighterAnimProxy : public FAnimInstanceProxy
{
	explicit FOpenStanceFighterAnimProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override
	{
		FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
		DeltaTime = DeltaSeconds;
		const UOpenStanceFighterAnimInstance* Fighter = CastChecked<UOpenStanceFighterAnimInstance>(InAnimInstance);
		Clip = Fighter->Current;
		Time = Fighter->CurrentTime;
		Alpha = Fighter->GetBlendAlpha();
		From = Alpha < 1.0f ? Fighter->Previous.Get() : nullptr;
		FromTime = Fighter->PreviousTime;
		Protector = Fighter->Protector;
		ForwardSign = Fighter->ForwardSign;
		BreathPhase = Fighter->BreathPhase;
		Blink = Fighter->BlinkWeight;
		LayerKick = Fighter->LayerKick;
		LayerGuard = Fighter->LayerGuard;
		LayerGuardTime = Fighter->LayerGuardTime;
		bLayerOnlyAtEnds = Fighter->bLayerOnlyAtEnds;
		ReachKick = Fighter->ReachKick;
		bReachLeftLeg = Fighter->bReachLeftLeg;
		ReachImpactTime = Fighter->ReachImpactTime;
		ReachTargetCm = Fighter->ReachTargetCm;
		Contact = Fighter->KickContact;
		ReachPunchClip = Fighter->ReachPunch.Get();
		PunchImpactTime = Fighter->PunchImpactTime;
		PunchTarget = Fighter->PunchTarget;
		// The elbows' tuck eases toward the guard's (UOpenStanceFighterAnimInstance::SetGuardTuck).
		GuardTuck = FMath::FInterpConstantTo(GuardTuck, Fighter->GuardTuckTarget, DeltaSeconds,
			1.0f / UOpenStanceFighterAnimInstance::GuardTuckSeconds);
		GuardRearArm = Fighter->GuardRearArm;
		const bool bHold = Fighter->Snapshot.Num() > 0 && Fighter->SnapshotElapsed < Fighter->SnapshotBlend;
		if (bHold)
		{
			Snapshot = Fighter->Snapshot;
			const float A = FMath::Clamp(Fighter->SnapshotElapsed / FMath::Max(Fighter->SnapshotBlend, 0.001f), 0.0f, 1.0f);
			SnapshotWeight = 1.0f - A * A * (3.0f - 2.0f * A);
		}
		else
		{
			Snapshot.Reset();
			SnapshotWeight = 0.0f;
		}
	}

	virtual bool Evaluate(FPoseContext& Output) override
	{
		if (!Clip)
		{
			Output.ResetToRefPose();
			return true;
		}
		FAnimationPoseData Pose(Output);
		Clip->GetAnimationPose(Pose, FAnimExtractContext(static_cast<double>(Time)));
		// A kick keeps the guard's arms (UOpenStanceFighterAnimInstance::ShowGuardLayer).
		if (LayerGuard && Clip == LayerKick)
		{
			float Weight = UOpenStanceFighterAnimInstance::GuardArmWeight;
			if (bLayerOnlyAtEnds)
			{
				// A kick holds the guard only while the trunk is upright: the guard's arms ride the chest, and with the trunk
				// leaning back into a kick they swung up across the face. Full guard up to GuardLayerUprightDegrees from
				// vertical, the kick's own captured arms from GuardLayerLeanDegrees.
				const FBoneContainer& LeanBones = Output.Pose.GetBoneContainer();
				const int32 PelvisMesh = LeanBones.GetPoseBoneIndexForBoneName(TEXT("pelvis"));
				const int32 ChestMesh = LeanBones.GetPoseBoneIndexForBoneName(TEXT("spine_05"));
				if (PelvisMesh != INDEX_NONE && ChestMesh != INDEX_NONE)
				{
					FCSPose<FCompactPose> LeanPose;
					LeanPose.InitPose(Output.Pose);
					const FVector Trunk = (LeanPose.GetComponentSpaceTransform(LeanBones.MakeCompactPoseIndex(FMeshPoseBoneIndex(ChestMesh))).GetLocation()
						- LeanPose.GetComponentSpaceTransform(LeanBones.MakeCompactPoseIndex(FMeshPoseBoneIndex(PelvisMesh))).GetLocation()).GetSafeNormal();
					const float Lean = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(Trunk.Z), -1.0f, 1.0f)));
					const float X = FMath::Clamp((Lean - UOpenStanceFighterAnimInstance::GuardLayerUprightDegrees)
						/ (UOpenStanceFighterAnimInstance::GuardLayerLeanDegrees - UOpenStanceFighterAnimInstance::GuardLayerUprightDegrees), 0.0f, 1.0f);
					Weight *= 1.0f - X * X * (3.0f - 2.0f * X);
				}
				// Eased, so the arms move between the guard's and the kick's over GuardLayerEaseSeconds whatever the lean's pace.
				if (LayerKick != EasedLayerKick)
				{
					EasedLayerKick = LayerKick;
					EasedLayerWeight = Weight;
				}
				EasedLayerWeight = FMath::FInterpConstantTo(EasedLayerWeight, Weight, DeltaTime,
					UOpenStanceFighterAnimInstance::GuardArmWeight / UOpenStanceFighterAnimInstance::GuardLayerEaseSeconds);
				Weight = EasedLayerWeight;
			}
			if (Weight > 0.001f)
			{
				FPoseContext Guard(Output);
				FAnimationPoseData GuardPose(Guard);
				LayerGuard->GetAnimationPose(GuardPose, FAnimExtractContext(static_cast<double>(LayerGuardTime)));
				BlendArms(Output.Pose, Guard.Pose, Weight);
			}
		}
		// A change of clip blends from the pose that was on screen the frame before (LastShown), not from the old clip:
		// a change that comes before the last blend has finished (guard -> flat-footed -> guard, a technique cut short)
		// then starts from the half-blended pose instead of snapping to the newer clip for a frame.
		const FBoneContainer& BlendBones = Output.Pose.GetBoneContainer();
		if (Clip != LastClip && LastShown.Num() > 0 && Alpha < 1.0f)
		{
			FromShown = LastShown;
		}
		if (Alpha >= 1.0f)
		{
			FromShown.Reset();
		}
		if (FromShown.Num() > 0)
		{
			const float Weight = Alpha * Alpha * (3.0f - 2.0f * Alpha);
			for (const FCompactPoseBoneIndex Bone : Output.Pose.ForEachBoneIndex())
			{
				const int32 Mesh = BlendBones.MakeMeshPoseIndex(Bone).GetInt();
				if (FromShown.IsValidIndex(Mesh))
				{
					Output.Pose[Bone].BlendWith(FromShown[Mesh], 1.0f - Weight);
				}
			}
		}
		else if (From)
		{
			FPoseContext Old(Output);
			FAnimationPoseData OldPose(Old);
			From->GetAnimationPose(OldPose, FAnimExtractContext(static_cast<double>(FromTime)));
			if (LayerGuard && From == LayerKick && Clip != LayerKick)
			{
				// Out of the kick into the guard: the kick's arms were the guard's all along, so they stay with the guard
				// showing now and only the legs and body blend back.
				BlendArms(Old.Pose, Output.Pose, UOpenStanceFighterAnimInstance::GuardArmWeight);
			}
			// Smoothstep weight: no velocity jump at either end of the blend.
			const float Weight = Alpha * Alpha * (3.0f - 2.0f * Alpha);
			FAnimationRuntime::BlendTwoPosesTogetherInPlace(Pose, OldPose, Weight);
		}
		if (ReachKick && Clip == ReachKick)
		{
			ReachHeadKick(Output);
		}
		if (ReachPunchClip && Clip == ReachPunchClip)
		{
			ReachPunch(Output);
		}
		SeparateLegs(Output);
		if (SnapshotWeight > 0.0f && Snapshot.Num() > 0)
		{
			// From the held pose (a landed ragdoll) into the clip.
			const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
			for (const FCompactPoseBoneIndex Bone : Output.Pose.ForEachBoneIndex())
			{
				const int32 Mesh = Bones.MakeMeshPoseIndex(Bone).GetInt();
				if (Snapshot.IsValidIndex(Mesh))
				{
					Output.Pose[Bone].BlendWith(Snapshot[Mesh], SnapshotWeight);
				}
			}
		}
		// What shows this frame (before breathing and the arms' rest on the protector, which are added on top every
		// frame): the next change of clip blends from it.
		LastShown.SetNum(BlendBones.GetNumBones());
		for (const FCompactPoseBoneIndex Bone : Output.Pose.ForEachBoneIndex())
		{
			const int32 Mesh = BlendBones.MakeMeshPoseIndex(Bone).GetInt();
			if (LastShown.IsValidIndex(Mesh))
			{
				LastShown[Mesh] = Output.Pose[Bone];
			}
		}
		LastClip = Clip;
		FMemory::Memzero(DentWeights, sizeof(DentWeights));
		FoldWeights[0] = FoldWeights[1] = 0.0f;
		Breathe(Output);
		// The blink as curves on the pose (the heads' morph targets follow their curves): open -> half shut
		// (Blink_<side>_Half) -> shut (Blink_<side>), so the eyelid's edge follows the eye's curve
		// (Tools/Blender/add_blink_shapes.py).
		static const FName Full[2] = { FName(TEXT("Blink_l")), FName(TEXT("Blink_r")) };
		static const FName Half[2] = { FName(TEXT("Blink_l_Half")), FName(TEXT("Blink_r_Half")) };
		const float HalfWeight = Blink < 0.5f ? 2.0f * Blink : 2.0f - 2.0f * Blink;
		const float FullWeight = FMath::Max(0.0f, 2.0f * Blink - 1.0f);
		for (int32 Eye = 0; Eye < 2; ++Eye)
		{
			Output.Curve.Set(Half[Eye], HalfWeight);
			Output.Curve.Set(Full[Eye], FullWeight);
		}
		if (GuardTuck > 0.001f && CVarGuardTuck.GetValueOnAnyThread() != 0)
		{
			TuckElbows(Output);
		}
		if (Protector && CVarArmProtectorContact.GetValueOnAnyThread() != 0)
		{
			RestArmsOnProtector(Output);
		}
		KeepFeetAboveFloor(Output);
		return true;
	}

	/**
	 * No foot goes into the mat: an ankle below UOpenStanceFighterAnimInstance::FootFloorCm (component space, the floor
	 * at 0) is lifted to it by two-bone IK, the knee bending the way it bends and the foot turned as it was. The keyed
	 * get-up from the back took the right ankle 12 cm under the mat as the body rocked back.
	 */
	void KeepFeetAboveFloor(FPoseContext& Output)
	{
		const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
		const auto Find = [&Bones](const TCHAR* Name)
		{
			const int32 Mesh = Bones.GetPoseBoneIndexForBoneName(FName(Name));
			return Mesh == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Mesh));
		};
		static const TCHAR* LegNames[2][3] = { { TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l") }, { TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r") } };
		FCSPose<FCompactPose> Component;
		bool bInit = false;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const FCompactPoseBoneIndex Thigh = Find(LegNames[Side][0]), Calf = Find(LegNames[Side][1]), Foot = Find(LegNames[Side][2]);
			if (Thigh == INDEX_NONE || Calf == INDEX_NONE || Foot == INDEX_NONE)
			{
				continue;
			}
			if (!bInit)
			{
				Component.InitPose(Output.Pose);
				bInit = true;
			}
			FTransform A = Component.GetComponentSpaceTransform(Thigh);
			FTransform B = Component.GetComponentSpaceTransform(Calf);
			FTransform C = Component.GetComponentSpaceTransform(Foot);
			const double Under = UOpenStanceFighterAnimInstance::FootFloorCm - C.GetLocation().Z;
			if (Under <= 0.0)
			{
				continue;
			}
			const FQuat FootRotation = C.GetRotation();
			const FVector Line = (C.GetLocation() - A.GetLocation()).GetSafeNormal();
			FVector Out = B.GetLocation() - A.GetLocation();
			Out -= Line * (Out | Line);
			const FVector Pole = B.GetLocation() + (Out.IsNearlyZero() ? FVector(1.0, 0.0, 0.0) : Out.GetSafeNormal()) * 50.0;
			AnimationCore::SolveTwoBoneIK(A, B, C, Pole, C.GetLocation() + FVector(0.0, 0.0, Under), false, 1.0, 1.0);
			C.SetRotation(FootRotation);
			const FCompactPoseBoneIndex ThighParent = Bones.GetParentBoneIndex(Thigh);
			const FTransform ParentCS = ThighParent == INDEX_NONE ? FTransform::Identity : Component.GetComponentSpaceTransform(ThighParent);
			Output.Pose[Thigh] = A.GetRelativeTransform(ParentCS);
			Output.Pose[Calf] = B.GetRelativeTransform(A);
			Output.Pose[Foot] = C.GetRelativeTransform(B);
			Component.InitPose(Output.Pose);
		}
	}

	/**
	 * The contact stop (UOpenStanceFighterAnimInstance::SetKickContact): Foot, moved back along the line from Hip to where
	 * that line first enters the opponent's protector (between the belt and the head, a vertical cylinder) or head ball.
	 * Foot unchanged when it is outside them, below the belt, or the hip itself is already inside.
	 */
	/**
	 * Legs apart (UOpenStanceFighterAnimInstance::SetKickContact, its Leg): a leg from Hip through Knee and Ankle to Ball,
	 * its thigh swung back about the hip, away from the opponent, until no part of it (thigh, shin, foot) comes nearer any
	 * part of the opponent's legs than the two allow (OwnLegRadius plus LegRadius). The shin and foot keep their angle; the
	 * ankle it ends at is returned and OutKnee is where the knee ends. A kick's leg coming down from close in, and its blend
	 * back to the guard after the technique, had put the knee into the opponent's thigh: the contact stop kept only the
	 * foot beside the legs, and only while the kick showed. Not while the knee is above the opponent's hips.
	 */
	FVector KeepLegClear(const FVector& Hip, const FVector& Knee, const FVector& Ankle, const FVector& Ball, FVector& OutKnee) const
	{
		OutKnee = Knee;
		// Only a leg coming down (its knee below the opponent's hips): a kick's leg passing over the opponent's hips on the
		// way to the protector keeps the shape the contact stop gives it (the points come from that pose).
		if (!Contact.bLegs || Knee.Z > FMath::Min(Contact.Leg[0][0].Z, Contact.Leg[1][0].Z))
		{
			return Ankle;
		}
		FVector Forward = Contact.Opponent - Hip;
		Forward.Z = 0.0;
		Forward = Forward.GetSafeNormal();
		const double ThighLength = (Knee - Hip).Size();
		FVector K = Knee;
		FVector A = Ankle;
		FVector B = Ball;
		for (int32 Step = 0; Step < 8; ++Step)
		{
			const FVector Mine[4] = { Hip, K, A, B };
			double Deepest = 0.0;
			for (int32 Side = 0; Side < 2; ++Side)
			{
				for (int32 Part = 0; Part < 3; ++Part)
				{
					for (int32 Own = 0; Own < 3; ++Own)
					{
						FVector OnMine, OnTheirs;
						FMath::SegmentDistToSegmentSafe(Mine[Own], Mine[Own + 1], Contact.Leg[Side][Part], Contact.Leg[Side][Part + 1], OnMine, OnTheirs);
						Deepest = FMath::Max(Deepest, Contact.OwnLegRadius[Own] + Contact.LegRadius[Part] - (OnMine - OnTheirs).Size());
					}
				}
			}
			if (Deepest <= 0.5 || Forward.IsNearlyZero())
			{
				break;
			}
			// Back about the hip by the depth (a little over, so it settles in few steps); the thigh keeps its length.
			const FVector Swung = Hip + ((K - Hip) - Forward * (Deepest + 1.0)).GetSafeNormal() * ThighLength;
			A += Swung - K;
			B += Swung - K;
			K = Swung;
		}
		OutKnee = K;
		return A;
	}

	/** Each leg kept out of the opponent's (KeepLegClear), bent through the knee it ends with. */
	void SeparateLegs(FPoseContext& Output) const
	{
		if (!Contact.bLegs)
		{
			return;
		}
		const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
		const auto Find = [&Bones](const TCHAR* Name)
		{
			const int32 Mesh = Bones.GetPoseBoneIndexForBoneName(FName(Name));
			return Mesh == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Mesh));
		};
		static const TCHAR* Names[2][4] = { { TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l"), TEXT("ball_l") }, { TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r"), TEXT("ball_r") } };
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const FCompactPoseBoneIndex Leg[4] = { Find(Names[Side][0]), Find(Names[Side][1]), Find(Names[Side][2]), Find(Names[Side][3]) };
			if (Leg[0] == INDEX_NONE || Leg[1] == INDEX_NONE || Leg[2] == INDEX_NONE || Leg[3] == INDEX_NONE)
			{
				continue;
			}
			FCSPose<FCompactPose> Component;
			Component.InitPose(Output.Pose);
			FTransform Thigh = Component.GetComponentSpaceTransform(Leg[0]);
			FTransform Calf = Component.GetComponentSpaceTransform(Leg[1]);
			FTransform Foot = Component.GetComponentSpaceTransform(Leg[2]);
			FVector Knee;
			const FVector Ankle = KeepLegClear(Thigh.GetLocation(), Calf.GetLocation(), Foot.GetLocation(),
				Component.GetComponentSpaceTransform(Leg[3]).GetLocation(), Knee);
			if (Ankle.Equals(Foot.GetLocation(), 0.1))
			{
				continue;
			}
			// The knee bends toward where it ended: the pole out past it from the new hip-ankle line.
			const FVector Line = (Ankle - Thigh.GetLocation()).GetSafeNormal();
			FVector Bend = Knee - Thigh.GetLocation();
			Bend -= Line * (Bend | Line);
			const FVector Pole = Knee + (Bend.IsNearlyZero() ? FVector(0.0, 1.0, 0.0) : Bend.GetSafeNormal()) * 50.0;
			const FQuat FootRotation = Foot.GetRotation();
			AnimationCore::SolveTwoBoneIK(Thigh, Calf, Foot, Pole, Ankle, false, 1.0, 1.0);
			Foot.SetRotation(FootRotation);
			const FCompactPoseBoneIndex ThighParent = Bones.GetParentBoneIndex(Leg[0]);
			const FTransform ParentCS = ThighParent == INDEX_NONE ? FTransform::Identity : Component.GetComponentSpaceTransform(ThighParent);
			Output.Pose[Leg[0]] = Thigh.GetRelativeTransform(ParentCS);
			Output.Pose[Leg[1]] = Calf.GetRelativeTransform(Thigh);
			Output.Pose[Leg[2]] = Foot.GetRelativeTransform(Calf);
		}
	}

	FVector StopAtBody(const FVector& Hip, const FVector& Foot) const
	{
		if (!Contact.bValid)
		{
			return Foot;
		}
		if (Foot.Z < Contact.BeltZ)
		{
			// Below the belt: the foot passes beside the opponent's legs, pushed out sideways from a thigh or shin it would
			// be inside (a kick's recovery came down through the opponent's thigh).
			FVector Out = Foot;
			for (int32 Side = 0; Side < 2; ++Side)
			{
				for (int32 Part = 0; Part < 2; ++Part)
				{
					const FVector& A = Contact.Leg[Side][Part];
					const FVector& B = Contact.Leg[Side][Part + 1];
					const double Radius = Part == 0 ? Contact.ThighRadius : Contact.ShinRadius;
					const FVector Closest = FMath::ClosestPointOnSegment(Out, A, B);
					FVector Away = Out - Closest;
					Away.Z = 0.0;
					const double Gap = Away.Size();
					if (Gap < Radius)
					{
						const FVector Dir = Gap > KINDA_SMALL_NUMBER ? Away / Gap : (Hip - Closest).GetSafeNormal2D();
						Out = FVector(Closest.X + Dir.X * Radius, Closest.Y + Dir.Y * Radius, Out.Z);
					}
				}
			}
			return Out;
		}
		const bool bHead = Foot.Z >= Contact.HeadBottomZ;
		// |Hip + t (Foot - Hip) - Centre| = Radius, in the plane for the protector and in 3D for the head.
		FVector FromCentre = Hip - (bHead ? Contact.Head : Contact.TrunkAxis);
		FVector Along = Foot - Hip;
		if (!bHead)
		{
			FromCentre.Z = 0.0;
			Along.Z = 0.0;
		}
		const double Radius = bHead ? Contact.HeadRadius : Contact.TrunkRadius;
		const double A = Along.SizeSquared();
		const double B = 2.0 * (FromCentre | Along);
		const double C = FromCentre.SizeSquared() - Radius * Radius;
		if (A < KINDA_SMALL_NUMBER || C < 0.0)
		{
			return Foot;
		}
		const double Disc = B * B - 4.0 * A * C;
		if (Disc <= 0.0)
		{
			return Foot;   // the line passes by
		}
		const double Enter = (-B - FMath::Sqrt(Disc)) / (2.0 * A);
		return Enter >= 0.0 && Enter < 1.0 ? Hip + (Foot - Hip) * Enter : Foot;
	}

	/** UOpenStanceFighterAnimInstance::SetKickReach: the kicking foot to the match's head-kick height. */
	/**
	 * UOpenStanceFighterAnimInstance::SetPunchReach: the punching glove is carried from where the capture has it at the
	 * impact to the opponent's protector front (up, down or further in, at most PunchReachMaxCm), eased in over
	 * PunchReachInSeconds before the impact and out over PunchReachOutSeconds after it, the arm bent to it by two-bone IK.
	 */
	void ReachPunch(FPoseContext& Output)
	{
		const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
		const auto Find = [&Bones](const TCHAR* Name)
		{
			const int32 Mesh = Bones.GetPoseBoneIndexForBoneName(FName(Name));
			return Mesh == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Mesh));
		};
		static const TCHAR* ArmNames[2][4] = { { TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), TEXT("middle_01_l") },
			{ TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r"), TEXT("middle_01_r") } };
		FCompactPoseBoneIndex Arm[2][4];
		for (int32 Side = 0; Side < 2; ++Side)
		{
			for (int32 Bone = 0; Bone < 4; ++Bone)
			{
				Arm[Side][Bone] = Find(ArmNames[Side][Bone]);
				if (Arm[Side][Bone] == INDEX_NONE)
				{
					return;
				}
			}
		}
		const FCompactPoseBoneIndex Pelvis = Find(TEXT("pelvis"));
		const FCompactPoseBoneIndex Spine = Find(TEXT("spine_01"));
		if (Pelvis == INDEX_NONE || Spine == INDEX_NONE)
		{
			return;
		}
		// The punching arm, and its glove at the impact in the capture: the glove furthest out from the hips then.
		if (PunchPeakClip != ReachPunchClip || PunchPeakTime != PunchImpactTime)
		{
			FPoseContext At(Output);
			FAnimationPoseData AtPose(At);
			ReachPunchClip->GetAnimationPose(AtPose, FAnimExtractContext(static_cast<double>(PunchImpactTime)));
			FCSPose<FCompactPose> AtComponent;
			AtComponent.InitPose(At.Pose);
			const FVector Hips = AtComponent.GetComponentSpaceTransform(Pelvis).GetLocation();
			double Furthest = -1.0;
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const FVector Glove = AtComponent.GetComponentSpaceTransform(Arm[Side][3]).GetLocation();
				const double Out = FVector2D(Glove.X - Hips.X, Glove.Y - Hips.Y).Size();
				if (Out > Furthest)
				{
					Furthest = Out;
					PunchArm = Side;
					PunchPeakGlove = Glove;
				}
			}
			PunchPeakSpine = AtComponent.GetComponentSpaceTransform(Spine).GetLocation();
			PunchPeakClip = ReachPunchClip;
			PunchPeakTime = PunchImpactTime;
		}
		const float Since = Time - PunchImpactTime;
		const float Ramp = Since < 0.0f ? 1.0f + Since / UOpenStanceFighterAnimInstance::PunchReachInSeconds
			: 1.0f - Since / UOpenStanceFighterAnimInstance::PunchReachOutSeconds;
		const float R = FMath::Clamp(Ramp, 0.0f, 1.0f);
		const float Weight = R * R * (3.0f - 2.0f * R);
		if (Weight <= 0.0f)
		{
			return;
		}
		// Aim: the upper body turns at the waist so the punch heads for the target (the capture's punch ended well off the
		// line to the opponent), the legs where they are; then the arm takes the glove the rest of the way.
		const FVector2D Captured(PunchPeakGlove.X - PunchPeakSpine.X, PunchPeakGlove.Y - PunchPeakSpine.Y);
		const FVector2D To(PunchTarget.X - PunchPeakSpine.X, PunchTarget.Y - PunchPeakSpine.Y);
		const double Most = UOpenStanceFighterAnimInstance::PunchTurnMaxDegrees * PI / 180.0;
		const double Yaw = Captured.IsNearlyZero() || To.IsNearlyZero() ? 0.0
			: FMath::Clamp(FMath::Atan2(Captured ^ To, Captured | To), -Most, Most);
		const FQuat Turn(FVector::UpVector, Yaw * Weight);
		const FVector AimedGlove = PunchPeakSpine + FQuat(FVector::UpVector, Yaw).RotateVector(PunchPeakGlove - PunchPeakSpine);
		FVector Change = PunchTarget - AimedGlove;
		const double Reach = UOpenStanceFighterAnimInstance::PunchReachMaxCm;
		if (Change.Size() > Reach)
		{
			Change = Change.GetSafeNormal() * Reach;
		}
		FCSPose<FCompactPose> Component;
		Component.InitPose(Output.Pose);
		if (!FMath::IsNearlyZero(Yaw))
		{
			const FCompactPoseBoneIndex SpineParent = Bones.GetParentBoneIndex(Spine);
			const FTransform ParentCS = SpineParent == INDEX_NONE ? FTransform::Identity : Component.GetComponentSpaceTransform(SpineParent);
			FTransform SpineCS = Component.GetComponentSpaceTransform(Spine);
			SpineCS.SetRotation(Turn * SpineCS.GetRotation());
			Output.Pose[Spine] = SpineCS.GetRelativeTransform(ParentCS);
			Component.InitPose(Output.Pose);
		}
		if (Change.IsNearlyZero(0.5))
		{
			return;
		}
		const FCompactPoseBoneIndex* Bone = Arm[PunchArm];
		FTransform Upper = Component.GetComponentSpaceTransform(Bone[0]);
		FTransform Lower = Component.GetComponentSpaceTransform(Bone[1]);
		FTransform Hand = Component.GetComponentSpaceTransform(Bone[2]);
		const FQuat HandRotation = Hand.GetRotation();
		// The elbow keeps bending the way it bends: its pole is out past the elbow from the shoulder-wrist line.
		const FVector Line = (Hand.GetLocation() - Upper.GetLocation()).GetSafeNormal();
		FVector Out = Lower.GetLocation() - Upper.GetLocation();
		Out -= Line * (Out | Line);
		const FVector Pole = Lower.GetLocation() + (Out.IsNearlyZero() ? FVector(0.0, 0.0, -1.0) : Out.GetSafeNormal()) * 40.0;
		AnimationCore::SolveTwoBoneIK(Upper, Lower, Hand, Pole, Hand.GetLocation() + Change * Weight, false, 1.0, 1.0);
		Hand.SetRotation(HandRotation);
		const FCompactPoseBoneIndex UpperParent = Bones.GetParentBoneIndex(Bone[0]);
		const FTransform ParentCS = UpperParent == INDEX_NONE ? FTransform::Identity : Component.GetComponentSpaceTransform(UpperParent);
		Output.Pose[Bone[0]] = Upper.GetRelativeTransform(ParentCS);
		Output.Pose[Bone[1]] = Lower.GetRelativeTransform(Upper);
		Output.Pose[Bone[2]] = Hand.GetRelativeTransform(Lower);
	}

	void ReachHeadKick(FPoseContext& Output)
	{
		const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
		const auto Find = [&Bones](const TCHAR* Name)
		{
			const int32 Mesh = Bones.GetPoseBoneIndexForBoneName(FName(Name));
			return Mesh == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Mesh));
		};
		const TCHAR* KickNames[3] = { bReachLeftLeg ? TEXT("thigh_l") : TEXT("thigh_r"), bReachLeftLeg ? TEXT("calf_l") : TEXT("calf_r"), bReachLeftLeg ? TEXT("foot_l") : TEXT("foot_r") };
		const TCHAR* SupportNames[3] = { bReachLeftLeg ? TEXT("thigh_r") : TEXT("thigh_l"), bReachLeftLeg ? TEXT("calf_r") : TEXT("calf_l"), bReachLeftLeg ? TEXT("foot_r") : TEXT("foot_l") };
		FCompactPoseBoneIndex K[3] = { FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE) };
		FCompactPoseBoneIndex S[3] = { FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE), FCompactPoseBoneIndex(INDEX_NONE) };
		for (int32 i = 0; i < 3; ++i)
		{
			K[i] = Find(KickNames[i]);
			S[i] = Find(SupportNames[i]);
			if (K[i] == INDEX_NONE || S[i] == INDEX_NONE)
			{
				return;
			}
		}
		const FCompactPoseBoneIndex Pelvis = Find(TEXT("pelvis"));
		if (Pelvis == INDEX_NONE)
		{
			return;
		}

		// The capture's own foot height at the impact, once per kick.
		if (PeakClip != ReachKick || PeakTime != ReachImpactTime || bPeakLeft != bReachLeftLeg)
		{
			FPoseContext At(Output);
			FAnimationPoseData AtPose(At);
			ReachKick->GetAnimationPose(AtPose, FAnimExtractContext(static_cast<double>(ReachImpactTime)));
			FCSPose<FCompactPose> AtComponent;
			AtComponent.InitPose(At.Pose);
			PeakFoot = AtComponent.GetComponentSpaceTransform(K[2]).GetLocation();
			PeakClip = ReachKick;
			PeakTime = ReachImpactTime;
			bPeakLeft = bReachLeftLeg;
		}
		const float Change = ReachTargetCm - PeakFoot.Z;
		const float Since = Time - ReachImpactTime;
		const float Ramp = Since < 0.0f ? 1.0f + Since / UOpenStanceFighterAnimInstance::KickReachInSeconds
			: 1.0f - Since / UOpenStanceFighterAnimInstance::KickReachOutSeconds;
		const float R = FMath::Clamp(Ramp, 0.0f, 1.0f);
		const float Weight = R * R * (3.0f - 2.0f * R);
		const float Lift = FMath::Abs(Change) >= 0.5f ? Change * Weight : 0.0f;

		FCSPose<FCompactPose> Component;
		Component.InitPose(Output.Pose);
		const FTransform KickFoot = Component.GetComponentSpaceTransform(K[2]);
		// Reach: where the capture's foot at the impact falls short of the target (the near side of the opponent's head
		// ball for a head kick, of the protector for a body kick), it is carried there too, up to KickReachMaxCm: a short
		// fighter's leg is shorter than the performer's, and a tall opponent's head further away.
		FVector Shift(0.0, 0.0, Lift);
		if (Contact.bValid)
		{
			// Aim: the head ball around KickTarget_Head, or the protector front at KickTarget_Body.
			const bool bHeadAim = ReachTargetCm >= Contact.HeadBottomZ;
			const FVector Centre = bHeadAim ? Contact.Head : Contact.BodyAim;
			const double Radius = (bHeadAim ? Contact.HeadRadius : Contact.AimRadius) - UOpenStanceFighterAnimInstance::KickReachIntoZoneCm;
			const FVector2D ToCentre(Centre.X - PeakFoot.X, Centre.Y - PeakFoot.Y);
			const double Distance = ToCentre.Size();
			const double Short = FMath::Clamp(Distance - Radius, 0.0, static_cast<double>(UOpenStanceFighterAnimInstance::KickReachMaxCm));
			if (Short > 0.0 && Distance > KINDA_SMALL_NUMBER)
			{
				// Only over the last moment before the impact: the foot rises outside the body and comes in at the end, as a
				// roundhouse does. Drawn in from the start, a short kicker's foot crossed a tall opponent's shoulder on the
				// way up. (By the time, not the height: a foot that cannot reach the target's height still comes in.)
				const double In = Since >= 0.0f ? 1.0 : FMath::Clamp(1.0 + Since / UOpenStanceFighterAnimInstance::KickReachComeInSeconds, 0.0, 1.0);
				const double Along = Short * Weight * In * In * (3.0 - 2.0 * In);
				Shift.X += ToCentre.X / Distance * Along;
				Shift.Y += ToCentre.Y / Distance * Along;
			}
		}
		const FVector Raised = KickFoot.GetLocation() + Shift;
		// The contact stop (SetKickContact): a foot that would go into the opponent stops on the body.
		const FVector KickTarget = StopAtBody(Component.GetComponentSpaceTransform(K[0]).GetLocation(), Raised);
		const bool bStopped = !KickTarget.Equals(Raised, 0.1);
		if (Shift.IsNearlyZero(0.5) && !bStopped)
		{
			return;
		}
		const FTransform SupportFoot = Component.GetComponentSpaceTransform(S[2]);

		// A raise lifts the hips a little too (the support leg straightens, or its heel comes up).
		float Hip = Change > 0.0f && Lift != 0.0f
			? FMath::Min(Change * UOpenStanceFighterAnimInstance::KickReachHipShare, UOpenStanceFighterAnimInstance::KickReachHipMaxCm) * Weight : 0.0f;
		// A target beyond the leg's reach from the hip (a short fighter's head kick on a tall opponent): the hips rise as
		// much as it takes, up to KickReachStretchMaxCm, as a kicker rises onto the ball of the support foot.
		{
			const FVector Thigh = Component.GetComponentSpaceTransform(K[0]).GetLocation();
			const double Leg = (Component.GetComponentSpaceTransform(K[1]).GetLocation() - Thigh).Size()
				+ (KickFoot.GetLocation() - Component.GetComponentSpaceTransform(K[1]).GetLocation()).Size();
			const double Reach = Leg * 0.98;
			const FVector ToTarget = KickTarget - Thigh;
			const double Across = FVector2D(ToTarget.X, ToTarget.Y).Size();
			if (ToTarget.Size() > Reach && Across < Reach)
			{
				const double Need = ToTarget.Z - FMath::Sqrt(Reach * Reach - Across * Across);
				Hip = FMath::Max(Hip, static_cast<float>(FMath::Min(Need, static_cast<double>(UOpenStanceFighterAnimInstance::KickReachStretchMaxCm))) * Weight);
			}
		}
		if (Hip > 0.0f)
		{
			const FCompactPoseBoneIndex PelvisParent = Bones.GetParentBoneIndex(Pelvis);
			const FTransform ParentCS = PelvisParent == INDEX_NONE ? FTransform::Identity : Component.GetComponentSpaceTransform(PelvisParent);
			FTransform PelvisCS = Component.GetComponentSpaceTransform(Pelvis);
			PelvisCS.AddToTranslation(FVector(0.0, 0.0, Hip));
			Output.Pose[Pelvis] = PelvisCS.GetRelativeTransform(ParentCS);
			Component.InitPose(Output.Pose);
		}

		const auto Solve = [&Output, &Component, &Bones](const FCompactPoseBoneIndex* Leg, const FVector& Effector, const FQuat& FootRotation)
		{
			FTransform Thigh = Component.GetComponentSpaceTransform(Leg[0]);
			FTransform Calf = Component.GetComponentSpaceTransform(Leg[1]);
			FTransform Foot = Component.GetComponentSpaceTransform(Leg[2]);
			// The knee keeps bending the way it bends: its pole is out past the knee from the hip-ankle line.
			const FVector Line = (Foot.GetLocation() - Thigh.GetLocation()).GetSafeNormal();
			FVector Out = Calf.GetLocation() - Thigh.GetLocation();
			Out -= Line * (Out | Line);
			const FVector Pole = Calf.GetLocation() + (Out.IsNearlyZero() ? FVector(0.0, 1.0, 0.0) : Out.GetSafeNormal()) * 50.0;
			AnimationCore::SolveTwoBoneIK(Thigh, Calf, Foot, Pole, Effector, false, 1.0, 1.0);
			Foot.SetRotation(FootRotation);
			const FCompactPoseBoneIndex ThighParent = Bones.GetParentBoneIndex(Leg[0]);
			const FTransform ParentCS = ThighParent == INDEX_NONE ? FTransform::Identity : Component.GetComponentSpaceTransform(ThighParent);
			Output.Pose[Leg[0]] = Thigh.GetRelativeTransform(ParentCS);
			Output.Pose[Leg[1]] = Calf.GetRelativeTransform(Thigh);
			Output.Pose[Leg[2]] = Foot.GetRelativeTransform(Calf);
		};
		Solve(K, KickTarget, KickFoot.GetRotation());
		if (Hip > 0.0f)
		{
			// the support foot stays planted under the raised hips
			Component.InitPose(Output.Pose);
			Solve(S, SupportFoot.GetLocation(), SupportFoot.GetRotation());
		}
	}


	/** Each arm (the clavicle and every bone below it) of Into blended toward From by Weight, in local space. */
	static void BlendArms(FCompactPose& Into, const FCompactPose& From, float Weight)
	{
		if (Weight <= 0.0f)
		{
			return;
		}
		const FBoneContainer& Bones = Into.GetBoneContainer();
		const auto Find = [&Bones](const TCHAR* Name)
		{
			const int32 Mesh = Bones.GetPoseBoneIndexForBoneName(FName(Name));
			return Mesh == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Mesh));
		};
		const FCompactPoseBoneIndex ClavL = Find(TEXT("clavicle_l")), ClavR = Find(TEXT("clavicle_r"));
		if (ClavL == INDEX_NONE || ClavR == INDEX_NONE)
		{
			return;
		}
		// Compact poses list a parent before its children, so one pass marks each arm's whole chain.
		TArray<bool, TInlineAllocator<512>> Arm;
		Arm.SetNumZeroed(Into.GetNumBones());
		for (const FCompactPoseBoneIndex Bone : Into.ForEachBoneIndex())
		{
			const FCompactPoseBoneIndex Parent = Bones.GetParentBoneIndex(Bone);
			const bool bArm = Bone == ClavL || Bone == ClavR || (Parent != INDEX_NONE && Arm[Parent.GetInt()]);
			Arm[Bone.GetInt()] = bArm;
			if (bArm)
			{
				if (Weight >= 1.0f)
				{
					Into[Bone] = From[Bone];
				}
				else
				{
					Into[Bone].BlendWith(From[Bone], Weight);
				}
			}
		}
	}

	/**
	 * A slow breath on top of the clip: the upper chest (spine_05, carrying the neck, head and arms) rocks back a little
	 * about the fighter's own left-right axis as it fills, then settles. Below the protector's bone, so the shell stays put.
	 */
	void Breathe(FPoseContext& Output)
	{
		const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
		const auto Find = [&Bones](const TCHAR* Name)
		{
			const int32 Mesh = Bones.GetPoseBoneIndexForBoneName(FName(Name));
			return Mesh == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Mesh));
		};
		const FCompactPoseBoneIndex Chest = Find(TEXT("spine_05"));
		const FCompactPoseBoneIndex ClavL = Find(TEXT("clavicle_l")), ClavR = Find(TEXT("clavicle_r"));
		if (Chest == INDEX_NONE || ClavL == INDEX_NONE || ClavR == INDEX_NONE)
		{
			return;
		}
		const FCompactPoseBoneIndex Parent = Bones.GetParentBoneIndex(Chest);
		if (Parent == INDEX_NONE)
		{
			return;
		}
		FCSPose<FCompactPose> Component;
		Component.InitPose(Output.Pose);
		const FVector Lateral = (Component.GetComponentSpaceTransform(ClavR).GetLocation() - Component.GetComponentSpaceTransform(ClavL).GetLocation()).GetSafeNormal();
		if (Lateral.IsNearlyZero())
		{
			return;
		}
		// In 40 % of the cycle, out in the rest: a breath is quicker in than out.
		const float Phase = FMath::Fmod(BreathPhase, 1.0f);
		const float Fill = Phase < 0.4f ? FMath::Sin(Phase / 0.4f * HALF_PI) : FMath::Cos((Phase - 0.4f) / 0.6f * HALF_PI);
		const FQuat Turn(Lateral, FMath::DegreesToRadians(BreathDegrees) * Fill * ForwardSign);
		FTransform ChestCS = Component.GetComponentSpaceTransform(Chest);
		ChestCS.SetRotation(Turn * ChestCS.GetRotation());
		Output.Pose[Chest] = ChestCS.GetRelativeTransform(Component.GetComponentSpaceTransform(Parent));
	}

	/**
	 * UOpenStanceFighterAnimInstance::SetGuardTuck: each arm turns about its shoulder-to-hand line so the elbow points
	 * down (from the arm's middle, a little forward and out), the hand where the clip holds it (or, for the rear hand,
	 * in front of the protector) with the clip's wrist, by GuardTuck.
	 */
	void TuckElbows(FPoseContext& Output)
	{
		const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
		const auto Find = [&Bones](const TCHAR* Name)
		{
			const int32 Mesh = Bones.GetPoseBoneIndexForBoneName(FName(Name));
			return Mesh == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Mesh));
		};
		const FCompactPoseBoneIndex Spine3 = Find(TEXT("spine_03")), Spine4 = Find(TEXT("spine_04")), Spine5 = Find(TEXT("spine_05"));
		const FCompactPoseBoneIndex ClavL = Find(TEXT("clavicle_l")), ClavR = Find(TEXT("clavicle_r"));
		if (Spine3 == INDEX_NONE || Spine4 == INDEX_NONE || Spine5 == INDEX_NONE || ClavL == INDEX_NONE || ClavR == INDEX_NONE)
		{
			return;
		}
		FCSPose<FCompactPose> Component;
		Component.InitPose(Output.Pose);
		const FVector Origin = Component.GetComponentSpaceTransform(Spine4).GetLocation();
		const FVector Up = (Component.GetComponentSpaceTransform(Spine5).GetLocation() - Component.GetComponentSpaceTransform(Spine3).GetLocation()).GetSafeNormal();
		FVector Lateral = Component.GetComponentSpaceTransform(ClavR).GetLocation() - Component.GetComponentSpaceTransform(ClavL).GetLocation();
		Lateral = (Lateral - Up * (Lateral | Up)).GetSafeNormal();
		const FVector Forward = FVector::CrossProduct(Up, Lateral).GetSafeNormal() * ForwardSign;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const FCompactPoseBoneIndex Upper = Find(Side == 0 ? TEXT("upperarm_l") : TEXT("upperarm_r"));
			const FCompactPoseBoneIndex Lower = Find(Side == 0 ? TEXT("lowerarm_l") : TEXT("lowerarm_r"));
			const FCompactPoseBoneIndex Hand = Find(Side == 0 ? TEXT("hand_l") : TEXT("hand_r"));
			if (Upper == INDEX_NONE || Lower == INDEX_NONE || Hand == INDEX_NONE)
			{
				continue;
			}
			const FTransform UpperCS = Component.GetComponentSpaceTransform(Upper);
			const FTransform LowerCS = Component.GetComponentSpaceTransform(Lower);
			const FTransform HandCS = Component.GetComponentSpaceTransform(Hand);
			// The elbow points down from the middle of the arm (and a little forward and out), whatever the hand does: a high
			// hand's elbow comes down in front of the ribs, a low hand's hangs by the side. (Aimed at a point in front of the
			// chest, the low and cross guards' elbows were drawn up and out like hands on the hips.)
			const float Out = Side == 0 ? -1.0f : 1.0f;
			const FVector Middle = (UpperCS.GetLocation() + HandCS.GetLocation()) * 0.5;
			const FVector Pole = Middle - Up * UOpenStanceFighterAnimInstance::GuardTuckDownCm + Forward * UOpenStanceFighterAnimInstance::GuardTuckForwardCm
				+ Lateral * (Out * UOpenStanceFighterAnimInstance::GuardTuckSideCm);
			// The rear guard hand stays in front of the body: held at the side or behind the protector's front (the captured
			// low guard rested it on the hip), it comes forward to just ahead of the shell, and in toward the
			// middle, at the height the clip has it.
			FVector Target = HandCS.GetLocation();
			const FVector D = Target - Origin;
			const float Front = (Protector ? FMath::Max(Protector->RadiusAt(D | Up, HALF_PI), 12.0f) : 16.0f)
				+ GloveRadiusCm + UOpenStanceFighterAnimInstance::GuardHandClearCm;
			if (Side == GuardRearArm && (D | Forward) < Front)
			{
				Target += Forward * (Front - (D | Forward));
				const float X = D | Lateral;
				const float SideMax = UOpenStanceFighterAnimInstance::GuardHandSideMaxCm;
				if (FMath::Abs(X) > SideMax)
				{
					Target -= Lateral * (FMath::Sign(X) * (FMath::Abs(X) - SideMax));
				}
			}
			FTransform A = UpperCS, B = LowerCS, C = HandCS;
			AnimationCore::SolveTwoBoneIK(A, B, C, Pole, Target, false, 1.0, 1.0);
			// Blend the solved arm in by the tuck's weight, in component space, then back to local. The hand keeps the clip's
			// wrist (its local transform is left as it is), so it turns with the forearm instead of bending at the wrist.
			A.BlendWith(UpperCS, 1.0f - GuardTuck);
			B.BlendWith(LowerCS, 1.0f - GuardTuck);
			const FCompactPoseBoneIndex UpperParent = Bones.GetParentBoneIndex(Upper);
			const FTransform ParentCS = UpperParent == INDEX_NONE ? FTransform::Identity : Component.GetComponentSpaceTransform(UpperParent);
			Output.Pose[Upper] = A.GetRelativeTransform(ParentCS);
			Output.Pose[Lower] = B.GetRelativeTransform(A);
			Component.InitPose(Output.Pose);
		}
	}

	void RestArmsOnProtector(FPoseContext& Output)
	{
		const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
		const auto Find = [&Bones](const TCHAR* Name)
		{
			const int32 Mesh = Bones.GetPoseBoneIndexForBoneName(FName(Name));
			return Mesh == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Mesh));
		};
		const FCompactPoseBoneIndex Spine3 = Find(TEXT("spine_03")), Spine4 = Find(TEXT("spine_04")), Spine5 = Find(TEXT("spine_05"));
		const FCompactPoseBoneIndex ClavL = Find(TEXT("clavicle_l")), ClavR = Find(TEXT("clavicle_r"));
		if (Spine3 == INDEX_NONE || Spine4 == INDEX_NONE || Spine5 == INDEX_NONE || ClavL == INDEX_NONE || ClavR == INDEX_NONE)
		{
			return;
		}
		FCSPose<FCompactPose> Component;
		Component.InitPose(Output.Pose);
		const FVector Origin = Component.GetComponentSpaceTransform(Spine4).GetLocation();
		const FVector Up = (Component.GetComponentSpaceTransform(Spine5).GetLocation() - Component.GetComponentSpaceTransform(Spine3).GetLocation()).GetSafeNormal();
		FVector Lateral = Component.GetComponentSpaceTransform(ClavR).GetLocation() - Component.GetComponentSpaceTransform(ClavL).GetLocation();
		Lateral = (Lateral - Up * (Lateral | Up)).GetSafeNormal();
		const FVector Forward = FVector::CrossProduct(Up, Lateral).GetSafeNormal() * ForwardSign;

		// The jacket's shoulder folds smooth out as each upper arm nears the guard direction they were made for.
		for (int32 FoldSide = 0; FoldSide < 2; ++FoldSide)
		{
			const FVector Ref(Protector->ShoulderFoldRef[FoldSide][0], Protector->ShoulderFoldRef[FoldSide][1], Protector->ShoulderFoldRef[FoldSide][2]);
			const FCompactPoseBoneIndex Upper = Find(FoldSide == 0 ? TEXT("upperarm_l") : TEXT("upperarm_r"));
			const FCompactPoseBoneIndex Lower = Find(FoldSide == 0 ? TEXT("lowerarm_l") : TEXT("lowerarm_r"));
			if (Ref.IsNearlyZero() || Upper == INDEX_NONE || Lower == INDEX_NONE)
			{
				continue;
			}
			const FVector Arm = (Component.GetComponentSpaceTransform(Lower).GetLocation() - Component.GetComponentSpaceTransform(Upper).GetLocation()).GetSafeNormal();
			const FVector Local(Arm | Lateral, Arm | Forward, Arm | Up);
			const float Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Local | Ref.GetSafeNormal(), -1.0f, 1.0f)));
			const float Near = FMath::Clamp(1.0f - Angle / ShoulderFoldDegrees, 0.0f, 1.0f);
			FoldWeights[FoldSide] = Near * Near * (3.0f - 2.0f * Near);
		}

		struct FPlace
		{
			float X, Y, U, Q, Theta;
		};
		const auto Locate = [&](const FVector& P)
		{
			const FVector D = P - Origin;
			FPlace At;
			At.X = D | Lateral;
			At.Y = D | Forward;
			At.U = D | Up;
			At.Q = FMath::Sqrt(At.X * At.X + At.Y * At.Y);
			At.Theta = FMath::Atan2(At.Y, At.X);
			return At;
		};
		// The front hem: the lowest height where the shell is there straight ahead of the spine.
		if (HemProfile != Protector)
		{
			HemProfile = Protector;
			HemU = 0.0f;
			for (float U = 0.0f; U >= -80.0f; U -= 1.0f)
			{
				if (Protector->RadiusAt(U, UE_HALF_PI) > 0.0f)
				{
					HemU = U;
				}
				else if (U < -10.0f)
				{
					break;
				}
			}
		}
		const float UpperRadius = Protector->UpperSleeveCm * SleeveShare;
		const float LowerRadius = Protector->LowerSleeveCm * SleeveShare;
		const float Cap = UOpenStanceFighterAnimInstance::ArmContactCapCm;

		// 1. The foam gives first: every dent near a sleeve that presses into the protector opens by how deep it presses
		// (only for a protector built to dent: bFoamGives).
		float Dents[2][DentRows][DentColumns] = {};
		for (const TCHAR* Side : { TEXT("l"), TEXT("r") })
		{
			if (!bFoamGives)
			{
				break;
			}
			const FCompactPoseBoneIndex Upper = Find(*FString::Printf(TEXT("upperarm_%s"), Side));
			const FCompactPoseBoneIndex Lower = Find(*FString::Printf(TEXT("lowerarm_%s"), Side));
			const FCompactPoseBoneIndex Hand = Find(*FString::Printf(TEXT("hand_%s"), Side));
			if (Upper == INDEX_NONE || Lower == INDEX_NONE || Hand == INDEX_NONE)
			{
				continue;
			}
			const FVector S = Component.GetComponentSpaceTransform(Upper).GetLocation();
			const FVector E = Component.GetComponentSpaceTransform(Lower).GetLocation();
			const FVector H = Component.GetComponentSpaceTransform(Hand).GetLocation();
			const TPair<FVector, float> Samples[] = {
				{ S + (E - S) * 0.5f, UpperRadius }, { S + (E - S) * 0.75f, UpperRadius }, { E, UpperRadius },
				{ E + (H - E) * 0.15f, LowerRadius }, { E + (H - E) * 0.35f, LowerRadius }, { E + (H - E) * 0.55f, LowerRadius },
				{ E + (H - E) * 0.75f, LowerRadius }, { E + (H - E) * 0.85f, LowerRadius } };
			for (const TPair<FVector, float>& Sample : Samples)
			{
				const FPlace At = Locate(Sample.Key);
				const float R = Protector->RadiusAt(At.U, At.Theta);
				if (R <= 0.0f || At.Q >= R + Sample.Value)
				{
					continue;
				}
				const float Press = FMath::Min(1.0f, (R + Sample.Value - At.Q) / DentDepth);
				// Neighbouring dents overlap and their morph targets add up: share the press between them so their sum
				// at this point is about the press, not two or three times it.
				float Sum = 0.0f;
				float Share[2][DentRows][DentColumns];
				for (int32 DentSide = 0; DentSide < 2; ++DentSide)
				{
					for (int32 Row = 0; Row < DentRows; ++Row)
					{
						for (int32 Column = 0; Column < DentColumns; ++Column)
						{
							Share[DentSide][Row][Column] = DentFalloff(DentSide, Row, Column, At.U, At.Theta, R);
							Sum += FMath::Square(Share[DentSide][Row][Column]);
						}
					}
				}
				Sum = FMath::Max(Sum, 1.0f);
				for (int32 DentSide = 0; DentSide < 2; ++DentSide)
				{
					for (int32 Row = 0; Row < DentRows; ++Row)
					{
						for (int32 Column = 0; Column < DentColumns; ++Column)
						{
							float& Weight = Dents[DentSide][Row][Column];
							Weight = FMath::Max(Weight, Press * Share[DentSide][Row][Column] / Sum);
						}
					}
				}
			}
		}
		for (int32 DentSide = 0, Index = 0; DentSide < 2; ++DentSide)
		{
			for (int32 Row = 0; Row < DentRows; ++Row)
			{
				for (int32 Column = 0; Column < DentColumns; ++Column, ++Index)
				{
					DentWeights[Index] = Dents[DentSide][Row][Column];
					if (Dents[DentSide][Row][Column] > 0.001f)
					{
						Output.Curve.Set(DentNames()[Index], Dents[DentSide][Row][Column]);
					}
				}
			}
		}
		// How far the dents have pushed the protector's surface in at a place (the morph targets add up).
		const auto DentAt = [&](const FPlace& At, float Radius)
		{
			float Total = 0.0f;
			for (int32 DentSide = 0; DentSide < 2; ++DentSide)
			{
				for (int32 Row = 0; Row < DentRows; ++Row)
				{
					for (int32 Column = 0; Column < DentColumns; ++Column)
					{
						if (Dents[DentSide][Row][Column] > 0.001f)
						{
							Total += Dents[DentSide][Row][Column] * DentDepth * DentFalloff(DentSide, Row, Column, At.U, At.Theta, Radius);
						}
					}
				}
			}
			return Total;
		};

		// 2. Then the arm lifts off whatever the foam could not take: how far, and which way, a sleeve point of radius
		// Radius at P has to move to sit on the dented surface.
		// A sleeve or glove may sit this far into the protector before the arm moves (os.ArmContactOverlap, default none:
		// any overlap reads as a defect); ContactMarginCm more is kept clear, the collision shape being a little inside
		// the drawn shell.
		const float Overlap = FMath::Max(CVarArmContactOverlap.GetValueOnAnyThread(), 0.0f);
		const auto Push = [&](const FVector& P, float Radius) -> FVector
		{
			Radius += ContactMarginCm - Overlap;
			const FPlace At = Locate(P);
			const float Shell = Protector->RadiusAt(At.U, At.Theta);
			// Inside the shell (between the spine axis and its outer surface, where there is shell): straight out to
			// its surface plus the sleeve's radius, less the overlap allowed.
			if (Shell > 0.0f && At.Q > 0.001f && At.Q < Shell)
			{
				const float R = Shell - DentAt(At, Shell);
				const float Need = R + Radius - At.Q;
				return Need > 0.0f ? (Lateral * (At.X / At.Q) + Forward * (At.Y / At.Q)) * Need : FVector::ZeroVector;
			}
			// Outside it, or level with an edge or opening: away from the nearest point of the collision mesh (its edges,
			// rims and hem included) until the sleeve clears it.
			if (Protector->HasCollision())
			{
				FVector Nearest;
				if (!Protector->NearestOnSurface(FVector(At.X, At.Y, At.U), Nearest, Radius))
				{
					return FVector::ZeroVector;
				}
				const FVector Away = FVector(At.X, At.Y, At.U) - Nearest;
				const float Distance = static_cast<float>(Away.Size());
				if (Distance >= Radius || Distance < 0.001f)
				{
					return FVector::ZeroVector;
				}
				// Only out from the body, never up or down: an arm the clip holds across the trunk keeps its height and
				// slides out to the shell's surface (pushed up as well, a low forearm rode up the front of the shell).
				const FVector2D Flat(Away.X, Away.Y);
				const float FlatSize = static_cast<float>(Flat.Size());
				if (FlatSize < 0.001f)
				{
					return FVector::ZeroVector;
				}
				const float Need = FMath::Sqrt(FMath::Max(Radius * Radius - static_cast<float>(Away.Z * Away.Z), 0.0f)) - FlatSize;
				return Need > 0.0f ? (Lateral * (Flat.X / FlatSize) + Forward * (Flat.Y / FlatSize)) * Need : FVector::ZeroVector;
			}
			if (Shell <= 0.0f || At.Q < 0.001f || At.Q >= Shell + Radius || Radius <= 0.0f)
			{
				return FVector::ZeroVector;
			}
			return (Lateral * (At.X / At.Q) + Forward * (At.Y / At.Q)) * (Shell + Radius - At.Q);
		};

		for (int32 ArmSide = 0; ArmSide < 2; ++ArmSide)
		{
			const TCHAR* Side = ArmSide == 0 ? TEXT("l") : TEXT("r");
			const FCompactPoseBoneIndex Upper = Find(*FString::Printf(TEXT("upperarm_%s"), Side));
			const FCompactPoseBoneIndex Lower = Find(*FString::Printf(TEXT("lowerarm_%s"), Side));
			const FCompactPoseBoneIndex Hand = Find(*FString::Printf(TEXT("hand_%s"), Side));
			if (Upper == INDEX_NONE || Lower == INDEX_NONE || Hand == INDEX_NONE
				|| Bones.GetParentBoneIndex(Lower) != Upper || Bones.GetParentBoneIndex(Hand) != Lower)
			{
				continue;
			}
			const FCompactPoseBoneIndex Parent = Bones.GetParentBoneIndex(Upper);
			const FTransform ParentCS = Parent == INDEX_NONE ? FTransform::Identity : Component.GetComponentSpaceTransform(Parent);
			FTransform UpperCS = Component.GetComponentSpaceTransform(Upper);
			FTransform LowerCS = Component.GetComponentSpaceTransform(Lower);
			const FVector S = UpperCS.GetLocation();
			FVector E = LowerCS.GetLocation();
			FVector H = Component.GetComponentSpaceTransform(Hand).GetLocation();
			const FVector E0 = E, H0 = H;
			bool bMoved = false;
			// The glove reaches past the hand bone to the knuckles: where the clip has them from the hand, turning with the
			// forearm (the wrist keeps its local pose).
			const FCompactPoseBoneIndex Knuckle = Find(*FString::Printf(TEXT("middle_01_%s"), Side));
			const FVector KnuckleOffset = Knuckle == INDEX_NONE ? (H0 - E0).GetSafeNormal() * 8.0f
				: Component.GetComponentSpaceTransform(Knuckle).GetLocation() - H0;
			const auto KnuckleAt = [&](const FVector& EE, const FVector& HH)
			{
				return HH + FQuat::FindBetweenVectors(H0 - E0, HH - EE).RotateVector(KnuckleOffset);
			};
			// The neck, with the protector's shoulder straps and the jacket collar round it, from neck_01 up to the head: the
			// collision shape is the padded shell only, and a fist the clip holds on the collarbone sank into the strap.
			const FCompactPoseBoneIndex NeckBone = Find(TEXT("neck_01"));
			const FCompactPoseBoneIndex HeadBone = Find(TEXT("head"));
			const bool bNeck = NeckBone != INDEX_NONE && HeadBone != INDEX_NONE;
			const FVector NeckBase = bNeck ? Component.GetComponentSpaceTransform(NeckBone).GetLocation() : FVector::ZeroVector;
			const FVector NeckTop = bNeck ? Component.GetComponentSpaceTransform(HeadBone).GetLocation() : FVector::ZeroVector;
			const auto InNeck = [&](const FVector& P, float Radius)
			{
				if (!bNeck)
				{
					return 0.0f;
				}
				const FVector Closest = FMath::ClosestPointOnSegment(P, NeckBase, NeckTop);
				return FMath::Max(NeckClearCm + Radius - static_cast<float>(FVector::Dist(P, Closest)), 0.0f);
			};
			// Above the padded shell, up to the neck, the protector's shoulder straps and the jacket's collar lie over the
			// collarbones: the shell's collision shape stops at its top edge, and a fist on the collarbone sank into a strap.
			// Over the front half they are taken as solid out to the shell's radius at its top edge.
			float ShellTop = -1.0f;
			for (float U = 50.0f; U >= 0.0f; U -= 1.0f)
			{
				if (Protector->RadiusAt(U, UE_HALF_PI) > 0.0f)
				{
					ShellTop = U;
					break;
				}
			}
			const float CollarTop = bNeck ? static_cast<float>((NeckTop - Origin) | Up) : ShellTop + 15.0f;
			const auto OverCollar = [&](const FVector& P, float Radius)
			{
				const FPlace At = Locate(P);
				if (ShellTop < 0.0f || At.U <= ShellTop || At.U >= CollarTop || At.Y <= 0.0f)
				{
					return 0.0f;
				}
				const float Top = Protector->RadiusAt(ShellTop, At.Theta);
				return Top > 0.0f ? FMath::Max(Top + Radius - At.Q, 0.0f) : 0.0f;
			};
			// How far out the glove has to come to clear the protector and the neck, over the hand and on to the knuckles.
			const auto GloveDepth = [&](const FVector& EE, const FVector& HH)
			{
				const FVector K = KnuckleAt(EE, HH);
				const FVector M = HH + (K - HH) * 0.5f;
				return static_cast<float>(Push(HH, GloveSearchCm).Size() + Push(M, GloveSearchCm).Size()
					+ Push(K, KnuckleRadiusCm).Size()) + InNeck(HH, GloveSearchCm) + InNeck(M, GloveSearchCm) + InNeck(K, KnuckleRadiusCm)
					+ OverCollar(HH, GloveSearchCm) + OverCollar(M, GloveSearchCm) + OverCollar(K, KnuckleRadiusCm);
			};

			// Move the elbow and the hand straight out from the body (Push never moves up or down) until every point of the
			// sleeve and the glove clears the protector, keeping the shoulder where the clip has it and the bones their
			// lengths; then turn the upper arm and the forearm to reach them. A forearm held across the trunk slides out onto
			// the protector at the height the clip gives it.
			// In front of the trunk a forearm or glove comes off the protector forward (towards the opponent), at its
			// height: straight out from the spine it went sideways, and an elbow beside the body can only go sideways by
			// lifting, so the forearm rode up to the collarbones. Behind the chest's middle, the plain push.
			const auto PushForward = [&](const FVector& P, float Radius) -> FVector
			{
				const FVector InitialPush = Push(P, Radius);
				if (((P - Origin) | Forward) <= 0.0f || InitialPush.IsNearlyZero())
				{
					return InitialPush;
				}
				for (int32 Cm = 1; Cm <= 45; ++Cm)
				{
					if (Push(P + Forward * Cm, Radius).IsNearlyZero())
					{
						return Forward * Cm;
					}
				}
				return Forward * 45.0f;
			};
			const float UpperLength = static_cast<float>((E - S).Size());
			const float LowerLength = static_cast<float>((H - E).Size());
			const auto Bigger = [](const FVector& A, const FVector& B) { return B.SizeSquared() > A.SizeSquared() ? B : A; };
			// A forearm the clip holds across the front of the trunk, inside the protector, comes out level: the forearm and
			// glove move straight forward together (at their height) as far as it takes to clear the shell, and the elbow
			// follows by two-bone IK, bending toward where it would be moved forward as much. Pushed point by point and put
			// back on the bones' lengths from the shoulder, a forearm deep inside swung the whole arm up past the face (the
			// High guard's rear arm, the Roundhouse's guard arms). Whatever is left (the upper arm, the sides) the steps below
			// take care of.
			// Where the loose upper sleeve hangs: its underside droops well off the bone, down and in toward the body and a
			// little back (the deepest jacket vertex of a High guard's rear arm lay there, 16 cm off the bone three quarters of
			// the way to the elbow, against the shell's side opening).
			const FVector Inward = Lateral * (ArmSide == 0 ? 1.0f : -1.0f);
			const auto FoldAt = [&](const FVector& EE, const FVector&)
			{
				const FVector Bone = (EE - S).GetSafeNormal();
				FVector Hang = -Up + Inward * 0.6f - Forward * 0.5f;
				Hang = (Hang - Bone * (Hang | Bone)).GetSafeNormal();
				return S + (EE - S) * 0.75f + Hang * SleeveHangCm;
			};
			// The fold lies at the armhole's lower rim, beside the body: inside the rim it is under the shell, however near the
			// rim's inner face, and has to come out past it (Push moves a point away from the nearest surface, which there
			// is further in). Out from the spine, as far past the rim's nearest point (at about its height) as its thickness.
			const auto FoldPush = [&](const FVector& P) -> FVector
			{
				const FVector Plain = Push(P, SleeveFoldCm);
				const FPlace At = Locate(P);
				FVector Nearest;
				const float Reach = SleeveFoldCm + ContactMarginCm + 6.0f;
				if (!Protector->HasCollision() || At.Q < 0.001f
					|| !Protector->NearestOnSurface(FVector(At.X, At.Y, At.U), Nearest, Reach)
					|| FMath::Abs(Nearest.Z - At.U) > SleeveFoldCm + ContactMarginCm)
				{
					return Plain;
				}
				const float Rim = static_cast<float>(FVector2D(Nearest.X, Nearest.Y).Size());
				const float Need = Rim + SleeveFoldCm + ContactMarginCm - At.Q;
				const FVector Out = (Lateral * (At.X / At.Q) + Forward * (At.Y / At.Q)) * FMath::Max(Need, 0.0f);
				return Need > 0.0f ? Out : Plain;
			};
			// How deep into the protector the arm goes with the elbow at EE and the hand at HH (the upper arm from its middle).
			const auto Depth = [&](const FVector& EE, const FVector& HH)
			{
				float Sum = 0.0f;
				for (const float T : { 0.5f, 0.75f, 1.0f })
				{
					Sum += static_cast<float>(Push(S + (EE - S) * T, UpperRadius + ElbowDroopCm * T).Size());
				}
				Sum += static_cast<float>(FoldPush(FoldAt(EE, HH)).Size());
				for (const float T : { 0.15f, 0.35f, 0.55f, 0.75f, 0.9f })
				{
					Sum += static_cast<float>(Push(EE + (HH - EE) * T, LowerRadius).Size());
				}
				return Sum + GloveDepth(EE, HH);
			};
			// The elbow for the hand at HH, round the shoulder-to-hand line (the arm's bones keep their lengths): where the arm
			// clears the protector, then as low as it goes, then nearest where the clip had it. A fighter's fist stays at the
			// chin and the elbow comes down in front of the ribs; moved forward with the forearm, the fist at shoulder height
			// could only be reached with the elbow up beside it.
			// How far (cm) a point is inside the trunk: an ellipse as wide as the shell's sides and as deep as its front at
			// that height, front and back alike (the shell is open at the back, so behind the chest a point read as clear and
			// the search put the elbow inside the body).
			const auto InTrunk = [&](const FVector& P)
			{
				const FPlace At = Locate(P);
				// The sides from the shoulder joint (the shell has its armholes there), the depth from the shell's front.
				const float Side = FMath::Abs(static_cast<float>((S - Origin) | Lateral));
				const float Shell = Protector->RadiusAt(At.U, UE_HALF_PI);
				const float Front = Shell > 1.0f ? Shell : 14.0f;
				if (Side < 1.0f || At.Q < 0.001f)
				{
					return 0.0f;
				}
				const float Scale = FMath::Sqrt(FMath::Square(At.X / Side) + FMath::Square(At.Y / Front));
				return Scale < 1.0f ? At.Q * (1.0f / Scale - 1.0f) : 0.0f;
			};
			// How far (cm) an elbow is past where a shoulder takes it: more than 5 cm behind the shoulder, or more than 12 cm
			// in from it toward the other side (an elbow found behind the back, across the spine, read as clear of the shell).
			const FVector ArmOut = Lateral * (ArmSide == 0 ? -1.0f : 1.0f);
			const auto OutOfReach = [&](const FVector& P)
			{
				return FMath::Max(static_cast<float>((S - P) | Forward) - 5.0f, 0.0f)
					+ FMath::Max(static_cast<float>((S - P) | ArmOut) - 12.0f, 0.0f);
			};
			const auto BestElbow = [&](const FVector& HH, FVector& OutElbow, int32 Steps = 36)
			{
				const FVector ToHand = HH - S;
				const float Dist = FMath::Clamp(static_cast<float>(ToHand.Size()), 0.01f, (UpperLength + LowerLength) * 0.999f);
				const FVector Along = ToHand.GetSafeNormal();
				const float CosA = FMath::Clamp((UpperLength * UpperLength + Dist * Dist - LowerLength * LowerLength) / (2.0f * UpperLength * Dist), -1.0f, 1.0f);
				const FVector Centre = S + Along * (UpperLength * CosA);
				const float Radius = UpperLength * FMath::Sqrt(1.0f - CosA * CosA);
				FVector U1 = (E0 - S) - Along * ((E0 - S) | Along);
				U1 = U1.IsNearlyZero() ? (-Up - Along * (-Up | Along)).GetSafeNormal() : U1.GetSafeNormal();
				const FVector U2 = FVector::CrossProduct(Along, U1);
				const FVector ReachableHand = S + Along * Dist;
				float Best = TNumericLimits<float>::Max(), BestDepth = 0.0f;
				for (int32 Step = 0; Step < Steps; ++Step)
				{
					const float Angle = 2.0f * UE_PI * Step / Steps;
					const FVector P = Centre + (U1 * FMath::Cos(Angle) + U2 * FMath::Sin(Angle)) * Radius;
					// Depth and trunk penalties only add cost. Skip the mesh samples when the
					// elbow's height, displacement and shoulder reach already rule it out.
					const float ReachPenalty = OutOfReach(P);
					const float HeightCost = static_cast<float>((P - Origin) | Up) * 0.5f;
					const float DisplacementCost = static_cast<float>((P - E0).Size()) * 0.2f;
					if (ReachPenalty * 100.0f + HeightCost + DisplacementCost >= Best)
					{
						continue;
					}
					const float Trunk = InTrunk(P), UpperTrunk = InTrunk(S + (P - S) * 0.75f);
					if ((Trunk + UpperTrunk + ReachPenalty) * 100.0f + HeightCost + DisplacementCost >= Best)
					{
						continue;
					}
					const float D = Depth(P, ReachableHand) + Trunk + UpperTrunk + ReachPenalty;
					const float Cost = D * 100.0f + HeightCost + DisplacementCost;
					if (Cost < Best)
					{
						Best = Cost;
						BestDepth = D;
						OutElbow = P;
					}
				}
				return BestDepth;
			};
			// An arm in front of the trunk that goes into the protector: the fist moves (forward, out to its own side, up)
			// only as far as lets the arm clear the shell with the elbow low. Kept where the clip holds it, the rear fist at
			// the chin could only clear with the elbow up level with the shoulder: a fighter's High guard has the fist by
			// the cheek and the elbow down at the side of the protector. Scored: clear first, then the elbow low, then the
			// fist moved least (up costs most: it lifts the guard toward the eyes). A coarse grid, then a fine one round its
			// best; a fist whose glove alone still goes in is passed over before the elbow is searched for.
			bool bSolved = false;
			// An arm hanging down (attention, the bow, joon-bi: the hand well below the protector's hem, the elbow below the
			// shoulder) lies along the protector's side. The guard's fist search below took a bow's hand on the thigh for a
			// fist in front of the trunk and threw it forward and out, the elbow bent up beside the body (chicken wings).
			// Here the whole arm, its bend as the clip has it, swings out sideways about the shoulder only as far as clears
			// the shell (at most ArmHangSwingMaxDegrees; the steps below take whatever is left).
			const bool bHanging = Locate(H).U < HemU - UOpenStanceFighterAnimInstance::ArmHangBelowHemCm && ((E - S) | Up) < 0.0f;
			// A hanging sleeve falls along the arm: no droop at the elbow and no fold hanging in toward the body (those are
			// a raised arm's; counted here they asked for 30+ degrees of swing and the arms stood out like a scarecrow's).
			// The upper arm from three quarters down: above that it lies in the armhole, where it always reads as touching.
			const auto HangDepth = [&](const FVector& EE, const FVector& HH)
			{
				float Sum = 0.0f;
				for (const float T : { 0.75f, 1.0f })
				{
					Sum += static_cast<float>(Push(S + (EE - S) * T, UpperRadius).Size());
				}
				for (const float T : { 0.15f, 0.35f, 0.55f, 0.75f, 0.9f })
				{
					Sum += static_cast<float>(Push(EE + (HH - EE) * T, LowerRadius).Size());
				}
				return Sum + GloveDepth(EE, HH);
			};
			if (bHanging && HangDepth(E, H) > 0.05f)
			{
				const FVector Outward = Lateral * (ArmSide == 0 ? -1.0f : 1.0f);
				const float Sign = (FQuat(Forward, 0.1f).RotateVector(-Up) | Outward) > 0.0f ? 1.0f : -1.0f;
				FVector SwungE = E, SwungH = H;
				int32 Degrees = 1;
				for (; Degrees <= UOpenStanceFighterAnimInstance::ArmHangSwingMaxDegrees; ++Degrees)
				{
					const FQuat Swing(Forward, Sign * FMath::DegreesToRadians(static_cast<float>(Degrees)));
					SwungE = S + Swing.RotateVector(E - S);
					SwungH = S + Swing.RotateVector(H - S);
					if (HangDepth(SwungE, SwungH) < 0.05f)
					{
						break;
					}
				}
				if (CVarArmContactDebug.GetValueOnAnyThread() != 0)
				{
					FString Parts;
					for (const float T : { 0.5f, 0.75f, 1.0f })
					{
						Parts += FString::Printf(TEXT(" u%.2f=%.1f"), T, Push(S + (SwungE - S) * T, UpperRadius).Size());
					}
					for (const float T : { 0.15f, 0.35f, 0.55f, 0.75f, 0.9f })
					{
						Parts += FString::Printf(TEXT(" f%.2f=%.1f"), T, Push(SwungE + (SwungH - SwungE) * T, LowerRadius).Size());
					}
					UE_LOG(LogTemp, Warning, TEXT("ArmContact %s: hanging, swung %d deg (hem %.0f cm, hand at %.0f cm) left%s glove=%.1f"), Side,
						FMath::Min(Degrees, UOpenStanceFighterAnimInstance::ArmHangSwingMaxDegrees), HemU, Locate(H).U, *Parts, GloveDepth(SwungE, SwungH));
				}
				E = SwungE;
				H = SwungH;
				bMoved = bSolved = true;
			}
			if (!bHanging && ((H - Origin) | Forward) > 0.0f && Depth(E, H) > 0.05f)
			{
				const FVector Outward = Lateral * (ArmSide == 0 ? -1.0f : 1.0f);
				float Best = TNumericLimits<float>::Max();
				FVector BestE = E, BestH = H, BestOffset = FVector::ZeroVector;
				const auto Try = [&](const FVector& Offset, int32 ElbowSteps)
				{
					if (Offset.X < 0.0f || Offset.Y < 0.0f || Offset.Z < 0.0f || Offset.X > 30.0f || Offset.Y > 28.0f || Offset.Z > 14.0f)
					{
						return;
					}
					const FVector TryHand = H + Forward * Offset.X + Outward * Offset.Y + Up * Offset.Z;
					const float MoveCost = Offset.X * 0.3f + Offset.Y * 0.5f + Offset.Z * 0.9f;
					const float InitialGloveDepth = GloveDepth(E, TryHand);
					if (InitialGloveDepth > 0.05f && MoveCost + 100.0f * InitialGloveDepth > Best)
					{
						return;
					}
					FVector Elbow = E;
					const float D = BestElbow(TryHand, Elbow, ElbowSteps);
					const float Cost = D * 100.0f + static_cast<float>((Elbow - Origin) | Up) * 1.5f + MoveCost;
					if (Cost < Best)
					{
						Best = Cost;
						BestE = Elbow;
						BestH = TryHand;
						BestOffset = Offset;
					}
				};
				// Last frame's fist first (the guard holds still, the search need not start over): a 4 cm step round it, and the
				// whole coarse grid only when nothing there clears the shell.
				if (bFistKept[ArmSide])
				{
					for (float X = -4.0f; X <= 4.0f; X += 4.0f)
					{
						for (float Y = -4.0f; Y <= 4.0f; Y += 4.0f)
						{
							for (float Z = -4.0f; Z <= 4.0f; Z += 4.0f)
							{
								Try(FistOffset[ArmSide] + FVector(X, Y, Z), 12);
							}
						}
					}
				}
				if (!bFistKept[ArmSide] || Best == TNumericLimits<float>::Max() || Depth(BestE, BestH) >= 0.05f)
				{
					Best = TNumericLimits<float>::Max();
					for (float X = 0.0f; X <= 30.0f; X += 6.0f)
					{
						for (float Y = 0.0f; Y <= 24.0f; Y += 6.0f)
						{
							for (float Z = 0.0f; Z <= 12.0f; Z += 6.0f)
							{
								Try(FVector(X, Y, Z), 12);
							}
						}
					}
				}
				if (CVarArmContactDebug.GetValueOnAnyThread() != 0)
				{
					// The coarse grid's depths at the clip's height (forward x out): what keeps the fist from the chin.
					FString Grid;
					for (float X = 0.0f; X <= 30.0f; X += 6.0f)
					{
						Grid += FString::Printf(TEXT(" |f%.0f"), X);
						for (float Y = 0.0f; Y <= 24.0f; Y += 6.0f)
						{
							const FVector TryHand = H + Forward * X + Outward * Y;
							FVector Elbow = E;
							const float D = BestElbow(TryHand, Elbow, 12);
							Grid += FString::Printf(TEXT(" %.1f/g%.1f/n%.1f/c%.1f"), D, GloveDepth(Elbow, TryHand),
								InNeck(TryHand, GloveRadiusCm), OverCollar(TryHand, GloveRadiusCm));
						}
					}
					UE_LOG(LogTemp, Warning, TEXT("ArmContact %s: grid (depth/glove/neck/collar)%s"), Side, *Grid);
				}
				const FVector Coarse = BestOffset;
				Best = TNumericLimits<float>::Max();
				for (float X = -2.0f; X <= 2.0f; X += 2.0f)
				{
					for (float Y = -2.0f; Y <= 2.0f; Y += 2.0f)
					{
						for (float Z = -2.0f; Z <= 2.0f; Z += 2.0f)
						{
							Try(Coarse + FVector(X, Y, Z), 24);
						}
					}
				}
				if (CVarArmContactDebug.GetValueOnAnyThread() != 0)
				{
					// Which part of the best candidate still goes into the protector, sample by sample.
					FString Parts;
					for (const float T : { 0.5f, 0.75f, 1.0f })
					{
						Parts += FString::Printf(TEXT(" u%.2f=%.1f"), T, Push(S + (BestE - S) * T, UpperRadius).Size());
					}
					for (const float T : { 0.15f, 0.35f, 0.55f, 0.75f, 0.9f })
					{
						Parts += FString::Printf(TEXT(" f%.2f=%.1f"), T, Push(BestE + (BestH - BestE) * T, LowerRadius).Size());
					}
					{
						const FVector Fold = FoldAt(BestE, BestH) - Origin;
						Parts += FString::Printf(TEXT(" fold (lat %.0f fwd %.0f up %.0f)=%.1f"), Fold | Lateral, Fold | Forward, Fold | Up,
							FoldPush(FoldAt(BestE, BestH)).Size());
					}
					Parts += FString::Printf(TEXT(" trunk e=%.1f u=%.1f reach %.1f"), InTrunk(BestE), InTrunk(S + (BestE - S) * 0.75f), OutOfReach(BestE));
					Parts += FString::Printf(TEXT(" glove=%.1f offset fwd %.0f out %.0f up %.0f"), GloveDepth(BestE, BestH), BestOffset.X, BestOffset.Y, BestOffset.Z);
					const auto Torso = [&](const FVector& P) { const FVector D = P - Origin; return FString::Printf(TEXT("(lat %.0f fwd %.0f up %.0f)"), D | Lateral, D | Forward, D | Up); };
					UE_LOG(LogTemp, Warning, TEXT("ArmContact %s: best fist: shoulder %s elbow %s hand %s depth%s"), Side, *Torso(S), *Torso(BestE), *Torso(BestH), *Parts);
				}
				if (Depth(BestE, BestH) < 0.05f)
				{
					E = BestE;
					H = BestH;
					bMoved = bSolved = true;
				}
				FistOffset[ArmSide] = BestOffset;
			}
			bFistKept[ArmSide] = bSolved && !bHanging;
			if (!bSolved && ((H - Origin) | Forward) > 0.0f)
			{
				const auto ForearmClear = [&](float Cm)
				{
					const FVector Shift = Forward * Cm;
					for (const float T : { 0.15f, 0.35f, 0.55f, 0.75f, 0.9f, 1.0f, 1.2f })
					{
						if (!Push(E + (H - E) * T + Shift, T >= 1.0f ? GloveRadiusCm : LowerRadius).IsNearlyZero(0.05))
						{
							return false;
						}
					}
					return true;
				};
				int32 Out = 0;
				while (Out < 45 && !ForearmClear(static_cast<float>(Out)))
				{
					++Out;
				}
				if (CVarArmContactDebug.GetValueOnAnyThread() != 0)
				{
					const auto Torso = [&](const FVector& P) { const FVector D = P - Origin; return FString::Printf(TEXT("(lat %.0f fwd %.0f up %.0f)"), D | Lateral, D | Forward, D | Up); };
					UE_LOG(LogTemp, Warning, TEXT("ArmContact %s: elbow %s hand %s level push %d cm"), Side, *Torso(E), *Torso(H), Out);
				}
				if (Out > 0)
				{
					FVector Target = H + Forward * static_cast<float>(Out);
					const float Reach = (UpperLength + LowerLength) * 0.999f;
					FVector ToTarget = Target - S;
					if (ToTarget.Size() > Reach)
					{
						Target = S + ToTarget.GetSafeNormal() * Reach;
						ToTarget = Target - S;
					}
					const float D = FMath::Max(static_cast<float>(ToTarget.Size()), 0.01f);
					const FVector Along = ToTarget / D;
					const float CosA = FMath::Clamp((UpperLength * UpperLength + D * D - LowerLength * LowerLength) / (2.0f * UpperLength * D), -1.0f, 1.0f);
					FVector Bend = (E + Forward * static_cast<float>(Out)) - S;
					Bend -= Along * (Bend | Along);
					Bend = Bend.IsNearlyZero() ? -Up : Bend.GetSafeNormal();
					E = S + Along * (UpperLength * CosA) + Bend * (UpperLength * FMath::Sqrt(1.0f - CosA * CosA));
					H = Target;
					FVector Elbow = E;
					BestElbow(H, Elbow);
					E = Elbow;
					bMoved = true;
				}
			}
			// (a hanging arm has had its swing: these steps, made for guards, bent its elbow out from the side)
			for (int32 Step = 0; Step < (bHanging ? 0 : ContactSteps); ++Step)
			{
				FVector ToElbow = FVector::ZeroVector, ToHand = FVector::ZeroVector;
				// The upper arm from its middle down: by the shoulder it lies in the protector's armhole and under the strap,
				// where it always reads as touching, and its push, scaled up 3.3 times to move the elbow, lifted the elbow
				// level with the shoulder (the High guard's rear fist stood up past the face). In front of the trunk it comes
				// off forward, as the forearm does.
				for (const float T : { 0.5f, 0.75f, 1.0f })
				{
					ToElbow = Bigger(ToElbow, PushForward(S + (E - S) * T, UpperRadius + ElbowDroopCm * T) / T);
				}
				ToElbow = Bigger(ToElbow, FoldPush(FoldAt(E, H)) / 0.75f);
				for (const float T : { 0.0f, 0.15f, 0.35f, 0.55f, 0.75f, 0.9f, 1.0f })
				{
					const FVector D = PushForward(E + (H - E) * T, T >= 1.0f ? GloveRadiusCm : LowerRadius);
					ToElbow = Bigger(ToElbow, D * FMath::Max(1.0f - T, 0.0f));
					ToHand = Bigger(ToHand, D * FMath::Min(T, 1.0f));
				}
				{
					const FVector K = KnuckleAt(E, H);
					ToHand = Bigger(ToHand, PushForward(H + (K - H) * 0.5f, GloveRadiusCm));
					ToHand = Bigger(ToHand, PushForward(K, KnuckleRadiusCm));
				}
				if (ToElbow.SizeSquared() < 1e-3f && ToHand.SizeSquared() < 1e-3f)
				{
					break;
				}
				const FVector NewE = S + (E + ToElbow * 1.1f - S).GetSafeNormal() * UpperLength;
				const FVector NewH = NewE + (H + (NewE - E) + ToHand * 1.1f - NewE).GetSafeNormal() * LowerLength;
				E = NewE;
				H = NewH;
				bMoved = true;
			}
			if (CVarArmContactDebug.GetValueOnAnyThread() != 0)
			{
				const auto Torso = [&](const FVector& P) { const FVector D = P - Origin; return FString::Printf(TEXT("(lat %.0f fwd %.0f up %.0f)"), D | Lateral, D | Forward, D | Up); };
				UE_LOG(LogTemp, Warning, TEXT("ArmContact %s: from elbow %s hand %s to elbow %s hand %s fold %s=%.1f"), Side, *Torso(E0), *Torso(H0), *Torso(E), *Torso(H),
					*Torso(FoldAt(E, H)), FoldPush(FoldAt(E, H)).Size());
			}
			// The turns ease toward what this frame needs (ArmContactEaseSeconds) instead of jumping to it: the push changes
			// all at once where an arm crosses the protector's hem or an edge (the bow's hands sliding down past the hem
			// stepped 27 cm in a frame).
			FQuat TargetUpper = FQuat::Identity, TargetLower = FQuat::Identity;
			if (bMoved)
			{
				TargetUpper = FQuat::FindBetweenVectors(E0 - S, E - S);
				TargetLower = FQuat::FindBetweenVectors(TargetUpper.RotateVector(H0 - E0), H - E);
			}
			const float Ease = bArmTurnsStarted ? 1.0f - FMath::Exp(-FMath::Max(DeltaTime, 0.0f) / UOpenStanceFighterAnimInstance::ArmContactEaseSeconds) : 1.0f;
			// And no faster than ArmContactMaxDegreesPerSecond: a target that is somewhere else for one frame (the fist search
			// settling on another pose, then back) still swung a heavy build's elbow 8 cm sideways in a frame, eased.
			const float MaxStep = bArmTurnsStarted
				? FMath::DegreesToRadians(UOpenStanceFighterAnimInstance::ArmContactMaxDegreesPerSecond) * FMath::Max(DeltaTime, 0.0f)
				: UE_PI;
			const auto EaseTurn = [&](const FQuat& Current, const FQuat& Target)
			{
				FQuat Next = FQuat::Slerp(Current, Target, Ease).GetNormalized();
				const float Step = static_cast<float>(Current.AngularDistance(Next));
				if (Step > MaxStep && Step > UE_SMALL_NUMBER)
				{
					Next = FQuat::Slerp(Current, Next, MaxStep / Step).GetNormalized();
				}
				return Next;
			};
			ArmUpperTurn[ArmSide] = EaseTurn(ArmUpperTurn[ArmSide], TargetUpper);
			ArmLowerTurn[ArmSide] = EaseTurn(ArmLowerTurn[ArmSide], TargetLower);
			const FQuat UpperTurn = ArmUpperTurn[ArmSide], LowerTurn = ArmLowerTurn[ArmSide];
			bMoved = !UpperTurn.Equals(FQuat::Identity, 1e-5f) || !LowerTurn.Equals(FQuat::Identity, 1e-5f);
			if (bMoved)
			{
				UpperCS.SetRotation(UpperTurn * UpperCS.GetRotation());
				LowerCS.SetLocation(S + UpperTurn.RotateVector(E0 - S));
				LowerCS.SetRotation(LowerTurn * UpperTurn * LowerCS.GetRotation());
			}
			if (bMoved)
			{
				// Only the upper arm and forearm turn; everything below them keeps its local pose.
				UpperCS.NormalizeRotation();
				LowerCS.NormalizeRotation();
				Output.Pose[Upper] = UpperCS.GetRelativeTransform(ParentCS);
				Output.Pose[Lower] = LowerCS.GetRelativeTransform(UpperCS);
			}
		}
		bArmTurnsStarted = true;
	}

	UAnimSequenceBase* Clip = nullptr;
	UAnimSequenceBase* From = nullptr;
	const FOpenStanceProtectorProfile* Protector = nullptr;
	float ForwardSign = 1.0f;
	/** This evaluation's dent weights, in DentNames() order; the game thread puts them on the mesh. */
	float DentWeights[2 * DentRows * DentColumns] = {};
	/** This evaluation's jacket shoulder-fold corrective weights (left, right). */
	float FoldWeights[2] = {};
	float Time = 0.0f;
	float FromTime = 0.0f;
	float Alpha = 1.0f;
	float BreathPhase = 0.0f;
	float Blink = 0.0f;
	UAnimSequenceBase* LayerKick = nullptr;
	UAnimSequenceBase* LayerGuard = nullptr;
	float LayerGuardTime = 0.0f;
	bool bLayerOnlyAtEnds = false;
	/** The kick whose guard layer weight is being eased, and that weight as last shown. */
	const UAnimSequenceBase* EasedLayerKick = nullptr;
	float EasedLayerWeight = 1.0f;
	TArray<FTransform> Snapshot;
	float SnapshotWeight = 0.0f;
	/** The pose shown last frame, the clip it was, and the pose the current blend started from (by mesh bone). */
	TArray<FTransform> LastShown;
	TArray<FTransform> FromShown;
	const UAnimSequenceBase* LastClip = nullptr;
	/** The arms' contact turns as last applied (eased toward each frame's), and this update's time step. */
	FQuat ArmUpperTurn[2] = { FQuat::Identity, FQuat::Identity };
	FQuat ArmLowerTurn[2] = { FQuat::Identity, FQuat::Identity };
	bool bArmTurnsStarted = false;
	/** Where each arm's fist search settled last frame (forward, out, up of the clip's fist), when it did. */
	FVector FistOffset[2] = { FVector::ZeroVector, FVector::ZeroVector };
	bool bFistKept[2] = { false, false };
	/** The protector's front hem (cm along Up from spine_04), worked out once per profile (RestArmsOnProtector). */
	const FOpenStanceProtectorProfile* HemProfile = nullptr;
	float HemU = 0.0f;
	float DeltaTime = 1.0f / 60.0f;
	UAnimSequenceBase* ReachKick = nullptr;
	bool bReachLeftLeg = false;
	float ReachImpactTime = 0.0f;
	float ReachTargetCm = 0.0f;
	UOpenStanceFighterAnimInstance::FKickContact Contact;
	float GuardTuck = 0.0f;
	int32 GuardRearArm = -1;
	// The capture's own foot height at the impact, cached per kick
	const UAnimSequenceBase* ReachPunchClip = nullptr;
	float PunchImpactTime = 0.0f;
	FVector PunchTarget = FVector::ZeroVector;
	/** The punch's arm (0 left, 1 right, as the skeleton has it) and its glove at the impact in the capture, once per punch. */
	const UAnimSequenceBase* PunchPeakClip = nullptr;
	float PunchPeakTime = -1.0f;
	int32 PunchArm = 0;
	FVector PunchPeakGlove = FVector::ZeroVector;
	FVector PunchPeakSpine = FVector::ZeroVector;
	const UAnimSequenceBase* PeakClip = nullptr;
	float PeakTime = -1.0f;
	bool bPeakLeft = false;
	FVector PeakFoot = FVector::ZeroVector;
};

void UOpenStanceFighterAnimInstance::ShowClip(UAnimSequenceBase* Clip, float Time, float BlendSeconds)
{
	if (Clip != Current)
	{
		// Blend from what shows now (the proxy blends from the pose it last showed, so a change on top of an unfinished
		// blend starts from the half-blended pose).
		Previous = Current;
		PreviousTime = CurrentTime;
		Current = Clip;
		BlendElapsed = 0.0f;
		BlendDuration = Previous ? FMath::Max(BlendSeconds, 0.0f) : 0.0f;
	}
	CurrentTime = Clip ? FMath::Clamp(Time, 0.0f, Clip->GetPlayLength()) : 0.0f;
}

void UOpenStanceFighterAnimInstance::ShowGuardLayer(UAnimSequenceBase* Kick, UAnimSequenceBase* Guard, float GuardTime, bool bOnlyAtEnds)
{
	bLayerOnlyAtEnds = bOnlyAtEnds;
	LayerKick = Kick;
	LayerGuard = Kick ? Guard : nullptr;
	LayerGuardTime = LayerGuard ? FMath::Clamp(GuardTime, 0.0f, LayerGuard->GetPlayLength()) : 0.0f;
}

void UOpenStanceFighterAnimInstance::SetPoseSnapshot(const TArray<FTransform>& LocalPose, float BlendSeconds)
{
	Snapshot = LocalPose;
	SnapshotBlend = FMath::Max(BlendSeconds, 0.0f);
	SnapshotElapsed = 0.0f;
}

void UOpenStanceFighterAnimInstance::SetKickReach(UAnimSequenceBase* Kick, bool bLeftLeg, float ImpactTime, float TargetHeightCm)
{
	ReachKick = Kick;
	bReachLeftLeg = bLeftLeg;
	ReachImpactTime = Kick ? FMath::Clamp(ImpactTime, 0.0f, Kick->GetPlayLength()) : 0.0f;
	ReachTargetCm = TargetHeightCm;
}

void UOpenStanceFighterAnimInstance::SetPunchReach(UAnimSequenceBase* Punch, float ImpactTime, const FVector& Target)
{
	ReachPunch = Punch;
	PunchImpactTime = Punch ? FMath::Clamp(ImpactTime, 0.0f, Punch->GetPlayLength()) : 0.0f;
	PunchTarget = Target;
}

void UOpenStanceFighterAnimInstance::SetKickContact(const FKickContact& InContact)
{
	KickContact = InContact;
}

void UOpenStanceFighterAnimInstance::SetProtectorProfile(const FOpenStanceProtectorProfile* Profile)
{
	Protector = Profile;
	ForwardSign = 1.0f;
	const USkeletalMeshComponent* Body = GetSkelMeshComponent();
	const USkeletalMesh* Mesh = Body ? Body->GetSkeletalMeshAsset() : nullptr;
	if (!Profile || !Mesh)
	{
		return;
	}
	// The fighter faces the mesh's +Y at rest: pick the sign that makes Cross(Up, Lateral) point that way.
	const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
	const TArray<FTransform>& Local = Ref.GetRefBonePose();
	const auto At = [&Ref, &Local](const TCHAR* Name) -> FVector
	{
		int32 Bone = Ref.FindBoneIndex(FName(Name));
		if (Bone == INDEX_NONE)
		{
			return FVector::ZeroVector;
		}
		FTransform T = Local[Bone];
		for (int32 P = Ref.GetParentIndex(Bone); P != INDEX_NONE; P = Ref.GetParentIndex(P))
		{
			T = T * Local[P];
		}
		return T.GetLocation();
	};
	const FVector Up = (At(TEXT("spine_05")) - At(TEXT("spine_03"))).GetSafeNormal();
	FVector Lateral = At(TEXT("clavicle_r")) - At(TEXT("clavicle_l"));
	Lateral = (Lateral - Up * (Lateral | Up)).GetSafeNormal();
	ForwardSign = FVector::CrossProduct(Up, Lateral).Y >= 0.0 ? 1.0f : -1.0f;
}

void UOpenStanceFighterAnimInstance::SetProtectorBuild(const FString& Build)
{
	SetProtectorProfile(OpenStanceProtectorProfiles::Find(Build));
}

FAnimInstanceProxy* UOpenStanceFighterAnimInstance::CreateAnimInstanceProxy()
{
	return new FOpenStanceFighterAnimProxy(this);
}

void UOpenStanceFighterAnimInstance::DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy)
{
	delete InProxy;
}

void UOpenStanceFighterAnimInstance::NativePostEvaluateAnimation()
{
	Super::NativePostEvaluateAnimation();
	// The dents also go on the mesh as morph target values, which reach the protector whether or not the skeleton marks
	// the ArmPress curves as morph targets.
	USkeletalMeshComponent* Body = GetSkelMeshComponent();
	if (!Body)
	{
		return;
	}
	// The blink travels as pose curves (FOpenStanceFighterAnimProxy::Evaluate), which drive the head's morph targets.
	if (!Protector)
	{
		return;
	}
	const FOpenStanceFighterAnimProxy& Proxy = GetProxyOnGameThread<FOpenStanceFighterAnimProxy>();
	const TArray<FName>& Names = DentNames();
	static const FName FoldNames[2] = { FName(TEXT("ShoulderFold_l")), FName(TEXT("ShoulderFold_r")) };
	// The body (its jacket dents and folds) and, when the gear is its own asset, each piece following the body's pose:
	// the protector carries the same ArmPress morph targets.
	TArray<USkeletalMeshComponent*, TInlineAllocator<6>> Targets;
	Targets.Add(Body);
	for (USceneComponent* Child : Body->GetAttachChildren())
	{
		USkeletalMeshComponent* Part = Cast<USkeletalMeshComponent>(Child);
		if (Part && Part->LeaderPoseComponent.Get() == Body)
		{
			Targets.Add(Part);
		}
	}
	for (USkeletalMeshComponent* Target : Targets)
	{
		for (int32 Index = 0; Index < Names.Num(); ++Index)
		{
			Target->SetMorphTarget(Names[Index], Proxy.DentWeights[Index], false);
		}
		Target->SetMorphTarget(FoldNames[0], Proxy.FoldWeights[0], false);
		Target->SetMorphTarget(FoldNames[1], Proxy.FoldWeights[1], false);
	}
}

void UOpenStanceFighterAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	SnapshotElapsed += DeltaSeconds;
	Super::NativeUpdateAnimation(DeltaSeconds);
	// Life: each fighter breathes and blinks on its own clock (seeded from this instance, so two fighters never match).
	if (!bLifeSeeded)
	{
		// Fixed-seed recordings need the same breathing pose when only the camera changes.
		const uint32 Seed = FApp::bUseFixedSeed ? FCrc::StrCrc32(*GetPathName()) : GetUniqueID() * 7919u + 17u;
		LifeRandom.Initialize(static_cast<int32>(Seed));
		BreathPhase = LifeRandom.FRand();
		NextBlink = LifeRandom.FRandRange(0.3f, BlinkGapMax);
		bLifeSeeded = true;
	}
	LifeTime += DeltaSeconds;
	BreathPhase = FMath::Fmod(BreathPhase + DeltaSeconds * BreathsPerMinute / 60.0f, 1.0f);
	if (BlinkStart < 0.0f && LifeTime >= NextBlink)
	{
		BlinkStart = LifeTime;
	}
	BlinkWeight = 0.0f;
	if (BlinkStart >= 0.0f)
	{
		const float T = LifeTime - BlinkStart;
		if (T < BlinkClose)
		{
			BlinkWeight = T / BlinkClose;
		}
		else if (T < BlinkClose + BlinkHold)
		{
			BlinkWeight = 1.0f;
		}
		else if (T < BlinkClose + BlinkHold + BlinkOpen)
		{
			BlinkWeight = 1.0f - (T - BlinkClose - BlinkHold) / BlinkOpen;
		}
		else
		{
			BlinkStart = -1.0f;
			// One blink in six comes as a quick double.
			if (!bDoubleBlink && LifeRandom.FRand() < 1.0f / 6.0f)
			{
				bDoubleBlink = true;
				NextBlink = LifeTime + 0.12f;
			}
			else
			{
				bDoubleBlink = false;
				NextBlink = LifeTime + LifeRandom.FRandRange(BlinkGapMin, BlinkGapMax);
			}
		}
		BlinkWeight = BlinkWeight * BlinkWeight * (3.0f - 2.0f * BlinkWeight);
	}
	BlendElapsed += DeltaSeconds;
	if (BlendElapsed >= BlendDuration)
	{
		Previous = nullptr;
	}
	// The kick has gone (and blended out): its guard layer goes with it.
	if (LayerKick && Current != LayerKick && Previous != LayerKick)
	{
		LayerKick = nullptr;
		LayerGuard = nullptr;
	}
}
