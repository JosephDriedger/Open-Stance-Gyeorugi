#pragma once

#include "CoreMinimal.h"
#include "Career/OpenStanceProgression.h"
#include "Menu/OpenStanceMenuTypes.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "OpenStanceMenuSubsystem.generated.h"

class SWidget;
class UOpenStanceDialogScreen;
class UOpenStanceMatchModel;
class UOpenStanceScreen;
class UOpenStanceSaveSubsystem;
class UOpenStanceUserSettings;
struct FOpenStanceTournamentState;

/** One button in a dialog or the pause menu. OnPressed runs after the dialog has closed. */
struct FOpenStanceDialogButton
{
	FString Label;
	TFunction<void()> OnPressed;
	/** Focus rule in red, for quit and other destructive choices. */
	bool bDanger = false;
};

struct FOpenStanceDialogRequest
{
	FString Title;
	FString Message;
	TArray<FOpenStanceDialogButton> Buttons;
	/** What B or Escape does. Empty just closes the dialog. */
	TFunction<void()> OnBack;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOpenStanceMatchRequested, const FOpenStanceMatchSetup&, Setup);

/** Raised when the menu returns to the main menu, so gameplay can leave an arena for the menu level. */
DECLARE_MULTICAST_DELEGATE(FOpenStanceMenuLeaveMatch);

/**
 * Runs the menu flow for a local player: which screen is showing, the back stack, dialogs and the pause menu,
 * and what the player has chosen so far. Screens ask it to navigate and never open each other directly.
 *
 * It does not start gameplay. When a match is chosen it raises OnMatchRequested with the setup, and shows the
 * match HUD, so gameplay can bind to it and load the arena without the menu knowing how.
 */
