#include "Combat/OpenStanceArenaScoreboards.h"
#include "Combat/OpenStanceArenaMat.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "Materials/MaterialInterface.h"
#include "Menu/OpenStanceMatchModel.h"
#include "Menu/OpenStanceMenuContent.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceArenaScoreboardFaceTest, "OpenStance.Venues.ScoreboardFace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FOpenStanceArenaScoreboardFaceTest::RunTest(const FString& Parameters)
{
	UOpenStanceMatchModel* Model = NewObject<UOpenStanceMatchModel>(GetTransientPackage());
	Model->Reset(TEXT("Min-jun Park"), TEXT("Dae-ho Kim"));
	Model->SetClock(2, 67.3f);
	Model->AddPoints(EOpenStanceSide::Chung, 3, TEXT("Roundhouse Kick"), true);
	Model->AddPoints(EOpenStanceSide::Hong, 2, TEXT("Side Kick"), false);
	Model->AddGamJeom(EOpenStanceSide::Hong, TEXT("Boundary"));

	const FOpenStanceScoreboardFace Face = FOpenStanceScoreboardFace::FromModel(*Model);
	TestEqual(TEXT("Chung shows the family name"), Face.ChungName, FString(TEXT("PARK")));
	TestEqual(TEXT("Hong shows the family name"), Face.HongName, FString(TEXT("KIM")));
	TestEqual(TEXT("Chung's round score, with Hong's gam-jeom point"), Face.ChungScore, Model->GetScore(EOpenStanceSide::Chung));
	TestEqual(TEXT("Hong's round score"), Face.HongScore, 2);
	TestEqual(TEXT("Hong's gam-jeom"), Face.HongGamJeom, 1);
	TestEqual(TEXT("The round"), Face.Status, FString(TEXT("ROUND 2")));
	TestEqual(TEXT("The clock rounds up to whole seconds"), Face.Clock, FString(TEXT("1:08")));

	const FOpenStanceScoreboardFace Same = FOpenStanceScoreboardFace::FromModel(*Model);
	TestTrue(TEXT("Nothing changed, nothing to redraw"), Face == Same);
	Model->AddPoints(EOpenStanceSide::Hong, 1, TEXT("Punch"), false);
	TestTrue(TEXT("A point changes the face"), Face != FOpenStanceScoreboardFace::FromModel(*Model));

	TestEqual(TEXT("Clock at zero"), FOpenStanceScoreboardFace::FormatClock(0.0f), FString(TEXT("0:00")));
	TestEqual(TEXT("Full round"), FOpenStanceScoreboardFace::FormatClock(120.0f), FString(TEXT("2:00")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceSetupArenasTest, "OpenStance.Venues.SetupArenas",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FOpenStanceSetupArenasTest::RunTest(const FString& Parameters)
{
	// GDD 6.2 and 7.5: Sparring and Tournament setup can choose any built venue; the Competition Arena is the default.
	const TArray<FString> Sparring = OpenStanceMenuContent::GetArenaNames(true, false);
	TestEqual(TEXT("Every built venue"), Sparring.Num(), 8);
	TestEqual(TEXT("Competition Arena first"), Sparring[0], FString(TEXT("Competition Arena")));
	TestFalse(TEXT("No Training Dojang without it"), OpenStanceMenuContent::GetArenaNames(false, false).Contains(TEXT("Training Dojang")));
	TestTrue(TEXT("The planned stadium only when asked"), OpenStanceMenuContent::GetArenaNames(false, true).Last().Contains(TEXT("[Future]")));

	for (const FString& Name : Sparring)
	{
		const FString Map = OpenStanceMenuContent::GetArenaMap(Name);
		TestTrue(FString::Printf(TEXT("%s opens a level that exists (%s)"), *Name, *Map),
			FPackageName::DoesPackageExist(FString(TEXT("/Game/Maps/")) + Map));
	}
	TestEqual(TEXT("Unknown names fall back to the Competition Arena"), OpenStanceMenuContent::GetArenaMap(TEXT("Nowhere")), FString(TEXT("L_CompetitionArena")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceCareerTierVenuesTest, "OpenStance.Venues.CareerTiers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FOpenStanceCareerTierVenuesTest::RunTest(const FString& Parameters)
{
	// GDD 6.2: every Career tier has its own venue, and an event whose venue is not built plays in the Competition Arena.
	const TCHAR* Expected[][2] =
	{
		{ TEXT("Club Dojang"), TEXT("L_ClubDojang") },
		{ TEXT("School Gym"), TEXT("L_SchoolGym") },
		{ TEXT("Provincial Hall"), TEXT("L_ProvincialHall") },
		{ TEXT("National Arena"), TEXT("L_NationalArena") },
		{ TEXT("Continental Arena"), TEXT("L_ContinentalArena") },
		{ TEXT("World-Final Stage"), TEXT("L_WorldFinalStage") },
	};
	TestEqual(TEXT("Six Career tiers in v1.0"), OpenStanceMenuContent::CareerTierCount, 6);
	for (int32 Tier = 1; Tier <= OpenStanceMenuContent::CareerTierCount; ++Tier)
	{
		TestEqual(FString::Printf(TEXT("Tier %d's venue"), Tier), OpenStanceMenuContent::GetCareerVenue(Tier), FString(Expected[Tier - 1][0]));
		TestEqual(FString::Printf(TEXT("Tier %d's level"), Tier), OpenStanceMenuContent::GetCareerVenueMap(Tier), FString(Expected[Tier - 1][1]));
		TestEqual(FString::Printf(TEXT("Tier %d: setup's name opens the same level"), Tier),
			OpenStanceMenuContent::GetArenaMap(OpenStanceMenuContent::GetCareerVenue(Tier)), FString(Expected[Tier - 1][1]));
	}

	// Tier 7's stadium is planned, not built: its events fall back, as an unbuilt or uncooked venue would.
	TestEqual(TEXT("Tier 7 [Future] names the world games stadium"), OpenStanceMenuContent::GetCareerVenue(7), FString(TEXT("World Games Stadium")));
	TestFalse(TEXT("The stadium is not built"), FPackageName::DoesPackageExist(TEXT("/Game/Maps/L_WorldGamesStadium")));
	TestEqual(TEXT("Tier 7 plays in the Competition Arena"), OpenStanceMenuContent::GetCareerVenueMap(7), FString(TEXT("L_CompetitionArena")));
	for (const int32 Tier : { 0, -1, 8, 99 })
	{
		TestTrue(FString::Printf(TEXT("Tier %d has no venue"), Tier), OpenStanceMenuContent::GetCareerVenue(Tier).IsEmpty());
		TestEqual(FString::Printf(TEXT("Tier %d falls back"), Tier), OpenStanceMenuContent::GetCareerVenueMap(Tier), FString(TEXT("L_CompetitionArena")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceMatchScreenTest, "OpenStance.Venues.MatchScreen",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FOpenStanceMatchScreenTest::RunTest(const FString& Parameters)
{
	// A board shows the match played on the mat nearest it; one mat, or none found, and every board shows it.
	const FVector Left(-1600.0, 0.0, 4.0), Centre(0.0, 0.0, 4.0), Right(1600.0, 0.0, 4.0);
	const TArray<FVector> Courts = { Left, Centre, Right };
	TestTrue(TEXT("The centre court's board"), UOpenStanceArenaScoreboards::IsMatchScreen(FVector(740.0, 840.0, 0.0), Centre, Courts));
	TestFalse(TEXT("A side court's board"), UOpenStanceArenaScoreboards::IsMatchScreen(FVector(-860.0, 840.0, 0.0), Centre, Courts));
	TestTrue(TEXT("The side court's own match"), UOpenStanceArenaScoreboards::IsMatchScreen(FVector(-860.0, 840.0, 0.0), Left, Courts));
	TestTrue(TEXT("One mat: a far wall board still shows it"), UOpenStanceArenaScoreboards::IsMatchScreen(FVector(0.0, 2600.0, 1700.0), Centre, { Centre }));
	TestTrue(TEXT("No mat found: every board"), UOpenStanceArenaScoreboards::IsMatchScreen(FVector(9000.0, 0.0, 0.0), Centre, {}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceVenueScoreboardsTest, "OpenStance.Venues.MatchScoreboards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FOpenStanceVenueScoreboardsTest::RunTest(const FString& Parameters)
{
	// GDD 6.3 and issue #20: four scoreboards around the mat, two on each side, scaled down in the smaller Career venues
	// (the club dojang has one portable board). Counts the boards around the match's mat that show it: screen-material
	// slots nearest that mat and outside its octagon. A centre-hung video cube over the mat shows the score too and is
	// not one of the four. The levels are loaded, not played, so places come from the saved transforms.
	struct FWanted { const TCHAR* Map; int32 Min; int32 Max; bool bTwoEachSide; };
	const FWanted Wanted[] =
	{
		{ TEXT("L_CompetitionArena"), 4, 4, true },
		{ TEXT("L_ClubDojang"), 1, 1, false },
		{ TEXT("L_SchoolGym"), 1, 4, false },
		{ TEXT("L_ProvincialHall"), 1, 4, false },
		{ TEXT("L_NationalArena"), 4, 4, true },
		{ TEXT("L_ContinentalArena"), 4, 4, true },
		{ TEXT("L_WorldFinalStage"), 4, 4, true },
	};
	for (const FWanted& Venue : Wanted)
	{
		const FString Map = Venue.Map;
		const UWorld* Level = LoadObject<UWorld>(nullptr, *FString::Printf(TEXT("/Game/Maps/%s.%s"), *Map, *Map));
		if (!TestNotNull(*FString::Printf(TEXT("%s loads"), *Map), Level) || !Level->PersistentLevel)
		{
			continue;
		}
		TArray<FVector> Mats, Boards;
		FVector Start = FVector::ZeroVector;
		for (const AActor* Actor : Level->PersistentLevel->Actors)
		{
			if (const APlayerStart* PlayerStart = Cast<APlayerStart>(Actor))
			{
				Start = PlayerStart->GetRootComponent()->GetRelativeLocation();
				continue;
			}
			const AStaticMeshActor* Mesh = Cast<AStaticMeshActor>(Actor);
			const UStaticMeshComponent* Comp = Mesh ? Mesh->GetStaticMeshComponent() : nullptr;
			const UStaticMesh* Asset = Comp ? Comp->GetStaticMesh() : nullptr;
			if (!Asset)
			{
				continue;
			}
			if (Asset->GetName() == OpenStanceArenaMat::OctagonMeshName)
			{
				Mats.Add(Comp->GetRelativeLocation());
			}
			for (int32 Slot = 0; Slot < Comp->GetNumMaterials(); ++Slot)
			{
				const UMaterialInterface* Material = Comp->GetMaterial(Slot);
				if (Material && Material->GetName().StartsWith(UOpenStanceArenaScoreboards::ScreenMaterialName))
				{
					Boards.Add(Comp->GetRelativeLocation());
				}
			}
		}
		if (!TestFalse(FString::Printf(TEXT("%s has a mat"), *Map), Mats.IsEmpty()))
		{
			continue;
		}
		FVector MatchMat = Mats[0];
		for (const FVector& Mat : Mats)
		{
			MatchMat = FVector::DistSquared2D(Mat, Start) < FVector::DistSquared2D(MatchMat, Start) ? Mat : MatchMat;
		}
		int32 Shown = 0, North = 0, South = 0, OverMat = 0;
		for (const FVector& Board : Boards)
		{
			if (!UOpenStanceArenaScoreboards::IsMatchScreen(Board, MatchMat, Mats))
			{
				continue;
			}
			if (FVector::Dist2D(Board, MatchMat) < 400.0)
			{
				++OverMat;
				continue;
			}
			++Shown;
			(Board.Y > MatchMat.Y ? North : South) += 1;
		}
		TestTrue(FString::Printf(TEXT("%s: %d board(s) around the mat show the match (and %d screen(s) over it), %d to %d wanted"),
			*Map, Shown, OverMat, Venue.Min, Venue.Max), Shown >= Venue.Min && Shown <= Venue.Max);
		if (Venue.bTwoEachSide)
		{
			TestTrue(FString::Printf(TEXT("%s: two on each side (%d and %d)"), *Map, North, South), North == 2 && South == 2);
		}
	}
	return true;
}

#endif
