#include "Combat/OpenStanceAITuner.h"

#include "Async/ParallelFor.h"
#include "Combat/OpenStanceMatchSim.h"
#include "HAL/PlatformTime.h"
#include "Math/RandomStream.h"

namespace OpenStanceAITunerPrivate
{
	constexpr float TuneStepSeconds = 1.0f / 60.0f;

	/** A style value the search can move, and the range every style may use. */
	struct FStyleField
	{
		const TCHAR* Name;
		float FOpenStanceAIStyleTuning::* Member;
		float Min;
		float Max;
	};

	const FStyleField StyleFields[] =
	{
		{ TEXT("PreferredGapCm"), &FOpenStanceAIStyleTuning::PreferredGapCm, 130.0f, 190.0f },
		{ TEXT("PressureWeight"), &FOpenStanceAIStyleTuning::PressureWeight, 0.3f, 3.0f },
		{ TEXT("CounterWeight"), &FOpenStanceAIStyleTuning::CounterWeight, 0.3f, 3.0f },
		{ TEXT("KeepDistanceWeight"), &FOpenStanceAIStyleTuning::KeepDistanceWeight, 0.2f, 2.0f },
		{ TEXT("FakeWeight"), &FOpenStanceAIStyleTuning::FakeWeight, 0.3f, 2.0f },
		{ TEXT("HeadWeight"), &FOpenStanceAIStyleTuning::HeadWeight, 0.4f, 3.0f },
		{ TEXT("CutKickWeight"), &FOpenStanceAIStyleTuning::CutKickWeight, 0.5f, 3.0f },
		{ TEXT("SpinWeight"), &FOpenStanceAIStyleTuning::SpinWeight, 0.4f, 2.0f },
		{ TEXT("PunchWeight"), &FOpenStanceAIStyleTuning::PunchWeight, 0.3f, 2.5f },
	};

	/**
	 * The narrower ranges that keep each style itself: the search may make a pressure fighter better, but not a pressure
	 * fighter that keeps away.
	 */
	void StyleRange(EOpenStanceAIStyle Style, const FString& Name, float& Min, float& Max)
	{
		auto Set = [&](const TCHAR* Field, float InMin, float InMax)
		{
			if (Name == Field)
			{
				Min = InMin;
				Max = InMax;
			}
		};
		// Each style keeps to its own signature: only the cut-kick blocker leans hard on the cut kick, and only the head-kick
		// specialist on the head.
		if (Style != EOpenStanceAIStyle::CutKicker)
		{
			Set(TEXT("CutKickWeight"), 0.5f, 1.3f);
		}
		if (Style != EOpenStanceAIStyle::HeadKicker)
		{
			Set(TEXT("HeadWeight"), 0.4f, 1.8f);
		}
		switch (Style)
		{
		case EOpenStanceAIStyle::Pressure:
			Set(TEXT("PreferredGapCm"), 120.0f, 145.0f);
			Set(TEXT("PressureWeight"), 1.5f, 3.5f);
			Set(TEXT("KeepDistanceWeight"), 0.15f, 0.7f);
			Set(TEXT("CounterWeight"), 0.2f, 0.9f);
			break;
		case EOpenStanceAIStyle::Counter:
			Set(TEXT("PreferredGapCm"), 140.0f, 175.0f);
			Set(TEXT("CounterWeight"), 1.8f, 3.5f);
			Set(TEXT("PressureWeight"), 0.2f, 0.9f);
			break;
		case EOpenStanceAIStyle::HeadKicker:
			Set(TEXT("HeadWeight"), 1.8f, 3.5f);
			Set(TEXT("PunchWeight"), 0.2f, 0.9f);
			break;
		case EOpenStanceAIStyle::CutKicker:
			Set(TEXT("CutKickWeight"), 1.8f, 3.5f);
			break;
		default:
			break;
		}
	}

	/** A level value the search can move, with a range per level (Novice, Normal, Advanced, Master) so the levels stay in order. */
	struct FLevelField
	{
		const TCHAR* Name;
		float FOpenStanceAIDifficultyTuning::* Member;
		float Min[4];
		float Max[4];
	};

	// The GDD fixes the reaction times and what each level adds; these are the numbers it leaves to tuning.
	const FLevelField LevelFields[] =
	{
		{ TEXT("ReadAccuracy"), &FOpenStanceAIDifficultyTuning::ReadAccuracy, { 0.35f, 0.5f, 0.68f, 0.84f }, { 0.55f, 0.7f, 0.86f, 0.97f } },
		{ TEXT("StaminaReserve"), &FOpenStanceAIDifficultyTuning::StaminaReserve, { 0.0f, 5.0f, 12.0f, 18.0f }, { 8.0f, 20.0f, 30.0f, 35.0f } },
		{ TEXT("Variety"), &FOpenStanceAIDifficultyTuning::Variety, { 0.1f, 0.3f, 0.55f, 0.75f }, { 0.4f, 0.65f, 0.9f, 1.0f } },
		{ TEXT("CounterChance"), &FOpenStanceAIDifficultyTuning::CounterChance, { 0.05f, 0.25f, 0.45f, 0.6f }, { 0.2f, 0.55f, 0.75f, 0.95f } },
		{ TEXT("RangeErrorCm"), &FOpenStanceAIDifficultyTuning::RangeErrorCm, { 20.0f, 12.0f, 6.0f, 2.0f }, { 35.0f, 24.0f, 15.0f, 9.0f } },
		{ TEXT("DecisionSeconds"), &FOpenStanceAIDifficultyTuning::DecisionSeconds, { 1.1f, 0.9f, 0.7f, 0.55f }, { 1.8f, 1.4f, 1.1f, 0.95f } },
		{ TEXT("PassivityAttackSeconds"), &FOpenStanceAIDifficultyTuning::PassivityAttackSeconds, { 3.0f, 2.4f, 2.0f, 1.8f }, { 5.0f, 3.6f, 3.2f, 2.8f } },
	};

	/** Values in cm hold to whole centimetres, the rest to hundredths, so the report reads like hand-set values. */
	float Tidy(const FString& Name, float Value)
	{
		return Name.EndsWith(TEXT("Cm")) ? FMath::RoundToFloat(Value) : FMath::RoundToFloat(Value * 100.0f) / 100.0f;
	}

	float Gaussian(FRandomStream& Random)
	{
		const float U1 = FMath::Max(Random.GetFraction(), 1e-6f);
		const float U2 = Random.GetFraction();
		return FMath::Sqrt(-2.0f * FMath::Loge(U1)) * FMath::Cos(2.0f * PI * U2);
	}

