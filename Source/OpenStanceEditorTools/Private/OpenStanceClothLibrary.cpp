#include "OpenStanceClothLibrary.h"

#include "ClothingAsset.h"
#include "ClothingAssetFactoryInterface.h"
#include "ClothingSystemEditorInterfaceModule.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Modules/ModuleManager.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "PhysicsEngine/PhysicsConstraintTemplate.h"
#include "PointWeightMap.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"
#include "SkeletalMeshClothingSystemUtilities.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Chaos/SkinnedTriangleMesh.h"
#include "ChaosCloth/ChaosClothConfig.h"
#include "PhysicsAssetUtils.h"
#include "PhysicsEngine/SkinnedTriangleMeshElem.h"
#include "UObject/Package.h"
#include "Engine/StaticMesh.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshAttributes.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Interfaces/ITargetPlatformManagerModule.h"
#include "LODUtilities.h"
#include "SkeletalMeshReductionSettings.h"

namespace OpenStanceCloth
{
	/** Sections with more vertices than this simulate their LOD 1 proxy when the mesh has one (the belt stays as drawn). */
	static constexpr int32 ProxyMinVerts = 2000;
	/** Radius (cm) of the proxy triangles a drawn vertex follows (FClothLODDataCommon::SkinningKernelRadius). */
	static constexpr float ProxyKernelCm = 10.0f;

	static float SmoothStep(float Edge0, float Edge1, float X)
	{
		if (FMath::IsNearlyEqual(Edge0, Edge1))
		{
			return X <= Edge1 ? 1.0f : 0.0f;
		}
		const float T = FMath::Clamp((X - Edge0) / (Edge1 - Edge0), 0.0f, 1.0f);
		return T * T * (3.0f - 2.0f * T);
	}

	// cm: the backstop sphere behind a vertex; large, so it acts as the plane of the skinned surface
	static constexpr float BackstopRadiusCm = 25.0f;
}

void UOpenStanceClothLibrary::RemoveUnusedClothingAssets(USkeletalMesh* Mesh)
{
	// Unbinding a section keeps its clothing asset in the mesh; drop assets no section refers to
	if (!Mesh || !Mesh->GetImportedModel())
	{
		return;
	}
	TSet<FGuid> UsedGuids;
	for (const FSkeletalMeshLODModel& Lod : Mesh->GetImportedModel()->LODModels)
	{
		for (const FSkelMeshSection& Section : Lod.Sections)
		{
			if (Section.HasClothingData())
			{
				UsedGuids.Add(Section.ClothingData.AssetGuid);
			}
		}
	}
	Mesh->GetMeshClothingAssets().RemoveAll([&UsedGuids](const TObjectPtr<UClothingAssetBase>& Asset)
	{
		return !Asset || !UsedGuids.Contains(Asset->GetAssetGuid());
	});
}

FString UOpenStanceClothLibrary::SetupSectionCloth(USkeletalMesh* Mesh, int32 SectionIndex, UPhysicsAsset* PhysicsAsset,
	float PinZ, float FreeZ, float MaxDistance, FVector BoxMin, FVector BoxMax)
{
	FOpenStanceClothRule Rule;
	Rule.PinZ = PinZ;
	Rule.FreeZ = FreeZ;
	Rule.MaxDistance = MaxDistance;
	Rule.BoxMin = BoxMin;
	Rule.BoxMax = BoxMax;
	return SetupSectionClothRules(Mesh, SectionIndex, PhysicsAsset, { Rule });
}

int32 UOpenStanceClothLibrary::FindSectionForMaterialSlot(USkeletalMesh* Mesh, FName SlotName)
{
	if (!Mesh || !Mesh->GetImportedModel() || !Mesh->GetImportedModel()->LODModels.IsValidIndex(0))
	{
		return -1;
	}
	const TArray<FSkeletalMaterial>& Materials = Mesh->GetMaterials();
	const TArray<FSkelMeshSection>& Sections = Mesh->GetImportedModel()->LODModels[0].Sections;
	for (int32 Index = 0; Index < Sections.Num(); ++Index)
	{
		const int32 Slot = Sections[Index].MaterialIndex;
		if (Materials.IsValidIndex(Slot) && Materials[Slot].MaterialSlotName == SlotName)
		{
			return Index;
		}
	}
	return -1;
}

FBox UOpenStanceClothLibrary::GetSectionBounds(USkeletalMesh* Mesh, int32 SectionIndex)
{
	FBox Bounds(ForceInit);
	if (!Mesh || !Mesh->GetImportedModel() || !Mesh->GetImportedModel()->LODModels.IsValidIndex(0))
	{
		return Bounds;
	}
	const FSkeletalMeshLODModel& LodModel = Mesh->GetImportedModel()->LODModels[0];
	if (!LodModel.Sections.IsValidIndex(SectionIndex))
	{
		return Bounds;
	}
	for (const FSoftSkinVertex& Vertex : LodModel.Sections[SectionIndex].SoftVertices)
	{
		Bounds += FVector(Vertex.Position);
	}
	return Bounds;
}

