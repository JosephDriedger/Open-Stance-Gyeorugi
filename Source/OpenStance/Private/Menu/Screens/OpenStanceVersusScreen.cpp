#include "Menu/Screens/OpenStanceVersusScreen.h"

#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "InputCoreTypes.h"
#include "Menu/OpenStanceMenuContent.h"
#include "Menu/OpenStanceMenuSubsystem.h"
#include "Menu/OpenStanceMenuTheme.h"
#include "Menu/Slate/SOpenStanceArt.h"
#include "Menu/Slate/SOpenStanceFighterRender.h"
#include "Menu/Slate/SOpenStanceFrame.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"

using namespace OpenStanceMenu;
using namespace OpenStanceMenuWidgets;

namespace
{
	/** The Sparring "Players" choice the match reads (OpenStanceCombatDebugSubsystem): 0 is 1P vs AI, 1 is 1P vs 2P. */
	constexpr int32 TwoPlayerIndex = 1;

	/** Dark text on the bone-white boxes (the name being changed, READY, the side tag). */
	const FLinearColor InkText = Hex(0x0b1424);

	/** Where the fighters stand: the centre of each floor ring, as a fraction of the canvas width. */
	constexpr float FighterCentre = 0.27f;

	/** How far a controller marker moves off the middle when it takes a side. */
	constexpr float MarkerOffsetUnits = 5.2f;

	const TCHAR* ReadyLabels[] = { TEXT("Start Match"), TEXT("Match Settings"), TEXT("Change Fighters") };

	bool IsLeftKey(const FKey& Key)
	{
		return Key == EKeys::Gamepad_DPad_Left || Key == EKeys::Gamepad_LeftStick_Left || Key == EKeys::Left || Key == EKeys::A;
	}

	bool IsRightKey(const FKey& Key)
	{
		return Key == EKeys::Gamepad_DPad_Right || Key == EKeys::Gamepad_LeftStick_Right || Key == EKeys::Right || Key == EKeys::D;
	}

	bool IsUpKey(const FKey& Key)
	{
		return Key == EKeys::Gamepad_DPad_Up || Key == EKeys::Gamepad_LeftStick_Up || Key == EKeys::Up || Key == EKeys::W;
	}

	bool IsDownKey(const FKey& Key)
	{
		return Key == EKeys::Gamepad_DPad_Down || Key == EKeys::Gamepad_LeftStick_Down || Key == EKeys::Down || Key == EKeys::S;
	}

	bool IsConfirmKey(const FKey& Key)
	{
		return Key == EKeys::Gamepad_FaceButton_Bottom || Key == EKeys::Enter || Key == EKeys::SpaceBar;
	}

	bool VersusIsBackKey(const FKey& Key)
	{
		return Key == EKeys::Gamepad_FaceButton_Right || Key == EKeys::Escape || Key == EKeys::BackSpace;
	}

	bool IsRandomKey(const FKey& Key)
	{
		return Key == EKeys::Gamepad_FaceButton_Left || Key == EKeys::R;
	}

	bool VersusIsPreviousTabKey(const FKey& Key)
	{
		return Key == EKeys::Gamepad_LeftShoulder || Key == EKeys::Q || Key == EKeys::PageUp || Key == EKeys::LeftBracket;
	}

	bool VersusIsNextTabKey(const FKey& Key)
	{
		return Key == EKeys::Gamepad_RightShoulder || Key == EKeys::E || Key == EKeys::PageDown || Key == EKeys::RightBracket;
	}

	EOpenStanceSide OtherSide(EOpenStanceSide Side)
	{
		return Side == EOpenStanceSide::Chung ? EOpenStanceSide::Hong : EOpenStanceSide::Chung;
	}

	int32& FighterOf(FOpenStanceMenuSession& Session, EOpenStanceSide Side)
	{
		return Side == EOpenStanceSide::Chung ? Session.ChungFighter : Session.HongFighter;
	}

	FLinearColor SideLight(EOpenStanceSide Side)
	{
		return Side == EOpenStanceSide::Chung ? Hex(0x8cc4ff) : Hex(0xff9a9c);
	}

	bool& SideChosenFlag(FOpenStanceMenuSession& Session, int32 Player)
	{
		return Player == 0 ? Session.bSideChosen : Player == 1 ? Session.bPlayerTwoSideChosen : Session.bPlayerThreeSideChosen;
	}

	EOpenStanceSide& SideOf(FOpenStanceMenuSession& Session, int32 Player)
	{
		return Player == 0 ? Session.PlayerSide : Player == 1 ? Session.PlayerTwoSide : Session.PlayerThreeSide;
	}

	bool& ReadyFlag(FOpenStanceMenuSession& Session, int32 Player)
	{
		return Player == 0 ? Session.bPlayerOneReady : Session.bPlayerTwoReady;
	}

	void ClearReady(FOpenStanceMenuSession& Session)
	{
		Session.bPlayerOneReady = false;
		Session.bPlayerTwoReady = false;
	}
}

/**
 * Takes the pads' buttons before Slate routes them. In the menu only player 1 has a local player, so Slate has nowhere
 * to send a second or third pad's keys; reading every pad here also keeps player 1's pad working whatever has focus.
 */
class FOpenStanceVersusInput : public IInputProcessor
{
public:
	explicit FOpenStanceVersusInput(UOpenStanceVersusScreen* InScreen)
		: Screen(InScreen)
	{
	}

	virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override
	{
	}

	virtual bool HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override
	{
		// Slate user 0 is player 1 (the keyboard and first pad), user 1 the second pad and user 2 the third. The keyboard
		// still comes through the screen's own key handler.
		UOpenStanceVersusScreen* Target = Screen.Get();
		const uint32 User = InKeyEvent.GetUserIndex();
		if (!Target || User >= static_cast<uint32>(OpenStanceVersus::MaxPads) || !InKeyEvent.GetKey().IsGamepadKey() || !Target->IsTakingPadInput())
		{
			return false;
		}
		Target->HandlePlayerKey(static_cast<int32>(User), InKeyEvent.GetKey());
		return true;
	}

	virtual const TCHAR* GetDebugName() const override
	{
		return TEXT("OpenStanceVersusInput");
	}

private:
	TWeakObjectPtr<UOpenStanceVersusScreen> Screen;
};

// Rules

namespace OpenStanceVersus
{
	bool IsOfficialMode(const FOpenStanceMenuSession& Session)
	{
		return Session.Mode == EOpenStanceMatchMode::Referee || Session.Mode == EOpenStanceMatchMode::Spectator;
	}

	int32 GetPadLimit(const FOpenStanceMenuSession& Session)
	{
		// The official and both fighters; two fighters in Sparring; one or two players entering a Tournament bracket
		return IsOfficialMode(Session) ? 3
			: Session.Mode == EOpenStanceMatchMode::Sparring || Session.Mode == EOpenStanceMatchMode::Tournament ? 2 : 1;
	}

	bool IsPlayerHere(const FOpenStanceMenuSession& Session, int32 Player)
	{
		if (Player >= GetPadLimit(Session))
		{
			return false;
		}
		return Player == 0 || (Player == 1 && Session.bPlayerTwoHere) || (Player == 2 && Session.bPlayerThreeHere);
	}

	TOptional<EOpenStanceSide> GetHeldSide(const FOpenStanceMenuSession& Session, int32 Player)
	{
		if (!IsPlayerHere(Session, Player))
		{
			return {};
		}
		FOpenStanceMenuSession& Mutable = const_cast<FOpenStanceMenuSession&>(Session);
		return SideChosenFlag(Mutable, Player) ? TOptional<EOpenStanceSide>(SideOf(Mutable, Player)) : TOptional<EOpenStanceSide>();
	}

	int32 GetSideHolder(const FOpenStanceMenuSession& Session, EOpenStanceSide Side)
	{
		for (int32 Player = 0; Player < MaxPads; ++Player)
		{
			const TOptional<EOpenStanceSide> Held = GetHeldSide(Session, Player);
			if (Held.IsSet() && Held.GetValue() == Side)
			{
				return Player;
			}
		}
		return INDEX_NONE;
	}