	uint32 Mix(uint32 A, uint32 B)
	{
		return HashCombine(GetTypeHash(A), GetTypeHash(B * 2654435761u + 1u));
	}

	FString Number(float Value)
	{
		return FString::SanitizeFloat(Value);
	}
}

using namespace OpenStanceAITunerPrivate;

void FOpenStanceAITuneStats::Add(const FOpenStanceAITuneStats& Other)
{
	Matches += Other.Matches;
	Unfinished += Other.Unfinished;
	TunedPoints += Other.TunedPoints;
	OtherPoints += Other.OtherPoints;
	Wins += Other.Wins;
	Thrown += Other.Thrown;
	Head += Other.Head;
	Counters += Other.Counters;
	SideKicks += Other.SideKicks;
	Boundary += Other.Boundary;
	GapSum += Other.GapSum;
	LiveSeconds += Other.LiveSeconds;
	MatchSeconds += Other.MatchSeconds;
	for (const TPair<FString, int32>& Pair : Other.ConcededWhile)
	{
		ConcededWhile.FindOrAdd(Pair.Key) += Pair.Value;
	}
}

void FOpenStanceAITuneStats::Finish()
{
	const int32 AllPoints = TunedPoints + OtherPoints;
	PointShare = AllPoints > 0 ? static_cast<float>(TunedPoints) / AllPoints : 0.5f;
	// An unfinished match counts as half a win each way.
	WinShare = Matches > 0 ? (Wins + 0.5f * Unfinished) / Matches : 0.5f;
	const double Minutes = FMath::Max(LiveSeconds / 60.0, 1e-3);
	MeanGapCm = LiveSeconds > 0.0 ? static_cast<float>(GapSum / (LiveSeconds / TuneStepSeconds)) : 0.0f;
	HeadShare = Thrown > 0 ? static_cast<float>(Head) / Thrown : 0.0f;
	ThrownPerMinute = static_cast<float>(Thrown / Minutes);
	CountersPerMinute = static_cast<float>(Counters / Minutes);
	SideKicksPerMinute = static_cast<float>(SideKicks / Minutes);
	BoundaryPerMatch = Matches > 0 ? static_cast<float>(Boundary) / Matches : 0.0f;
	MeanMatchSeconds = Matches > 0 ? static_cast<float>(MatchSeconds / Matches) : 0.0f;
}

FString FOpenStanceAITuneStats::Describe() const
{
	return FString::Printf(TEXT("%s: points %d-%d (share %.2f), wins %.2f, gap %.0f cm, %.1f techniques/min, head %.0f%%, %.2f counters/min, %.2f side kicks/min, %.2f boundary/match, matches %.0f s%s"),
		*Label, TunedPoints, OtherPoints, PointShare, WinShare, MeanGapCm, ThrownPerMinute, HeadShare * 100.0f, CountersPerMinute,
		SideKicksPerMinute, BoundaryPerMatch, MeanMatchSeconds, Unfinished > 0 ? *FString::Printf(TEXT(", %d unfinished"), Unfinished) : TEXT(""));
}

TArray<FOpenStanceAITuneParam> FOpenStanceAITuner::StartParams(const FOpenStanceAITuneSettings& Settings)
{
	TArray<FOpenStanceAITuneParam> Params;
	if (Settings.Goal == EOpenStanceAITuneGoal::Style)
	{
		const FOpenStanceAIStyleTuning Shipped = FOpenStanceAIStyleTuning::Get(Settings.Style);
		for (const FStyleField& Field : StyleFields)
		{
			FOpenStanceAITuneParam& P = Params.AddDefaulted_GetRef();
			P.Name = Field.Name;
			P.Min = Field.Min;
			P.Max = Field.Max;
			StyleRange(Settings.Style, P.Name, P.Min, P.Max);
			P.Value = FMath::Clamp(Shipped.*Field.Member, P.Min, P.Max);
		}
	}
	else
	{
		const int32 Level = static_cast<int32>(Settings.Difficulty);
		const FOpenStanceAIDifficultyTuning Shipped = FOpenStanceAIDifficultyTuning::Get(Settings.Difficulty);
		for (const FLevelField& Field : LevelFields)
		{
			if (Field.Max[Level] <= Field.Min[Level])
			{
				continue;
			}
			FOpenStanceAITuneParam& P = Params.AddDefaulted_GetRef();
			P.Name = Field.Name;
			P.Min = Field.Min[Level];
			P.Max = Field.Max[Level];
			P.Value = FMath::Clamp(Shipped.*Field.Member, P.Min, P.Max);
		}
	}
	return Params;
}

void FOpenStanceAITuner::Apply(const TArray<FOpenStanceAITuneParam>& Params, FOpenStanceAIStyleTuning& Style)
{
	for (const FOpenStanceAITuneParam& P : Params)
	{
		for (const FStyleField& Field : StyleFields)
		{
			if (P.Name == Field.Name)
			{
				Style.*Field.Member = P.Value;
			}
		}
	}
}

void FOpenStanceAITuner::Apply(const TArray<FOpenStanceAITuneParam>& Params, FOpenStanceAIDifficultyTuning& Level)
{
	for (const FOpenStanceAITuneParam& P : Params)
	{
		for (const FLevelField& Field : LevelFields)
		{
			if (P.Name == Field.Name)
			{
				Level.*Field.Member = P.Value;
			}
		}
	}
}

FOpenStanceAITuner::FSide FOpenStanceAITuner::FSide::Shipped(EOpenStanceAIDifficulty Difficulty, EOpenStanceAIStyle Style)
{
	FSide Side;
	Side.Difficulty = Difficulty;
	Side.Style = Style;
	Side.Level = FOpenStanceAIDifficultyTuning::Get(Difficulty);
	Side.Leaning = FOpenStanceAIStyleTuning::Get(Style);
	return Side;
}

FOpenStanceAITuneStats FOpenStanceAITuner::PlaySet(const FOpenStanceAITuneSettings& Settings, const FSide& A, const FSide& B, uint32 SeedBase, int32 Matches, const FString& Label)
{
	TArray<FJob> Jobs;
	for (int32 Match = 0; Match < Matches; ++Match)
	{
		FJob& Job = Jobs.AddDefaulted_GetRef();
		Job.Tuned = A;
		Job.Other = B;
		Job.TunedSide = Match % 2;
		Job.Seed = Mix(SeedBase, static_cast<uint32>(Match));
	}
	PlayJobs(Settings, Jobs);
	FOpenStanceAITuneStats Stats;
	for (const FJob& Job : Jobs)
	{
		Stats.Add(Job.Stats);
	}
	Stats.Label = Label;
	Stats.Finish();
	return Stats;
}

