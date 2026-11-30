#include "Combat/OpenStanceFighterAnimInstance.h"

#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimationPoseData.h"
#include "AnimationRuntime.h"
#include "BonePose.h"
#include "Combat/OpenStanceProtectorProfiles.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"

namespace
{
	// The jacket sleeve's whole measured radius is kept clear of the protector: neither gives, nothing passes through.
	constexpr float SleeveShare = 1.0f;
	// The gloved fist, around the hand bone and a little past it towards the knuckles.
	constexpr float GloveRadiusCm = 6.0f;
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
			FPoseContext Guard(Output);
			FAnimationPoseData GuardPose(Guard);
			LayerGuard->GetAnimationPose(GuardPose, FAnimExtractContext(static_cast<double>(LayerGuardTime)));
			BlendArms(Output.Pose, Guard.Pose, UOpenStanceFighterAnimInstance::GuardArmWeight);
		}
		if (From)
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
		if (Protector)
		{
			RestArmsOnProtector(Output);
		}
		return true;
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
		const auto Push = [&](const FVector& P, float Radius) -> FVector
		{
			const FPlace At = Locate(P);
			const float Shell = Protector->RadiusAt(At.U, At.Theta);
			// Inside the shell (between the spine axis and its outer surface, where there is shell): straight out to
			// its surface plus the sleeve's radius.
			if (Shell > 0.0f && At.Q > 0.001f && At.Q < Shell)
			{
				const float R = Shell - DentAt(At, Shell);
				return (Lateral * (At.X / At.Q) + Forward * (At.Y / At.Q)) * (R + Radius - At.Q);
			}
			// Outside it, or level with an edge or opening: away from the nearest point of the collision mesh (its edges,
			// rims and hem included) until the sleeve clears it.
			FVector Nearest;
			if (Protector->HasCollision() && Protector->NearestOnSurface(FVector(At.X, At.Y, At.U), Nearest))
			{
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
			if (Shell <= 0.0f || At.Q < 0.001f || At.Q >= Shell + Radius)
			{
				return FVector::ZeroVector;
			}
			return (Lateral * (At.X / At.Q) + Forward * (At.Y / At.Q)) * (Shell + Radius - At.Q);
		};

		for (const TCHAR* Side : { TEXT("l"), TEXT("r") })
		{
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

			// Move the elbow and the hand straight out from the body (Push never moves up or down) until every point of the
			// sleeve and the glove clears the protector, keeping the shoulder where the clip has it and the bones their
			// lengths; then turn the upper arm and the forearm to reach them. A forearm held across the trunk slides out onto
			// the protector at the height the clip gives it.
			// In front of the trunk a forearm or glove comes off the protector forward (towards the opponent), at its
			// height: straight out from the spine it went sideways, and an elbow beside the body can only go sideways by
			// lifting, so the forearm rode up to the collarbones. Behind the chest's middle, the plain push.
			const auto PushForward = [&](const FVector& P, float Radius) -> FVector
			{
				if (((P - Origin) | Forward) <= 0.0f || Push(P, Radius).IsNearlyZero())
				{
					return Push(P, Radius);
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
			for (int32 Step = 0; Step < ContactSteps; ++Step)
			{
				FVector ToElbow = FVector::ZeroVector, ToHand = FVector::ZeroVector;
				for (const float T : { 0.3f, 0.5f, 0.75f, 1.0f })
				{
					ToElbow = Bigger(ToElbow, Push(S + (E - S) * T, UpperRadius) / T);
				}
				for (const float T : { 0.0f, 0.15f, 0.35f, 0.55f, 0.75f, 0.9f, 1.0f, 1.2f })
				{
					const FVector D = PushForward(E + (H - E) * T, T >= 1.0f ? GloveRadiusCm : LowerRadius);
					ToElbow = Bigger(ToElbow, D * FMath::Max(1.0f - T, 0.0f));
					ToHand = Bigger(ToHand, D * FMath::Min(T, 1.0f));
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
			if (bMoved)
			{
				const FQuat UpperTurn = FQuat::FindBetweenVectors(E0 - S, E - S);
				UpperCS.SetRotation(UpperTurn * UpperCS.GetRotation());
				const FQuat LowerTurn = FQuat::FindBetweenVectors(UpperTurn.RotateVector(H0 - E0), H - E);
				LowerCS.SetLocation(E);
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
};

void UOpenStanceFighterAnimInstance::ShowClip(UAnimSequenceBase* Clip, float Time, float BlendSeconds)
{
	if (Clip != Current)
	{
		// Blend from the clip showing; one change on top of an unfinished blend starts from the newer clip.
		Previous = Current;
		PreviousTime = CurrentTime;
		Current = Clip;
		BlendElapsed = 0.0f;
		BlendDuration = Previous ? FMath::Max(BlendSeconds, 0.0f) : 0.0f;
	}
	CurrentTime = Clip ? FMath::Clamp(Time, 0.0f, Clip->GetPlayLength()) : 0.0f;
}

void UOpenStanceFighterAnimInstance::ShowGuardLayer(UAnimSequenceBase* Kick, UAnimSequenceBase* Guard, float GuardTime)
{
	LayerKick = Kick;
	LayerGuard = Kick ? Guard : nullptr;
	LayerGuardTime = LayerGuard ? FMath::Clamp(GuardTime, 0.0f, LayerGuard->GetPlayLength()) : 0.0f;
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
	Super::NativeUpdateAnimation(DeltaSeconds);
	// Life: each fighter breathes and blinks on its own clock (seeded from this instance, so two fighters never match).
	if (!bLifeSeeded)
	{
		LifeRandom.Initialize(static_cast<int32>(GetUniqueID() * 7919u + 17u));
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
