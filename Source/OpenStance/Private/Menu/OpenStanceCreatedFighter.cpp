#include "Menu/OpenStanceCreatedFighter.h"

#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"
#include "GroomAsset.h"
#include "GroomBindingAsset.h"
#include "GroomComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Menu/OpenStanceMenuContent.h"
#include "Misc/ConfigCacheIni.h"

namespace OpenStanceCreatedFighter
{
	namespace
	{
		const TCHAR* MetaHumans = TEXT("/Game/Characters/Fighters/MetaHumans");

		FLinearColor Hex(uint32 Rgb)
		{
			return FLinearColor(FColor((Rgb >> 16) & 0xff, (Rgb >> 8) & 0xff, Rgb & 0xff));
		}

		template <typename T>
		T* LoadQuiet(const FString& Path)
		{
			return LoadObject<T>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
		}

		/** "x y z qx qy qz qw s" or "... sx sy sz" (DefaultGame.ini groom fits) as a transform; false if malformed. */
		bool ParseFit(const FString& Fit, FTransform& Out)
		{
			TArray<FString> Parts;
			Fit.ParseIntoArrayWS(Parts);
			if (Parts.Num() != 8 && Parts.Num() != 10)
			{
				return false;
			}
			const auto At = [&Parts](int32 Index) { return FCString::Atod(*Parts[Index]); };
			const FVector Scale = Parts.Num() == 10 ? FVector(At(7), At(8), At(9)) : FVector(At(7));
			Out = FTransform(FQuat(At(3), At(4), At(5), At(6)), FVector(At(0), At(1), At(2)), Scale);
			return true;
		}

		bool FindFit(const TCHAR* Section, const FString& Name, FTransform& Out)
		{
			FString Fit;
			return GConfig && GConfig->GetString(Section, *Name, Fit, GGameIni) && ParseFit(Fit, Out);
		}

		UGroomComponent* AddGroom(AActor* Owner, USkeletalMeshComponent* Body, UGroomAsset* Groom, const FTransform& Fit, const TCHAR* Slot)
		{
			UGroomComponent* Component = NewObject<UGroomComponent>(Owner, FName(*FString::Printf(TEXT("Fighter%s"), Slot)));
			Component->SetGroomAsset(Groom);
			Component->SetupAttachment(Body, TEXT("head"));
			Component->SetRelativeTransform(Fit);
			Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			return Component;
		}

		/** The hair shader's natural pigment on every material of a groom (dye stays at its white default). */
		void ColourGroom(UGroomComponent* Groom, const FHairColour& Colour)
		{
			for (int32 Index = 0; Index < Groom->GetNumMaterials(); ++Index)
			{
				if (UMaterialInstanceDynamic* Material = Groom->CreateDynamicMaterialInstance(Index))
				{
					Material->SetScalarParameterValue(TEXT("hairMelanin"), Colour.Melanin);
					Material->SetScalarParameterValue(TEXT("hairRedness"), Colour.Redness);
					Material->SetScalarParameterValue(TEXT("WhiteAmount"), Colour.White);
				}
			}
		}
	}

	const TArray<FSkin>& GetSkins()
	{
		static TArray<FSkin> Skins;
		if (Skins.IsEmpty() && GConfig)
		{
			TArray<FString> Entries;
			GConfig->GetArray(TEXT("OpenStance.CreatorSkin"), TEXT("Skin"), Entries, GGameIni);
			for (const FString& Entry : Entries)
			{
				FString Key, Rgb;
				if (Entry.Split(TEXT("|"), &Key, &Rgb))
				{
					Skins.Add({ Key.TrimStartAndEnd(), Hex(FParse::HexNumber(*Rgb.TrimStartAndEnd())) });
				}
			}
		}
		return Skins;
	}