TArray<FString> FOpenStanceAITuner::CompareFeatures(const FOpenStanceAITuneSettings& Settings, int32 Matches)
{
	TArray<FString> Lines;
	const int32 Level = static_cast<int32>(Settings.Difficulty);
	if (Level == 0)
	{
		Lines.Add(TEXT("Novice has no level below it."));
		return Lines;
	}
	const EOpenStanceAIDifficulty BelowLevel = static_cast<EOpenStanceAIDifficulty>(Level - 1);
	const FSide Upper = FSide::Shipped(Settings.Difficulty);
	const FSide Below = FSide::Shipped(BelowLevel);
	const FString UpperName = FOpenStanceAIOpponent::DifficultyName(Settings.Difficulty);
	const FString BelowName = FOpenStanceAIOpponent::DifficultyName(BelowLevel);
	// The same seeds for every row, so rows differ by the setup alone.
	const uint32 SeedBase = Mix(static_cast<uint32>(Settings.Seed), 0xFEA70000u);
	auto Row = [&](const FString& Label, const FSide& A, const FSide& B)
	{
		const FOpenStanceAITuneStats S = PlaySet(Settings, A, B, SeedBase, Matches, Label);
		const double Minutes = FMath::Max(S.LiveSeconds / 60.0, 1e-3);
		Lines.Add(FString::Printf(TEXT("%-52s share %.3f  wins %.2f  scored %.1f/min  conceded %.1f/min  thrown %.1f/min  head %2.0f%%  gap %.0f  match %.0f s"),
			*Label, S.PointShare, S.WinShare, S.TunedPoints / Minutes, S.OtherPoints / Minutes, S.ThrownPerMinute, S.HeadShare * 100.0f, S.MeanGapCm, S.MeanMatchSeconds));
	};

	Lines.Add(FString::Printf(TEXT("%s against %s, %d matches a row, the same seeds for every row:"), *UpperName, *BelowName, Matches));
	Row(FString::Printf(TEXT("%s mirror (should be 0.5)"), *BelowName), Below, Below);
	Row(FString::Printf(TEXT("%s as shipped"), *UpperName), Upper, Below);
	{
		// Where the points against it come from.
		const FOpenStanceAITuneStats S = PlaySet(Settings, Upper, Below, SeedBase, Matches, TEXT(""));
		TArray<TPair<FString, int32>> Sorted = S.ConcededWhile.Array();
		Sorted.Sort([](const TPair<FString, int32>& A, const TPair<FString, int32>& B) { return A.Value > B.Value; });
		const int32 Total = FMath::Max(1, S.OtherPoints);
		for (int32 Index = 0; Index < Sorted.Num() && Index < 12; ++Index)
		{
			Lines.Add(FString::Printf(TEXT("    conceded %4.1f%% while %s"), 100.0f * Sorted[Index].Value / Total, *Sorted[Index].Key));
		}
	}

	// Each feature the upper level adds, switched off in turn.
	struct FFlag
	{
		const TCHAR* Name;
		bool FOpenStanceAIDifficultyTuning::* Member;
	};
	const FFlag Flags[] =
	{
		{ TEXT("head kicks"), &FOpenStanceAIDifficultyTuning::bHeadKicks },
		{ TEXT("dashes"), &FOpenStanceAIDifficultyTuning::bDash },
		{ TEXT("fakes"), &FOpenStanceAIDifficultyTuning::bFakes },
		{ TEXT("spin and jump kicks"), &FOpenStanceAIDifficultyTuning::bSpinAndJump },
		{ TEXT("Active Defense"), &FOpenStanceAIDifficultyTuning::bActiveDefense },
		{ TEXT("guard and stance changes"), &FOpenStanceAIDifficultyTuning::bGuardChanges },
		{ TEXT("axe, tornado and jump spin hook"), &FOpenStanceAIDifficultyTuning::bFullMoveList },
		{ TEXT("score and clock play"), &FOpenStanceAIDifficultyTuning::bPlaysScoreAndClock },
	};
	FSide AllOff = Upper;
	for (const FFlag& Flag : Flags)
	{
		if (Upper.Level.*Flag.Member && !(Below.Level.*Flag.Member))
		{
			FSide Without = Upper;
			Without.Level.*Flag.Member = false;
			AllOff.Level.*Flag.Member = false;
			Row(FString::Printf(TEXT("%s without %s"), *UpperName, Flag.Name), Without, Below);
		}
	}
	Row(FString::Printf(TEXT("%s with none of what it adds"), *UpperName), AllOff, Below);

	// Numbers against features: the upper level's numbers with the lower level's features, and the other way round.
	FSide UpperNumbers = Below;
	UpperNumbers.Level.ReadAccuracy = Upper.Level.ReadAccuracy;
	UpperNumbers.Level.StaminaReserve = Upper.Level.StaminaReserve;
	UpperNumbers.Level.Variety = Upper.Level.Variety;
	UpperNumbers.Level.CounterChance = Upper.Level.CounterChance;
	UpperNumbers.Level.RangeErrorCm = Upper.Level.RangeErrorCm;
	UpperNumbers.Level.DecisionSeconds = Upper.Level.DecisionSeconds;
	UpperNumbers.Level.PassivityAttackSeconds = Upper.Level.PassivityAttackSeconds;
	FSide ReactionOnly = Below;
	ReactionOnly.Level.ReactionSeconds = Upper.Level.ReactionSeconds;
	Row(FString::Printf(TEXT("%s with only %s's reaction time"), *BelowName, *UpperName), ReactionOnly, Below);
	FSide NumbersAndReaction = UpperNumbers;
	NumbersAndReaction.Level.ReactionSeconds = Upper.Level.ReactionSeconds;
	Row(FString::Printf(TEXT("%s with %s's numbers and reaction"), *BelowName, *UpperName), NumbersAndReaction, Below);
	FSide BelowNumbers = Upper;
	BelowNumbers.Level.ReadAccuracy = Below.Level.ReadAccuracy;
	BelowNumbers.Level.StaminaReserve = Below.Level.StaminaReserve;
	BelowNumbers.Level.Variety = Below.Level.Variety;
	BelowNumbers.Level.CounterChance = Below.Level.CounterChance;
	BelowNumbers.Level.RangeErrorCm = Below.Level.RangeErrorCm;
	BelowNumbers.Level.DecisionSeconds = Below.Level.DecisionSeconds;
	BelowNumbers.Level.PassivityAttackSeconds = Below.Level.PassivityAttackSeconds;
	BelowNumbers.Level.ReactionSeconds = Below.Level.ReactionSeconds;
	Row(FString::Printf(TEXT("%s's features with %s's numbers and reaction"), *UpperName, *BelowName), BelowNumbers, Below);
	// One number at a time, from the lower level's to the upper's, on the lower level's features.
	struct FNumber
	{
		const TCHAR* Name;
		float FOpenStanceAIDifficultyTuning::* Member;
	};
	const FNumber Numbers[] =
	{
		{ TEXT("read accuracy"), &FOpenStanceAIDifficultyTuning::ReadAccuracy },
		{ TEXT("stamina reserve"), &FOpenStanceAIDifficultyTuning::StaminaReserve },
		{ TEXT("variety"), &FOpenStanceAIDifficultyTuning::Variety },
		{ TEXT("counter chance"), &FOpenStanceAIDifficultyTuning::CounterChance },
		{ TEXT("range error"), &FOpenStanceAIDifficultyTuning::RangeErrorCm },
		{ TEXT("decision time"), &FOpenStanceAIDifficultyTuning::DecisionSeconds },
		{ TEXT("passivity attack time"), &FOpenStanceAIDifficultyTuning::PassivityAttackSeconds },
	};
	for (const FNumber& Number : Numbers)
	{
		FSide One = Below;
		One.Level.*Number.Member = Upper.Level.*Number.Member;
		Row(FString::Printf(TEXT("%s with %s's %s"), *BelowName, *UpperName, Number.Name), One, Below);
	}
	return Lines;
}

