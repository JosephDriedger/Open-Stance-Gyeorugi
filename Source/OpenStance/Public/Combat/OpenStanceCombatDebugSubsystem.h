#pragma once

#include "CoreMinimal.h"
#include "Combat/OpenStanceAI.h"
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
class FOpenStanceShowcaseMatch;

/** How the opponent in a one-player match behaves (os.AIMode, GDD 16.8). */
UENUM()
enum class EOpenStanceAIMode : uint8
{
	/** Stands still. */
	Idle,
	/** Holds LT: the closed guard. */
	Block,
	/** Copies player 1's controls (debug). */
	Mirror,
	/** The AI opponent (FOpenStanceAIOpponent) at the setup's difficulty. */
	Normal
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
	/**
	 * Development (os.MatchMode, os.RefereeCall, os.SpectatorCamera): restart the match in a mode as if from its setup
	 * screen (Referee and Spectator with their first setup choices), make a referee call, pick a spectator view.
	 */
	void DevSetMatchMode(const FString& ModeName);
	bool DevRefereeCall(const FString& CallName, int32 FighterIndex);
	void DevSetSpectatorCamera(int32 View);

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

	/**
	 * os.AIDifficulty / os.AIStyle: the AI's level and style from the next match on, in place of the setup's difficulty
	 * and the fighter's own style. An empty string goes back to those.
	 */
	bool SetAIDifficulty(const FString& Difficulty, FString& OutMessage);
	bool SetAIStyle(const FString& Style, FString& OutMessage);

	/** The AI playing fighter Index (0 Chung, 1 Hong), or null if a controller or script plays it. */
	const FOpenStanceAIOpponent* GetAI(int32 Index) const { return Index >= 0 && Index < 2 && bAIFighter[Index] ? &AIFighters[Index] : nullptr; }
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
	bool PlayShowcase(bool bQuitAfter, bool bFalls = false, bool bMatch = false);

	/** Roster fighters (OpenStanceMenuContent::GetRoster indices) for Chung and Hong in place of the menu's, or -1: the
	 * os.PlayShowcase chung=<n> hong=<n> arguments, to play the showcase across heights and builds. CreatedFighter
	 * (chung=created) puts the saved Career fighter there. */
	int32 RosterOverride[2] = { -1, -1 };
	static constexpr int32 CreatedFighter = -2;

	/**
	 * The fighter on a side (0 Chung, 1 Hong): a RosterOverride, else the created Career fighter if the menu put it on this
	 * side (FOpenStanceMenuSession::CreatedFighterSide), else the menu's pick. OutKey is the premade fighter whose body
	 * and face it wears; OutLook the created fighter's look, null for a premade fighter. False if there is none.
	 */
	bool ResolveFighter(int32 Side, FOpenStanceFighterProfile& OutProfile, FString& OutKey, const FOpenStanceFighterAppearance*& OutLook);

	/** The fighter an os.CameraPreset angle is placed from (0 Chung, 1 Hong), or -1 for the player's: os.PlayShowcase
	 * from=chung|hong, to review a recording from either side. */
	int32 ViewFromOverride = -1;

	/** os.PlayShowcase guards|blocks: which script plays (FOpenStanceShowcaseMatch::EScript): the match, the guards review
	 * (each guard held, moved in and kicked from) or the blocks review (every kick into every guard and defence). */
	uint8 ShowcaseScript = 0;

	/** os.PlayShowcase split: the showcase plays as a 1P vs 2P match, on a side-by-side split screen. */
	bool bShowcaseSplit = false;

private:
	/** The created Career fighter as ResolveFighter last found it (the menu's, else the saved one). */
	FString CreatedName;
	FOpenStanceFighterAppearance CreatedLook;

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

	/**
	 * Referee Mode and Spectator Mode: a fighter's local player, on the controller chosen for it on the Versus screen
	 * (FighterPadIds); null when no controller was, and the AI plays the fighter.
	 */
	APlayerController* GetFighterPad(int32 FighterIndex, bool bCreate);

	/** Removes the fighters' local players and puts the official (local player 0) back on controller 0. */
	void RemoveFighterPads();

