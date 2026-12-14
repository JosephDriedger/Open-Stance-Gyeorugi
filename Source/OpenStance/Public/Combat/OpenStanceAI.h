#pragma once

#include "CoreMinimal.h"
#include "Combat/OpenStanceMatchSim.h"
#include "Math/RandomStream.h"

class UDataTable;

/** The four AI difficulty levels (GDD 11.1, 16.7). */
enum class EOpenStanceAIDifficulty : uint8
{
	Novice,
	Normal,
	Advanced,
	Master
};

/** The fighting styles an AI fighter fights in (GDD 5.4.3, 11.1). */
enum class EOpenStanceAIStyle : uint8
{
	AllRounder,
	Counter,
	Pressure,
	HeadKicker,
	CutKicker
};

/** What the AI is trying to do right now: the State Tree's tactics (GDD 16.7). */
enum class EOpenStanceAITactic : uint8
{
	/** Hold the gap, circle, stay off the edge, and step out of the opponent's reach. */
	KeepDistance,
	/** Close to the chosen technique's range and throw it. */
	Pressure,
	/** Show a technique with LB, then throw a real one into the reaction. */
	Fake,
	/** Wait just outside reach for the opponent to commit, then answer in their recovery. */
	Counter,
	/** Low on stamina: keep away until it comes back. */
	Recover
};

/**
 * One difficulty level's numbers (GDD 16.7). Every level runs the same tactics; each level adds tactics and techniques.
 * Starting values, tuned in playtests.
 */
struct OPENSTANCE_API FOpenStanceAIDifficultyTuning
{
	/** How old what the AI sees is: it reacts to the opponent as they were this long ago. 450 ms Novice to 180 ms Master. */
	float ReactionSeconds = 0.36f;

	/** The chance it reads a seen technique right (which defense it needs); a misread picks a wrong answer or none. */
	float ReadAccuracy = 0.6f;

	/** Stamina it keeps in hand: it does not start a technique that would take it below this. 0 spends to empty. */
	float StaminaReserve = 15.0f;

	/** 0 to 1: how far its technique choice spreads beyond the best-scoring one. */
	float Variety = 0.5f;

	/** The chance it answers an opponent's recovery with a technique of its own. */
	float CounterChance = 0.4f;

	/** How far off its sense of distance is, cm either way, rolled for each approach. */
	float RangeErrorCm = 15.0f;

	/** Seconds between tactic choices, give or take a third. */
	float DecisionSeconds = 1.0f;

	/** Presses of A a second while knocked down, to beat the count (GDD 8.10). */
	float GetUpPressesPerSecond = 6.0f;

	/**
	 * How much it learns this opponent during the match (0: not at all): which techniques and tactics have scored and
	 * which have been punished, so it leans on what works against this fighter and drops what does not.
	 */
	float Adapt = 0.0f;

	/** The passivity time (GDD 8.4) at which it attacks whatever its tactic, so it never waits for GONG-GYEOK. */

	float PassivityAttackSeconds = 2.5f;

	bool bHeadKicks = true;
	bool bFakes = false;
	bool bSpinAndJump = false;
	bool bActiveDefense = false;
	/** Axe and tornado kicks and the jump spin hook: the rest of the move list. */
	bool bFullMoveList = false;
	/** Dashes in and out, not only steps. */
	bool bDash = true;
	/** Changes guard and stance during the match. */
	bool bGuardChanges = false;
	/** Plays the score and the clock: takes late risks when behind and keeps away when ahead. */
	bool bPlaysScoreAndClock = false;

	/** Off: it only defends (a drill partner, and tests). Off for bMoves: it holds its ground. */
	bool bAttacks = true;
	bool bMoves = true;

	static FOpenStanceAIDifficultyTuning Get(EOpenStanceAIDifficulty Difficulty);
};

/** One style's leanings (GDD 5.4.3). Multipliers on the shared tactic and technique scores; 1 is neutral. */
struct OPENSTANCE_API FOpenStanceAIStyleTuning
{
	/** Gap held while keeping distance, cm between centres. */
	float PreferredGapCm = 170.0f;

	float PressureWeight = 1.0f;
	float CounterWeight = 1.0f;
	float KeepDistanceWeight = 1.0f;
	float FakeWeight = 1.0f;

	float HeadWeight = 1.0f;
	/** The side (cut) kick, front-leg, thrown into an opponent stepping in. */
	float CutKickWeight = 1.0f;
	float SpinWeight = 1.0f;
	float PunchWeight = 1.0f;

	EOpenStanceGuard Guard = EOpenStanceGuard::Mixed;

	static FOpenStanceAIStyleTuning Get(EOpenStanceAIStyle Style);
};

