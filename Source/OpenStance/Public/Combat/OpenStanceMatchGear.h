#pragma once

#include "CoreMinimal.h"
#include "Menu/OpenStanceMenuTypes.h"

class USkeletalMesh;

/**
 * The sparring gear a match fighter wears, chosen by its build alone (body type and sex), so a fighter created later
 * with the same build gets the same gear, protector fit and arm correction as the premade ones, with no per-fighter
 * asset: Gear/<Build>/SK_MatchGear_<Build>_<Part> (Tools/Unreal/import_match_split.py), and for Hong the red protector
 * and helmet, Gear/<Build>/Hong/SK_MatchGear_<Build>_<Part>_Hong.
 */
namespace OpenStanceMatchGear
{
	/** The match build: <Kind>_<Sex>, e.g. Tall_Female (Resources/Models/FinalRefinement/Match/<Kind>_<Sex>). */
	OPENSTANCE_API FString BuildKey(EOpenStanceBodyType BodyType, EOpenStanceSex Sex);

	/** The gear parts every build has. */
	OPENSTANCE_API const TArray<const TCHAR*>& Parts();

	/** The gear mesh a fighter of Build wears on Side (0 Chung, 1 Hong): Hong's red protector and helmet where there are, the
	 * build's own piece otherwise. Null when the build has none. */
	OPENSTANCE_API USkeletalMesh* Load(const FString& Build, const TCHAR* Part, int32 Side);
}
