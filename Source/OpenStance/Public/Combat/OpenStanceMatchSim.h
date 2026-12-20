#pragma once

#include "CoreMinimal.h"
#include "Combat/OpenStanceCombatMachine.h"
#include "Combat/OpenStanceFootwork.h"
#include "Combat/OpenStanceHit.h"
#include "Combat/OpenStanceMatchRules.h"
#include "Combat/OpenStancePenalties.h"
#include "Combat/OpenStanceSkillStick.h"
#include "Menu/OpenStanceMenuTypes.h"

class UDataTable;

/** Everything one player's controller does in a frame, in Xbox names. The left stick is in the fighter's frame. */
struct OPENSTANCE_API FOpenStanceFighterControls
{
	FVector2D LeftStick = FVector2D::ZeroVector;
	FVector2D RightStick = FVector2D::ZeroVector;
	bool bA = false; // switch sides
	bool bB = false; // dash
	bool bX = false; // punch
	bool bY = false; // jump tap
	bool bLB = false;
	bool bRB = false;
	bool bLT = false;
	bool bRT = false;
	EOpenStanceDPad DPad = EOpenStanceDPad::None;
};

/** Clinch rules (GDD 6.4, 8.4, 11.3). Starting values, tuned in playtests. */
struct OPENSTANCE_API FOpenStanceClinchTuning
{
	/** Centres this close mean chest-to-chest contact: two 35 cm capsules touching, plus a little. */
	float ContactRangeCm = 76.0f;

	/** The referee calls kal-yeo this long into a clinch. Under the 2 s a Referee Mode player has before the call is late. */
	float RefereeCallSeconds = 0.8f;

	/** Grabbing, holding or pushing for longer than this is a gam-jeom for the fighter pressing in (GDD 8.4). */
	float HoldFoulSeconds = 1.0f;

	/** The referee steps between the fighters: their centres end this far apart. */
	float SeparationCm = 120.0f;

	/** Seconds from kal-yeo to kye-sok; play is stopped and the clock holds. */
	float StoppageSeconds = 0.8f;
};

/** What a fighter holding LT is doing with the Skill Stick (GDD 8.8). */
enum class EOpenStanceGuarding : uint8
{
	/** LT alone: the hands and arms close the guard over the trunk, against punches and body kicks. */
	ClosedGuard,

	/** LT + RS Up: the high guard, against head kicks; the trunk is open. */
	HighBlock,

	/** LT + RS Down: a leg lifted to check a body kick; held over 3 s it is leg lifting (GDD 8.4). */
	LegCheck,

	/** LT + RS Left/Right: a sway or step off the line. In time it evades anything; late, it covers nothing. */
	Sway
};

/** Active Defense answers (GDD 8.8). Starting values, tuned in playtests. */
struct OPENSTANCE_API FOpenStanceDefenseTuning
{
	/** Right-stick travel that reads as a direction under LT. */
	float StickThreshold = 0.5f;

	/** A sway evades for this long after it starts; after that the fighter stands off line with no guard up. */
	float SwayEvadeSeconds = 0.35f;

	/** How far a sway steps the fighter sideways. */
	float SwayStepCm = 40.0f;
};

/**
 * Guard readiness (GDD 8.7): a guard changes how quickly techniques start and defenses come up, never a stat. Startup
 * scales multiply the technique's startup; 1 is Mixed, the balanced guard. Starting values, tuned in playtests.
 */
struct OPENSTANCE_API FOpenStanceGuardTuning
{
	/** High: the quickest guard to throw a head kick from and the slowest to start a body kick from. */
	float HighHeadStartup = 0.9f;
	float HighBodyStartup = 1.15f;

	/** Low: the quickest to start a body kick from, and the slowest to throw to the head. */
	float LowBodyStartup = 0.9f;
	float LowHeadStartup = 1.1f;

	/** Cross: a quick guard for the body. */
	float CrossBodyStartup = 0.95f;

	/** LT + RS Up raises the high block this fast, and slower from Low, the slowest guard to defend a head kick from. */
	float RaiseHighBlockSeconds = 0.05f;
	float RaiseHighBlockFromLowSeconds = 0.2f;

