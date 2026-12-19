#include "Combat/OpenStanceMatchGear.h"
#include "Combat/OpenStanceProtectorProfiles.h"
#include "Animation/AnimSequenceBase.h"
#include "Engine/SkeletalMesh.h"
#include "Materials/MaterialInterface.h"
#include "Misc/AutomationTest.h"
#include "Rendering/SkeletalMeshRenderData.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** The material on the most triangles of Mesh's first LOD: a protector's padded shell. */
	UMaterialInterface* LargestSurface(const USkeletalMesh* Mesh)
	{
		const FSkeletalMeshRenderData* Data = Mesh ? Mesh->GetResourceForRendering() : nullptr;
		if (!Data || Data->LODRenderData.Num() == 0)
		{
			return nullptr;
		}
		const FSkelMeshRenderSection* Largest = nullptr;
		for (const FSkelMeshRenderSection& Section : Data->LODRenderData[0].RenderSections)
		{
			if (!Largest || Section.NumTriangles > Largest->NumTriangles)
			{
				Largest = &Section;
			}
		}
		const TArray<FSkeletalMaterial>& Materials = Mesh->GetMaterials();
		return Largest && Materials.IsValidIndex(Largest->MaterialIndex) ? Materials[Largest->MaterialIndex].MaterialInterface.Get() : nullptr;
	}
}

/**
 * A fighter created later (not on the roster) wears its build's gear and protector fit: given only a body type, sex and
 * side, every build resolves to a protector profile (the arms rest on it and the guard arms come off it), all four gear
 * pieces, and a protector whose padded shell is the side's colour (Chung blue, Hong red). The Tall_Female protector's
 * shell had been left on a white yoke material by a re-import. The clips the match plays in its guards and kicks are
 * there for both leads.
 *
 * The creation suite's acceptance (save a new fighter, load it into a match with the right gear on the Chung and Hong
 * sides) is OpenStance.Creator.SaveLoadMatch (OpenStanceCreatedFighterTest.cpp).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceMatchGearByBuildTest, "OpenStance.Gear.ByBuild", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceMatchGearByBuildTest::RunTest(const FString& Parameters)
{
	const EOpenStanceBodyType Types[] = { EOpenStanceBodyType::Compact, EOpenStanceBodyType::LeanTall, EOpenStanceBodyType::Stocky, EOpenStanceBodyType::Tall, EOpenStanceBodyType::Medium };
	for (const EOpenStanceBodyType Type : Types)
	{
		for (const EOpenStanceSex Sex : { EOpenStanceSex::Male, EOpenStanceSex::Female })
		{
			const FString Build = OpenStanceMatchGear::BuildKey(Type, Sex);
			TestNotNull(*FString::Printf(TEXT("%s has a protector profile"), *Build), OpenStanceProtectorProfiles::Find(Build));
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const TCHAR* SideName = Side == 0 ? TEXT("Chung") : TEXT("Hong");
				for (const TCHAR* Part : OpenStanceMatchGear::Parts())
				{
					TestNotNull(*FString::Printf(TEXT("%s %s wears a %s"), *Build, SideName, Part), OpenStanceMatchGear::Load(Build, Part, Side));
				}
				UMaterialInterface* Shell = LargestSurface(OpenStanceMatchGear::Load(Build, TEXT("Protector"), Side));
				FLinearColor Colour = FLinearColor::White;
				const bool bHasColour = Shell && Shell->GetVectorParameterValue(FHashedMaterialParameterInfo(TEXT("Param")), Colour);
				TestTrue(*FString::Printf(TEXT("%s %s protector shell has a colour"), *Build, SideName), bHasColour);
				if (bHasColour)
				{
					TestTrue(*FString::Printf(TEXT("%s %s protector shell is %s (%s)"), *Build, SideName, Side == 0 ? TEXT("blue") : TEXT("red"),
						*Shell->GetName()), Side == 0 ? Colour.B > Colour.R + 0.1f : Colour.R > Colour.B + 0.1f);
				}
			}
		}
	}
	for (const TCHAR* Clip : { TEXT("GuardChange_LowToMixed"), TEXT("Roundhouse_Trunk"), TEXT("Guard_High") })
	{
		for (const TCHAR* Suffix : { TEXT(""), TEXT("_Mirror") })
		{
			const FString Name = FString::Printf(TEXT("AS_Mocap_%s%s"), Clip, Suffix);
			TestNotNull(*FString::Printf(TEXT("%s is there"), *Name),
				LoadObject<UAnimSequenceBase>(nullptr, *FString::Printf(TEXT("/Game/Animation/Mocap/%s.%s"), *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet));
		}
	}
	return true;
}

#endif
