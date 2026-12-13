#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Menu/OpenStanceMenuTypes.h"
#include "OpenStanceCreatedFighter.generated.h"

class AActor;
class UGroomComponent;
class USkeletalMeshComponent;

/**
 * The Career fighter made on the Fighter Creator (GDD 5.4, Docs/Character_Customization.md), built from the premade
 * MetaHuman fighters' parts: MetaHuman faces cannot be blended in the game, so a created fighter takes the body and face
 * of one of its build's premade fighters, the skin of any of them (all MetaHuman heads share one UV layout), one of the
 * creator's hairstyles and natural hair and eye colours set on its materials. The options come from
 * Tools/Unreal/make_creator_options.py and creator_skin_swatches.py (Config/DefaultGame.ini [OpenStance.CreatorSkin],
 * [OpenStance.CreatorHair], [OpenStance.CreatorHairFits]); the colours follow the natural-only rules.
 */
namespace OpenStanceCreatedFighter
{
	/** A skin: the premade fighter whose skin materials it is, and the swatch the creator shows. */
	struct FSkin
	{
		FString Key;
		FLinearColor Swatch;
	};

	/** A hairstyle: a MetaHuman groom, authored on the Legacy or the Creator groom head (which fit it takes). */
	struct FHairStyle
	{
		FString Name;
		FString GroomPath;
		FString Space;
	};

	/** A natural hair colour: the MetaHuman hair shader's pigment (melanin dark 1 .. light 0, redness) and greying. */
	struct FHairColour
	{
		FString Name;
		float Melanin;
		float Redness;
		float White;
		FLinearColor Swatch;
	};

	/** A natural eye colour on MetaHuman's iris chart (hue = U, value = V); a second colour for two-tone irises. */
	struct FEyeColour
	{
		FString Name;
		float PrimaryU;
		float PrimaryV;
		float SecondaryU;
		float SecondaryV;
		FLinearColor Swatch;
	};

	OPENSTANCE_API const TArray<FSkin>& GetSkins();
	OPENSTANCE_API const TArray<FHairStyle>& GetHairStyles();
	OPENSTANCE_API const TArray<FHairColour>& GetHairColours();
	OPENSTANCE_API const TArray<FEyeColour>& GetEyeColours();

	/** The premade fighters built on this body type and sex, whose faces the creator offers (roster order). */
	OPENSTANCE_API TArray<FString> GetFaceKeys(EOpenStanceBodyType BodyType, EOpenStanceSex Sex);

	/** The premade fighter whose body and face the look wears. */
	OPENSTANCE_API FString GetFaceKey(const FOpenStanceFighterAppearance& Look);

	/** Every index in range for its list (after a sex or body type change, or a save from an older build). */
	OPENSTANCE_API void Clamp(FOpenStanceFighterAppearance& Look);

	/** The created fighter as a profile (name, sex, body type and style) for the parts of the game that take one. */
	OPENSTANCE_API FOpenStanceFighterProfile MakeProfile(const FString& Name, const FOpenStanceFighterAppearance& Look);

	/**
	 * Eyebrows and eyelashes (and, with bHair, hair) for a premade MetaHuman fighter's body in pieces: MetaHuman grooms
	 * riding the head bone at the fits DefaultGame.ini [OpenStance.FighterGrooms] gives (Tools/Unreal/make_fighter_grooms.py).
	 * With a Look, the hair is the look's style and colour, and the eyebrows and eyelashes take its hair colour.
	 * Returns the grooms made, registered and attached to Body.
	 */
	OPENSTANCE_API TArray<UGroomComponent*> AddGrooms(AActor* Owner, USkeletalMeshComponent* Body, const FString& FaceKey, bool bHair,
		const FOpenStanceFighterAppearance* Look = nullptr);

	/** The look's skin and eye colours on a premade fighter's body in pieces (Pieces/<FaceKey>/SK_Fighter_<FaceKey>_Body). */
	OPENSTANCE_API void ApplyLook(USkeletalMeshComponent* Body, const FOpenStanceFighterAppearance& Look);

	/** The save slot the created fighter is kept in ("CareerFighter" unless SetSaveSlot moved it). */
	OPENSTANCE_API const TCHAR* SaveSlot();

	/** Keeps the created fighter in another slot (tests, so they never touch the player's save); empty goes back. */
	OPENSTANCE_API void SetSaveSlot(const FString& Slot);

	/** Saves the created fighter (to Slot, SaveSlot() if null); false if it could not be written. */
	OPENSTANCE_API bool Save(const FString& Name, const FOpenStanceFighterAppearance& Look, const TCHAR* Slot = nullptr);

	/** Loads the saved created fighter (from Slot, SaveSlot() if null); false (and the outputs untouched) if there is none. */
	OPENSTANCE_API bool Load(FString& OutName, FOpenStanceFighterAppearance& OutLook, const TCHAR* Slot = nullptr);
}

/** The saved Career fighter. */
UCLASS()
class OPENSTANCE_API UOpenStanceCreatedFighterSave : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY()
	FString Name;

	UPROPERTY()
	FOpenStanceFighterAppearance Look;
};
