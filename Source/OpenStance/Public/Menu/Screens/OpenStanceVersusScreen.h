#pragma once

#include "CoreMinimal.h"
#include "Menu/OpenStanceMenuTypes.h"
#include "Menu/OpenStanceScreen.h"
#include "OpenStanceVersusScreen.generated.h"

class FOpenStanceVersusInput;

/**
 * The Versus screen's rules, kept apart from the widget so the automation tests can step through them. Every
 * function works on the menu session, where the screen keeps its state. Player is the controller: 0 for the first
 * (and the keyboard), 1 for the second, 2 for the third. It is also that pad's local player controller id in a match.
 */
namespace OpenStanceVersus
{
	/** Pads the screen reads: the official and two fighters in Referee and Spectator Mode. */
	constexpr int32 MaxPads = 3;

	/** The Ready menu's rows, top to bottom. */
	enum class EReadyItem : uint8
	{
		StartMatch,
		MatchSettings,
		ChangeFighters,
		Count
	};

	/** What B did. */
	enum class EBackResult : uint8
	{
		/** Went back a step, or a pad left a side for the middle. */
		Stepped,
		/** Player 1 on Select Sides: B leaves the screen. */
		LeaveScreen,
		/** Nothing for this player to undo. */
		Ignored
	};

	/** Which controller does what in Referee and Spectator Mode. INDEX_NONE for a fighter nobody plays (they stand). */
	struct FPadAssignment
	{
		/** The referee or spectator: local player 0 in the match, on this controller. */
		int32 Official = 0;
		int32 Chung = INDEX_NONE;
		int32 Hong = INDEX_NONE;
	};

	/** Referee and Spectator Mode: the controller in the middle officiates or watches, the ones on the sides fight. */
	OPENSTANCE_API bool IsOfficialMode(const FOpenStanceMenuSession& Session);

	/** How many pads the mode uses: 3 for Referee and Spectator, 2 for Sparring and Tournament. */
	OPENSTANCE_API int32 GetPadLimit(const FOpenStanceMenuSession& Session);

	/** Player 1 always; the others once their pad is connected or pressed, where the mode has room for them. */
	OPENSTANCE_API bool IsPlayerHere(const FOpenStanceMenuSession& Session, int32 Player);

	/** Shows a pad's marker in the middle (connected or pressed), or takes it away (disconnected). Player 1 is always here. */
	OPENSTANCE_API void SetPlayerHere(FOpenStanceMenuSession& Session, int32 Player, bool bHere);

	/** The side a controller sits on, if any. */
	OPENSTANCE_API TOptional<EOpenStanceSide> GetHeldSide(const FOpenStanceMenuSession& Session, int32 Player);

	/** The controller on a side, or INDEX_NONE. */
	OPENSTANCE_API int32 GetSideHolder(const FOpenStanceMenuSession& Session, EOpenStanceSide Side);

	/** Referee and Spectator Mode: the one controller left in the middle, or INDEX_NONE while there are none or several. */
	OPENSTANCE_API int32 GetOfficial(const FOpenStanceMenuSession& Session);

	/**
	 * True once a second controller holds a side: in Sparring the match is then 1P vs 2P; in Tournament both players enter
	 * the bracket.
	 */
	OPENSTANCE_API bool IsTwoPlayer(const FOpenStanceMenuSession& Session);

	/**
	 * Tournament: the side nobody holds once player 1 has taken one stands for the rest of the bracket (the AI field),
	 * not one opponent, so it has no fighter to pick and stays unlit.
	 */
	OPENSTANCE_API bool IsFieldSide(const FOpenStanceMenuSession& Session, EOpenStanceSide Side);

	/** Sparring or Tournament with player 1 on a side and nobody on the other: the AI plays it. */
	OPENSTANCE_API bool HasAIOpponent(const FOpenStanceMenuSession& Session);

	/** The Sparring "Players" choice the match reads, from where the controllers are: 0 is 1P vs AI, 1 is 1P vs 2P. */
	OPENSTANCE_API int32 GetPlayersChoice(const FOpenStanceMenuSession& Session);

	/** Referee and Spectator Mode: the controllers the match gives the official and each fighter. */
	OPENSTANCE_API FPadAssignment GetPadAssignment(const FOpenStanceMenuSession& Session);

	/** Who picks fighters and works the Ready menu: the official, both players in 1P vs 2P, otherwise player 1. */
	OPENSTANCE_API bool IsMenuPlayer(const FOpenStanceMenuSession& Session, int32 Player);

	/** Whether left (-1) or right (+1) would move this controller: onto a free side, or off its side to the middle. */
	OPENSTANCE_API bool CanMove(const FOpenStanceMenuSession& Session, int32 Player, int32 Direction);

	/**
	 * Left or right on Select Sides. From the middle a controller goes to that side unless another controller holds it;
	 * from a side, the opposite direction takes it back to the middle.
	 */
	OPENSTANCE_API void MoveController(FOpenStanceMenuSession& Session, int32 Player, int32 Direction);

	/** Select Sides is done: player 1 on a side, or (Referee and Spectator) exactly one controller in the middle. */
	OPENSTANCE_API bool CanLeaveSides(const FOpenStanceMenuSession& Session);

	/**
	 * A. Any pad here goes on from Select Sides once CanLeaveSides. Alone, player 1 then picks their fighter and the
	 * opponent's (in Tournament only their own: the bracket supplies the opponents); the official picks Chung then Hong;
	 * in 1P vs 2P both pick their own at once and each locks in, and Ready follows when both have. Returns false if
	 * nothing happened.
	 */
	OPENSTANCE_API bool Advance(FOpenStanceMenuSession& Session, int32 Player);