	int32 GetOfficial(const FOpenStanceMenuSession& Session)
	{
		if (!IsOfficialMode(Session))
		{
			return INDEX_NONE;
		}
		// The one controller left in the middle; none, or more than one, and there is no official yet
		int32 Official = INDEX_NONE;
		for (int32 Player = 0; Player < MaxPads; ++Player)
		{
			if (IsPlayerHere(Session, Player) && !GetHeldSide(Session, Player).IsSet())
			{
				if (Official != INDEX_NONE)
				{
					return INDEX_NONE;
				}
				Official = Player;
			}
		}
		return Official;
	}

	bool IsTwoPlayer(const FOpenStanceMenuSession& Session)
	{
		return (Session.Mode == EOpenStanceMatchMode::Sparring || Session.Mode == EOpenStanceMatchMode::Tournament) && GetHeldSide(Session, 1).IsSet();
	}

	/** A Tournament's side nobody holds: the AI field, not one opponent, so there is no fighter to pick for it. */
	bool IsFieldSide(const FOpenStanceMenuSession& Session, EOpenStanceSide Side)
	{
		return Session.Mode == EOpenStanceMatchMode::Tournament && Session.bSideChosen && GetSideHolder(Session, Side) == INDEX_NONE;
	}

	bool HasAIOpponent(const FOpenStanceMenuSession& Session)
	{
		return !IsOfficialMode(Session) && Session.bSideChosen && !IsTwoPlayer(Session);
	}

	int32 GetPlayersChoice(const FOpenStanceMenuSession& Session)
	{
		return IsTwoPlayer(Session) ? TwoPlayerIndex : 0;
	}

	FPadAssignment GetPadAssignment(const FOpenStanceMenuSession& Session)
	{
		// Slate user, local player controller id and pad number line up: player 1 is controller 0, and so on
		FPadAssignment Pads;
		if (IsOfficialMode(Session))
		{
			const int32 Official = GetOfficial(Session);
			Pads.Official = Official == INDEX_NONE ? 0 : Official;
			Pads.Chung = GetSideHolder(Session, EOpenStanceSide::Chung);
			Pads.Hong = GetSideHolder(Session, EOpenStanceSide::Hong);
		}
		return Pads;
	}

	bool IsMenuPlayer(const FOpenStanceMenuSession& Session, int32 Player)
	{
		// Who picks fighters and works the Ready menu: the official, both players in 1P vs 2P, otherwise player 1
		if (IsOfficialMode(Session))
		{
			return Player == GetOfficial(Session);
		}
		return Player == 0 || (Player == 1 && IsTwoPlayer(Session));
	}

	void SetPlayerHere(FOpenStanceMenuSession& Session, int32 Player, bool bHere)
	{
		if (Player <= 0 || Player >= MaxPads)
		{
			return;
		}
		bHere = bHere && Player < GetPadLimit(Session);
		bool& bFlag = Player == 1 ? Session.bPlayerTwoHere : Session.bPlayerThreeHere;
		if (bFlag == bHere)
		{
			return;
		}
		// Losing a pad that played a part (a fighter, the official, a 1P vs 2P player) goes back to Select Sides
		const bool bMattered = GetHeldSide(Session, Player).IsSet() || GetOfficial(Session) == Player;
		bFlag = bHere;
		if (!bHere)
		{
			SideChosenFlag(Session, Player) = false;
			if (Player == 1)
			{
				Session.bPlayerTwoReady = false;
			}
			if (bMattered && Session.VersusStage != EOpenStanceVersusStage::Sides)
			{
				ClearReady(Session);
				Session.VersusStage = EOpenStanceVersusStage::Sides;
			}
		}
	}

	bool CanMove(const FOpenStanceMenuSession& Session, int32 Player, int32 Direction)
	{
		if (Session.VersusStage != EOpenStanceVersusStage::Sides || Direction == 0 || !IsPlayerHere(Session, Player))
		{
			return false;
		}
		const EOpenStanceSide Towards = Direction < 0 ? EOpenStanceSide::Chung : EOpenStanceSide::Hong;
		const TOptional<EOpenStanceSide> Held = GetHeldSide(Session, Player);
		if (Held.IsSet())
		{
			// From a side, only back towards the middle
			return Held.GetValue() != Towards;
		}
		return GetSideHolder(Session, Towards) == INDEX_NONE;
	}

	void MoveController(FOpenStanceMenuSession& Session, int32 Player, int32 Direction)
	{
		if (!CanMove(Session, Player, Direction))
		{
			return;
		}
		if (GetHeldSide(Session, Player).IsSet())
		{
			SideChosenFlag(Session, Player) = false;
		}
		else
		{
			SideOf(Session, Player) = Direction < 0 ? EOpenStanceSide::Chung : EOpenStanceSide::Hong;
			SideChosenFlag(Session, Player) = true;
		}
	}

	bool CanLeaveSides(const FOpenStanceMenuSession& Session)
	{
		// Referee and Spectator need exactly one controller in the middle; the other modes need player 1 on a side
		return IsOfficialMode(Session) ? GetOfficial(Session) != INDEX_NONE : Session.bSideChosen;
	}

	bool Advance(FOpenStanceMenuSession& Session, int32 Player)
	{
		if (!IsPlayerHere(Session, Player))
		{
			return false;
		}
		if (Session.VersusStage == EOpenStanceVersusStage::Sides)
		{
			if (!CanLeaveSides(Session))
			{
				return false;
			}
			ClearReady(Session);
			Session.VersusStage = EOpenStanceVersusStage::PickYours;
			return true;
		}
		if (!IsMenuPlayer(Session, Player))
		{
			return false;
		}
		switch (Session.VersusStage)
		{
		case EOpenStanceVersusStage::PickYours:
			if (!IsTwoPlayer(Session))
			{
				// Alone (or the official): this fighter, then the other side's; a Tournament's opponents come from the bracket
				Session.bPlayerOneReady = true;
				Session.VersusStage = Session.Mode == EOpenStanceMatchMode::Tournament ? EOpenStanceVersusStage::Ready : EOpenStanceVersusStage::PickOpponent;
				Session.VersusMenuIndex = 0;
				return true;
			}
			if (ReadyFlag(Session, Player))
			{
				return false;
			}
			ReadyFlag(Session, Player) = true;
			if (Session.bPlayerOneReady && Session.bPlayerTwoReady)
			{
				Session.VersusStage = EOpenStanceVersusStage::Ready;
				Session.VersusMenuIndex = 0;
			}
			return true;
		case EOpenStanceVersusStage::PickOpponent:
			Session.VersusStage = EOpenStanceVersusStage::Ready;
			Session.VersusMenuIndex = 0;
			return true;
		default:
			return false;
		}
	}

	EBackResult Retreat(FOpenStanceMenuSession& Session, int32 Player)
	{
		if (!IsPlayerHere(Session, Player))
		{
			return EBackResult::Ignored;
		}
		if (Session.VersusStage == EOpenStanceVersusStage::Sides)
		{
			// Player 1's B leaves the screen; the other pads step off their side
			if (Player == 0)
			{
				return EBackResult::LeaveScreen;
			}
			if (GetHeldSide(Session, Player).IsSet())
			{
				SideChosenFlag(Session, Player) = false;
				return EBackResult::Stepped;
			}
			return EBackResult::Ignored;
		}
		if (!IsMenuPlayer(Session, Player))
		{
			return EBackResult::Ignored;
		}
		const bool bTwoPlayer = IsTwoPlayer(Session);
		switch (Session.VersusStage)
		{
		case EOpenStanceVersusStage::PickYours:
			if (bTwoPlayer && ReadyFlag(Session, Player))
			{
				ReadyFlag(Session, Player) = false;
				return EBackResult::Stepped;
			}
			ClearReady(Session);
			Session.VersusStage = EOpenStanceVersusStage::Sides;
			return EBackResult::Stepped;
		case EOpenStanceVersusStage::PickOpponent:
			Session.bPlayerOneReady = false;
			Session.VersusStage = EOpenStanceVersusStage::PickYours;
			return EBackResult::Stepped;
		case EOpenStanceVersusStage::Ready:
			if (bTwoPlayer)
			{
				// Whoever pressed B unlocks their pick; the other stays locked in
				Session.VersusStage = EOpenStanceVersusStage::PickYours;
				ReadyFlag(Session, Player) = false;
			}
			else if (Session.Mode == EOpenStanceMatchMode::Tournament)
			{
				Session.bPlayerOneReady = false;
				Session.VersusStage = EOpenStanceVersusStage::PickYours;
			}
			else
			{
				Session.VersusStage = EOpenStanceVersusStage::PickOpponent;
			}
			return EBackResult::Stepped;
		default:
			return EBackResult::Ignored;
		}
	}

