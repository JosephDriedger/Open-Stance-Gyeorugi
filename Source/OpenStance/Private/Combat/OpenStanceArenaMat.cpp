#include "Combat/OpenStanceArenaMat.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"

namespace OpenStanceArenaMat
{
	const TCHAR* const OctagonMeshName = TEXT("SM_MatOctagon");
	const FName RingTag(TEXT("OpenStance.Ring"));
	const FName ChungStartMarkTag(TEXT("OpenStance.StartMark.Chung"));
	const FName HongStartMarkTag(TEXT("OpenStance.StartMark.Hong"));

	TArray<FVector> FindOctagons(UWorld* World)
	{
		// The middle of an octagon's bounds is the mat's centre and their top is the surface the fighters stand on, on a
		// raised stage too.
		TArray<FVector> Centres;
		if (!World)
		{
			return Centres;
		}
		for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
		{
			const UStaticMeshComponent* Mesh = It->GetStaticMeshComponent();
			const UStaticMesh* Asset = Mesh ? Mesh->GetStaticMesh() : nullptr;
			if (Asset && Asset->GetName() == OctagonMeshName)
			{
				const FBox Box = Mesh->Bounds.GetBox();
				Centres.Add(FVector(Box.GetCenter().X, Box.GetCenter().Y, Box.Max.Z));
			}
		}
		return Centres;
	}

	bool Find(UWorld* World, const FVector& Near, FVector& OutCentre)
	{
		if (!World)
		{
			return false;
		}

		// The octagon nearest Near.
		double Nearest = TNumericLimits<double>::Max();
		for (const FVector& Centre : FindOctagons(World))
		{
			const double Distance = FVector::DistSquared2D(Centre, Near);
			if (Distance < Nearest)
			{
				Nearest = Distance;
				OutCentre = Centre;
			}
		}
		if (Nearest < TNumericLimits<double>::Max())
		{
			return true;
		}

		// No octagon: the ring's tagged lines.
		FBox Ring(ForceInit);
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->ActorHasTag(RingTag))
			{
				Ring += It->GetComponentsBoundingBox(true);
			}
		}
		if (Ring.IsValid)
		{
			OutCentre = FVector(Ring.GetCenter().X, Ring.GetCenter().Y, Ring.Max.Z);
			return true;
		}
		return false;
	}
}