TArray<FOpenStanceAITuner::FPairing> FOpenStanceAITuner::Pairings(const FOpenStanceAITuneSettings& Settings) const
{
	TArray<FPairing> Out;
	auto Shipped = [](EOpenStanceAIDifficulty Difficulty, EOpenStanceAIStyle Style)
	{
		FSide Side;
		Side.Difficulty = Difficulty;
		Side.Style = Style;
		Side.Level = FOpenStanceAIDifficultyTuning::Get(Difficulty);
		Side.Leaning = FOpenStanceAIStyleTuning::Get(Style);
		return Side;
	};
	if (Settings.Goal == EOpenStanceAITuneGoal::Style)
	{
		FPairing& P = Out.AddDefaulted_GetRef();
		P.Label = FString::Printf(TEXT("%s vs %s at %s"), *FOpenStanceAIOpponent::StyleName(Settings.Style),
			*FOpenStanceAIOpponent::StyleName(EOpenStanceAIStyle::AllRounder), *FOpenStanceAIOpponent::DifficultyName(Settings.Difficulty));
		P.Other = Shipped(Settings.Difficulty, EOpenStanceAIStyle::AllRounder);
		P.Target = Settings.StyleTargetShare;
		return Out;
	}
	const int32 Level = static_cast<int32>(Settings.Difficulty);
	const FString Name = FOpenStanceAIOpponent::DifficultyName(Settings.Difficulty);
	if (Level > 0)
	{
		const EOpenStanceAIDifficulty Below = static_cast<EOpenStanceAIDifficulty>(Level - 1);
		FPairing& P = Out.AddDefaulted_GetRef();
		P.Label = FString::Printf(TEXT("%s vs %s"), *Name, *FOpenStanceAIOpponent::DifficultyName(Below));
		P.Other = Shipped(Below, EOpenStanceAIStyle::AllRounder);
		if (Settings.bBelowOverride)
		{
			P.Other.Level = Settings.Below;
		}
		P.Target = Settings.LadderTargetShare;
	}
	else
	{
		const EOpenStanceAIDifficulty Above = static_cast<EOpenStanceAIDifficulty>(Level + 1);
		FPairing& P = Out.AddDefaulted_GetRef();
		P.Label = FString::Printf(TEXT("%s vs %s"), *Name, *FOpenStanceAIOpponent::DifficultyName(Above));
		P.Other = Shipped(Above, EOpenStanceAIStyle::AllRounder);
		P.Target = 1.0f - Settings.LadderTargetShare;
	}
	return Out;
}

FOpenStanceAITuner::FSide FOpenStanceAITuner::TunedSide(const FOpenStanceAITuneSettings& Settings, const TArray<FOpenStanceAITuneParam>& Params) const
{
	FSide Side;
	Side.Difficulty = Settings.Difficulty;
	Side.Style = Settings.Goal == EOpenStanceAITuneGoal::Style ? Settings.Style : EOpenStanceAIStyle::AllRounder;
	Side.Level = FOpenStanceAIDifficultyTuning::Get(Side.Difficulty);
	Side.Leaning = FOpenStanceAIStyleTuning::Get(Side.Style);
	if (Settings.Goal == EOpenStanceAITuneGoal::Style)
	{
		Apply(Params, Side.Leaning);
	}
	else
	{
		Apply(Params, Side.Level);
	}
	return Side;
}

