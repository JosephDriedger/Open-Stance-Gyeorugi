#include "Combat/OpenStanceAI.h"
#include "Combat/OpenStanceMatchSim.h"
#include "Combat/OpenStanceMoveData.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace OpenStanceAITest
{
	constexpr float AIStepSeconds = 1.0f / 60.0f;

	/** A match between two controllers in the seed move table: a sim with the WT rules unless the caller changes them. */
	struct FRig
	{
		FOpenStanceMatchSim Sim;
		UDataTable* Table = nullptr;

		FRig()
		{
			Table = FOpenStanceMoveData::CreateSeedTable(GetTransientPackage());
			Sim.SetMoveTable(Table);
		}
	};

	/** What a whole match between two AI fighters came to. */
	struct FResult
	{
		bool bFinished = false;
		int32 Winner = -1;
		int32 Points[2] = { 0, 0 };
		int32 Thrown[2] = { 0, 0 };
		int32 Boundary[2] = { 0, 0 };
		int32 GamJeom[2] = { 0, 0 };
		float MeanGapCm = 0.0f;
		float MeanForwardCm[2] = { 0.0f, 0.0f };
	};

	/** Plays Chung's and Hong's AI against each other, up to MaxSeconds of simulated time. */
	FResult Play(FOpenStanceMatchSim& Sim, FOpenStanceAIOpponent& Chung, FOpenStanceAIOpponent& Hong, float MaxSeconds)
	{
		FResult R;
		double GapSum = 0.0;
		int32 GapSteps = 0;
		int32 RoundPoints[2] = { 0, 0 };
		int32 LastRound = Sim.Match.Round;
		const int32 Steps = FMath::RoundToInt(MaxSeconds / AIStepSeconds);
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			const FOpenStanceFighterControls C = Chung.Step(Sim, 0, AIStepSeconds);
			const FOpenStanceFighterControls H = Hong.Step(Sim, 1, AIStepSeconds);
			// Each round's points before the round resets them.
			for (int32 F = 0; F < 2; ++F)
			{
				RoundPoints[F] = Sim.Fighters[F].State.Score;
			}
			Sim.Step(AIStepSeconds, C, H);
			if (Sim.Match.Round != LastRound || Sim.Match.State == EOpenStanceMatchState::Finished)
			{
				if (Sim.Match.Round != LastRound)
				{
					R.Points[0] += RoundPoints[0];
					R.Points[1] += RoundPoints[1];
				}
				LastRound = Sim.Match.Round;
			}
			if (Sim.Match.IsPlayLive())
			{
				GapSum += FVector2D::Distance(Sim.Fighters[0].Motion.Position, Sim.Fighters[1].Motion.Position);
				++GapSteps;
			}
			if (Sim.Match.State == EOpenStanceMatchState::Finished)
			{
				R.bFinished = true;
				R.Points[0] += Sim.Fighters[0].State.Score;
				R.Points[1] += Sim.Fighters[1].State.Score;
				break;
			}
		}
		if (!R.bFinished)
		{
			R.Points[0] += Sim.Fighters[0].State.Score;
			R.Points[1] += Sim.Fighters[1].State.Score;
		}
		R.Winner = R.bFinished ? static_cast<int32>(Sim.MatchWinner) : -1;
		R.MeanGapCm = GapSteps ? static_cast<float>(GapSum / GapSteps) : 0.0f;
		R.Thrown[0] = Chung.GetTechniquesThrown();
		R.Thrown[1] = Hong.GetTechniquesThrown();
		for (int32 F = 0; F < 2; ++F)
		{
			R.GamJeom[F] = Sim.Fighters[F].PenaltyReasons.Num();
			for (const FString& Reason : Sim.Fighters[F].PenaltyReasons)
			{
				R.Boundary[F] += Reason.Contains(TEXT("oundar")) ? 1 : 0;
			}
		}
		return R;
	}

	/** Runs the AI as Self against a fighter that only stands, and returns every move row it started. */
	// The dummy only stands; a defending dummy also holds LT while the AI starts a technique (or a fake), as a player would.
	TSet<FName> RowsAgainstDummy(EOpenStanceAIDifficulty Difficulty, EOpenStanceAIStyle Style, int32 Seed, float Seconds, FOpenStanceAIOpponent* OutAI = nullptr,
		bool bDefendingDummy = false)
	{
		FRig Rig;
		Rig.Sim.RoundRules.CeremonySeconds = 0.0f;
		Rig.Sim.RoundRules.RoundCount = 1;
		Rig.Sim.RoundRules.RoundSeconds = Seconds + 10.0f;
		Rig.Sim.RoundRules.GapToEnd = 0;
		Rig.Sim.bNoGamJeom = true;
		Rig.Sim.StartMatch(200.0f);
		FOpenStanceAIOpponent AI(Difficulty, Style, Seed);
		AI.SetMoveTable(Rig.Table);
		TSet<FName> Rows;
		int32 Serial = 0;
		for (int32 Step = 0; Step < FMath::RoundToInt(Seconds / AIStepSeconds); ++Step)
		{
			FOpenStanceFighterControls Dummy;
			Dummy.bLT = bDefendingDummy && Rig.Sim.Fighters[0].State.CombatState == EOpenStanceCombatState::AttackStartup;
			Rig.Sim.Step(AIStepSeconds, AI.Step(Rig.Sim, 0, AIStepSeconds), Dummy);
			const FOpenStanceFighterSim& Me = Rig.Sim.Fighters[0];
			if (const FOpenStanceAttackRequest* Attack = Me.Machine.GetCurrentAttack())
			{
				if (Me.Machine.GetAttackSerial() != Serial)
				{
					Serial = Me.Machine.GetAttackSerial();
					Rows.Add(Attack->MoveName);
				}
			}
		}
		if (OutAI)
		{
			*OutAI = AI;
		}
		return Rows;
	}
}

