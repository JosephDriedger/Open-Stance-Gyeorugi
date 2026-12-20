#include "Combat/OpenStanceCombatDebugSubsystem.h"
#include "Combat/OpenStanceMatchGear.h"
#include "Combat/OpenStanceProtectorProfiles.h"
#include "Animation/AnimSequenceBase.h"
#if WITH_EDITOR
#include "AnimationRuntime.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"
#endif
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GroomAsset.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Menu/OpenStanceCreatedFighter.h"
#include "Menu/OpenStanceMenuContent.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const TCHAR* TestSlot = TEXT("CareerFighter_AutomationTest");
	const TCHAR* Pieces = TEXT("/Game/Characters/Fighters/Pieces");

	template <typename T>
	T* LoadQuietForTest(const FString& Path)
	{
		return LoadObject<T>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	/** Keeps the test's fighter out of the player's save slot, and removes it afterwards. */
	struct FTestSlot
	{
		FTestSlot() { OpenStanceCreatedFighter::SetSaveSlot(TestSlot); UGameplayStatics::DeleteGameInSlot(TestSlot, 0); }
		~FTestSlot() { UGameplayStatics::DeleteGameInSlot(TestSlot, 0); OpenStanceCreatedFighter::SetSaveSlot(FString()); }
	};
}