UCLASS()
class OPENSTANCE_API UOpenStanceMenuSubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	/** Loads the saved Career fighter into the session (OpenStanceCreatedFighter), if there is one. */
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	/** Opens the title screen, the start of the menu flow. */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Menu")
	void StartMenuFlow();

	/** Shows a screen and remembers the current one so Back returns to it. */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Menu")
	void ShowScreen(EOpenStanceMenuScreen Screen);

	/** Shows a screen without remembering the current one. */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Menu")
	void ReplaceScreen(EOpenStanceMenuScreen Screen);

	/** Clears the back stack and shows the main menu. */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Menu")
	void ReturnToMain();

	/** Back: to the previous screen, to the main menu if there is none, and to the pause menu from a match. */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Menu")
	void GoBack();

	/** Opens a screen from the pause menu; Back returns to the match. */
	void ShowScreenFromMatch(EOpenStanceMenuScreen Screen);

	/** Starts a match with the current choices: resets the HUD model, raises OnMatchRequested and shows the HUD. */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Menu")
	void StartMatch(bool bRememberCurrent = true);

	/** The fighter on a side for the next match: the created Career fighter if it fights there, else the roster pick. */
	FOpenStanceFighterProfile GetSideFighter(EOpenStanceSide Side) const;

	/**
	 * A Career bout for the open Career's created fighter (GDD 4.1, 4.3: sparring with club mates earns XP): player 1 on
	 * Chung against a premade club mate of the same sex (never the one whose face the fighter wears, and a different one
	 * each week), under World Taekwondo rules at the tier's venue, the AI at the tier's level, and the fighter's own lead
	 * leg, guard, Stamina and Recovery. The Career's events (issue #32) will play their bouts the same way. False if no
	 * Career is open.
	 */
	bool StartCareerBout(int32 Tier, const FString& EventName);

	/** The Career bout that finished last: the XP it earned (GDD 5.1) and the levels that gained. */
	const OpenStanceProgression::FMatchXP& GetLastCareerBoutXP() const { return LastCareerBoutXP; }
	int32 GetLastCareerBoutLevels() const { return LastCareerBoutLevels; }

	/** Leaves the match for the Career hub (Results' Continue after a Career bout). */
	void ReturnToCareer();

	/**
	 * Tournament (GDD 3.1, issue #25). Opens the Versus screen for a mode's match: every pad in the middle, nothing picked
	 * yet. The main menu's Play tiles start Sparring, Tournament, Referee and Spectator Mode this way.
	 */
	void OpenVersus(EOpenStanceMatchMode Mode);

	/**
	 * Draws a new bracket from the Versus screen: player 1 and, if they took a side, player 2 enter with the fighters they
	 * picked; AI fighters fill the bracket size chosen in Match Settings; the ruleset, AI level and arena hold for every
	 * match. The AI pairings of the first round play out, the bracket is saved in the profile and the bracket screen shows
	 * the first pairing with a player in it. A seed of INDEX_NONE draws at random. False if it could not start.
	 */
	bool StartTournament(int32 Seed = INDEX_NONE);

	/** The tournament under way (kept in the profile save), or null. A finished one stays until the player leaves it. */
	const FOpenStanceTournamentState* GetTournament() const;

	/** The next pairing with a local player in it: its fighters take their sides and the match starts. False if none waits. */
	bool StartNextTournamentMatch();

	/** Back to the bracket of the tournament under way, from the main menu or the pause menu (the bout stays unplayed). */
	void ResumeTournament();

	/** Gives up the tournament under way (and its unplayed matches); the profile saves. */
	void AbandonTournament();

	/** The main menu's Tournament tile while one is under way: resume it, or give it up for a new one. */
	FOpenStanceDialogRequest MakeTournamentRequest();

	/** How long the last AI pairings took to play out, and how many there were. */
	double GetLastAIBoutSeconds() const { return LastAIBoutSeconds; }
	int32 GetLastAIBoutCount() const { return LastAIBoutCount; }

	/** Shows the open Career's hub as the Career Slots screen opens it: Back goes to the slots, then the main menu. */
	void EnterCareerHub();

	/** Saves the created Career fighter; false if the save could not be written. */
	bool SaveCreatedFighter();

	/** The game's saves (profile and Career slots). */
	UOpenStanceSaveSubsystem* GetSaves() const;

	/** Opens a Career slot and its hub; the session's created fighter becomes that Career's. */
	bool OpenCareerSlot(int32 Index);

	/** Starts a new Career in an empty slot: the Fighter Creator makes its fighter, and saving it starts the Career. */
	void NewCareerInSlot(int32 Index);

	/** The session's created fighter from the open Career (or the default fighter when none is open). */
	void SyncCareerFighter();

	void ShowDialog(FOpenStanceDialogRequest Request);

	/** The pause menu and quit confirmations as dialog requests, so tools can render them without a viewport. */
	FOpenStanceDialogRequest MakePauseRequest();
	FOpenStanceDialogRequest MakeQuitGameRequest();
	FOpenStanceDialogRequest MakeQuitMatchRequest();
	void CloseDialog();
	bool IsDialogOpen() const;

	/** Pauses the match and opens the pause menu. */
	void ShowPauseMenu();
	void ShowQuitGameDialog();
	void ShowQuitMatchDialog();

	/** Raised when a match starts; gameplay binds this to load the arena and spawn the fighters. */
	UPROPERTY(BlueprintAssignable, Category = "Open Stance|Menu")
	FOpenStanceMatchRequested OnMatchRequested;

	/** Raised by ReturnToMain before it shows the main menu. */
	FOpenStanceMenuLeaveMatch OnLeaveMatch;

	/**
	 * Set by gameplay when it leaves an arena for the menu level, so the menu opens at the main menu, not the title (or the
	 * Career hub, after a Career bout's Continue).
	 */
	bool bReturnToMainOnLoad = false;

	/** The choices made on the setup and fighter select screens, as gameplay needs them. */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Menu")
	FOpenStanceMatchSetup BuildMatchSetup() const;

	FOpenStanceMenuSession& GetSession()
	{
		return Session;
	}

	const FOpenStanceMenuSession& GetSession() const
	{
		return Session;
	}

	/** The state the match HUD and results page show. Created on first use. */
	UOpenStanceMatchModel* GetMatchModel();

	/** The player's settings, or null when the project has not registered UOpenStanceUserSettings. */
	UOpenStanceUserSettings* GetUserSettings() const;

	EOpenStanceMenuScreen GetCurrentScreen() const
	{
		return CurrentScreen;
	}

	UOpenStanceScreen* GetActiveScreen() const
	{
		return ActiveScreen;
	}

	/** Remembered value of a row on a setup screen. */
	int32 GetChoiceIndex(EOpenStanceMenuScreen Screen, FName RowId, int32 DefaultIndex) const;
	void SetChoiceIndex(EOpenStanceMenuScreen Screen, FName RowId, int32 Index);

	/**
	 * Builds a screen without showing it, for tools that capture it (Tools/Unreal/capture_menu.py). Needs a
	 * world only for widget creation; the screen is not added to a viewport.
	 */
	UOpenStanceScreen* CreateScreenForCapture(UWorld* World, EOpenStanceMenuScreen Screen);

	/** Same for a dialog, which sits over a screen. */
	UOpenStanceScreen* CreateDialogForCapture(UWorld* World, FOpenStanceDialogRequest Request);

	/** A capture's menu has no game instance: these saves stand in for the game's (OpenStanceMenuCaptureLibrary, saves=). */
	void SetSavesForCapture(UOpenStanceSaveSubsystem* Saves) { CaptureSaves = Saves; }

