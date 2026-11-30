#include "Combat/OpenStanceMatchSim.h"
#include "Combat/OpenStanceMoveData.h"
#include "Combat/OpenStanceReferee.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

// Referee Mode (GDD 3.5): the player is the referee and their calls run the match.

namespace
{
	/** A Referee Mode match at 60 Hz with the NPC referee showing the player's calls. */
	struct FRefereeModeRig
	{
		FOpenStanceMatchSim Sim;
		FOpenStanceReferee Referee;
		FOpenStanceFighterControls Chung;
		FOpenStanceFighterControls Hong;
		TArray<FString> Terms;

		explicit FRefereeModeRig(float Distance = 200.0f)
		{
			Sim.SetMoveTable(FOpenStanceMoveData::CreateSeedTable(GetTransientPackage()));
			Sim.RoundRules.BreakSeconds = 1.0f;
			Sim.PenaltyRules.PassivitySeconds = 0.0f;
			Sim.bRefereeCalls = true;
			Sim.StartMatch(Distance);
			Referee.Reset(Sim, 0, 3);
			Referee.SetPlayerControl(true);
		}

		void Run(float Seconds)
		{
			for (int32 Step = 0; Step < FMath::Max(1, FMath::RoundToInt(Seconds * 60.0f)); ++Step)
			{
				Sim.Step(1.0f / 60.0f, Chung, Hong);
				Referee.Update(1.0f / 60.0f, Sim, 0);
				for (const FOpenStanceRefereeCall& Call : Referee.GetNewCalls())
				{
					Terms.Add(Call.Term);
				}
			}
		}