	const TArray<FHairStyle>& GetHairStyles()
	{
		static TArray<FHairStyle> Styles;
		if (Styles.IsEmpty() && GConfig)
		{
			TArray<FString> Entries;
			GConfig->GetArray(TEXT("OpenStance.CreatorHair"), TEXT("Style"), Entries, GGameIni);
			for (const FString& Entry : Entries)
			{
				TArray<FString> Parts;
				Entry.ParseIntoArray(Parts, TEXT("|"));
				if (Parts.Num() == 3)
				{
					Styles.Add({ Parts[0], Parts[1], Parts[2] });
				}
			}
		}
		return Styles;
	}

	const TArray<FHairColour>& GetHairColours()
	{
		// Natural pigments only (Docs/Character_Customization.md: melanin, redness and greying; no dye).
		static const TArray<FHairColour> Colours =
		{
			{ TEXT("Black"), 0.96f, 0.05f, 0.0f, Hex(0x1a1411) },
			{ TEXT("Dark Brown"), 0.90f, 0.10f, 0.0f, Hex(0x2e1f16) },
			{ TEXT("Brown"), 0.80f, 0.18f, 0.0f, Hex(0x4a3020) },
			{ TEXT("Light Brown"), 0.62f, 0.25f, 0.0f, Hex(0x6e4c30) },
			{ TEXT("Dark Blonde"), 0.52f, 0.28f, 0.0f, Hex(0x8c6a45) },
			{ TEXT("Blonde"), 0.36f, 0.32f, 0.0f, Hex(0xb8935e) },
			{ TEXT("Auburn"), 0.66f, 0.62f, 0.0f, Hex(0x7a3a20) },
			{ TEXT("Red"), 0.50f, 0.85f, 0.0f, Hex(0xa0502a) },
			{ TEXT("Grey"), 0.50f, 0.10f, 0.75f, Hex(0x9a968f) },
		};
		return Colours;
	}

	const TArray<FEyeColour>& GetEyeColours()
	{
		// The natural presets of Docs/Character_Customization.md (MetaHuman's iris chart: U blue-grey to brown, V dark to
		// light). One-colour irises take a darker second colour of the same hue, as MetaHuman Creator's presets do.
		static const TArray<FEyeColour> Colours =
		{
			{ TEXT("Dark Brown"), 0.82f, 0.15f, 0.82f, 0.10f, Hex(0x392819) },
			{ TEXT("Brown"), 0.75f, 0.45f, 0.75f, 0.31f, Hex(0x5b432b) },
			{ TEXT("Amber"), 0.65f, 0.75f, 0.65f, 0.52f, Hex(0x6c5639) },
			{ TEXT("Hazel"), 0.42f, 0.60f, 0.72f, 0.45f, Hex(0x4f5344) },
			{ TEXT("Green"), 0.40f, 0.60f, 0.40f, 0.42f, Hex(0x4c5446) },
			{ TEXT("Blue"), 0.15f, 0.55f, 0.15f, 0.38f, Hex(0x454d5b) },
			{ TEXT("Grey"), 0.08f, 0.85f, 0.08f, 0.60f, Hex(0x606570) },
		};
		return Colours;
	}

	TArray<FString> GetFaceKeys(EOpenStanceBodyType BodyType, EOpenStanceSex Sex)
	{
		TArray<FString> Keys;
		for (const FOpenStanceFighterProfile& Fighter : OpenStanceMenuContent::GetRoster())
		{
			if (Fighter.BodyType == BodyType && Fighter.Sex == Sex)
			{
				Keys.Add(OpenStanceMenuContent::GetPortraitKey(Fighter));
			}
		}
		return Keys;
	}

	FString GetFaceKey(const FOpenStanceFighterAppearance& Look)
	{
		const TArray<FString> Keys = GetFaceKeys(Look.BodyType, Look.Sex);
		return Keys.IsEmpty() ? FString() : Keys[FMath::Clamp(Look.FaceIndex, 0, Keys.Num() - 1)];
	}