using namespace OpenStanceAITest;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceAIGestureTest, "OpenStance.AI.Gestures", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceAIGestureTest::RunTest(const FString& Parameters)
{
	// The AI throws through the Skill Stick like a player: each of its gestures comes out as the move it asked for, in
	// either stance.
	using T = EOpenStanceTechnique;
	struct FCase
	{
		FOpenStanceAIOpponent::FPick Pick;
		const TCHAR* Row;
	};
	const auto P = [](T Technique, bool bHead, bool bBack, bool bJump)
	{
		FOpenStanceAIOpponent::FPick Pick;
		Pick.Technique = Technique;
		Pick.bHead = bHead;
		Pick.bBackLeg = bBack;
		Pick.bJump = bJump;
		return Pick;
	};
	const FCase Cases[] = {
		{ P(T::SideKick, false, false, false), TEXT("SideKick_Trunk") },
		{ P(T::Roundhouse, true, false, false), TEXT("Roundhouse_Head") },
		{ P(T::Roundhouse, false, true, false), TEXT("Roundhouse_Trunk") },
		{ P(T::Hook, true, false, false), TEXT("Hook_Head") },
		{ P(T::SpinSide, false, false, false), TEXT("SpinSide_Trunk") },
		{ P(T::Axe, true, false, false), TEXT("Axe_Head") },
		{ P(T::SpinHook, true, true, false), TEXT("SpinHook_Head") },
		{ P(T::Tornado, false, false, true), TEXT("Tornado_Trunk") },
		{ P(T::Roundhouse, false, false, true), TEXT("Roundhouse_Trunk_Jump") },
		{ P(T::Punch, false, false, false), TEXT("Punch_Trunk") },
	};
	for (int32 Stance = 0; Stance < 2; ++Stance)
	{
		for (const FCase& Case : Cases)
		{
			FRig Rig;
			Rig.Sim.RoundRules.CeremonySeconds = 0.0f;
			Rig.Sim.PenaltyRules.PassivitySeconds = 0.0f;
			Rig.Sim.StartMatch(300.0f);
			Rig.Sim.Fighters[0].State.Stance = Stance ? EOpenStanceStance::LeftLead : EOpenStanceStance::RightLead;
			const TArray<FOpenStanceFighterControls> Frames = FOpenStanceAIOpponent::GestureFrames(Case.Pick, Rig.Sim.Fighters[0].State);
			FName Thrown;
			for (int32 Step = 0; Step < Frames.Num() + 30 && Thrown.IsNone(); ++Step)
			{
				Rig.Sim.Step(AIStepSeconds, Frames.IsValidIndex(Step) ? Frames[Step] : FOpenStanceFighterControls(), FOpenStanceFighterControls());
				if (const FOpenStanceAttackRequest* Attack = Rig.Sim.Fighters[0].Machine.GetCurrentAttack())
				{
					Thrown = Attack->MoveName;
				}
			}
			TestEqual(FString::Printf(TEXT("%s (%s lead)"), Case.Row, Stance ? TEXT("left") : TEXT("right")), Thrown, FName(Case.Row));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceAIReactionTest, "OpenStance.AI.ReactionAndReads", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceAIReactionTest::RunTest(const FString& Parameters)
{
	// The AI sees an attack only ReactionSeconds after it starts (GDD 16.7: 450 ms Novice to 180 ms Master), from the
	// opponent's body, never its controller: a fake looks the same as the real thing.
	for (const EOpenStanceAIDifficulty Difficulty : { EOpenStanceAIDifficulty::Novice, EOpenStanceAIDifficulty::Master })
	{
		FRig Rig;
		Rig.Sim.RoundRules.CeremonySeconds = 0.0f;
		Rig.Sim.PenaltyRules.PassivitySeconds = 0.0f;
		Rig.Sim.StartMatch(110.0f);
		FOpenStanceAIOpponent AI(Difficulty, EOpenStanceAIStyle::AllRounder, 7);
		AI.SetMoveTable(Rig.Table);
		// Every level reads perfectly here and defends with LT, so only the reaction time differs.
		FOpenStanceAIDifficultyTuning Tuning = AI.GetTuning();
		Tuning.ReadAccuracy = 1.0f;
		Tuning.bActiveDefense = true;
		Tuning.CounterChance = 0.0f;
		Tuning.PassivityAttackSeconds = 100.0f;
		Tuning.DecisionSeconds = 100.0f;
		Tuning.bAttacks = false;
		Tuning.bMoves = false;
		AI.SetTuning(Tuning);
		// Settle a moment (the AI takes its guard), then Chung throws a head kick.
		for (int32 Step = 0; Step < 30; ++Step)
		{
			Rig.Sim.Step(AIStepSeconds, FOpenStanceFighterControls(), AI.Step(Rig.Sim, 1, AIStepSeconds));
		}
		FOpenStanceFighterControls Kick;
		Kick.bRB = true;
		Kick.RightStick = FVector2D(Rig.Sim.Fighters[0].State.GetLeadLeg() == EOpenStanceLegSide::Right ? 1.0f : -1.0f, 0.0f);
		int32 DefendStep = -1;
		int32 AttackStep = -1;
		bool bHighBlock = false;
		for (int32 Step = 0; Step < 60; ++Step)
		{
			Rig.Sim.Step(AIStepSeconds, Step < 3 ? Kick : FOpenStanceFighterControls(), AI.Step(Rig.Sim, 1, AIStepSeconds));
			if (AttackStep < 0 && Rig.Sim.Fighters[0].Machine.GetCurrentAttack())
			{
				AttackStep = Step;   // the kick shows from here on
			}
			if (DefendStep < 0 && Rig.Sim.Fighters[1].State.CombatState == EOpenStanceCombatState::ActiveDefense)
			{
				DefendStep = Step;
				bHighBlock = Rig.Sim.Fighters[1].Guarding == EOpenStanceGuarding::HighBlock;
			}
		}
		const float Seconds = (DefendStep - AttackStep) * AIStepSeconds;
		TestTrue(TEXT("the kick started"), AttackStep >= 0);
		const FString Name = FOpenStanceAIOpponent::DifficultyName(Difficulty);
		TestTrue(*FString::Printf(TEXT("%s defended"), *Name), DefendStep >= 0);
		TestTrue(*FString::Printf(TEXT("%s: the high block for a head kick"), *Name), bHighBlock);
		TestTrue(*FString::Printf(TEXT("%s reacted after %.2f s, not before its reaction time %.2f s"), *Name, Seconds, Tuning.ReactionSeconds),
			Seconds >= Tuning.ReactionSeconds - AIStepSeconds);
		TestTrue(*FString::Printf(TEXT("%s reacted within 3 frames of its reaction time (%.2f s)"), *Name, Seconds),
			Seconds <= Tuning.ReactionSeconds + 3.0f * AIStepSeconds);
	}

	// A fake (LB) is answered as if it were real: the AI does not see the button.
	{
		FRig Rig;
		Rig.Sim.RoundRules.CeremonySeconds = 0.0f;
		Rig.Sim.PenaltyRules.PassivitySeconds = 0.0f;
		Rig.Sim.StartMatch(110.0f);
		FOpenStanceAIOpponent AI(EOpenStanceAIDifficulty::Master, EOpenStanceAIStyle::AllRounder, 3);
		AI.SetMoveTable(Rig.Table);
		FOpenStanceAIDifficultyTuning Tuning = AI.GetTuning();
		Tuning.ReadAccuracy = 1.0f;
		Tuning.CounterChance = 0.0f;
		Tuning.PassivityAttackSeconds = 100.0f;
		Tuning.DecisionSeconds = 100.0f;
		Tuning.bAttacks = false;
		Tuning.bMoves = false;
		AI.SetTuning(Tuning);
		for (int32 Step = 0; Step < 30; ++Step)
		{
			Rig.Sim.Step(AIStepSeconds, FOpenStanceFighterControls(), AI.Step(Rig.Sim, 1, AIStepSeconds));
		}
		FOpenStanceAIOpponent::FPick Fake;
		Fake.Technique = EOpenStanceTechnique::Roundhouse;
		Fake.bHead = true;
		Fake.bFake = true;
		const TArray<FOpenStanceFighterControls> Frames = FOpenStanceAIOpponent::GestureFrames(Fake, Rig.Sim.Fighters[0].State);
		for (int32 Step = 0; Step < 60; ++Step)
		{
			Rig.Sim.Step(AIStepSeconds, Frames.IsValidIndex(Step) ? Frames[Step] : FOpenStanceFighterControls(), AI.Step(Rig.Sim, 1, AIStepSeconds));
		}
		TestEqual(TEXT("the fake drew a defense"), AI.GetDefensesRaised(), 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceAILevelsTest, "OpenStance.AI.LevelsAddTechniques", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceAILevelsTest::RunTest(const FString& Parameters)
{
	// GDD 16.7: Novice pressures with grounded kicks to the body; Normal adds head kicks; Advanced adds fakes, spinning and
	// jump kicks; Master the full move list. Each level against a fighter that only stands, for three minutes; Advanced and
	// Master against one that also raises a defence, since a fake is only thrown at an opponent who reacts.
	const auto Has = [](const TSet<FName>& Rows, const TCHAR* Part)
	{
		for (const FName& Row : Rows)
		{
			if (Row.ToString().Contains(Part))
			{
				return true;
			}
		}
		return false;
	};
	const auto Spinning = [&Has](const TSet<FName>& Rows) { return Has(Rows, TEXT("Spin")) || Has(Rows, TEXT("Tornado")); };
	const float Seconds = 180.0f;

	FOpenStanceAIOpponent Novice;
	const TSet<FName> NoviceRows = RowsAgainstDummy(EOpenStanceAIDifficulty::Novice, EOpenStanceAIStyle::AllRounder, 11, Seconds, &Novice);
	AddInfo(FString::Printf(TEXT("Novice threw: %s"), *FString::JoinBy(NoviceRows, TEXT(", "), [](const FName& N) { return N.ToString(); })));
	TestTrue(TEXT("Novice attacks"), NoviceRows.Num() > 0);
	TestFalse(TEXT("Novice: no head kicks"), Has(NoviceRows, TEXT("Head")));
	TestFalse(TEXT("Novice: no jumps"), Has(NoviceRows, TEXT("Jump")));
	TestFalse(TEXT("Novice: no spinning kicks"), Spinning(NoviceRows));
	TestFalse(TEXT("Novice: no punches"), Has(NoviceRows, TEXT("Punch")));
	TestEqual(TEXT("Novice never fakes"), Novice.GetFakesThrown(), 0);

	FOpenStanceAIOpponent Normal;
	const TSet<FName> NormalRows = RowsAgainstDummy(EOpenStanceAIDifficulty::Normal, EOpenStanceAIStyle::AllRounder, 12, Seconds, &Normal);
	AddInfo(FString::Printf(TEXT("Normal threw: %s"), *FString::JoinBy(NormalRows, TEXT(", "), [](const FName& N) { return N.ToString(); })));
	TestTrue(TEXT("Normal adds head kicks"), Has(NormalRows, TEXT("Head")));
	TestFalse(TEXT("Normal: no jumps"), Has(NormalRows, TEXT("Jump")));
	TestFalse(TEXT("Normal: no spinning kicks"), Spinning(NormalRows));
	TestEqual(TEXT("Normal never fakes"), Normal.GetFakesThrown(), 0);

	FOpenStanceAIOpponent Advanced;
	const TSet<FName> AdvancedRows = RowsAgainstDummy(EOpenStanceAIDifficulty::Advanced, EOpenStanceAIStyle::AllRounder, 13, Seconds, &Advanced, true);
	AddInfo(FString::Printf(TEXT("Advanced threw: %s; fakes %d; tactics keep %d pressure %d fake %d counter %d recover %d"),
		*FString::JoinBy(AdvancedRows, TEXT(", "), [](const FName& N) { return N.ToString(); }), Advanced.GetFakesThrown(),
		Advanced.GetTacticCount(EOpenStanceAITactic::KeepDistance), Advanced.GetTacticCount(EOpenStanceAITactic::Pressure),
		Advanced.GetTacticCount(EOpenStanceAITactic::Fake), Advanced.GetTacticCount(EOpenStanceAITactic::Counter),
		Advanced.GetTacticCount(EOpenStanceAITactic::Recover)));
	TestTrue(TEXT("Advanced adds spinning or jump kicks"), Spinning(AdvancedRows) || Has(AdvancedRows, TEXT("Jump")));
	TestTrue(TEXT("Advanced fakes"), Advanced.GetFakesThrown() > 0);
	TestFalse(TEXT("Advanced: no axe kick"), Has(AdvancedRows, TEXT("Axe")));
	TestFalse(TEXT("Advanced: no tornado kick"), Has(AdvancedRows, TEXT("Tornado")));

	FOpenStanceAIOpponent Master;
	const TSet<FName> MasterRows = RowsAgainstDummy(EOpenStanceAIDifficulty::Master, EOpenStanceAIStyle::AllRounder, 14, Seconds, &Master, true);
	AddInfo(FString::Printf(TEXT("Master threw: %s"), *FString::JoinBy(MasterRows, TEXT(", "), [](const FName& N) { return N.ToString(); })));
	TestTrue(TEXT("Master uses more of the move list than Novice"), MasterRows.Num() > NoviceRows.Num());
	TestTrue(TEXT("Master fakes"), Master.GetFakesThrown() > 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceAIMatchTest, "OpenStance.AI.EasiestAgainstHardest", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceAIMatchTest::RunTest(const FString& Parameters)
{
	// Whole WT matches between Master and Novice (each side twice): every match finishes on its own, as an unattended
	// bracket slot must, and Master wins them.
	int32 MasterWins = 0;
	int32 MasterPoints = 0;
	int32 NovicePoints = 0;
	const int32 Matches = 4;
	for (int32 Match = 0; Match < Matches; ++Match)
	{
		FRig Rig;
		Rig.Sim.RoundRules.CeremonySeconds = 1.0f;
		Rig.Sim.RoundRules.BreakSeconds = 1.0f;
		Rig.Sim.StartMatch(200.0f);
		const int32 MasterSide = Match % 2;
		FOpenStanceAIOpponent A(MasterSide == 0 ? EOpenStanceAIDifficulty::Master : EOpenStanceAIDifficulty::Novice, EOpenStanceAIStyle::AllRounder, 100 + Match);
		FOpenStanceAIOpponent B(MasterSide == 1 ? EOpenStanceAIDifficulty::Master : EOpenStanceAIDifficulty::Novice, EOpenStanceAIStyle::AllRounder, 200 + Match);
		A.SetMoveTable(Rig.Table);
		B.SetMoveTable(Rig.Table);
		const FResult R = Play(Rig.Sim, A, B, 600.0f);
		AddInfo(FString::Printf(TEXT("Match %d (Master is %s): %s, winner %s, points %d-%d, thrown %d-%d, gam-jeom %d-%d (boundary %d-%d), mean gap %.0f cm"),
			Match + 1, MasterSide == 0 ? TEXT("Chung") : TEXT("Hong"), R.bFinished ? TEXT("finished") : TEXT("unfinished"),
			R.Winner == 0 ? TEXT("Chung") : R.Winner == 1 ? TEXT("Hong") : TEXT("-"), R.Points[0], R.Points[1], R.Thrown[0], R.Thrown[1],
			R.GamJeom[0], R.GamJeom[1], R.Boundary[0], R.Boundary[1], R.MeanGapCm));
		TestTrue(FString::Printf(TEXT("match %d finished"), Match + 1), R.bFinished);
		TestTrue(FString::Printf(TEXT("match %d: both fighters attacked"), Match + 1), R.Thrown[0] > 0 && R.Thrown[1] > 0);
		MasterWins += R.Winner == MasterSide ? 1 : 0;
		MasterPoints += R.Points[MasterSide];
		NovicePoints += R.Points[1 - MasterSide];
		// Boundary awareness: the AI walks itself out of the mat no more than now and then.
		TestTrue(FString::Printf(TEXT("match %d: few boundary gam-jeom"), Match + 1), R.Boundary[0] + R.Boundary[1] <= 3);
	}
	TestTrue(FString::Printf(TEXT("Master won %d of %d"), MasterWins, Matches), MasterWins >= Matches - 1);
	TestTrue(FString::Printf(TEXT("Master outscored Novice %d to %d"), MasterPoints, NovicePoints), MasterPoints > NovicePoints);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceAIStyleTest, "OpenStance.AI.Styles", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceAIStyleTest::RunTest(const FString& Parameters)
{
	// The styles fight differently against the same opponent: the pressure fighter closes in and throws more; the counter
	// fighter keeps away and answers; the head-kick specialist goes to the head; the cut-kick blocker side-kicks.
	struct FStyleRun
	{
		EOpenStanceAIStyle Style;
		FResult Result;
		int32 Counters = 0;
		int32 HeadRows = 0;
		int32 SideKicks = 0;
	};
	TArray<FStyleRun> Runs;
	// Several matches a style, as one match is too chancy to tell a style by.
	constexpr int32 MatchesEach = 6;
	for (const EOpenStanceAIStyle Style : { EOpenStanceAIStyle::Pressure, EOpenStanceAIStyle::Counter, EOpenStanceAIStyle::HeadKicker, EOpenStanceAIStyle::CutKicker, EOpenStanceAIStyle::AllRounder })
	{
		FStyleRun& Run = Runs.AddDefaulted_GetRef();
		Run.Style = Style;
		double GapSum = 0.0;
		int32 GapSteps = 0;
		for (int32 Match = 0; Match < MatchesEach; ++Match)
		{
			FRig Rig;
			Rig.Sim.RoundRules.CeremonySeconds = 0.0f;
			Rig.Sim.RoundRules.RoundCount = 1;
			Rig.Sim.RoundRules.RoundSeconds = 180.0f;
			Rig.Sim.RoundRules.GapToEnd = 0;
			Rig.Sim.StartMatch(200.0f);
			FOpenStanceAIOpponent A(EOpenStanceAIDifficulty::Advanced, Style, 31 + 2 * Match);
			FOpenStanceAIOpponent B(EOpenStanceAIDifficulty::Advanced, EOpenStanceAIStyle::AllRounder, 32 + 2 * Match);
			A.SetMoveTable(Rig.Table);
			B.SetMoveTable(Rig.Table);
			// Count Chung's head and side kicks as they start.
			int32 Serial = 0;
			for (int32 Step = 0; Step < FMath::RoundToInt(180.0f / AIStepSeconds) && Rig.Sim.Match.State != EOpenStanceMatchState::Finished; ++Step)
			{
				const FOpenStanceFighterControls C = A.Step(Rig.Sim, 0, AIStepSeconds);
				const FOpenStanceFighterControls H = B.Step(Rig.Sim, 1, AIStepSeconds);
				Rig.Sim.Step(AIStepSeconds, C, H);
				const FOpenStanceFighterSim& Me = Rig.Sim.Fighters[0];
				if (const FOpenStanceAttackRequest* Attack = Me.Machine.GetCurrentAttack())
				{
					if (Me.Machine.GetAttackSerial() != Serial)
					{
						Serial = Me.Machine.GetAttackSerial();
						Run.HeadRows += Attack->Row.Target == EOpenStanceTarget::Head ? 1 : 0;
						Run.SideKicks += Attack->Row.Technique == EOpenStanceTechnique::SideKick ? 1 : 0;
					}
				}
				if (Rig.Sim.Match.IsPlayLive())
				{
					GapSum += FVector2D::Distance(Rig.Sim.Fighters[0].Motion.Position, Rig.Sim.Fighters[1].Motion.Position);
					++GapSteps;
				}
			}
			Run.Result.Thrown[0] += A.GetTechniquesThrown();
			Run.Counters += A.GetCountersThrown();
		}
		Run.Result.MeanGapCm = GapSteps ? static_cast<float>(GapSum / GapSteps) : 0.0f;
		AddInfo(FString::Printf(TEXT("%s over %d matches: thrown %d, head %d, side kicks %d, counters %d, mean gap %.0f cm"),
			*FOpenStanceAIOpponent::StyleName(Style), MatchesEach, Run.Result.Thrown[0], Run.HeadRows, Run.SideKicks, Run.Counters, Run.Result.MeanGapCm));
	}
	const FStyleRun& Pressure = Runs[0];
	const FStyleRun& Counter = Runs[1];
	const FStyleRun& Head = Runs[2];
	const FStyleRun& Cut = Runs[3];
	const FStyleRun& All = Runs[4];
	// Stamina caps how often anyone can kick (GDD 8.9), so the styles differ more in where they stand than in how much.
	TestTrue(TEXT("the pressure fighter fights closer than the counter fighter"), Pressure.Result.MeanGapCm < Counter.Result.MeanGapCm);
	TestTrue(TEXT("the counter fighter counters more than the pressure fighter"), Counter.Counters > Pressure.Counters);
	TestTrue(TEXT("the head-kick specialist goes to the head more often than the all-rounder"),
		Head.HeadRows * All.Result.Thrown[0] > All.HeadRows * Head.Result.Thrown[0]);
	TestTrue(TEXT("the cut-kick blocker side-kicks more than the all-rounder"), Cut.SideKicks > All.SideKicks);
	return true;
}

#endif