void FOpenStanceAITuner::PlayOne(const FOpenStanceAITuneSettings& Settings, FJob& Job) const
{
	// The sim is large: keep it off the worker thread's stack.
	TUniquePtr<FOpenStanceMatchSim> SimPtr = MakeUnique<FOpenStanceMatchSim>();
	FOpenStanceMatchSim& Sim = *SimPtr;
	Sim.SetMoveTable(Table);
	Sim.RoundRules.RoundCount = FMath::Max(1, Settings.RoundCount);
	Sim.RoundRules.RoundSeconds = FMath::Max(5.0f, Settings.RoundSeconds);
	Sim.RoundRules.CeremonySeconds = 1.0f;
	Sim.RoundRules.BreakSeconds = 1.0f;
	Sim.bProtectReeling = Settings.bProtectReeling;
	Sim.StartMatch(200.0f);
	if (Settings.StaggerSeconds > 0.0f)
	{
		Sim.Fighters[0].Machine.Tuning.StaggerSeconds = Settings.StaggerSeconds;
		Sim.Fighters[1].Machine.Tuning.StaggerSeconds = Settings.StaggerSeconds;
	}

	auto Make = [this](const FSide& Side, uint32 Seed)
	{
		FOpenStanceAIOpponent AI(Side.Difficulty, Side.Style, static_cast<int32>(Seed & 0x7fffffff));
		AI.SetTuning(Side.Level);
		AI.SetStyleTuning(Side.Leaning);
		AI.SetMoveTable(Table);
		return AI;
	};
	FOpenStanceAIOpponent Tuned = Make(Job.Tuned, Job.Seed);
	FOpenStanceAIOpponent Other = Make(Job.Other, Job.Seed ^ 0x9E3779B9u);
	const int32 Me = Job.TunedSide;
	FOpenStanceAIOpponent& Chung = Me == 0 ? Tuned : Other;
	FOpenStanceAIOpponent& Hong = Me == 0 ? Other : Tuned;

	FOpenStanceAITuneStats& S = Job.Stats;
	S.Matches = 1;
	int32 RoundPoints[2] = { 0, 0 };
	int32 Points[2] = { 0, 0 };
	int32 LastRound = Sim.Match.Round;
	int32 Serial = 0;
	bool bFinished = false;
	// Every round, a golden round and the breaks, with room to spare.
	const float MaxSeconds = (Sim.RoundRules.RoundCount + 1) * (Sim.RoundRules.RoundSeconds + 30.0f) + 60.0f;
	const int32 Steps = FMath::RoundToInt(MaxSeconds / TuneStepSeconds);
	int32 Step = 0;
	for (; Step < Steps; ++Step)
	{
		const FOpenStanceFighterControls C = Chung.Step(Sim, 0, TuneStepSeconds);
		const FOpenStanceFighterControls H = Hong.Step(Sim, 1, TuneStepSeconds);
		RoundPoints[0] = Sim.Fighters[0].State.Score;
		RoundPoints[1] = Sim.Fighters[1].State.Score;
		// What the tuned side is doing as this step starts, in case the other side scores on it.
		const FOpenStanceFighterSim& Before = Sim.Fighters[Me];
		FString While = StaticEnum<EOpenStanceCombatState>()->GetNameStringByValue(static_cast<int64>(Before.State.CombatState));
		if (Before.State.CombatState == EOpenStanceCombatState::ActiveDefense)
		{
			const TCHAR* Names[] = { TEXT(" ClosedGuard"), TEXT(" HighBlock"), TEXT(" LegCheck"), TEXT(" Sway") };
			While += Names[FMath::Clamp(static_cast<int32>(Before.Guarding), 0, 3)];
		}
		While = FOpenStanceAIOpponent::TacticName(Tuned.GetTactic()) + TEXT(", ") + While;
		Sim.Step(TuneStepSeconds, C, H);
		const int32 OtherNow = Sim.Fighters[1 - Me].State.Score;
		if (Sim.Match.Round == LastRound && OtherNow > RoundPoints[1 - Me])
		{
			const FOpenStanceAttackRequest* By = Sim.Fighters[1 - Me].Machine.GetCurrentAttack();
			const FString Key = While + (By ? (By->Row.Target == EOpenStanceTarget::Head ? TEXT(" / head") : TEXT(" / body")) : TEXT(" / other"));
			S.ConcededWhile.FindOrAdd(Key) += OtherNow - RoundPoints[1 - Me];
		}
		if (Sim.Match.Round != LastRound)
		{
			Points[0] += RoundPoints[0];
			Points[1] += RoundPoints[1];
			LastRound = Sim.Match.Round;
		}
		const FOpenStanceFighterSim& Fighter = Sim.Fighters[Me];
		if (const FOpenStanceAttackRequest* Attack = Fighter.Machine.GetCurrentAttack())
		{
			if (Fighter.Machine.GetAttackSerial() != Serial)
			{
				Serial = Fighter.Machine.GetAttackSerial();
				++S.Thrown;
				S.Head += Attack->Row.Target == EOpenStanceTarget::Head ? 1 : 0;
				S.SideKicks += Attack->Row.Technique == EOpenStanceTechnique::SideKick ? 1 : 0;
			}
		}
		if (Sim.Match.IsPlayLive())
		{
			S.GapSum += FVector2D::Distance(Sim.Fighters[0].Motion.Position, Sim.Fighters[1].Motion.Position);
			S.LiveSeconds += TuneStepSeconds;
		}
		if (Sim.Match.State == EOpenStanceMatchState::Finished)
		{
			bFinished = true;
			break;
		}
	}
	Points[0] += Sim.Fighters[0].State.Score;
	Points[1] += Sim.Fighters[1].State.Score;
	S.TunedPoints = Points[Me];
	S.OtherPoints = Points[1 - Me];
	S.Unfinished = bFinished ? 0 : 1;
	S.Wins = bFinished && static_cast<int32>(Sim.MatchWinner) == Me ? 1 : 0;
	S.Counters = Tuned.GetCountersThrown();
	for (const FString& Reason : Sim.Fighters[Me].PenaltyReasons)
	{
		S.Boundary += Reason.Contains(TEXT("oundar")) ? 1 : 0;
	}
	Job.Simulated = (Step + 1) * TuneStepSeconds;
	S.MatchSeconds = Job.Simulated;
}

void FOpenStanceAITuner::PlayJobs(const FOpenStanceAITuneSettings& Settings, TArray<FJob>& Jobs)
{
	if (Settings.Threads == 1)
	{
		for (FJob& Job : Jobs)
		{
			PlayOne(Settings, Job);
		}
	}
	else
	{
		ParallelFor(Jobs.Num(), [this, &Settings, &Jobs](int32 Index) { PlayOne(Settings, Jobs[Index]); }, EParallelForFlags::Unbalanced);
	}
	for (const FJob& Job : Jobs)
	{
		++MatchesPlayed;
		SimulatedSeconds += Job.Simulated;
	}
}