FString UOpenStanceClothLibrary::SetupSectionClothRules(USkeletalMesh* Mesh, int32 SectionIndex, UPhysicsAsset* PhysicsAsset,
	const TArray<FOpenStanceClothRule>& Rules, float KinematicBelowCm, bool bSimulateProxy)
{
	if (!Mesh || !Mesh->GetImportedModel() || !Mesh->GetImportedModel()->LODModels.IsValidIndex(0))
	{
		return TEXT("ERROR: invalid mesh");
	}
	const FSkeletalMeshLODModel& LodModel = Mesh->GetImportedModel()->LODModels[0];
	if (!LodModel.Sections.IsValidIndex(SectionIndex))
	{
		return FString::Printf(TEXT("ERROR: section %d out of range (%d sections)"), SectionIndex, LodModel.Sections.Num());
	}

	Mesh->Modify();
	if (LodModel.Sections[SectionIndex].HasClothingData())
	{
		FScopedSkeletalMeshPostEditChange RemoveScope(Mesh);
		Mesh->RemoveClothingAsset(0, SectionIndex);
	}

	FScopedSkeletalMeshPostEditChange EditScope(Mesh);

	// A big section simulates its LOD 1 copy (BuildClothProxyLod) and the drawn LOD 0 section is skinned to it, mesh to mesh
	int32 SourceLod = 0;
	int32 SourceSection = SectionIndex;
	const FSkeletalMeshModel* Model = Mesh->GetImportedModel();
	if (bSimulateProxy && Model->LODModels.Num() > 1 && LodModel.Sections[SectionIndex].NumVertices > OpenStanceCloth::ProxyMinVerts)
	{
		const TArray<FSkelMeshSection>& ProxySections = Model->LODModels[1].Sections;
		for (int32 Proxy = 0; Proxy < ProxySections.Num(); ++Proxy)
		{
			if (ProxySections[Proxy].MaterialIndex == LodModel.Sections[SectionIndex].MaterialIndex && !ProxySections[Proxy].HasClothingData())
			{
				SourceLod = 1;
				SourceSection = Proxy;
				break;
			}
		}
	}

	FSkeletalMeshClothBuildParams Params;
	Params.AssetName = FString::Printf(TEXT("%s_Cloth_%d"), *Mesh->GetName(), SectionIndex);
	Params.LodIndex = SourceLod;
	Params.SourceSection = SourceSection;
	Params.bRemoveFromMesh = false;
	Params.PhysicsAsset = PhysicsAsset;

	FClothingSystemEditorInterfaceModule& ClothingEditorModule =
		FModuleManager::LoadModuleChecked<FClothingSystemEditorInterfaceModule>("ClothingSystemEditorInterface");
	UClothingAssetFactoryBase* Factory = ClothingEditorModule.GetClothingAssetFactory();
	UClothingAssetCommon* Asset = Factory ? Cast<UClothingAssetCommon>(Factory->CreateFromSkeletalMesh(Mesh, Params)) : nullptr;
	if (!Asset || Asset->LodData.Num() == 0)
	{
		return TEXT("ERROR: clothing asset creation failed");
	}
	Mesh->AddClothingAsset(Asset);

	// Max Distance from the height rule, pinned outside the box. It is written as an enabled painted mask: ApplyParameterMasks
	// clears the physical mesh's weight maps and rebuilds them from the masks, so a value written straight into
	// PhysicalMeshData is wiped and every particle stays kinematic (the cloth then just follows the skinning).
	FClothLODDataCommon& Lod = Asset->LodData[0];
	FClothPhysicalMeshData& PhysMesh = Lod.PhysicalMeshData;
	Lod.PointWeightMaps.RemoveAll([](const FPointWeightMap& Mask)
	{
		return Mask.CurrentTarget == (uint8)EWeightMapTargetCommon::MaxDistance;
	});
	FPointWeightMap& MaxDistances = Lod.PointWeightMaps.AddDefaulted_GetRef();
	MaxDistances.Name = TEXT("MaxDistance");
	MaxDistances.CurrentTarget = (uint8)EWeightMapTargetCommon::MaxDistance;
	MaxDistances.bEnabled = true;
	const int32 NumVerts = PhysMesh.Vertices.Num();
	MaxDistances.Values.SetNum(NumVerts);
	TArray<bool> Backstopped;
	Backstopped.Init(false, NumVerts);
	int32 NumDynamic = 0;
	// How much of a rule with BoneWords applies to a vertex: its skin weight on the matching bones, over FullBoneWeight.
	const auto BoneShare = [&PhysMesh, Asset](const FOpenStanceClothRule& Rule, int32 Index) -> float
	{
		if (Rule.BoneWords.Num() == 0)
		{
			return 1.0f;
		}
		float Weight = 0.0f;
		if (PhysMesh.BoneData.IsValidIndex(Index))
		{
			const FClothVertBoneData& Data = PhysMesh.BoneData[Index];
			for (int32 Influence = 0; Influence < Data.NumInfluences; ++Influence)
			{
				const int32 Bone = Data.BoneIndices[Influence];
				const FString Name = Asset->UsedBoneNames.IsValidIndex(Bone) ? Asset->UsedBoneNames[Bone].ToString() : FString();
				if (Rule.BoneWords.ContainsByPredicate([&Name](const FString& Word) { return Name.Contains(Word); }))
				{
					Weight += Data.BoneWeights[Influence];
				}
			}
		}
		return FMath::Clamp(Weight / FMath::Max(Rule.FullBoneWeight, 0.01f), 0.0f, 1.0f);
	};
	for (int32 Index = 0; Index < NumVerts; ++Index)
	{
		const FVector Position(PhysMesh.Vertices[Index]);
		float Value = 0.0f;
		for (const FOpenStanceClothRule& Rule : Rules)
		{
			if (FBox(Rule.BoxMin, Rule.BoxMax).IsInsideOrOn(Position))
			{
				if (Rule.bLimit)
				{
					continue;
				}
				// PinZ is above FreeZ: weight rises from 0 at PinZ to 1 at FreeZ as the vertex gets lower
				const float RuleValue = Rule.MaxDistance * OpenStanceCloth::SmoothStep(Rule.PinZ, Rule.FreeZ, Position.Z) * BoneShare(Rule, Index);
				Value = FMath::Max(Value, RuleValue);
				Backstopped[Index] |= Rule.bBackstop && RuleValue > 0.0f;
			}
		}
		for (const FOpenStanceClothRule& Rule : Rules)
		{
			if (Rule.bLimit && FBox(Rule.BoxMin, Rule.BoxMax).IsInsideOrOn(Position))
			{
				Value = FMath::Lerp(Value, FMath::Min(Value, Rule.MaxDistance), BoneShare(Rule, Index));
			}
		}
		if (Value < KinematicBelowCm)
		{
			Value = 0.0f;
			Backstopped[Index] = false;
		}
		MaxDistances.Values[Index] = Value;
		NumDynamic += Value > 0.1f ? 1 : 0;
	}
	// Backstop on the moving vertices of rules that ask for it (bBackstop): a large sphere just behind the skinned surface, so the cloth swings out and back
	// but never sinks behind where the skinning puts it. Chaos cloth cannot collide with the other layers of the same
	// merged mesh, so without it the jacket skirt sagged into the trousers under it and its hem read as torn.
	Lod.PointWeightMaps.RemoveAll([](const FPointWeightMap& Mask)
	{
		return Mask.CurrentTarget == (uint8)EWeightMapTargetCommon::BackstopDistance
			|| Mask.CurrentTarget == (uint8)EWeightMapTargetCommon::BackstopRadius;
	});
	FPointWeightMap& BackstopDistances = Lod.PointWeightMaps.AddDefaulted_GetRef();
	BackstopDistances.Name = TEXT("BackstopDistance");
	BackstopDistances.CurrentTarget = (uint8)EWeightMapTargetCommon::BackstopDistance;
	BackstopDistances.bEnabled = true;
	BackstopDistances.Values.Init(0.0f, NumVerts);
	FPointWeightMap& BackstopRadii = Lod.PointWeightMaps.AddDefaulted_GetRef();
	BackstopRadii.Name = TEXT("BackstopRadius");
	BackstopRadii.CurrentTarget = (uint8)EWeightMapTargetCommon::BackstopRadius;
	BackstopRadii.bEnabled = true;
	BackstopRadii.Values.SetNum(NumVerts);
	for (int32 Index = 0; Index < NumVerts; ++Index)
	{
		BackstopRadii.Values[Index] = Backstopped[Index] ? OpenStanceCloth::BackstopRadiusCm : 0.0f;
	}
	Asset->PhysicsAsset = PhysicsAsset;
	Asset->ApplyParameterMasks(true, true);
	// A drawn section skinned to a coarser proxy follows several of its triangles, not only the nearest one: with one, the
	// drawn folds cracked where neighbouring vertices took different triangles and dipped into the body where the proxy is smoother
	if (SourceLod > 0)
	{
		Lod.bUseMultipleInfluences = true;
		Lod.SkinningKernelRadius = OpenStanceCloth::ProxyKernelCm;
	}

	// Nothing in the section may move: it stays plain skinning, which draws the same shape at no simulation cost
	if (KinematicBelowCm > 0.0f && NumDynamic == 0)
	{
		RemoveUnusedClothingAssets(Mesh);
		Mesh->MarkPackageDirty();
		return FString::Printf(TEXT("%d verts, 0 dynamic: left skinned (no vertex may move %.2f cm)"), NumVerts, KinematicBelowCm);
	}

	FString Error;
	if (!FSkeletalMeshClothingSystemUtilities::AssignClothingToSection(Mesh, Asset, 0, SectionIndex, 0, &Error))
	{
		return FString::Printf(TEXT("ERROR: could not assign cloth to section: %s"), *Error);
	}
	RemoveUnusedClothingAssets(Mesh);
	Mesh->MarkPackageDirty();
	// Read back what the simulation will use.
	int32 Applied = 0;
	if (const FPointWeightMap* Final = Asset->LodData[0].PhysicalMeshData.FindWeightMap(EWeightMapTargetCommon::MaxDistance))
	{
		for (const float Value : Final->Values)
		{
			Applied += Value > 0.1f ? 1 : 0;
		}
	}
	return FString::Printf(TEXT("%d sim verts, %d dynamic (%d after masks applied)"), NumVerts, NumDynamic, Applied);
}

