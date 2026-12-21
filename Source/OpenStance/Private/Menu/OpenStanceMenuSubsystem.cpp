#include "Menu/OpenStanceMenuSubsystem.h"

#include "Async/ParallelFor.h"
#include "Blueprint/UserWidget.h"
#include "Combat/OpenStanceAIBout.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Menu/OpenStanceMatchModel.h"
#include "Menu/OpenStanceCreatedFighter.h"
#include "Menu/OpenStanceMenuContent.h"
#include "Menu/OpenStanceTournament.h"
#include "Menu/OpenStanceUserSettings.h"
#include "Menu/Screens/OpenStanceBracketScreen.h"
#include "Menu/Screens/OpenStanceCareerScreen.h"
#include "Menu/Screens/OpenStanceCareerSlotsScreen.h"
#include "Menu/Screens/OpenStanceControlsScreen.h"
#include "Menu/Screens/OpenStanceCustomizeScreen.h"
#include "Menu/Screens/OpenStanceDialogScreen.h"
#include "Menu/Screens/OpenStanceFighterSelectScreen.h"
#include "Menu/Screens/OpenStanceInfoScreen.h"
#include "Menu/Screens/OpenStanceMainScreen.h"
#include "Menu/Screens/OpenStanceMatchScreen.h"
#include "Menu/Screens/OpenStanceOptionsScreen.h"
#include "Menu/Screens/OpenStanceRefereeScreens.h"
#include "Menu/Screens/OpenStanceResultsScreen.h"
#include "Menu/Screens/OpenStanceSetupScreen.h"
#include "Menu/Screens/OpenStanceTitleScreen.h"
#include "Menu/Screens/OpenStanceTrainingScreen.h"
#include "Menu/Screens/OpenStanceVersusScreen.h"
#include "Save/OpenStanceSaveSubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogOpenStanceMenu, Log, All);

TSubclassOf<UOpenStanceScreen> UOpenStanceMenuSubsystem::GetScreenClass(EOpenStanceMenuScreen Screen)
{
	switch (Screen)
	{
	case EOpenStanceMenuScreen::Title:
		return UOpenStanceTitleScreen::StaticClass();
	case EOpenStanceMenuScreen::Main:
		return UOpenStanceMainScreen::StaticClass();
	case EOpenStanceMenuScreen::Sparring:
	case EOpenStanceMenuScreen::Tournament:
	case EOpenStanceMenuScreen::RefereeSetup:
	case EOpenStanceMenuScreen::SpectatorSetup:
		return UOpenStanceSetupScreen::StaticClass();
	case EOpenStanceMenuScreen::Versus:
		return UOpenStanceVersusScreen::StaticClass();
	case EOpenStanceMenuScreen::FighterSelect:
		return UOpenStanceFighterSelectScreen::StaticClass();
	case EOpenStanceMenuScreen::Match:
		return UOpenStanceMatchScreen::StaticClass();
	case EOpenStanceMenuScreen::Results:
		return UOpenStanceResultsScreen::StaticClass();
	case EOpenStanceMenuScreen::Bracket:
		return UOpenStanceBracketScreen::StaticClass();
	case EOpenStanceMenuScreen::Training:
		return UOpenStanceTrainingScreen::StaticClass();
	case EOpenStanceMenuScreen::Career:
		return UOpenStanceCareerScreen::StaticClass();
	case EOpenStanceMenuScreen::CareerSlots:
		return UOpenStanceCareerSlotsScreen::StaticClass();
	case EOpenStanceMenuScreen::Customize:
		return UOpenStanceCustomizeScreen::StaticClass();
	case EOpenStanceMenuScreen::Options:
		return UOpenStanceOptionsScreen::StaticClass();
	case EOpenStanceMenuScreen::Controls:
		return UOpenStanceControlsScreen::StaticClass();
	case EOpenStanceMenuScreen::Team:
	case EOpenStanceMenuScreen::Challenges:
	case EOpenStanceMenuScreen::Online:
	case EOpenStanceMenuScreen::Replays:
	case EOpenStanceMenuScreen::Broadcast:
	case EOpenStanceMenuScreen::LongTerm:
		return UOpenStanceInfoScreen::StaticClass();
	case EOpenStanceMenuScreen::RefereeMatch:
		return UOpenStanceRefereeMatchScreen::StaticClass();
	case EOpenStanceMenuScreen::RefereeGrade:
		return UOpenStanceRefereeGradeScreen::StaticClass();
	default:
		return nullptr;
	}
}

APlayerController* UOpenStanceMenuSubsystem::GetOwningController() const
{
	const ULocalPlayer* LocalPlayer = GetLocalPlayer();
	return LocalPlayer ? LocalPlayer->GetPlayerController(GetWorld()) : nullptr;
}

void UOpenStanceMenuSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// The game instance's saves load first: the created fighter is the last Career played.
	SyncCareerFighter();
}

FOpenStanceFighterProfile UOpenStanceMenuSubsystem::GetSideFighter(EOpenStanceSide Side) const
{
	if (Session.CreatedFighterSide == static_cast<int32>(Side))
	{
		return OpenStanceCreatedFighter::MakeProfile(Session.CareerName, Session.CareerAppearance);
	}
	const TArray<FOpenStanceFighterProfile>& Roster = OpenStanceMenuContent::GetRoster();
	const int32 Index = Side == EOpenStanceSide::Chung ? Session.ChungFighter : Session.HongFighter;
	return Roster.IsValidIndex(Index) ? Roster[Index] : FOpenStanceFighterProfile();
}

