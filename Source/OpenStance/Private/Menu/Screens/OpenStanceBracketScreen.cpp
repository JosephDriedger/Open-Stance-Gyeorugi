#include "Menu/Screens/OpenStanceBracketScreen.h"

#include "Menu/OpenStanceMenuContent.h"
#include "Menu/OpenStanceMenuSubsystem.h"
#include "Menu/OpenStanceMenuTheme.h"
#include "Menu/OpenStanceTournament.h"
#include "Menu/Slate/SOpenStanceFrame.h"
#include "Menu/Slate/SOpenStanceItems.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"

using namespace OpenStanceMenu;
using namespace OpenStanceMenuWidgets;

namespace OpenStanceBracketView
{
	/** Pairings in the tallest column before the rows get smaller to fit (a 16 bracket's first round, half a 32 one). */
	constexpr int32 RoomyPairings = 4;

	const FOpenStanceFighterProfile* FindFighter(const FOpenStanceTournamentState& State, int32 Entrant)
	{
		const TArray<FOpenStanceFighterProfile>& Roster = OpenStanceMenuContent::GetRoster();
		return State.Entrants.IsValidIndex(Entrant) && Roster.IsValidIndex(State.Entrants[Entrant].Fighter) ? &Roster[State.Entrants[Entrant].Fighter] : nullptr;
	}

	FString GetEntrantName(const FOpenStanceTournamentState& State, int32 Entrant)
	{
		const FOpenStanceFighterProfile* Fighter = FindFighter(State, Entrant);
		return Fighter ? Fighter->Name : FString(TEXT("TBD"));
	}

	/** "Park" from "Min-jun Park", for the Next Match button. */
	FString GetSurname(const FOpenStanceTournamentState& State, int32 Entrant)
	{
		const FString Name = GetEntrantName(State, Entrant);
		int32 Space = INDEX_NONE;
		return Name.FindLastChar(TEXT(' '), Space) ? Name.Mid(Space + 1) : Name;
	}

	/** 1P or 2P for a local player's entrant, else empty. */
	FString GetPlayerTag(const FOpenStanceTournamentState& State, int32 Entrant)
	{
		return State.Entrants.IsValidIndex(Entrant) && State.Entrants[Entrant].IsPlayer() ? FString::Printf(TEXT("%dP"), State.Entrants[Entrant].Pad + 1)
			: FString();
	}