FOpenStanceAITuneEval FOpenStanceAITuner::Score(const FOpenStanceAITuneSettings& Settings, const TArray<FPairing>& Pairs, TArray<FOpenStanceAITuneStats> Stats) const
{
	FOpenStanceAITuneEval Eval;
	TArray<FString> Notes;
	for (int32 Index = 0; Index < Pairs.Num(); ++Index)
	{
		FOpenStanceAITuneStats& S = Stats[Index];
		S.Label = Pairs[Index].Label;
		S.Finish();
		// Balance: the point share is the smooth signal, the win share keeps it honest; a match that never ends fails an
		// unattended bracket slot.
		const float Target = Pairs[Index].Target;
		const float WinTarget = Target > 0.5f ? FMath::Min(0.5f + (Target - 0.5f) * 2.0f, 0.9f) : Target < 0.5f ? FMath::Max(0.5f - (0.5f - Target) * 2.0f, 0.1f) : 0.5f;
		Eval.Loss += FMath::Square((S.PointShare - Target) / 0.08f) + 0.5f * FMath::Square((S.WinShare - WinTarget) / 0.25f);
		Eval.Loss += 2.0f * S.Unfinished;
		Eval.Pairings.Add(S);
	}

	// Still itself: measured against the all-rounder mirror at the same level.
	if (Settings.Goal == EOpenStanceAITuneGoal::Style && bHaveBaseline && Eval.Pairings.Num() > 0)
	{
		const FOpenStanceAITuneStats& S = Eval.Pairings[0];
		float Short = 0.0f;
		FString Want;
		switch (Settings.Style)
		{
		case EOpenStanceAIStyle::Pressure:
		{
			// Closer than the all-rounder by a margin it can hold: the gap is mostly set by the kicks' reach.
			const float Max = Baseline.MeanGapCm - 4.0f;
			Short = FMath::Max(0.0f, (S.MeanGapCm - Max) / 8.0f);
			Want = FString::Printf(TEXT("gap %.0f cm, wants at most %.0f"), S.MeanGapCm, Max);
			break;
		}
		case EOpenStanceAIStyle::Counter:
		{
			const float Min = FMath::Max(Baseline.CountersPerMinute * 1.3f, 0.5f);
			Short = FMath::Max(0.0f, (Min - S.CountersPerMinute) / (0.25f * Min));
			Want = FString::Printf(TEXT("%.2f counters/min, wants at least %.2f"), S.CountersPerMinute, Min);
			break;
		}
		case EOpenStanceAIStyle::HeadKicker:
		{
			// Halfway from the all-rounder's head share to all head kicks.
			const float Min = 0.5f * (Baseline.HeadShare + 1.0f);
			Short = FMath::Max(0.0f, (Min - S.HeadShare) / 0.05f);
			Want = FString::Printf(TEXT("head %.0f%%, wants at least %.0f%%"), S.HeadShare * 100.0f, Min * 100.0f);
			break;
		}
		case EOpenStanceAIStyle::CutKicker:
		{
			const float Min = FMath::Max(Baseline.SideKicksPerMinute * 1.5f, 0.5f);
			Short = FMath::Max(0.0f, (Min - S.SideKicksPerMinute) / (0.25f * Min));
			Want = FString::Printf(TEXT("%.2f side kicks/min, wants at least %.2f"), S.SideKicksPerMinute, Min);
			break;
		}
		default:
			break;
		}
		Eval.Loss += FMath::Square(Short);
		if (!Want.IsEmpty())
		{
			Notes.Add(FString::Printf(TEXT("style: %s%s"), *Want, Short > 0.0f ? TEXT(" (short)") : TEXT(" (ok)")));
		}
	}
	Eval.Notes = FString::Join(Notes, TEXT("; "));
	return Eval;
}

TArray<FOpenStanceAITuneEval> FOpenStanceAITuner::EvaluateMany(const FOpenStanceAITuneSettings& Settings, const TArray<TArray<FOpenStanceAITuneParam>>& Candidates, uint32 SeedBase, int32 Matches)
{
	const TArray<FPairing> Pairs = Pairings(Settings);
	TArray<FJob> Jobs;
	for (int32 Candidate = 0; Candidate < Candidates.Num(); ++Candidate)
	{
		const FSide Tuned = TunedSide(Settings, Candidates[Candidate]);
		for (int32 Pair = 0; Pair < Pairs.Num(); ++Pair)
		{
			for (int32 Match = 0; Match < Matches; ++Match)
			{
				FJob& Job = Jobs.AddDefaulted_GetRef();
				Job.Candidate = Candidate;
				Job.Pairing = Pair;
				Job.Tuned = Tuned;
				Job.Other = Pairs[Pair].Other;
				// The same seeds and sides for every candidate: differences come from the values, not the dice.
				Job.TunedSide = Match % 2;
				Job.Seed = Mix(SeedBase, static_cast<uint32>(Pair * 1000 + Match));
			}
		}
	}
	PlayJobs(Settings, Jobs);

	TArray<FOpenStanceAITuneEval> Out;
	for (int32 Candidate = 0; Candidate < Candidates.Num(); ++Candidate)
	{
		TArray<FOpenStanceAITuneStats> Stats;
		Stats.SetNum(Pairs.Num());
		for (const FJob& Job : Jobs)
		{
			if (Job.Candidate == Candidate)
			{
				Stats[Job.Pairing].Add(Job.Stats);
			}
		}
		Out.Add(Score(Settings, Pairs, MoveTemp(Stats)));
	}
	return Out;
}

FOpenStanceAITuneEval FOpenStanceAITuner::Evaluate(const FOpenStanceAITuneSettings& Settings, const TArray<FOpenStanceAITuneParam>& Params, uint32 SeedBase, int32 Matches)
{
	return EvaluateMany(Settings, { Params }, SeedBase, Matches)[0];
}

void FOpenStanceAITuner::Emit(FOpenStanceAITuneResult& Result, const FString& Line) const
{
	Result.Log.Add(Line);
	if (LogSink)
	{
		LogSink(Line);
	}
}

