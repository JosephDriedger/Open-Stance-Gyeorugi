#include "Combat/OpenStanceMatchGear.h"

#include "Engine/SkeletalMesh.h"

namespace OpenStanceMatchGear
{
	FString BuildKey(EOpenStanceBodyType BodyType, EOpenStanceSex Sex)
	{
		// In EOpenStanceBodyType's order.
		static const TCHAR* Kinds[] = { TEXT("Compact"), TEXT("LeanTall"), TEXT("Stocky"), TEXT("Tall"), TEXT("Medium") };
		const int32 Kind = FMath::Clamp(static_cast<int32>(BodyType), 0, UE_ARRAY_COUNT(Kinds) - 1);
		return FString::Printf(TEXT("%s_%s"), Kinds[Kind], Sex == EOpenStanceSex::Female ? TEXT("Female") : TEXT("Male"));
	}

	const TArray<const TCHAR*>& Parts()
	{
		static const TArray<const TCHAR*> List = { TEXT("Protector"), TEXT("Helmet"), TEXT("Gloves"), TEXT("FootGuards") };
		return List;
	}

	USkeletalMesh* Load(const FString& Build, const TCHAR* Part, int32 Side)
	{
		const FString Folder = FString::Printf(TEXT("/Game/Characters/Fighters/Match/Gear/%s"), *Build);
		const FString Name = FString::Printf(TEXT("SK_MatchGear_%s_%s"), *Build, Part);
		USkeletalMesh* Mesh = Side == 1
			? LoadObject<USkeletalMesh>(nullptr, *FString::Printf(TEXT("%s/Hong/%s_Hong.%s_Hong"), *Folder, *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet)
			: nullptr;
		Mesh = Mesh ? Mesh : LoadObject<USkeletalMesh>(nullptr, *FString::Printf(TEXT("%s/%s.%s"), *Folder, *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (Mesh)
		{
			return Mesh;
		}
		// Builds made after the split bodies (Medium) have only the separate pieces (Tools/Unreal/import_fighter_pieces.py).
		const FString Pieces = FString::Printf(TEXT("/Game/Characters/Fighters/Pieces/Gear/%s"), *Build);
		const FString Piece = FString::Printf(TEXT("SK_Gear_%s_%s"), *Build, Part);
		Mesh = Side == 1
			? LoadObject<USkeletalMesh>(nullptr, *FString::Printf(TEXT("%s/Hong/%s_Hong.%s_Hong"), *Pieces, *Piece, *Piece), nullptr, LOAD_NoWarn | LOAD_Quiet)
			: nullptr;
		return Mesh ? Mesh : LoadObject<USkeletalMesh>(nullptr, *FString::Printf(TEXT("%s/%s.%s"), *Pieces, *Piece, *Piece), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
}
