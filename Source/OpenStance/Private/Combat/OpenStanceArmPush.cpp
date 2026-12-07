#include "Combat/OpenStanceArmPush.h"

#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/PhysicalAnimationComponent.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "PhysicalMaterials/PhysicalMaterial.h"

namespace OpenStanceArmPush
{
	static const FName Arms[] = { TEXT("upperarm_l"), TEXT("upperarm_r") };
	static const FName Hands[] = { TEXT("hand_l"), TEXT("hand_r") };
	static const FName Forearms[] = { TEXT("lowerarm_l"), TEXT("lowerarm_r") };
	static const FName ShellName(TEXT("OpenStanceArmPushShell"));
	static const FName DriveName(TEXT("OpenStanceArmPushDrive"));

	// The drives per segment (UPhysicalAnimationComponent, world space), times EnableArmPush's Strength. The hand is held
	// to its place hardest and the upper arm most loosely: where the shell is in the way the fist rests on the shell next
	// to where the clip puts it and the elbow gives, instead of the whole arm keeping its shape and swinging round (with
	// every segment held alike, the captured high guard's rear fist, which the clip puts inside a stocky chest, went round
	// the shell's side to the shoulder, 20 cm off; held by the fist it rests under the chin, 3 cm off, the forearm across
	// the top of the protector).
	TAutoConsoleVariable<float> CVarUpperOrientation(TEXT("os.ArmPush.UpperOrientation"), 60.0f, TEXT("Arm push: upper arm orientation drive."));
	TAutoConsoleVariable<float> CVarUpperPosition(TEXT("os.ArmPush.UpperPosition"), 0.0f, TEXT("Arm push: upper arm position drive."));
	TAutoConsoleVariable<float> CVarLowerOrientation(TEXT("os.ArmPush.LowerOrientation"), 120.0f, TEXT("Arm push: forearm orientation drive."));
	TAutoConsoleVariable<float> CVarLowerPosition(TEXT("os.ArmPush.LowerPosition"), 0.0f, TEXT("Arm push: forearm position drive."));
	TAutoConsoleVariable<float> CVarHandOrientation(TEXT("os.ArmPush.HandOrientation"), 800.0f, TEXT("Arm push: hand orientation drive."));
	TAutoConsoleVariable<float> CVarHandPosition(TEXT("os.ArmPush.HandPosition"), 5000.0f, TEXT("Arm push: hand position drive."));
	TAutoConsoleVariable<float> CVarFriction(TEXT("os.ArmPush.Friction"), 1.0f,
		TEXT("Arm push: friction between the arms and the protector's shell (a sleeve on foam grips it; with little friction a ")
		TEXT("forearm the clip puts inside the shell slid along its front round to the side)."));
	TAutoConsoleVariable<float> CVarDamping(TEXT("os.ArmPush.Damping"), 0.2f, TEXT("Arm push: velocity drives as a share of the position and orientation drives."));
	// Trials for the push's flared elbows (2026-12-06: in every match guard both elbows rose to shoulder height): the upper
	// arms left out of the collision, the shell not colliding, the shell drawn. Only the shell off stopped the flare.
	TAutoConsoleVariable<int32> CVarUpperCollides(TEXT("os.ArmPush.UpperCollides"), 1,
		TEXT("Arm push: 0 = only the forearms and fists collide with the protector's shell."));
	TAutoConsoleVariable<int32> CVarShellCollides(TEXT("os.ArmPush.ShellCollides"), 1,
		TEXT("Arm push: 0 = the shell does not collide (to tell the drives' own pose from the shell's push)."));
	TAutoConsoleVariable<int32> CVarShowShell(TEXT("os.ArmPush.ShowShell"), 0, TEXT("Arm push: 1 = draw the protector's shell collider."));

	static FPhysicalAnimationData DriveFor(FName Bone, float Strength)
	{
		const FString Name = Bone.ToString();
		const bool bUpper = Name.StartsWith(TEXT("upperarm"));
		const bool bLower = Name.StartsWith(TEXT("lowerarm"));
		FPhysicalAnimationData Data;
		Data.bIsLocalSimulation = false;
		Data.OrientationStrength = Strength * (bUpper ? CVarUpperOrientation : bLower ? CVarLowerOrientation : CVarHandOrientation).GetValueOnGameThread();
		Data.PositionStrength = Strength * (bUpper ? CVarUpperPosition : bLower ? CVarLowerPosition : CVarHandPosition).GetValueOnGameThread();
		Data.AngularVelocityStrength = Data.OrientationStrength * CVarDamping.GetValueOnGameThread();
		Data.VelocityStrength = Data.PositionStrength * CVarDamping.GetValueOnGameThread();
		return Data;
	}