	TSharedRef<SWidget> MakeSlot(const FOpenStanceTournamentState& State, int32 Bout, bool bTop, bool bDense)
	{
		const FOpenStanceTournamentBout& Pairing = State.Bouts[Bout];
		const int32 Entrant = bTop ? Pairing.Top : Pairing.Bottom;
		const bool bWon = Pairing.IsDecided() && Pairing.Winner == Entrant;
		const bool bLost = Pairing.IsDecided() && Pairing.Winner != Entrant;
		const FString Score = Pairing.IsDecided() ? FString::FromInt(bTop ? Pairing.TopRounds : Pairing.BottomRounds) : FString(TEXT("—"));
		const FString Tag = GetPlayerTag(State, Entrant);
		const FLinearColor Ink = bLost || Entrant == INDEX_NONE ? Palette::Mute : Palette::Bone;
		const FTextSpec Spec{ EFont::BodyBold, bDense ? 0.95f : 1.15f };

		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
		if (!Tag.IsEmpty())
		{
			Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, U(0.5f), 0.0f)
			[
				SNew(SOpenStanceFrame)
				// A player knocked out keeps the tag, greyed
				.Fill(bLost ? Palette::Mute : Palette::Warn)
				.Padding(FMargin(U(0.35f), 0.0f))
				[
					MakeText(Tag, { EFont::Display, bDense ? 0.8f : 0.95f, 0.06f, true }, Palette::Ink)
				]
			];
		}
		Row->AddSlot().FillWidth(1.0f).VAlign(VAlign_Center)
		[
			MakeText(GetEntrantName(State, Entrant), Spec, Ink)
		];
		Row->AddSlot().AutoWidth().VAlign(VAlign_Center)
		[
			MakeText(Score, Spec, Ink)
		];
		return SNew(SOpenStanceFrame)
			.Fill(bWon ? Palette::Panel2 : Palette::Panel)
			.AccentColor(Palette::Line)
			.AccentEdge(bTop ? EOpenStanceFrameEdge::None : EOpenStanceFrameEdge::Top)
			.AccentThickness(1.5f)
			.Padding(bDense ? FMargin(U(0.7f), U(0.22f)) : FMargin(U(0.9f), U(0.5f)))
			[
				Row
			];
	}

	/** One round's column: its pairings from First, Count of them, spaced evenly as the prototype does. */
	TSharedRef<SWidget> MakeRound(const FOpenStanceTournamentState& State, int32 Round, int32 First, int32 Count, int32 Next, bool bDense)
	{
		TSharedRef<SVerticalBox> Column = SNew(SVerticalBox);
		Column->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, U(0.6f))
		[
			MakeText(OpenStanceTournament::GetRoundName(State.Size, Round), { EFont::Display, 1.1f, 0.16f, true },
				Round == OpenStanceTournament::GetCurrentRound(State) ? Palette::Warn : Palette::Mute)
		];
		for (int32 Bout = First; Bout < First + Count; ++Bout)
		{
			Column->AddSlot().FillHeight(1.0f).VAlign(VAlign_Center)
			[
				SNew(SOpenStanceFrame)
				.OutlineColor(Bout == Next ? Palette::Warn : FLinearColor::Transparent)
				.OutlineThickness(U(0.25f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						MakeSlot(State, Bout, true, bDense)
					]
					+ SVerticalBox::Slot().AutoHeight()
					[
						MakeSlot(State, Bout, false, bDense)
					]
				]
			];
		}
		return Column;
	}

	/** Every round of the bracket, or of one half of it (Half 0 or 1) with the final. */
	TSharedRef<SWidget> MakeRounds(const FOpenStanceTournamentState& State, int32 Half, int32 Next)
	{
		const int32 Rounds = OpenStanceTournament::GetRoundCount(State.Size);
		const int32 Tallest = OpenStanceTournament::GetBoutsInRound(State.Size, 0) / (Half == INDEX_NONE ? 1 : 2);
		const bool bDense = Tallest > RoomyPairings;
		TSharedRef<SHorizontalBox> Columns = SNew(SHorizontalBox);
		for (int32 Round = 0; Round < Rounds; ++Round)
		{
			int32 First = OpenStanceTournament::GetFirstBout(State.Size, Round);
			int32 Count = OpenStanceTournament::GetBoutsInRound(State.Size, Round);
			if (Half != INDEX_NONE && Count > 1)
			{
				Count /= 2;
				First += Half * Count;
			}
			Columns->AddSlot().FillWidth(1.0f).Padding(Round == 0 ? 0.0f : U(1.4f), 0.0f, 0.0f, 0.0f)
			[
				MakeRound(State, Round, First, Count, Next, bDense)
			];
		}
		return Columns;
	}
}