private:
	/** A match finished: a Career bout's XP goes to the open Career, which saves (GDD 5.1, 7.8); a Tournament bout's result goes on the bracket. */
	void HandleMatchFinished();

	/** The tournament in the profile, to change (null when there is none). */
	FOpenStanceTournamentState* GetTournamentToChange() const;

	/** Plays out the AI pairings the bracket allows (OpenStanceAIBout) and saves the profile. */
	void PlayTournamentAIBouts();

	/** The player bout just finished goes on the bracket; the AI pairings it unblocks play out. */
	void RecordTournamentBout();

	double LastAIBoutSeconds = 0.0;
	int32 LastAIBoutCount = 0;

	OpenStanceProgression::FMatchXP LastCareerBoutXP;
	int32 LastCareerBoutLevels = 0;

	/** Leaving the arena opens the Career hub instead of the main menu. */
	bool bBackToCareer = false;

	/** Puts a menu widget on screen: player 1's screen, or the whole window while a second local player is in. */
	void AddToScreen(UUserWidget* Widget, int32 ZOrder) const;

	static TSubclassOf<UOpenStanceScreen> GetScreenClass(EOpenStanceMenuScreen Screen);

	/** Builds and shows a screen, replacing the current one in the viewport. */
	void Present(EOpenStanceMenuScreen Screen);
	void ApplyInputMode(EOpenStanceMenuScreen Screen);
	APlayerController* GetOwningController() const;

	/** Takes the dialog off screen without touching pause or focus; CloseDialog and Present build on it. */
	void RemoveDialog();
	void RememberFocus();
	static FName MakeChoiceKey(EOpenStanceMenuScreen Screen, FName RowId);

	UPROPERTY(Transient)
	TObjectPtr<UOpenStanceScreen> ActiveScreen;

	UPROPERTY(Transient)
	TObjectPtr<UOpenStanceDialogScreen> DialogScreen;

	UPROPERTY(Transient)
	TObjectPtr<UOpenStanceMatchModel> MatchModel;

	UPROPERTY(Transient)
	TObjectPtr<UOpenStanceSaveSubsystem> CaptureSaves;

	/** What had focus when the dialog opened, so closing it puts the player back where they were. */
	TWeakPtr<SWidget> FocusBeforeDialog;

	FOpenStanceMenuSession Session;
	TArray<EOpenStanceMenuScreen> BackStack;
	EOpenStanceMenuScreen CurrentScreen = EOpenStanceMenuScreen::None;

	static constexpr int32 ScreenZOrder = 10;
	static constexpr int32 DialogZOrder = 100;
};