/**
 * The AI opponent (GDD 11.1, 16.7). It plays through the same controls a player has: each step it returns an
 * FOpenStanceFighterControls that the match steps exactly as it steps a pad, so it uses the same MoveData, Skill Stick
 * gestures, phase, stamina and penalty rules. It never reads the other side's inputs: only what can be seen on the mat
 * (where the opponent stands, what technique their body has started, their guard and stamina bar, the score and clock),
 * and that only as it was ReactionSeconds ago. A fake looks like the real technique to it, as to a player.
 *
 * Plain C++ with no engine objects, so automation tests can run whole AI-versus-AI matches headless.
 */
class OPENSTANCE_API FOpenStanceAIOpponent
{
public:
	FOpenStanceAIOpponent(EOpenStanceAIDifficulty InDifficulty = EOpenStanceAIDifficulty::Normal,
		EOpenStanceAIStyle InStyle = EOpenStanceAIStyle::AllRounder, int32 Seed = 0);

	/** The move table the AI picks rows from (techniques missing from it are never chosen). Null uses the seed rows. */
	void SetMoveTable(const UDataTable* InTable) { MoveTable = InTable; }

	/** The controls for fighter Self this step. Call once per fixed step, before FOpenStanceMatchSim::Step. */
	FOpenStanceFighterControls Step(const FOpenStanceMatchSim& Sim, int32 Self, float DeltaSeconds);

	/** Forgets the match so far (a new match or round), keeping difficulty, style and seed. */
	void Reset();

	EOpenStanceAIDifficulty GetDifficulty() const { return Difficulty; }
	EOpenStanceAIStyle GetStyle() const { return Style; }
	EOpenStanceAITactic GetTactic() const { return Tactic; }
	const FOpenStanceAIDifficultyTuning& GetTuning() const { return Tuning; }

	/** Overrides the level's numbers (tests and tuning). */
	void SetTuning(const FOpenStanceAIDifficultyTuning& InTuning) { Tuning = InTuning; }

	/** Overrides the style's leanings (tests and the tuning search). */
	void SetStyleTuning(const FOpenStanceAIStyleTuning& InTuning) { StyleTuning = InTuning; }
	const FOpenStanceAIStyleTuning& GetStyleTuning() const { return StyleTuning; }

	/** One line for the debug overlay: difficulty, style, tactic and what it is doing. */
	FString Describe() const;

	/** Techniques it has started (fakes included), and its active defenses raised in answer to a seen attack. */
	int32 GetTechniquesThrown() const { return TechniquesThrown; }
	int32 GetFakesThrown() const { return FakesThrown; }
	int32 GetDefensesRaised() const { return DefensesRaised; }
	int32 GetCountersThrown() const { return CountersThrown; }

	/** How often each tactic has been chosen, for tuning and tests. */
	int32 GetTacticCount(EOpenStanceAITactic Value) const { return TacticCounts[static_cast<int32>(Value)]; }

	static FString DifficultyName(EOpenStanceAIDifficulty Difficulty);
	static FString StyleName(EOpenStanceAIStyle Style);
	static FString TacticName(EOpenStanceAITactic Tactic);

	/** The setup screen's difficulty ("Novice", "Normal", "Advanced", "Master", any case; older "Easy"/"Hard" too). */
	static bool ParseDifficulty(const FString& Text, EOpenStanceAIDifficulty& Out);
	static bool ParseStyle(const FString& Text, EOpenStanceAIStyle& Out);

	/** A premade fighter's style as the AI fights it. */
	static EOpenStanceAIStyle FromFightingStyle(EOpenStanceFightingStyle Style);

	/** A technique the AI can throw: what the Skill Stick gesture and modifiers ask for. */
	struct FPick
	{
		EOpenStanceTechnique Technique = EOpenStanceTechnique::None;
		bool bHead = false;
		bool bBackLeg = false;
		bool bJump = false;
		bool bFake = false;
	};

	/** The 60 Hz pad frames that throw Pick for a fighter in State: modifiers, the gesture's stick path, release. */
	static TArray<FOpenStanceFighterControls> GestureFrames(const FPick& Pick, const FOpenStanceFighterState& State);

	/** Centre-to-centre distance, for a 175 cm kicker and opponent, from which Pick reaches the target. */
	static float RangeCm(const FPick& Pick);

private:
	/** What can be seen of the opponent at one moment. */
	struct FSeen
	{
		double Time = 0.0;
		EOpenStanceCombatState State = EOpenStanceCombatState::IdleMovement;
		int32 AttackSerial = 0;
		bool bAttack = false;
		EOpenStanceTechnique Technique = EOpenStanceTechnique::None;
		EOpenStanceTarget Target = EOpenStanceTarget::Trunk;
		bool bSpinning = false;
		FVector2D Position = FVector2D::ZeroVector;
		FVector2D Velocity = FVector2D::ZeroVector;
		float Stamina = 100.0f;
		EOpenStanceGuarding Guarding = EOpenStanceGuarding::ClosedGuard;
	};