		/** Through the ceremony to live play, as the referee player calls it. */
		void Open()
		{
			Sim.RefereeCall(EOpenStanceRefereeCommand::AttentionOrBow);
			Sim.RefereeCall(EOpenStanceRefereeCommand::AttentionOrBow);
			Sim.RefereeCall(EOpenStanceRefereeCommand::Ready);
			Sim.RefereeCall(EOpenStanceRefereeCommand::StartOrContinue);
			Run(0.1f);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceRefereeModeCeremonyTest, "OpenStance.RefereeMode.Ceremony", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceRefereeModeCeremonyTest::RunTest(const FString& Parameters)
{
	FRefereeModeRig Rig;
	Rig.Run(5.0f);
	TestEqual(TEXT("the fighters wait on their marks for the referee"), Rig.Sim.Match.State, EOpenStanceMatchState::Ready);
	TestEqual(TEXT("and nothing has been called"), Rig.Terms.Num(), 0);

	TestTrue(TEXT("D-pad Up calls CHARYEOT"), Rig.Sim.RefereeCall(EOpenStanceRefereeCommand::AttentionOrBow));
	TestTrue(TEXT("again, KYEONGRYE"), Rig.Sim.RefereeCall(EOpenStanceRefereeCommand::AttentionOrBow));
	TestTrue(TEXT("D-pad Down, JOON-BI"), Rig.Sim.RefereeCall(EOpenStanceRefereeCommand::Ready));
	Rig.Run(1.0f);
	TestEqual(TEXT("still waiting for SHI-JAK"), Rig.Sim.Match.State, EOpenStanceMatchState::Ready);
	TestTrue(TEXT("A calls SHI-JAK"), Rig.Sim.RefereeCall(EOpenStanceRefereeCommand::StartOrContinue));
	Rig.Run(3.0f);
	TestEqual(TEXT("play is live"), Rig.Sim.Match.State, EOpenStanceMatchState::Running);
	TestEqual(TEXT("the referee showed the four calls in order"), Rig.Terms, TArray<FString>({ TEXT("CHARYEOT"), TEXT("KYEONGRYE"), TEXT("JOON-BI"), TEXT("SHI-JAK") }));
	TestFalse(TEXT("JOON-BI does nothing once play is live"), Rig.Sim.RefereeCall(EOpenStanceRefereeCommand::Ready));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceRefereeModeClinchTest, "OpenStance.RefereeMode.Clinch", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceRefereeModeClinchTest::RunTest(const FString& Parameters)
{
	// Chest to chest from the start: the clinch is held until the referee calls KAL-YEO.
	FRefereeModeRig Rig(70.0f);
	Rig.Open();
	Rig.Chung.LeftStick = FVector2D(0.0, 1.0);   // Chung keeps pushing in
	Rig.Run(2.0f);
	TestEqual(TEXT("the clinch holds without the referee's call"), Rig.Sim.ClinchPhase, EOpenStanceClinchPhase::Held);
	TestEqual(TEXT("the push past a second is in the answer key"), Rig.Sim.AnswerKey.Num(), 1);
	TestEqual(TEXT("for Chung"), Rig.Sim.AnswerKey.Num() > 0 ? Rig.Sim.AnswerKey[0].Fighter : -1, 0);
	TestEqual(TEXT("but gives no gam-jeom on its own"), Rig.Sim.Fighters[0].MatchGamJeom, 0);
	TestFalse(TEXT("KYE-SOK does nothing in a held clinch"), Rig.Sim.RefereeCall(EOpenStanceRefereeCommand::StartOrContinue));

	Rig.Chung.LeftStick = FVector2D::ZeroVector;
	TestTrue(TEXT("B calls KAL-YEO"), Rig.Sim.RefereeCall(EOpenStanceRefereeCommand::Break));
	Rig.Run(2.0f);
	TestFalse(TEXT("the fighters are parted"), Rig.Sim.IsInClinch());
	TestEqual(TEXT("and wait for the referee"), Rig.Sim.Match.State, EOpenStanceMatchState::Stopped);
	TestTrue(TEXT("A calls KYE-SOK"), Rig.Sim.RefereeCall(EOpenStanceRefereeCommand::StartOrContinue));
	TestEqual(TEXT("play is live again"), Rig.Sim.Match.State, EOpenStanceMatchState::Running);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceRefereeModeGamJeomTest, "OpenStance.RefereeMode.GamJeom", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceRefereeModeGamJeomTest::RunTest(const FString& Parameters)
{
	FRefereeModeRig Rig;
	Rig.Open();
	TestTrue(TEXT("the referee gives Hong a gam-jeom"), Rig.Sim.RefereeCall(EOpenStanceRefereeCommand::GamJeom, 1, TEXT("Kick below the waist")));
	TestEqual(TEXT("Hong has it"), Rig.Sim.Fighters[1].State.GamJeom, 1);
	TestEqual(TEXT("Chung has the point"), Rig.Sim.Fighters[0].State.Score, 1);
	TestEqual(TEXT("with the referee's reason"), Rig.Sim.Fighters[1].PenaltyReasons.Num() > 0 ? Rig.Sim.Fighters[1].PenaltyReasons[0] : FString(), FString(TEXT("Kick below the waist")));
	Rig.Run(3.0f);
	TestEqual(TEXT("play stays stopped until KYE-SOK"), Rig.Sim.Match.State, EOpenStanceMatchState::Stopped);
	TestTrue(TEXT("the referee pointed at the fighter"), Rig.Terms.Contains(TEXT("GAM-JEOM")));
	TestTrue(TEXT("A continues"), Rig.Sim.RefereeCall(EOpenStanceRefereeCommand::StartOrContinue));
	TestEqual(TEXT("eight reasons on the wheel"), FOpenStanceMatchSim::GetRefereeReasons().Num(), 8);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceRefereeModeEndTest, "OpenStance.RefereeMode.RoundAndMatchEnd", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceRefereeModeEndTest::RunTest(const FString& Parameters)
{
	FRefereeModeRig Rig;
	Rig.Sim.RoundRules.RoundCount = 2;   // round 1 goes to the tie-break; round 2 always ends the match
	Rig.Open();
	Rig.Sim.SetClock(0.2f);
	Rig.Run(0.5f);
	TestEqual(TEXT("the clock ends the round"), Rig.Sim.Match.State, EOpenStanceMatchState::RoundBreak);
	TestFalse(TEXT("but KEU-MAN waits for the referee"), Rig.Terms.Contains(TEXT("KEU-MAN")));
	TestTrue(TEXT("Y calls KEU-MAN"), Rig.Sim.RefereeCall(EOpenStanceRefereeCommand::Stop));
	TestFalse(TEXT("once"), Rig.Sim.RefereeCall(EOpenStanceRefereeCommand::Stop));
	Rig.Run(2.0f);
	TestEqual(TEXT("the next round waits on the marks"), Rig.Sim.Match.State, EOpenStanceMatchState::Ready);
	TestEqual(TEXT("round 2"), Rig.Sim.Match.Round, 2);
	TestTrue(TEXT("SHI-JAK starts it"), Rig.Sim.RefereeCall(EOpenStanceRefereeCommand::StartOrContinue));

	// Chung takes the round on points, and with it the match.
	Rig.Sim.SetScore(3, 0);
	Rig.Sim.SetClock(0.2f);
	TestFalse(TEXT("no hand to raise before the end"), Rig.Sim.RefereeCall(EOpenStanceRefereeCommand::RaiseHand, 0));
	Rig.Run(0.5f);
	TestEqual(TEXT("the match is over"), Rig.Sim.Match.State, EOpenStanceMatchState::Finished);
	TestFalse(TEXT("the winner's hand waits for the referee"), Rig.Terms.Contains(TEXT("CHUNG SEUNG")));
	TestTrue(TEXT("RT raises Chung's hand"), Rig.Sim.RefereeCall(EOpenStanceRefereeCommand::RaiseHand, 0));
	TestTrue(TEXT("the right one"), Rig.Sim.bRaisedRightHand);
	TestFalse(TEXT("once"), Rig.Sim.RefereeCall(EOpenStanceRefereeCommand::RaiseHand, 1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceRefereeModeWalkTest, "OpenStance.RefereeMode.Walk", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceRefereeModeWalkTest::RunTest(const FString& Parameters)
{
	FRefereeModeRig Rig;
	const FVector2D Start = Rig.Referee.GetPosition();
	Rig.Referee.SetPlayerInput(FVector2D(0.0, 1.0), 0.0f);
	Rig.Run(0.5f);
	TestTrue(TEXT("the referee walks where the stick points"), Rig.Referee.GetPosition().Y > Start.Y + 80.0);
	Rig.Referee.SetPlayerInput(FVector2D(0.0, 1.0), 0.0f);
	Rig.Run(10.0f);
	TestTrue(TEXT("and stays on the mat"), Rig.Referee.GetPosition().Size() <= Rig.Referee.Tuning.MatLimitCm + 1.0);
	const FVector2D Facing = Rig.Referee.GetFacing();
	Rig.Referee.SetPlayerInput(FVector2D::ZeroVector, 90.0f);
	Rig.Run(1.0f);
	const float Turned = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector2D::DotProduct(Facing, Rig.Referee.GetFacing())), -1.0f, 1.0f)));
	TestTrue(TEXT("RS turns the referee"), FMath::Abs(Turned - 90.0f) < 5.0f);
	return true;
}

#endif