FString UOpenStanceClothLibrary::InflateCapsules(UPhysicsAsset* PhysicsAsset, const TArray<FString>& BonePrefixes, float Delta)
{
	if (!PhysicsAsset)
	{
		return TEXT("ERROR: no physics asset");
	}
	PhysicsAsset->Modify();
	TArray<FString> Grown;
	for (USkeletalBodySetup* Setup : PhysicsAsset->SkeletalBodySetups)
	{
		if (!Setup)
		{
			continue;
		}
		const FString Bone = Setup->BoneName.ToString();
		if (!BonePrefixes.ContainsByPredicate([&Bone](const FString& Prefix) { return Bone.StartsWith(Prefix); }))
		{
			continue;
		}
		Setup->Modify();
		for (FKSphylElem& Capsule : Setup->AggGeom.SphylElems)
		{
			Grown.Add(FString::Printf(TEXT("%s %.1f->%.1f"), *Bone, Capsule.Radius, Capsule.Radius + Delta));
			Capsule.Radius += Delta;
		}
		for (FKSphereElem& Sphere : Setup->AggGeom.SphereElems)
		{
			Grown.Add(FString::Printf(TEXT("%s sphere %.1f->%.1f"), *Bone, Sphere.Radius, Sphere.Radius + Delta));
			Sphere.Radius += Delta;
		}
		Setup->InvalidatePhysicsData();
		Setup->CreatePhysicsMeshes();
	}
	PhysicsAsset->MarkPackageDirty();
	return FString::Join(Grown, TEXT(", "));
}

FString UOpenStanceClothLibrary::PrepareArmBodies(UPhysicsAsset* PhysicsAsset, const TArray<FString>& SimulatedPrefixes)
{
	if (!PhysicsAsset)
	{
		return TEXT("ERROR: no physics asset");
	}
	PhysicsAsset->Modify();
	int32 Simulated = 0, Kinematic = 0;
	for (USkeletalBodySetup* Setup : PhysicsAsset->SkeletalBodySetups)
	{
		if (!Setup)
		{
			continue;
		}
		Setup->Modify();
		const FString Bone = Setup->BoneName.ToString();
		if (SimulatedPrefixes.ContainsByPredicate([&Bone](const FString& Prefix) { return Bone.StartsWith(Prefix); }))
		{
			Setup->PhysicsType = PhysType_Simulated;
			Setup->DefaultInstance.SetEnableGravity(false);
			Setup->DefaultInstance.bUseCCD = true;   // a punch moves a fist several cm a frame: it must not pass the shell
			Setup->DefaultInstance.SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			++Simulated;
		}
		else
		{
			Setup->PhysicsType = PhysType_Kinematic;
			Setup->DefaultInstance.SetCollisionEnabled(ECollisionEnabled::NoCollision);
			++Kinematic;
		}
	}
	// The arms' joints turn freely: the ragdoll's limits (for a fall) kept a guard's fist from crossing the chest, and here
	// the animation, through the drives, is what shapes the arm.
	int32 Freed = 0, Motors = 0;
	for (UPhysicsConstraintTemplate* Constraint : PhysicsAsset->ConstraintSetup)
	{
		if (!Constraint)
		{
			continue;
		}
		const FString Child = Constraint->DefaultInstance.ConstraintBone1.ToString();
		if (!SimulatedPrefixes.ContainsByPredicate([&Child](const FString& Prefix) { return Child.StartsWith(Prefix); }))
		{
			continue;
		}
		Constraint->Modify();
		Constraint->DefaultInstance.SetAngularSwing1Motion(EAngularConstraintMotion::ACM_Free);
		Constraint->DefaultInstance.SetAngularSwing2Motion(EAngularConstraintMotion::ACM_Free);
		Constraint->DefaultInstance.SetAngularTwistMotion(EAngularConstraintMotion::ACM_Free);
		Constraint->DefaultInstance.SetDisableCollision(true);
		// No joint motors either: a ragdoll's drives toward its reference pose (arms down at the sides) would hold the arm
		// against the physical animation's pull.
		FConstraintProfileProperties& Profile = Constraint->DefaultInstance.ProfileInstance;
		for (FConstraintDrive* Drive : { &Profile.AngularDrive.SlerpDrive, &Profile.AngularDrive.SwingDrive, &Profile.AngularDrive.TwistDrive,
			&Profile.LinearDrive.XDrive, &Profile.LinearDrive.YDrive, &Profile.LinearDrive.ZDrive })
		{
			Motors += (Drive->bEnablePositionDrive || Drive->bEnableVelocityDrive) ? 1 : 0;
			Drive->bEnablePositionDrive = false;
			Drive->bEnableVelocityDrive = false;
		}
		Constraint->SetDefaultProfile(Constraint->DefaultInstance);
		++Freed;
	}
	FString Damping;
	for (USkeletalBodySetup* Setup : PhysicsAsset->SkeletalBodySetups)
	{
		if (Setup && Setup->PhysicsType == PhysType_Simulated)
		{
			Damping += FString::Printf(TEXT(" %s lin %.2f ang %.2f"), *Setup->BoneName.ToString(), Setup->DefaultInstance.LinearDamping, Setup->DefaultInstance.AngularDamping);
		}
	}
	PhysicsAsset->UpdateBodySetupIndexMap();
	PhysicsAsset->MarkPackageDirty();
	return FString::Printf(TEXT("%d simulated, %d kinematic, %d joints freed, %d joint motors turned off; damping%s"), Simulated, Kinematic, Freed, Motors, *Damping);
}

