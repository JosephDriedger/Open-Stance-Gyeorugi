#include "Combat/OpenStanceShowcaseMatch.h"
#include "Combat/OpenStanceMoveData.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceRegressionStancesTest, "OpenStance.Showcase.RegressionStances", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceRegressionStancesTest::RunTest(const FString& Parameters)
{
	for (const auto Script : { FOpenStanceShowcaseMatch::EScript::Regression, FOpenStanceShowcaseMatch::EScript::MirroredRegression })
	{
		FOpenStanceMatchSim Sim;
		Sim.SetMoveTable(FOpenStanceMoveData::CreateSeedTable(GetTransientPackage()));
		FOpenStanceShowcaseMatch Director(Script);
		FOpenStanceShowcaseMatch::UseShowcaseRules(Sim);
		Sim.StartMatch(300.0f);
		TArray<EOpenStanceStance> MixedEntries[2];
		int32 Steps = 0;
		for (; Steps < 10000; ++Steps)
		{
			FOpenStanceFighterControls Inputs[2];
			if (!Director.Step(Sim, Inputs))
			{
				break;
			}
			for (int32 Fighter = 0; Fighter < 2; ++Fighter)
			{
				if (Inputs[Fighter].DPad == EOpenStanceDPad::Right)
				{
					MixedEntries[Fighter].Add(Sim.Fighters[Fighter].State.Stance);
				}
			}
			Sim.Step(1.0f / 60.0f, Inputs[0], Inputs[1]);
		}
		TestTrue(TEXT("regression finishes"), Steps < 10000);
		for (const auto& Entries : MixedEntries)
		{
			const bool bFull = Script == FOpenStanceShowcaseMatch::EScript::Regression;
			if (TestEqual(TEXT("guard changes in requested passes"), Entries.Num(), bFull ? 2 : 1))
			{
				TestEqual(TEXT("last pass enters Mixed mirrored"), Entries.Last(), EOpenStanceStance::LeftLead);
				if (bFull)
				{
					TestEqual(TEXT("first pass enters Mixed unmirrored"), Entries[0], EOpenStanceStance::RightLead);
				}
			}
		}
	}
	return true;
}

#endif
