#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "OpenStanceArmPush.generated.h"

class UPhysicsAsset;
class USkeletalMeshComponent;
class UStaticMesh;

/**
 * The arms pushed off the trunk protector by physics (the fighter in pieces). The guards were captured without a
 * protector, so the clip's forearms lie where its foam is. Each arm, from the upper arm down, becomes rigid bodies (the
 * fighter's physics asset, the ragdoll's) driven toward the animated pose by physical animation, so they follow the clip
 * wherever nothing is in the way; the protector's rigid shell (its outside faces, UOpenStanceClothLibrary::
 * CreateRigidCollisionMesh) rides spine_04 as a kinematic collider, and an arm that would go into it is pushed out onto
 * its surface. Nothing is solved from a profile: the contact is the physics engine's. The rest of the body stays as the
 * animation has it and does not collide.
 *
 * The arms must start outside the shell: bring the fighter into a guard from a pose where they are (the reference pose,
 * charyeot), not by cutting to it.
 */
UCLASS()
class OPENSTANCE_API UOpenStanceArmPush : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Turns the push on for Body: ArmBodies as its physics asset (bodies below upperarm_l/_r simulate, the rest kinematic
	 * without collision), a physical animation component on its owner driving the arms, and ProtectorShell attached at
	 * spine_04 (hidden, collision only). Strength scales the drives (1: the arm follows the clip within a few mm when
	 * free). Calling it again updates the strength. Returns a summary or "ERROR ...".
	 */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Fighter")
	static FString EnableArmPush(USkeletalMeshComponent* Body, UStaticMesh* ProtectorShell, UPhysicsAsset* ArmBodies, float Strength = 1.0f);

	/** Whether the push is on for Body (EnableArmPush succeeded and DisableArmPush has not run since). */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Fighter")
	static bool IsArmPushOn(USkeletalMeshComponent* Body);

	/** Back to the animation alone: arms kinematic, the shell collider and physical animation removed. */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Fighter")
	static void DisableArmPush(USkeletalMeshComponent* Body);

	/** Where each hand is pushed from its animated place (cm), "L <cm> R <cm>", for checks. */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Fighter")
	static FString DescribeArmPush(USkeletalMeshComponent* Body);

	/** The drives per arm segment are console variables, os.ArmPush.* (OpenStanceArmPush.cpp). */
};
