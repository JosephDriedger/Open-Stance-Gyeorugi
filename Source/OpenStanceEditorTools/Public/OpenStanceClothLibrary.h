#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "OpenStanceClothLibrary.generated.h"

class USkeletalMesh;
class USkeletalMeshComponent;
class UPhysicsAsset;

/** One Max Distance rule (see UOpenStanceClothLibrary::SetupSectionClothRules). */
USTRUCT(BlueprintType)
struct FOpenStanceClothRule
{
	GENERATED_BODY()

	/** Vertices at or above PinZ stay skinned. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	float PinZ = 0.0f;

	/** Vertices at or below FreeZ may move MaxDistance cm (smoothstep in between). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	float FreeZ = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	float MaxDistance = 0.0f;

	/** The rule only applies inside this box (mesh space, cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	FVector BoxMin = FVector(-1.0e5);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Open Stance|Cloth")
	FVector BoxMax = FVector(1.0e5);
};

/**
 * Editor scripting for cloth physics (Python: unreal.OpenStanceClothLibrary).
 *
 * Creates Chaos cloth on a skeletal mesh section and fills its Max Distance map from a height rule,
 * so garments can be set up from Tools/Unreal scripts instead of hand-painting in the mesh editor.
 * Coordinates are mesh space in centimetres (Z up, character standing at the origin).
 */
UCLASS()
class UOpenStanceClothLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Replace any cloth on SectionIndex (LOD 0) with a new clothing asset.
	 *
	 * Max Distance per simulation vertex = MaxDistance * smoothstep(PinZ -> FreeZ) on height, so
	 * vertices at or above PinZ stay skinned and vertices at or below FreeZ may move MaxDistance cm.
	 * Vertices outside the [BoxMin, BoxMax] box are pinned (use it to limit cloth to e.g. belt tails).
	 * PhysicsAsset provides the collision capsules (use the character's body physics asset).
	 * Returns a summary ("<verts> sim verts, <n> dynamic") or an error message starting with "ERROR".
	 */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Cloth")
	static FString SetupSectionCloth(USkeletalMesh* Mesh, int32 SectionIndex, UPhysicsAsset* PhysicsAsset,
		float PinZ, float FreeZ, float MaxDistance, FVector BoxMin, FVector BoxMax);

	/**
	 * Grow the capsule and sphere radii of every body whose bone name starts with one of BonePrefixes by Delta cm.
	 * Use it on a copy of the body physics asset for cloth collision: the body capsules sit inside the garments, so
	 * cloth colliding with them can slip behind the trouser surface. Returns "<bone> <old>-><new>" per shape.
	 */
	/**
	 * Like SetupSectionCloth with several rules: each simulation vertex takes the largest Max Distance any rule gives it,
	 * so one section (a merged mesh's jacket and trousers) can sway in one place and flap in another.
	 */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Cloth")
	static FString SetupSectionClothRules(USkeletalMesh* Mesh, int32 SectionIndex, UPhysicsAsset* PhysicsAsset,
		const TArray<FOpenStanceClothRule>& Rules);

	/** The LOD 0 section drawn with the material slot named SlotName, or -1. */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Cloth")
	static int32 FindSectionForMaterialSlot(USkeletalMesh* Mesh, FName SlotName);

	/** Bounds (mesh space, cm) of a LOD 0 section's vertices at rest. */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Cloth")
	static FBox GetSectionBounds(USkeletalMesh* Mesh, int32 SectionIndex);

	UFUNCTION(BlueprintCallable, Category = "Open Stance|Cloth")
	static FString InflateCapsules(UPhysicsAsset* PhysicsAsset, const TArray<FString>& BonePrefixes, float Delta);

	/**
	 * Live cloth state on a component: simulated assets, particle count, lowest particle (component space, cm) and the
	 * largest particle move since the previous call for the same component, e.g. "1 assets, 2275 particles, min z 74.1,
	 * max move 2.3 cm". "0 assets" means no simulation data exists. Call from the game thread of a playing world.
	 */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Cloth")
	static FString DescribeClothSimulation(USkeletalMeshComponent* Component);

	/** Remove cloth from every section of LOD 0. */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Cloth")
	static void RemoveAllCloth(USkeletalMesh* Mesh);

	/** Number of sections on LOD 0 and whether each uses cloth, e.g. "2 sections: [cloth, -]". */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Cloth")
	static FString DescribeCloth(USkeletalMesh* Mesh);

private:
	static void RemoveUnusedClothingAssets(USkeletalMesh* Mesh);
};