	enum class EAction : uint8
	{
		None,
		Approach,
		Technique,
		Defend,
		Retreat
	};

	void Observe(const FOpenStanceMatchSim& Sim, int32 Self);
	const FSeen* Perceived() const;
	void ChooseTactic(const FOpenStanceMatchSim& Sim, int32 Self);
	bool ChooseTechnique(const FOpenStanceMatchSim& Sim, int32 Self, bool bCounter, FPick& Out);
	float Cost(const FPick& Pick) const;
	const FOpenStanceMoveRow* FindRow(const FPick& Pick) const;
	bool IsAllowed(const FPick& Pick) const;
	void React(const FOpenStanceMatchSim& Sim, int32 Self, const FSeen& Seen);
	void QueueTechnique(const FOpenStanceMatchSim& Sim, int32 Self, const FPick& Pick);
	FVector2D MoveStick(const FOpenStanceMatchSim& Sim, int32 Self, float WantGapCm) const;
	float WantRange(const FOpenStanceMatchSim& Sim, int32 Self, const FPick& Pick) const;
	/** How far the opponent can kick from: a back-leg roundhouse for their height, with a step's slack. */
	float OpponentReach(const FOpenStanceMatchSim& Sim, int32 Self) const;

	EOpenStanceAIDifficulty Difficulty;
	EOpenStanceAIStyle Style;
	FOpenStanceAIDifficultyTuning Tuning;
	FOpenStanceAIStyleTuning StyleTuning;
	FRandomStream Random;
	int32 InitialSeed = 0;
	const UDataTable* MoveTable = nullptr;
	TMap<FName, FOpenStanceMoveRow> SeedRows;

	double Clock = 0.0;
	TArray<FSeen> History;

	EOpenStanceAITactic Tactic = EOpenStanceAITactic::KeepDistance;
	float TacticLeft = 0.0f;
	EAction Action = EAction::None;
	float ActionElapsed = 0.0f;
	FPick Planned;
	bool bPlannedFollowUp = false;
	/** Planned is a counter: counted when it is thrown. */
	bool bPlannedCounter = false;
	FPick FollowUp;
	float RangeError = 0.0f;
	TArray<FOpenStanceFighterControls> Queue;
	int32 QueueIndex = 0;

	/** The opponent attack serial already answered, so each seen technique gets one read. */
	int32 AnsweredSerial = 0;
	FOpenStanceFighterControls DefendControls;
	float DefendLeft = 0.0f;
	/** Waiting for the opponent's recovery to counter into it. */
	bool bCounterArmed = false;
	int32 LastRound = 0;
	/** Its own last attack serial, to count what it started. */
	int32 LastOwnSerial = 0;
	float CircleSign = 1.0f;
	float CircleLeft = 0.0f;
	bool bGuardSet = false;
	float GuardCooldown = 0.0f;
	bool bPrevPunch = false;

	/** What it has learned of this opponent (Tuning.Adapt): net points per use of each technique and per spell of each
	 *  tactic, with how often each was tried. */
	static constexpr int32 PickKeys = 128;
	float PickValue[PickKeys] = {};
	int32 PickTries[PickKeys] = {};
	float TacticValue[5] = {};
	int32 TacticTries[5] = {};
	/** The technique queued last and the tactic it came from, read when it starts. */
	int32 QueuedKey = -1;
	/** Exchanges still being watched: what started them and the score when they did. */
	struct FExchange
	{
		int32 Key = -1;
		double EndClock = 0.0;
		int32 Mine = 0;
		int32 Theirs = 0;
	};
	TArray<FExchange> Exchanges;
	/** The tactic in force since this score. */
	int32 TacticMine = 0;
	int32 TacticTheirs = 0;
	int32 LearnRound = 0;
	/** The opponent's techniques seen this match, and how many went to the head: the guard it stands in covers that. */
	int32 SeenAttacks = 0;
	int32 SeenHeadAttacks = 0;
	/** Its fakes watched for a reaction, and how many the opponent bit on (raised a defence). */
	int32 FakesWatched = 0;
	int32 FakeBites = 0;
	double FakeWatchUntil = -1.0;
	bool bFakeBit = false;
	/** The opponent has raised a defence at least once this match: until then a fake has nothing to draw. */
	bool bOpponentDefends = false;
	static int32 PickKey(const FPick& Pick);
	/** The learned net points for a key, pulled toward 0 until it has been tried a few times. */
	static float Learned(float Value, int32 Tries) { return Value * Tries / (Tries + 3.0f); }
	void Learn(const FOpenStanceMatchSim& Sim, int32 Self);

	int32 TechniquesThrown = 0;
	int32 FakesThrown = 0;
	int32 DefensesRaised = 0;
	int32 CountersThrown = 0;
	int32 TacticCounts[5] = { 0, 0, 0, 0, 0 };
	FString Doing;
};