bool UOpenStanceMenuSubsystem::StartCareerBout(int32 Tier, const FString& EventName)
{
	UOpenStanceSaveSubsystem* Saves = GetSaves();
	const UOpenStanceCareerSave* Career = Saves ? Saves->GetCareer() : nullptr;
	if (!Career)
	{
		UE_LOG(LogOpenStanceMenu, Warning, TEXT("No Career is open for a Career bout"));
		return false;
	}
	SyncCareerFighter();
	Session.Mode = EOpenStanceMatchMode::Career;
	Session.CareerBoutTier = FMath::Clamp(Tier, 1, OpenStanceMenuContent::CareerTierCount);
	Session.CareerBoutEvent = EventName;
	Session.CreatedFighterSide = static_cast<int32>(EOpenStanceSide::Chung);
	Session.PlayerSide = EOpenStanceSide::Chung;
	Session.bSideChosen = true;
	Session.bPlayerTwoHere = false;
	Session.bPlayerTwoSideChosen = false;
	// A club mate of the fighter's own sex: never the premade fighter whose face it wears, and a different one each week.
	const TArray<FOpenStanceFighterProfile>& Roster = OpenStanceMenuContent::GetRoster();
	const FString Face = OpenStanceCreatedFighter::GetFaceKey(Session.CareerAppearance);
	TArray<int32> Mates = OpenStanceMenuContent::GetRosterIndices(Session.CareerAppearance.Sex);
	Mates.RemoveAll([&Roster, &Face](int32 Index) { return OpenStanceMenuContent::GetPortraitKey(Roster[Index]) == Face; });
	if (!Mates.IsEmpty())
	{
		Session.HongFighter = Mates[(Career->Career.Season * 17 + Career->Career.Week) % Mates.Num()];
	}
	Session.Category = Session.CareerAppearance.Sex;
	bBackToCareer = false;
	LastCareerBoutXP = OpenStanceProgression::FMatchXP();
	LastCareerBoutLevels = 0;
	UE_LOG(LogOpenStanceMenu, Log, TEXT("Career bout (%s, tier %d): %s (face %s) against %s"), *EventName, Session.CareerBoutTier, *Session.CareerName, *Face,
		Roster.IsValidIndex(Session.HongFighter) ? *Roster[Session.HongFighter].Name : TEXT("-"));
	StartMatch();
	return true;
}

void UOpenStanceMenuSubsystem::HandleMatchFinished()
{
	if (Session.Mode == EOpenStanceMatchMode::Tournament)
	{
		RecordTournamentBout();
		return;
	}
	if (Session.Mode != EOpenStanceMatchMode::Career || Session.CareerBoutTier <= 0 || Session.CreatedFighterSide < 0 || !MatchModel)
	{
		return;
	}
	UOpenStanceSaveSubsystem* Saves = GetSaves();
	if (!Saves || !Saves->GetCareer())
	{
		return;
	}
	// The created fighter's match (GDD 5.1): the result by tier, rounds won, distinct scoring techniques, no gam-jeom.
	const EOpenStanceSide Side = static_cast<EOpenStanceSide>(Session.CreatedFighterSide);
	TSet<FString> Techniques;
	for (const FOpenStanceScoreEvent& Event : MatchModel->GetEvents())
	{
		if (Event.Side == Side && Event.Points > 0)
		{
			Techniques.Add(Event.Technique);
		}
	}
	LastCareerBoutXP = OpenStanceProgression::MatchXP(MatchModel->GetWinner() == Side, Session.CareerBoutTier, MatchModel->GetRoundWins(Side),
		Techniques.Num(), MatchModel->GetMatchGamJeom(Side));
	LastCareerBoutLevels = Saves->AddCareerXP(LastCareerBoutXP.Total());
	UE_LOG(LogOpenStanceMenu, Log, TEXT("Career bout over: %s %s, +%d XP (%d levels)"), *Session.CareerName,
		MatchModel->GetWinner() == Side ? TEXT("won") : TEXT("lost"), LastCareerBoutXP.Total(), LastCareerBoutLevels);
}

void UOpenStanceMenuSubsystem::OpenVersus(EOpenStanceMatchMode Mode)
{
	// Every pad starts in the middle; in Referee and Spectator Mode the one that stays there officiates
	Session.Mode = Mode;
	Session.VersusStage = EOpenStanceVersusStage::Sides;
	Session.bSideChosen = false;
	Session.bPlayerTwoSideChosen = false;
	Session.bPlayerThreeSideChosen = false;
	Session.bPlayerOneReady = false;
	Session.bPlayerTwoReady = false;
	Session.VersusMenuIndex = 0;
	Session.TournamentBout = INDEX_NONE;
	ShowScreen(EOpenStanceMenuScreen::Versus);
}

FOpenStanceTournamentState* UOpenStanceMenuSubsystem::GetTournamentToChange() const
{
	UOpenStanceSaveSubsystem* Saves = GetSaves();
	UOpenStanceProfileSave* Profile = Saves ? Saves->GetProfile() : nullptr;
	return Profile && Profile->Tournament.IsActive() ? &Profile->Tournament : nullptr;
}

const FOpenStanceTournamentState* UOpenStanceMenuSubsystem::GetTournament() const
{
	return GetTournamentToChange();
}

bool UOpenStanceMenuSubsystem::StartTournament(int32 Seed)
{
	UOpenStanceSaveSubsystem* Saves = GetSaves();
	UOpenStanceProfileSave* Profile = Saves ? Saves->GetProfile() : nullptr;
	if (!Profile)
	{
		UE_LOG(LogOpenStanceMenu, Warning, TEXT("No profile save to keep a tournament in"));
		return false;
	}
	Session.Mode = EOpenStanceMatchMode::Tournament;
	Session.TournamentBout = INDEX_NONE;
	Session.CreatedFighterSide = -1;
	Session.CareerBoutTier = 0;

	// Player 1, and player 2 when they took a side, each with the fighter on their side of the Versus screen.
	TArray<FOpenStanceTournamentEntrant> Players;
	for (int32 Player = 0; Player < OpenStanceTournament::MaxPlayers; ++Player)
	{
		const TOptional<EOpenStanceSide> Side = OpenStanceVersus::GetHeldSide(Session, Player);
		if (Player > 0 && !Side.IsSet())
		{
			continue;
		}
		FOpenStanceTournamentEntrant Entrant;
		Entrant.Pad = Player;
		Entrant.Fighter = Side.Get(Session.PlayerSide) == EOpenStanceSide::Chung ? Session.ChungFighter : Session.HongFighter;
		Players.Add(Entrant);
	}
	const TMap<FName, FString> Choices = BuildMatchSetup().Choices;
	const int32 Size = FCString::Atoi(*Choices.FindRef(TEXT("BracketSize")));
	const int32 DrawSeed = Seed != INDEX_NONE ? Seed : static_cast<int32>((FPlatformTime::Cycles() ^ static_cast<uint32>(FMath::Rand() << 8)) & 0x7fffffff);
	FOpenStanceTournamentState Drawn = OpenStanceTournament::Create(Size, Players, Choices, DrawSeed);
	if (!Drawn.IsActive())
	{
		UE_LOG(LogOpenStanceMenu, Warning, TEXT("Could not draw a %d-fighter bracket for %d players"), Size, Players.Num());
		return false;
	}
	Profile->Tournament = MoveTemp(Drawn);
	Saves->SaveProfile();
	UE_LOG(LogOpenStanceMenu, Log, TEXT("Tournament drawn: %d fighters, %d players, %s, AI %s, seed %d"), Size, Players.Num(),
		*Choices.FindRef(TEXT("Ruleset")), *Choices.FindRef(TEXT("Difficulty")), DrawSeed);
	ResumeTournament();
	return true;
}

