#pragma once

#include "CoreMinimal.h"
#include "Combat/OpenStanceMatchModelSync.h"
#include "Combat/OpenStanceGreyboxProof.h"
#include "Combat/OpenStanceCameraDirector.h"
#include "Combat/OpenStanceReferee.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "Combat/OpenStanceMatchSim.h"
#include "Menu/OpenStanceMenuTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "OpenStanceCombatDebugSubsystem.generated.h"

class UCanvas;
class UDataTable;
class UMaterialInstanceDynamic;
class UOpenStanceMatchModel;
class UOpenStanceMenuSubsystem;
class UStaticMeshComponent;
class USceneComponent;
class USkeletalMeshComponent;
class UAnimSequenceBase;

/** How the second fighter behaves while the AI does not exist yet (os.AIMode). */
UENUM()
enum class EOpenStanceAIMode : uint8
{
	Idle,
	Block
};

/**
 * Runs the Milestone 1 greybox match in a game world and draws the combat display over it (GDD 7.6, 7.7, 16.8).
 *
 * Player 1's controller drives Chung; Hong stands still or holds LT (os.AIMode). Both fighters run on
 * FOpenStanceMatchSim, which owns every number; this class only feeds it the controller, draws the result and hosts the
 * development console commands. The commands are compiled out of shipping builds, and AreCheatsActive says whether any
 * has changed the match so achievement reporting can be switched off.
 *
 * The player-facing Training display (last input, leg, move, target, stamina, hit result) is SetTrainingDisplay; the
 * full debug overlay is os.CombatDebug.
 */
UCLASS()
class OPENSTANCE_API UOpenStanceCombatDebugSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** Starts or stops the greybox match: Chung on player 1's controller, Hong standing by, a side-on camera. */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Combat")
	void SetGreyboxActive(bool bActive);

	UFUNCTION(BlueprintPure, Category = "Open Stance|Combat")
	bool IsGreyboxActive() const { return bGreybox; }

	/** The Training display: controller icons for the last input, leg, move, target, stamina and hit result. */
	UFUNCTION(BlueprintCallable, Category = "Open Stance|Combat")
	void SetTrainingDisplay(bool bShow) { bTrainingDisplay = bShow; }

	/** True once a development command has changed the match; achievement reporting must be suppressed (GDD 16.8). */
	UFUNCTION(BlueprintPure, Category = "Open Stance|Combat")
	bool AreCheatsActive() const { return bCheatsUsed; }

	/** The simulation behind the display, for gameplay code that needs the state. */
	FOpenStanceMatchSim& GetSim() { return Sim; }

	/** The fighter player 1 controls: 0 Chung, 1 Hong. */
	int32 GetPlayerIndex() const { return PlayerIndex; }

	// Development switches, driven by the os.* commands (compiled out of shipping builds).
	void SetCombatDebug(bool bOn) { bCombatDebug = bOn; }
	void SetShowHitboxes(bool bOn) { bShowHitboxes = bOn; }
	void SetShowInput(bool bOn);
	void SetInfiniteStamina(bool bOn);
	void SetScoreCheat(int32 Chung, int32 Hong);
	void SetClockCheat(float Seconds);

	/** Ends the break between rounds now (local play may skip it, GDD 8.2): A in the break, or os.SkipBreak. */
	bool SkipBreak() { return Sim.SkipBreak(); }
	bool SetAIMode(const FString& Mode, FString& OutMessage);
	/** Switches the match camera to a named preset (OpenStanceCameraPresets); not a cheat, the match is unchanged. */
	bool SetCameraPreset(FName Name, FString& OutMessage);

	/** Plays the scripted proof on a separate simulation and logs it; returns true if every stage passed. */
	bool RunProof();

	/**
	 * Plays the same proof in the live greybox, on screen (os.PlayProof): the match restarts as the proof starts it
	 * (Chung is the player, Hong idle, default Skill Stick settings) and the recorded controller input drives Chung, with
	 * a caption for each stage, until the script ends and the result is shown. The controller takes over again after.
	 * Returns false if the greybox is not running.
	 */
	bool PlayProof();
	bool IsPlayingProof() const { return bPlayingProof; }

	/**
	 * os.PlayShowcase: shows the captured footwork in the live greybox the way os.PlayProof plays the proof. A real
	 * match opening (the ceremony), then a scripted Chung advances, retreats, strafes, dashes, switches sides and back
	 * and changes guard, with a caption for each, while Hong stands in guard. With bQuitAfter the game exits two seconds
	 * after the script ends (for recording with -benchmark -fps=30 -dumpmovie).
	 */
	bool PlayShowcase(bool bQuitAfter);

