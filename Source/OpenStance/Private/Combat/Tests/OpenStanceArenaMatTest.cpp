#include "Combat/OpenStanceArenaMat.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/Level.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Menu/OpenStanceMenuContent.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	AStaticMeshActor* PlaceMesh(UWorld* World, UStaticMesh* Mesh, const FVector& At, const FVector& Scale = FVector::OneVector)
	{
		AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(At, FRotator::ZeroRotator);
		Actor->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
		Actor->GetStaticMeshComponent()->SetStaticMesh(Mesh);
		Actor->SetActorScale3D(Scale);
		return Actor;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceArenaMatCentreTest, "OpenStance.Venues.MatCentre",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FOpenStanceArenaMatCentreTest::RunTest(const FString& Parameters)
{
	// GDD 6.3: the match is centred on the painted mat, at its surface, not on the PlayerStart 3 m off it.
	UStaticMesh* Octagon = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Environment/Meshes/SM_MatOctagon.SM_MatOctagon"));
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("the octagon mat"), Octagon) || !TestNotNull(TEXT("the engine cube"), Cube))
	{
		return false;
	}
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("OpenStanceArenaMatTest"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);

	FVector Centre;
	TestFalse(TEXT("A level with no mat has no centre"), OpenStanceArenaMat::Find(World, FVector::ZeroVector, Centre));

	// The training dojang: an 8 m square of tagged red lines, 25 cm wide and 2.7 cm tall, around (0, 30 cm). A cube is 1 m.
	const struct { FVector At; FVector Scale; } Lines[] = {
		{ FVector(0.0, 417.5, 1.35), FVector(8.0, 0.25, 0.027) }, { FVector(0.0, -357.5, 1.35), FVector(8.0, 0.25, 0.027) },
		{ FVector(387.5, 30.0, 1.35), FVector(0.25, 8.0, 0.027) }, { FVector(-387.5, 30.0, 1.35), FVector(0.25, 8.0, 0.027) } };
	for (const auto& Line : Lines)
	{
		PlaceMesh(World, Cube, Line.At, Line.Scale)->Tags.Add(OpenStanceArenaMat::RingTag);
	}
	PlaceMesh(World, Cube, FVector(0.0, 640.0, 1.25), FVector(18.0, 1.0, 0.025));   // the border mats: untagged, not the ring
	if (TestTrue(TEXT("The tagged ring"), OpenStanceArenaMat::Find(World, FVector(0.0, -300.0, 10.0), Centre)))
	{
		TestTrue(FString::Printf(TEXT("The ring's centre at its top (%s)"), *Centre.ToString()), Centre.Equals(FVector(0.0, 30.0, 2.7), 0.1));
	}

	// A raised stage (mat at 60 cm) and a second court 18 m along, as in the provincial hall: the octagon wins over any
	// ring, and the player plays on the nearest one.
	PlaceMesh(World, Octagon, FVector(0.0, 0.0, 60.0));
	PlaceMesh(World, Octagon, FVector(1800.0, 0.0, 0.0));
	if (TestTrue(TEXT("The octagon"), OpenStanceArenaMat::Find(World, FVector(0.0, -300.0, 10.0), Centre)))
	{
		TestTrue(FString::Printf(TEXT("The stage mat's centre at its 4 cm top (%s)"), *Centre.ToString()), Centre.Equals(FVector(0.0, 0.0, 64.0), 0.5));
	}
	if (TestTrue(TEXT("The second court"), OpenStanceArenaMat::Find(World, FVector(1700.0, -300.0, 0.0), Centre)))
	{
		TestTrue(FString::Printf(TEXT("The nearer court (%s)"), *Centre.ToString()), Centre.Equals(FVector(1800.0, 0.0, 4.0), 0.5));
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceEveryVenueHasMatTest, "OpenStance.Venues.EveryVenueHasMat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FOpenStanceEveryVenueHasMatTest::RunTest(const FString& Parameters)
{
	// Every venue Sparring and Tournament can choose has a mat a packaged build can find: the octagon mesh, or the four
	// tagged lines of the training dojang's ring (labels do not survive cooking).
	for (const FString& Name : OpenStanceMenuContent::GetArenaNames(true, false))
	{
		const FString Map = OpenStanceMenuContent::GetArenaMap(Name);
		const UWorld* Level = LoadObject<UWorld>(nullptr, *FString::Printf(TEXT("/Game/Maps/%s.%s"), *Map, *Map));
		if (!TestNotNull(*FString::Printf(TEXT("%s loads"), *Map), Level) || !Level->PersistentLevel)
		{
			continue;
		}
		int32 Octagons = 0, RingLines = 0;
		for (const AActor* Actor : Level->PersistentLevel->Actors)
		{
			if (const AStaticMeshActor* Mesh = Cast<AStaticMeshActor>(Actor))
			{
				const UStaticMesh* Asset = Mesh->GetStaticMeshComponent() ? Mesh->GetStaticMeshComponent()->GetStaticMesh() : nullptr;
				Octagons += Asset && Asset->GetName() == OpenStanceArenaMat::OctagonMeshName ? 1 : 0;
			}
			RingLines += Actor && Actor->ActorHasTag(OpenStanceArenaMat::RingTag) ? 1 : 0;
		}
		TestTrue(FString::Printf(TEXT("%s has a mat (%d octagons, %d tagged ring lines)"), *Map, Octagons, RingLines),
			Octagons > 0 || RingLines == 4);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceVenueStartMarksTest, "OpenStance.Venues.StartMarks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FOpenStanceVenueStartMarksTest::RunTest(const FString& Parameters)
{
	// GDD 6.3 (WT Article 3, 2.3): every mat has Chung's and Hong's start marks on its centre line, 1 m either side of the
	// centre, where the match starts the fighters. They lie on the mat and have no collision, so the mat is still the floor.
	// The levels are loaded, not played: their components are not registered, so places come from the saved transforms
	// (the marks and mats are not attached to anything).
	struct FMat { FVector2D Centre; double Top; };
	for (const FString& Name : OpenStanceMenuContent::GetArenaNames(true, false))
	{
		const FString Map = OpenStanceMenuContent::GetArenaMap(Name);
		const UWorld* Level = LoadObject<UWorld>(nullptr, *FString::Printf(TEXT("/Game/Maps/%s.%s"), *Map, *Map));
		if (!TestNotNull(*FString::Printf(TEXT("%s loads"), *Map), Level) || !Level->PersistentLevel)
		{
			continue;
		}
		TArray<FMat> Mats;
		FBox Ring(ForceInit);
		TArray<const AStaticMeshActor*> Marks[2];
		for (const AActor* Actor : Level->PersistentLevel->Actors)
		{
			const AStaticMeshActor* Mesh = Cast<AStaticMeshActor>(Actor);
			const UStaticMeshComponent* Comp = Mesh ? Mesh->GetStaticMeshComponent() : nullptr;
			const UStaticMesh* Asset = Comp ? Comp->GetStaticMesh() : nullptr;
			if (!Asset)
			{
				continue;
			}
			const FVector At = Comp->GetRelativeLocation(), Scale = Comp->GetRelativeScale3D();
			const FBox Local = Asset->GetBoundingBox();
			if (Asset->GetName() == OpenStanceArenaMat::OctagonMeshName)
			{
				Mats.Add({ FVector2D(At.X, At.Y), At.Z + Local.Max.Z * Scale.Z });
			}
			if (Actor->ActorHasTag(OpenStanceArenaMat::RingTag))
			{
				Ring += FBox(At + Local.Min * Scale, At + Local.Max * Scale);
			}
			for (int32 Side = 0; Side < 2; ++Side)
			{
				if (Actor->ActorHasTag(Side == 0 ? OpenStanceArenaMat::ChungStartMarkTag : OpenStanceArenaMat::HongStartMarkTag))
				{
					Marks[Side].Add(Mesh);
				}
			}
		}
		if (Mats.IsEmpty() && Ring.IsValid)
		{
			Mats.Add({ FVector2D(Ring.GetCenter().X, Ring.GetCenter().Y), TNumericLimits<double>::Lowest() });   // the dojang: no height check
		}
		if (!TestTrue(FString::Printf(TEXT("%s has a mat"), *Map), !Mats.IsEmpty()))
		{
			continue;
		}

		int32 Placed = 0;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const TCHAR* Who = Side == 0 ? TEXT("Chung") : TEXT("Hong");
			const double Toward = Side == 0 ? -1.0 : 1.0;
			for (const FMat& Mat : Mats)
			{
				const FVector2D Wanted = Mat.Centre + FVector2D(Toward * OpenStanceArenaMat::StartMarkOffsetCm, 0.0);
				bool bFound = false;
				for (const AStaticMeshActor* Mark : Marks[Side])
				{
					const UStaticMeshComponent* Comp = Mark->GetStaticMeshComponent();
					const FVector At = Comp->GetRelativeLocation();
					const FBox Local = Comp->GetStaticMesh()->GetBoundingBox();
					const double Bottom = At.Z + Local.Min.Z * Comp->GetRelativeScale3D().Z;
					if (FVector2D::Distance(FVector2D(At.X, At.Y), Wanted) < 1.0)
					{
						bFound = true;
						++Placed;
						if (Mat.Top > TNumericLimits<double>::Lowest())
						{
							TestTrue(FString::Printf(TEXT("%s: %s's mark lies on the mat (bottom %.2f cm, mat top %.2f cm)"), *Map,
								*Mark->GetActorNameOrLabel(), Bottom, Mat.Top), FMath::IsNearlyEqual(Bottom, Mat.Top, 0.2));
						}
						TestTrue(FString::Printf(TEXT("%s: %s's mark has no collision"), *Map, Who),
							Comp->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
					}
				}
				TestTrue(FString::Printf(TEXT("%s: %s's mark 1 m from the centre at %s"), *Map, Who, *Wanted.ToString()), bFound);
			}
		}
		TestEqual(FString::Printf(TEXT("%s: every start-mark piece is on one of its %d mats' marks"), *Map, Mats.Num()), Placed,
			Marks[0].Num() + Marks[1].Num());
	}
	return true;
}

#endif