void UOpenStanceMenuSubsystem::PlayTournamentAIBouts()
{
	FOpenStanceTournamentState* State = GetTournamentToChange();
	if (!State)
	{
		return;
	}
	const TArray<FOpenStanceFighterProfile>& Roster = OpenStanceMenuContent::GetRoster();
	const UDataTable* Table = OpenStanceAIBout::GetMoveTable();
	const double Start = FPlatformTime::Seconds();
	LastAIBoutCount = 0;
	// A round's AI pairings do not depend on each other: each plays on its own simulation, all at once, and the results go
	// on the bracket together. Then the next round's, as far as the players' own pairings allow.
	for (TArray<int32> Bouts = OpenStanceTournament::GetAIBoutsToPlay(*State); !Bouts.IsEmpty(); Bouts = OpenStanceTournament::GetAIBoutsToPlay(*State))
	{
		TArray<FOpenStanceBoutResult> Results;
		Results.SetNum(Bouts.Num());
		const FOpenStanceTournamentState& Bracket = *State;
		ParallelFor(Bouts.Num(), [&Bracket, &Bouts, &Results, &Roster, Table](int32 Index)
		{
			const FOpenStanceTournamentBout& Pairing = Bracket.Bouts[Bouts[Index]];
			const FOpenStanceAIBoutResult Played = OpenStanceAIBout::Play(Roster[Bracket.Entrants[Pairing.Top].Fighter],
				Roster[Bracket.Entrants[Pairing.Bottom].Fighter], Bracket.Choices, OpenStanceTournament::GetBoutSeed(Bracket, Bouts[Index]), Table);
			FOpenStanceBoutResult& Result = Results[Index];
			Result.bTopWon = Played.Winner == EOpenStanceSide::Chung;
			Result.TopRounds = Played.RoundWins[0];
			Result.BottomRounds = Played.RoundWins[1];
			Result.TopPoints = Played.Points[0];
			Result.BottomPoints = Played.Points[1];
		}, EParallelForFlags::Unbalanced);
		const int32 Before = LastAIBoutCount;
		for (int32 Index = 0; Index < Bouts.Num(); ++Index)
		{
			LastAIBoutCount += OpenStanceTournament::RecordResult(*State, Bouts[Index], Results[Index]) ? 1 : 0;
		}
		if (LastAIBoutCount == Before)
		{
			break;
		}
	}
	LastAIBoutSeconds = FPlatformTime::Seconds() - Start;
	if (LastAIBoutCount > 0)
	{
		UE_LOG(LogOpenStanceMenu, Log, TEXT("Tournament: %d AI pairings played out in %.0f ms"), LastAIBoutCount, LastAIBoutSeconds * 1000.0);
		GetSaves()->SaveProfile();
	}
}

void UOpenStanceMenuSubsystem::RecordTournamentBout()
{
	FOpenStanceTournamentState* State = GetTournamentToChange();
	if (!State || !MatchModel || !State->Bouts.IsValidIndex(Session.TournamentBout))
	{
		return;
	}
	FOpenStanceBoutResult Result;
	Result.bTopWon = MatchModel->GetWinner() == EOpenStanceSide::Chung;
	Result.TopRounds = MatchModel->GetRoundWins(EOpenStanceSide::Chung);
	Result.BottomRounds = MatchModel->GetRoundWins(EOpenStanceSide::Hong);
	Result.TopPoints = MatchModel->GetTotalScore(EOpenStanceSide::Chung);
	Result.BottomPoints = MatchModel->GetTotalScore(EOpenStanceSide::Hong);
	if (!OpenStanceTournament::RecordResult(*State, Session.TournamentBout, Result))
	{
		return;
	}
	// Saved at once, so leaving now keeps the result; the AI pairings it unblocks play when the bracket opens.
	UE_LOG(LogOpenStanceMenu, Log, TEXT("Tournament bout %d (%s): %s won %d-%d"), Session.TournamentBout,
		*OpenStanceTournament::GetRoundName(State->Size, OpenStanceTournament::GetRoundOfBout(State->Size, Session.TournamentBout)),
		*GetSideFighter(MatchModel->GetWinner()).Name, FMath::Max(Result.TopRounds, Result.BottomRounds), FMath::Min(Result.TopRounds, Result.BottomRounds));
	GetSaves()->SaveProfile();
}

