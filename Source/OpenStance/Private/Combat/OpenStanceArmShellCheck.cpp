#include "Combat/OpenStanceArmShellCheck.h"

#include "Components/SkinnedMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Rendering/SkeletalMeshModel.h"
#include "Rendering/SkeletalMeshLODModel.h"

namespace
{
	struct FSkinned
	{
		FVector Position;
		FVector Normal;
		/** The mesh bone with the most weight. */
		int32 Bone;
	};

	/** Every vertex of Component's LOD 0, skinned with its current bone matrices, in world space. */
	bool SkinAll(USkinnedMeshComponent* Component, TArray<FSkinned>& Out)
	{
#if WITH_EDITOR
		const USkeletalMesh* Mesh = Component ? Cast<USkeletalMesh>(Component->GetSkinnedAsset()) : nullptr;
		const FSkeletalMeshModel* Model = Mesh ? const_cast<USkeletalMesh*>(Mesh)->GetImportedModel() : nullptr;
		if (!Model || Model->LODModels.Num() == 0)
		{
			return false;
		}
		TArray<FMatrix44f> RefToLocal;
		Component->CacheRefToLocalMatrices(RefToLocal);
		const FTransform World = Component->GetComponentTransform();
		for (const FSkelMeshSection& Section : Model->LODModels[0].Sections)
		{
			for (const FSoftSkinVertex& Vertex : Section.SoftVertices)
			{
				FMatrix44f Blend(ForceInitToZero);
				int32 Bone = INDEX_NONE;
				uint16 Heaviest = 0;
				for (int32 Influence = 0; Influence < MAX_TOTAL_INFLUENCES; ++Influence)
				{
					const uint16 Weight = Vertex.InfluenceWeights[Influence];
					if (Weight == 0 || !Section.BoneMap.IsValidIndex(Vertex.InfluenceBones[Influence]))
					{
						continue;
					}
					const int32 MeshBone = Section.BoneMap[Vertex.InfluenceBones[Influence]];
					if (!RefToLocal.IsValidIndex(MeshBone))
					{
						continue;
					}
					Blend += RefToLocal[MeshBone] * (static_cast<float>(Weight) / 65535.0f);
					if (Weight > Heaviest)
					{
						Heaviest = Weight;
						Bone = MeshBone;
					}
				}
				FSkinned& V = Out.AddDefaulted_GetRef();
				V.Position = World.TransformPosition(FVector(Blend.TransformPosition(Vertex.Position)));
				V.Normal = World.TransformVectorNoScale(FVector(Blend.TransformVector(FVector3f(Vertex.TangentZ)))).GetSafeNormal();
				V.Bone = Bone;
			}
		}
		return true;
#else
		return false;
#endif
	}

	FIntVector CellOf(const FVector& P, float Size)
	{
		return FIntVector(FMath::FloorToInt(P.X / Size), FMath::FloorToInt(P.Y / Size), FMath::FloorToInt(P.Z / Size));
	}
}

