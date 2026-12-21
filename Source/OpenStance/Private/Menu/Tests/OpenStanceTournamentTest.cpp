#include "Combat/OpenStanceAIBout.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "HAL/PlatformTime.h"
#include "Menu/OpenStanceMatchModel.h"
#include "Menu/OpenStanceMenuContent.h"
#include "Menu/OpenStanceMenuSubsystem.h"
#include "Menu/OpenStanceTournament.h"
#include "Menu/Screens/OpenStanceVersusScreen.h"
#include "Misc/AutomationTest.h"
#include "Save/OpenStanceSaveData.h"
#include "Save/OpenStanceSaveSubsystem.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace OpenStanceTournamentTest
{
	/** Saves behind the test's own prefix, removed before and after; the player's saves and open slot are left alone. */
	struct FTournamentSaves
	{
		FString OldPrefix;
		int32 OldActive;

		FTournamentSaves() : OldPrefix(FOpenStanceSaveStore::GetSlotPrefix()), OldActive(FOpenStanceSaveStore::GetActiveCareerSlot())
		{
			FOpenStanceSaveStore::SetSlotPrefix(TEXT("Test_Tournament_"));
			Clear();
		}

		~FTournamentSaves()
		{
			Clear();
			FOpenStanceSaveStore::SetSlotPrefix(OldPrefix);
			FOpenStanceSaveStore::SetActiveCareerSlot(OldActive);
		}

		static void Clear()
		{
			FOpenStanceSaveStore::Delete(FOpenStanceSaveStore::ProfileSlot());
			for (int32 Index = 0; Index < FOpenStanceSaveStore::CareerSlots; ++Index)
			{
				FOpenStanceSaveStore::Delete(FOpenStanceSaveStore::CareerSlot(Index));
			}
		}
	};

	FOpenStanceTournamentEntrant MakePlayer(int32 Pad, int32 Fighter)
	{
		FOpenStanceTournamentEntrant Player;
		Player.Pad = Pad;
		Player.Fighter = Fighter;
		return Player;
	}

	FOpenStanceBoutResult Win(bool bTop)
	{
		FOpenStanceBoutResult Result;
		Result.bTopWon = bTop;
		Result.TopRounds = bTop ? 2 : 1;
		Result.BottomRounds = bTop ? 1 : 2;
		Result.TopPoints = bTop ? 14 : 9;
		Result.BottomPoints = bTop ? 9 : 14;
		return Result;
	}

	FOpenStanceBoutResult TopWins(const FOpenStanceTournamentState&, int32)
	{
		return Win(true);
	}

	/** The first-round slot (0 to Size - 1) an entrant was drawn into. */
	int32 SlotOf(const FOpenStanceTournamentState& State, int32 Entrant)
	{
		for (int32 Bout = 0; Bout < State.Size / 2; ++Bout)
		{
			if (State.Bouts[Bout].Top == Entrant)
			{
				return Bout * 2;
			}
			if (State.Bouts[Bout].Bottom == Entrant)
			{
				return Bout * 2 + 1;
			}
		}
		return INDEX_NONE;
	}

	bool IsTopPlayer(const FOpenStanceTournamentState& State, int32 Bout)
	{
		return State.Entrants[State.Bouts[Bout].Top].IsPlayer();
	}

	TMap<FName, FString> MakeChoices()
	{
		return { { TEXT("Ruleset"), TEXT("World Taekwondo") }, { TEXT("Difficulty"), TEXT("Normal") }, { TEXT("Arena"), TEXT("Hanbit Dojang") } };
	}

	/** The menu's match model finishes a bout: Winner takes two rounds to one. */
	void FinishBout(UOpenStanceMatchModel* Model, EOpenStanceSide Winner)
	{
		const EOpenStanceSide Loser = Winner == EOpenStanceSide::Chung ? EOpenStanceSide::Hong : EOpenStanceSide::Chung;
		Model->AddPoints(Winner, 2, TEXT("Roundhouse Kick"), false);
		Model->AddPoints(Winner, 3, TEXT("Back Kick"), false);
		Model->AddPoints(Loser, 2, TEXT("Roundhouse Kick"), false);
		Model->SetRoundResult(1, Winner, TEXT("Points"));
		Model->SetRoundResult(2, Loser, TEXT("Points"));
		Model->SetRoundResult(3, Winner, TEXT("Points"));
		Model->SetMatchResult(Winner, TEXT("Points"));
	}
}

