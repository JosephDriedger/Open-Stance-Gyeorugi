#include "Combat/OpenStanceAITuner.h"
#include "Combat/OpenStanceMoveData.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceAITunerTest, "OpenStance.AI.Tuner", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceAITunerTest::RunTest(const FString& Parameters)
{
	// The tuning search: every value starts inside the range that keeps its style or level, the search stays inside it,
	// plays the matches it says it plays, and gives the same answer whether the matches run in parallel or one by one.
	for (const EOpenStanceAIStyle Style : { EOpenStanceAIStyle::Pressure, EOpenStanceAIStyle::Counter, EOpenStanceAIStyle::HeadKicker, EOpenStanceAIStyle::CutKicker })
	{
		FOpenStanceAITuneSettings S;
		S.Goal = EOpenStanceAITuneGoal::Style;
		S.Style = Style;
		const TArray<FOpenStanceAITuneParam> Params = FOpenStanceAITuner::StartParams(S);
		TestEqual(TEXT("nine style values"), Params.Num(), 9);
		FOpenStanceAIStyleTuning Applied = FOpenStanceAIStyleTuning::Get(Style);
		FOpenStanceAITuner::Apply(Params, Applied);
		const FOpenStanceAIStyleTuning Shipped = FOpenStanceAIStyleTuning::Get(Style);
		for (const FOpenStanceAITuneParam& P : Params)
		{
			TestTrue(FString::Printf(TEXT("%s %s in range"), *FOpenStanceAIOpponent::StyleName(Style), *P.Name), P.Value >= P.Min && P.Value <= P.Max && P.Min < P.Max);
		}
		// The shipped values already sit inside their style's ranges, so applying the start changes nothing.
		TestEqual(FString::Printf(TEXT("%s gap round-trips"), *FOpenStanceAIOpponent::StyleName(Style)), Applied.PreferredGapCm, Shipped.PreferredGapCm);
		TestEqual(FString::Printf(TEXT("%s pressure round-trips"), *FOpenStanceAIOpponent::StyleName(Style)), Applied.PressureWeight, Shipped.PressureWeight);
		TestEqual(FString::Printf(TEXT("%s head round-trips"), *FOpenStanceAIOpponent::StyleName(Style)), Applied.HeadWeight, Shipped.HeadWeight);
	}
	for (const EOpenStanceAIDifficulty Level : { EOpenStanceAIDifficulty::Novice, EOpenStanceAIDifficulty::Normal, EOpenStanceAIDifficulty::Advanced, EOpenStanceAIDifficulty::Master })
	{
		FOpenStanceAITuneSettings S;
		S.Goal = EOpenStanceAITuneGoal::Ladder;
		S.Difficulty = Level;
		const TArray<FOpenStanceAITuneParam> Params = FOpenStanceAITuner::StartParams(S);
		TestEqual(TEXT("seven level values"), Params.Num(), 7);
		FOpenStanceAIDifficultyTuning Applied = FOpenStanceAIDifficultyTuning::Get(Level);
		FOpenStanceAITuner::Apply(Params, Applied);
		const FOpenStanceAIDifficultyTuning Shipped = FOpenStanceAIDifficultyTuning::Get(Level);
		for (const FOpenStanceAITuneParam& P : Params)
		{
			TestTrue(FString::Printf(TEXT("%s %s in range"), *FOpenStanceAIOpponent::DifficultyName(Level), *P.Name), P.Value >= P.Min && P.Value <= P.Max && P.Min < P.Max);
		}
		TestEqual(FString::Printf(TEXT("%s read accuracy round-trips"), *FOpenStanceAIOpponent::DifficultyName(Level)), Applied.ReadAccuracy, Shipped.ReadAccuracy);
		TestEqual(FString::Printf(TEXT("%s range error round-trips"), *FOpenStanceAIOpponent::DifficultyName(Level)), Applied.RangeErrorCm, Shipped.RangeErrorCm);
		// The GDD's reaction time is never a tuning value.
		TestEqual(FString::Printf(TEXT("%s reaction untouched"), *FOpenStanceAIOpponent::DifficultyName(Level)), Applied.ReactionSeconds, Shipped.ReactionSeconds);
	}

	// A tiny search with short rounds, run in parallel and one match after another.
	UDataTable* Table = FOpenStanceMoveData::CreateSeedTable(GetTransientPackage());
	FOpenStanceAITuneSettings S;
	S.Goal = EOpenStanceAITuneGoal::Style;
	S.Style = EOpenStanceAIStyle::Pressure;
	S.Difficulty = EOpenStanceAIDifficulty::Normal;
	S.Generations = 2;
	S.Offspring = 2;
	S.Matches = 2;
	S.ValidationMatches = 2;
	S.RoundCount = 1;
	S.RoundSeconds = 20.0f;
	S.Seed = 7;

	FOpenStanceAITuner Parallel(Table);
	const FOpenStanceAITuneResult A = Parallel.Run(S);
	S.Threads = 1;
	FOpenStanceAITuner Serial(Table);
	const FOpenStanceAITuneResult B = Serial.Run(S);

	// Yardstick 2 x 2, two generations of three candidates x 2, the closing check 2 x 2; and in a generation whose best
	// variation beat the current values, both again on fresh seeds (2 x 2).
	const int32 Least = 4 + 2 * 3 * 2 + 2 * 2;
	TestTrue(FString::Printf(TEXT("matches played (%d)"), A.MatchesPlayed), A.MatchesPlayed >= Least && A.MatchesPlayed <= Least + 2 * 2 * 2);
	TestEqual(TEXT("same matches in parallel and in series"), A.MatchesPlayed, B.MatchesPlayed);
	// A match can end early on the point gap, but never before the ceremony.
	TestTrue(TEXT("matches simulated time"), A.SimulatedSeconds > A.MatchesPlayed * 1.0);
	TestEqual(TEXT("tuned values"), A.Best.Num(), A.Start.Num());
	for (const FOpenStanceAITuneParam& P : A.Best)
	{
		TestTrue(FString::Printf(TEXT("tuned %s inside its range"), *P.Name), P.Value >= P.Min - KINDA_SMALL_NUMBER && P.Value <= P.Max + KINDA_SMALL_NUMBER);
	}
	TestEqual(TEXT("one pairing"), A.BestCheck.Pairings.Num(), 1);
	TestEqual(TEXT("same loss in parallel and in series"), A.BestCheck.Loss, B.BestCheck.Loss);
	for (int32 Index = 0; Index < A.Best.Num() && Index < B.Best.Num(); ++Index)
	{
		TestEqual(FString::Printf(TEXT("same tuned %s in parallel and in series"), *A.Best[Index].Name), A.Best[Index].Value, B.Best[Index].Value);
	}
	const FString Report = A.ToReport();
	TestTrue(TEXT("report has the C++ to paste"), Report.Contains(TEXT("S.PressureWeight = ")));
	TestTrue(TEXT("JSON names the run"), A.ToJson().Contains(TEXT("\"name\": \"Style_PressureFighter_Normal\"")));
	AddInfo(Report);

	// The ladder: each level is tuned against the level below.
	FOpenStanceAITuneSettings L;
	L.Goal = EOpenStanceAITuneGoal::Ladder;
	L.Difficulty = EOpenStanceAIDifficulty::Normal;
	L.Generations = 1;
	L.Offspring = 1;
	L.Matches = 2;
	L.ValidationMatches = 2;
	L.RoundCount = 1;
	L.RoundSeconds = 20.0f;
	FOpenStanceAITuner Ladder(Table);
	const FOpenStanceAITuneResult R = Ladder.Run(L);
	TestEqual(TEXT("Normal is tuned against Novice"), R.BestCheck.Pairings.Num(), 1);
	TestTrue(TEXT("ladder report has the C++ to paste"), R.ToReport().Contains(TEXT("Tn.ReadAccuracy = ")));

	// The all-rounder is the yardstick, not a style to tune.
	FOpenStanceAITuneSettings Y = S;
	Y.Style = EOpenStanceAIStyle::AllRounder;
	FOpenStanceAITuner Yard(Table);
	TestEqual(TEXT("no all-rounder style run"), Yard.Run(Y).Best.Num(), 0);
	return true;
}

#endif
