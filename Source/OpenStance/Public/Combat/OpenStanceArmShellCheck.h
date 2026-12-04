#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "OpenStanceArmShellCheck.generated.h"

class USkinnedMeshComponent;

/** How far each arm's jacket sleeve or glove sits inside the chest protector in the pose shown (UOpenStanceArmShellCheck). */
USTRUCT(BlueprintType)
struct FOpenStanceArmInShell
{
	GENERATED_BODY()

	/** False when a mesh or its editor data was missing (nothing measured). */
	UPROPERTY(BlueprintReadOnly, Category = "Open Stance|Debug")
	bool bMeasured = false;

	/** How deep (cm) the deepest sleeve or glove vertex of the left and right arm is inside the protector's outer surface; 0 when clear. */
	UPROPERTY(BlueprintReadOnly, Category = "Open Stance|Debug")
	float DepthLeft = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Open Stance|Debug")
	float DepthRight = 0.0f;

	/** Which part that vertex is on: UpperSleeve, Forearm or Glove (empty when clear). */
	UPROPERTY(BlueprintReadOnly, Category = "Open Stance|Debug")
	FString PartLeft;

	UPROPERTY(BlueprintReadOnly, Category = "Open Stance|Debug")
	FString PartRight;

	/** Where that vertex is, from spine_04: X to the fighter's right, Y forward, Z up the spine (cm). */
	UPROPERTY(BlueprintReadOnly, Category = "Open Stance|Debug")
	FVector WhereLeft = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Open Stance|Debug")
	FVector WhereRight = FVector::ZeroVector;
};

/**
 * Measures, on the meshes as drawn, whether an arm goes into the chest protector: the visual regression pass's "no overlap"
 * check. The body (with its jacket), the protector and the gloves are skinned on the CPU from their imported models with
 * the components' current bone matrices (the protector is rigid: no morph targets drive it). A sleeve vertex (the jacket
 * on the forearm, or on the upper arm's lower half: by the shoulder it lies in the armhole by the strap) or a glove vertex
 * is inside when it is behind the nearest outer-surface vertex of the protector (one whose normal faces away from the
 * spine axis), along that vertex's normal. Editor builds only (the imported models); elsewhere nothing is measured.
 */
UCLASS()
class OPENSTANCE_API UOpenStanceArmShellCheck : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Debug")
	static FOpenStanceArmInShell MeasureArmsInShell(USkinnedMeshComponent* Body, USkinnedMeshComponent* Protector, USkinnedMeshComponent* Gloves);
};