	/** B goes back a step: unlocks a locked-in pick, steps a pad off its side, or returns to the previous step. */
	OPENSTANCE_API EBackResult Retreat(FOpenStanceMenuSession& Session, int32 Player);

	/** The side whose fighter this player's up and down change, if any. */
	OPENSTANCE_API TOptional<EOpenStanceSide> GetEditingSide(const FOpenStanceMenuSession& Session, int32 Player);

	/** True when the side's pick is locked in and its READY badge shows. */
	OPENSTANCE_API bool IsSideReady(const FOpenStanceMenuSession& Session, EOpenStanceSide Side);

	/** The next or previous fighter in the roster shown, skipping the one the other side has. */
	OPENSTANCE_API void StepFighter(FOpenStanceMenuSession& Session, EOpenStanceSide Side, int32 Direction);

	/** A random fighter from the roster shown, never the one the other side has. */
	OPENSTANCE_API void RandomFighter(FOpenStanceMenuSession& Session, EOpenStanceSide Side);

	/**
	 * Switches between the men's and women's rosters while fighters are being picked and nobody has locked in;
	 * both sides take that roster's first two fighters. Returns false if it could not switch.
	 */
	OPENSTANCE_API bool SetCategory(FOpenStanceMenuSession& Session, EOpenStanceSex Sex);

	/** True when the side's panel is lit: a controller sits on it, or the sides are settled (never a Tournament's AI field). */
	OPENSTANCE_API bool IsSideLit(const FOpenStanceMenuSession& Session, EOpenStanceSide Side);
}

/**
 * Every Play hub match starts here: one screen in the style of a sports game's versus screen. Chung's panel is blue
 * on the left and Hong's red on the right; VS sits between them.
 *
 * 1. Select Sides: each controller's marker starts in the middle; left or right moves it onto a side, which lights up.
 *    Other pads show up (P2, P3) when they are connected or pressed. There is no players setting:
 *    - Sparring: if P2 takes a side the match is 1P vs 2P; otherwise the AI plays the side player 1 does not take.
 *    - Referee and Spectator Mode: the pad left in the middle is the referee or spectator (any pad, not only the
 *      first); pads on the sides play those fighters, and a side with no pad is played by the AI.
 *    - Tournament: player 1, and player 2 if they take the other side; both enter the bracket and the AI fills it.
 * 2. Fighters: up and down change fighter, LB and RB the roster (men or women), X picks at random, A locks in.
 *    Alone, you pick yours and then the opponent's; the official picks Chung then Hong; with two players each picks
 *    their own at the same time.
 * 3. Ready: Start Match, Match Settings or Change Fighters, with the settings (and who has which pad) summed up.
 *
 * B steps back through these, and player 1's B leaves the screen from Select Sides. Every pad's keys are taken before
 * Slate routes them (FOpenStanceVersusInput): the menu has only one local player until the match adds the others, and
 * reading the pads there means none depends on focus. The keyboard plays as player 1 through the usual key events.
 */
UCLASS()
class OPENSTANCE_API UOpenStanceVersusScreen : public UOpenStanceScreen
{
	GENERATED_BODY()

public:
	UOpenStanceVersusScreen(const FObjectInitializer& ObjectInitializer);

	/** One controller's key: Player 0, 1 or 2. Returns true if the screen used it. */
	bool HandlePlayerKey(int32 Player, const FKey& Key);

	/** True while the screen is on show with no dialog over it, so the pads' keys are its to read. */
	bool IsTakingPadInput() const;

protected:
	virtual TSharedRef<SWidget> BuildContent() override;
	virtual TSharedRef<SWidget> BuildBackground() override;
	virtual TArray<FOpenStanceHint> GetHints() const override;
	virtual FMargin GetContentPadding() const override;
	virtual void HandleBack() override;
	virtual void HandleTabStep(int32 Direction) override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	TSharedRef<SWidget> BuildFighter(EOpenStanceSide Side);
	TSharedRef<SWidget> BuildSideBlock(EOpenStanceSide Side);
	TSharedRef<SWidget> BuildCentre();
	TSharedRef<SWidget> BuildReadyMenu();
	TSharedRef<SWidget> BuildHintBar();

	/** The rows from Match Settings worth showing under the Ready menu, as label and value. */
	TArray<TPair<FString, FString>> GetSettingsSummary() const;

	/** The setup screen whose rows are this match's settings: Sparring, Tournament, Referee or Spectator setup. */
	EOpenStanceMenuScreen GetSettingsScreen() const;

	/** "Sparring", "Tournament", "Referee Mode" or "Spectator Mode". */
	FString GetModeName() const;

	/** "Referee" or "Spectator": what the controller in the middle does. */
	FString GetOfficialName() const;

	/** The fighter on a side, from the session. */
	FOpenStanceFighterProfile GetFighter(EOpenStanceSide Side) const;

	/** "You" and "AI", "P1" and "P2", or a pad and "AI", once a controller has taken a side; empty before. */
	FString GetRole(EOpenStanceSide Side) const;

	bool IsTwoPlayer() const;
	bool IsOfficialMode() const;

	/** Keeps the Players choice the match reads in step with the controllers. */
	void SyncPlayers();

	void ActivateReadyItem();

	EOpenStanceVersusStage GetStage() const;

	void HandleDeviceConnection(EInputDeviceConnectionState NewState, FPlatformUserId User, FInputDeviceId Device);

	TSharedPtr<FOpenStanceVersusInput> PadInput;
	FDelegateHandle DeviceConnectionHandle;
};