bool UOpenStanceMenuSubsystem::StartNextTournamentMatch()
{
	const FOpenStanceTournamentState* State = GetTournament();
	const int32 Bout = State ? OpenStanceTournament::GetNextPlayerBout(*State) : INDEX_NONE;
	if (Bout == INDEX_NONE)
	{
		return false;
	}
	const FOpenStanceTournamentBout& Pairing = State->Bouts[Bout];
	const FOpenStanceTournamentEntrant& Top = State->Entrants[Pairing.Top];
	const FOpenStanceTournamentEntrant& Bottom = State->Entrants[Pairing.Bottom];
	Session.Mode = EOpenStanceMatchMode::Tournament;
	Session.TournamentBout = Bout;
	Session.CreatedFighterSide = -1;
	Session.CareerBoutTier = 0;
	// The bracket's top fighter is Chung, the bottom Hong. Player 1 plays their own side, player 2 the other when the two
	// players meet; a player alone against the AI plays their own on their own controller (BuildMatchSetup's PlayerPad).
	Session.ChungFighter = Top.Fighter;
	Session.HongFighter = Bottom.Fighter;
	const bool bTopIsPlayer = Top.IsPlayer() && Bottom.IsPlayer() ? Top.Pad == 0 : Top.IsPlayer();
	Session.PlayerSide = bTopIsPlayer ? EOpenStanceSide::Chung : EOpenStanceSide::Hong;
	Session.bSideChosen = true;
	const TArray<FOpenStanceFighterProfile>& Roster = OpenStanceMenuContent::GetRoster();
	UE_LOG(LogOpenStanceMenu, Log, TEXT("Tournament bout %d (%s): %s vs %s"), Bout,
		*OpenStanceTournament::GetRoundName(State->Size, OpenStanceTournament::GetRoundOfBout(State->Size, Bout)), *Roster[Top.Fighter].Name, *Roster[Bottom.Fighter].Name);
	StartMatch();
	return true;
}

void UOpenStanceMenuSubsystem::ResumeTournament()
{
	const FOpenStanceTournamentState* State = GetTournament();
	if (!State)
	{
		ReturnToMain();
		return;
	}
	PlayTournamentAIBouts();
	Session.Mode = EOpenStanceMatchMode::Tournament;
	// A 32 bracket shows the half with the next player pairing in it
	const int32 Next = OpenStanceTournament::GetNextPlayerBout(*State);
	if (Next != INDEX_NONE)
	{
		const int32 Round = OpenStanceTournament::GetRoundOfBout(State->Size, Next);
		const int32 InRound = OpenStanceTournament::GetBoutsInRound(State->Size, Round);
		Session.BracketHalf = InRound > 1 && Next - OpenStanceTournament::GetFirstBout(State->Size, Round) >= InRound / 2 ? 1 : 0;
	}
	BackStack.Reset();
	BackStack.Add(EOpenStanceMenuScreen::Main);
	Present(EOpenStanceMenuScreen::Bracket);
}

void UOpenStanceMenuSubsystem::AbandonTournament()
{
	UOpenStanceSaveSubsystem* Saves = GetSaves();
	UOpenStanceProfileSave* Profile = Saves ? Saves->GetProfile() : nullptr;
	if (Profile && Profile->Tournament.IsActive())
	{
		UE_LOG(LogOpenStanceMenu, Log, TEXT("Leaving the %d-fighter tournament"), Profile->Tournament.Size);
		Profile->Tournament = FOpenStanceTournamentState();
		Saves->SaveProfile();
	}
	Session.TournamentBout = INDEX_NONE;
}

FOpenStanceDialogRequest UOpenStanceMenuSubsystem::MakeTournamentRequest()
{
	FOpenStanceDialogRequest Request;
	Request.Title = TEXT("Resume Tournament?");
	if (const FOpenStanceTournamentState* State = GetTournament())
	{
		const int32 Champion = OpenStanceTournament::GetChampion(*State);
		const TArray<FOpenStanceFighterProfile>& Roster = OpenStanceMenuContent::GetRoster();
		Request.Message = Champion != INDEX_NONE
			? FString::Printf(TEXT("%s won the %d-fighter bracket."), *Roster[State->Entrants[Champion].Fighter].Name, State->Size)
			: FString::Printf(TEXT("A %d-fighter bracket is at the %s. Pick it up where you left it, or give it up and draw a new one."), State->Size,
				*OpenStanceTournament::GetRoundName(State->Size, OpenStanceTournament::GetCurrentRound(*State)).ToLower());
	}
	Request.Buttons =
	{
		{ TEXT("Resume"), [this]() { ResumeTournament(); }, false },
		{ TEXT("New Tournament"), [this]()
			{
				AbandonTournament();
				OpenVersus(EOpenStanceMatchMode::Tournament);
			}, true },
		{ TEXT("Cancel"), nullptr, false }
	};
	return Request;
}

void UOpenStanceMenuSubsystem::ReturnToCareer()
{
	Session.CreatedFighterSide = -1;
	Session.CareerBoutTier = 0;
	// Gameplay travels back to the menu level, which then opens the hub (StartMenuFlow).
	bBackToCareer = true;
	OnLeaveMatch.Broadcast();
	EnterCareerHub();
}

void UOpenStanceMenuSubsystem::EnterCareerHub()
{
	BackStack.Reset();
	BackStack.Add(EOpenStanceMenuScreen::Main);
	BackStack.Add(EOpenStanceMenuScreen::CareerSlots);
	Present(EOpenStanceMenuScreen::Career);
}

bool UOpenStanceMenuSubsystem::SaveCreatedFighter()
{
	// Into the open Career, or a new one in the slot the player chose (UOpenStanceSaveSubsystem::SaveCreatedFighter).
	UOpenStanceSaveSubsystem* Saves = GetSaves();
	const bool bSaved = Saves && Saves->SaveCreatedFighter(Session.CareerName, Session.CareerAppearance);
	UE_LOG(LogOpenStanceMenu, Log, TEXT("Saving the created fighter %s: %s"), *Session.CareerName, bSaved ? TEXT("saved") : TEXT("FAILED"));
	return bSaved;
}

UOpenStanceSaveSubsystem* UOpenStanceMenuSubsystem::GetSaves() const
{
	if (CaptureSaves)
	{
		return CaptureSaves;
	}
	const ULocalPlayer* LocalPlayer = GetLocalPlayer();
	const UGameInstance* GameInstance = LocalPlayer ? LocalPlayer->GetGameInstance() : nullptr;
	return GameInstance ? GameInstance->GetSubsystem<UOpenStanceSaveSubsystem>() : nullptr;
}