	/** The startup multiplier for a technique thrown from Guard at Target (a punch counts as a body technique). */
	float GetStartupScale(EOpenStanceGuard Guard, bool bHead) const
	{
		switch (Guard)
		{
		case EOpenStanceGuard::High: return bHead ? HighHeadStartup : HighBodyStartup;
		case EOpenStanceGuard::Low: return bHead ? LowHeadStartup : LowBodyStartup;
		case EOpenStanceGuard::Cross: return bHead ? 1.0f : CrossBodyStartup;
		default: return 1.0f;
		}
	}
};

/**
 * How hard a landed hit lands (GDD 8.10): the technique's authored reaction, moved a step by its impact against the
 * defender's Composure and stamina. Starting values, tuned in playtests.
 */
struct OPENSTANCE_API FOpenStanceSeverityTuning
{
	/** A defender on low stamina takes hits this much harder. */
	float TiredDefenderScale = 1.2f;

	/** Effective impact under this share of the technique's own is a step lighter; at or over StepUpFrom a step heavier. */
	float StepDownBelow = 0.9f;
	float StepUpFrom = 1.15f;
};

/** The referee's count over a fighter a landed hit knocked down (GDD 8.5, 8.10). Starting values. */
struct OPENSTANCE_API FOpenStanceCountTuning
{
	/** One count each this many seconds, HANA to YEODEOL. */
	float SecondsPerCount = 1.0f;
	int32 CountTo = 8;

	/** After YEODEOL, kye-sok this long later once the fighter is up. */
	float ResumeAfterSeconds = 0.5f;
};

/**
 * How long a hit keeps a fighter down, and getting up against the count (GDD 8.5, 8.10): the harder the hit landed (its
 * impact with the attacker's Power, over the defender's Composure, against the technique's own), the longer the fall,
 * and a head knockdown longest. Tapping A while down cuts the time; a fighter not up by YEODEOL loses by RSC. Starting
 * values, tuned in playtests.
 */
struct OPENSTANCE_API FOpenStanceKnockdownTuning
{
	/** A knockdown at the technique's own force. */
	float BaseSeconds = 3.0f;
	/** Added for each whole technique's worth of force over its own (1.15 times its force: 1.8 s more). */
	float SecondsPerForce = 12.0f;
	/** Added when the hit was to the head, or caught the fighter in the air. */
	float HeadSeconds = 3.0f;
	float AirborneSeconds = 1.0f;
	float MaxSeconds = 14.0f;

	/** Each press of A while down cuts this much, to no less than FloorSeconds from the fall. */
	float SecondsPerPress = 0.2f;
	float FloorSeconds = 1.5f;

	/** Seconds on the floor for a knockdown: Force is the effective impact over the technique's own. */
	float GetSeconds(float Force, bool bHead, bool bAirborne) const
	{
		const float Seconds = BaseSeconds + SecondsPerForce * FMath::Max(Force - 1.0f, 0.0f) + (bHead ? HeadSeconds : 0.0f) + (bAirborne ? AirborneSeconds : 0.0f);
		return FMath::Min(Seconds, MaxSeconds);
	}
};

/** Where a clinch is: none, held while the referee is on the way, or the referee separating the fighters. */
enum class EOpenStanceClinchPhase : uint8
{
	None,
	Held,
	Separating
};

/** What the referee player calls in Referee Mode (GDD 3.5, 8.5). */
enum class EOpenStanceRefereeCommand : uint8
{
	/** D-pad Up: CHARYEOT, then KYEONGRYE (in the ceremony, and the final bow). */
	AttentionOrBow,
	/** D-pad Down: JOON-BI. */
	Ready,
	/** A: SHI-JAK to start a round, KYE-SOK to continue after a stop. */
	StartOrContinue,
	/** B: KAL-YEO, stopping play (and parting a clinch). */
	Break,
	/** Y: KEU-MAN, stopping play, and the call that ends a round. */
	Stop,
	/** X, released: GAM-JEOM to the selected fighter, for a reason off the wheel. */
	GamJeom,
	/** RT, after the final KEU-MAN: the selected fighter's hand raised as the winner. */
	RaiseHand
};

/** A foul the automatic detection saw while the referee player had the calls: the answer key their calls are graded on. */
struct OPENSTANCE_API FOpenStanceAnswerKeyEntry
{
	double Time = 0.0;
	int32 Fighter = 0;
	FString Reason;
};