FOpenStanceAITuneResult FOpenStanceAITuner::Run(const FOpenStanceAITuneSettings& InSettings)
{
	FOpenStanceAITuneResult Result;
	FOpenStanceAITuneSettings Settings = InSettings;
	Settings.Generations = FMath::Max(0, Settings.Generations);
	Settings.Offspring = FMath::Max(1, Settings.Offspring);
	Settings.Matches = FMath::Max(2, Settings.Matches);
	Settings.ValidationMatches = FMath::Max(2, Settings.ValidationMatches);
	Result.Settings = Settings;
	const double StartTime = FPlatformTime::Seconds();
	MatchesPlayed = 0;
	SimulatedSeconds = 0.0;
	bHaveBaseline = false;

	if (Settings.Goal == EOpenStanceAITuneGoal::Style && Settings.Style == EOpenStanceAIStyle::AllRounder)
	{
		Emit(Result, TEXT("The all-rounder is the yardstick the other styles are tuned against; tune a level for it instead (the ladder goal)."));
		return Result;
	}

	Result.Start = StartParams(Settings);
	Emit(Result, FString::Printf(TEXT("Tuning %s: %d generations x %d variations, %d matches each, %d x %.0f s rounds, seed %d"), *Result.Name(),
		Settings.Generations, Settings.Offspring, Settings.Matches, Settings.RoundCount, Settings.RoundSeconds, Settings.Seed));

	if (Settings.Goal == EOpenStanceAITuneGoal::Style)
	{
		// The yardstick: the all-rounder against itself, which the style should still differ from.
		FOpenStanceAITuneSettings Mirror = Settings;
		Mirror.Style = EOpenStanceAIStyle::AllRounder;
		const TArray<FPairing> Pairs = Pairings(Mirror);
		TArray<FJob> Jobs;
		const FSide Side = Pairs[0].Other;
		for (int32 Match = 0; Match < Settings.Matches * 2; ++Match)
		{
			FJob& Job = Jobs.AddDefaulted_GetRef();
			Job.Tuned = Side;
			Job.Other = Side;
			Job.TunedSide = Match % 2;
			Job.Seed = Mix(static_cast<uint32>(Settings.Seed), 0xBA5E0000u + Match);
		}
		PlayJobs(Settings, Jobs);
		Baseline = FOpenStanceAITuneStats();
		for (const FJob& Job : Jobs)
		{
			Baseline.Add(Job.Stats);
		}
		Baseline.Label = TEXT("All-rounder mirror");
		Baseline.Finish();
		bHaveBaseline = true;
		Emit(Result, FString::Printf(TEXT("Yardstick: %s"), *Baseline.Describe()));
	}

	FRandomStream Random(Settings.Seed);
	TArray<FOpenStanceAITuneParam> Current = Result.Start;
	float Sigma = FMath::Clamp(Settings.StepSize, 0.01f, 0.5f);
	for (int32 Generation = 0; Generation < Settings.Generations; ++Generation)
	{
		TArray<TArray<FOpenStanceAITuneParam>> Candidates;
		Candidates.Add(Current);
		for (int32 Child = 0; Child < Settings.Offspring; ++Child)
		{
			TArray<FOpenStanceAITuneParam> Variant = Current;
			for (FOpenStanceAITuneParam& P : Variant)
			{
				const float Range = FMath::Max(P.Max - P.Min, KINDA_SMALL_NUMBER);
				const float Unit = FMath::Clamp((P.Value - P.Min) / Range + Sigma * Gaussian(Random), 0.0f, 1.0f);
				P.Value = FMath::Clamp(Tidy(P.Name, P.Min + Unit * Range), P.Min, P.Max);
			}
			Candidates.Add(MoveTemp(Variant));
		}
		// Fresh seeds each generation, shared by every candidate: the current values are re-scored on them too, so a
		// lucky draw does not stay best.
		const uint32 SeedBase = Mix(static_cast<uint32>(Settings.Seed), static_cast<uint32>(Generation + 1));
		const TArray<FOpenStanceAITuneEval> Evals = EvaluateMany(Settings, Candidates, SeedBase, Settings.Matches);
		int32 Best = 0;
		for (int32 Index = 1; Index < Evals.Num(); ++Index)
		{
			if (Evals[Index].Loss < Evals[Best].Loss)
			{
				Best = Index;
			}
		}
		// A variation that won on these seeds must win again on fresh ones: picking the best of several on one set of
		// matches favours the luckiest, so it moves only if it is better over both sets together.
		bool bBetter = false;
		float Confirmed = Evals[Best].Loss;
		if (Best != 0)
		{
			const uint32 ConfirmBase = Mix(SeedBase, 0xC0F1C0F1u);
			const TArray<FOpenStanceAITuneEval> Again = EvaluateMany(Settings, { Current, Candidates[Best] }, ConfirmBase, Settings.Matches);
			const float ParentLoss = 0.5f * (Evals[0].Loss + Again[0].Loss);
			Confirmed = 0.5f * (Evals[Best].Loss + Again[1].Loss);
			bBetter = Confirmed < ParentLoss;
		}
		if (bBetter)
		{
			Current = Candidates[Best];
		}
		Sigma = FMath::Clamp(Sigma * (bBetter ? 1.3f : 0.82f), 0.02f, 0.4f);
		FString Pairs;
		for (const FOpenStanceAITuneStats& S : Evals[Best].Pairings)
		{
			Pairs += FString::Printf(TEXT(" | %s share %.2f wins %.2f"), *S.Label, S.PointShare, S.WinShare);
		}
		Emit(Result, FString::Printf(TEXT("Generation %d/%d: best variation %.2f (confirmed %.2f), current %.2f%s, step %.2f%s%s"), Generation + 1, Settings.Generations,
			Evals[Best].Loss, Confirmed, Evals[0].Loss, bBetter ? TEXT(", moved") : TEXT(", kept"), Sigma, *Pairs,
			Evals[Best].Notes.IsEmpty() ? TEXT("") : *(TEXT(" | ") + Evals[Best].Notes)));
	}
	Result.Best = Current;

	// The closing check: starting and tuned values on seeds the search never used.
	const uint32 CheckBase = Mix(static_cast<uint32>(Settings.Seed), 0x5EED5EEDu);
	const TArray<FOpenStanceAITuneEval> Checks = EvaluateMany(Settings, { Result.Start, Result.Best }, CheckBase, Settings.ValidationMatches);
	Result.StartCheck = Checks[0];
	Result.BestCheck = Checks[1];
	Result.bImproved = Result.BestCheck.Loss < Result.StartCheck.Loss;
	Emit(Result, FString::Printf(TEXT("Check on fresh seeds: starting loss %.2f, tuned loss %.2f: %s"), Result.StartCheck.Loss, Result.BestCheck.Loss,
		Result.bImproved ? TEXT("the tuned values are better") : TEXT("no better than the starting values; keep those")));

	Result.MatchesPlayed = MatchesPlayed;
	Result.SimulatedSeconds = SimulatedSeconds;
	Result.WallSeconds = FPlatformTime::Seconds() - StartTime;
	Emit(Result, FString::Printf(TEXT("%d matches, %.1f simulated hours in %.2f s (%.0fx real time)"), Result.MatchesPlayed,
		Result.SimulatedSeconds / 3600.0, Result.WallSeconds, Result.SimulatedSeconds / FMath::Max(Result.WallSeconds, 1e-3)));
	return Result;
}

FString FOpenStanceAITuneResult::Name() const
{
	if (Settings.Goal == EOpenStanceAITuneGoal::Style)
	{
		const FString Style = FOpenStanceAIOpponent::StyleName(Settings.Style).Replace(TEXT(" "), TEXT("")).Replace(TEXT("-"), TEXT(""));
		return FString::Printf(TEXT("Style_%s_%s"), *Style, *FOpenStanceAIOpponent::DifficultyName(Settings.Difficulty));
	}
	return FString::Printf(TEXT("Ladder_%s"), *FOpenStanceAIOpponent::DifficultyName(Settings.Difficulty));
}