	static bool IsArmBody(const USkeletalMeshComponent* Body, FName BoneName)
	{
		for (const FName Arm : Arms)
		{
			if (BoneName == Arm || Body->BoneIsChildOf(BoneName, Arm))
			{
				return true;
			}
		}
		return false;
	}

	template <typename T>
	static T* FindOwned(AActor* Owner, FName Name)
	{
		TArray<T*> Found;
		Owner->GetComponents<T>(Found);
		for (T* Component : Found)
		{
			if (Component->GetFName() == Name)
			{
				return Component;
			}
		}
		return nullptr;
	}
}

FString UOpenStanceArmPush::EnableArmPush(USkeletalMeshComponent* Body, UStaticMesh* ProtectorShell, UPhysicsAsset* ArmBodies, float Strength)
{
	using namespace OpenStanceArmPush;
	AActor* Owner = Body ? Body->GetOwner() : nullptr;
	if (!Owner || !ProtectorShell || !ArmBodies)
	{
		return TEXT("ERROR: need a body on an actor, the protector's shell and a physics asset");
	}
	// Rigid bodies and a triangle mesh collider under a negative scale (the match's fallback mirror for a clip with no
	// mirrored copy) are not something the physics handles: a run hung there. Mirrored, the arms play as the clip has them.
	if (Body->GetComponentScale().X * Body->GetComponentScale().Y * Body->GetComponentScale().Z < 0.0)
	{
		return TEXT("ERROR: the body is mirrored by a negative scale");
	}
	if (Body->GetBoneIndex(TEXT("spine_04")) == INDEX_NONE)
	{
		return TEXT("ERROR: the body has no spine_04");
	}

	// The shell: a kinematic collider on spine_04, moving with it (its body gets kinematic targets, so the arms feel its
	// motion as velocity, not as a teleport).
	UStaticMeshComponent* Shell = FindOwned<UStaticMeshComponent>(Owner, ShellName);
	if (!Shell)
	{
		Shell = NewObject<UStaticMeshComponent>(Owner, ShellName, RF_Transient);
		Shell->SetMobility(EComponentMobility::Movable);
		Shell->SetupAttachment(Body, TEXT("spine_04"));
		Shell->SetStaticMesh(ProtectorShell);
		const bool bShow = CVarShowShell.GetValueOnGameThread() != 0;
		Shell->SetVisibility(bShow);
		Shell->SetHiddenInGame(!bShow);
		Shell->SetCastShadow(false);
		Shell->SetCanEverAffectNavigation(false);
		Shell->SetCollisionProfileName(TEXT("BlockAll"));
		Shell->SetCollisionEnabled(CVarShellCollides.GetValueOnGameThread() ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::QueryOnly);
		Shell->RegisterComponent();
	}
	else if (Shell->GetStaticMesh() != ProtectorShell)
	{
		Shell->SetStaticMesh(ProtectorShell);
	}
	UPhysicalMaterial* Grip = NewObject<UPhysicalMaterial>(Shell, NAME_None, RF_Transient);
	Grip->Friction = Grip->StaticFriction = CVarFriction.GetValueOnGameThread();
	Grip->FrictionCombineMode = EFrictionCombineMode::Max;
	Grip->bOverrideFrictionCombineMode = true;
	Shell->SetPhysMaterialOverride(Grip);

	// The arms' bodies.
	if (Body->GetPhysicsAsset() != ArmBodies)
	{
		Body->SetPhysicsAsset(ArmBodies, true);
	}
	Body->SetCollisionProfileName(TEXT("Ragdoll"));
	Body->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Body->RecreatePhysicsState();
	int32 Simulated = 0, Still = 0;
	for (const USkeletalBodySetup* Setup : ArmBodies->SkeletalBodySetups)
	{
		const FName Bone = Setup ? Setup->BoneName : NAME_None;
		FBodyInstance* Instance = Bone.IsNone() ? nullptr : Body->GetBodyInstance(Bone);
		if (!Instance)
		{
			continue;
		}
		if (IsArmBody(Body, Bone))
		{
			Instance->SetInstanceSimulatePhysics(true);
			Instance->PhysicsBlendWeight = 1.0f;
			Instance->SetEnableGravity(false);
			const bool bUpper = Bone.ToString().StartsWith(TEXT("upperarm"));
			Instance->SetCollisionEnabled(bUpper && CVarUpperCollides.GetValueOnGameThread() == 0
				? ECollisionEnabled::QueryOnly : ECollisionEnabled::QueryAndPhysics);
			++Simulated;
		}
		else
		{
			Instance->SetInstanceSimulatePhysics(false);
			Instance->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			++Still;
		}
	}
	if (Simulated == 0)
	{
		FString Names;
		for (const USkeletalBodySetup* Setup : ArmBodies->SkeletalBodySetups)
		{
			Names += Setup ? Setup->BoneName.ToString() + TEXT(" ") : FString();
		}
		return FString::Printf(TEXT("ERROR: no bodies below upperarm_l/_r (%d body instances, %d still, physics state %d, collision %d; asset bodies: %s)"),
			Body->Bodies.Num(), Still, Body->IsPhysicsStateCreated() ? 1 : 0, (int32)Body->GetCollisionEnabled(), *Names);
	}
	// The arms ignore the shell's own owner's other colliders except the shell (it blocks PhysicsBody).
	Body->SetAllBodiesBelowPhysicsBlendWeight(Arms[0], 1.0f, false, true);
	Body->SetAllBodiesBelowPhysicsBlendWeight(Arms[1], 1.0f, false, true);

	UPhysicalAnimationComponent* Drive = FindOwned<UPhysicalAnimationComponent>(Owner, DriveName);
	if (!Drive)
	{
		Drive = NewObject<UPhysicalAnimationComponent>(Owner, DriveName, RF_Transient);
		// Registered in the middle of a world tick (the match turns the push on from its own update), the drive's first tick
		// ran late in that frame, while the body's physics blend was out on a worker: the drive held the physics write lock
		// waiting for that task, and the task waited for a read lock, so the match froze on its first frame. Its tick starts
		// with the next frame, in its own place (pre-physics, after the body's animation).
		Drive->PrimaryComponentTick.bStartWithTickEnabled = false;
		Drive->RegisterComponent();
		const TWeakObjectPtr<UPhysicalAnimationComponent> WeakDrive(Drive);
		const TWeakObjectPtr<UWorld> WeakWorld(Owner->GetWorld());
		const TSharedRef<FDelegateHandle> Handle = MakeShared<FDelegateHandle>();
		*Handle = FWorldDelegates::OnWorldTickStart.AddLambda([WeakDrive, WeakWorld, Handle](UWorld* World, ELevelTick, float)
		{
			if (WeakWorld.IsValid() && World != WeakWorld.Get())
			{
				return;
			}
			if (UPhysicalAnimationComponent* Pending = WeakDrive.Get())
			{
				Pending->SetComponentTickEnabled(true);
			}
			FWorldDelegates::OnWorldTickStart.Remove(*Handle);
		});
	}
	Drive->SetSkeletalMeshComponent(Body);
	// The drive reads the body's animated pose under the physics write lock. Ticking in the same group before the body
	// had finished its parallel animation evaluation, it waited on that task inside the lock and the match froze on its
	// first frame (the game thread stuck in UPhysicalAnimationComponent::UpdatePhysicsEngineImp). After the body, the
	// pose is ready.
	Drive->AddTickPrerequisiteComponent(Body);
	for (const USkeletalBodySetup* Setup : ArmBodies->SkeletalBodySetups)
	{
		if (Setup && IsArmBody(Body, Setup->BoneName))
		{
			Drive->ApplyPhysicalAnimationSettings(Setup->BoneName, DriveFor(Setup->BoneName, Strength));
		}
	}
	Body->WakeAllRigidBodies();
	return FString::Printf(TEXT("arm push on %s: %d arm bodies simulate, %d still; shell %s on spine_04, strength %.2f"),
		*Owner->GetName(), Simulated, Still, *ProtectorShell->GetName(), Strength);
}