void UOpenStanceMenuSubsystem::SyncCareerFighter()
{
	const FOpenStanceMenuSession Defaults;
	const UOpenStanceSaveSubsystem* Saves = GetSaves();
	const UOpenStanceCareerSave* Career = Saves ? Saves->GetCareer() : nullptr;
	Session.CareerName = Career ? Career->Fighter.Name : Defaults.CareerName;
	Session.CareerAppearance = Career ? Career->Fighter.Look : Defaults.CareerAppearance;
	Session.CareerAppearance.bGearOn = true;
	OpenStanceCreatedFighter::Clamp(Session.CareerAppearance);
	if (Career)
	{
		UE_LOG(LogOpenStanceMenu, Log, TEXT("The created fighter is %s (Career slot %d, face %s)"), *Session.CareerName, Saves->GetActiveSlot() + 1,
			*OpenStanceCreatedFighter::GetFaceKey(Session.CareerAppearance));
	}
}

bool UOpenStanceMenuSubsystem::OpenCareerSlot(int32 Index)
{
	UOpenStanceSaveSubsystem* Saves = GetSaves();
	if (!Saves || !Saves->OpenCareer(Index))
	{
		return false;
	}
	SyncCareerFighter();
	ShowScreen(EOpenStanceMenuScreen::Career);
	return true;
}

void UOpenStanceMenuSubsystem::NewCareerInSlot(int32 Index)
{
	if (UOpenStanceSaveSubsystem* Saves = GetSaves())
	{
		Saves->SetPendingNewSlot(Index);
	}
	// A new fighter from the default look; saving it in the creator starts the Career.
	const FOpenStanceMenuSession Defaults;
	Session.CareerName = Defaults.CareerName;
	Session.CareerAppearance = Defaults.CareerAppearance;
	// The GDD's style list starts with the All-Rounder, the style without modifiers (5.4.3).
	Session.CareerAppearance.Style = EOpenStanceFightingStyle::AllRounder;
	OpenStanceCreatedFighter::Clamp(Session.CareerAppearance);
	Session.CreatorTabIndex = 0;
	ShowScreen(EOpenStanceMenuScreen::Customize);
}

void UOpenStanceMenuSubsystem::StartMenuFlow()
{
	BackStack.Reset();
	if (bReturnToMainOnLoad)
	{
		// Gameplay brought the player back from an arena: straight to the main menu, or the Career hub after a Career bout.
		bReturnToMainOnLoad = false;
		const UOpenStanceSaveSubsystem* Saves = GetSaves();
		if (bBackToCareer && Saves && Saves->GetCareer())
		{
			bBackToCareer = false;
			SyncCareerFighter();
			EnterCareerHub();
			return;
		}
		bBackToCareer = false;
		Present(EOpenStanceMenuScreen::Main);
		return;
	}
	Present(EOpenStanceMenuScreen::Title);
}

void UOpenStanceMenuSubsystem::ShowScreen(EOpenStanceMenuScreen Screen)
{
	if (CurrentScreen != EOpenStanceMenuScreen::None && CurrentScreen != Screen)
	{
		BackStack.Add(CurrentScreen);
	}
	Present(Screen);
}

void UOpenStanceMenuSubsystem::ReplaceScreen(EOpenStanceMenuScreen Screen)
{
	Present(Screen);
}

void UOpenStanceMenuSubsystem::ReturnToMain()
{
	// A Career bout is over: the next match is the roster's again.
	Session.CreatedFighterSide = -1;
	Session.CareerBoutTier = 0;
	bBackToCareer = false;
	OnLeaveMatch.Broadcast();
	BackStack.Reset();
	Present(EOpenStanceMenuScreen::Main);
}

void UOpenStanceMenuSubsystem::GoBack()
{
	if (CurrentScreen == EOpenStanceMenuScreen::Title || CurrentScreen == EOpenStanceMenuScreen::None)
	{
		return;
	}
	if (CurrentScreen == EOpenStanceMenuScreen::Match)
	{
		ShowPauseMenu();
		return;
	}
	Present(BackStack.IsEmpty() ? EOpenStanceMenuScreen::Main : BackStack.Pop());
}

void UOpenStanceMenuSubsystem::ShowScreenFromMatch(EOpenStanceMenuScreen Screen)
{
	BackStack.Add(EOpenStanceMenuScreen::Match);
	Present(Screen);

	// The match is still on hold behind this screen; the match screen reopens the pause menu when Back returns to it
	GetMatchModel()->SetPaused(true);
}

void UOpenStanceMenuSubsystem::StartMatch(bool bRememberCurrent)
{
	GetMatchModel()->Reset(GetSideFighter(EOpenStanceSide::Chung).Name, GetSideFighter(EOpenStanceSide::Hong).Name);

	OnMatchRequested.Broadcast(BuildMatchSetup());
	if (bRememberCurrent)
	{
		ShowScreen(EOpenStanceMenuScreen::Match);
	}
	else
	{
		ReplaceScreen(EOpenStanceMenuScreen::Match);
	}
}

void UOpenStanceMenuSubsystem::AddToScreen(UUserWidget* Widget, int32 ZOrder) const
{
	// In a split-screen 1P vs 2P match the HUD, pause menu and dialogs span the whole window, over both halves; otherwise
	// player 1's screen is the whole window anyway.
	const UGameInstance* GameInstance = GetLocalPlayer() ? GetLocalPlayer()->GetGameInstance() : nullptr;
	if (GameInstance && GameInstance->GetNumLocalPlayers() > 1)
	{
		Widget->AddToViewport(ZOrder);
	}
	else
	{
		Widget->AddToPlayerScreen(ZOrder);
	}
}

void UOpenStanceMenuSubsystem::Present(EOpenStanceMenuScreen Screen)
{
	RemoveDialog();

	APlayerController* Controller = GetOwningController();
	const TSubclassOf<UOpenStanceScreen> ScreenClass = GetScreenClass(Screen);
	if (!Controller || !ScreenClass)
	{
		UE_LOG(LogOpenStanceMenu, Warning, TEXT("Cannot show menu screen %s: no player controller or screen class"), *UEnum::GetValueAsString(Screen));
		return;
	}

	if (ActiveScreen)
	{
		ActiveScreen->RemoveFromParent();
		ActiveScreen = nullptr;
	}

	UE_LOG(LogOpenStanceMenu, Log, TEXT("Showing menu screen %s"), *UEnum::GetValueAsString(Screen));
	CurrentScreen = Screen;
	UOpenStanceScreen* NewScreen = CreateWidget<UOpenStanceScreen>(Controller, ScreenClass);
	if (!NewScreen)
	{
		return;
	}
	NewScreen->InitScreen(this, Screen);
	AddToScreen(NewScreen, ScreenZOrder);
	NewScreen->FocusDefault();
	ActiveScreen = NewScreen;
	ApplyInputMode(Screen);
}