	TOptional<EOpenStanceSide> GetEditingSide(const FOpenStanceMenuSession& Session, int32 Player)
	{
		if (!IsMenuPlayer(Session, Player))
		{
			return {};
		}
		if (IsTwoPlayer(Session))
		{
			// Each player changes their own fighter until they lock in
			const bool bReady = Player == 0 ? Session.bPlayerOneReady : Session.bPlayerTwoReady;
			if (Session.VersusStage == EOpenStanceVersusStage::PickYours && !bReady)
			{
				return GetHeldSide(Session, Player);
			}
			return {};
		}
		// The official picks Chung then Hong; alone, you pick yours then the opponent's
		const EOpenStanceSide First = IsOfficialMode(Session) ? EOpenStanceSide::Chung : Session.PlayerSide;
		if (Session.VersusStage == EOpenStanceVersusStage::PickYours)
		{
			return First;
		}
		if (Session.VersusStage == EOpenStanceVersusStage::PickOpponent)
		{
			return OtherSide(First);
		}
		return {};
	}

	bool IsSideReady(const FOpenStanceMenuSession& Session, EOpenStanceSide Side)
	{
		if (IsTwoPlayer(Session))
		{
			const bool bPlayerOnesSide = Session.PlayerSide == Side;
			return Session.VersusStage == EOpenStanceVersusStage::PickYours && (bPlayerOnesSide ? Session.bPlayerOneReady : Session.bPlayerTwoReady);
		}
		const EOpenStanceSide First = IsOfficialMode(Session) ? EOpenStanceSide::Chung : Session.PlayerSide;
		return Session.VersusStage == EOpenStanceVersusStage::PickOpponent && Side == First;
	}

	void StepFighter(FOpenStanceMenuSession& Session, EOpenStanceSide Side, int32 Direction)
	{
		const TArray<int32> Indices = OpenStanceMenuContent::GetRosterIndices(Session.Category);
		const int32 Count = Indices.Num();
		if (Count < 2 || Direction == 0)
		{
			return;
		}
		int32& Picked = FighterOf(Session, Side);
		// The AI field's side holds no pick of its own
		const int32 Taken = IsFieldSide(Session, OtherSide(Side)) ? INDEX_NONE : FighterOf(Session, OtherSide(Side));
		int32 Position = FMath::Max(Indices.IndexOfByKey(Picked), 0);
		do
		{
			Position = (Position + (Direction < 0 ? -1 : 1) + Count) % Count;
		}
		while (Indices[Position] == Taken);
		Picked = Indices[Position];
	}

	void RandomFighter(FOpenStanceMenuSession& Session, EOpenStanceSide Side)
	{
		TArray<int32> Indices = OpenStanceMenuContent::GetRosterIndices(Session.Category);
		if (!IsFieldSide(Session, OtherSide(Side)))
		{
			Indices.Remove(FighterOf(Session, OtherSide(Side)));
		}
		if (!Indices.IsEmpty())
		{
			FighterOf(Session, Side) = Indices[FMath::RandRange(0, Indices.Num() - 1)];
		}
	}

	bool SetCategory(FOpenStanceMenuSession& Session, EOpenStanceSex Sex)
	{
		// Chung and Hong always come from the same roster, so switching it re-picks both: only before anyone locks in
		const TArray<int32> Indices = OpenStanceMenuContent::GetRosterIndices(Sex);
		if (Session.VersusStage != EOpenStanceVersusStage::PickYours || Session.bPlayerOneReady || Session.bPlayerTwoReady
			|| Session.Category == Sex || Indices.Num() < 2)
		{
			return false;
		}
		Session.Category = Sex;
		FighterOf(Session, Session.PlayerSide) = Indices[0];
		FighterOf(Session, OtherSide(Session.PlayerSide)) = Indices[1];
		return true;
	}

	bool IsSideLit(const FOpenStanceMenuSession& Session, EOpenStanceSide Side)
	{
		if (IsFieldSide(Session, Side))
		{
			return false;
		}
		return Session.VersusStage != EOpenStanceVersusStage::Sides || GetSideHolder(Session, Side) != INDEX_NONE;
	}
}

// Screen

UOpenStanceVersusScreen::UOpenStanceVersusScreen(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// Nothing here takes menu focus: the screen reads its keys itself, like the match HUD.
	SetIsFocusable(true);
}

void UOpenStanceVersusScreen::NativeConstruct()
{
	Super::NativeConstruct();

	if (UOpenStanceMenuSubsystem* Menu = GetMenu())
	{
		// Pads already plugged in show up straight away. With the keyboard and first pad, player 1 is one platform user;
		// the second and third pads are users 1 and 2.
		TArray<FPlatformUserId> Users;
		IPlatformInputDeviceMapper::Get().GetAllActiveUsers(Users);
		for (const FPlatformUserId& User : Users)
		{
			OpenStanceVersus::SetPlayerHere(Menu->GetSession(), User.GetInternalId(), true);
		}
		SyncPlayers();
	}

	if (FSlateApplication::IsInitialized() && !PadInput.IsValid())
	{
		PadInput = MakeShared<FOpenStanceVersusInput>(this);
		FSlateApplication::Get().RegisterInputPreProcessor(PadInput);
	}
	if (!DeviceConnectionHandle.IsValid())
	{
		DeviceConnectionHandle = IPlatformInputDeviceMapper::Get().GetOnInputDeviceConnectionChange().AddUObject(this, &UOpenStanceVersusScreen::HandleDeviceConnection);
	}
}

void UOpenStanceVersusScreen::NativeDestruct()
{
	if (PadInput.IsValid() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().UnregisterInputPreProcessor(PadInput);
	}
	PadInput.Reset();
	if (DeviceConnectionHandle.IsValid())
	{
		IPlatformInputDeviceMapper::Get().GetOnInputDeviceConnectionChange().Remove(DeviceConnectionHandle);
		DeviceConnectionHandle.Reset();
	}
	Super::NativeDestruct();
}

void UOpenStanceVersusScreen::HandleDeviceConnection(EInputDeviceConnectionState NewState, FPlatformUserId User, FInputDeviceId Device)
{
	UOpenStanceMenuSubsystem* Menu = GetMenu();
	if (!Menu)
	{
		return;
	}
	// Plugging in a pad brings its marker into the middle; unplugging hands its side back (to the AI, or to nobody)
	OpenStanceVersus::SetPlayerHere(Menu->GetSession(), User.GetInternalId(), NewState == EInputDeviceConnectionState::Connected);
	SyncPlayers();
}

bool UOpenStanceVersusScreen::IsTakingPadInput() const
{
	// Only while this is the screen on show and no dialog sits over it
	const UOpenStanceMenuSubsystem* Menu = GetMenu();
	return Menu && Menu->GetActiveScreen() == this && !Menu->IsDialogOpen();
}

EOpenStanceVersusStage UOpenStanceVersusScreen::GetStage() const
{
	const UOpenStanceMenuSubsystem* Menu = GetMenu();
	return Menu ? Menu->GetSession().VersusStage : EOpenStanceVersusStage::Sides;
}

bool UOpenStanceVersusScreen::IsTwoPlayer() const
{
	const UOpenStanceMenuSubsystem* Menu = GetMenu();
	return Menu && OpenStanceVersus::IsTwoPlayer(Menu->GetSession());
}

bool UOpenStanceVersusScreen::IsOfficialMode() const
{
	const UOpenStanceMenuSubsystem* Menu = GetMenu();
	return Menu && OpenStanceVersus::IsOfficialMode(Menu->GetSession());
}