/**
 * The creation suite's acceptance: a fighter made in the Fighter Creator is saved, loaded back unchanged and fights.
 *
 * For every build (body type and sex) a look is saved with a different face, skin, hairstyle, hair and eye colour and
 * fighting style, then loaded: every choice comes back. A match then resolves the saved fighter on Chung and on Hong
 * (UOpenStanceCombatDebugSubsystem::ResolveFighter, as os.Fighters chung=created does): the profile keeps the name, build
 * and style; the face is one of that build's premade heads, whose body, dobok, protector fit and all four gear pieces of
 * the side are there; the look's skin goes on the body's skin slots; the hairstyle has a fit on the face; and the clips the
 * match and the creator's preview play are there. Changing sex or build clamps the face to the new build's heads.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceCreatedFighterTest, "OpenStance.Creator.SaveLoadMatch", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceCreatedFighterTest::RunTest(const FString& Parameters)
{
	using namespace OpenStanceCreatedFighter;
	const FTestSlot Slot;
	TestTrue(TEXT("there are skins"), GetSkins().Num() >= 8);
	TestTrue(TEXT("there are hairstyles"), GetHairStyles().Num() >= 10);
	TestTrue(TEXT("there are hair colours"), GetHairColours().Num() >= 6);
	TestTrue(TEXT("there are eye colours"), GetEyeColours().Num() >= 5);

	const EOpenStanceBodyType Types[] = { EOpenStanceBodyType::Compact, EOpenStanceBodyType::LeanTall, EOpenStanceBodyType::Stocky, EOpenStanceBodyType::Tall, EOpenStanceBodyType::Medium };
	int32 Case = 0;
	for (const EOpenStanceBodyType Type : Types)
	{
		for (const EOpenStanceSex Sex : { EOpenStanceSex::Male, EOpenStanceSex::Female })
		{
			const FString Build = OpenStanceMatchGear::BuildKey(Type, Sex);
			const TArray<FString> Faces = GetFaceKeys(Type, Sex);
			TestEqual(*FString::Printf(TEXT("%s has three faces"), *Build), Faces.Num(), 3);

			FOpenStanceFighterAppearance Look;
			Look.Sex = Sex;
			Look.BodyType = Type;
			Look.Style = OpenStanceMenuContent::GetFightingStyles()[Case % OpenStanceMenuContent::GetFightingStyles().Num()];
			Look.FaceIndex = Case % 3;
			Look.SkinIndex = (Case * 3) % GetSkins().Num();
			Look.HairStyleIndex = (Case * 5) % GetHairStyles().Num();
			Look.HairIndex = Case % GetHairColours().Num();
			Look.EyeIndex = Case % GetEyeColours().Num();
			Look.RightEyeIndex = Case % 2 ? (Look.EyeIndex + 2) % GetEyeColours().Num() : INDEX_NONE;
			Look.CountryCode = OpenStanceMenuContent::GetNations()[(Case * 3) % OpenStanceMenuContent::GetNations().Num()].Code;
			Look.LeadLeg = Case % 2 ? EOpenStanceStance::LeftLead : EOpenStanceStance::RightLead;
			Look.StartingGuard = static_cast<EOpenStanceGuard>(Case % 4);
			const FString Name = FString::Printf(TEXT("Test Fighter %d"), Case);
			++Case;

			// Saved and loaded back
			TestTrue(*FString::Printf(TEXT("%s saves"), *Build), Save(Name, Look));
			FString LoadedName;
			FOpenStanceFighterAppearance Loaded;
			Loaded.SkinIndex = -1;
			if (!TestTrue(*FString::Printf(TEXT("%s loads"), *Build), Load(LoadedName, Loaded)))
			{
				continue;
			}
			TestEqual(TEXT("name"), LoadedName, Name);
			TestTrue(*FString::Printf(TEXT("%s look comes back unchanged"), *Build), Loaded.Sex == Look.Sex && Loaded.BodyType == Look.BodyType
				&& Loaded.Style == Look.Style && Loaded.FaceIndex == Look.FaceIndex && Loaded.SkinIndex == Look.SkinIndex
				&& Loaded.HairStyleIndex == Look.HairStyleIndex && Loaded.HairIndex == Look.HairIndex && Loaded.EyeIndex == Look.EyeIndex
				&& Loaded.RightEyeIndex == Look.RightEyeIndex && Loaded.CountryCode == Look.CountryCode && Loaded.LeadLeg == Look.LeadLeg
				&& Loaded.StartingGuard == Look.StartingGuard);

			// Into a match, on either side
			TStrongObjectPtr<UOpenStanceCombatDebugSubsystem> Combat(NewObject<UOpenStanceCombatDebugSubsystem>());
			Combat->RosterOverride[0] = Combat->RosterOverride[1] = UOpenStanceCombatDebugSubsystem::CreatedFighter;
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const TCHAR* SideName = Side == 0 ? TEXT("Chung") : TEXT("Hong");
				FOpenStanceFighterProfile Profile;
				FString Key;
				const FOpenStanceFighterAppearance* MatchLook = nullptr;
				if (!TestTrue(*FString::Printf(TEXT("%s resolves on %s"), *Build, SideName), Combat->ResolveFighter(Side, Profile, Key, MatchLook)))
				{
					continue;
				}
				TestEqual(TEXT("match name"), Profile.Name, Name);
				TestTrue(*FString::Printf(TEXT("%s keeps its build and style"), *Build), Profile.BodyType == Type && Profile.Sex == Sex && Profile.Style == Look.Style);
				TestEqual(TEXT("and its nation"), Profile.CountryCode, Look.CountryCode);
				TestTrue(TEXT("and its lead leg and guard"), MatchLook && MatchLook->LeadLeg == Look.LeadLeg && MatchLook->StartingGuard == Look.StartingGuard);
				TestEqual(*FString::Printf(TEXT("%s fights with its chosen face"), *Build), Key, Faces[Look.FaceIndex]);
				TestTrue(TEXT("match carries the look"), MatchLook && MatchLook->SkinIndex == Look.SkinIndex && MatchLook->HairIndex == Look.HairIndex);
				TestNotNull(*FString::Printf(TEXT("%s protector fit"), *Build), OpenStanceProtectorProfiles::Find(Build));
				for (const TCHAR* Part : OpenStanceMatchGear::Parts())
				{
					TestNotNull(*FString::Printf(TEXT("%s %s wears a %s"), *Build, SideName, Part), OpenStanceMatchGear::Load(Build, Part, Side));
				}
			}

			// The face's body and dobok, the look's skin on it, the hairstyle's fit on the face
			const FString Key = GetFaceKey(Look);
			USkeletalMesh* Body = LoadQuietForTest<USkeletalMesh>(FString::Printf(TEXT("%s/%s/SK_Fighter_%s_Body.SK_Fighter_%s_Body"), Pieces, *Key, *Key, *Key));
			TestNotNull(*FString::Printf(TEXT("%s body"), *Key), Body);
			for (const TCHAR* Garment : { TEXT("Trousers"), TEXT("Jacket"), TEXT("Belt") })
			{
				const FString Dobok = FString::Printf(TEXT("SK_Dobok_%s_%s"), *Build, Garment);
				TestNotNull(*FString::Printf(TEXT("%s"), *Dobok), LoadQuietForTest<USkeletalMesh>(FString::Printf(TEXT("%s/Dobok/%s/%s.%s"), Pieces, *Build, *Dobok, *Dobok)));
			}
			if (Body)
			{
				USkeletalMeshComponent* Component = NewObject<USkeletalMeshComponent>(GetTransientPackage());
				Component->SetSkeletalMesh(Body);
				ApplyLook(Component, Look);
				const FString SkinKey = GetSkins()[Look.SkinIndex].Key;
				const UMaterialInterface* Skin = Component->GetMaterial(Component->GetMaterialIndex(TEXT("M_GrayTexture_Body")));
				TestTrue(*FString::Printf(TEXT("%s wears %s's skin"), *Key, *SkinKey), Skin && Skin->GetName().Contains(SkinKey));
#if WITH_EDITOR
				// The left eye's slot is the fighter's own left eye: its geometry lies further toward the left clavicle than the
				// right eye's slot does.
				const FReferenceSkeleton& Skeleton = Body->GetRefSkeleton();
				const int32 LeftBone = Skeleton.FindBoneIndex(TEXT("clavicle_l"));
				const int32 RightBone = Skeleton.FindBoneIndex(TEXT("clavicle_r"));
				const FSkeletalMeshModel* Imported = Body->GetImportedModel();
				const auto SlotCentre = [Imported](int32 Slot, int32& Count)
				{
					FVector Sum = FVector::ZeroVector;
					Count = 0;
					for (const FSkelMeshSection& Section : Imported->LODModels[0].Sections)
					{
						if (Section.MaterialIndex == Slot)
						{
							for (const FSoftSkinVertex& Vertex : Section.SoftVertices)
							{
								Sum += FVector(Vertex.Position);
								++Count;
							}
						}
					}
					return Count > 0 ? Sum / Count : FVector::ZeroVector;
				};
				if (TestTrue(*FString::Printf(TEXT("%s has clavicles and its source model"), *Key), LeftBone != INDEX_NONE && RightBone != INDEX_NONE
					&& Imported && Imported->LODModels.Num() > 0))
				{
					const FVector ToLeft = (FAnimationRuntime::GetComponentSpaceTransformRefPose(Skeleton, LeftBone).GetLocation()
						- FAnimationRuntime::GetComponentSpaceTransformRefPose(Skeleton, RightBone).GetLocation()).GetSafeNormal();
					int32 LeftCount = 0, RightCount = 0;
					const FVector LeftEye = SlotCentre(Component->GetMaterialIndex(TEXT("M_GrayTexture_Eyes")), LeftCount);
					const FVector RightEye = SlotCentre(Component->GetMaterialIndex(TEXT("M_GrayTexture_Eyes_4")), RightCount);
					const double Apart = FVector::DotProduct(LeftEye - RightEye, ToLeft);
					TestTrue(*FString::Printf(TEXT("%s: the left eye's slot is on the fighter's left (%.1f cm left of the right eye's)"), *Key, Apart),
						LeftCount > 0 && RightCount > 0 && Apart > 3.0);
				}

#endif
				// Each eye its own iris (GDD 10.1): the left eye's slot, then the right's.
				const TPair<const TCHAR*, bool> EyeSlots[] = { { TEXT("M_GrayTexture_Eyes"), false }, { TEXT("M_GrayTexture_Eyes_4"), true } };
				for (const TPair<const TCHAR*, bool>& EyeSlot : EyeSlots)
				{
					const UMaterialInstanceDynamic* Eye = Cast<UMaterialInstanceDynamic>(Component->GetMaterial(Component->GetMaterialIndex(EyeSlot.Key)));
					float Hue = -1.0f;
					TestTrue(*FString::Printf(TEXT("%s %s has the look's iris"), *Key, EyeSlot.Key),
						Eye && Eye->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("Iris Primary Color Hue")), Hue)
						&& FMath::IsNearlyEqual(Hue, GetEyeColours()[GetEyeIndex(Look, EyeSlot.Value)].PrimaryU));
				}
			}
			const FHairStyle& Style = GetHairStyles()[Look.HairStyleIndex];
			TestNotNull(*FString::Printf(TEXT("%s groom"), *Style.Name), LoadQuietForTest<UGroomAsset>(Style.GroomPath));
			FString Fit;
			TestTrue(*FString::Printf(TEXT("%s fits %s"), *Style.Name, *Key), GConfig->GetString(TEXT("OpenStance.CreatorHairFits"), *(Key + TEXT("_") + Style.Space), Fit, GGameIni));
		}
	}

	// A sex or build change keeps the face index within the new build's heads
	FOpenStanceFighterAppearance Changed;
	Changed.FaceIndex = 7;
	Changed.SkinIndex = 99;
	Clamp(Changed);
	TestTrue(TEXT("clamped face"), Changed.FaceIndex == 2 && Changed.SkinIndex == GetSkins().Num() - 1);

	for (const TCHAR* Clip : { TEXT("Charyeot"), TEXT("Guard_High"), TEXT("Roundhouse_Trunk"), TEXT("Roundhouse_Trunk_Mirror") })
	{
		const FString Name = FString::Printf(TEXT("AS_Mocap_%s"), Clip);
		TestNotNull(*FString::Printf(TEXT("%s is there"), *Name), LoadQuietForTest<UAnimSequenceBase>(FString::Printf(TEXT("/Game/Animation/Mocap/%s.%s"), *Name, *Name)));
	}
	return true;
}

#endif
