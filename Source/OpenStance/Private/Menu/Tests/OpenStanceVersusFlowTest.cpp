#include "Menu/OpenStanceMenuContent.h"
#include "Menu/OpenStanceMenuTypes.h"
#include "Menu/Screens/OpenStanceVersusScreen.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	TOptional<EOpenStanceSide> Editing(const FOpenStanceMenuSession& Session, int32 Player)
	{
		return OpenStanceVersus::GetEditingSide(Session, Player);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceVersusFlowTest, "OpenStance.Menu.VersusFlow", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceVersusFlowTest::RunTest(const FString& Parameters)
{
	using namespace OpenStanceVersus;

	// Sparring and Tournament settings are the Versus screen's Match Settings page: Done goes back, there is no next screen,
	// and there is no Players row (the controllers decide 1P vs AI or 1P vs 2P).
	for (const EOpenStanceMenuScreen Screen : { EOpenStanceMenuScreen::Sparring, EOpenStanceMenuScreen::Tournament })
	{
		const OpenStanceMenuContent::FSetupDefinition* Setup = OpenStanceMenuContent::FindSetup(Screen);
		if (TestNotNull(TEXT("the settings page exists"), Setup))
		{
			TestEqual(TEXT("it has no next screen"), Setup->Next, EOpenStanceMenuScreen::None);
			TestEqual(TEXT("and its button says Done"), Setup->ContinueLabel, FString(TEXT("Done")));
			TestFalse(TEXT("no Players row"), Setup->Rows.ContainsByPredicate([](const OpenStanceMenuContent::FChoiceRow& Row) { return Row.Id == FName(TEXT("Players")); }));
		}
	}

	// One controller: it starts in the middle with both sides dark, and A does nothing until it takes a side.
	FOpenStanceMenuSession Session;
	TestFalse(TEXT("no side is taken yet"), Session.bSideChosen);
	TestFalse(TEXT("Chung is dark"), IsSideLit(Session, EOpenStanceSide::Chung));
	TestFalse(TEXT("A needs a side"), Advance(Session, 0));
	TestFalse(TEXT("one player"), IsTwoPlayer(Session));

	// Right takes Hong; left from there goes back to the middle, and left again takes Chung.
	MoveController(Session, 0, 1);
	TestEqual(TEXT("right takes Hong"), Session.PlayerSide, EOpenStanceSide::Hong);
	TestTrue(TEXT("Hong lights up"), IsSideLit(Session, EOpenStanceSide::Hong));
	TestFalse(TEXT("the AI side stays dark"), IsSideLit(Session, EOpenStanceSide::Chung));
	MoveController(Session, 0, -1);
	TestFalse(TEXT("left goes back to the middle"), Session.bSideChosen);
	MoveController(Session, 0, -1);
	TestEqual(TEXT("and left again takes Chung"), Session.PlayerSide, EOpenStanceSide::Chung);
	TestEqual(TEXT("the match reads 1P vs AI"), GetPlayersChoice(Session), 0);

	// Alone, A walks through your pick, the opponent's and Ready; B walks back and leaves from Select Sides.
	TestTrue(TEXT("A with a side"), Advance(Session, 0));
	TestTrue(TEXT("picks your fighter"), Editing(Session, 0) == TOptional<EOpenStanceSide>(EOpenStanceSide::Chung));
	Advance(Session, 0);
	TestTrue(TEXT("then the opponent's"), Editing(Session, 0) == TOptional<EOpenStanceSide>(EOpenStanceSide::Hong));
	TestTrue(TEXT("your side shows READY"), IsSideReady(Session, EOpenStanceSide::Chung));
	Advance(Session, 0);
	TestEqual(TEXT("then Ready"), Session.VersusStage, EOpenStanceVersusStage::Ready);
	TestEqual(TEXT("B from Ready"), Retreat(Session, 0), EBackResult::Stepped);
	TestEqual(TEXT("goes back to the opponent"), Session.VersusStage, EOpenStanceVersusStage::PickOpponent);
	Retreat(Session, 0);
	Retreat(Session, 0);
	TestEqual(TEXT("and on to Select Sides"), Session.VersusStage, EOpenStanceVersusStage::Sides);
	TestEqual(TEXT("where player 1's B leaves the screen"), Retreat(Session, 0), EBackResult::LeaveScreen);

	// A second controller does nothing until it is here (plugged in or pressed), and only in Sparring.
	MoveController(Session, 1, 1);
	TestFalse(TEXT("an absent pad cannot take a side"), Session.bPlayerTwoSideChosen);
	Session.Mode = EOpenStanceMatchMode::Tournament;
	SetPlayerHere(Session, 1, true);
	TestFalse(TEXT("Tournament has no player 2"), Session.bPlayerTwoHere);
	Session.Mode = EOpenStanceMatchMode::Sparring;
	SetPlayerHere(Session, 1, true);
	TestTrue(TEXT("Sparring shows P2 in the middle"), Session.bPlayerTwoHere);
	TestFalse(TEXT("still 1P vs AI while P2 stays in the middle"), IsTwoPlayer(Session));

	// Both pads hold sides: P2 cannot take the side P1 holds, and taking the other makes it 1P vs 2P.
	MoveController(Session, 1, -1);
	TestFalse(TEXT("P2 cannot take Chung from P1"), Session.bPlayerTwoSideChosen);
	MoveController(Session, 1, 1);
	TestTrue(TEXT("P2 takes Hong"), Session.bPlayerTwoSideChosen && Session.PlayerTwoSide == EOpenStanceSide::Hong);
	TestTrue(TEXT("now 1P vs 2P"), IsTwoPlayer(Session));
	TestEqual(TEXT("and the match reads it"), GetPlayersChoice(Session), 1);
	TestTrue(TEXT("both sides lit"), IsSideLit(Session, EOpenStanceSide::Chung) && IsSideLit(Session, EOpenStanceSide::Hong));
	MoveController(Session, 0, 1);
	TestFalse(TEXT("P1 can step off to the middle"), Session.bSideChosen);
	MoveController(Session, 0, 1);
	TestFalse(TEXT("but not onto P2's side"), Session.bSideChosen);
	MoveController(Session, 0, -1);
	TestTrue(TEXT("back on Chung"), Session.bSideChosen && Session.PlayerSide == EOpenStanceSide::Chung);

	// Two players pick their own fighters at once, each locking in; Ready comes when both have.
	TestTrue(TEXT("either A starts the picks"), Advance(Session, 1));
	TestTrue(TEXT("P1 changes Chung"), Editing(Session, 0) == TOptional<EOpenStanceSide>(EOpenStanceSide::Chung));
	TestTrue(TEXT("P2 changes Hong"), Editing(Session, 1) == TOptional<EOpenStanceSide>(EOpenStanceSide::Hong));
	Advance(Session, 1);
	TestTrue(TEXT("P2 locked in"), IsSideReady(Session, EOpenStanceSide::Hong));
	TestFalse(TEXT("so P2 no longer changes Hong"), Editing(Session, 1).IsSet());
	TestFalse(TEXT("and the roster cannot switch under them"), SetCategory(Session, EOpenStanceSex::Female));
	TestEqual(TEXT("still picking"), Session.VersusStage, EOpenStanceVersusStage::PickYours);
	TestEqual(TEXT("P2's B unlocks"), Retreat(Session, 1), EBackResult::Stepped);
	TestFalse(TEXT("P2 is picking again"), Session.bPlayerTwoReady);
	TestEqual(TEXT("without leaving the picks"), Session.VersusStage, EOpenStanceVersusStage::PickYours);
	Advance(Session, 1);
	Advance(Session, 0);
	TestEqual(TEXT("both locked in: Ready"), Session.VersusStage, EOpenStanceVersusStage::Ready);
	TestEqual(TEXT("P2's B on Ready"), Retreat(Session, 1), EBackResult::Stepped);
	TestTrue(TEXT("unlocks only P2"), Session.bPlayerOneReady && !Session.bPlayerTwoReady);
	TestEqual(TEXT("back to the picks"), Session.VersusStage, EOpenStanceVersusStage::PickYours);

	// Unplugging the second pad hands its side to the AI and goes back to Select Sides.
	SetPlayerHere(Session, 1, false);
	TestFalse(TEXT("P2 gone"), Session.bPlayerTwoHere || Session.bPlayerTwoSideChosen);
	TestFalse(TEXT("1P vs AI again"), IsTwoPlayer(Session));
	TestEqual(TEXT("sides again"), Session.VersusStage, EOpenStanceVersusStage::Sides);
	TestTrue(TEXT("P1 keeps their side"), Session.bSideChosen);

	// Up and down never give both sides the same fighter, and stay in the roster shown.
	const TArray<int32> Men = OpenStanceMenuContent::GetRosterIndices(EOpenStanceSex::Male);
	if (TestTrue(TEXT("the men's roster has fighters to step through"), Men.Num() >= 3))
	{
		Session.ChungFighter = Men[0];
		Session.HongFighter = Men[1];
		StepFighter(Session, EOpenStanceSide::Chung, 1);
		TestEqual(TEXT("down skips the fighter Hong has"), Session.ChungFighter, Men[2]);
		for (int32 Step = 0; Step < Men.Num() * 2; ++Step)
		{
			StepFighter(Session, EOpenStanceSide::Chung, -1);
			TestNotEqual(TEXT("never the same fighter"), Session.ChungFighter, Session.HongFighter);
			TestTrue(TEXT("always from the men's roster"), Men.Contains(Session.ChungFighter));
		}
		for (int32 Draw = 0; Draw < 20; ++Draw)
		{
			RandomFighter(Session, EOpenStanceSide::Hong);
			TestNotEqual(TEXT("a random pick is never the other side's fighter"), Session.HongFighter, Session.ChungFighter);
		}
	}

	// Switching roster (while picking, nobody locked in) moves both sides to it.
	Advance(Session, 0);
	TestTrue(TEXT("roster switch while picking"), SetCategory(Session, EOpenStanceSex::Female));
	const TArray<int32> Women = OpenStanceMenuContent::GetRosterIndices(EOpenStanceSex::Female);
	TestTrue(TEXT("both sides from the women's roster"), Women.Contains(Session.ChungFighter) && Women.Contains(Session.HongFighter));

	// Sparring has room for two pads; a third is ignored. Tournament has room for one.
	FOpenStanceMenuSession Spar;
	SetPlayerHere(Spar, 2, true);
	TestFalse(TEXT("no third pad in Sparring"), IsPlayerHere(Spar, 2));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceVersusOfficialTest, "OpenStance.Menu.VersusOfficials", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceVersusOfficialTest::RunTest(const FString& Parameters)
{
	using namespace OpenStanceVersus;

	// Referee and Spectator settings are Match Settings pages too, without the old Match (Two Local Players) row.
	for (const EOpenStanceMenuScreen Screen : { EOpenStanceMenuScreen::RefereeSetup, EOpenStanceMenuScreen::SpectatorSetup })
	{
		const OpenStanceMenuContent::FSetupDefinition* Setup = OpenStanceMenuContent::FindSetup(Screen);
		if (TestNotNull(TEXT("the settings page exists"), Setup))
		{
			TestEqual(TEXT("Done goes back"), Setup->Next, EOpenStanceMenuScreen::None);
			TestFalse(TEXT("no Match row"), Setup->Rows.ContainsByPredicate([](const OpenStanceMenuContent::FChoiceRow& Row) { return Row.Id == FName(TEXT("Match")); }));
		}
	}

	// Referee Mode with player 1 alone: in the middle, P1 is the referee and both fighters stand.
	FOpenStanceMenuSession Session;
	Session.Mode = EOpenStanceMatchMode::Referee;
	TestEqual(TEXT("three pads"), GetPadLimit(Session), 3);
	TestEqual(TEXT("P1 in the middle referees"), GetOfficial(Session), 0);
	TestTrue(TEXT("Select Sides can finish with nobody fighting"), CanLeaveSides(Session));
	FPadAssignment Pads = GetPadAssignment(Session);
	TestEqual(TEXT("official on controller 0"), Pads.Official, 0);
	TestEqual(TEXT("Chung stands"), Pads.Chung, static_cast<int32>(INDEX_NONE));
	TestFalse(TEXT("no AI in Referee Mode"), HasAIOpponent(Session));

	// Three pads: P2 and P3 join; with three in the middle there is no single official, so Select Sides waits.
	SetPlayerHere(Session, 1, true);
	SetPlayerHere(Session, 2, true);
	TestEqual(TEXT("several in the middle: no official"), GetOfficial(Session), static_cast<int32>(INDEX_NONE));
	TestFalse(TEXT("and A does nothing"), Advance(Session, 0));

	// P1 takes Chung and P3 takes Hong, so P2, left in the middle, is the referee (the official need not be player 1).
	MoveController(Session, 0, -1);
	MoveController(Session, 2, 1);
	TestEqual(TEXT("P2 referees"), GetOfficial(Session), 1);
	MoveController(Session, 1, 1);
	TestFalse(TEXT("P2 cannot take Hong from P3"), GetHeldSide(Session, 1).IsSet());
	Pads = GetPadAssignment(Session);
	TestEqual(TEXT("official on controller 1"), Pads.Official, 1);
	TestEqual(TEXT("Chung on controller 0"), Pads.Chung, 0);
	TestEqual(TEXT("Hong on controller 2"), Pads.Hong, 2);

	// Only the official picks the fighters (Chung, then Hong) and works the Ready menu.
	TestTrue(TEXT("a fighter's A can finish Select Sides"), Advance(Session, 2));
	TestFalse(TEXT("but a fighter does not pick"), GetEditingSide(Session, 0).IsSet());
	TestTrue(TEXT("the official picks Chung"), GetEditingSide(Session, 1) == TOptional<EOpenStanceSide>(EOpenStanceSide::Chung));
	TestFalse(TEXT("a fighter's A does not lock in"), Advance(Session, 0));
	Advance(Session, 1);
	TestTrue(TEXT("then Hong"), GetEditingSide(Session, 1) == TOptional<EOpenStanceSide>(EOpenStanceSide::Hong));
	TestTrue(TEXT("Chung shows READY"), IsSideReady(Session, EOpenStanceSide::Chung));
	Advance(Session, 1);
	TestEqual(TEXT("then Ready"), Session.VersusStage, EOpenStanceVersusStage::Ready);
	TestTrue(TEXT("the official works the menu"), IsMenuPlayer(Session, 1));
	TestFalse(TEXT("player 1, a fighter here, does not"), IsMenuPlayer(Session, 0));
	TestEqual(TEXT("a fighter's B is ignored"), Retreat(Session, 2), EBackResult::Ignored);

	// Unplugging the referee's pad leaves no official: back to Select Sides.
	SetPlayerHere(Session, 1, false);
	TestEqual(TEXT("back to Select Sides"), Session.VersusStage, EOpenStanceVersusStage::Sides);
	TestEqual(TEXT("no official"), GetOfficial(Session), static_cast<int32>(INDEX_NONE));

	// Spectator Mode works the same way.
	Session.Mode = EOpenStanceMatchMode::Spectator;
	MoveController(Session, 0, 1);
	TestEqual(TEXT("P1 back in the middle watches"), GetOfficial(Session), 0);
	return true;
}

#endif