void UOpenStanceVersusScreen::SyncPlayers()
{
	if (UOpenStanceMenuSubsystem* Menu = GetMenu())
	{
		Menu->SetChoiceIndex(EOpenStanceMenuScreen::Sparring, TEXT("Players"), OpenStanceVersus::GetPlayersChoice(Menu->GetSession()));
	}
}

EOpenStanceMenuScreen UOpenStanceVersusScreen::GetSettingsScreen() const
{
	const UOpenStanceMenuSubsystem* Menu = GetMenu();
	switch (Menu ? Menu->GetSession().Mode : EOpenStanceMatchMode::Sparring)
	{
	case EOpenStanceMatchMode::Tournament:
		return EOpenStanceMenuScreen::Tournament;
	case EOpenStanceMatchMode::Referee:
		return EOpenStanceMenuScreen::RefereeSetup;
	case EOpenStanceMatchMode::Spectator:
		return EOpenStanceMenuScreen::SpectatorSetup;
	default:
		return EOpenStanceMenuScreen::Sparring;
	}
}

FString UOpenStanceVersusScreen::GetModeName() const
{
	switch (GetSettingsScreen())
	{
	case EOpenStanceMenuScreen::Tournament:
		return TEXT("Tournament");
	case EOpenStanceMenuScreen::RefereeSetup:
		return TEXT("Referee Mode");
	case EOpenStanceMenuScreen::SpectatorSetup:
		return TEXT("Spectator Mode");
	default:
		return TEXT("Sparring");
	}
}

FString UOpenStanceVersusScreen::GetOfficialName() const
{
	return GetSettingsScreen() == EOpenStanceMenuScreen::RefereeSetup ? TEXT("Referee") : TEXT("Spectator");
}

FOpenStanceFighterProfile UOpenStanceVersusScreen::GetFighter(EOpenStanceSide Side) const
{
	const TArray<FOpenStanceFighterProfile>& Roster = OpenStanceMenuContent::GetRoster();
	const UOpenStanceMenuSubsystem* Menu = GetMenu();
	if (Menu && OpenStanceVersus::IsFieldSide(Menu->GetSession(), Side))
	{
		// The rest of the bracket: AI fighters from the roster, at the setup's level
		FOpenStanceFighterProfile Field;
		const int32 Size = FCString::Atoi(*Menu->BuildMatchSetup().Choices.FindRef(TEXT("BracketSize")));
		Field.Name = TEXT("The Field");
		Field.CountryName = FString::Printf(TEXT("%d AI Fighters"), FMath::Max(Size, 8) - 1);
		return Field;
	}
	const int32 Index = Menu ? (Side == EOpenStanceSide::Chung ? Menu->GetSession().ChungFighter : Menu->GetSession().HongFighter) : 0;
	return Roster.IsValidIndex(Index) ? Roster[Index] : FOpenStanceFighterProfile();
}

FString UOpenStanceVersusScreen::GetRole(EOpenStanceSide Side) const
{
	const UOpenStanceMenuSubsystem* Menu = GetMenu();
	if (!Menu)
	{
		return FString();
	}
	const FOpenStanceMenuSession& Session = Menu->GetSession();
	const int32 Holder = OpenStanceVersus::GetSideHolder(Session, Side);
	if (OpenStanceVersus::IsOfficialMode(Session))
	{
		// A fighter with no controller is played by the AI (GDD 11.1)
		return Holder == INDEX_NONE ? FString(TEXT("AI")) : FString::Printf(TEXT("P%d"), Holder + 1);
	}
	if (Holder != INDEX_NONE)
	{
		return OpenStanceVersus::IsTwoPlayer(Session) ? FString::Printf(TEXT("P%d"), Holder + 1) : FString(TEXT("You"));
	}
	// The side nobody holds goes to the AI once player 1 has a side
	return Session.bSideChosen ? TEXT("AI") : FString();
}

TArray<TPair<FString, FString>> UOpenStanceVersusScreen::GetSettingsSummary() const
{
	TArray<TPair<FString, FString>> Summary;
	const UOpenStanceMenuSubsystem* Menu = GetMenu();
	const EOpenStanceMenuScreen SettingsScreen = GetSettingsScreen();
	const OpenStanceMenuContent::FSetupDefinition* Definition = OpenStanceMenuContent::FindSetup(SettingsScreen);
	if (!Menu || !Definition)
	{
		return Summary;
	}

	const auto Value = [Menu, Definition, SettingsScreen](FName RowId)
	{
		for (const OpenStanceMenuContent::FChoiceRow& Row : Definition->Rows)
		{
			if (Row.Id == RowId)
			{
				const int32 Index = Menu->GetChoiceIndex(SettingsScreen, Row.Id, Row.DefaultIndex);
				return Row.Values.IsValidIndex(Index) ? Row.Values[Index] : FString();
			}
		}
		return FString();
	};

	if (IsOfficialMode())
	{
		// Who has which controller, then the settings
		const OpenStanceVersus::FPadAssignment Pads = OpenStanceVersus::GetPadAssignment(Menu->GetSession());
		const auto PadName = [](int32 Pad) { return Pad == INDEX_NONE ? FString(TEXT("AI")) : FString::Printf(TEXT("P%d"), Pad + 1); };
		Summary.Add({ GetOfficialName(), PadName(Pads.Official) });
		Summary.Add({ TEXT("Chung"), PadName(Pads.Chung) });
		Summary.Add({ TEXT("Hong"), PadName(Pads.Hong) });
		Summary.Add({ TEXT("Camera"), Value(TEXT("Camera")) });
		Summary.Add({ TEXT("Ruleset"), Value(TEXT("Ruleset")) });
		Summary.Add({ TEXT("Arena"), Value(TEXT("Arena")) });
		return Summary;
	}

	if (SettingsScreen == EOpenStanceMenuScreen::Tournament)
	{
		// The players enter; the AI fills the rest of the bracket
		const int32 Players = IsTwoPlayer() ? 2 : 1;
		Summary.Add({ TEXT("Bracket"), Value(TEXT("BracketSize")) + TEXT(" Fighters") });
		Summary.Add({ TEXT("Players"), FString::Printf(TEXT("%s + %d AI"), Players == 2 ? TEXT("1P, 2P") : TEXT("1P"),
			FCString::Atoi(*Value(TEXT("BracketSize"))) - Players) });
	}
	else
	{
		Summary.Add({ TEXT("Players"), IsTwoPlayer() ? TEXT("1P vs 2P") : TEXT("1P vs AI") });
	}
	Summary.Add({ TEXT("Ruleset"), Value(TEXT("Ruleset")) });
	if (SettingsScreen == EOpenStanceMenuScreen::Sparring)
	{
		Summary.Add({ TEXT("Rounds"), FString::Printf(TEXT("%s · %s"), *Value(TEXT("Rounds")), *Value(TEXT("RoundLength"))) });
	}
	if (!IsTwoPlayer() || SettingsScreen == EOpenStanceMenuScreen::Tournament)
	{
		Summary.Add({ TEXT("AI"), Value(TEXT("Difficulty")) });
	}
	Summary.Add({ TEXT("Arena"), Value(TEXT("Arena")) });
	return Summary;
}

void UOpenStanceVersusScreen::ActivateReadyItem()
{
	UOpenStanceMenuSubsystem* Menu = GetMenu();
	if (!Menu)
	{
		return;
	}
	SyncPlayers();
	switch (static_cast<OpenStanceVersus::EReadyItem>(Menu->GetSession().VersusMenuIndex))
	{
	case OpenStanceVersus::EReadyItem::StartMatch:
		if (Menu->GetSession().Mode == EOpenStanceMatchMode::Tournament)
		{
			// The bracket is drawn from these picks; its first pairing starts from the bracket view
			Menu->StartTournament();
		}
		else
		{
			Menu->StartMatch();
		}
		break;
	case OpenStanceVersus::EReadyItem::MatchSettings:
		Menu->ShowScreen(GetSettingsScreen());
		break;
	case OpenStanceVersus::EReadyItem::ChangeFighters:
		Menu->GetSession().VersusStage = EOpenStanceVersusStage::PickYours;
		Menu->GetSession().bPlayerOneReady = false;
		Menu->GetSession().bPlayerTwoReady = false;
		break;
	default:
		break;
	}
}