bool UOpenStanceArmPush::IsArmPushOn(USkeletalMeshComponent* Body)
{
	AActor* Owner = Body ? Body->GetOwner() : nullptr;
	return Owner && OpenStanceArmPush::FindOwned<UPhysicalAnimationComponent>(Owner, OpenStanceArmPush::DriveName) != nullptr;
}

void UOpenStanceArmPush::DisableArmPush(USkeletalMeshComponent* Body)
{
	using namespace OpenStanceArmPush;
	AActor* Owner = Body ? Body->GetOwner() : nullptr;
	if (!Owner)
	{
		return;
	}
	if (UPhysicalAnimationComponent* Drive = FindOwned<UPhysicalAnimationComponent>(Owner, DriveName))
	{
		Drive->DestroyComponent();
	}
	if (UStaticMeshComponent* Shell = FindOwned<UStaticMeshComponent>(Owner, ShellName))
	{
		Shell->DestroyComponent();
	}
	Body->SetAllBodiesSimulatePhysics(false);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	// No bodies left behind: the match flips a fighter with no mirrored clip by a -1 scale right after this, and the
	// arms' capsules under a negative scale hung the physics (a greybox match froze on its first frame).
	Body->RecreatePhysicsState();
}

FString UOpenStanceArmPush::DescribeArmPush(USkeletalMeshComponent* Body)
{
	using namespace OpenStanceArmPush;
	AActor* Owner = Body ? Body->GetOwner() : nullptr;
	UPhysicalAnimationComponent* Drive = Owner ? FindOwned<UPhysicalAnimationComponent>(Owner, DriveName) : nullptr;
	if (!Drive)
	{
		return TEXT("no arm push");
	}
	FString Out;
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const FBodyInstance* Instance = Body->GetBodyInstance(Hands[Side]);
		const FTransform Target = Drive->GetBodyTargetTransform(Hands[Side]);
		const float Moved = Instance ? static_cast<float>(FVector::Dist(Instance->GetUnrealWorldTransform().GetLocation(), Target.GetLocation())) : -1.0f;
		const FVector Simulated = Instance ? Instance->GetUnrealWorldTransform().GetLocation() : FVector::ZeroVector;
		// In the trunk's frame: lateral (toward the fighter's left), forward, up, from spine_04.
		const FTransform Chest = Body->GetSocketTransform(TEXT("spine_04"));
		const FVector Facing = Body->GetComponentTransform().TransformVectorNoScale(FVector(0.0, 1.0, 0.0));
		const FVector Up = Body->GetComponentTransform().TransformVectorNoScale(FVector(0.0, 0.0, 1.0));
		const FVector Left = FVector::CrossProduct(Up, Facing);
		const auto Frame = [&](const FVector& P)
		{
			const FVector D = P - Chest.GetLocation();
			return FString::Printf(TEXT("(lat %.0f fwd %.0f up %.0f)"), D | Left, D | Facing, D | Up);
		};
		Out += FString::Printf(TEXT("%s%s %.1f target %s now %s speed %.1f"), Side ? TEXT(" | ") : TEXT(""), Side ? TEXT("R") : TEXT("L"), Moved,
			*Frame(Target.GetLocation()), *Frame(Simulated), Instance ? (float)Instance->GetUnrealWorldVelocity().Size() : -1.0f);
		{
			// The hand's target in lower_guard_arm.py's torso frame: Up spine_03 -> spine_05, Lateral clavicle_l -> clavicle_r,
			// Forward square to both (the fighter's +Y side); from spine_04, the lateral measured from the clavicles' middle.
			const FVector S3 = Body->GetSocketLocation(TEXT("spine_03")), S5 = Body->GetSocketLocation(TEXT("spine_05"));
			const FVector CL = Body->GetSocketLocation(TEXT("clavicle_l")), CR = Body->GetSocketLocation(TEXT("clavicle_r"));
			const FVector TUp = (S5 - S3).GetSafeNormal();
			FVector TLat = CR - CL;
			TLat = (TLat - TUp * (TLat | TUp)).GetSafeNormal();
			FVector TFwd = FVector::CrossProduct(TUp, TLat);
			if ((TFwd | Facing) < 0.0)
			{
				TFwd = -TFwd;
			}
			const FVector Mid = (CL + CR) * 0.5;
			const FVector T = Target.GetLocation();
			Out += FString::Printf(TEXT(" <torso: across %.1f (from clavicles' middle, + toward clavicle_r) fwd %.1f (from spine axis) below spine_04 %.1f>"),
				(T - Mid) | TLat, (T - Chest.GetLocation()) | TFwd, (Chest.GetLocation() - T) | TUp);
		}
		UStaticMeshComponent* Shell = FindOwned<UStaticMeshComponent>(Owner, ShellName);
		if (Shell)
		{
			// The clip's elbow and shoulder, and whether the shell lies between each and the chest (outside it) and between
			// the shoulder and elbow, elbow and hand (the arm's segments through it).
			const FVector ElbowT = Drive->GetBodyTargetTransform(Forearms[Side]).GetLocation();
			const FVector ShoulderT = Drive->GetBodyTargetTransform(Side ? TEXT("upperarm_r") : TEXT("upperarm_l")).GetLocation();
			const FBodyInstance* Forearm = Body->GetBodyInstance(Forearms[Side]);
			const FCollisionQueryParams P(TEXT("ArmPushProbe"), true);
			FHitResult H;
			const auto Cuts = [&](const FVector& A, const FVector& B) { return Shell->LineTraceComponent(H, A, B, P) || Shell->LineTraceComponent(H, B, A, P); };
			Out += FString::Printf(TEXT(" {elbowT %s outside %d now %s; shoulder %s; upper cuts %d fore cuts %d}"), *Frame(ElbowT),
				Shell->LineTraceComponent(H, ElbowT, Chest.GetLocation(), P) ? 1 : 0, Forearm ? *Frame(Forearm->GetUnrealWorldTransform().GetLocation()) : TEXT("-"),
				*Frame(ShoulderT), Cuts(ShoulderT, ElbowT) ? 1 : 0, Cuts(ElbowT, Target.GetLocation()) ? 1 : 0);
		}
	}
	return Out;
}