void UOpenStanceMenuSubsystem::ApplyInputMode(EOpenStanceMenuScreen Screen)
{
	APlayerController* Controller = GetOwningController();
	if (!Controller)
	{
		return;
	}

	Controller->bShowMouseCursor = true;
	if (Screen == EOpenStanceMenuScreen::Match || Screen == EOpenStanceMenuScreen::RefereeMatch)
	{
		// The HUD takes menu keys first; everything else falls through to gameplay input
		FInputModeGameAndUI InputMode;
		InputMode.SetHideCursorDuringCapture(false);
		Controller->SetInputMode(InputMode);
	}
	else
	{
		Controller->SetInputMode(FInputModeUIOnly());
	}
}

void UOpenStanceMenuSubsystem::ShowDialog(FOpenStanceDialogRequest Request)
{
	if (!DialogScreen)
	{
		RememberFocus();
	}
	RemoveDialog();

	APlayerController* Controller = GetOwningController();
	if (!Controller)
	{
		return;
	}

	UOpenStanceDialogScreen* Dialog = CreateWidget<UOpenStanceDialogScreen>(Controller, UOpenStanceDialogScreen::StaticClass());
	Dialog->InitScreen(this, EOpenStanceMenuScreen::None);
	Dialog->SetRequest(MoveTemp(Request));
	AddToScreen(Dialog, DialogZOrder);
	Dialog->FocusDefault();
	DialogScreen = Dialog;
}

void UOpenStanceMenuSubsystem::RemoveDialog()
{
	if (DialogScreen)
	{
		DialogScreen->RemoveFromParent();
		DialogScreen = nullptr;
	}
}

void UOpenStanceMenuSubsystem::RememberFocus()
{
	const ULocalPlayer* LocalPlayer = GetLocalPlayer();
	const TSharedPtr<const FSlateUser> SlateUser = LocalPlayer ? LocalPlayer->GetSlateUser() : nullptr;
	FocusBeforeDialog = SlateUser ? SlateUser->GetFocusedWidget() : nullptr;
}

void UOpenStanceMenuSubsystem::CloseDialog()
{
	if (!DialogScreen)
	{
		return;
	}
	RemoveDialog();

	if (CurrentScreen == EOpenStanceMenuScreen::Match && MatchModel)
	{
		MatchModel->SetPaused(false);
	}

	// Back to the item that opened the dialog, or the screen's first item if it is gone
	ULocalPlayer* LocalPlayer = GetLocalPlayer();
	const TSharedPtr<SWidget> Previous = FocusBeforeDialog.Pin();
	if (LocalPlayer && Previous.IsValid())
	{
		LocalPlayer->GetSlateOperations().SetUserFocus(Previous.ToSharedRef());
	}
	else if (ActiveScreen)
	{
		ActiveScreen->FocusDefault();
	}
}

bool UOpenStanceMenuSubsystem::IsDialogOpen() const
{
	return DialogScreen != nullptr;
}

FOpenStanceDialogRequest UOpenStanceMenuSubsystem::MakePauseRequest()
{
	FOpenStanceDialogRequest Request;
	Request.Title = TEXT("Paused");
	Request.Buttons =
	{
		{ TEXT("Resume"), nullptr, false },
		{ TEXT("Move List"), [this]()
			{
				Session.ControlsTabIndex = FMath::Max(0, OpenStanceMenuContent::FindControlTab(TEXT("Standing Kicks")));
				ShowScreenFromMatch(EOpenStanceMenuScreen::Controls);
			}, false },
		{ TEXT("Controls"), [this]()
			{
				Session.ControlsTabIndex = 0;
				ShowScreenFromMatch(EOpenStanceMenuScreen::Controls);
			}, false },
		{ TEXT("Options"), [this]() { ShowScreenFromMatch(EOpenStanceMenuScreen::Options); }, false },
		{ TEXT("Restart"), [this]() { StartMatch(false); }, false },
		{ TEXT("Quit Match"), [this]() { ShowQuitMatchDialog(); }, true }
	};
	return Request;
}

FOpenStanceDialogRequest UOpenStanceMenuSubsystem::MakeQuitGameRequest()
{
	FOpenStanceDialogRequest Request;
	Request.Title = TEXT("Quit Game?");
	Request.Message = TEXT("Settings and created fighters are already saved.");
	Request.Buttons =
	{
		{ TEXT("Quit to Title"), [this]() { StartMenuFlow(); }, true },
		{ TEXT("Cancel"), nullptr, false }
	};
	return Request;
}

FOpenStanceDialogRequest UOpenStanceMenuSubsystem::MakeQuitMatchRequest()
{
	FOpenStanceDialogRequest Request;
	Request.Title = TEXT("Quit Match?");
	const bool bCareerBout = Session.Mode == EOpenStanceMatchMode::Career && Session.CareerBoutTier > 0;
	const bool bTournamentBout = Session.Mode == EOpenStanceMatchMode::Tournament && Session.TournamentBout != INDEX_NONE && GetTournament();
	Request.Message = bCareerBout ? TEXT("The match will not be saved and earns no XP.")
		: bTournamentBout ? TEXT("The match will not be saved. The pairing stays on the bracket to fight again.")
		: TEXT("The match will not be saved.");
	Request.Buttons =
	{
		bCareerBout ? FOpenStanceDialogButton{ TEXT("Quit to Career"), [this]() { ReturnToCareer(); }, true }
			: bTournamentBout ? FOpenStanceDialogButton{ TEXT("Quit to Bracket"), [this]() { ResumeTournament(); }, true }
			: FOpenStanceDialogButton{ TEXT("Quit to Main Menu"), [this]() { ReturnToMain(); }, true },
		{ TEXT("Cancel"), [this]() { ShowPauseMenu(); }, false }
	};
	return Request;
}