void UOpenStanceVersusScreen::HandleBack()
{
	HandlePlayerKey(0, EKeys::Gamepad_FaceButton_Right);
}

void UOpenStanceVersusScreen::HandleTabStep(int32 Direction)
{
	HandlePlayerKey(0, Direction < 0 ? EKeys::Gamepad_LeftShoulder : EKeys::Gamepad_RightShoulder);
}

bool UOpenStanceVersusScreen::HandlePlayerKey(int32 Player, const FKey& Key)
{
	UOpenStanceMenuSubsystem* Menu = GetMenu();
	if (!Menu || Player < 0 || Player >= OpenStanceVersus::MaxPads)
	{
		return false;
	}

	FOpenStanceMenuSession& Session = Menu->GetSession();
	if (Player > 0)
	{
		// Pressing anything on another pad brings it in, as plugging it in does (where the mode has room for it)
		OpenStanceVersus::SetPlayerHere(Session, Player, true);
		if (!OpenStanceVersus::IsPlayerHere(Session, Player))
		{
			return false;
		}
	}

	const TOptional<EOpenStanceSide> Editing = OpenStanceVersus::GetEditingSide(Session, Player);
	const int32 Count = static_cast<int32>(OpenStanceVersus::EReadyItem::Count);
	const bool bMenuUser = OpenStanceVersus::IsMenuPlayer(Session, Player);
	bool bUsed = true;

	if (IsLeftKey(Key) || IsRightKey(Key))
	{
		OpenStanceVersus::MoveController(Session, Player, IsLeftKey(Key) ? -1 : 1);
	}
	else if (IsUpKey(Key) || IsDownKey(Key))
	{
		const int32 Direction = IsUpKey(Key) ? -1 : 1;
		if (Editing.IsSet())
		{
			OpenStanceVersus::StepFighter(Session, Editing.GetValue(), Direction);
		}
		else if (Session.VersusStage == EOpenStanceVersusStage::Ready && bMenuUser)
		{
			Session.VersusMenuIndex = (Session.VersusMenuIndex + Direction + Count) % Count;
		}
	}
	else if (IsConfirmKey(Key))
	{
		if (Session.VersusStage == EOpenStanceVersusStage::Ready)
		{
			if (bMenuUser)
			{
				ActivateReadyItem();
				return true;
			}
		}
		else
		{
			OpenStanceVersus::Advance(Session, Player);
		}
	}
	else if (VersusIsBackKey(Key))
	{
		if (OpenStanceVersus::Retreat(Session, Player) == OpenStanceVersus::EBackResult::LeaveScreen)
		{
			Super::HandleBack();
			return true;
		}
	}
	else if (IsRandomKey(Key) && Editing.IsSet())
	{
		OpenStanceVersus::RandomFighter(Session, Editing.GetValue());
	}
	else if ((VersusIsPreviousTabKey(Key) || VersusIsNextTabKey(Key)) && Editing.IsSet())
	{
		OpenStanceVersus::SetCategory(Session, VersusIsPreviousTabKey(Key) ? EOpenStanceSex::Male : EOpenStanceSex::Female);
	}
	else
	{
		bUsed = false;
	}
	SyncPlayers();
	return bUsed;
}