/**
 * A Tournament bracket (issue #25, GDD 3.1): single elimination of 8, 16 or 32, drawn with the local players as far apart
 * as the bracket goes and AI fighters in every other slot, each premade fighter once while the roster lasts (a 32 bracket
 * repeats two, never in the same half or a player's). AI pairings play out round by round up to the players' own; winners
 * go on to the right pairing; a bracket with no player left plays out to its champion. A broken saved bracket is dropped.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceTournamentBracketTest, "OpenStance.Tournament.Bracket", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceTournamentBracketTest::RunTest(const FString& Parameters)
{
	using namespace OpenStanceTournament;
	using namespace OpenStanceTournamentTest;

	TestEqual(TEXT("8 fighters: three rounds"), GetRoundCount(8), 3);
	TestEqual(TEXT("16 fighters: four"), GetRoundCount(16), 4);
	TestEqual(TEXT("32 fighters: five"), GetRoundCount(32), 5);
	TestEqual(TEXT("no 12-fighter bracket"), GetRoundCount(12), 0);
	TestEqual(TEXT("16: the quarter-finals start at bout 8"), GetFirstBout(16, 1), 8);
	TestEqual(TEXT("16: the final is bout 14"), GetFirstBout(16, 3), 14);
	TestEqual(TEXT("16: one final"), GetBoutsInRound(16, 3), 1);
	TestEqual(TEXT("bout 14 is the final's"), GetRoundOfBout(16, 14), 3);
	TestEqual(TEXT("there is no bout 15"), GetRoundOfBout(16, 15), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("round of 32"), GetRoundName(32, 0), FString(TEXT("Round of 32")));
	TestEqual(TEXT("round of 16"), GetRoundName(16, 0), FString(TEXT("Round of 16")));
	TestEqual(TEXT("quarter-finals"), GetRoundName(8, 0), FString(TEXT("Quarter-finals")));
	TestEqual(TEXT("semi-finals"), GetRoundName(32, 3), FString(TEXT("Semi-finals")));
	TestEqual(TEXT("final"), GetRoundName(32, 4), FString(TEXT("Final")));

	const int32 RosterCount = OpenStanceMenuContent::GetRoster().Num();
	const TMap<FName, FString> Choices = MakeChoices();
	for (const int32 Size : { 8, 16, 32 })
	{
		for (int32 Players = 1; Players <= MaxPlayers; ++Players)
		{
			for (int32 Seed = 1; Seed <= 3; ++Seed)
			{
				const FString Case = FString::Printf(TEXT("%d fighters, %d players, seed %d"), Size, Players, Seed);
				TArray<FOpenStanceTournamentEntrant> Entrants = { MakePlayer(0, 3) };
				if (Players == 2)
				{
					Entrants.Add(MakePlayer(1, 17));
				}
				const FOpenStanceTournamentState State = Create(Size, Entrants, Choices, Seed);
				if (!TestTrue(FString::Printf(TEXT("%s: drawn"), *Case), State.IsActive()))
				{
					continue;
				}
				TestEqual(FString::Printf(TEXT("%s: every slot filled"), *Case), State.Entrants.Num(), Size);
				TestEqual(FString::Printf(TEXT("%s: a bout for each loser"), *Case), State.Bouts.Num(), Size - 1);
				TestEqual(FString::Printf(TEXT("%s: the setup kept"), *Case), State.Choices.FindRef(TEXT("Ruleset")), FString(TEXT("World Taekwondo")));
				FOpenStanceTournamentState Checked = State;
				TestTrue(FString::Printf(TEXT("%s: holds together"), *Case), Sanitize(Checked, RosterCount));

				TSet<int32> Seen;
				for (int32 Bout = 0; Bout < Size / 2; ++Bout)
				{
					Seen.Add(State.Bouts[Bout].Top);
					Seen.Add(State.Bouts[Bout].Bottom);
				}
				TestEqual(FString::Printf(TEXT("%s: every entrant fights once in the first round"), *Case), Seen.Num(), Size);
				int32 PlayerCount = 0;
				for (const FOpenStanceTournamentEntrant& Entrant : State.Entrants)
				{
					PlayerCount += Entrant.IsPlayer() ? 1 : 0;
				}
				TestEqual(FString::Printf(TEXT("%s: the players entered"), *Case), PlayerCount, Players);
				TestTrue(FString::Printf(TEXT("%s: player 1 with their fighter"), *Case), State.Entrants[0].Pad == 0 && State.Entrants[0].Fighter == 3);

				// Each premade fighter once while the roster lasts; a 32 bracket's two repeats sit in opposite halves.
				TMap<int32, TArray<int32>> SlotsOfFighter;
				for (int32 Entrant = 0; Entrant < State.Entrants.Num(); ++Entrant)
				{
					SlotsOfFighter.FindOrAdd(State.Entrants[Entrant].Fighter).Add(SlotOf(State, Entrant));
				}
				int32 Repeats = 0;
				bool bRepeatsApart = true;
				for (const TPair<int32, TArray<int32>>& Fighter : SlotsOfFighter)
				{
					if (Fighter.Value.Num() > 1)
					{
						++Repeats;
						bRepeatsApart &= Fighter.Value.Num() == 2 && (Fighter.Value[0] < Size / 2) != (Fighter.Value[1] < Size / 2);
					}
				}
				TestEqual(FString::Printf(TEXT("%s: repeats only past the roster"), *Case), Repeats, FMath::Max(0, Size - RosterCount));
				TestTrue(FString::Printf(TEXT("%s: a repeat is in the other half"), *Case), bRepeatsApart);
				TestEqual(FString::Printf(TEXT("%s: player 1's fighter is theirs alone"), *Case), SlotsOfFighter.FindRef(3).Num(), 1);
				if (Players == 2)
				{
					TestEqual(FString::Printf(TEXT("%s: player 2's fighter is theirs alone"), *Case), SlotsOfFighter.FindRef(17).Num(), 1);
					TestTrue(FString::Printf(TEXT("%s: the players can only meet in the final"), *Case), (SlotOf(State, 0) < Size / 2) != (SlotOf(State, 1) < Size / 2));
				}
				TestEqual(FString::Printf(TEXT("%s: the first round is on"), *Case), GetCurrentRound(State), 0);
				const int32 Next = GetNextPlayerBout(State);
				TestTrue(FString::Printf(TEXT("%s: a player's first pairing"), *Case), Next != INDEX_NONE && GetRoundOfBout(Size, Next) == 0 && IsPlayerBout(State, Next));

				const FOpenStanceTournamentState Again = Create(Size, Entrants, Choices, Seed);
				bool bSame = Again.Entrants.Num() == State.Entrants.Num();
				for (int32 Entrant = 0; bSame && Entrant < State.Entrants.Num(); ++Entrant)
				{
					bSame = Again.Entrants[Entrant].Fighter == State.Entrants[Entrant].Fighter && SlotOf(Again, Entrant) == SlotOf(State, Entrant);
				}
				TestTrue(FString::Printf(TEXT("%s: the same seed draws the same bracket"), *Case), bSame);
			}
		}
	}

	// One player who wins every match: the AI pairings stop at the player's each round, and the player takes the title.
	{
		FOpenStanceTournamentState State = Create(16, { MakePlayer(0, 5) }, Choices, 9);
		TestFalse(TEXT("the final waits for its fighters"), RecordResult(State, 14, Win(true)));
		TestFalse(TEXT("no such bout"), RecordResult(State, 15, Win(true)));
		for (int32 Round = 0; Round < GetRoundCount(16); ++Round)
		{
			TestEqual(FString::Printf(TEXT("round %d: its AI pairings"), Round + 1), ResolveAIBouts(State, TopWins), GetBoutsInRound(16, Round) - 1);
			TestEqual(FString::Printf(TEXT("round %d is on"), Round + 1), GetCurrentRound(State), Round);
			const int32 Bout = GetNextPlayerBout(State);
			TestEqual(FString::Printf(TEXT("round %d: the player's pairing"), Round + 1), GetRoundOfBout(16, Bout), Round);
			if (Bout == INDEX_NONE)
			{
				break;
			}
			TestTrue(FString::Printf(TEXT("round %d: recorded"), Round + 1), RecordResult(State, Bout, Win(IsTopPlayer(State, Bout))));
			TestFalse(TEXT("a decided bout stays decided"), RecordResult(State, Bout, Win(!IsTopPlayer(State, Bout))));
			FOpenStanceTournamentState Checked = State;
			TestTrue(FString::Printf(TEXT("round %d: winners went on to the right pairings"), Round + 1), Sanitize(Checked, RosterCount));
		}
		TestTrue(TEXT("over"), IsFinished(State));
		TestEqual(TEXT("the player is champion"), GetChampion(State), 0);
		TestTrue(TEXT("and still in"), HasPlayerLeft(State));
		TestEqual(TEXT("nothing left to fight"), GetNextPlayerBout(State), static_cast<int32>(INDEX_NONE));
		TestEqual(TEXT("or to play out"), ResolveAIBouts(State, TopWins), 0);
		TestEqual(TEXT("the final's score is kept"), State.Bouts.Last().TopRounds + State.Bouts.Last().BottomRounds, 3);
	}

	// Two players knocked out in the first round: the rest of a 32 bracket plays out to an AI champion.
	{
		FOpenStanceTournamentState State = Create(32, { MakePlayer(0, 2), MakePlayer(1, 20) }, Choices, 4);
		TestEqual(TEXT("the other 14 first-round pairings"), ResolveAIBouts(State, TopWins), 14);
		for (int32 Bout = GetNextPlayerBout(State); Bout != INDEX_NONE; Bout = GetNextPlayerBout(State))
		{
			RecordResult(State, Bout, Win(!IsTopPlayer(State, Bout)));
		}
		TestFalse(TEXT("no player left"), HasPlayerLeft(State));
		TestEqual(TEXT("every other pairing plays out"), ResolveAIBouts(State, TopWins), 15);
		TestTrue(TEXT("to the final"), IsFinished(State));
		TestFalse(TEXT("an AI champion"), State.Entrants[GetChampion(State)].IsPlayer());
	}

	// Two players who both win: they meet in the final, a two-player pairing.
	{
		FOpenStanceTournamentState State = Create(8, { MakePlayer(0, 1), MakePlayer(1, 16) }, Choices, 11);
		int32 Final = INDEX_NONE;
		for (int32 Guard = 0; Guard < 8; ++Guard)
		{
			ResolveAIBouts(State, TopWins);
			const int32 Bout = GetNextPlayerBout(State);
			if (Bout == INDEX_NONE)
			{
				break;
			}
			if (IsTwoPlayerBout(State, Bout))
			{
				Final = Bout;
			}
			RecordResult(State, Bout, Win(IsTopPlayer(State, Bout)));
		}
		TestEqual(TEXT("the two players met in the final"), Final, 6);
		TestTrue(TEXT("a player is champion"), IsFinished(State) && State.Entrants[GetChampion(State)].IsPlayer());
	}

	// Brackets that cannot be drawn.
	TestFalse(TEXT("no 12-fighter bracket"), Create(12, { MakePlayer(0, 1) }, Choices, 1).IsActive());
	TestFalse(TEXT("someone must enter"), Create(8, {}, Choices, 1).IsActive());
	TestFalse(TEXT("two players at most"), Create(8, { MakePlayer(0, 1), MakePlayer(1, 2), MakePlayer(2, 3) }, Choices, 1).IsActive());
	TestFalse(TEXT("one player to a controller"), Create(8, { MakePlayer(0, 1), MakePlayer(0, 2) }, Choices, 1).IsActive());
	TestFalse(TEXT("a fighter from the roster"), Create(8, { MakePlayer(0, RosterCount) }, Choices, 1).IsActive());

	// A saved bracket that does not hold together is dropped; none at all is fine.
	{
		FOpenStanceTournamentState None;
		TestTrue(TEXT("no tournament is fine"), Sanitize(None, RosterCount) && !None.IsActive());
		const FOpenStanceTournamentState Good = Create(8, { MakePlayer(0, 1) }, Choices, 5);
		FOpenStanceTournamentState Broken = Good;
		Broken.Size = 12;
		TestFalse(TEXT("a bad size"), Sanitize(Broken, RosterCount));
		TestFalse(TEXT("is dropped"), Broken.IsActive());
		Broken = Good;
		Broken.Entrants[3].Fighter = RosterCount;
		TestFalse(TEXT("a fighter off the roster"), Sanitize(Broken, RosterCount));
		Broken = Good;
		Broken.Entrants[5].Pad = 4;
		Broken.Entrants[6].Pad = 5;
		TestFalse(TEXT("three players"), Sanitize(Broken, RosterCount));
		Broken = Good;
		ResolveAIBouts(Broken, TopWins);
		RecordResult(Broken, GetNextPlayerBout(Broken), Win(true));
		Broken.Bouts[4].Top = Broken.Bouts[0].Winner == Broken.Bouts[0].Top ? Broken.Bouts[0].Bottom : Broken.Bouts[0].Top;
		TestFalse(TEXT("a loser who went through"), Sanitize(Broken, RosterCount));
	}
	return true;
}

/**
 * A pairing of two AI fighters plays out on the match simulation with nothing drawn (GDD 3.1): the same seed plays the
 * same match, the match reaches its result with the winner ahead on rounds, and it is quick enough to play a bracket's
 * AI pairings between two matches.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceTournamentAIBoutTest, "OpenStance.Tournament.AIBout", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceTournamentAIBoutTest::RunTest(const FString& Parameters)
{
	using namespace OpenStanceTournamentTest;
	const TArray<FOpenStanceFighterProfile>& Roster = OpenStanceMenuContent::GetRoster();
	if (!TestTrue(TEXT("a roster"), Roster.Num() >= 16))
	{
		return false;
	}
	const TMap<FName, FString> Choices = MakeChoices();
	OpenStanceAIBout::GetMoveTable();

	const FOpenStanceAIBoutResult First = OpenStanceAIBout::Play(Roster[0], Roster[1], Choices, 42);
	const FOpenStanceAIBoutResult Again = OpenStanceAIBout::Play(Roster[0], Roster[1], Choices, 42);
	TestTrue(TEXT("the match reaches its result"), First.bFinished);
	TestTrue(TEXT("the same seed plays the same match"), First.Winner == Again.Winner && First.Points[0] == Again.Points[0] && First.Points[1] == Again.Points[1]
		&& First.RoundWins[0] == Again.RoundWins[0] && First.RoundWins[1] == Again.RoundWins[1]);
	const int32 Winner = static_cast<int32>(First.Winner);
	// A knockout can end it before a round is won, so the winner is ahead or level on rounds.
	TestTrue(TEXT("the winner is not behind on rounds"), First.RoundWins[Winner] >= First.RoundWins[1 - Winner]);
	TestTrue(TEXT("points were scored"), First.Points[0] + First.Points[1] > 0);

	// A bracket's worth of pairings: each finishes, and they do not all end alike.
	TSet<FString> Outcomes;
	double Slowest = 0.0;
	double Total = 0.0;
	constexpr int32 Bouts = 12;
	for (int32 Bout = 0; Bout < Bouts; ++Bout)
	{
		const double Start = FPlatformTime::Seconds();
		const FOpenStanceAIBoutResult Played = OpenStanceAIBout::Play(Roster[(Bout * 2) % Roster.Num()], Roster[(Bout * 2 + 1) % Roster.Num()], Choices, 1000 + Bout);
		const double Seconds = FPlatformTime::Seconds() - Start;
		Slowest = FMath::Max(Slowest, Seconds);
		Total += Seconds;
		TestTrue(FString::Printf(TEXT("pairing %d finishes"), Bout), Played.bFinished);
		Outcomes.Add(FString::Printf(TEXT("%d %d-%d %d-%d"), static_cast<int32>(Played.Winner), Played.RoundWins[0], Played.RoundWins[1], Played.Points[0], Played.Points[1]));
	}
	TestTrue(TEXT("pairings end differently"), Outcomes.Num() > 1);
	AddInfo(FString::Printf(TEXT("AI pairings: %.1f ms each on average, %.1f ms the slowest, %.1f simulated seconds in the first"), Total / Bouts * 1000.0,
		Slowest * 1000.0, First.SimulatedSeconds));
	// The bracket plays a round's pairings in parallel (UOpenStanceMenuSubsystem), so one pairing is about the wait.
	TestTrue(TEXT("quick enough to play between matches"), Slowest < 2.0);

	// The casual ruleset plays out too.
	TMap<FName, FString> Casual = Choices;
	Casual.Add(TEXT("Ruleset"), TEXT("Casual (No Gam-jeom)"));
	TestTrue(TEXT("a casual pairing finishes"), OpenStanceAIBout::Play(Roster[4], Roster[5], Casual, 7).bFinished);
	return true;
}

/**
 * A Tournament through the menu (issue #25): Start Tournament on the Versus screen draws the bracket from player 1's pick
 * and the Match Settings, saves it in the profile and plays the first round's AI pairings; the next pairing starts with
 * the bracket's setup; the result goes on the bracket and is saved; the next round's AI pairings play out when the bracket
 * opens. Quitting a match leaves the pairing on the bracket. The tournament survives a relaunch, the main menu offers to
 * resume it, a loss plays the bracket out to its champion, and leaving it clears it.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceTournamentFlowTest, "OpenStance.Tournament.Flow", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceTournamentFlowTest::RunTest(const FString& Parameters)
{
	using namespace OpenStanceTournamentTest;
	const FTournamentSaves Guard;
	// No player controller here: the menu cannot put screens up, and says so.
	AddExpectedMessage(TEXT("Cannot show menu screen"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);

	UOpenStanceSaveSubsystem* Saves = NewObject<UOpenStanceSaveSubsystem>(NewObject<UGameInstance>());
	Saves->LoadAll();
	TStrongObjectPtr<ULocalPlayer> LocalPlayer(NewObject<ULocalPlayer>(GEngine, GEngine->LocalPlayerClass));
	TStrongObjectPtr<UOpenStanceMenuSubsystem> MenuOwner(NewObject<UOpenStanceMenuSubsystem>(LocalPlayer.Get()));
	UOpenStanceMenuSubsystem* Menu = MenuOwner.Get();
	Menu->SetSavesForCapture(Saves);
	TestNull(TEXT("no tournament yet"), Menu->GetTournament());

	// Player 1 alone on Chung with the fifth fighter, a 16 bracket.
	Menu->OpenVersus(EOpenStanceMatchMode::Tournament);
	FOpenStanceMenuSession& Session = Menu->GetSession();
	OpenStanceVersus::MoveController(Session, 0, -1);
	Session.ChungFighter = 4;
	Menu->SetChoiceIndex(EOpenStanceMenuScreen::Tournament, TEXT("BracketSize"), 1);
	if (!TestTrue(TEXT("the tournament starts"), Menu->StartTournament(2024)))
	{
		return false;
	}
	const FOpenStanceTournamentState* State = Menu->GetTournament();
	if (!TestNotNull(TEXT("a tournament under way"), State))
	{
		return false;
	}
	TestEqual(TEXT("16 fighters"), State->Size, 16);
	TestTrue(TEXT("player 1 entered with their pick"), State->Entrants[0].Pad == 0 && State->Entrants[0].Fighter == 4);
	TestFalse(TEXT("nobody else is a player"), State->Entrants[1].IsPlayer());
	TestEqual(TEXT("the setup is kept"), State->Choices.FindRef(TEXT("BracketSize")), FString(TEXT("16")));
	TestTrue(TEXT("with the ruleset, AI level and arena"), State->Choices.Contains(TEXT("Ruleset")) && State->Choices.Contains(TEXT("Difficulty"))
		&& State->Choices.Contains(TEXT("Arena")));
	TestEqual(TEXT("the first round's other pairings played out"), Menu->GetLastAIBoutCount(), 7);
	AddInfo(FString::Printf(TEXT("Seven AI pairings took %.0f ms"), Menu->GetLastAIBoutSeconds() * 1000.0));
	{
		UOpenStanceProfileSave* Saved = nullptr;
		FOpenStanceSaveStore::Load(FOpenStanceSaveStore::ProfileSlot(), Saved);
		TestTrue(TEXT("and the bracket is saved"), Saved && Saved->Tournament.Size == 16 && Saved->Tournament.Bouts.Num() == 15);
	}

	// The player's first pairing: their fighter on their side, the bracket's setup, match trophies count.
	const int32 FirstBout = OpenStanceTournament::GetNextPlayerBout(*State);
	TestTrue(TEXT("the next match starts"), Menu->StartNextTournamentMatch());
	TestEqual(TEXT("it is the player's pairing"), Session.TournamentBout, FirstBout);
	const bool bPlayerOnTop = State->Entrants[State->Bouts[FirstBout].Top].IsPlayer();
	TestEqual(TEXT("the player plays their side"), Session.PlayerSide, bPlayerOnTop ? EOpenStanceSide::Chung : EOpenStanceSide::Hong);
	TestEqual(TEXT("with their fighter"), bPlayerOnTop ? Session.ChungFighter : Session.HongFighter, 4);
	FOpenStanceMatchSetup Setup = Menu->BuildMatchSetup();
	TestTrue(TEXT("the bracket's setup"), Setup.Choices.OrderIndependentCompareEqual(State->Choices));
	TestFalse(TEXT("one player"), Setup.bTwoPlayers);
	TestEqual(TEXT("on controller 1"), Setup.PlayerPad, 0);
	TestTrue(TEXT("match trophies count it"), Setup.bCountsForMatchTrophies && !Setup.bCountsForNewChallenger);

	// Quitting leaves the pairing on the bracket.
	const FOpenStanceDialogRequest Quit = Menu->MakeQuitMatchRequest();
	TestTrue(TEXT("quit to the bracket"), !Quit.Buttons.IsEmpty() && Quit.Buttons[0].Label == TEXT("Quit to Bracket"));
	Menu->ResumeTournament();
	TestEqual(TEXT("the pairing is still to fight"), OpenStanceTournament::GetNextPlayerBout(*State), FirstBout);

	// The player wins: the result is on the bracket and saved; the quarter-finals' AI pairings play when it opens.
	Menu->StartNextTournamentMatch();
	FinishBout(Menu->GetMatchModel(), Session.PlayerSide);
	TestEqual(TEXT("the player went through"), State->Bouts[FirstBout].Winner, 0);
	TestEqual(TEXT("two rounds to one"), (bPlayerOnTop ? State->Bouts[FirstBout].TopRounds : State->Bouts[FirstBout].BottomRounds), 2);
	TestEqual(TEXT("with their points"), (bPlayerOnTop ? State->Bouts[FirstBout].TopPoints : State->Bouts[FirstBout].BottomPoints), 5);
	{
		UOpenStanceProfileSave* Saved = nullptr;
		FOpenStanceSaveStore::Load(FOpenStanceSaveStore::ProfileSlot(), Saved);
		TestTrue(TEXT("saved at once"), Saved && Saved->Tournament.Bouts[FirstBout].Winner == 0);
	}
	Menu->ResumeTournament();
	TestEqual(TEXT("the other quarter-finals played out"), Menu->GetLastAIBoutCount(), 3);
	const int32 Quarter = OpenStanceTournament::GetNextPlayerBout(*State);
	TestEqual(TEXT("the player's quarter-final is next"), OpenStanceTournament::GetRoundOfBout(16, Quarter), 1);

	// A relaunch: new saves find the tournament where it was, and the Tournament tile offers to resume it.
	{
		UOpenStanceSaveSubsystem* Relaunched = NewObject<UOpenStanceSaveSubsystem>(NewObject<UGameInstance>());
		Relaunched->LoadAll();
		const FOpenStanceTournamentState& Kept = Relaunched->GetProfile()->Tournament;
		TestTrue(TEXT("the tournament survives a relaunch"), Kept.IsActive() && OpenStanceTournament::GetNextPlayerBout(Kept) == Quarter);
		TStrongObjectPtr<UOpenStanceMenuSubsystem> NextMenu(NewObject<UOpenStanceMenuSubsystem>(LocalPlayer.Get()));
		NextMenu->SetSavesForCapture(Relaunched);
		const FOpenStanceDialogRequest Offer = NextMenu->MakeTournamentRequest();
		TestEqual(TEXT("the main menu offers it"), Offer.Title, FString(TEXT("Resume Tournament?")));
		TestTrue(TEXT("resume or start over"), Offer.Buttons.Num() == 3 && Offer.Buttons[0].Label == TEXT("Resume") && Offer.Buttons[1].Label == TEXT("New Tournament"));
	}

	// The player loses the quarter-final: the rest plays out to the final.
	Menu->StartNextTournamentMatch();
	FinishBout(Menu->GetMatchModel(), Session.PlayerSide == EOpenStanceSide::Chung ? EOpenStanceSide::Hong : EOpenStanceSide::Chung);
	TestFalse(TEXT("the player is out"), OpenStanceTournament::HasPlayerLeft(*State));
	Menu->ResumeTournament();
	TestEqual(TEXT("the semi-finals and final played out"), Menu->GetLastAIBoutCount(), 3);
	TestTrue(TEXT("a champion"), OpenStanceTournament::IsFinished(*State));
	TestTrue(TEXT("the main menu names them"), Menu->MakeTournamentRequest().Message.Contains(TEXT("won the 16-fighter bracket")));

	// Leaving it clears it, in the save too.
	Menu->AbandonTournament();
	TestNull(TEXT("no tournament"), Menu->GetTournament());
	{
		UOpenStanceProfileSave* Saved = nullptr;
		FOpenStanceSaveStore::Load(FOpenStanceSaveStore::ProfileSlot(), Saved);
		TestTrue(TEXT("none saved"), Saved && !Saved->Tournament.IsActive());
	}
	return true;
}

/**
 * Two local players in one bracket (issue #25, GDD 5.7): they enter from either side of the Versus screen, each fights
 * their own pairings against the AI on their own controller, and when they meet the match is two-player: it counts only
 * for Here Comes a New Challenger, not for match trophies. Sparring counts the same way; officiating counts for neither.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceTournamentTwoPlayersTest, "OpenStance.Tournament.TwoPlayers", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceTournamentTwoPlayersTest::RunTest(const FString& Parameters)
{
	using namespace OpenStanceTournamentTest;
	using namespace OpenStanceVersus;
	const FTournamentSaves Guard;
	AddExpectedMessage(TEXT("Cannot show menu screen"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);

	// The Versus screen: room for two; alone you pick only your fighter, the other side is the AI field.
	FOpenStanceMenuSession Versus;
	Versus.Mode = EOpenStanceMatchMode::Tournament;
	TestEqual(TEXT("two pads in a tournament"), GetPadLimit(Versus), 2);
	MoveController(Versus, 0, -1);
	TestTrue(TEXT("the other side is the field"), IsFieldSide(Versus, EOpenStanceSide::Hong));
	TestFalse(TEXT("and stays dark"), IsSideLit(Versus, EOpenStanceSide::Hong));
	Advance(Versus, 0);
	Advance(Versus, 0);
	TestEqual(TEXT("your fighter, then Ready"), Versus.VersusStage, EOpenStanceVersusStage::Ready);
	Retreat(Versus, 0);
	TestEqual(TEXT("B goes back to your pick"), Versus.VersusStage, EOpenStanceVersusStage::PickYours);
	Retreat(Versus, 0);
	SetPlayerHere(Versus, 1, true);
	MoveController(Versus, 1, 1);
	TestTrue(TEXT("player 2 enters on Hong"), IsTwoPlayer(Versus));
	TestFalse(TEXT("no field side then"), IsFieldSide(Versus, EOpenStanceSide::Hong));

	UOpenStanceSaveSubsystem* Saves = NewObject<UOpenStanceSaveSubsystem>(NewObject<UGameInstance>());
	Saves->LoadAll();
	TStrongObjectPtr<ULocalPlayer> LocalPlayer(NewObject<ULocalPlayer>(GEngine, GEngine->LocalPlayerClass));
	TStrongObjectPtr<UOpenStanceMenuSubsystem> MenuOwner(NewObject<UOpenStanceMenuSubsystem>(LocalPlayer.Get()));
	UOpenStanceMenuSubsystem* Menu = MenuOwner.Get();
	Menu->SetSavesForCapture(Saves);
	FOpenStanceMenuSession& Session = Menu->GetSession();
	Versus.ChungFighter = 2;
	Versus.HongFighter = 18;
	Session = Versus;
	Menu->SetChoiceIndex(EOpenStanceMenuScreen::Tournament, TEXT("BracketSize"), 0);
	if (!TestTrue(TEXT("an 8 bracket with both players"), Menu->StartTournament(77)))
	{
		return false;
	}
	const FOpenStanceTournamentState* State = Menu->GetTournament();
	TestTrue(TEXT("player 1 on their fighter, player 2 on theirs"), State->Entrants[0].Pad == 0 && State->Entrants[0].Fighter == 2
		&& State->Entrants[1].Pad == 1 && State->Entrants[1].Fighter == 18);
	TestEqual(TEXT("the field's other pairings played out"), Menu->GetLastAIBoutCount(), 2);

	// Each player's own pairings: against the AI, on their own controller, for match trophies. Both win through.
	TSet<int32> Pads;
	int32 Final = INDEX_NONE;
	for (int32 Step = 0; Step < 8 && !OpenStanceTournament::IsFinished(*State); ++Step)
	{
		const int32 Bout = OpenStanceTournament::GetNextPlayerBout(*State);
		if (!TestTrue(TEXT("a pairing to fight"), Bout != INDEX_NONE) || !TestTrue(TEXT("it starts"), Menu->StartNextTournamentMatch()))
		{
			break;
		}
		const FOpenStanceMatchSetup Setup = Menu->BuildMatchSetup();
		if (OpenStanceTournament::IsTwoPlayerBout(*State, Bout))
		{
			Final = Bout;
			TestTrue(TEXT("the players meet: two players"), Setup.bTwoPlayers);
			TestEqual(TEXT("player 1 plays their own side"), Session.PlayerSide,
				State->Entrants[State->Bouts[Bout].Top].Pad == 0 ? EOpenStanceSide::Chung : EOpenStanceSide::Hong);
			TestFalse(TEXT("no match trophies"), Setup.bCountsForMatchTrophies);
			TestTrue(TEXT("only Here Comes a New Challenger"), Setup.bCountsForNewChallenger);
			// Player 2 takes the title.
			FinishBout(Menu->GetMatchModel(), State->Entrants[State->Bouts[Bout].Top].Pad == 1 ? EOpenStanceSide::Chung : EOpenStanceSide::Hong);
		}
		else
		{
			const int32 Entrant = Session.PlayerSide == EOpenStanceSide::Chung ? State->Bouts[Bout].Top : State->Bouts[Bout].Bottom;
			TestTrue(TEXT("the player's own side"), State->Entrants[Entrant].IsPlayer());
			TestEqual(TEXT("on their controller"), Setup.PlayerPad, State->Entrants[Entrant].Pad);
			TestTrue(TEXT("against the AI: match trophies"), !Setup.bTwoPlayers && Setup.bCountsForMatchTrophies && !Setup.bCountsForNewChallenger);
			Pads.Add(Setup.PlayerPad);
			FinishBout(Menu->GetMatchModel(), Session.PlayerSide);
		}
		Menu->ResumeTournament();
	}
	TestTrue(TEXT("both players fought on their own controllers"), Pads.Contains(0) && Pads.Contains(1));
	TestEqual(TEXT("they met in the final"), Final, 6);
	TestTrue(TEXT("player 2 is champion"), OpenStanceTournament::IsFinished(*State) && State->Entrants[OpenStanceTournament::GetChampion(*State)].Pad == 1);

	// Sparring: 1P vs 2P counts only for the challenger trophy; against the AI, for match trophies. Officials: neither.
	Session.Mode = EOpenStanceMatchMode::Sparring;
	Session.TournamentBout = INDEX_NONE;
	Menu->SetChoiceIndex(EOpenStanceMenuScreen::Sparring, TEXT("Players"), 1);
	FOpenStanceMatchSetup Setup = Menu->BuildMatchSetup();
	TestTrue(TEXT("1P vs 2P Sparring"), Setup.bTwoPlayers && !Setup.bCountsForMatchTrophies && Setup.bCountsForNewChallenger);
	Menu->SetChoiceIndex(EOpenStanceMenuScreen::Sparring, TEXT("Players"), 0);
	Setup = Menu->BuildMatchSetup();
	TestTrue(TEXT("1P vs AI Sparring"), !Setup.bTwoPlayers && Setup.bCountsForMatchTrophies && !Setup.bCountsForNewChallenger);
	Session.Mode = EOpenStanceMatchMode::Referee;
	Setup = Menu->BuildMatchSetup();
	TestTrue(TEXT("officiating earns no match trophies"), !Setup.bCountsForMatchTrophies && !Setup.bCountsForNewChallenger);
	return true;
}

#endif
