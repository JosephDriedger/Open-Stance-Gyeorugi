#include "Combat/OpenStanceAI.h"
#include "Combat/OpenStanceMatchSim.h"
#include "Combat/OpenStanceMoveData.h"
#include "Combat/OpenStanceReferee.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** Chung knocks Hong down with a head roundhouse into a lowered guard; Hong can tap A while down. 60 Hz. */
	struct FKnockdownRig
	{
		FOpenStanceMatchSim Sim;
		FOpenStanceFighterControls Chung;
		FOpenStanceFighterControls Hong;
		/** Presses of A a second Hong makes while down; 0 for none. */
		float HongTapsPerSecond = 0.0f;
		/** The falls the double knockdown's hits gave, before DoubleKnockDown lengthens them. */
		float NaturalDown[2] = { 0.0f, 0.0f };
		float Clock = 0.0f;

		explicit FKnockdownRig(bool bEqualTerms = true, int32 ChungPower = 70)
		{
			Sim.SetMoveTable(FOpenStanceMoveData::CreateSeedTable(GetTransientPackage()));
			Sim.RoundRules.CeremonySeconds = 0.0f;
			Sim.RoundRules.BreakSeconds = 1.0f;
			Sim.PenaltyRules.PassivitySeconds = 0.0f;
			Sim.bEqualTerms = bEqualTerms;
			Sim.Fighters[0].PowerAttribute = ChungPower;
			Sim.StartMatch(90.0f);
		}

		void Run(float Seconds)
		{
			for (int32 Step = 0; Step < FMath::Max(1, FMath::RoundToInt(Seconds * 60.0f)); ++Step)
			{
				Clock += 1.0f / 60.0f;
				Hong.bA = HongTapsPerSecond > 0.0f && FMath::Frac(Clock * HongTapsPerSecond) < 0.5f;
				Sim.Step(1.0f / 60.0f, Chung, Hong);
			}
		}

		/** Lowers Hong's guard, tires Hong if asked, and lands the head kick. True once Hong is down under the count. */
		bool KnockDown(bool bTired)
		{
			Hong.DPad = EOpenStanceDPad::Down;
			Run(0.4f);
			Hong.DPad = EOpenStanceDPad::None;
			Sim.Fighters[1].bNextHitKnocksDown = true;
			if (bTired)
			{
				Sim.Fighters[1].State.Stamina = 10.0f;
				Sim.Fighters[1].PreviousStamina = 10.0f;
			}
			Sim.ThrowMove(0, TEXT("Roundhouse_Head"), EOpenStanceLegSide::Right);
			for (int32 Step = 0; Step < 90 && !Sim.IsCounting(); ++Step)
			{
				Run(1.0f / 60.0f);
			}
			return Sim.IsCounting() && Sim.Fighters[1].State.CombatState == EOpenStanceCombatState::KnockedDown;
		}

		float DownSeconds() const { return Sim.Fighters[1].Machine.GetKnockdownSeconds(); }

		/** Both lower their guards and throw the same head kick at once: a trade that puts both down in the same step. */
		bool DoubleKnockDown()
		{
			Chung.DPad = EOpenStanceDPad::Down;
			Hong.DPad = EOpenStanceDPad::Down;
			Run(0.4f);
			Chung.DPad = EOpenStanceDPad::None;
			Hong.DPad = EOpenStanceDPad::None;
			Sim.Fighters[0].bNextHitKnocksDown = true;
			Sim.Fighters[1].bNextHitKnocksDown = true;
			for (int32 Index = 0; Index < 2; ++Index)
			{
				Sim.Fighters[Index].State.Stamina = 10.0f;
				Sim.Fighters[Index].PreviousStamina = 10.0f;
			}
			Sim.ThrowMove(0, TEXT("Roundhouse_Head"), EOpenStanceLegSide::Right);
			Sim.ThrowMove(1, TEXT("Roundhouse_Head"), EOpenStanceLegSide::Right);
			for (int32 Step = 0; Step < 90 && !Sim.IsCounting(); ++Step)
			{
				Run(1.0f / 60.0f);
			}
			if (!Sim.IsCountedFighter(0) || !Sim.IsCountedFighter(1))
			{
				return false;
			}
			// Falls long enough that neither beats the count without tapping A.
			for (int32 Index = 0; Index < 2; ++Index)
			{
				NaturalDown[Index] = Sim.Fighters[Index].Machine.GetKnockdownSeconds();
				Sim.Fighters[Index].Machine.SetKnockdownSeconds(9.0f, Sim.Fighters[Index].State);
			}
			return true;
		}

		/** Runs with each fighter tapping A at its own rate while down (0: no taps). */
		void RunTapping(float Seconds, float ChungTaps, float HongTaps)
		{
			for (int32 Step = 0; Step < FMath::RoundToInt(Seconds * 60.0f); ++Step)
			{
				Clock += 1.0f / 60.0f;
				Chung.bA = ChungTaps > 0.0f && FMath::Frac(Clock * ChungTaps) < 0.5f;
				Hong.bA = HongTaps > 0.0f && FMath::Frac(Clock * HongTaps) < 0.5f;
				Sim.Step(1.0f / 60.0f, Chung, Hong);
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceKnockdownTimeTest, "OpenStance.Combat.Knockdown.Time", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceKnockdownTimeTest::RunTest(const FString& Parameters)
{
	// The harder the hit, the longer the fall: force over the technique's own, a head hit and a hit in the air add time,
	// up to the cap (GDD 8.10).
	const FOpenStanceKnockdownTuning K;
	TestEqual(TEXT("a knockdown at the technique's own force"), K.GetSeconds(1.0f, false, false), K.BaseSeconds);
	TestEqual(TEXT("a lighter one is no shorter"), K.GetSeconds(0.8f, false, false), K.BaseSeconds);
	TestTrue(TEXT("harder is longer"), K.GetSeconds(1.3f, false, false) > K.GetSeconds(1.15f, false, false));
	TestEqual(TEXT("to the head adds HeadSeconds"), K.GetSeconds(1.1f, true, false), K.GetSeconds(1.1f, false, false) + K.HeadSeconds);
	TestEqual(TEXT("in the air adds AirborneSeconds"), K.GetSeconds(1.1f, false, true), K.GetSeconds(1.1f, false, false) + K.AirborneSeconds);
	TestEqual(TEXT("capped"), K.GetSeconds(3.0f, true, true), K.MaxSeconds);
	TestTrue(TEXT("a light body knockdown needs no help to beat the count"), K.GetSeconds(1.0f, false, false) + 0.6f < 8.0f);

	// A real head knockdown: rested, it lasts the base plus the head time; tired, the same kick lands harder and longer.
	FKnockdownRig Rested;
	TestTrue(TEXT("the head kick knocks Hong down"), Rested.KnockDown(false));
	FKnockdownRig Tired;
	TestTrue(TEXT("and a tired Hong"), Tired.KnockDown(true));
	TestTrue(TEXT("a head knockdown is at least base plus head time"), Rested.DownSeconds() >= K.BaseSeconds + K.HeadSeconds - 0.01f);
	TestTrue(TEXT("a tired fighter stays down longer"), Tired.DownSeconds() > Rested.DownSeconds() + 0.5f);

	// Power (GDD 5.4): the attacker's Power raises the impact, so the same kick keeps the fighter down longer; Equal Terms
	// holds everyone at 70.
	FKnockdownRig Strong(false, 100);
	TestTrue(TEXT("Power 100 knocks Hong down"), Strong.KnockDown(false));
	FKnockdownRig Weak(false, 40);
	TestTrue(TEXT("so does Power 40"), Weak.KnockDown(false));
	TestTrue(TEXT("Power 100 keeps the fighter down longer than Power 70"), Strong.DownSeconds() > Rested.DownSeconds() + 0.5f);
	TestTrue(TEXT("Power 40 no longer than Power 70"), Weak.DownSeconds() <= Rested.DownSeconds() + 0.01f);
	FKnockdownRig Equal(true, 100);
	TestTrue(TEXT("Equal Terms knocks Hong down"), Equal.KnockDown(false));
	TestEqual(TEXT("Equal Terms ignores Power"), Equal.DownSeconds(), Rested.DownSeconds());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceKnockdownGetUpTest, "OpenStance.Combat.Knockdown.GetUp", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceKnockdownGetUpTest::RunTest(const FString& Parameters)
{
	// Tapping A while down cuts the time on the floor, one cut a press however long A is held, never below the floor.
	{
		FKnockdownRig Rig;
		TestTrue(TEXT("Hong is down"), Rig.KnockDown(true));
		const float Before = Rig.DownSeconds();
		Rig.Hong.bA = true;
		Rig.Sim.Step(1.0f / 60.0f, Rig.Chung, Rig.Hong);
		Rig.Sim.Step(1.0f / 60.0f, Rig.Chung, Rig.Hong);
		Rig.Sim.Step(1.0f / 60.0f, Rig.Chung, Rig.Hong);
		TestEqual(TEXT("A held through the hit counts only once released"), Rig.DownSeconds(), Before);
		Rig.Hong.bA = false;
		Rig.Sim.Step(1.0f / 60.0f, Rig.Chung, Rig.Hong);
		Rig.Hong.bA = true;
		Rig.Sim.Step(1.0f / 60.0f, Rig.Chung, Rig.Hong);
		Rig.Sim.Step(1.0f / 60.0f, Rig.Chung, Rig.Hong);
		TestEqual(TEXT("one press, one cut"), Rig.DownSeconds(), Before - Rig.Sim.KnockdownRules.SecondsPerPress, 0.001f);
		TestEqual(TEXT("counted"), Rig.Sim.Fighters[1].GetUpPresses, 1);
		Rig.Hong.bA = false;
		Rig.HongTapsPerSecond = 30.0f;
		Rig.Run(0.5f);
		Rig.HongTapsPerSecond = 0.0f;
		TestTrue(TEXT("never below the floor"), Rig.DownSeconds() >= Rig.Sim.KnockdownRules.FloorSeconds - 0.001f);
	}

	// A hard knockdown with no help: still down at YEODEOL, so the referee stops the contest there. Chung wins the match by
	// Referee Stops Contest, whatever the round (WT Article 18.1.4).
	{
		FKnockdownRig Rig;
		TestTrue(TEXT("Hong is down"), Rig.KnockDown(true));
		TestTrue(TEXT("this fall outlasts the count unaided"),
			Rig.DownSeconds() + Rig.Sim.Fighters[1].Machine.Tuning.GetUpSeconds > Rig.Sim.CountRules.CountTo * Rig.Sim.CountRules.SecondsPerCount);
		Rig.Run(8.2f);
		TestEqual(TEXT("the match is over"), Rig.Sim.Match.State, EOpenStanceMatchState::Finished);
		TestEqual(TEXT("Chung wins"), Rig.Sim.MatchWinner, EOpenStanceSide::Chung);
		TestEqual(TEXT("by Referee Stops Contest"), Rig.Sim.MatchEnd, EOpenStanceRoundEnd::RefereeStopsContest);
		int32 Highest = 0;
		for (const FOpenStanceMatchLogEntry& Entry : Rig.Sim.Log)
		{
			if (Entry.Text.StartsWith(TEXT("count ")))
			{
				Highest = FMath::Max(Highest, FCString::Atoi(*Entry.Text.RightChop(6)));
			}
		}
		TestEqual(TEXT("the count stops at YEODEOL"), Highest, 8);
	}

	// The same fall, tapping A: up before YEODEOL, kye-sok, and the match goes on.
	{
		FKnockdownRig Rig;
		TestTrue(TEXT("Hong is down"), Rig.KnockDown(true));
		Rig.HongTapsPerSecond = 7.0f;
		Rig.Run(9.5f);
		TestEqual(TEXT("play resumes"), Rig.Sim.Match.State, EOpenStanceMatchState::Running);
		TestTrue(TEXT("Hong is up"), Rig.Sim.Fighters[1].State.CombatState == EOpenStanceCombatState::IdleMovement);
	}

	// The AI taps A to get up too, faster at higher levels.
	{
		TestTrue(TEXT("Master taps faster than Novice"), FOpenStanceAIDifficultyTuning::Get(EOpenStanceAIDifficulty::Master).GetUpPressesPerSecond
			> FOpenStanceAIDifficultyTuning::Get(EOpenStanceAIDifficulty::Novice).GetUpPressesPerSecond);
		FKnockdownRig Rig;
		TestTrue(TEXT("Hong is down"), Rig.KnockDown(true));
		FOpenStanceAIOpponent AI(EOpenStanceAIDifficulty::Advanced, EOpenStanceAIStyle::AllRounder, 7);
		AI.SetMoveTable(FOpenStanceMoveData::CreateSeedTable(GetTransientPackage()));
		for (int32 Step = 0; Step < 60 * 3; ++Step)
		{
			const FOpenStanceFighterControls H = AI.Step(Rig.Sim, 1, 1.0f / 60.0f);
			Rig.Sim.Step(1.0f / 60.0f, Rig.Chung, H);
		}
		TestTrue(TEXT("the AI fights to get up"), Rig.Sim.Fighters[1].GetUpPresses >= 15);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceDoubleKnockdownTest, "OpenStance.Combat.Knockdown.Double", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceDoubleKnockdownTest::RunTest(const FString& Parameters)
{
	// A trade in the same step lands both ways, and one count covers both fighters (WT Article 18.1.6).
	{
		FKnockdownRig Rig;
		Rig.Sim.SetScore(2, 0);
		TestTrue(TEXT("the trade puts both down under one count"), Rig.DoubleKnockDown());
		TestEqual(TEXT("both kicks scored"), Rig.Sim.Fighters[0].State.Score - 2, Rig.Sim.Fighters[1].State.Score);
		TestEqual(TEXT("the same kick both ways keeps both down as long"), Rig.NaturalDown[0], Rig.NaturalDown[1]);
		// Neither gets up: the score before the knockdown decides (18.1.7), and the count still stops at YEO-DUL.
		Rig.RunTapping(8.2f, 0.0f, 0.0f);
		TestEqual(TEXT("the match is over"), Rig.Sim.Match.State, EOpenStanceMatchState::Finished);
		TestEqual(TEXT("decided on the score before the knockdown"), Rig.Sim.MatchEnd, EOpenStanceRoundEnd::DoubleKnockdown);
		TestEqual(TEXT("Chung led before it"), Rig.Sim.MatchWinner, EOpenStanceSide::Chung);
	}
	// Only Chung gets up by YEO-DUL: Chung wins by Referee Stops Contest.
	{
		FKnockdownRig Rig;
		TestTrue(TEXT("both down"), Rig.DoubleKnockDown());
		Rig.RunTapping(8.2f, 8.0f, 0.0f);
		TestEqual(TEXT("the match is over"), Rig.Sim.Match.State, EOpenStanceMatchState::Finished);
		TestEqual(TEXT("by Referee Stops Contest"), Rig.Sim.MatchEnd, EOpenStanceRoundEnd::RefereeStopsContest);
		TestEqual(TEXT("for the one who got up"), Rig.Sim.MatchWinner, EOpenStanceSide::Chung);
	}
	// Only Hong gets up: Hong wins.
	{
		FKnockdownRig Rig;
		TestTrue(TEXT("both down"), Rig.DoubleKnockDown());
		Rig.RunTapping(8.2f, 0.0f, 8.0f);
		TestEqual(TEXT("Hong wins"), Rig.Sim.MatchWinner, EOpenStanceSide::Hong);
		TestEqual(TEXT("by Referee Stops Contest"), Rig.Sim.MatchEnd, EOpenStanceRoundEnd::RefereeStopsContest);
	}
	// Both get up: play resumes only once both are up and the count has reached YEO-DUL.
	{
		FKnockdownRig Rig;
		TestTrue(TEXT("both down"), Rig.DoubleKnockDown());
		Rig.RunTapping(9.0f, 8.0f, 8.0f);
		TestEqual(TEXT("play resumes"), Rig.Sim.Match.State, EOpenStanceMatchState::Running);
		TestTrue(TEXT("both up"), Rig.Sim.Fighters[0].State.CombatState == EOpenStanceCombatState::IdleMovement
			&& Rig.Sim.Fighters[1].State.CombatState == EOpenStanceCombatState::IdleMovement);
	}
	// The referee counts both from beside the middle of the two, not over one of them.
	{
		FKnockdownRig Rig;
		FOpenStanceReferee Referee;
		Referee.Reset(Rig.Sim, 0, 3);
		TestTrue(TEXT("both down"), Rig.DoubleKnockDown());
		for (int32 Step = 0; Step < 60 * 4; ++Step)
		{
			Rig.Sim.Step(1.0f / 60.0f, Rig.Chung, Rig.Hong);
			Referee.Update(1.0f / 60.0f, Rig.Sim, 0);
		}
		const FVector2D A = Rig.Sim.Fighters[0].Motion.Position;
		const FVector2D B = Rig.Sim.Fighters[1].Motion.Position;
		const double ToA = (Referee.GetPosition() - A).Size();
		const double ToB = (Referee.GetPosition() - B).Size();
		AddInfo(FString::Printf(TEXT("referee %.0f cm from Chung, %.0f cm from Hong"), ToA, ToB));
		TestTrue(TEXT("about as far from each"), FMath::Abs(ToA - ToB) < 60.0);
	}
	// Both AI fighters tap to get up under the one count.
	{
		FKnockdownRig Rig;
		TestTrue(TEXT("both down"), Rig.DoubleKnockDown());
		FOpenStanceAIOpponent A(EOpenStanceAIDifficulty::Normal, EOpenStanceAIStyle::AllRounder, 3);
		FOpenStanceAIOpponent B(EOpenStanceAIDifficulty::Normal, EOpenStanceAIStyle::AllRounder, 4);
		A.SetMoveTable(FOpenStanceMoveData::CreateSeedTable(GetTransientPackage()));
		B.SetMoveTable(FOpenStanceMoveData::CreateSeedTable(GetTransientPackage()));
		for (int32 Step = 0; Step < 60 * 2; ++Step)
		{
			const FOpenStanceFighterControls C = A.Step(Rig.Sim, 0, 1.0f / 60.0f);
			const FOpenStanceFighterControls H = B.Step(Rig.Sim, 1, 1.0f / 60.0f);
			Rig.Sim.Step(1.0f / 60.0f, C, H);
		}
		TestTrue(TEXT("both AI fighters tap"), Rig.Sim.Fighters[0].GetUpPresses > 5 && Rig.Sim.Fighters[1].GetUpPresses > 5);
	}
	return true;
}

#endif