FReply UOpenStanceVersusScreen::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	// The keyboard (player 1). The pads come through FOpenStanceVersusInput before this.
	if (InKeyEvent.GetUserIndex() == 0 && HandlePlayerKey(0, InKeyEvent.GetKey()))
	{
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

TArray<FOpenStanceHint> UOpenStanceVersusScreen::GetHints() const
{
	// The hints change with the step, so the screen draws its own bar (BuildHintBar) instead of the base's fixed one
	return {};
}

FMargin UOpenStanceVersusScreen::GetContentPadding() const
{
	// The stage fills the whole canvas; each part places itself
	return FMargin(0.0f);
}

TSharedRef<SWidget> UOpenStanceVersusScreen::BuildBackground()
{
	return SNew(SBorder)
		.BorderImage(Brushes::White())
		.BorderBackgroundColor(Hex(0x04070e))
		.Padding(0.0f);
}

TSharedRef<SWidget> UOpenStanceVersusScreen::BuildFighter(EOpenStanceSide Side)
{
	const bool bChung = Side == EOpenStanceSide::Chung;
	TWeakObjectPtr<UOpenStanceVersusScreen> WeakThis(this);
	const auto Fighter = [WeakThis, Side]()
	{
		const UOpenStanceVersusScreen* Screen = WeakThis.Get();
		return Screen ? Screen->GetFighter(Side) : FOpenStanceFighterProfile();
	};

	// Feet on the floor ring (80% down), centred on it
	const float Width = U(26.0f);
	const float Height = U(36.0f);
	const float Inset = DesignWidth * FighterCentre - Width * 0.5f;
	return SNew(SBox)
		.HAlign(bChung ? HAlign_Left : HAlign_Right)
		.VAlign(VAlign_Top)
		.Padding(FMargin(bChung ? Inset : 0.0f, DesignHeight * 0.80f - Height, bChung ? 0.0f : Inset, 0.0f))
		[
			SNew(SBox)
			.WidthOverride(Width)
			.HeightOverride(Height)
			.Visibility_Lambda([WeakThis, Side]()
			{
				const UOpenStanceVersusScreen* Screen = WeakThis.Get();
				const UOpenStanceMenuSubsystem* Menu = Screen ? Screen->GetMenu() : nullptr;
				const bool bLit = Menu && OpenStanceVersus::IsSideLit(Menu->GetSession(), Side);
				return bLit ? EVisibility::HitTestInvisible : EVisibility::Hidden;
			})
			[
				// The fighter's body build in the sparring stance; the silhouette if it cannot render
				SNew(SOpenStanceFighterRender)
				.BodyType_Lambda([Fighter]() { return Fighter().BodyType; })
				.Sex_Lambda([Fighter]() { return Fighter().Sex; })
				.PortraitKey_Lambda([Fighter]() { return OpenStanceMenuContent::GetPortraitKey(Fighter()); })
				.FaceLeft(!bChung)
				.World(GetWorld())
				.Fallback()
				[
					SNew(SOpenStanceFighterFigure)
					.BodyColor(bChung ? Palette::Chung : Palette::Hong)
					.TrimColor(bChung ? Palette::ChungDark : Palette::HongDark)
					.GearOn(true)
					.Mirrored(!bChung)
					.Sex_Lambda([Fighter]() { return Fighter().Sex; })
				]
			]
		];
}

TSharedRef<SWidget> UOpenStanceVersusScreen::BuildSideBlock(EOpenStanceSide Side)
{
	const bool bChung = Side == EOpenStanceSide::Chung;
	TWeakObjectPtr<UOpenStanceVersusScreen> WeakThis(this);
	const auto Fighter = [WeakThis, Side]()
	{
		const UOpenStanceVersusScreen* Screen = WeakThis.Get();
		return Screen ? Screen->GetFighter(Side) : FOpenStanceFighterProfile();
	};
	const auto IsEditing = [WeakThis, Side]()
	{
		const UOpenStanceVersusScreen* Screen = WeakThis.Get();
		const UOpenStanceMenuSubsystem* Menu = Screen ? Screen->GetMenu() : nullptr;
		if (!Menu)
		{
			return false;
		}
		// Either controller may be changing this side's fighter (both at once with two players)
		for (int32 Player = 0; Player < 2; ++Player)
		{
			const TOptional<EOpenStanceSide> Editing = OpenStanceVersus::GetEditingSide(Menu->GetSession(), Player);
			if (Editing.IsSet() && Editing.GetValue() == Side)
			{
				return true;
			}
		}
		return false;
	};
	const auto IsReady = [WeakThis, Side]()
	{
		// A locked-in pick; on the Ready step the menu replaces these blocks
		const UOpenStanceVersusScreen* Screen = WeakThis.Get();
		const UOpenStanceMenuSubsystem* Menu = Screen ? Screen->GetMenu() : nullptr;
		return Menu && OpenStanceVersus::IsSideReady(Menu->GetSession(), Side);
	};
	const EHorizontalAlignment Align = bChung ? HAlign_Left : HAlign_Right;

	// The up-and-down marker on the name being changed, on the screen-edge side of it
	const TSharedRef<SWidget> Arrows = SNew(SBox)
		.Visibility_Lambda([IsEditing]() { return IsEditing() ? EVisibility::Visible : EVisibility::Collapsed; })
		.VAlign(VAlign_Center)
		.Padding(bChung ? FMargin(0.0f, 0.0f, U(0.8f), 0.0f) : FMargin(U(0.8f), 0.0f, 0.0f, 0.0f))
		[
			MakeText(TEXT("↕"), { EFont::Display, 2.6f, 0.0f, false }, InkText)
		];
	const TSharedRef<SWidget> Name = SNew(SBox)
		.VAlign(VAlign_Center)
		[
			MakeLiveText([Fighter]() { return Fighter().Name; }, { EFont::Display, 4.8f, 0.01f, true },
				TAttribute<FSlateColor>::CreateLambda([IsEditing]() { return FSlateColor(IsEditing() ? InkText : Palette::Bone); }))
		];

	TSharedRef<SHorizontalBox> NameRow = SNew(SHorizontalBox);
	NameRow->AddSlot().AutoWidth()[bChung ? Arrows : Name];
	NameRow->AddSlot().AutoWidth()[bChung ? Name : Arrows];

	// Side tag and the fighter's line, like a scoreboard strip: CHUNG · YOU | KOR | COMPACT | COUNTER | OVR 74
	const TSharedRef<SWidget> SideTag = SNew(SOpenStanceFrame)
		.Fill(Palette::Bone)
		.Padding(FMargin(U(0.9f), U(0.15f)))
		[
			MakeLiveText([WeakThis, Side, bChung]()
			{
				const UOpenStanceVersusScreen* Screen = WeakThis.Get();
				const FString Role = Screen ? Screen->GetRole(Side) : FString();
				// A Tournament's colours come from each pairing in the bracket, not from the panel
				const UOpenStanceMenuSubsystem* Menu = Screen ? Screen->GetMenu() : nullptr;
				if (Menu && Menu->GetSession().Mode == EOpenStanceMatchMode::Tournament)
				{
					return Role.IsEmpty() ? FString(TEXT("Entrant")) : Role;
				}
				const FString Base = bChung ? TEXT("Chung") : TEXT("Hong");
				return Role.IsEmpty() ? Base : FString::Printf(TEXT("%s · %s"), *Base, *Role);
			}, { EFont::Display, 1.35f, 0.18f, true }, InkText)
		];
	const TSharedRef<SWidget> Line = SNew(SOpenStanceFrame)
		.Fill(Hex(0x05070b, 0.6f))
		.Padding(FMargin(U(0.9f), U(0.15f)))
		[
			MakeLiveText([Fighter, WeakThis, Side]()
			{
				const UOpenStanceVersusScreen* Screen = WeakThis.Get();
				const UOpenStanceMenuSubsystem* Menu = Screen ? Screen->GetMenu() : nullptr;
				if (Menu && OpenStanceVersus::IsFieldSide(Menu->GetSession(), Side))
				{
					return FString::Printf(TEXT("Equal Terms  |  AI %s"), *Menu->BuildMatchSetup().Choices.FindRef(TEXT("Difficulty")));
				}
				const FOpenStanceFighterProfile Profile = Fighter();
				return FString::Printf(TEXT("%s  |  %s  |  %s  |  OVR %d"), *Profile.CountryCode,
					*OpenStanceMenuContent::GetBodyTypeName(Profile.BodyType), *OpenStanceMenuContent::GetStyleName(Profile.Style), Profile.Overall);
			}, { EFont::Display, 1.35f, 0.12f, true }, SideLight(Side))
		];
	TSharedRef<SHorizontalBox> Strip = SNew(SHorizontalBox);
	Strip->AddSlot().AutoWidth()[bChung ? SideTag : Line];
	Strip->AddSlot().AutoWidth()[bChung ? Line : SideTag];

	TSharedRef<SHorizontalBox> Country = SNew(SHorizontalBox);
	const TSharedRef<SWidget> CountryFlag = LiveFlag([Fighter]() { return Fighter().CountryCode; }, 1.3f);
	const TSharedRef<SWidget> CountryName = MakeLiveText([Fighter]() { return Fighter().CountryName; }, { EFont::Display, 1.6f, 0.14f, true }, Palette::Bone);
	Country->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, U(0.6f), 0.0f)[bChung ? CountryFlag : CountryName];
	Country->AddSlot().AutoWidth().VAlign(VAlign_Center)[bChung ? CountryName : CountryFlag];

	return SNew(SBox)
		.HAlign(Align)
		.VAlign(VAlign_Bottom)
		.Padding(bChung ? FMargin(U(4.0f), 0.0f, 0.0f, U(5.4f)) : FMargin(0.0f, 0.0f, U(4.0f), U(5.4f)))
		.Visibility_Lambda([WeakThis]()
		{
			const UOpenStanceVersusScreen* Screen = WeakThis.Get();
			return Screen && Screen->GetStage() == EOpenStanceVersusStage::Ready ? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible;
		})
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(Align).Padding(0.0f, 0.0f, 0.0f, U(0.6f))
			[
				SNew(SBox)
				.Visibility_Lambda([IsReady]() { return IsReady() ? EVisibility::Visible : EVisibility::Hidden; })
				[
					SNew(SOpenStanceFrame)
					.Fill(Palette::Bone)
					.Padding(FMargin(U(1.0f), U(0.2f)))
					[
						MakeText(TEXT("Ready"), { EFont::Display, 2.0f, 0.12f, true }, InkText)
					]
				]
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(Align)
			[
				Country
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(Align).Padding(0.0f, U(0.2f), 0.0f, U(0.3f))
			[
				SNew(SOpenStanceFrame)
				.Fill_Lambda([IsEditing]() { return IsEditing() ? Palette::Bone : FLinearColor::Transparent; })
				// Flush with the country and strip unless it is boxed for editing
				.Padding_Lambda([IsEditing]() { return FMargin(IsEditing() ? U(1.0f) : 0.0f, 0.0f); })
				[
					NameRow
				]
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(Align)
			[
				Strip
			]
		];
}

TSharedRef<SWidget> UOpenStanceVersusScreen::BuildCentre()
{
	TWeakObjectPtr<UOpenStanceVersusScreen> WeakThis(this);
	const auto Session = [WeakThis]() -> const FOpenStanceMenuSession*
	{
		const UOpenStanceVersusScreen* Screen = WeakThis.Get();
		return Screen && Screen->GetMenu() ? &Screen->GetMenu()->GetSession() : nullptr;
	};
	const auto VisibleOn = [Session](TArray<EOpenStanceVersusStage> Stages)
	{
		return TAttribute<EVisibility>::CreateLambda([Session, Stages]()
		{
			const FOpenStanceMenuSession* Current = Session();
			return Current && Stages.Contains(Current->VersusStage) ? EVisibility::SelfHitTestInvisible : EVisibility::Hidden;
		});
	};

	// A controller chip. Each pad's moves left and right on Select Sides on its own; the AI chip (Player INDEX_NONE)
	// sits on the side player 1 leaves in Sparring and Tournament when no second pad has taken it. In Referee and
	// Spectator Mode the pad left in the middle is labelled as the referee or spectator.
	const FString OfficialName = GetOfficialName();
	const auto Marker = [Session, OfficialName](int32 Player)
	{
		const bool bAI = Player == INDEX_NONE;
		const auto GetSide = [Session, Player, bAI]() -> TOptional<EOpenStanceSide>
		{
			const FOpenStanceMenuSession* Current = Session();
			if (!Current)
			{
				return {};
			}
			if (bAI)
			{
				return Current->bSideChosen ? TOptional<EOpenStanceSide>(OtherSide(Current->PlayerSide)) : TOptional<EOpenStanceSide>();
			}
			return OpenStanceVersus::GetHeldSide(*Current, Player);
		};
		const auto Arrow = [Session, Player, bAI](int32 Direction)
		{
			return TAttribute<EVisibility>::CreateLambda([Session, Player, bAI, Direction]()
			{
				// Arrows show where the pad can still go: off its side, or onto a side nobody holds
				const FOpenStanceMenuSession* Current = Session();
				return !bAI && Current && OpenStanceVersus::CanMove(*Current, Player, Direction) ? EVisibility::Visible : EVisibility::Hidden;
			});
		};

		return SNew(SBox)
			.RenderTransform_Lambda([GetSide]()
			{
				const TOptional<EOpenStanceSide> Side = GetSide();
				const float Offset = !Side.IsSet() ? 0.0f : Side.GetValue() == EOpenStanceSide::Chung ? -U(MarkerOffsetUnits) : U(MarkerOffsetUnits);
				return TOptional<FSlateRenderTransform>(FSlateRenderTransform(FVector2f(Offset, 0.0f)));
			})
			.Visibility_Lambda([Session, Player, bAI]()
			{
				const FOpenStanceMenuSession* Current = Session();
				bool bShow = Current && Current->VersusStage != EOpenStanceVersusStage::Ready;
				if (bShow)
				{
					bShow = bAI ? OpenStanceVersus::HasAIOpponent(*Current) : OpenStanceVersus::IsPlayerHere(*Current, Player);
				}
				return bShow ? EVisibility::SelfHitTestInvisible : EVisibility::Hidden;
			})
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, U(0.4f), 0.0f)
				[
					SNew(SBox).Visibility(Arrow(-1))
					[
						MakeText(TEXT("‹"), { EFont::Display, 2.2f, 0.0f, false }, Palette::Bone)
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SOpenStanceFrame)
					.Fill(bAI ? Palette::Chip : Palette::Bone)
					.Padding(FMargin(U(0.8f), U(0.2f)))
					[
						MakeLiveText([Session, Player, bAI, OfficialName]()
						{
							if (bAI)
							{
								return FString(TEXT("AI"));
							}
							const FOpenStanceMenuSession* Current = Session();
							const FString Pad = FString::Printf(TEXT("P%d"), Player + 1);
							return Current && OpenStanceVersus::GetOfficial(*Current) == Player ? FString::Printf(TEXT("%s · %s"), *Pad, *OfficialName) : Pad;
						}, { EFont::Display, 1.6f, 0.08f, true }, bAI ? Palette::Bone : InkText)
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(U(0.4f), 0.0f, 0.0f, 0.0f)
				[
					SNew(SBox).Visibility(Arrow(1))
					[
						MakeText(TEXT("›"), { EFont::Display, 2.2f, 0.0f, false }, Palette::Bone)
					]
				]
			];
	};

	const auto Rule = []()
	{
		return SNew(SBox)
			.WidthOverride(U(4.0f))
			.HeightOverride(2.0f)
			[
				SNew(SBorder).BorderImage(Brushes::White()).BorderBackgroundColor(Palette::Bone).Padding(0.0f)
			];
	};

	const auto Category = [Session](const FString& Label, EOpenStanceSex Sex)
	{
		return MakeText(Label, { EFont::Display, 1.5f, 0.12f, true },
			TAttribute<FSlateColor>::CreateLambda([Session, Sex]()
			{
				const FOpenStanceMenuSession* Current = Session();
				return FSlateColor(Current && Current->Category == Sex ? Palette::Bone : Palette::Mute);
			}));
	};

	return SNew(SBox)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Top)
		.Padding(0.0f, DesignHeight * 0.33f, 0.0f, 0.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
			[
				MakeText(TEXT("VS"), { EFont::Display, 7.0f, 0.02f, false }, Palette::Bone)
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, U(0.4f), 0.0f, 0.0f)
			[
				SNew(SHorizontalBox)
				.Visibility(VisibleOn({ EOpenStanceVersusStage::Sides, EOpenStanceVersusStage::PickYours, EOpenStanceVersusStage::PickOpponent }))
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					Rule()
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(U(0.8f), 0.0f)
				[
					MakeLiveText([Session, OfficialName]()
					{
						const FOpenStanceMenuSession* Current = Session();
						const EOpenStanceVersusStage Stage = Current ? Current->VersusStage : EOpenStanceVersusStage::Sides;
						if (Stage == EOpenStanceVersusStage::PickYours && OpenStanceVersus::IsTwoPlayer(*Current))
						{
							return FString(TEXT("Pick Your Fighters"));
						}
						if (Current && OpenStanceVersus::IsOfficialMode(*Current))
						{
							// The official picks both fighters; on Select Sides, the middle is their place
							return Stage == EOpenStanceVersusStage::PickYours ? FString(TEXT("Chung's Fighter"))
								: Stage == EOpenStanceVersusStage::PickOpponent ? FString(TEXT("Hong's Fighter"))
								: FString::Printf(TEXT("Middle: %s"), *OfficialName);
						}
						return FString(Stage == EOpenStanceVersusStage::PickYours ? TEXT("Your Fighter")
							: Stage == EOpenStanceVersusStage::PickOpponent ? TEXT("Opponent") : TEXT("Select Sides"));
					}, { EFont::Display, 1.5f, 0.12f, true }, Palette::Bone)
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					Rule()
				]
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, U(1.2f), 0.0f, 0.0f)
			[
				SNew(SOverlay)
				+ SOverlay::Slot().HAlign(HAlign_Center)
				[
					Marker(INDEX_NONE)
				]
				+ SOverlay::Slot().HAlign(HAlign_Center)
				[
					Marker(0)
				]
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, U(0.6f), 0.0f, 0.0f)
			[
				// The other pads on rows of their own, so each can sit in the middle under P1
				Marker(1)
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, U(0.6f), 0.0f, 0.0f)
			[
				Marker(2)
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, U(1.2f), 0.0f, 0.0f)
			[
				// The roster, switched with LB and RB while you pick your fighter
				SNew(SHorizontalBox)
				.Visibility(VisibleOn({ EOpenStanceVersusStage::PickYours }))
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, U(0.6f), 0.0f)
				[
					Glyph(TEXT("LB"), EOpenStanceGlyphLook::Key, 1.7f)
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					Category(TEXT("Men"), EOpenStanceSex::Male)
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(U(0.6f), 0.0f)
				[
					MakeText(TEXT("|"), { EFont::Display, 1.5f, 0.0f, false }, Palette::Mute)
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					Category(TEXT("Women"), EOpenStanceSex::Female)
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(U(0.6f), 0.0f, 0.0f, 0.0f)
				[
					Glyph(TEXT("RB"), EOpenStanceGlyphLook::Key, 1.7f)
				]
			]
		];
}

TSharedRef<SWidget> UOpenStanceVersusScreen::BuildReadyMenu()
{
	TWeakObjectPtr<UOpenStanceVersusScreen> WeakThis(this);
	const auto IsSelected = [WeakThis](int32 Index)
	{
		const UOpenStanceVersusScreen* Screen = WeakThis.Get();
		return Screen && Screen->GetMenu() && Screen->GetMenu()->GetSession().VersusMenuIndex == Index;
	};

	const bool bTournament = GetMenu() && GetMenu()->GetSession().Mode == EOpenStanceMatchMode::Tournament;
	TSharedRef<SVerticalBox> Items = SNew(SVerticalBox);
	for (int32 Index = 0; Index < static_cast<int32>(OpenStanceVersus::EReadyItem::Count); ++Index)
	{
		const TCHAR* Label = bTournament && Index == static_cast<int32>(OpenStanceVersus::EReadyItem::StartMatch) ? TEXT("Start Tournament") : ReadyLabels[Index];
		Items->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, Index == 0 ? 0.0f : U(0.3f), 0.0f, 0.0f)
		[
			SNew(SOpenStanceFrame)
			.Fill_Lambda([IsSelected, Index]() { return IsSelected(Index) ? Palette::Bone : FLinearColor::Transparent; })
			.Padding(FMargin(U(1.2f), U(0.1f)))
			[
				MakeText(Label, { EFont::Display, 3.6f, 0.01f, true },
					TAttribute<FSlateColor>::CreateLambda([IsSelected, Index]() { return FSlateColor(IsSelected(Index) ? InkText : Palette::Bone); }))
			]
		];
	}

	// The match settings in one line, labels in white and values in gold, as the Ready menu's footnote
	TSharedRef<SHorizontalBox> Summary = SNew(SHorizontalBox);
	bool bFirst = true;
	for (const TPair<FString, FString>& Entry : GetSettingsSummary())
	{
		Summary->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(bFirst ? 0.0f : U(1.6f), 0.0f, U(0.5f), 0.0f)
		[
			MakeText(Entry.Key, { EFont::Display, 1.5f, 0.1f, true }, Palette::Bone)
		];
		Summary->AddSlot().AutoWidth().VAlign(VAlign_Center)
		[
			MakeText(Entry.Value, { EFont::Display, 1.5f, 0.06f, true }, Palette::Warn)
		];
		bFirst = false;
	}

	return SNew(SBox)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Top)
		.Padding(0.0f, DesignHeight * 0.50f, 0.0f, 0.0f)
		.Visibility_Lambda([WeakThis]()
		{
			const UOpenStanceVersusScreen* Screen = WeakThis.Get();
			return Screen && Screen->GetStage() == EOpenStanceVersusStage::Ready ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
		})
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
			[
				Items
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, U(2.4f), 0.0f, 0.0f)
			[
				SNew(SOpenStanceFrame)
				.Fill(Hex(0x05070b, 0.55f))
				.Padding(FMargin(U(1.2f), U(0.4f)))
				[
					Summary
				]
			]
		];
}