/** One line of what happened in a match, for the overlay's feed and the greybox proof's record. */
struct OPENSTANCE_API FOpenStanceMatchLogEntry
{
	double Time = 0.0;
	EOpenStanceSide Side = EOpenStanceSide::Chung;
	FString Text;
};

/** One fighter in the simulation: the runtime state plus the systems that drive it. */
struct OPENSTANCE_API FOpenStanceFighterSim
{
	EOpenStanceSide Side = EOpenStanceSide::Chung;
	FOpenStanceFighterState State;
	FOpenStanceMotionState Motion;
	FOpenStanceSkillStickRecognizer Recognizer;
	FOpenStanceCombatMachine Machine;
	FOpenStanceHitRegistry Registry;

	/**
	 * The fighter's build's chest protector (OpenStanceProtectorProfiles), set before StartMatch; it survives the restart.
	 * With one the trunk scores only on its shell and the fighter stands at the build's height. Null: the plain trunk
	 * cylinder and the reference height.
	 */
	const FOpenStanceProtectorProfile* Protector = nullptr;

	/** Stick path of the last gestures and what became of them, newest last, for the overlay. */
	TArray<FOpenStanceInputEvent> RecentInput;

	/** Every input event so far, so a reader can tell how many are new when RecentInput has dropped old ones. */
	int32 InputEventCount = 0;

	/** X was down on the last step, so a held button throws one punch. */
	bool bPrevPunch = false;

	/** Play was not live on the last step (ceremony, referee stop, break, finished), so the controls were ignored. */
	bool bInputLocked = false;

	/** The next hit that scores on this fighter knocks it down, whatever its reaction would have been: os.PlayShowcase
	 *  match shows each kind of knockdown with it. The hit still has to land; the flag clears when it does. */
	bool bNextHitKnocksDown = false;

	/**
	 * Presses (EOpenStanceHeldControl bits) still down from before play went live again. Each is ignored until released,
	 * so a button or stick held through kye-sok or the break skip cannot fire on the first frame of play.
	 */
	uint8 HeldThroughLock = 0;

	/** Why each of this fighter's gam-jeom was given across the match, oldest first, for the HUD and the results page. */
	TArray<FString> PenaltyReasons;

	/** Under LT: which defense is up, how long it has been up, and how long a sway has run. */
	EOpenStanceGuarding Guarding = EOpenStanceGuarding::ClosedGuard;
	float GuardingElapsed = 0.0f;
	float SwayElapsed = 0.0f;

	/** Seconds the high block takes to come up from this fighter's guard; set each step for GetBody. */
	float HighBlockRaiseSeconds = 0.05f;

	/** Career attribute that weighs against a hit's impact (GDD 5.4, 8.10); Equal Terms holds it at 70. */
	int32 ComposureAttribute = 70;

	/** Career attribute for how hard this fighter's techniques land (GDD 5.4): the impact margin over the trunk threshold
	 * and the reaction it causes, and so how long a knockdown keeps the opponent down. Equal Terms holds it at 70. */
	int32 PowerAttribute = 70;

	/** A was down last step, so each new press while knocked down counts once. Presses this fall, for the HUD and tests. */
	bool bGetUpHeld = false;
	int32 GetUpPresses = 0;

	/** The skeleton's pose this frame (SetFighterPose): when valid, strikes and zones are where the body really is. */
	FOpenStanceFighterPose Pose;

	/** Career attribute for head-kick height (GDD 5.4): how far over the defender's head the foot goes. Equal Terms: 70. */
	int32 FlexibilityAttribute = 70;

	/** Where this fighter's head kick peaks, cm above its root (FOpenStanceHitRegistry::HeadKickHeightCm), updated
	 * through each attack for the animation to bend the kicking leg to. */
	float HeadKickHeightCm = 0.0f;

	/** Where this fighter's body kick peaks, cm above its root: on the opponent's protector, whatever their heights
	 * (FOpenStanceHitRegistry::TrunkKickHeightCm). Updated through each attack, as HeadKickHeightCm. */
	float TrunkKickHeightCm = 0.0f;

	/** Attacks this fighter blocked or evaded this match, for the overlay and Results. */
	int32 Blocks = 0;

	/** Running timers for the penalties the referee watches for (GDD 8.4). */
	FOpenStancePenaltyWatch Watch;

