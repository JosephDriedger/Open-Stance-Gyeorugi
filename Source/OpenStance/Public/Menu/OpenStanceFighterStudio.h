#pragma once

#include "CoreMinimal.h"
#include "Career/OpenStanceProgression.h"
#include "Menu/OpenStanceMenuTypes.h"
#include "UObject/Object.h"
#include "OpenStanceFighterStudio.generated.h"

class AActor;
class UAnimSequenceBase;
class UGroomComponent;
class UMaterialInstanceDynamic;
class USceneCaptureComponent2D;
class USkeletalMeshComponent;
class UTextureRenderTarget2D;

/**
 * A small photo studio for the menu's fighter portraits: one fighter (the body type as a man or a woman in the
 * traditional dobok, no sparring gear) looping the sparring stance, lit by its own lights and filmed by two scene
 * captures out of sight of the level. The colour capture and the depth capture feed M_FighterPreview, which keeps only
 * the fighter, so the portrait draws straight onto the menu panel. The camera never changes between body types, so a Tall fighter reads
 * taller than a Compact one.
 */
UCLASS(Transient)
class OPENSTANCE_API UOpenStanceFighterStudio : public UObject
{
	GENERATED_BODY()

public:
	/** Builds the studio in World. bFaceLeft turns and mirrors the fighter for the right-hand (Hong) panel. */
	bool Init(UWorld* World, bool bFaceLeft);

	/**
	 * Shows a premade fighter's portrait (PortraitKey, OpenStanceMenuContent::GetPortraitKey), or with no key or no such
	 * asset the plain build of this body type and sex; does nothing if it is already showing.
	 */
	void SetFighter(EOpenStanceBodyType BodyType, EOpenStanceSex Sex, const FString& PortraitKey = FString());

	/**
	 * Shows the created Career fighter (OpenStanceCreatedFighter): its build's premade MetaHuman body and face in pieces,
	 * in the build's dobok, with the look's skin, eyes and hair. With Look.bGearOn it wears the build's sparring gear in
	 * Side's colour and stands at charyeot (arms at its sides, clear of the protector, where a match starts them), and its
	 * hair is under the helmet; without, it loops the guard. It wears the belt and collar of Rank
	 * (OpenStanceCreatedFighter::ApplyRank). Does nothing if that is already showing.
	 */
	void SetCreatedFighter(const FOpenStanceFighterAppearance& Look, EOpenStanceSide Side, EOpenStanceRank Rank = EOpenStanceRank::White);

	/** Poses the stance at Seconds into its loop and renders both captures. */
	void Update(float Seconds);

	/** The material the portrait draws with; null if the studio could not be built. */
	UMaterialInstanceDynamic* GetMaterial() const { return Material; }

	/** The colour and depth captures (for review tools). */
	UTextureRenderTarget2D* GetColorTarget() const { return ColorTarget; }
	UTextureRenderTarget2D* GetDepthTarget() const { return DepthTarget; }

	/** Removes the studio from the world. */
	void Shutdown();

	virtual void BeginDestroy() override;

	/** Portrait render size in pixels (3:4). */
	static constexpr int32 Width = 600;
	static constexpr int32 Height = 800;

private:
	UPROPERTY()
	TObjectPtr<AActor> Actor;

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> Body;

	UPROPERTY()
	TObjectPtr<USceneCaptureComponent2D> ColorCapture;

	UPROPERTY()
	TObjectPtr<USceneCaptureComponent2D> DepthCapture;

	UPROPERTY()
	TObjectPtr<UTextureRenderTarget2D> ColorTarget;

	UPROPERTY()
	TObjectPtr<UTextureRenderTarget2D> DepthTarget;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> Material;

	UPROPERTY()
	TObjectPtr<UAnimSequenceBase> Stance;

	/** Charyeot, the gear-on stance (UOpenStanceArmPush needs the physics the studio does not run). */
	UPROPERTY()
	TObjectPtr<UAnimSequenceBase> Charyeot;

	/** The clip posed now: Stance or Charyeot. */
	UPROPERTY()
	TObjectPtr<UAnimSequenceBase> Shown;

	/** A fighter in pieces: the garments and gear following Body, and its grooms on Body's head. */
	UPROPERTY()
	TArray<TObjectPtr<USkeletalMeshComponent>> Parts;

	UPROPERTY()
	TArray<TObjectPtr<UGroomComponent>> Grooms;

	/** What a fighter in pieces shows, so it is rebuilt only when that changes. */
	FString PiecesShown;

	/** A premade fighter in pieces (body, the build's dobok, its own grooms), for one with no portrait mesh. */
	void ShowPiecesFighter(USkeletalMesh* Mesh, const FString& Key, EOpenStanceBodyType BodyType, EOpenStanceSex Sex);

	/** Removes the pieces and grooms (SetFighter shows one mesh). */
	void ClearPieces();

	/** Points both captures at Body and its pieces and grooms. */
	void UpdateShowList();

	/** Puts Clip on Body, posed by hand in Update. */
	void ShowClip(UAnimSequenceBase* Clip);

	EOpenStanceBodyType ShownBodyType = EOpenStanceBodyType::Compact;
	EOpenStanceSex ShownSex = EOpenStanceSex::Male;
	FString ShownKey;
	bool bHasBody = false;
};