FString FOpenStanceAITuneResult::ToReport() const
{
	TArray<FString> Lines;
	Lines.Add(FString::Printf(TEXT("AI tuning: %s"), *Name()));
	Lines.Add(Settings.Goal == EOpenStanceAITuneGoal::Style
		? FString::Printf(TEXT("Goal: the %s holds its own against the all-rounder at %s (point share %.2f) and still fights like itself."),
			*FOpenStanceAIOpponent::StyleName(Settings.Style), *FOpenStanceAIOpponent::DifficultyName(Settings.Difficulty), Settings.StyleTargetShare)
		: Settings.Difficulty == EOpenStanceAIDifficulty::Novice
			? FString::Printf(TEXT("Goal: Novice takes %.2f of the points against Normal."), 1.0f - Settings.LadderTargetShare)
			: FString::Printf(TEXT("Goal: %s takes %.2f of the points against the level below%s."), *FOpenStanceAIOpponent::DifficultyName(Settings.Difficulty),
				Settings.LadderTargetShare, Settings.bBelowOverride ? TEXT(" (as tuned in this run)") : TEXT("")));
	Lines.Add(FString::Printf(TEXT("Search: %d generations x %d variations, %d matches each, check on %d fresh matches, %d x %.0f s rounds, seed %d."),
		Settings.Generations, Settings.Offspring, Settings.Matches, Settings.ValidationMatches, Settings.RoundCount, Settings.RoundSeconds, Settings.Seed));
	Lines.Add(FString::Printf(TEXT("Played %d matches (%.1f simulated hours) in %.2f s."), MatchesPlayed, SimulatedSeconds / 3600.0, WallSeconds));
	Lines.Add(TEXT(""));
	Lines.Add(FString::Printf(TEXT("Result: %s"), bImproved ? TEXT("the tuned values are better on fresh seeds.") : TEXT("no better on fresh seeds; keep the current values.")));
	Lines.Add(FString::Printf(TEXT("  starting loss %.2f, tuned loss %.2f"), StartCheck.Loss, BestCheck.Loss));
	for (int32 Index = 0; Index < StartCheck.Pairings.Num() && Index < BestCheck.Pairings.Num(); ++Index)
	{
		Lines.Add(FString::Printf(TEXT("  start  %s"), *StartCheck.Pairings[Index].Describe()));
		Lines.Add(FString::Printf(TEXT("  tuned  %s"), *BestCheck.Pairings[Index].Describe()));
	}
	if (!StartCheck.Notes.IsEmpty() || !BestCheck.Notes.IsEmpty())
	{
		Lines.Add(FString::Printf(TEXT("  start  %s"), *StartCheck.Notes));
		Lines.Add(FString::Printf(TEXT("  tuned  %s"), *BestCheck.Notes));
	}
	Lines.Add(TEXT(""));
	Lines.Add(TEXT("Values (start -> tuned, allowed range):"));
	for (int32 Index = 0; Index < Start.Num() && Index < Best.Num(); ++Index)
	{
		const FOpenStanceAITuneParam& A = Start[Index];
		const FOpenStanceAITuneParam& B = Best[Index];
		Lines.Add(FString::Printf(TEXT("  %-24s %7.2f -> %7.2f   [%.2f .. %.2f]%s"), *A.Name, A.Value, B.Value, A.Min, A.Max,
			FMath::IsNearlyEqual(A.Value, B.Value, 0.005f) ? TEXT("") : TEXT("  *")));
	}
	Lines.Add(TEXT(""));
	Lines.Add(Settings.Goal == EOpenStanceAITuneGoal::Style
		? FString::Printf(TEXT("C++ for FOpenStanceAIStyleTuning::Get, case %s:"), *FOpenStanceAIOpponent::StyleName(Settings.Style))
		: FString::Printf(TEXT("C++ for FOpenStanceAIDifficultyTuning::Get, case %s:"), *FOpenStanceAIOpponent::DifficultyName(Settings.Difficulty)));
	const TCHAR* Var = Settings.Goal == EOpenStanceAITuneGoal::Style ? TEXT("S") : TEXT("Tn");
	for (const FOpenStanceAITuneParam& P : Best)
	{
		Lines.Add(FString::Printf(TEXT("\t\t%s.%s = %sf;"), Var, *P.Name, *Number(P.Value)));
	}
	Lines.Add(TEXT(""));
	Lines.Add(TEXT("Search log:"));
	for (const FString& Line : Log)
	{
		Lines.Add(TEXT("  ") + Line);
	}
	return FString::Join(Lines, LINE_TERMINATOR) + LINE_TERMINATOR;
}

FString FOpenStanceAITuneResult::ToJson() const
{
	auto Params = [](const TArray<FOpenStanceAITuneParam>& List)
	{
		TArray<FString> Items;
		for (const FOpenStanceAITuneParam& P : List)
		{
			Items.Add(FString::Printf(TEXT("\"%s\": %s"), *P.Name, *Number(P.Value)));
		}
		return TEXT("{ ") + FString::Join(Items, TEXT(", ")) + TEXT(" }");
	};
	auto Check = [](const FOpenStanceAITuneEval& Eval)
	{
		TArray<FString> Items;
		for (const FOpenStanceAITuneStats& S : Eval.Pairings)
		{
			Items.Add(FString::Printf(TEXT("{ \"pairing\": \"%s\", \"pointShare\": %s, \"winShare\": %s, \"meanGapCm\": %s, \"headShare\": %s, \"countersPerMinute\": %s, \"sideKicksPerMinute\": %s, \"unfinished\": %d }"),
				*S.Label, *Number(S.PointShare), *Number(S.WinShare), *Number(S.MeanGapCm), *Number(S.HeadShare), *Number(S.CountersPerMinute),
				*Number(S.SideKicksPerMinute), S.Unfinished));
		}
		return FString::Printf(TEXT("{ \"loss\": %s, \"pairings\": [ %s ] }"), *Number(Eval.Loss), *FString::Join(Items, TEXT(", ")));
	};
	return FString::Printf(TEXT("{\n  \"name\": \"%s\",\n  \"improved\": %s,\n  \"matches\": %d,\n  \"simulatedSeconds\": %s,\n  \"wallSeconds\": %s,\n  \"start\": %s,\n  \"tuned\": %s,\n  \"startCheck\": %s,\n  \"tunedCheck\": %s\n}\n"),
		*Name(), bImproved ? TEXT("true") : TEXT("false"), MatchesPlayed, *Number(SimulatedSeconds), *Number(WallSeconds), *Params(Start), *Params(Best),
		*Check(StartCheck), *Check(BestCheck));
}
