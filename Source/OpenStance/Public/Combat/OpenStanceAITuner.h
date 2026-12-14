#pragma once

#include "CoreMinimal.h"
#include "Combat/OpenStanceAI.h"

class UDataTable;

/** What a tuning run sets out to balance. */
enum class EOpenStanceAITuneGoal : uint8
{
	/**
	 * One style's leanings (FOpenStanceAIStyleTuning): it should hold its own against the all-rounder at the same level
	 * (an even share of the points) and still fight like itself (closer, more counters, more head or cut kicks).
	 */
	Style,
	/**
	 * One level's numbers (FOpenStanceAIDifficultyTuning, not the GDD's reaction times or the techniques each level adds):
	 * it should beat the level below by a clear margin but not a rout. The levels are tuned from the bottom up, each
	 * against the level below as already tuned; Novice, the anchor, is tuned against Normal only when asked for.
	 */
	Ladder
};

/** One value the search moves, inside the range that keeps the style or level what it is. */
struct OPENSTANCE_API FOpenStanceAITuneParam
{
	FString Name;
	float Min = 0.0f;
	float Max = 1.0f;
	float Value = 0.0f;
};

/** How one side of a pairing did over a set of matches. */
struct OPENSTANCE_API FOpenStanceAITuneStats
{
	FString Label;
	int32 Matches = 0;
	int32 Unfinished = 0;
	/** The tuned side's share of all points scored (0.5 when nobody scored), and of the matches won. */
	float PointShare = 0.5f;
	float WinShare = 0.5f;
	float MeanGapCm = 0.0f;
	/** Of the tuned side's techniques: the head share; and per minute of live play, techniques, counters and side kicks. */
	float HeadShare = 0.0f;
	float ThrownPerMinute = 0.0f;
	float CountersPerMinute = 0.0f;
	float SideKicksPerMinute = 0.0f;
	float BoundaryPerMatch = 0.0f;
	/** Accumulators. */
	int32 TunedPoints = 0;
	int32 OtherPoints = 0;
	int32 Wins = 0;
	int32 Thrown = 0;
	int32 Head = 0;
	int32 Counters = 0;
	int32 SideKicks = 0;
	int32 Boundary = 0;
	double GapSum = 0.0;
	double LiveSeconds = 0.0;
	/** Simulated seconds from the bow to the result, and its mean per match. */
	double MatchSeconds = 0.0;
	float MeanMatchSeconds = 0.0f;
	/** Points conceded, by what the tuned side was doing when they were scored ("closes in, Idle / head"), for diagnosis. */
	TMap<FString, int32> ConcededWhile;

	void Add(const FOpenStanceAITuneStats& Other);
	void Finish();
	FString Describe() const;
};

/** One evaluation of a set of values: each pairing's stats and the loss the search lowers. */
struct OPENSTANCE_API FOpenStanceAITuneEval
{
	TArray<FOpenStanceAITuneStats> Pairings;
	/** How far from the goal: the balance terms plus a penalty when the style stops fighting like itself. */
	float Loss = 0.0f;
	FString Notes;
};

struct OPENSTANCE_API FOpenStanceAITuneSettings
{
	EOpenStanceAITuneGoal Goal = EOpenStanceAITuneGoal::Style;
	/** Style goal: the style tuned (not the all-rounder, which is the yardstick). */
	EOpenStanceAIStyle Style = EOpenStanceAIStyle::Pressure;
	/** Style goal: the level both sides fight at. Ladder goal: the level tuned. */
	EOpenStanceAIDifficulty Difficulty = EOpenStanceAIDifficulty::Advanced;

	int32 Generations = 30;
	/** Variations tried each generation, beside the current values. */
	int32 Offspring = 4;
	/**
	 * Matches per evaluation, sides alternating (each pairing in the ladder goal). A match's result is noisy: fewer than a few
	 * dozen and the search chases luck. A whole WT match simulates in well under a millisecond, so many are cheap.
	 */
	int32 Matches = 64;
	/** Matches for the closing check of the starting against the tuned values, on seeds the search never saw. */
	int32 ValidationMatches = 200;
	int32 Seed = 1;
	/** First step, as a share of each value's range; it grows after a better variation and shrinks after none. */
	float StepSize = 0.15f;

	/** The rounds played: WT's 3 x 2:00 unless changed (tests shorten them). Ceremony and breaks are cut short. */
	int32 RoundCount = 3;
	float RoundSeconds = 120.0f;

	/** Style goal: the point share it aims the style at against the all-rounder. */
	float StyleTargetShare = 0.5f;
	/** Ladder goal: the point share it aims for against the level below (Novice: one minus it against Normal). */
	float LadderTargetShare = 0.62f;

	/** Ladder goal: the level below plays with these numbers (the result of tuning it), not its shipped ones. */
	bool bBelowOverride = false;
	FOpenStanceAIDifficultyTuning Below;

	/** Rules under trial: a stagger's length (0 keeps the combat default) and FOpenStanceMatchSim::bProtectReeling. */
	float StaggerSeconds = 0.0f;
	bool bProtectReeling = false;

	/** Worker threads for the matches: 0 uses the task graph, 1 plays them one after another. Results do not depend on it. */
	int32 Threads = 0;
};

struct OPENSTANCE_API FOpenStanceAITuneResult
{
	FOpenStanceAITuneSettings Settings;
	TArray<FOpenStanceAITuneParam> Start;
	TArray<FOpenStanceAITuneParam> Best;
	/** The starting and tuned values on the same fresh seeds. */
	FOpenStanceAITuneEval StartCheck;
	FOpenStanceAITuneEval BestCheck;
	/** The tuned values are better than the starting ones on the fresh seeds. */
	bool bImproved = false;
	TArray<FString> Log;
	int32 MatchesPlayed = 0;
	double SimulatedSeconds = 0.0;
	double WallSeconds = 0.0;