FString UOpenStanceClothLibrary::DescribeClothSimulation(USkeletalMeshComponent* Component)
{
	if (!Component)
	{
		return TEXT("no component");
	}
	static TMap<TWeakObjectPtr<USkeletalMeshComponent>, TArray<FVector3f>> Previous;
	// Stalls until this frame's cloth task finishes, so the data is complete.
	const TMap<int32, FClothSimulData>& Data = Component->GetCurrentClothingData_AnyThread();
	TArray<FVector3f> Now;
	for (const TPair<int32, FClothSimulData>& Pair : Data)
	{
		// Simulation positions are in the sim space given by the data's transform; bring them to component space.
		const FTransform ToComponent = Pair.Value.Transform * Pair.Value.ComponentRelativeTransform;
		for (const FVector3f& Position : Pair.Value.Positions)
		{
			Now.Add(FVector3f(ToComponent.TransformPosition(FVector(Position))));
		}
	}
	float MinZ = Now.Num() ? TNumericLimits<float>::Max() : 0.0f;
	float MaxMove = 0.0f;
	const TArray<FVector3f>* Last = Previous.Find(Component);
	for (int32 Index = 0; Index < Now.Num(); ++Index)
	{
		MinZ = FMath::Min(MinZ, Now[Index].Z);
		if (Last && Last->Num() == Now.Num())
		{
			MaxMove = FMath::Max(MaxMove, FVector3f::Distance(Now[Index], (*Last)[Index]));
		}
	}
	Previous.Add(Component, Now);
	return FString::Printf(TEXT("%d assets, %d particles, min z %.1f, max move %.2f cm, sim suspended %s, cloth disabled %s, blend weight %.2f, render LOD %d"),
		Data.Num(), Now.Num(), MinZ, MaxMove, Component->IsClothingSimulationSuspended() ? TEXT("yes") : TEXT("no"),
		Component->bDisableClothSimulation ? TEXT("yes") : TEXT("no"), Component->ClothBlendWeight, Component->GetPredictedLODLevel());
}

FString UOpenStanceClothLibrary::BuildClothProxyLod(USkeletalMesh* Mesh, int32 TargetVerts)
{
	if (!Mesh || !Mesh->GetImportedModel() || !Mesh->GetImportedModel()->LODModels.IsValidIndex(0))
	{
		return TEXT("ERROR: invalid mesh");
	}
	RemoveClothProxyLod(Mesh);
	// The cloth on LOD 0 is rebuilt from the proxy (SetupSectionClothRules), and a section bound to cloth reduces badly
	RemoveAllCloth(Mesh);
	const int32 BaseVerts = Mesh->GetImportedModel()->LODModels[0].NumVertices;
	{
		FScopedSkeletalMeshPostEditChange EditScope(Mesh);
		Mesh->Modify();
		FSkeletalMeshLODInfo& Info = Mesh->AddLODInfo();
		FSkeletalMeshOptimizationSettings& Reduction = Info.ReductionSettings;
		Reduction.BaseLOD = 0;
		Reduction.ReductionMethod = SMOT_NumOfTriangles;
		Reduction.TerminationCriterion = SMTC_AbsNumOfVerts;
		Reduction.MaxNumOfVerts = static_cast<uint32>(FMath::Max(TargetVerts, 64));
		// Shape and skinning matter, UVs and shading do not: the proxy is never drawn
		Reduction.SilhouetteImportance = SMOI_Highest;
		Reduction.SkinningImportance = SMOI_Highest;
		Reduction.TextureImportance = SMOI_Off;
		Reduction.ShadingImportance = SMOI_Off;
		Reduction.bImproveTrianglesForCloth = true;
		Reduction.bRemapMorphTargets = false;
		Reduction.bMergeCoincidentVertBones = true;
		FSkeletalMeshUpdateContext Context;
		Context.SkeletalMesh = Mesh;
		FLODUtilities::SimplifySkeletalMeshLOD(Context, 1, GetTargetPlatformManagerRef().GetRunningTargetPlatform(), false);
	}
	const auto& Lods = Mesh->GetImportedModel()->LODModels;
	if (Lods.Num() < 2 || Lods[1].NumVertices == 0)
	{
		return TEXT("ERROR: reduction made no LOD 1 (is the Skeletal Mesh Simplifier plugin on?)");
	}
	FString Report = FString::Printf(TEXT("%d -> %d verts, sections"), BaseVerts, Lods[1].NumVertices);
	for (const FSkelMeshSection& Section : Lods[1].Sections)
	{
		Report += FString::Printf(TEXT(" %d:%d"), Section.MaterialIndex, Section.NumVertices);
	}
	return Report;
}

int32 UOpenStanceClothLibrary::RemoveClothProxyLod(USkeletalMesh* Mesh)
{
	if (!Mesh)
	{
		return 0;
	}
	if (Mesh->GetLODNum() > 1)
	{
		FScopedSkeletalMeshPostEditChange EditScope(Mesh);
		Mesh->Modify();
		FSkeletalMeshUpdateContext Context;
		Context.SkeletalMesh = Mesh;
		TArray<int32> Extra;
		for (int32 Lod = 1; Lod < Mesh->GetLODNum(); ++Lod)
		{
			Extra.Add(Lod);
		}
		FLODUtilities::RemoveLODs(Context, Extra);
	}
	return Mesh->GetLODNum();
}