	void Clamp(FOpenStanceFighterAppearance& Look)
	{
		const auto Into = [](int32& Index, int32 Count) { Index = Count > 0 ? FMath::Clamp(Index, 0, Count - 1) : 0; };
		Into(Look.FaceIndex, GetFaceKeys(Look.BodyType, Look.Sex).Num());
		Into(Look.SkinIndex, GetSkins().Num());
		Into(Look.HairStyleIndex, GetHairStyles().Num());
		Into(Look.HairIndex, GetHairColours().Num());
		Into(Look.EyeIndex, GetEyeColours().Num());
	}

	FOpenStanceFighterProfile MakeProfile(const FString& Name, const FOpenStanceFighterAppearance& Look)
	{
		FOpenStanceFighterProfile Profile;
		Profile.Name = Name;
		Profile.Sex = Look.Sex;
		Profile.BodyType = Look.BodyType;
		Profile.Style = Look.Style;
		Profile.Overall = 60;
		return Profile;
	}

	TArray<UGroomComponent*> AddGrooms(AActor* Owner, USkeletalMeshComponent* Body, const FString& FaceKey, bool bHair,
		const FOpenStanceFighterAppearance* Look)
	{
		TArray<UGroomComponent*> Made;
		if (!Owner || !Body || FaceKey.IsEmpty())
		{
			return Made;
		}
		const TArray<FHairColour>& Colours = GetHairColours();
		const FHairColour* Colour = Look && Colours.IsValidIndex(Look->HairIndex) ? &Colours[Look->HairIndex] : nullptr;
		const FString Base = FString::Printf(TEXT("%s/Grooms/%s/"), MetaHumans, *FaceKey);
		for (const TCHAR* Slot : { TEXT("Hair"), TEXT("Eyebrows"), TEXT("Eyelashes") })
		{
			const bool bHairSlot = FCString::Strcmp(Slot, TEXT("Hair")) == 0;
			if (bHairSlot && !bHair)
			{
				continue;
			}
			UGroomAsset* Groom = nullptr;
			FTransform Fit;
			bool bOwnMaterials = true;
			const FHairStyle* Style = bHairSlot && Look && GetHairStyles().IsValidIndex(Look->HairStyleIndex) ? &GetHairStyles()[Look->HairStyleIndex] : nullptr;
			if (Style)
			{
				// The look's hairstyle on this face: every style is authored on one of two groom heads, each fitted onto
				// every face (Tools/Unreal/make_creator_options.py).
				Groom = LoadQuiet<UGroomAsset>(Style->GroomPath);
				bOwnMaterials = false;
				if (!Groom || !FindFit(TEXT("OpenStance.CreatorHairFits"), FaceKey + TEXT("_") + Style->Space, Fit))
				{
					continue;
				}
			}
			else
			{
				const FString BindingName = FString::Printf(TEXT("GB_Fighter_%s_%s"), *FaceKey, Slot);
				const UGroomBindingAsset* Binding = LoadQuiet<UGroomBindingAsset>(Base + BindingName + TEXT(".") + BindingName);
				Groom = Binding ? Binding->GetGroom() : nullptr;
				if (!Groom || !FindFit(TEXT("OpenStance.FighterGrooms"), FString::Printf(TEXT("%s_%s"), *FaceKey, Slot), Fit))
				{
					continue;
				}
			}
			UGroomComponent* Component = AddGroom(Owner, Body, Groom, Fit, Slot);
			if (bOwnMaterials)
			{
				for (int32 Index = 0; Index < 4; ++Index)
				{
					const FString MaterialName = FString::Printf(TEXT("MI_Fighter_%s_%s_%d"), *FaceKey, Slot, Index);
					if (UMaterialInterface* Material = LoadQuiet<UMaterialInterface>(Base + MaterialName + TEXT(".") + MaterialName))
					{
						Component->SetMaterial(Index, Material);
					}
				}
			}
			Component->RegisterComponent();
			if (Colour)
			{
				ColourGroom(Component, *Colour);
			}
			Made.Add(Component);
		}
		return Made;
	}