TSharedRef<SWidget> UOpenStanceBracketScreen::BuildContent()
{
	using namespace OpenStanceBracketView;
	UOpenStanceMenuSubsystem* Menu = GetMenu();
	const FOpenStanceTournamentState* Found = Menu ? Menu->GetTournament() : nullptr;
	if (!Found)
	{
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				Head(TEXT("Tournament"), TEXT("Bracket"))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, U(1.6f), 0.0f, 0.0f)
			[
				MakeText(TEXT("No tournament is under way."), { EFont::Body, 1.3f }, Palette::Mute)
			];
	}
	// The screen is rebuilt each time it opens, so a copy of the bracket is all it needs.
	const FOpenStanceTournamentState State = *Found;
	const int32 Next = OpenStanceTournament::GetNextPlayerBout(State);
	const int32 Champion = OpenStanceTournament::GetChampion(State);

	FString Label = TEXT("Continue");
	FString Status;
	FLinearColor StatusColor = Palette::Bone;
	if (Next != INDEX_NONE)
	{
		const FOpenStanceTournamentBout& Pairing = State.Bouts[Next];
		Label = FString::Printf(TEXT("Next Match: %s vs %s"), *GetSurname(State, Pairing.Top), *GetSurname(State, Pairing.Bottom));
		Status = FString::Printf(TEXT("%s  ·  %s in blue, %s in red"), *OpenStanceTournament::GetRoundName(State.Size, OpenStanceTournament::GetRoundOfBout(State.Size, Next)),
			*GetEntrantName(State, Pairing.Top), *GetEntrantName(State, Pairing.Bottom));
	}
	else if (Champion != INDEX_NONE)
	{
		const FOpenStanceFighterProfile* Winner = FindFighter(State, Champion);
		const FString Tag = GetPlayerTag(State, Champion);
		Label = TEXT("Finish");
		Status = FString::Printf(TEXT("Champion  ·  %s%s%s"), Tag.IsEmpty() ? TEXT("") : *Tag, Tag.IsEmpty() ? TEXT("") : TEXT(" "),
			Winner ? *FString::Printf(TEXT("%s, %s"), *Winner->Name, *Winner->CountryName) : TEXT("TBD"));
		StatusColor = Palette::Ok;
	}

	TSharedRef<SOpenStanceOption> Primary = SNew(SOpenStanceOption)
		.Label(Label)
		.Look(EOpenStanceOptionLook::Primary)
		.OnPressed(FSimpleDelegate::CreateWeakLambda(this, [this, Next, Champion]()
		{
			UOpenStanceMenuSubsystem* Owner = GetMenu();
			if (!Owner)
			{
				return;
			}
			if (Next != INDEX_NONE)
			{
				Owner->StartNextTournamentMatch();
			}
			else if (Champion != INDEX_NONE)
			{
				// The tournament is over: it leaves the profile and the player goes back to the main menu
				Owner->AbandonTournament();
				Owner->ReturnToMain();
			}
			else
			{
				Owner->ResumeTournament();
			}
		}));
	SetDefaultFocus(Primary);

	// A 32 bracket shows one half at a time; the others the whole bracket.
	TSharedRef<SWidget> Rounds = SNullWidget::NullWidget;
	if (State.Size >= 32)
	{
		TWeakObjectPtr<UOpenStanceBracketScreen> WeakThis(this);
		const auto ShowsHalf = [WeakThis](int32 Half)
		{
			return TAttribute<EVisibility>::CreateLambda([WeakThis, Half]()
			{
				const UOpenStanceBracketScreen* Screen = WeakThis.Get();
				const int32 Shown = Screen && Screen->GetMenu() ? Screen->GetMenu()->GetSession().BracketHalf : 0;
				return Shown == Half ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
			});
		};
		Rounds = SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SBox).Visibility(ShowsHalf(0))[MakeRounds(State, 0, Next)]
			]
			+ SOverlay::Slot()
			[
				SNew(SBox).Visibility(ShowsHalf(1))[MakeRounds(State, 1, Next)]
			];
	}
	else
	{
		Rounds = MakeRounds(State, INDEX_NONE, Next);
	}

	const FString Ruleset = State.Choices.FindRef(TEXT("Ruleset"));
	const FString Difficulty = State.Choices.FindRef(TEXT("Difficulty"));
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			Head(FString::Printf(TEXT("Tournament · %d Fighters · %s · AI %s"), State.Size, *Ruleset, *Difficulty), TEXT("Bracket"))
		]
		+ SVerticalBox::Slot().FillHeight(1.0f).Padding(0.0f, U(1.2f), 0.0f, 0.0f)
		[
			Rounds
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, U(1.2f), 0.0f, 0.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				Primary
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(U(1.6f), 0.0f, 0.0f, 0.0f)
			[
				MakeText(Status, { Champion != INDEX_NONE ? EFont::Display : EFont::BodyMedium, Champion != INDEX_NONE ? 1.8f : 1.2f, 0.02f, Champion != INDEX_NONE },
					StatusColor)
			]
		];
}

TArray<FOpenStanceHint> UOpenStanceBracketScreen::GetHints() const
{
	const UOpenStanceMenuSubsystem* Menu = GetMenu();
	const FOpenStanceTournamentState* State = Menu ? Menu->GetTournament() : nullptr;
	TArray<FOpenStanceHint> Hints =
	{
		{ TEXT("A"), EOpenStanceGlyphLook::A, State && OpenStanceTournament::IsFinished(*State) ? TEXT("Finish") : TEXT("Next Match") },
		{ TEXT("B"), EOpenStanceGlyphLook::B, TEXT("Main Menu") }
	};
	if (State && State->Size >= 32)
	{
		Hints.Add({ TEXT("LB"), EOpenStanceGlyphLook::Neutral, TEXT("Top Half") });
		Hints.Add({ TEXT("RB"), EOpenStanceGlyphLook::Neutral, TEXT("Bottom Half") });
	}
	return Hints;
}

void UOpenStanceBracketScreen::HandleBack()
{
	// The tournament stays in the profile: the main menu's Tournament tile resumes it
	if (UOpenStanceMenuSubsystem* Menu = GetMenu())
	{
		Menu->ReturnToMain();
	}
}

void UOpenStanceBracketScreen::HandleTabStep(int32 Direction)
{
	UOpenStanceMenuSubsystem* Menu = GetMenu();
	const FOpenStanceTournamentState* State = Menu ? Menu->GetTournament() : nullptr;
	if (State && State->Size >= 32)
	{
		Menu->GetSession().BracketHalf = Direction < 0 ? 0 : 1;
	}
}
