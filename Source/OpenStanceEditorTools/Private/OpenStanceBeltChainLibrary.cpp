#include "OpenStanceBeltChainLibrary.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/SkeletalMesh.h"
#include "UObject/Package.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/ConstraintInstance.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/PhysicsConstraintTemplate.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "ReferenceSkeleton.h"

namespace OpenStanceBelt
{
	/** Transform of a bone relative to its parent, from the reference pose. */
	static FTransform LocalRef(const FReferenceSkeleton& Ref, int32 Bone)
	{
		return Ref.GetRefBonePose()[Bone];
	}

	/** Capsule from the bone's origin towards a point given in the bone's own space. */
	static FKSphylElem MakeCapsule(const FVector& ToLocal, float RadiusCm)
	{
		const float Span = ToLocal.Size();
		FKSphylElem Capsule;
		Capsule.Radius = RadiusCm;
		Capsule.Length = FMath::Max(0.0f, Span - 2.0f * RadiusCm);
		Capsule.Center = ToLocal * 0.5f;
		// Sphyls lie along Z; turn Z onto the bone-to-target direction
		Capsule.Rotation = FQuat::FindBetweenNormals(FVector::ZAxisVector, ToLocal.GetSafeNormal()).Rotator();
		return Capsule;
	}

	/** Position of descendant-or-child bone `Target` in the space of `Bone` using reference poses. */
	static FVector PointInBoneSpace(const FReferenceSkeleton& Ref, int32 Bone, int32 Target)
	{
		FTransform Accum = FTransform::Identity;
		for (int32 Current = Target; Current != INDEX_NONE && Current != Bone; Current = Ref.GetParentIndex(Current))
		{
			Accum = Accum * LocalRef(Ref, Current);
		}
		return Accum.GetTranslation();
	}
}

UPhysicsAsset* UOpenStanceBeltChainLibrary::CreateEmptyPhysicsAsset(const FString& PackagePath, const FString& AssetName)
{
	const FString PackageName = PackagePath / AssetName;
	if (FPackageName::DoesPackageExist(PackageName))
	{
		return nullptr;
	}
	UPackage* Package = CreatePackage(*PackageName);
	UPhysicsAsset* Asset = NewObject<UPhysicsAsset>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
	if (Asset)
	{
		FAssetRegistryModule::AssetCreated(Asset);
		Package->MarkPackageDirty();
	}
	return Asset;
}

TArray<FString> UOpenStanceBeltChainLibrary::ListBones(USkeletalMesh* Mesh)
{
	TArray<FString> Result;
	if (!Mesh)
	{
		return Result;
	}
	const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
	TArray<FTransform> ComponentSpace;
	ComponentSpace.SetNum(Ref.GetNum());
	for (int32 i = 0; i < Ref.GetNum(); ++i)
	{
		const int32 Parent = Ref.GetParentIndex(i);
		ComponentSpace[i] = Parent == INDEX_NONE ? Ref.GetRefBonePose()[i] : Ref.GetRefBonePose()[i] * ComponentSpace[Parent];
		const FVector P = ComponentSpace[i].GetTranslation();
		Result.Add(FString::Printf(TEXT("%s|%s|%.3f|%.3f|%.3f"), *Ref.GetBoneName(i).ToString(),
			Parent == INDEX_NONE ? TEXT("") : *Ref.GetBoneName(Parent).ToString(), P.X, P.Y, P.Z));
	}
	return Result;
}

TArray<FName> UOpenStanceBeltChainLibrary::FindChainBones(USkeletalMesh* Mesh, const FString& ChainPrefix)
{
	TArray<FName> Result;
	if (!Mesh)
	{
		return Result;
	}
	const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
	for (int32 i = 0; i < Ref.GetNum(); ++i)
	{
		if (Ref.GetBoneName(i).ToString().StartsWith(ChainPrefix))
		{
			Result.Add(Ref.GetBoneName(i));
		}
	}
	return Result;
}