void UOpenStanceClothLibrary::RemoveAllCloth(USkeletalMesh* Mesh)
{
	if (!Mesh || !Mesh->GetImportedModel() || !Mesh->GetImportedModel()->LODModels.IsValidIndex(0))
	{
		return;
	}
	Mesh->Modify();
	FScopedSkeletalMeshPostEditChange EditScope(Mesh);
	const int32 NumSections = Mesh->GetImportedModel()->LODModels[0].Sections.Num();
	for (int32 Section = 0; Section < NumSections; ++Section)
	{
		if (Mesh->GetImportedModel()->LODModels[0].Sections[Section].HasClothingData())
		{
			Mesh->RemoveClothingAsset(0, Section);
		}
	}
	RemoveUnusedClothingAssets(Mesh);
	Mesh->MarkPackageDirty();
}

FString UOpenStanceClothLibrary::DescribeCloth(USkeletalMesh* Mesh)
{
	if (!Mesh || !Mesh->GetImportedModel() || !Mesh->GetImportedModel()->LODModels.IsValidIndex(0))
	{
		return TEXT("no mesh");
	}
	const FSkeletalMeshLODModel& LodModel = Mesh->GetImportedModel()->LODModels[0];
	TArray<FString> Flags;
	for (const FSkelMeshSection& Section : LodModel.Sections)
	{
		// The renderer can only show the simulation where the section has mesh-to-mesh mapping data.
		Flags.Add(Section.HasClothingData()
			? FString::Printf(TEXT("cloth (%d mapped verts)"), Section.ClothMappingDataLODs.Num() ? Section.ClothMappingDataLODs[0].Num() : 0)
			: TEXT("-"));
	}
	return FString::Printf(TEXT("%d sections: [%s], %d clothing assets"), LodModel.Sections.Num(),
		*FString::Join(Flags, TEXT(", ")), Mesh->GetMeshClothingAssets().Num());
}

