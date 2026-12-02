#include "Combat/OpenStanceShowcaseMatch.h"
#include "Combat/OpenStanceMoveData.h"
#include "Engine/DataTable.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceShowcaseMatchTest, "OpenStance.Showcase.MatchCoversEverything", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceShowcaseMatchTest::RunTest(const FString& Parameters)
{
	// os.PlayShowcase match, headless: the director plays both fighters through the match sim, as the greybox does with
	// the posed skeletons (here the hit registry's synthetic tips). Every technique in the move table must be thrown and
	// each kind of knockdown must happen from a hit that lands.
	FOpenStanceMatchSim Sim;
	const UDataTable* Table = LoadObject<UDataTable>(nullptr, TEXT("/Game/Combat/DT_MoveData.DT_MoveData"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	Sim.SetMoveTable(Table ? Table : FOpenStanceMoveData::CreateSeedTable(GetTransientPackage()));
	FOpenStanceShowcaseMatch Director;
	TArray<FString> Lines;
	Director.LogSink = [&Lines](const FString& Line) { Lines.Add(Line); };
	FOpenStanceShowcaseMatch::UseShowcaseRules(Sim);
	Sim.StartMatch(300.0f);
	int32 Steps = 0;
	for (; Steps < 60 * 60 * 10; ++Steps)
	{
		FOpenStanceFighterControls Both[2];
		if (!Director.Step(Sim, Both))
		{
			break;
		}
		Sim.Step(1.0f / 60.0f, Both[0], Both[1]);
	}
	for (const FString& Line : Lines)
	{
		AddInfo(Line);
	}
	for (const FOpenStanceMatchLogEntry& Entry : Sim.Log)
	{
		AddInfo(FString::Printf(TEXT("match: %s %s"), Entry.Side == EOpenStanceSide::Chung ? TEXT("Chung") : TEXT("Hong"), *Entry.Text));
	}
	AddInfo(FString::Printf(TEXT("%.1f s of match"), Steps / 60.0f));
	TestTrue(TEXT("the showcase ends"), Steps < 60 * 60 * 10);
	for (const FName& Row : FOpenStanceShowcaseMatch::ExpectedRows())
	{
		TestTrue(FString::Printf(TEXT("%s is thrown"), *Row.ToString()), Director.GetThrown().Contains(Row));
	}
	const TArray<FString>& Downs = Director.GetKnockdowns();
	TestTrue(TEXT("Hong knocked down by a head kick"), Downs.Contains(TEXT("1 Head")));
	TestTrue(TEXT("Chung knocked down by a body kick"), Downs.Contains(TEXT("0 Trunk")));
	TestTrue(TEXT("Hong knocked down in the air"), Downs.Contains(TEXT("1 Air")));
	TestFalse(TEXT("the match did not end early"), Sim.Match.State == EOpenStanceMatchState::Finished);
	return true;
}

#endif