void UOpenStanceMenuSubsystem::ShowPauseMenu()
{
	if (IsDialogOpen())
	{
		return;
	}
	ShowDialog(MakePauseRequest());
	GetMatchModel()->SetPaused(true);
	UE_LOG(LogOpenStanceMenu, Log, TEXT("Showing the pause menu"));
}

void UOpenStanceMenuSubsystem::ShowQuitGameDialog()
{
	ShowDialog(MakeQuitGameRequest());
}

void UOpenStanceMenuSubsystem::ShowQuitMatchDialog()
{
	ShowDialog(MakeQuitMatchRequest());
	GetMatchModel()->SetPaused(true);
}

namespace
{
	/**
	 * Trophies (GDD 5.7): match trophies count a match a local player fights against the AI; one between two local
	 * players, in Sparring or inside a Tournament bracket, counts only for Here Comes a New Challenger.
	 */
	FOpenStanceMatchSetup CountTrophies(FOpenStanceMatchSetup Setup)
	{
		const bool bFought = Setup.Mode == EOpenStanceMatchMode::Sparring || Setup.Mode == EOpenStanceMatchMode::Tournament
			|| Setup.Mode == EOpenStanceMatchMode::Career;
		Setup.bCountsForMatchTrophies = bFought && !Setup.bTwoPlayers;
		Setup.bCountsForNewChallenger = bFought && Setup.bTwoPlayers;
		return Setup;
	}
}

FOpenStanceMatchSetup UOpenStanceMenuSubsystem::BuildMatchSetup() const
{
	FOpenStanceMatchSetup Setup;
	Setup.Mode = Session.Mode;
	Setup.PlayerSide = Session.PlayerSide;
	Setup.Chung = GetSideFighter(EOpenStanceSide::Chung);
	Setup.Hong = GetSideFighter(EOpenStanceSide::Hong);

	const FOpenStanceTournamentState* Tournament = Session.Mode == EOpenStanceMatchMode::Tournament ? GetTournament() : nullptr;
	if (Tournament && Tournament->Bouts.IsValidIndex(Session.TournamentBout))
	{
		// A Tournament bout: the setup the bracket was drawn with, for every match of it (GDD 3.1).
		const FOpenStanceTournamentBout& Pairing = Tournament->Bouts[Session.TournamentBout];
		Setup.Choices = Tournament->Choices;
		Setup.bTwoPlayers = OpenStanceTournament::IsTwoPlayerBout(*Tournament, Session.TournamentBout);
		const int32 Entrant = Session.PlayerSide == EOpenStanceSide::Chung ? Pairing.Top : Pairing.Bottom;
		Setup.PlayerPad = !Setup.bTwoPlayers && Tournament->Entrants.IsValidIndex(Entrant) ? FMath::Max(0, Tournament->Entrants[Entrant].Pad) : 0;
		return CountTrophies(Setup);
	}

	if (Session.Mode == EOpenStanceMatchMode::Career && Session.CareerBoutTier > 0)
	{
		// A Career bout: World Taekwondo rules, the tier's venue (GDD 6.2) and an opponent of the tier's level, whatever the
		// Sparring setup says.
		const int32 Tier = Session.CareerBoutTier;
		Setup.Choices.Add(TEXT("Ruleset"), TEXT("World Taekwondo"));
		Setup.Choices.Add(TEXT("Rounds"), TEXT("Best of 3"));
		Setup.Choices.Add(TEXT("RoundLength"), TEXT("2:00"));
		Setup.Choices.Add(TEXT("PointGap"), TEXT("12"));
		Setup.Choices.Add(TEXT("Difficulty"), Tier <= 1 ? TEXT("Novice") : Tier == 2 ? TEXT("Normal") : Tier <= 4 ? TEXT("Advanced") : TEXT("Master"));
		Setup.Choices.Add(TEXT("Arena"), OpenStanceMenuContent::GetCareerVenue(Tier));
		return CountTrophies(Setup);
	}
	const EOpenStanceMenuScreen SetupScreen = Session.Mode == EOpenStanceMatchMode::Tournament ? EOpenStanceMenuScreen::Tournament
		: Session.Mode == EOpenStanceMatchMode::Referee ? EOpenStanceMenuScreen::RefereeSetup
		: Session.Mode == EOpenStanceMatchMode::Spectator ? EOpenStanceMenuScreen::SpectatorSetup
		: EOpenStanceMenuScreen::Sparring;
	if (const OpenStanceMenuContent::FSetupDefinition* Definition = OpenStanceMenuContent::FindSetup(SetupScreen))
	{
		for (const OpenStanceMenuContent::FChoiceRow& Row : Definition->Rows)
		{
			const int32 Index = GetChoiceIndex(SetupScreen, Row.Id, Row.DefaultIndex);
			if (Row.Values.IsValidIndex(Index))
			{
				Setup.Choices.Add(Row.Id, Row.Values[Index]);
			}
		}
	}
	Setup.bTwoPlayers = Session.Mode == EOpenStanceMatchMode::Sparring && GetChoiceIndex(EOpenStanceMenuScreen::Sparring, TEXT("Players"), 0) == 1;
	return CountTrophies(Setup);
}

UOpenStanceMatchModel* UOpenStanceMenuSubsystem::GetMatchModel()
{
	if (!MatchModel)
	{
		MatchModel = NewObject<UOpenStanceMatchModel>(this);
		MatchModel->Reset(FString(), FString());
		MatchModel->OnFinished.AddUObject(this, &UOpenStanceMenuSubsystem::HandleMatchFinished);
	}
	return MatchModel;
}

UOpenStanceUserSettings* UOpenStanceMenuSubsystem::GetUserSettings() const
{
	return UOpenStanceUserSettings::Get();
}

FName UOpenStanceMenuSubsystem::MakeChoiceKey(EOpenStanceMenuScreen Screen, FName RowId)
{
	return FName(*FString::Printf(TEXT("%s.%s"), *UEnum::GetValueAsString(Screen), *RowId.ToString()));
}