FOpenStanceArmInShell UOpenStanceArmShellCheck::MeasureArmsInShell(USkinnedMeshComponent* Body, USkinnedMeshComponent* Protector, USkinnedMeshComponent* Gloves)
{
	FOpenStanceArmInShell Result;
	TArray<FSkinned> BodyVerts, ShellVerts, GloveVerts;
	if (!Body || !Protector || !SkinAll(Body, BodyVerts) || !SkinAll(Protector, ShellVerts))
	{
		return Result;
	}
	if (Gloves)
	{
		SkinAll(Gloves, GloveVerts);
	}
	const FVector Spine3 = Body->GetSocketLocation(TEXT("spine_03"));
	const FVector Spine4 = Body->GetSocketLocation(TEXT("spine_04"));
	const FVector Up = (Body->GetSocketLocation(TEXT("spine_05")) - Spine3).GetSafeNormal();
	FVector Right = Body->GetSocketLocation(TEXT("clavicle_r")) - Body->GetSocketLocation(TEXT("clavicle_l"));
	Right = (Right - Up * (Right | Up)).GetSafeNormal();
	// Forward: the way the toes point.
	FVector Ahead = FVector::CrossProduct(Up, Right).GetSafeNormal();

	// The protector's outer surface: vertices facing away from the spine axis, in a grid for the nearest-vertex search.
	constexpr float CellCm = 2.5f;
	constexpr int32 Reach = 3;
	TMap<FIntVector, TArray<int32>> Grid;
	// The toes point forward.
	if (((Body->GetSocketLocation(TEXT("ball_l")) - Body->GetSocketLocation(TEXT("foot_l"))) | Ahead) < 0.0)
	{
		Ahead = -Ahead;
	}
	for (int32 Index = 0; Index < ShellVerts.Num(); ++Index)
	{
		const FSkinned& V = ShellVerts[Index];
		FVector Radial = V.Position - Spine4;
		Radial = (Radial - Up * (Radial | Up)).GetSafeNormal();
		if ((V.Normal | Radial) > 0.25f)
		{
			Grid.FindOrAdd(CellOf(V.Position, CellCm)).Add(Index);
		}
	}

	const auto Measure = [&](const FVector& P, const TCHAR* Part, int32 Side)
	{
		const FIntVector Cell = CellOf(P, CellCm);
		float Best = TNumericLimits<float>::Max();
		const FSkinned* Nearest = nullptr;
		for (int32 X = -Reach; X <= Reach; ++X)
		{
			for (int32 Y = -Reach; Y <= Reach; ++Y)
			{
				for (int32 Z = -Reach; Z <= Reach; ++Z)
				{
					if (const TArray<int32>* In = Grid.Find(Cell + FIntVector(X, Y, Z)))
					{
						for (const int32 Index : *In)
						{
							const float D = static_cast<float>(FVector::DistSquared(P, ShellVerts[Index].Position));
							if (D < Best)
							{
								Best = D;
								Nearest = &ShellVerts[Index];
							}
						}
					}
				}
			}
		}
		if (!Nearest)
		{
			return;
		}
		const FVector Offset = P - Nearest->Position;
		const float Depth = static_cast<float>(-(Offset | Nearest->Normal));
		// Behind the surface, and over it (not off past an edge, where the nearest vertex's normal says little).
		if (Depth <= 0.0f || (Offset + Nearest->Normal * Depth).Size() > CellCm)
		{
			return;
		}
		float& Deepest = Side == 0 ? Result.DepthLeft : Result.DepthRight;
		if (Depth > Deepest)
		{
			Deepest = Depth;
			(Side == 0 ? Result.PartLeft : Result.PartRight) = Part;
			const FVector D = P - Spine4;
			(Side == 0 ? Result.WhereLeft : Result.WhereRight) = FVector(D | Right, D | Ahead, D | Up);
		}
	};

	const USkeletalMesh* BodyMesh = Cast<USkeletalMesh>(Body->GetSkinnedAsset());
	const FReferenceSkeleton& Skeleton = BodyMesh->GetRefSkeleton();
	FVector Shoulder[2], Elbow[2];
	for (int32 Side = 0; Side < 2; ++Side)
	{
		Shoulder[Side] = Body->GetSocketLocation(Side == 0 ? TEXT("upperarm_l") : TEXT("upperarm_r"));
		Elbow[Side] = Body->GetSocketLocation(Side == 0 ? TEXT("lowerarm_l") : TEXT("lowerarm_r"));
	}
	for (const FSkinned& V : BodyVerts)
	{
		if (!Skeleton.IsValidIndex(V.Bone))
		{
			continue;
		}
		const FString Name = Skeleton.GetBoneName(V.Bone).ToString();
		const int32 Side = Name.EndsWith(TEXT("_l")) ? 0 : Name.EndsWith(TEXT("_r")) ? 1 : -1;
		if (Side < 0)
		{
			continue;
		}
		if (Name.StartsWith(TEXT("lowerarm")))
		{
			Measure(V.Position, TEXT("Forearm"), Side);
		}
		else if (Name.StartsWith(TEXT("upperarm")))
		{
			const FVector Along = Elbow[Side] - Shoulder[Side];
			const float T = static_cast<float>(((V.Position - Shoulder[Side]) | Along) / FMath::Max(Along.SizeSquared(), 1.0));
			if (T > 0.5f)
			{
				Measure(V.Position, TEXT("UpperSleeve"), Side);
			}
		}
	}
	const FVector HandL = Body->GetSocketLocation(TEXT("hand_l")), HandR = Body->GetSocketLocation(TEXT("hand_r"));
	for (const FSkinned& V : GloveVerts)
	{
		Measure(V.Position, TEXT("Glove"), FVector::DistSquared(V.Position, HandL) <= FVector::DistSquared(V.Position, HandR) ? 0 : 1);
	}
	Result.bMeasured = true;
	return Result;
}