FString UOpenStanceBeltChainLibrary::BuildBeltChainPhysicsAsset(USkeletalMesh* Mesh, UPhysicsAsset* PhysicsAsset,
	const TArray<FName>& BodyBones, const TArray<FName>& AimBones, const TArray<float>& BodyRadii,
	const FString& ChainPrefix, float ChainRadius, float ChainMassKg, float SwingLimitDeg,
	float LinearDamping, float AngularDamping)
{
	if (!Mesh || !PhysicsAsset)
	{
		return TEXT("ERROR: mesh or physics asset missing");
	}
	if (BodyBones.Num() != AimBones.Num() || BodyBones.Num() != BodyRadii.Num())
	{
		return TEXT("ERROR: BodyBones, AimBones and BodyRadii must be the same length");
	}
	const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
	const TArray<FName> Chain = FindChainBones(Mesh, ChainPrefix);
	if (Chain.IsEmpty())
	{
		return FString::Printf(TEXT("ERROR: no bones start with %s"), *ChainPrefix);
	}

	PhysicsAsset->Modify();
	PhysicsAsset->SkeletalBodySetups.Empty();
	PhysicsAsset->ConstraintSetup.Empty();
	PhysicsAsset->CollisionDisableTable.Empty();

	auto AddBody = [&](FName Bone, const FKSphylElem& Capsule, bool bSimulated, float MassKg) -> int32
	{
		USkeletalBodySetup* Body = NewObject<USkeletalBodySetup>(PhysicsAsset, NAME_None, RF_Transactional);
		Body->BoneName = Bone;
		Body->CollisionTraceFlag = CTF_UseSimpleAsComplex;
		Body->AggGeom.SphylElems.Add(Capsule);
		Body->DefaultInstance.SetObjectType(ECC_PhysicsBody);
		Body->DefaultInstance.SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Body->PhysicsType = bSimulated ? EPhysicsType::PhysType_Default : EPhysicsType::PhysType_Kinematic;
		Body->DefaultInstance.LinearDamping = LinearDamping;
		Body->DefaultInstance.AngularDamping = AngularDamping;
		if (bSimulated)
		{
			Body->DefaultInstance.bOverrideMass = true;
			Body->DefaultInstance.SetMassOverride(MassKg, true);
		}
		return PhysicsAsset->SkeletalBodySetups.Add(Body);
	};

	// kinematic body capsules the tails collide with
	int32 BodyCount = 0;
	for (int32 i = 0; i < BodyBones.Num(); ++i)
	{
		const int32 Bone = Ref.FindBoneIndex(BodyBones[i]);
		const int32 Aim = Ref.FindBoneIndex(AimBones[i]);
		if (Bone == INDEX_NONE || Aim == INDEX_NONE)
		{
			return FString::Printf(TEXT("ERROR: bone %s or %s not in the mesh"), *BodyBones[i].ToString(), *AimBones[i].ToString());
		}
		AddBody(BodyBones[i], OpenStanceBelt::MakeCapsule(OpenStanceBelt::PointInBoneSpace(Ref, Bone, Aim), BodyRadii[i]), false, 0.0f);
		++BodyCount;
	}

	// simulated chain capsules, each running towards its child (the last one reuses the previous direction)
	TArray<int32> ChainBodyIndex;
	TMap<FName, FVector> ChainDirection; // bone-space direction towards the next link
	FVector LastDirection = FVector(0, 1, 0) * 3.0f;
	for (const FName& Name : Chain)
	{
		const int32 Bone = Ref.FindBoneIndex(Name);
		int32 Child = INDEX_NONE;
		for (int32 j = 0; j < Ref.GetNum(); ++j)
		{
			if (Ref.GetParentIndex(j) == Bone && Chain.Contains(Ref.GetBoneName(j)))
			{
				Child = j;
				break;
			}
		}
		const FVector To = Child != INDEX_NONE ? OpenStanceBelt::PointInBoneSpace(Ref, Bone, Child) : LastDirection;
		LastDirection = To;
		ChainDirection.Add(Name, To);
		ChainBodyIndex.Add(AddBody(Name, OpenStanceBelt::MakeCapsule(To, ChainRadius), true, ChainMassKg));
	}

	PhysicsAsset->UpdateBodySetupIndexMap();
	// ball joints: each chain bone to its parent bone (pelvis for the first link)
	int32 Joints = 0;
	for (const FName& Name : Chain)
	{
		const int32 Bone = Ref.FindBoneIndex(Name);
		const FName ParentName = Ref.GetBoneName(Ref.GetParentIndex(Bone));
		if (PhysicsAsset->FindBodyIndex(ParentName) == INDEX_NONE)
		{
			// first link's parent (pelvis) must exist as a body; a missing one is a setup error
			return FString::Printf(TEXT("ERROR: parent %s of %s has no body; add it to BodyBones"), *ParentName.ToString(), *Name.ToString());
		}
		UPhysicsConstraintTemplate* Joint = NewObject<UPhysicsConstraintTemplate>(PhysicsAsset, NAME_None, RF_Transactional);
		FConstraintInstance& Instance = Joint->DefaultInstance;
		Instance.ConstraintBone1 = Name;       // child
		Instance.ConstraintBone2 = ParentName; // parent
		Instance.SetDisableCollision(true);
		Instance.SetLinearXLimit(LCM_Locked, 0);
		Instance.SetLinearYLimit(LCM_Locked, 0);
		Instance.SetLinearZLimit(LCM_Locked, 0);
		Instance.SetAngularSwing1Limit(ACM_Limited, SwingLimitDeg);
		Instance.SetAngularSwing2Limit(ACM_Limited, SwingLimitDeg);
		Instance.SetAngularTwistLimit(ACM_Locked, 0.0f);
		// frames: the constraint's X axis is its twist axis, so turn X onto the link's own direction in the child
		// frame; the parent frame is the same frame placed through the child's reference transform
		const FQuat AlignX = FQuat::FindBetweenNormals(FVector::XAxisVector, ChainDirection[Name].GetSafeNormal());
		const FTransform ChildFrame(AlignX);
		Instance.SetRefFrame(EConstraintFrame::Frame1, ChildFrame);
		Instance.SetRefFrame(EConstraintFrame::Frame2, ChildFrame * OpenStanceBelt::LocalRef(Ref, Bone));
		// the runtime takes its limits from the template's default profile (and saving overwrites the instance's
		// profile with it), so copy the settings there or they are silently lost
		Joint->SetDefaultProfile(Instance);
		PhysicsAsset->ConstraintSetup.Add(Joint);
		++Joints;
	}

	PhysicsAsset->UpdateBodySetupIndexMap();
	PhysicsAsset->UpdateBoundsBodiesArray();
	// tails touch only the body: no collision between any two chain bodies
	for (int32 a = 0; a < ChainBodyIndex.Num(); ++a)
	{
		for (int32 b = a + 1; b < ChainBodyIndex.Num(); ++b)
		{
			PhysicsAsset->DisableCollision(ChainBodyIndex[a], ChainBodyIndex[b]);
		}
	}
	PhysicsAsset->SetPreviewMesh(Mesh);
	Mesh->SetPhysicsAsset(PhysicsAsset);
	PhysicsAsset->MarkPackageDirty();
	Mesh->MarkPackageDirty();
	return FString::Printf(TEXT("%d collision bodies, %d chain bodies, %d joints"), BodyCount, Chain.Num(), Joints);
}