	/** This round's points, penalties and tie-break counts; State.Score and State.GamJeom mirror its round numbers. */
	FOpenStanceRoundTally Round;

	/** Gam-jeom across the whole match, for the 10-gam-jeom match limit. */
	int32 MatchGamJeom = 0;

	int32 RoundWins = 0;

	/** The attack whose active phase was last counted in Round.ActiveAttacks. */
	int32 CountedActiveSerial = 0;

	/** What the last attack resolved to and how it ended. */
	FString LastMove = TEXT("-");
	FString LastTarget = TEXT("-");
	FString LastLeg = TEXT("-");
	FString LastResult = TEXT("-");

	/**
	 * Career attributes that change stamina (GDD 5.4): Stamina sizes the pool and Recovery the regeneration. Ignored under
	 * Equal Terms, which holds every attribute at 70. Set before StartMatch.
	 */
	int32 StaminaAttribute = 70;
	int32 RecoveryAttribute = 70;

	/** The lead leg and guard the fighter starts the match with (a created fighter's defaults, GDD 10.1). Set before StartMatch. */
	EOpenStanceStance StartStance = EOpenStanceStance::RightLead;
	EOpenStanceGuard StartGuard = EOpenStanceGuard::High;

	/** This fighter's regeneration per second, from the rules and its Recovery attribute; set by StartMatch. */
	float RegenPerSecond = 15.0f;

	/** Seconds since stamina was last spent; regeneration starts after RegenDelaySeconds (GDD 8.9). */
	float SinceSpend = 0.0f;
	float PreviousStamina = FOpenStanceFighterState::FullStamina;

	FVector2D PreviousTipXY = FVector2D::ZeroVector;
	FVector PreviousTip = FVector::ZeroVector;
	bool bContactThisAttack = false;
	int32 ResolvedSerial = 0;

	FOpenStanceFighterBody GetBody() const;
};

/**
 * Two fighters and the rules between them, with no actors or rendering (GDD 16.3): the Skill Stick recognizer, footwork,
 * combat state machine and hit registration of each fighter, the score, and the match state. The greybox proof, the
 * automation tests and the debug overlay all run on this; gameplay owns these numbers and the HUD only reads them.
 */
/**
 * Watches what each fighter's Skill Stick recognizer sees, step by step, without changing it: the input drill
 * (os.InputDrill) records practitioners' takes through it (FOpenStanceInputTake).
 */
class OPENSTANCE_API IOpenStanceInputTap
{
public:
	virtual ~IOpenStanceInputTap() = default;

	/**
	 * One fighter's step, called just after the recognizer ran: the frame and the stance it read, its clock before the step,
	 * and the events it reported.
	 */
	virtual void OnFighterInput(int32 Fighter, float DeltaSeconds, const FOpenStanceInputFrame& Frame, const FOpenStanceFighterState& State,
		double RecognizerClockBefore, const TArray<FOpenStanceInputEvent>& Events) = 0;
};

class OPENSTANCE_API FOpenStanceMatchSim
{
public:
	/** Fighters 0 and 1 are Chung and Hong. */
	FOpenStanceFighterSim Fighters[2];
	FOpenStanceMatchStatus Match;
	FOpenStanceMovementTuning Movement;
	FOpenStanceHitTuning Hits;
	FOpenStanceClinchTuning ClinchRules;
	FOpenStanceRoundTuning RoundRules;
	FOpenStanceStaminaTuning StaminaRules;
	FOpenStancePenaltyTuning PenaltyRules;
	FOpenStanceDefenseTuning DefenseRules;
	FOpenStanceGuardTuning GuardRules;
	FOpenStanceSeverityTuning SeverityRules;
	FOpenStanceCountTuning CountRules;
	FOpenStanceKnockdownTuning KnockdownRules;

	/** The referee is counting over a knocked-down fighter: play is stopped and the clock holds. */
	bool IsCounting() const { return bCounting; }

	/** The count reached so far (0 before HANA), and over which fighter: the first one down when both are. */
	int32 GetCount() const { return CountSaid; }
	int32 GetCountedFighter() const { return CountFighter; }

	/** Whether the count is over this fighter: one count covers both when both are knocked down (WT Article 18.1.6). */
	bool IsCountedFighter(int32 Index) const { return bCounting && Index >= 0 && Index < 2 && bCountedFighter[Index]; }