TSharedRef<SWidget> UOpenStanceVersusScreen::BuildHintBar()
{
	// No 1P/2P button: a second controller joins by being plugged in or pressed, and plays once it takes a side
	const TArray<FOpenStanceHint> Sides =
	{
		{ TEXT("LS"), EOpenStanceGlyphLook::Neutral, TEXT("Choose Side") },
		{ TEXT("A"), EOpenStanceGlyphLook::A, TEXT("Select") },
		{ TEXT("B"), EOpenStanceGlyphLook::B, TEXT("Back") }
	};

	const TArray<FOpenStanceHint> PickYours =
	{
		{ TEXT("A"), EOpenStanceGlyphLook::A, TEXT("Select") },
		{ TEXT("B"), EOpenStanceGlyphLook::B, TEXT("Back") },
		{ TEXT("LS"), EOpenStanceGlyphLook::Neutral, TEXT("Change Fighter") },
		{ TEXT("X"), EOpenStanceGlyphLook::X, TEXT("Randomize") },
		{ TEXT("LB"), EOpenStanceGlyphLook::Neutral, TEXT("Men") },
		{ TEXT("RB"), EOpenStanceGlyphLook::Neutral, TEXT("Women") }
	};
	const TArray<FOpenStanceHint> PickOpponent =
	{
		{ TEXT("A"), EOpenStanceGlyphLook::A, TEXT("Select") },
		{ TEXT("B"), EOpenStanceGlyphLook::B, TEXT("Back") },
		{ TEXT("LS"), EOpenStanceGlyphLook::Neutral, TEXT("Change Fighter") },
		{ TEXT("X"), EOpenStanceGlyphLook::X, TEXT("Randomize") }
	};
	const TArray<FOpenStanceHint> Ready = { { TEXT("A"), EOpenStanceGlyphLook::A, TEXT("Select") }, { TEXT("B"), EOpenStanceGlyphLook::B, TEXT("Back") } };

	TWeakObjectPtr<UOpenStanceVersusScreen> WeakThis(this);
	TSharedRef<SWidgetSwitcher> Bars = SNew(SWidgetSwitcher)
		.WidgetIndex_Lambda([WeakThis]()
		{
			const UOpenStanceVersusScreen* Screen = WeakThis.Get();
			return Screen ? static_cast<int32>(Screen->GetStage()) : 0;
		});
	const TArray<FOpenStanceHint>* ByStage[] = { &Sides, &PickYours, &PickOpponent, &Ready };
	for (const TArray<FOpenStanceHint>* Hints : ByStage)
	{
		Bars->AddSlot().HAlign(HAlign_Center).VAlign(VAlign_Center)[HintBar(*Hints)];
	}

	// Same bar as the base screen's, centred under the stage
	return SNew(SBox)
		.VAlign(VAlign_Bottom)
		[
			SNew(SBox)
			.HeightOverride(U(4.4f))
			[
				SNew(SOpenStanceFrame)
				.Gradient(OpenStanceMenuPaint::FGradient::TwoColor(0.0f, Palette::Shade, FLinearColor(Palette::Shade.R, Palette::Shade.G, Palette::Shade.B, 0.0f)))
				.Padding(FMargin(U(4.0f), 0.0f))
				[
					Bars
				]
			]
		];
}