int32 UOpenStanceMenuSubsystem::GetChoiceIndex(EOpenStanceMenuScreen Screen, FName RowId, int32 DefaultIndex) const
{
	const int32* Found = Session.Choices.Find(MakeChoiceKey(Screen, RowId));
	return Found ? *Found : DefaultIndex;
}

void UOpenStanceMenuSubsystem::SetChoiceIndex(EOpenStanceMenuScreen Screen, FName RowId, int32 Index)
{
	Session.Choices.Add(MakeChoiceKey(Screen, RowId), Index);
}

UOpenStanceScreen* UOpenStanceMenuSubsystem::CreateScreenForCapture(UWorld* World, EOpenStanceMenuScreen Screen)
{
	const TSubclassOf<UOpenStanceScreen> ScreenClass = GetScreenClass(Screen);
	if (!World || !ScreenClass)
	{
		return nullptr;
	}
	UOpenStanceScreen* Widget = CreateWidget<UOpenStanceScreen>(World, ScreenClass);
	Widget->InitScreen(this, Screen);
	Widget->SetAnimateIn(false);
	return Widget;
}

UOpenStanceScreen* UOpenStanceMenuSubsystem::CreateDialogForCapture(UWorld* World, FOpenStanceDialogRequest Request)
{
	if (!World)
	{
		return nullptr;
	}
	UOpenStanceDialogScreen* Dialog = CreateWidget<UOpenStanceDialogScreen>(World, UOpenStanceDialogScreen::StaticClass());
	Dialog->InitScreen(this, EOpenStanceMenuScreen::None);
	Dialog->SetRequest(MoveTemp(Request));
	return Dialog;
}

namespace
{
	UOpenStanceMenuSubsystem* FindMenu(UWorld* World)
	{
		const ULocalPlayer* LocalPlayer = World ? World->GetFirstLocalPlayerFromController() : nullptr;
		return LocalPlayer ? LocalPlayer->GetSubsystem<UOpenStanceMenuSubsystem>() : nullptr;
	}

	// Console shortcuts for jumping around the menu while developing and for scripted checks of the flow
	FAutoConsoleCommandWithWorldAndArgs ShowScreenCommand(
		TEXT("OpenStance.Menu.Show"),
		TEXT("Opens a menu screen by name, e.g. OpenStance.Menu.Show Controls; a second word sets the match mode (OpenStance.Menu.Show Versus Referee)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UOpenStanceMenuSubsystem* Menu = FindMenu(World);
			const int64 Value = Args.IsEmpty() ? INDEX_NONE : StaticEnum<EOpenStanceMenuScreen>()->GetValueByNameString(Args[0]);
			if (Menu && Value != INDEX_NONE)
			{
				const int64 Mode = Args.Num() > 1 ? StaticEnum<EOpenStanceMatchMode>()->GetValueByNameString(Args[1]) : INDEX_NONE;
				if (Mode != INDEX_NONE)
				{
					Menu->GetSession().Mode = static_cast<EOpenStanceMatchMode>(Mode);
				}
				Menu->ShowScreen(static_cast<EOpenStanceMenuScreen>(Value));
			}
			else
			{
				UE_LOG(LogOpenStanceMenu, Warning, TEXT("OpenStance.Menu.Show needs a screen name (Title, Main, Sparring, ...) and a local player"));
			}
		}));

	// Presses a key as a given controller through Slate, the way a real pad's press arrives, for scripted checks of
	// local multiplayer input: OpenStance.Menu.PadKey 1 Gamepad_DPad_Right is the second controller's D-pad right.
	FAutoConsoleCommandWithWorldAndArgs PadKeyCommand(
		TEXT("OpenStance.Menu.PadKey"),
		TEXT("Presses a key as a controller: OpenStance.Menu.PadKey <slate user, 0 or 1> <key name>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() < 2 || !FSlateApplication::IsInitialized())
			{
				UE_LOG(LogOpenStanceMenu, Warning, TEXT("OpenStance.Menu.PadKey needs a user index and a key name"));
				return;
			}
			const FKey Key(*Args[1]);
			const uint32 User = FCString::Atoi(*Args[0]);
			const FKeyEvent Event(Key, FModifierKeysState(), User, false, 0, 0);
			FSlateApplication::Get().ProcessKeyDownEvent(Event);
			FSlateApplication::Get().ProcessKeyUpEvent(Event);
		}));

	// Logs where the Versus screen's controllers are, for the same scripted checks
	FAutoConsoleCommandWithWorldAndArgs VersusStateCommand(
		TEXT("OpenStance.Menu.VersusState"),
		TEXT("Logs the Versus screen's step and each controller's side"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (const UOpenStanceMenuSubsystem* Menu = FindMenu(World))
			{
				const FOpenStanceMenuSession& S = Menu->GetSession();
				const auto SideName = [](bool bChosen, EOpenStanceSide Side) { return bChosen ? (Side == EOpenStanceSide::Chung ? TEXT("Chung") : TEXT("Hong")) : TEXT("middle"); };
				UE_LOG(LogOpenStanceMenu, Display, TEXT("Versus: stage %d, P1 %s%s, P2 %s %s%s, P3 %s %s, players choice %d, Chung %d, Hong %d"),
					static_cast<int32>(S.VersusStage), SideName(S.bSideChosen, S.PlayerSide), S.bPlayerOneReady ? TEXT(" ready") : TEXT(""),
					S.bPlayerTwoHere ? TEXT("here") : TEXT("absent"), SideName(S.bPlayerTwoSideChosen, S.PlayerTwoSide), S.bPlayerTwoReady ? TEXT(" ready") : TEXT(""),
					S.bPlayerThreeHere ? TEXT("here") : TEXT("absent"), SideName(S.bPlayerThreeSideChosen, S.PlayerThreeSide),
					Menu->GetChoiceIndex(EOpenStanceMenuScreen::Sparring, TEXT("Players"), 0), S.ChungFighter, S.HongFighter);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs BackScreenCommand(
		TEXT("OpenStance.Menu.Back"),
		TEXT("Goes back one menu screen, as the B button does"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UOpenStanceMenuSubsystem* Menu = FindMenu(World))
			{
				Menu->GoBack();
			}
		}));
}