FString UOpenStanceClothLibrary::CreateMeshCollisionAsset(const FString& AssetPath, USkeletalMesh* PreviewMesh,
	const TArray<USkeletalMesh*>& Sources, const TArray<FString>& SkipSlotWords, const TArray<USkeletalMesh*>& InsideOnly,
	FVector KeepMin, FVector KeepMax)
{
	if (!PreviewMesh || Sources.Num() == 0)
	{
		return TEXT("ERROR: need a preview mesh and at least one source mesh");
	}
	const FString PackageName = FPackageName::ObjectPathToPackageName(AssetPath);
	const FString AssetName = FPackageName::GetLongPackageAssetName(PackageName);
	UPackage* Package = CreatePackage(*PackageName);
	Package->FullyLoad();
	UPhysicsAsset* PhysicsAsset = FindObject<UPhysicsAsset>(Package, *AssetName);
	if (!PhysicsAsset)
	{
		PhysicsAsset = NewObject<UPhysicsAsset>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
		FAssetRegistryModule::AssetCreated(PhysicsAsset);
	}
	PhysicsAsset->Modify();
	// Start empty: the colliders are rebuilt from the sources every time.
	while (PhysicsAsset->SkeletalBodySetups.Num() > 0)
	{
		FPhysicsAssetUtils::DestroyBody(PhysicsAsset, PhysicsAsset->SkeletalBodySetups.Num() - 1);
	}
	PhysicsAsset->SetPreviewMesh(PreviewMesh);

	FPhysAssetCreateParams Params;
	Params.GeomType = EFG_SkinnedTriangleMesh;
	FString Report = AssetName + TEXT(":");
	for (USkeletalMesh* Source : Sources)
	{
		if (!Source || !Source->GetImportedModel() || !Source->GetImportedModel()->LODModels.IsValidIndex(0))
		{
			return TEXT("ERROR: invalid source mesh");
		}
		// LOD 1 is the simulation proxy when there is one (BuildClothProxyLod): far fewer triangles to collide with
		const auto& SourceLods = Source->GetImportedModel()->LODModels;
		const FSkeletalMeshLODModel& Lod = SourceLods[SourceLods.Num() > 1 ? 1 : 0];
		const TArray<FSkeletalMaterial>& Materials = Source->GetMaterials();
		const FReferenceSkeleton& RefSkeleton = Source->GetRefSkeleton();

		// Weld the vertices the import split at UV and normal seams (same position), so the collider is one closed surface.
		TMap<FVector3f, int32> Welded;
		TArray<Chaos::FVec3f> Positions;
		TArray<Chaos::FWeightedInfluenceData> BoneData;
		TArray<int32> GlobalToWelded;
		GlobalToWelded.Init(INDEX_NONE, Lod.NumVertices);
		TArray<Chaos::TVec3<int32>> Elements;
		int32 SkippedSections = 0;
		for (const FSkelMeshSection& Section : Lod.Sections)
		{
			const FName SlotName = Materials.IsValidIndex(Section.MaterialIndex) ? Materials[Section.MaterialIndex].MaterialSlotName : NAME_None;
			if (SkipSlotWords.ContainsByPredicate([&SlotName](const FString& Word) { return SlotName.ToString().Contains(Word); }))
			{
				++SkippedSections;
				continue;
			}
			for (int32 Local = 0; Local < Section.SoftVertices.Num(); ++Local)
			{
				const FSoftSkinVertex& Vertex = Section.SoftVertices[Local];
				const int32* Existing = Welded.Find(Vertex.Position);
				int32 Index;
				if (Existing)
				{
					Index = *Existing;
				}
				else
				{
					Index = Positions.Emplace(Vertex.Position.X, Vertex.Position.Y, Vertex.Position.Z);
					Welded.Add(Vertex.Position, Index);
					Chaos::FWeightedInfluenceData& Data = BoneData.AddDefaulted_GetRef();
					for (int32 Influence = 0; Influence < MAX_TOTAL_INFLUENCES && Data.NumInfluences < Chaos::FWeightedInfluenceData::MaxTotalInfluences; ++Influence)
					{
						if (Vertex.InfluenceWeights[Influence] > 0)
						{
							Data.BoneIndices[Data.NumInfluences] = Section.BoneMap[Vertex.InfluenceBones[Influence]];
							Data.BoneWeights[Data.NumInfluences] = Vertex.InfluenceWeights[Influence] / 65535.0f;
							++Data.NumInfluences;
						}
					}
				}
				GlobalToWelded[Section.BaseVertexIndex + Local] = Index;
			}
			for (uint32 Triangle = 0; Triangle < Section.NumTriangles; ++Triangle)
			{
				const uint32 First = Section.BaseIndex + Triangle * 3;
				const int32 A = GlobalToWelded[Lod.IndexBuffer[First]];
				const int32 B = GlobalToWelded[Lod.IndexBuffer[First + 1]];
				const int32 C = GlobalToWelded[Lod.IndexBuffer[First + 2]];
				if (A != B && B != C && A != C)
				{
					Elements.Emplace(A, B, C);
				}
			}
		}
		if (Elements.Num() == 0)
		{
			return FString::Printf(TEXT("ERROR: %s has no triangles left after skipping slots"), *Source->GetName());
		}
		int32 CropDropped = 0;
		if (KeepMin.X < KeepMax.X && KeepMin.Y < KeepMax.Y && KeepMin.Z < KeepMax.Z)
		{
			const FBox Keep(KeepMin, KeepMax);
			const auto Inside = [&Positions, &Keep](int32 Index)
			{
				return Keep.IsInsideOrOn(FVector(Positions[Index][0], Positions[Index][1], Positions[Index][2]));
			};
			const int32 Before = Elements.Num();
			Elements.RemoveAll([&Inside](const Chaos::TVec3<int32>& T) { return !Inside(T[0]) && !Inside(T[1]) && !Inside(T[2]); });
			CropDropped = Before - Elements.Num();
			if (Elements.Num() == 0)
			{
				// Nothing of this layer is near the cloth: leave it out
				Report += FString::Printf(TEXT(" %s none in reach,"), *Source->GetName());
				continue;
			}
		}
		int32 OutsideDropped = 0;
		if (InsideOnly.Contains(Source))
		{
			// Which way the winding faces: outward when the mesh's signed volume is positive.
			const auto At = [&Positions](int32 Index) { return FVector(Positions[Index][0], Positions[Index][1], Positions[Index][2]); };
			double SignedVolume = 0.0;
			FBox Bounds(ForceInit);
			for (const Chaos::TVec3<int32>& T : Elements)
			{
				SignedVolume += FVector::DotProduct(At(T[0]), FVector::CrossProduct(At(T[1]) - At(T[0]), At(T[2]) - At(T[0])));
				Bounds += At(T[0]);
			}
			const double Outward = SignedVolume >= 0.0 ? 1.0 : -1.0;
			const FVector Centre = Bounds.GetCenter();
			// Inside: facing the body's vertical axis through the piece's centre, judged from a point 20 cm below the
			// face so the shoulder straps' undersides (facing down onto the shoulders) count as inside.
			const int32 Before = Elements.Num();
			Elements.RemoveAll([&](const Chaos::TVec3<int32>& T)
			{
				const FVector A = At(T[0]), B = At(T[1]), C = At(T[2]);
				const FVector Normal = Outward * FVector::CrossProduct(B - A, C - A);
				const FVector Middle = (A + B + C) / 3.0;
				const FVector Axis(Centre.X, Centre.Y, Middle.Z - 20.0);
				return FVector::DotProduct(Normal, Middle - Axis) >= 0.0;
			});
			OutsideDropped = Before - Elements.Num();
			if (Elements.Num() == 0)
			{
				return FString::Printf(TEXT("ERROR: %s has no inside faces"), *Source->GetName());
			}
		}

		// Keep only the vertices the kept triangles use: every collider vertex is skinned each substep
		{
			TArray<int32> NewIndex;
			NewIndex.Init(INDEX_NONE, Positions.Num());
			TArray<Chaos::FVec3f> KeptPositions;
			TArray<Chaos::FWeightedInfluenceData> KeptBoneData;
			for (Chaos::TVec3<int32>& T : Elements)
			{
				for (int32 Corner = 0; Corner < 3; ++Corner)
				{
					const int32 Old = T[Corner];
					if (NewIndex[Old] == INDEX_NONE)
					{
						NewIndex[Old] = KeptPositions.Add(Positions[Old]);
						KeptBoneData.Add(BoneData[Old]);
					}
					T[Corner] = NewIndex[Old];
				}
			}
			Positions = MoveTemp(KeptPositions);
			BoneData = MoveTemp(KeptBoneData);
		}

		// Bones to local indexing, positions relative to the common root bone (as FPhysicsAssetUtils::GenerateSkinnedTriangleMesh).
		TSet<int32> UsedBoneSet;
		for (const Chaos::FWeightedInfluenceData& Data : BoneData)
		{
			for (uint8 Influence = 0; Influence < Data.NumInfluences; ++Influence)
			{
				UsedBoneSet.Add(Data.BoneIndices[Influence]);
			}
		}
		TArray<int32> UsedBoneIndices = UsedBoneSet.Array();
		UsedBoneIndices.Sort();
		int32 RootBoneIndex = UsedBoneIndices[0];
		for (const int32 Bone : UsedBoneIndices)
		{
			// the deepest bone that is an ancestor of (or is) every used bone
			while (RootBoneIndex > 0 && !(Bone == RootBoneIndex || RefSkeleton.BoneIsChildOf(Bone, RootBoneIndex)))
			{
				RootBoneIndex = RefSkeleton.GetParentIndex(RootBoneIndex);
			}
		}
		const FTransform RootRefBaseInv(FMatrix(Source->GetRefBasesInvMatrix()[RootBoneIndex]));
		FTransform ReferenceRootTransform = RootRefBaseInv.Inverse();
		TArray<FName> UsedBones;
		TArray<FTransform> ReferenceRelativeTransforms;
		TMap<int32, int32> Reverse;
		for (int32 Index = 0; Index < UsedBoneIndices.Num(); ++Index)
		{
			UsedBones.Add(RefSkeleton.GetBoneName(UsedBoneIndices[Index]));
			ReferenceRelativeTransforms.Add(ReferenceRootTransform * FTransform(FMatrix(Source->GetRefBasesInvMatrix()[UsedBoneIndices[Index]])));
			Reverse.Add(UsedBoneIndices[Index], Index);
			if (PreviewMesh->GetRefSkeleton().FindBoneIndex(UsedBones.Last()) == INDEX_NONE)
			{
				return FString::Printf(TEXT("ERROR: bone %s of %s is not in %s"), *UsedBones.Last().ToString(), *Source->GetName(), *PreviewMesh->GetName());
			}
		}
		for (int32 Index = 0; Index < BoneData.Num(); ++Index)
		{
			Chaos::FWeightedInfluenceData& Data = BoneData[Index];
			for (uint8 Influence = 0; Influence < Data.NumInfluences; ++Influence)
			{
				Data.BoneIndices[Influence] = (uint16)Reverse[Data.BoneIndices[Influence]];
			}
			const FVector Moved = RootRefBaseInv.TransformPosition(FVector(Positions[Index][0], Positions[Index][1], Positions[Index][2]));
			Positions[Index] = Chaos::FVec3f((float)Moved.X, (float)Moved.Y, (float)Moved.Z);
		}

		const int32 NumTriangles = Elements.Num();
		const int32 NumPositions = Positions.Num();
		Chaos::FTriangleMesh TriangleMesh(MoveTemp(Elements), 0, NumPositions);
		TRefCountPtr<Chaos::FSkinnedTriangleMesh> Skinned(new Chaos::FSkinnedTriangleMesh(MoveTemp(TriangleMesh), MoveTemp(Positions),
			MoveTemp(BoneData), MoveTemp(UsedBones), MoveTemp(ReferenceRootTransform), MoveTemp(ReferenceRelativeTransforms)));
		FKSkinnedTriangleMeshElem Elem;
		Elem.SetSkinnedTriangleMesh(MoveTemp(Skinned));
		Elem.SetName(Source->GetFName());

		const FName RootBoneName = RefSkeleton.GetBoneName(RootBoneIndex);
		int32 BodyIndex = PhysicsAsset->FindBodyIndex(RootBoneName);
		if (BodyIndex == INDEX_NONE)
		{
			BodyIndex = FPhysicsAssetUtils::CreateNewBody(PhysicsAsset, RootBoneName, Params);
		}
		USkeletalBodySetup* Body = PhysicsAsset->SkeletalBodySetups[BodyIndex];
		Body->AggGeom.SkinnedTriangleMeshElems.Emplace(MoveTemp(Elem));
		Body->PhysicsType = PhysType_Kinematic;
		Body->InvalidatePhysicsData();
		if (OutsideDropped > 0)
		{
			Report += FString::Printf(TEXT(" (inside faces only, %d outside dropped)"), OutsideDropped);
		}
		if (CropDropped > 0)
		{
			Report += FString::Printf(TEXT(" (%d out of reach dropped)"), CropDropped);
		}
		Report += FString::Printf(TEXT(" %s %d tris %d verts on %s%s,"), *Source->GetName(), NumTriangles, NumPositions,
			*RootBoneName.ToString(), SkippedSections ? *FString::Printf(TEXT(" (%d sections skipped)"), SkippedSections) : TEXT(""));
	}
	PhysicsAsset->UpdateBodySetupIndexMap();
	PhysicsAsset->UpdateBoundsBodiesArray();
	PhysicsAsset->MarkPackageDirty();
	return Report;
}