namespace OpenStanceRagdoll
{
	/** Component-space reference transform of a bone. */
	static FTransform RefCS(const FReferenceSkeleton& Ref, int32 Bone)
	{
		FTransform T = FTransform::Identity;
		for (int32 Current = Bone; Current != INDEX_NONE; Current = Ref.GetParentIndex(Current))
		{
			T = T * Ref.GetRefBonePose()[Current];
		}
		return T;
	}

	struct FBodySpec
	{
		const TCHAR* Bone;
		const TCHAR* Aim;      // the capsule runs from Bone toward Aim (a descendant)
		float RadiusCm;        // at 175 cm
		float AimShare;        // how far toward Aim (1: all the way)
	};

	struct FJointSpec
	{
		const TCHAR* Child;
		const TCHAR* Parent;
		float Swing1, Swing2, Twist;   // degrees (a hinge: Swing1 is its whole bend, Swing2 its side play)
		int32 Hinge;                   // 0 cone; +1 the child's end swings forward (+Y) as it bends (elbow); -1 back (knee)
	};
}

FString UOpenStanceBeltChainLibrary::BuildFighterRagdoll(USkeletalMesh* Mesh, UPhysicsAsset* PhysicsAsset)
{
	using namespace OpenStanceRagdoll;
	if (!Mesh || !PhysicsAsset)
	{
		return TEXT("ERROR: mesh or physics asset missing");
	}
	const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
	const int32 HeadBone = Ref.FindBoneIndex(TEXT("head"));
	const int32 BallBone = Ref.FindBoneIndex(TEXT("ball_l"));
	if (HeadBone == INDEX_NONE || BallBone == INDEX_NONE)
	{
		return TEXT("ERROR: not a MetaHuman body skeleton (no head or ball_l)");
	}
	// Sizes scale with the body: its height from the floor to the top of the head bone, + the skull above it.
	const float Height = static_cast<float>(RefCS(Ref, HeadBone).GetLocation().Z) + 12.0f;
	const float S = Height / 175.0f;

	static const FBodySpec Bodies[] = {
		{ TEXT("pelvis"), TEXT("spine_02"), 12.0f, 1.0f },
		{ TEXT("spine_03"), TEXT("neck_01"), 13.0f, 0.85f },
		{ TEXT("head"), TEXT("head"), 10.5f, 0.0f },
		{ TEXT("upperarm_l"), TEXT("lowerarm_l"), 5.0f, 1.0f },
		{ TEXT("upperarm_r"), TEXT("lowerarm_r"), 5.0f, 1.0f },
		{ TEXT("lowerarm_l"), TEXT("hand_l"), 4.2f, 1.0f },
		{ TEXT("lowerarm_r"), TEXT("hand_r"), 4.2f, 1.0f },
		{ TEXT("hand_l"), TEXT("middle_01_l"), 4.0f, 1.3f },
		{ TEXT("hand_r"), TEXT("middle_01_r"), 4.0f, 1.3f },
		{ TEXT("thigh_l"), TEXT("calf_l"), 7.5f, 1.0f },
		{ TEXT("thigh_r"), TEXT("calf_r"), 7.5f, 1.0f },
		{ TEXT("calf_l"), TEXT("foot_l"), 5.5f, 1.0f },
		{ TEXT("calf_r"), TEXT("foot_r"), 5.5f, 1.0f },
		{ TEXT("foot_l"), TEXT("ball_l"), 4.5f, 1.25f },
		{ TEXT("foot_r"), TEXT("ball_r"), 4.5f, 1.25f },
	};
	static const FJointSpec Joints[] = {
		{ TEXT("spine_03"), TEXT("pelvis"), 30.0f, 25.0f, 25.0f, 0 },
		{ TEXT("head"), TEXT("spine_03"), 40.0f, 35.0f, 50.0f, 0 },
		{ TEXT("upperarm_l"), TEXT("spine_03"), 80.0f, 80.0f, 50.0f, 0 },
		{ TEXT("upperarm_r"), TEXT("spine_03"), 80.0f, 80.0f, 50.0f, 0 },
		{ TEXT("lowerarm_l"), TEXT("upperarm_l"), 140.0f, 5.0f, 40.0f, +1 },
		{ TEXT("lowerarm_r"), TEXT("upperarm_r"), 140.0f, 5.0f, 40.0f, +1 },
		{ TEXT("hand_l"), TEXT("lowerarm_l"), 50.0f, 30.0f, 10.0f, 0 },
		{ TEXT("hand_r"), TEXT("lowerarm_r"), 50.0f, 30.0f, 10.0f, 0 },
		{ TEXT("thigh_l"), TEXT("pelvis"), 75.0f, 45.0f, 25.0f, 0 },
		{ TEXT("thigh_r"), TEXT("pelvis"), 75.0f, 45.0f, 25.0f, 0 },
		{ TEXT("calf_l"), TEXT("thigh_l"), 140.0f, 3.0f, 10.0f, -1 },
		{ TEXT("calf_r"), TEXT("thigh_r"), 140.0f, 3.0f, 10.0f, -1 },
		{ TEXT("foot_l"), TEXT("calf_l"), 35.0f, 20.0f, 10.0f, 0 },
		{ TEXT("foot_r"), TEXT("calf_r"), 35.0f, 20.0f, 10.0f, 0 },
	};

	PhysicsAsset->Modify();
	PhysicsAsset->SkeletalBodySetups.Empty();
	PhysicsAsset->ConstraintSetup.Empty();
	PhysicsAsset->CollisionDisableTable.Empty();

	TMap<FName, FVector> Along;   // each body's direction in its own bone space
	for (const FBodySpec& Spec : Bodies)
	{
		const int32 Bone = Ref.FindBoneIndex(Spec.Bone);
		const int32 Aim = Ref.FindBoneIndex(Spec.Aim);
		if (Bone == INDEX_NONE || Aim == INDEX_NONE)
		{
			return FString::Printf(TEXT("ERROR: bone %s or %s not in the mesh"), Spec.Bone, Spec.Aim);
		}
		USkeletalBodySetup* Body = NewObject<USkeletalBodySetup>(PhysicsAsset, NAME_None, RF_Transactional);
		Body->BoneName = Spec.Bone;
		Body->CollisionTraceFlag = CTF_UseSimpleAsComplex;
		Body->DefaultInstance.SetObjectType(ECC_PhysicsBody);
		Body->DefaultInstance.SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Body->PhysicsType = EPhysicsType::PhysType_Default;
		// A fighter does not bounce: damped, so the fall settles on the mat.
		Body->DefaultInstance.LinearDamping = 0.2f;
		Body->DefaultInstance.AngularDamping = 2.0f;
		const float Radius = Spec.RadiusCm * S;
		if (Bone == Aim)
		{
			// the head: a ball a little up from the skull's base
			FKSphereElem Ball(Radius);
			Ball.Center = FVector(0.0, 0.0, 0.0);
			const FVector Up = RefCS(Ref, Bone).InverseTransformVector(FVector::UpVector).GetSafeNormal();
			Ball.Center = Up * (0.6f * Radius);
			Body->AggGeom.SphereElems.Add(Ball);
			Along.Add(Spec.Bone, Up);
		}
		else
		{
			const FVector To = OpenStanceBelt::PointInBoneSpace(Ref, Bone, Aim) * Spec.AimShare;
			Body->AggGeom.SphylElems.Add(OpenStanceBelt::MakeCapsule(To, Radius));
			Along.Add(Spec.Bone, To.GetSafeNormal());
		}
		PhysicsAsset->SkeletalBodySetups.Add(Body);
	}
	PhysicsAsset->UpdateBodySetupIndexMap();

	int32 Made = 0;
	for (const FJointSpec& Spec : Joints)
	{
		const int32 Child = Ref.FindBoneIndex(Spec.Child);
		const int32 Parent = Ref.FindBoneIndex(Spec.Parent);
		UPhysicsConstraintTemplate* Joint = NewObject<UPhysicsConstraintTemplate>(PhysicsAsset, NAME_None, RF_Transactional);
		FConstraintInstance& Instance = Joint->DefaultInstance;
		Instance.ConstraintBone1 = Spec.Child;
		Instance.ConstraintBone2 = Spec.Parent;
		Instance.SetDisableCollision(true);
		Instance.SetLinearXLimit(LCM_Locked, 0);
		Instance.SetLinearYLimit(LCM_Locked, 0);
		Instance.SetLinearZLimit(LCM_Locked, 0);

		// The joint frame in the child bone's space: X (twist) along the limb; for a hinge, Z is the hinge axis, so
		// Swing1 (about Z) is the bend.
		const FTransform ChildCS = RefCS(Ref, Child);
		const FVector LimbCS = ChildCS.TransformVector(Along[Spec.Child]).GetSafeNormal();
		FVector HingeCS = FVector::CrossProduct(LimbCS, FVector(0.0, Spec.Hinge >= 0 ? 1.0 : -1.0, 0.0));
		if (Spec.Hinge == 0 || HingeCS.IsNearlyZero())
		{
			HingeCS = FVector::CrossProduct(LimbCS, FVector::UpVector);
			if (HingeCS.IsNearlyZero())
			{
				HingeCS = FVector::CrossProduct(LimbCS, FVector::RightVector);
			}
		}
		HingeCS.Normalize();
		const FVector YCS = FVector::CrossProduct(HingeCS, LimbCS).GetSafeNormal();
		const FMatrix FrameCS(LimbCS, YCS, HingeCS, FVector::ZeroVector);
		const FQuat FrameQuatCS = FrameCS.ToQuat();
		const FTransform Frame1(ChildCS.InverseTransformRotation(FrameQuatCS));
		// The parent frame: the same frame in the parent bone's space; for a hinge it is turned by half the bend, so the
		// symmetric Swing1 limit spans straight (0) to the full bend, never past straight.
		const FTransform ParentCS = RefCS(Ref, Parent);
		FQuat ParentFrameCS = FrameQuatCS;
		float Swing1 = Spec.Swing1;
		if (Spec.Hinge != 0)
		{
			Swing1 = 0.5f * Spec.Swing1;
			ParentFrameCS = FQuat(HingeCS, FMath::DegreesToRadians(Swing1)) * FrameQuatCS;
		}
		const FTransform Frame2(ParentCS.InverseTransformRotation(ParentFrameCS), ParentCS.InverseTransformPosition(ChildCS.GetLocation()));
		Instance.SetRefFrame(EConstraintFrame::Frame1, Frame1);
		Instance.SetRefFrame(EConstraintFrame::Frame2, Frame2);
		Instance.SetAngularSwing1Limit(ACM_Limited, Swing1);
		Instance.SetAngularSwing2Limit(Spec.Swing2 > 0.0f ? ACM_Limited : ACM_Locked, Spec.Swing2);
		Instance.SetAngularTwistLimit(Spec.Twist > 0.0f ? ACM_Limited : ACM_Locked, Spec.Twist);
		Joint->SetDefaultProfile(Instance);
		PhysicsAsset->ConstraintSetup.Add(Joint);
		++Made;
	}
	PhysicsAsset->UpdateBodySetupIndexMap();
	PhysicsAsset->UpdateBoundsBodiesArray();
	// neighbours across a joint already ignore each other; also the thighs and the arms against the chest and pelvis
	const auto NoHit = [PhysicsAsset](const TCHAR* A, const TCHAR* B)
	{
		const int32 IA = PhysicsAsset->FindBodyIndex(A), IB = PhysicsAsset->FindBodyIndex(B);
		if (IA != INDEX_NONE && IB != INDEX_NONE)
		{
			PhysicsAsset->DisableCollision(IA, IB);
		}
	};
	NoHit(TEXT("thigh_l"), TEXT("thigh_r"));
	NoHit(TEXT("upperarm_l"), TEXT("pelvis"));
	NoHit(TEXT("upperarm_r"), TEXT("pelvis"));
	NoHit(TEXT("thigh_l"), TEXT("spine_03"));
	NoHit(TEXT("thigh_r"), TEXT("spine_03"));
	PhysicsAsset->SetPreviewMesh(Mesh);
	PhysicsAsset->MarkPackageDirty();
	return FString::Printf(TEXT("ragdoll: %d bodies, %d joints, body height %.1f cm"), PhysicsAsset->SkeletalBodySetups.Num(), Made, Height);
}