	/** Controller ids of the Chung and Hong pads in Referee and Spectator Mode, INDEX_NONE where the fighter stands. */
	int32 FighterPadIds[2] = { INDEX_NONE, INDEX_NONE };

	/** The referee's or spectator's controller this step: their calls and the camera (GDD 3.5). */
	void UpdateViewerInput(const FOpenStanceFighterControls& Viewer, float DeltaTime);
	/** The referee's or spectator's camera. */
	void DriveViewerCamera(float DeltaTime);
	/** What the referee or spectator can press now and the last call, for the HUD's prompt line. */
	FString BuildViewerPrompt() const;
	/** The gam-jeom wheel while X is held (Referee Mode). */
	void DrawViewerPrompts(UCanvas* Canvas) const;
	/** A player knocked down under the count: tap A to get up, with the time left on the floor against the count. */
	void DrawGetUpPrompt(UCanvas* Canvas) const;
	/** The spectator's views, LB and RB through them. */
	static const TArray<FString>& GetSpectatorCameraNames();
	/** The referee player makes a call; LastRefereeCall says what it was, or that it does nothing now. */
	void MakeRefereeCall(EOpenStanceRefereeCommand Command, const FString& Term, const FString& Reason = FString());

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

	/** The take last played for each voice line, so a repeated call never plays the same take twice running. */
	TMap<FName, int32> LastRefereeTake;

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

	/** PickReactionClip: the hit reaction, block, evade or held defence fighter Index shows. */
	struct FReactionView
	{
		UAnimSequenceBase* Clip = nullptr;
		float Time = 0.0f;
		float Peak = -1.0f;        // a held defence holds here while LT is held
		float End = 0.0f;
		bool bMirror = false;
		int32 Defense = -1;        // the EOpenStanceGuarding being held, or -1
	};
	FReactionView ReactionView[2];

	/**
	 * The technique fighter Index last showed, to play on from where it was when a stop in play cuts it short (a knockdown
	 * count, the end of a round): cut, the guard blended the kicking leg down from head height in a fifth of a second.
	 */
	struct FTechniquePlayOut
	{
		TWeakObjectPtr<UAnimSequenceBase> Clip;
		float Time = 0.0f;
		bool bMirror = false;
		bool bKick = false;
		bool bPlaying = false;
		FOpenStanceAttackRequest Attack;   // its travel carries on with it (UpdateTechniqueTravel)
	};
	FTechniquePlayOut PlayOut[2];

	/** Whether each fighter was chambering a kick, or in a spinning one, the frame before: how a hit then catches them. */
	bool bWasChambered[2] = { false, false };
	bool bWasSpinning[2] = { false, false };

	/** Starts the defender's reaction to a new contact: by zone and severity, or the block or evade that stopped it. */
	void StartReaction(const struct FOpenStanceContact& Contact);

public:
	/**
	 * The captured clip (AS_Mocap_<name>) a defender reacts to Contact with, or null when none plays (a knockdown falls
	 * instead). Head or trunk by the zone, minor, normal or heavy by the severity; below the belt the groin hit; caught
	 * chambering a kick or mid-spin, those reactions; a block by the arm on the side the technique comes from; a sway.
	 */
	static const TCHAR* ReactionClipName(const struct FOpenStanceContact& Contact, const struct FOpenStanceFighterState& Defender,
		const struct FOpenStanceAttackRequest* Attack, bool bWasChambered, bool bWasSpinning);

private:

	/** The reaction or held defence clip fighter Index shows now, or null (an attack, footwork or nothing to react to). */
	UAnimSequenceBase* PickReactionClip(int32 Index, const struct FOpenStanceFighterSim& Fighter, float& OutTime, float& OutBlend, bool& bOutMirror);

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

	/**
	 * Scoring by collision: hands the match where each fighter's animated skeleton is (head, spine, clavicles, foot guards,
	 * gloves; FOpenStanceMatchSim::SetFighterPose), before it steps. A fighter with no skeleton showing gets none, and
	 * the match falls back to the synthetic strike path for it.
	 */
	void PushFighterPoses();