	/** How hard a hit landed against the technique's own force: its impact over the defender's Composure, heavier on a
	 *  tired defender. 1 is the technique as authored; the reaction steps up from StepUpFrom, a knockdown lasts longer. */
	static float HitForce(float Impact, float TechniqueImpact, int32 Composure, bool bDefenderLowStamina, const FOpenStanceSeverityTuning& Tuning);

	/**
	 * The reaction a landed hit causes (GDD 8.10): the authored one, a step lighter when the effective impact is well
	 * under the technique's own (a tired attacker, a composed defender), a step heavier when well over it (a tired or
	 * rattled defender). Impact already carries the attacker's low-stamina cut.
	 */
	static EOpenStanceReactionSeverity ResolveSeverity(EOpenStanceReactionSeverity Authored, float Impact, float TechniqueImpact, int32 Composure,
		bool bDefenderLowStamina, const FOpenStanceSeverityTuning& Tuning);

	/** Seconds since a technique of either fighter last reached its active phase, while play runs (the passivity timer). */
	float PassivityElapsed = 0.0f;

	/** Every attribute at 70, so only skill decides (GDD 5.6). The default in Sparring and Tournament. */
	bool bEqualTerms = true;

	/** The Casual ruleset: fouls are noted but give no gam-jeom and never stop play. */
	bool bNoGamJeom = false;

	/**
	 * A fighter reeling from a hit (Hit Reaction or Staggered) cannot be scored on again until it recovers, as a referee
	 * would step in; the follow-up lands but registers nothing. Off by default: under trial in the AI tuning (a stagger
	 * outlasts a head kick's startup, so a hit that staggers otherwise guarantees the next one).
	 */
	bool bProtectReeling = false;

	/**
	 * Referee Mode (GDD 3.5): the player is the referee and their calls run the match. Nothing starts, stops or resumes
	 * play on its own: the ceremony, each round's start, separating a clinch, the resume after any stop, the knockdown
	 * count (while the referee holds LT), the call that ends a round and the winner's hand all wait for RefereeCall. The
	 * automatic penalty detection (8.4) still runs, but only fills AnswerKey; only the referee's gam-jeom count. Set
	 * before StartMatch.
	 */
	bool bRefereeCalls = false;

	/**
	 * The referee player's call. FighterIndex names the fighter for a gam-jeom or the raised hand (0 Chung, 1 Hong), and
	 * Reason the gam-jeom's reason (GetRefereeReasons). Returns false for a call that does nothing at this moment of the
	 * match (KYE-SOK in a held clinch, a raised hand before the end), which the referee's grade can count as a wrong call.
	 */
	bool RefereeCall(EOpenStanceRefereeCommand Command, int32 FighterIndex = 0, const FString& Reason = FString());

	/** Referee Mode: the referee holds LT over a knocked-down fighter, and the count runs while it is held. */
	void SetRefereeCounting(bool bHeld) { bRefereeCounting = bHeld; }

	/** The gam-jeom reasons on the referee's wheel, clockwise from RS Up (GDD 8.4). */
	static const TArray<FString>& GetRefereeReasons();

	/** Referee Mode: every foul the detection saw, for grading the referee's calls. */
	TArray<FOpenStanceAnswerKeyEntry> AnswerKey;

	/** Referee Mode: the referee raised a hand after the final KEU-MAN, and whether it was the match winner's. */
	bool bHandRaised = false;
	bool bRaisedRightHand = false;

	/**
	 * Sets the rules from the setup screen's choices, as shown on screen (FOpenStanceMatchSetup::Choices): Ruleset
	 * ("World Taekwondo", "Casual (No Gam-jeom)", "Golden Point"), Rounds ("Best of 3", "Single Round"), RoundLength
	 * ("2:00", "1:30", "1:00") and PointGap ("12", "20", "Off"). Missing rows keep the WT default. Call before StartMatch.
	 */
	void ApplyChoices(const TMap<FName, FString>& Choices);

	/** Counts up with every log entry, so a reader can tell what is new when the log has dropped old ones. */
	int32 LogEventCount = 0;

	EOpenStanceClinchPhase ClinchPhase = EOpenStanceClinchPhase::None;

	/** Seconds into the current clinch. */
	float ClinchElapsed = 0.0f;