	/** What was tuned, how it went, and the values as the C++ lines to paste into OpenStanceAI.cpp. */
	FString ToReport() const;
	FString ToJson() const;
	/** A short name for files: "Style_Pressure_Advanced", "Ladder_Normal". */
	FString Name() const;
};

/**
 * The automated tuning search for the AI. It plays whole headless AI-versus-AI matches in FOpenStanceMatchSim, scores how
 * far a set of values is from the goal, and improves them with a (1+lambda) evolution strategy: each generation tries a
 * few random variations of the current values on fresh match seeds, beside the current values on the same seeds, keeps
 * the best, and widens or narrows the steps as variations win or lose. It reports the values; it never edits the source.
 *
 * Plain C++ with no world, so a commandlet (OpenStanceAITune) and automation tests can run it.
 */
class OPENSTANCE_API FOpenStanceAITuner
{
public:
	/** Table: the move table the matches use (the game's DT_MoveData, or the seed table in tests). */
	explicit FOpenStanceAITuner(const UDataTable* InTable) : Table(InTable) {}

	/** Called with each progress line. */
	TFunction<void(const FString&)> LogSink;

	FOpenStanceAITuneResult Run(const FOpenStanceAITuneSettings& Settings);

	/** The values the goal moves, at the shipped starting values, with the ranges they may move in. */
	static TArray<FOpenStanceAITuneParam> StartParams(const FOpenStanceAITuneSettings& Settings);

	/** Writes Params over the shipped values of the goal's style or level. */
	static void Apply(const TArray<FOpenStanceAITuneParam>& Params, FOpenStanceAIStyleTuning& Style);
	static void Apply(const TArray<FOpenStanceAITuneParam>& Params, FOpenStanceAIDifficultyTuning& Level);

	/** Evaluates Params on the matches seeded from SeedBase. */
	FOpenStanceAITuneEval Evaluate(const FOpenStanceAITuneSettings& Settings, const TArray<FOpenStanceAITuneParam>& Params, uint32 SeedBase, int32 Matches);

	int32 GetMatchesPlayed() const { return MatchesPlayed; }
	double GetSimulatedSeconds() const { return SimulatedSeconds; }

	/** One fighter's setup in a match: a level and style with their numbers, which callers may change. */
	struct FSide
	{
		EOpenStanceAIDifficulty Difficulty = EOpenStanceAIDifficulty::Normal;
		EOpenStanceAIStyle Style = EOpenStanceAIStyle::AllRounder;
		FOpenStanceAIDifficultyTuning Level;
		FOpenStanceAIStyleTuning Leaning;

		/** The shipped numbers of a level and style. */
		static FSide Shipped(EOpenStanceAIDifficulty Difficulty, EOpenStanceAIStyle Style = EOpenStanceAIStyle::AllRounder);
	};

	/** Plays Matches of A against B on the seeds from SeedBase, sides alternating; the stats are A's. */
	FOpenStanceAITuneStats PlaySet(const FOpenStanceAITuneSettings& Settings, const FSide& A, const FSide& B, uint32 SeedBase, int32 Matches, const FString& Label);

	/**
	 * What makes Settings.Difficulty stronger or weaker than the level below: it plays the level below with each thing the
	 * level adds switched off in turn, and with the two levels' numbers and features swapped. One line per row.
	 */
	TArray<FString> CompareFeatures(const FOpenStanceAITuneSettings& Settings, int32 Matches);

private:

	/** One match to play: the tuned side against Other, on TunedSide, from Seed. */
	struct FJob
	{
		int32 Candidate = 0;
		int32 Pairing = 0;
		FSide Tuned;
		FSide Other;
		int32 TunedSide = 0;
		uint32 Seed = 0;
		FOpenStanceAITuneStats Stats;
		double Simulated = 0.0;
	};

	/** The pairings a goal plays: (label, opponent, target share). */
	struct FPairing
	{
		FString Label;
		FSide Other;
		float Target = 0.5f;
	};

	/** Evaluates every candidate on the same matches (common seeds), all matches in one parallel batch. */
	TArray<FOpenStanceAITuneEval> EvaluateMany(const FOpenStanceAITuneSettings& Settings, const TArray<TArray<FOpenStanceAITuneParam>>& Candidates, uint32 SeedBase, int32 Matches);
	TArray<FPairing> Pairings(const FOpenStanceAITuneSettings& Settings) const;
	FSide TunedSide(const FOpenStanceAITuneSettings& Settings, const TArray<FOpenStanceAITuneParam>& Params) const;
	void PlayJobs(const FOpenStanceAITuneSettings& Settings, TArray<FJob>& Jobs);
	void PlayOne(const FOpenStanceAITuneSettings& Settings, FJob& Job) const;
	FOpenStanceAITuneEval Score(const FOpenStanceAITuneSettings& Settings, const TArray<FPairing>& Pairs, TArray<FOpenStanceAITuneStats> Stats) const;
	void Emit(FOpenStanceAITuneResult& Result, const FString& Line) const;

	const UDataTable* Table = nullptr;
	int32 MatchesPlayed = 0;
	double SimulatedSeconds = 0.0;
	/** The all-rounder mirror at the goal's level: the yardstick for "still fights like itself". */
	bool bHaveBaseline = false;
	FOpenStanceAITuneStats Baseline;
};