	void ApplyLook(USkeletalMeshComponent* Body, const FOpenStanceFighterAppearance& Look)
	{
		if (!Body)
		{
			return;
		}
		// The skin: another fighter's skin materials on this one's head and body (the textures fit every MetaHuman head).
		const TArray<FSkin>& Skins = GetSkins();
		if (Skins.IsValidIndex(Look.SkinIndex))
		{
			const FString& Key = Skins[Look.SkinIndex].Key;
			const auto SetSkin = [Body, &Key](const TCHAR* Slot, const TCHAR* Part)
			{
				const FString Name = FString::Printf(TEXT("MI_Fighter_%s_%s"), *Key, Part);
				UMaterialInterface* Material = LoadQuiet<UMaterialInterface>(FString::Printf(TEXT("%s/Materials/%s/%s.%s"), MetaHumans, *Key, *Name, *Name));
				const int32 Index = Body->GetMaterialIndex(Slot);
				if (Material && Index != INDEX_NONE)
				{
					Body->SetMaterial(Index, Material);
				}
			};
			SetSkin(TEXT("M_GrayTexture_Body"), TEXT("Body_body"));
			SetSkin(TEXT("M_GrayTexture_Head"), TEXT("Head_head"));
		}
		// The eyes: the iris colours on both eyes (they match by default).
		const TArray<FEyeColour>& Eyes = GetEyeColours();
		if (Eyes.IsValidIndex(Look.EyeIndex))
		{
			const FEyeColour& Eye = Eyes[Look.EyeIndex];
			for (const TCHAR* Slot : { TEXT("M_GrayTexture_Eyes"), TEXT("M_GrayTexture_Eyes_4") })
			{
				const int32 Index = Body->GetMaterialIndex(Slot);
				UMaterialInstanceDynamic* Material = Index != INDEX_NONE ? Body->CreateDynamicMaterialInstance(Index) : nullptr;
				if (Material)
				{
					Material->SetScalarParameterValue(TEXT("Iris Primary Color Hue"), Eye.PrimaryU);
					Material->SetScalarParameterValue(TEXT("Iris Primary Color Value"), Eye.PrimaryV);
					Material->SetScalarParameterValue(TEXT("Iris Secondary Color Hue"), Eye.SecondaryU);
					Material->SetScalarParameterValue(TEXT("Iris Secondary Color Value"), Eye.SecondaryV);
				}
			}
		}
	}

	namespace
	{
		FString& SlotOverride()
		{
			static FString Slot;
			return Slot;
		}
	}

	const TCHAR* SaveSlot()
	{
		return SlotOverride().IsEmpty() ? TEXT("CareerFighter") : *SlotOverride();
	}

	void SetSaveSlot(const FString& Slot)
	{
		SlotOverride() = Slot;
	}

	bool Save(const FString& Name, const FOpenStanceFighterAppearance& Look, const TCHAR* Slot)
	{
		UOpenStanceCreatedFighterSave* Saved = Cast<UOpenStanceCreatedFighterSave>(UGameplayStatics::CreateSaveGameObject(UOpenStanceCreatedFighterSave::StaticClass()));
		if (!Saved)
		{
			return false;
		}
		Saved->Name = Name;
		Saved->Look = Look;
		return UGameplayStatics::SaveGameToSlot(Saved, Slot ? Slot : SaveSlot(), 0);
	}

	bool Load(FString& OutName, FOpenStanceFighterAppearance& OutLook, const TCHAR* Slot)
	{
		const FString Name = Slot ? Slot : SaveSlot();
		if (!UGameplayStatics::DoesSaveGameExist(Name, 0))
		{
			return false;
		}
		const UOpenStanceCreatedFighterSave* Saved = Cast<UOpenStanceCreatedFighterSave>(UGameplayStatics::LoadGameFromSlot(Name, 0));
		if (!Saved)
		{
			return false;
		}
		OutName = Saved->Name;
		OutLook = Saved->Look;
		OutLook.bGearOn = true;
		Clamp(OutLook);
		return true;
	}
}