	bool IsInClinch() const { return ClinchPhase != EOpenStanceClinchPhase::None; }

	/** Every score, penalty and miss since the match began. */
	TArray<FOpenStanceMatchLogEntry> Log;

	/** Every contact the hit registry produced, in order. */
	TArray<FOpenStanceContact> Contacts;

	/** Development cheat: stamina never drains (os.InfiniteStamina). */
	bool bInfiniteStamina = false;

	/** Sees every fighter's Skill Stick input as it is read (the input drill). Not owned; a copy of the sim keeps the pointer, so clear it on copies. */
	IOpenStanceInputTap* InputTap = nullptr;

	double Time = 0.0;

	/** Sets the move table the recognizer's gestures are looked up in. The table must outlive the simulation. */
	void SetMoveTable(const UDataTable* InTable) { MoveTable = InTable; }

	/** Every round played so far, in order, for the referee, the HUD and the results page. */
	TArray<FOpenStanceRoundResult> RoundHistory;

	/** Set when the match is Finished. */
	EOpenStanceSide MatchWinner = EOpenStanceSide::Chung;
	EOpenStanceRoundEnd MatchEnd = EOpenStanceRoundEnd::None;

	/**
	 * Places the fighters on their start marks facing each other and starts the opening ceremony (Match.State Ready),
	 * then play. With RoundRules.CeremonySeconds at 0 play starts at once.
	 */
	void StartMatch(float DistanceCm = 200.0f);

	/**
	 * One fixed step. The controls only reach the fighters while play is live (Running): through the opening ceremony,
	 * a referee stop, the break and after the match they are ignored, and a press held over the moment play resumes
	 * counts only once it has been released.
	 */
	void Step(float DeltaSeconds, const FOpenStanceFighterControls& Chung, const FOpenStanceFighterControls& Hong);

	/**
	 * Scoring by collision: the view that animates fighter Index hands over where its skeleton is (head, torso, foot guards,
	 * gloves), each frame before Step. Its strikes then sweep along the animated foot or glove and land only by touching
	 * the defender's posed head or protector. An invalid pose (or none) falls back to the synthetic strike path.
	 */
	void SetFighterPose(int32 Index, const FOpenStanceFighterPose& Pose);

	/**
	 * Moves fighter Index by Delta (cm, in the match's plane) as its technique's captured clip carries the body: a back-leg
	 * or spinning kick lands a stance length forward. The presentation calls it each frame from the clip's hips; with no
	 * bodies nothing calls it. The move goes along Delta only as far as TechniqueTravelMarginCm outside the clinch's contact
	 * range (fighters already closer only move apart), so a kick never carries its thrower into, or past, the opponent.
	 * Returns the move made.
	 */
	FVector2D MoveFighterWithTechnique(int32 Index, const FVector2D& Delta);
	// 100 cm between centres with the 76 cm contact range: at 86 the turned shoulders and guard arms of a back-leg kick
	// went into the opponent's protector.
	static constexpr float TechniqueTravelMarginCm = 24.0f;

	/** The controls fighter Index acts on this step: Raw while play is live, nothing otherwise (see Step). */
	FOpenStanceFighterControls GateControls(int32 Index, const FOpenStanceFighterControls& Raw);

	/**
	 * The pause menu is open: the presses that work the menu (A on Resume, the stick and D-pad) must not reach the
	 * fighters when play comes back, so each counts again only once released, as after a referee stop.
	 */
	void LockInput();

	/** Local play may skip the break between rounds (GDD 8.2): the next round starts on the next step. */
	bool SkipBreak();

	/** Seconds left in the opening ceremony or the round break; 0 otherwise. */
	float GetPauseSecondsLeft() const;

	/** Cheats. Setting the clock and score changes the match, not the rules. The score is the current round's. */
	void SetScore(int32 Chung, int32 Hong);
	void SetClock(float Seconds);

	void AddLog(EOpenStanceSide Side, const FString& Text);

	/** A gam-jeom for one fighter: the opponent gets the point (GDD 8.3, 8.4) and the reason is kept for the HUD. */
	void AddGamJeom(int32 Index, const FString& Reason);