	/**
	 * Knockdowns (GDD 8.10): a knocked-down fighter falls by physics, its ragdoll (Tools/Unreal/build_ragdolls.py,
	 * /Game/Characters/Fighters/Ragdoll/PHYS_<mesh>) pushed by the hit away from the attacker, so it lands wherever the
	 * hit sends it; a failed landing only lets go. Once down, it gets up from where it lies: the landed pose blends into
	 * the get-up for how it lies (AS_GetUp_Back, _Front, _Side and their _Mirror, Tools/Blender/build_getups.py), placed
	 * on the landed body and timed to end as the match stands the fighter up. True while the fall drives the body.
	 */
	bool UpdateFall(int32 Index, const struct FOpenStanceFighterSim& Fighter);
	bool StartRagdoll(int32 Index, const struct FOpenStanceFighterSim& Fighter);
	void StartGetUp(int32 Index, const struct FOpenStanceFighterSim& Fighter, float SecondsLeft);
	/** A body-kick knockdown: no ragdoll, the fighter sinks onto a knee, stays down, and rises (AS_GetUp_Kneel). */
	bool StartKneel(int32 Index, const struct FOpenStanceFighterSim& Fighter);
	void EndFall(int32 Index);

	struct FFallView
	{
		bool bRagdoll = false;
		bool bGettingUp = false;
		bool bKneeling = false;
		double GetUpStart = 0.0;
		float GetUpRate = 1.0f;
		float StartYaw = 0.0f;
		UAnimSequenceBase* GetUp = nullptr;
	};
	FFallView FallView[2];

	/** os.PlayShowcase match: the director driving both fighters (FOpenStanceShowcaseMatch), while it plays. */
	TSharedPtr<FOpenStanceShowcaseMatch> ShowcaseMatch;

	/** Each fighter's facing (degrees) and place as shown, eased where the simulation jumps (see the per-step update). */
	float ShownYaw[2] = { 0.0f, 0.0f };
	FVector ShownBase[2] = { FVector::ZeroVector, FVector::ZeroVector };
	bool bShownInit[2] = { false, false };
	static constexpr float ShownTurnLimitDegrees = 20.0f;   // per 60 Hz step
	static constexpr float ShownMoveLimitCm = 12.0f;
	/** The kick each fighter's guard arm layer belongs to (its attack serial) and the stance it was thrown from. */
	int32 LayerSerial[2] = { -1, -1 };
	bool bLayerRightLead[2] = { true, true };

	/** UpdateTechniqueTravel: how far a captured technique's clip has carried the fighter, per fighter. */
	struct FTechniqueTravel
	{
		bool bActive = false;
		int32 Serial = -1;
		FVector PelvisStart = FVector::ZeroVector;            // component space, as the technique started
		FVector2D Applied = FVector2D::ZeroVector;            // moved in the match this technique (match plane, cm)
		FVector2D Held = FVector2D::ZeroVector;               // how far the clip has carried the hips: the mesh's hold
		FVector2D ResidualStart = FVector2D::ZeroVector;      // what earlier techniques moved, easing out of the mesh
		float ResidualAge = 0.0f;
		bool bFollowing = false;                              // after it: the hold follows the clip's hips back over the feet
		FVector2D Following = FVector2D::ZeroVector;          // the hold while following (match plane, cm)
		TWeakObjectPtr<const UAnimSequenceBase> Clip;         // the technique's clip, as last shown
		FVector2D CurrentResidual() const;
	};
	FTechniqueTravel Travel[2];

	/** Frames os.PlayShowcase has waited for shaders and textures before its first step. */
	int32 ShowcaseWarmUpFrames = 0;

	/** The get-ups: Back, Front, Side, then their _Mirror (right lead; lying on the left side); then Kneel, Kneel_Mirror. */
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> GetUpClips[8];

	/** The mat a falling body lands on (an invisible floor under the arena). */
	UPROPERTY(Transient)
	TObjectPtr<AActor> FallFloor;

