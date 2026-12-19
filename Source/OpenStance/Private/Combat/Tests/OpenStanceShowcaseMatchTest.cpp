#include "Combat/OpenStanceShowcaseMatch.h"
#include "Combat/OpenStanceMoveData.h"
#include "Combat/OpenStanceHit.h"
#include "Combat/OpenStanceProtectorProfiles.h"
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceShowcaseHeightsTest, "OpenStance.Showcase.MatchUpsAcrossHeights", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceShowcaseHeightsTest::RunTest(const FString& Parameters)
{
	// The same showcase match between the tallest and the shortest builds, each way round, and between two of the tallest
	// and two of the shortest, and the Medium build (the base fighter) against itself and the tallest: every technique still lands where it is aimed (head kicks on the head, body kicks on the
	// protector) and every kind of knockdown still happens, whoever is taller.
	const UDataTable* Table = LoadObject<UDataTable>(nullptr, TEXT("/Game/Combat/DT_MoveData.DT_MoveData"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	const TCHAR* Pairs[][2] = { { TEXT("Tall_Male"), TEXT("Compact_Female") }, { TEXT("Compact_Female"), TEXT("Tall_Male") },
		{ TEXT("Tall_Male"), TEXT("Tall_Female") }, { TEXT("Compact_Female"), TEXT("Compact_Male") },
		{ TEXT("Medium_Male"), TEXT("Medium_Female") }, { TEXT("Medium_Female"), TEXT("Tall_Male") } };
	for (const auto& Pair : Pairs)
	{
		FOpenStanceMatchSim Sim;
		Sim.SetMoveTable(Table ? Table : FOpenStanceMoveData::CreateSeedTable(GetTransientPackage()));
		FOpenStanceShowcaseMatch Director;
		FOpenStanceShowcaseMatch::UseShowcaseRules(Sim);
		Sim.Fighters[0].Protector = OpenStanceProtectorProfiles::Find(Pair[0]);
		Sim.Fighters[1].Protector = OpenStanceProtectorProfiles::Find(Pair[1]);
		Sim.StartMatch(300.0f);
		const FString Name = FString::Printf(TEXT("%s (%.0f cm) vs %s (%.0f cm)"), Pair[0], Sim.Fighters[0].Motion.HeightCm, Pair[1], Sim.Fighters[1].Motion.HeightCm);
		TestNotNull(*FString::Printf(TEXT("%s: builds found"), *Name), Sim.Fighters[0].Protector);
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
		TestTrue(*FString::Printf(TEXT("%s: the showcase ends"), *Name), Steps < 60 * 60 * 10);
		for (const FName& Row : FOpenStanceShowcaseMatch::ExpectedRows())
		{
			TestTrue(*FString::Printf(TEXT("%s: %s is thrown"), *Name, *Row.ToString()), Director.GetThrown().Contains(Row));
		}
		const TArray<FString>& Downs = Director.GetKnockdowns();
		TestTrue(*FString::Printf(TEXT("%s: head-kick knockdown"), *Name), Downs.Contains(TEXT("1 Head")));
		TestTrue(*FString::Printf(TEXT("%s: body-kick knockdown"), *Name), Downs.Contains(TEXT("0 Trunk")));
		// Where the kicks landed: a head kick that scored is on the head, a body kick on the trunk.
		int32 HeadOnTrunk = 0, Scored = 0;
		for (const FOpenStanceContact& Contact : Sim.Contacts)
		{
			if (Contact.Type != EOpenStanceContactType::Score || Contact.Technique == EOpenStanceTechnique::Punch)
			{
				continue;
			}
			++Scored;
			const bool bHeadRow = Contact.Move.ToString().Contains(TEXT("_Head"));
			HeadOnTrunk += bHeadRow && Contact.Zone != EOpenStanceBodyZone::Head ? 1 : 0;
		}
		AddInfo(FString::Printf(TEXT("%s: %d kicks scored, %d head kicks on the body"), *Name, Scored, HeadOnTrunk));
		TestTrue(*FString::Printf(TEXT("%s: kicks scored"), *Name), Scored > 10);
		TestEqual(*FString::Printf(TEXT("%s: every head kick that scored was on the head"), *Name), HeadOnTrunk, 0);
	}
	return true;
}

#endif