	/**
	 * Development: fighter Index throws the move table row RowName with Leg, exactly as if the Skill Stick had produced it
	 * (os.Throw, for demos and captures). Returns false if the row is not in the table.
	 */
	bool ThrowMove(int32 Index, FName RowName, EOpenStanceLegSide Leg);

private:
	void StepFighter(int32 Index, float DeltaSeconds, const FOpenStanceFighterControls& Controls);
	/** Fighter Index's strike this step: the contacts it makes, applied after both fighters' traces so a trade in the
	 *  same step lands both ways. */
	void RunTraces(int32 Index, TArray<FOpenStanceContact>& OutFound);
	void Start(int32 Index, const FOpenStanceInputEvent& Event);
	void ApplyContact(const FOpenStanceContact& Contact);
	void StepClinch(float DeltaSeconds, const FOpenStanceFighterControls& Chung, const FOpenStanceFighterControls& Hong);

	/** The round and match flow: ceremony, clock, round stops, breaks and the end (GDD 8.2-8.4). */
	void StepRules(float DeltaSeconds);
	void EndRound(EOpenStanceSide Winner, EOpenStanceRoundEnd Reason);
	void FinishMatch(EOpenStanceSide Winner, EOpenStanceRoundEnd Reason);
	void StartRound();
	void SyncFighterNumbers();

	/** Clears what fighter Index was doing when the last round ended: technique, reaction, dash, step, switch, guard. */
	void ResetFighterForRound(int32 Index);

	/** The penalties found by watching the fighters: boundary, turning away, crouching, leg lifting, passivity (GDD 8.4). */
	void StepPenalties(float DeltaSeconds);

	/** The referee stops play to declare a gam-jeom, unless play is already stopped or in a clinch, which has its own stop. */
	void StopForPenalty();
	void RestartPassivity();

	/** A landed hit knocked fighter Index down: kal-yeo, the clock stops, and the count runs to YEODEOL. */
	void StartCount(int32 Index);
	void StepCount(float DeltaSeconds);
	/** Presses of A while fighter Index is knocked down cut its time on the floor. */
	void StepGetUp(int32 Index, bool bA);

	/** Reads the right stick under LT into a guard, and steps a sway sideways. */
	void StepGuard(int32 Index, float DeltaSeconds, const FOpenStanceFighterControls& Controls);

	/** True if the defender swayed out of line in time; sets OutType to Evaded. Blocks come from the guard's limbs. */
	bool IsDefended(const FOpenStanceFighterSim& Defender, const FOpenStanceContact& Contact, EOpenStanceContactType& OutType) const;

	const UDataTable* MoveTable = nullptr;

	bool bClinchFouled = false;
	float ClinchStartDistance = 0.0f;

	/** Where the fighters start each round, and how long the ceremony or the break between rounds has run. */
	float StartDistanceCm = 200.0f;
	float RoundBreakElapsed = 0.0f;
	float CeremonyElapsed = 0.0f;

	/** Seconds of play in the current round, for its result. */
	float RoundPlayed = 0.0f;

	/** Seconds left in a referee's stop to declare a gam-jeom; kye-sok when it runs out. */
	float PenaltyStopLeft = 0.0f;
	/** Referee Mode: LT is held, so the count runs; the ceremony's charyeot has been called; this round's KEU-MAN too. */
	bool bRefereeCounting = false;
	bool bCharyeotCalled = false;
	bool bKeuManCalled = false;
	/** A gam-jeom given to fighter Index, whoever called it (AddGamJeom sends the detection's to AnswerKey in Referee Mode). */
	void ApplyGamJeom(int32 Index, const FString& Reason);
	bool bCounting = false;
	int32 CountFighter = 0;
	bool bCountedFighter[2] = { false, false };
	/** Each fighter's round tally and round wins at the start of the step, and as they stood when the count began: a
	 *  double knockdown goes to the score before it (WT Article 18.1.7). */
	FOpenStanceRoundTally StepStartTally[2];
	int32 StepStartRoundWins[2] = { 0, 0 };
	FOpenStanceRoundTally BeforeDownTally[2];
	int32 BeforeDownRoundWins[2] = { 0, 0 };
	int32 CountSaid = 0;
	float CountElapsed = 0.0f;
	bool bPassivityCalled = false;
	EOpenStanceClinchPhase PreviousClinchPhase = EOpenStanceClinchPhase::None;

	/** Breaks the referee's decision when every count is level: a seeded coin, so a replay decides the same. */
	FRandomStream RefereeCoin;
};