private:
	void FinishProof();
	void DrawProofCaption(UCanvas* Canvas) const;
	void DrawOverlay(UCanvas* Canvas, APlayerController* Controller);
	void DrawWorld() const;
	void DrawInputPanel(UCanvas* Canvas, APlayerController* Controller) const;
	void UpdateInputLog();
	void PrintNewInputs();
	void HandleInvertToggle();
	void ShowLiveSticks(const FOpenStanceFighterControls& Controls) const;
	void GetFollowCameraPose(FVector& OutPosition, FRotator& OutRotation) const;
	/** The camera preset in use: Match unless os.CameraPreset chose another. */
	const struct FOpenStanceCameraPreset& GetCameraPreset() const;
	void UpdateCamera(float DeltaTime);
	/** The menu system for the local player, whose match model is the HUD's; null in a world with no local player. */
	UOpenStanceMenuSubsystem* GetMenu() const;

	/** Hands the HUD's model over to this match (names, demo off) and shows the match HUD. */
	void LinkMatchModel();

	/** The menu raised a match: restart this one, or travel to the chosen arena from the menu level. */
	UFUNCTION()
	void HandleMatchRequested(const FOpenStanceMatchSetup& Setup);

	/** The menu is returning to the main menu: leave the arena for the menu level. */
	void HandleLeaveMatch();

	bool IsMenuMap() const;

	FVector FindArenaOrigin() const;
	void SetDefaultPawnHidden(bool bHidden);
	void BuildBodies();
	void DestroyBodies();
	void UpdateBodies();

	/** The match referee: one of the six, placed and posed from Referee each tick, the voice line played for each call. */
	void BuildReferee();
	void UpdateReferee(float DeltaSeconds);
	void PlayRefereeVoice(const FOpenStanceRefereeCall& Call);
	FOpenStanceFighterControls PollController() const;

	/** One player's pad, read through that local player's controller only, so neither player's input reaches the other. */
	static FOpenStanceFighterControls PollPad(const APlayerController* PC);

	/** 1P vs 2P on the Sparring setup (Side Select gives player 1 a side, player 2 the other). */
	bool IsTwoPlayerMatch() const;

	/** Player 2's controller, made when a 1P vs 2P match starts (no split screen: both share the match camera). */
	APlayerController* GetPlayerTwo(bool bCreate);
	void RemovePlayerTwo();

	/** A pad dropped out mid-match: the match pauses until the player resumes it (GDD 7.10). */
	void HandleInputDeviceConnection(EInputDeviceConnectionState NewState, FPlatformUserId User, FInputDeviceId Device);
	FVector ToWorld(const FVector2D& Position, float Z = 0.0f) const;
	const UDataTable* GetMoveTable();

	FOpenStanceMatchSim Sim;

	UPROPERTY(Transient)
	TObjectPtr<UDataTable> MoveTable;

	UPROPERTY(Transient)
	TObjectPtr<AActor> Camera;

	/** Player 2's camera in a split-screen 1P vs 2P match: behind player 2's fighter, framed by DirectorTwo. */
	UPROPERTY(Transient)
	TObjectPtr<AActor> CameraTwo;

	/** The solid greybox fighters: one actor each, built from the engine's basic shapes (see BuildBodies for the part order). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> BodyActors;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> BodyParts;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> BodyMaterials;

	/**
	 * The fighters as real characters (os.GreyboxFighterMesh): each chosen fighter's match build (dobok and gear in the side's
	 * colour, one mesh; else the production Medium body with its head and gear following it), placed where the shape fighter would be and scrubbed through the technique's animation by combat phase. One
	 * pivot per fighter carries the turn (spins included) and jump lift; left-leg techniques play the clips' mirrored
	 * copies, since the placeholder technique clips are all authored right-leg from a left-lead stance. The guard clips are
	 * motion capture recorded right lead, so a left-lead fighter plays their mirrors. UOpenStanceFighterAnimInstance
	 * crossfades whenever the clip changes.
	 */
	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> FighterPivots;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USkeletalMeshComponent>> FighterBodies;

	/** The referee (GDD 8.5, 11.2): their character and the placeholder pose clip it shows. */
	UPROPERTY(Transient)
	TObjectPtr<AActor> RefereeActor;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> RefereeBody;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> RefereeShownClip;

	/** When the referee's current clip started (world seconds): Idle loops from it, a gesture plays once and holds. */
	double RefereeClipStart = 0.0;

	/** Voice lines that are not recorded yet, so each missing one is reported once. */
	TSet<FName> MissingRefereeVoice;

	/** The placeholder idle fighting stance, looped while a fighter is not attacking if the captured guards are missing. */
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> StanceAnimation;

	/**
	 * The captured guard loops (shot list IDL rows, Tools/Mocap): one per EOpenStanceGuard, looped while play is live, and
	 * the flat-footed guard, looped while it is not (ceremony, referee stops, the break). All are recorded right lead;
	 * left lead plays their _Mirror copies. Null where a clip is not imported; the placeholder stance stands in.
	 */
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> GuardLoops[4];

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> FlatFootedLoop;

	/** The captured guard changes, Low to High and Low to Cross; the reverse changes play them backwards. */
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> GuardChangeLowToHigh;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> GuardChangeLowToCross;

	/** Which guard each fighter body shows and the captured change it is playing into it, if any. */
	struct FGuardView
	{
		bool bStarted = false;
		EOpenStanceGuard Shown = EOpenStanceGuard::High;
		UAnimSequenceBase* Change = nullptr;   // one of the GuardChange clips (kept alive by those properties)
		bool bReverse = false;
		double ChangeStart = 0.0;
	};
	FGuardView GuardView[2];

	/**
	 * The other captured clips (Tools/Mocap/prepare_takes.py), by name (AS_Mocap_<Name>): the opening ceremony, the
	 * stance switch, the steps a dash plays, the travel loops held movement plays and the direct guard changes. All
	 * play in place (the simulation moves the fighter); right lead, with _Mirror copies for left lead.
	 */
	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UAnimSequenceBase>> MotionClips;

	/** What each fighter body plays from MotionClips: a one-shot it is finishing, and the travel loop's place. */
	struct FMotionView
	{
		UAnimSequenceBase* OneShot = nullptr;   // a switch or dash step, played on to its end after the move finishes
		float OneShotTime = 0.0f;
		float OneShotEnd = 0.0f;
		bool bOneShotMirror = false;
		UAnimSequenceBase* Travel = nullptr;
		float TravelTime = 0.0f;
		double LastTime = -1.0;
	};
	FMotionView MotionView[2];

	/** A MotionClips clip, or null if it is not imported. */
	UAnimSequenceBase* MotionClip(const TCHAR* Name) const;

	/**
	 * The ceremony, switch, dash or travel clip fighter Index shows this tick, its time, blend and whether to play its
	 * mirror; null when none applies (the guard then shows).
	 */
	UAnimSequenceBase* PickMotionClip(int32 Index, const struct FOpenStanceFighterSim& Fighter, float& OutTime, float& OutBlend, bool& bOutMirror);

	/** The clip each fighter body is showing. */
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> ShownAnimation[2];

	/** Builds the character fighters on the shape fighters' actors; returns false (shapes stay visible) if assets are missing. */
	bool BuildFighterMeshes();

	/** Places, mirrors and poses fighter Index for this tick. Overall is the fraction of the technique's clip. */
	void UpdateFighterMesh(int32 Index, const FVector& Base, const FQuat& BodyRotation, const struct FOpenStanceFighterSim& Fighter,
		const struct FOpenStanceAttackRequest* Attack, float Overall);

	/** The guard clip and time fighter Index shows when not attacking (a captured change or loop), or null without them. */
	UAnimSequenceBase* PickGuardClip(int32 Index, const struct FOpenStanceFighterSim& Fighter, float& OutTime, float& OutBlend);

	/** Mirrors the simulation into the match HUD while the menu's Match screen is showing. */
	FOpenStanceMatchModelSync ModelSync;
	bool bModelLinked = false;

	/** The fighter the controller drives: 0 is Chung, 1 is Hong (chosen on Side Select). */
	int32 PlayerIndex = 0;
	FDelegateHandle LeaveMatchHandle;

	int32 SeenContacts = 0;
	double FlashUntil[2] = { 0.0, 0.0 };
	bool bFlashing[2] = { false, false };

	FDelegateHandle DebugDrawHandle;
	FVector Origin = FVector::ZeroVector;
	EOpenStanceAIMode AIMode = EOpenStanceAIMode::Idle;
	FName CameraPreset = TEXT("Match");
	float Accumulator = 0.0f;

	/** Button presses and releases seen by os.ShowInput, oldest first, and the buttons held on the last tick. */
	TArray<FString> InputLog;
	TSet<FName> HeldButtons;

	/** How many of Chung's input events have already been printed on screen. */
	int32 PrintedInputEvents = 0;

	bool bPrevInvertToggle = false;

	/** A was down on the last tick, so one press skips one break. */
	bool bPrevSkipBreak = false;

	/** Player 2's Menu button was down on the last tick. */
	bool bPrevPlayerTwoMenu = false;

	/** This match is 1P vs 2P: the other fighter reads player 2's pad instead of the AI. */
	bool bTwoPlayers = false;

	FDelegateHandle DeviceConnectionHandle;

	/** Follows the match as the NPC referee: calls, gestures and where to stand. */
	FOpenStanceReferee Referee;

	/** Player 2's half of the split screen. */
	FOpenStanceCameraDirector DirectorTwo;

	/** Moves one match camera to its director's frame for FighterIndex: eased, or straight there on a cut. */
	void DriveCamera(AActor* CameraActor, FOpenStanceCameraDirector& CameraDirector, int32 FighterIndex, float DeltaTime);

	/** Picks and frames the match camera's shot (GDD 13): combat, ceremony, break, spin-score cuts, results. */
	FOpenStanceCameraDirector Director;

	/** The pause menu is holding the match: the camera holds too. */
	bool bCameraHeld = false;
	bool bAutoStartPending = false;
	bool bShowInput = false;
	bool bGreybox = false;
	bool bCombatDebug = false;
	bool bShowHitboxes = false;
	bool bTrainingDisplay = false;
	bool bCheatsUsed = false;

	/** os.PlayProof: the recorded script, the next step to feed, the caption showing and the result once it ends. */
	FOpenStanceGreyboxProof::FTrack ProofTrack;
	int32 ProofFrame = 0;
	FString ProofCaption;
	FString ProofResult;
	double ProofResultUntil = 0.0;
	bool bPlayingProof = false;

	/** os.PlayShowcase is playing through the proof's replay (its track is in ProofTrack); quit when it ends. */
	bool bShowcase = false;
	bool bQuitAfterShowcase = false;
	double ShowcaseQuitAt = 0.0;
};