	/** Places, mirrors and poses fighter Index for this tick. Overall is the fraction of the technique's clip. */
	void UpdateFighterMesh(int32 Index, const FVector& Base, const FQuat& BodyRotation, const struct FOpenStanceFighterSim& Fighter,
		const struct FOpenStanceAttackRequest* Attack, float Overall);

	/**
	 * Fighter Index's kick targets this frame, in world space: the head ball's centre and the front of the protector. The
	 * KickTarget_Head and KickTarget_Body sockets on the fighter's skeleton when it has them (Tools/Unreal/
	 * add_kick_target_sockets.py; artists may move them), otherwise the same places from the bones. Hit registration's
	 * head zone and the kicking leg's aim both use them. False with no body.
	 */
	bool GetKickTargets(int32 Index, FVector& OutHead, FVector& OutBody) const;

	/** Moves fighter Index in the match as its captured technique's clip carries the hips, and holds the mesh back by it. */
	void UpdateTechniqueTravel(int32 Index, const FVector& Base, const struct FOpenStanceFighterSim& Fighter,
		const struct FOpenStanceAttackRequest* Attack, bool bFlipped);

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
	EOpenStanceAIMode AIMode = EOpenStanceAIMode::Normal;

	/** The AI fighters (GDD 11.1): the opponent of a one-player match, and in Referee and Spectator Mode any fighter no
	 *  controller plays, so two AI fighters can spar each other. */
	FOpenStanceAIOpponent AIFighters[2];
	bool bAIFighter[2] = { false, false };

	/** os.AIDifficulty and os.AIStyle overrides, or unset. */
	TOptional<EOpenStanceAIDifficulty> ForcedAIDifficulty;
	TOptional<EOpenStanceAIStyle> ForcedAIStyle;

	/** Sets up the AI fighters for the match about to start. */
	void SetUpAIFighters();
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

	/** The round whose break has put the pause menu up (0: none yet this match), so it opens once per break. */
	int32 BreakPausedRound = 0;

	/** The longest the break waits for the referee's KEU-MAN gesture before the pause menu opens anyway (Referee Mode has
	 * no NPC gesture). */
	static constexpr float BreakPauseMaxSeconds = 3.0f;

	/** Player 2's Menu button was down on the last tick. */
	bool bPrevPlayerTwoMenu = false;

	/** This match is 1P vs 2P: the other fighter reads player 2's pad instead of the AI. */
	bool bTwoPlayers = false;

	/**
	 * Referee Mode (GDD 3.5) and Spectator Mode: the controller left in the middle of the Versus screen officiates or
	 * watches (as local player 0); the fighters are played on the controllers on the sides (bFighterPads when either
	 * has one), and stand otherwise.
	 */
	bool bRefereeMode = false;
	bool bSpectatorMode = false;
	bool bFighterPads = false;
	/** Referee Mode: the selected fighter (LB Chung, RB Hong), the gam-jeom wheel while X is held. */
	int32 RefereeSelected = 0;
	bool bReasonWheelOpen = false;
	int32 ReasonIndex = 0;
	/**
	 * Referee Mode's camera (setup's Camera): 0 switches, side-on while play is live and third-person behind the referee
	 * at every stop (the ceremony, kal-yeo, a gam-jeom, a count, the round's end); 1 always third-person, behind the referee; 2 side-on.
	 */
	int32 RefereeCameraMode = 0;
	/** The view the referee's or spectator's camera showed last tick: a change of view cuts instead of panning. */
	FString ShownViewerView;
	/** The referee's or spectator's controls on the last step, for presses. */
	FOpenStanceFighterControls PrevViewer;
	/** The referee's last call (or that it did nothing then), shown for a moment. */
	FString LastRefereeCall;
	double LastRefereeCallTime = -10.0;
	/** Spectator Mode: the view, its zoom and orbit, the other side of the mat, the free camera, the prompts on or off. */
	int32 ViewerCamera = 0;
	float ViewerZoom = 1.0f;
	float ViewerOrbitDeg = 0.0f;
	bool bViewerFlip = false;
	bool bViewerPrompts = true;
	FVector FreeCameraPosition = FVector::ZeroVector;
	FRotator FreeCameraRotation = FRotator::ZeroRotator;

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