FString UOpenStanceClothLibrary::CreateRigidCollisionMesh(const FString& AssetPath, USkeletalMesh* Source, FName Bone, float MinWeight,
	const TArray<FString>& SkipSlotWords, bool bConvexHull)
{
	if (!Source || !Source->GetImportedModel() || !Source->GetImportedModel()->LODModels.IsValidIndex(0))
	{
		return TEXT("ERROR: invalid source mesh");
	}
	const int32 BoneIndex = Source->GetRefSkeleton().FindBoneIndex(Bone);
	if (BoneIndex == INDEX_NONE)
	{
		return FString::Printf(TEXT("ERROR: no bone %s"), *Bone.ToString());
	}
	const FSkeletalMeshLODModel& Lod = Source->GetImportedModel()->LODModels[0];
	const TArray<FSkeletalMaterial>& Materials = Source->GetMaterials();

	// Welded vertices (same position), and whether each rides the bone.
	TMap<FVector3f, int32> Welded;
	TArray<FVector> Positions;
	TArray<bool> Rigid;
	TArray<int32> GlobalToWelded;
	GlobalToWelded.Init(INDEX_NONE, Lod.NumVertices);
	TArray<FIntVector> Triangles;
	for (const FSkelMeshSection& Section : Lod.Sections)
	{
		const FName SlotName = Materials.IsValidIndex(Section.MaterialIndex) ? Materials[Section.MaterialIndex].MaterialSlotName : NAME_None;
		if (SkipSlotWords.ContainsByPredicate([&SlotName](const FString& Word) { return SlotName.ToString().Contains(Word); }))
		{
			continue;
		}
		for (int32 Local = 0; Local < Section.SoftVertices.Num(); ++Local)
		{
			const FSoftSkinVertex& Vertex = Section.SoftVertices[Local];
			float OnBone = 0.0f;
			for (int32 Influence = 0; Influence < MAX_TOTAL_INFLUENCES; ++Influence)
			{
				if (Vertex.InfluenceWeights[Influence] > 0 && Section.BoneMap[Vertex.InfluenceBones[Influence]] == BoneIndex)
				{
					OnBone += Vertex.InfluenceWeights[Influence] / 65535.0f;
				}
			}
			int32 Index;
			if (const int32* Existing = Welded.Find(Vertex.Position))
			{
				Index = *Existing;
				Rigid[Index] = Rigid[Index] && OnBone >= MinWeight;
			}
			else
			{
				Index = Positions.Add(FVector(Vertex.Position));
				Rigid.Add(OnBone >= MinWeight);
				Welded.Add(Vertex.Position, Index);
			}
			GlobalToWelded[Section.BaseVertexIndex + Local] = Index;
		}
		for (uint32 Triangle = 0; Triangle < Section.NumTriangles; ++Triangle)
		{
			const uint32 First = Section.BaseIndex + Triangle * 3;
			const FIntVector T(GlobalToWelded[Lod.IndexBuffer[First]], GlobalToWelded[Lod.IndexBuffer[First + 1]], GlobalToWelded[Lod.IndexBuffer[First + 2]]);
			if (T.X != T.Y && T.Y != T.Z && T.X != T.Z)
			{
				Triangles.Add(T);
			}
		}
	}
	if (Triangles.Num() == 0)
	{
		return TEXT("ERROR: no triangles");
	}
	// Outside faces: facing away from the body's vertical axis (as CreateMeshCollisionAsset's inside test, reversed).
	double SignedVolume = 0.0;
	FBox Bounds(ForceInit);
	for (const FIntVector& T : Triangles)
	{
		SignedVolume += FVector::DotProduct(Positions[T.X], FVector::CrossProduct(Positions[T.Y] - Positions[T.X], Positions[T.Z] - Positions[T.X]));
		Bounds += Positions[T.X];
	}
	const double Outward = SignedVolume >= 0.0 ? 1.0 : -1.0;
	const FVector Centre = Bounds.GetCenter();
	const int32 Total = Triangles.Num();
	int32 NotRigid = 0, Inside = 0;
	Triangles.RemoveAll([&](const FIntVector& T)
	{
		if (!Rigid[T.X] || !Rigid[T.Y] || !Rigid[T.Z])
		{
			++NotRigid;
			return true;
		}
		const FVector A = Positions[T.X], B = Positions[T.Y], C = Positions[T.Z];
		const FVector Normal = Outward * FVector::CrossProduct(B - A, C - A);
		const FVector Middle = (A + B + C) / 3.0;
		const FVector Axis(Centre.X, Centre.Y, Middle.Z - 20.0);
		if (FVector::DotProduct(Normal, Middle - Axis) < 0.0)
		{
			++Inside;
			return true;
		}
		return false;
	});
	if (Triangles.Num() == 0)
	{
		return TEXT("ERROR: no rigid outside faces");
	}

	// Into the bone's space (bind pose), and a static mesh whose collision is its own triangles.
	const FTransform ToBone(FMatrix(Source->GetRefBasesInvMatrix()[BoneIndex]));
	FMeshDescription Description;
	FStaticMeshAttributes Attributes(Description);
	Attributes.Register();
	TVertexAttributesRef<FVector3f> VertexPositions = Attributes.GetVertexPositions();
	TMap<int32, FVertexID> Used;
	const FPolygonGroupID Group = Description.CreatePolygonGroup();
	for (const FIntVector& T : Triangles)
	{
		TArray<FVertexInstanceID, TFixedAllocator<3>> Corners;
		for (const int32 Index : { T.X, T.Y, T.Z })
		{
			FVertexID* Vertex = Used.Find(Index);
			if (!Vertex)
			{
				const FVertexID New = Description.CreateVertex();
				VertexPositions[New] = FVector3f(ToBone.TransformPosition(Positions[Index]));
				Vertex = &Used.Add(Index, New);
			}
			Corners.Add(Description.CreateVertexInstance(*Vertex));
		}
		Description.CreateTriangle(Group, Corners);
	}

	const FString PackageName = FPackageName::ObjectPathToPackageName(AssetPath);
	const FString AssetName = FPackageName::GetLongPackageAssetName(PackageName);
	UPackage* Package = CreatePackage(*PackageName);
	Package->FullyLoad();
	UStaticMesh* Mesh = FindObject<UStaticMesh>(Package, *AssetName);
	if (!Mesh)
	{
		Mesh = NewObject<UStaticMesh>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
		FAssetRegistryModule::AssetCreated(Mesh);
	}
	Mesh->Modify();
	Mesh->GetStaticMaterials().Reset();
	Mesh->GetStaticMaterials().Add(FStaticMaterial());
	UStaticMesh::FBuildMeshDescriptionsParams Build;
	Build.bCommitMeshDescription = true;
	Build.bBuildSimpleCollision = false;
	Build.bMarkPackageDirty = true;
	Build.bUseHashAsGuid = true;
	Mesh->BuildFromMeshDescriptions({ &Description }, Build);
	Mesh->CreateBodySetup();
	UBodySetup* Setup = Mesh->GetBodySetup();
	Setup->Modify();
	Setup->AggGeom.ConvexElems.Reset();
	if (bConvexHull)
	{
		// The hull of the kept faces' corners (bone space), every third one: plenty for a hull, quicker to build.
		FKConvexElem Hull;
		int32 Count = 0;
		for (const TPair<int32, FVertexID>& Pair : Used)
		{
			if (Count++ % 3 == 0)
			{
				Hull.VertexData.Add(FVector(VertexPositions[Pair.Value]));
			}
		}
		Hull.UpdateElemBox();
		Setup->AggGeom.ConvexElems.Add(MoveTemp(Hull));
		Setup->CollisionTraceFlag = CTF_UseSimpleAsComplex;
	}
	else
	{
		Setup->CollisionTraceFlag = CTF_UseComplexAsSimple;
	}
	Setup->bDoubleSidedGeometry = true;
	Setup->InvalidatePhysicsData();
	Setup->CreatePhysicsMeshes();
	Mesh->MarkPackageDirty();
	return FString::Printf(TEXT("%s: %d tris %d verts in %s space (%d of %d dropped: %d not on the bone, %d inside)%s"), *AssetName,
		Triangles.Num(), Used.Num(), *Bone.ToString(), Total - Triangles.Num(), Total, NotRigid, Inside,
		bConvexHull ? *FString::Printf(TEXT("; collision: convex hull of %d points"), Setup->AggGeom.ConvexElems.Num() ? Setup->AggGeom.ConvexElems[0].VertexData.Num() : 0) : TEXT(""));
}