TSharedRef<SWidget> UOpenStanceVersusScreen::BuildContent()
{
	TWeakObjectPtr<UOpenStanceVersusScreen> WeakThis(this);
	const auto Lit = [WeakThis](EOpenStanceSide Side)
	{
		return TAttribute<bool>::CreateLambda([WeakThis, Side]()
		{
			const UOpenStanceVersusScreen* Screen = WeakThis.Get();
			return Screen && Screen->GetMenu() && OpenStanceVersus::IsSideLit(Screen->GetMenu()->GetSession(), Side);
		});
	};
	const auto Code = [WeakThis](EOpenStanceSide Side)
	{
		return TAttribute<FString>::CreateLambda([WeakThis, Side]()
		{
			const UOpenStanceVersusScreen* Screen = WeakThis.Get();
			return Screen ? Screen->GetFighter(Side).CountryCode : FString();
		});
	};

	const FString ModeName = GetModeName();
	const TSharedRef<SWidget> Title = SNew(SBox)
		.HAlign(HAlign_Left)
		.VAlign(VAlign_Top)
		.Padding(U(4.0f), U(2.6f), 0.0f, 0.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, U(0.6f), 0.0f)
			[
				SNew(SBox)
				.WidthOverride(4.0f)
				[
					SNew(SBorder).BorderImage(Brushes::White()).BorderBackgroundColor(Palette::Bone).Padding(0.0f)
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, U(0.6f), 0.0f)
			[
				MakeText(ModeName, { EFont::Display, 1.5f, 0.12f, true }, Palette::Mute)
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				MakeLiveText([WeakThis]()
				{
					const UOpenStanceVersusScreen* Screen = WeakThis.Get();
					const EOpenStanceVersusStage Stage = Screen ? Screen->GetStage() : EOpenStanceVersusStage::Sides;
					return FString(Stage == EOpenStanceVersusStage::Sides ? TEXT("Select Sides") : Stage == EOpenStanceVersusStage::Ready ? TEXT("Ready") : TEXT("Select Fighters"));
				}, { EFont::Display, 1.5f, 0.12f, true }, Palette::Bone)
			]
		];

	return SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SOpenStanceVersusStage)
			.ChungLit(Lit(EOpenStanceSide::Chung))
			.HongLit(Lit(EOpenStanceSide::Hong))
			.ChungCode(Code(EOpenStanceSide::Chung))
			.HongCode(Code(EOpenStanceSide::Hong))
		]
		+ SOverlay::Slot()
		[
			BuildFighter(EOpenStanceSide::Chung)
		]
		+ SOverlay::Slot()
		[
			BuildFighter(EOpenStanceSide::Hong)
		]
		+ SOverlay::Slot()
		[
			Title
		]
		+ SOverlay::Slot()
		[
			BuildCentre()
		]
		+ SOverlay::Slot()
		[
			BuildSideBlock(EOpenStanceSide::Chung)
		]
		+ SOverlay::Slot()
		[
			BuildSideBlock(EOpenStanceSide::Hong)
		]
		+ SOverlay::Slot()
		[
			BuildReadyMenu()
		]
		+ SOverlay::Slot()
		[
			BuildHintBar()
		];
}
