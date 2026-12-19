#include "Combat/OpenStanceArenaScoreboards.h"
#include "Menu/OpenStanceMatchModel.h"
#include "Menu/OpenStanceMenuContent.h"
#include "Misc/AutomationTest.h"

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

#endif