FString UOpenStanceClothLibrary::ConfigureClothFeel(USkeletalMesh* Mesh, const FOpenStanceClothFeel& Feel)
{
	if (!Mesh)
	{
		return TEXT("ERROR: invalid mesh");
	}
	int32 Configured = 0;
	for (UClothingAssetBase* Base : Mesh->GetMeshClothingAssets())
	{
		UClothingAssetCommon* Asset = Cast<UClothingAssetCommon>(Base);
		if (!Asset)
		{
			continue;
		}
		UChaosClothConfig* Config = Asset->GetClothConfig<UChaosClothConfig>();
		if (!Config)
		{
			continue;
		}
		Config->Modify();
		const auto Weighted = [](float Value) { FChaosClothWeightedValue Result; Result.Low = Result.High = Value; return Result; };
		Config->EdgeStiffnessWeighted = Weighted(Feel.EdgeStiffness);
		Config->BendingStiffnessWeighted = Weighted(Feel.BendingStiffness);
		Config->AreaStiffnessWeighted = Weighted(Feel.AreaStiffness);
		Config->AnimDriveStiffness = Weighted(Feel.AnimDriveStiffness);
		Config->AnimDriveDamping = Weighted(Feel.AnimDriveStiffness > 0.0f ? 0.5f : 0.0f);
		Config->CollisionThickness = Feel.CollisionThickness;
		Config->FrictionCoefficient = Feel.Friction;
		Config->DampingCoefficient = Feel.Damping;
		Config->MassMode = EClothMassMode::Density;
		Config->Density = Feel.Density;
		Config->bUseSelfCollisions = Feel.bSelfCollisions;
		Config->bUseCCD = true;
		if (UChaosClothSharedSimConfig* Shared = Asset->GetClothConfig<UChaosClothSharedSimConfig>())
		{
			Shared->Modify();
			Shared->IterationCount = FMath::Max(1, Feel.Iterations);
			Shared->MaxIterationCount = FMath::Max(Shared->IterationCount, Shared->MaxIterationCount);
			Shared->SubdivisionCount = FMath::Max(1, Feel.Subdivisions);
		}
		++Configured;
	}
	Mesh->MarkPackageDirty();
	return FString::Printf(TEXT("%d cloth configs set"), Configured);
}
