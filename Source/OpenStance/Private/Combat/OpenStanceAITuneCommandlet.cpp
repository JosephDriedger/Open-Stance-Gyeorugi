#include "OpenStanceAITuneCommandlet.h"

#include "Combat/OpenStanceAITuner.h"
#include "Combat/OpenStanceMoveData.h"
#include "Engine/DataTable.h"
#include "HAL/FileManager.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"

DEFINE_LOG_CATEGORY_STATIC(LogOpenStanceAITune, Log, All);

UOpenStanceAITuneCommandlet::UOpenStanceAITuneCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 UOpenStanceAITuneCommandlet::Main(const FString& Params)
{
	// The game's move table, so the AI is tuned on the moves it plays; the seed rows if the asset is missing.
	const UDataTable* Table = Cast<UDataTable>(FSoftObjectPath(TEXT("/Game/Combat/DT_MoveData.DT_MoveData")).TryLoad());
	if (!Table || Table->RowStruct != FOpenStanceMoveRow::StaticStruct())
	{
		UE_LOG(LogOpenStanceAITune, Warning, TEXT("DT_MoveData not found; tuning on the seed move rows."));
		UDataTable* Seed = FOpenStanceMoveData::CreateSeedTable(GetTransientPackage());
		Seed->AddToRoot();
		Table = Seed;
	}

	FOpenStanceAITuneSettings Base;
	FParse::Value(*Params, TEXT("Generations="), Base.Generations);
	FParse::Value(*Params, TEXT("Offspring="), Base.Offspring);
	FParse::Value(*Params, TEXT("Matches="), Base.Matches);
	FParse::Value(*Params, TEXT("Checks="), Base.ValidationMatches);
	FParse::Value(*Params, TEXT("Seed="), Base.Seed);
	FParse::Value(*Params, TEXT("Step="), Base.StepSize);
	FParse::Value(*Params, TEXT("Rounds="), Base.RoundCount);
	FParse::Value(*Params, TEXT("RoundSeconds="), Base.RoundSeconds);
	FParse::Value(*Params, TEXT("Threads="), Base.Threads);
	FParse::Value(*Params, TEXT("StyleShare="), Base.StyleTargetShare);
	FParse::Value(*Params, TEXT("LadderShare="), Base.LadderTargetShare);
	FParse::Value(*Params, TEXT("Stagger="), Base.StaggerSeconds);
	Base.bProtectReeling = FParse::Param(*Params, TEXT("ProtectReeling"));

	FString GoalText = TEXT("Style");
	FString StyleText = TEXT("All");
	FString DifficultyText;
	FParse::Value(*Params, TEXT("Goal="), GoalText);
	FParse::Value(*Params, TEXT("Style="), StyleText);
	FParse::Value(*Params, TEXT("Difficulty="), DifficultyText);
	if (GoalText.Equals(TEXT("Features"), ESearchCase::IgnoreCase))
	{
		// What each level's additions are worth against the level below (FOpenStanceAITuner::CompareFeatures).
		int32 Matches = 400;
		FParse::Value(*Params, TEXT("Matches="), Matches);
		TArray<EOpenStanceAIDifficulty> Levels = { EOpenStanceAIDifficulty::Normal, EOpenStanceAIDifficulty::Advanced, EOpenStanceAIDifficulty::Master };
		EOpenStanceAIDifficulty Level;
		if (!DifficultyText.IsEmpty() && !DifficultyText.Equals(TEXT("All"), ESearchCase::IgnoreCase))
		{
			if (!FOpenStanceAIOpponent::ParseDifficulty(DifficultyText, Level))
			{
				UE_LOG(LogOpenStanceAITune, Error, TEXT("Unknown -Difficulty=%s."), *DifficultyText);
				return 1;
			}
			Levels = { Level };
		}
		const FString Folder = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("AITuning"));
		IFileManager::Get().MakeDirectory(*Folder, true);
		const FString Stamp = FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S"));
		for (const EOpenStanceAIDifficulty L : Levels)
		{
			FOpenStanceAITuneSettings S = Base;
			S.Difficulty = L;
			FOpenStanceAITuner Tuner(Table);
			const TArray<FString> Lines = Tuner.CompareFeatures(S, Matches);
			for (const FString& Line : Lines)
			{
				UE_LOG(LogOpenStanceAITune, Display, TEXT("%s"), *Line);
			}
			const FString File = FPaths::Combine(Folder, FString::Printf(TEXT("%s_Features_%s.txt"), *Stamp, *FOpenStanceAIOpponent::DifficultyName(L)));
			FFileHelper::SaveStringToFile(FString::Join(Lines, LINE_TERMINATOR) + LINE_TERMINATOR, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}
		return 0;
	}

	const bool bStyles = GoalText.Equals(TEXT("Style"), ESearchCase::IgnoreCase) || GoalText.Equals(TEXT("All"), ESearchCase::IgnoreCase);
	const bool bLadder = GoalText.Equals(TEXT("Ladder"), ESearchCase::IgnoreCase) || GoalText.Equals(TEXT("All"), ESearchCase::IgnoreCase);
	if (!bStyles && !bLadder)
	{
		UE_LOG(LogOpenStanceAITune, Error, TEXT("-Goal must be Style, Ladder or All (got %s)."), *GoalText);
		return 1;
	}

	TArray<FOpenStanceAITuneSettings> Runs;
	if (bStyles)
	{
		EOpenStanceAIDifficulty Level = EOpenStanceAIDifficulty::Advanced;
		if (!DifficultyText.IsEmpty() && !DifficultyText.Equals(TEXT("All"), ESearchCase::IgnoreCase) && !FOpenStanceAIOpponent::ParseDifficulty(DifficultyText, Level))
		{
			UE_LOG(LogOpenStanceAITune, Error, TEXT("Unknown -Difficulty=%s."), *DifficultyText);
			return 1;
		}
		TArray<EOpenStanceAIStyle> Styles;
		if (StyleText.Equals(TEXT("All"), ESearchCase::IgnoreCase))
		{
			Styles = { EOpenStanceAIStyle::Pressure, EOpenStanceAIStyle::Counter, EOpenStanceAIStyle::HeadKicker, EOpenStanceAIStyle::CutKicker };
		}
		else
		{
			EOpenStanceAIStyle Style;
			if (!FOpenStanceAIOpponent::ParseStyle(StyleText, Style) || Style == EOpenStanceAIStyle::AllRounder)
			{
				UE_LOG(LogOpenStanceAITune, Error, TEXT("-Style must be Pressure, Counter, HeadKicker, CutKicker or All (got %s)."), *StyleText);
				return 1;
			}
			Styles.Add(Style);
		}
		for (const EOpenStanceAIStyle Style : Styles)
		{
			FOpenStanceAITuneSettings S = Base;
			S.Goal = EOpenStanceAITuneGoal::Style;
			S.Style = Style;
			S.Difficulty = Level;
			Runs.Add(S);
		}
	}
	if (bLadder)
	{
		TArray<EOpenStanceAIDifficulty> Levels;
		EOpenStanceAIDifficulty Level;
		if (DifficultyText.IsEmpty() || DifficultyText.Equals(TEXT("All"), ESearchCase::IgnoreCase) || bStyles)
		{
			// From the bottom up; Novice is the anchor the others are tuned from.
			Levels = { EOpenStanceAIDifficulty::Normal, EOpenStanceAIDifficulty::Advanced, EOpenStanceAIDifficulty::Master };
		}
		else if (FOpenStanceAIOpponent::ParseDifficulty(DifficultyText, Level))
		{
			Levels.Add(Level);
		}
		else
		{
			UE_LOG(LogOpenStanceAITune, Error, TEXT("Unknown -Difficulty=%s."), *DifficultyText);
			return 1;
		}
		for (const EOpenStanceAIDifficulty L : Levels)
		{
			FOpenStanceAITuneSettings S = Base;
			S.Goal = EOpenStanceAITuneGoal::Ladder;
			S.Difficulty = L;
			Runs.Add(S);
		}
	}

	const FString Folder = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("AITuning"));
	IFileManager::Get().MakeDirectory(*Folder, true);
	const FString Stamp = FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S"));
	TArray<FString> Summary;
	// Each ladder level plays the level below as this run left it, so the ladder is tuned from the bottom up.
	TMap<EOpenStanceAIDifficulty, FOpenStanceAIDifficultyTuning> Tuned;
	for (FOpenStanceAITuneSettings Settings : Runs)
	{
		if (Settings.Goal == EOpenStanceAITuneGoal::Ladder && Settings.Difficulty != EOpenStanceAIDifficulty::Novice)
		{
			const EOpenStanceAIDifficulty BelowLevel = static_cast<EOpenStanceAIDifficulty>(static_cast<int32>(Settings.Difficulty) - 1);
			if (const FOpenStanceAIDifficultyTuning* Below = Tuned.Find(BelowLevel))
			{
				Settings.bBelowOverride = true;
				Settings.Below = *Below;
			}
		}
		FOpenStanceAITuner Tuner(Table);
		Tuner.LogSink = [](const FString& Line) { UE_LOG(LogOpenStanceAITune, Display, TEXT("%s"), *Line); };
		const FOpenStanceAITuneResult Result = Tuner.Run(Settings);
		if (Result.Best.Num() == 0)
		{
			continue;
		}
		if (Settings.Goal == EOpenStanceAITuneGoal::Ladder)
		{
			FOpenStanceAIDifficultyTuning Level = FOpenStanceAIDifficultyTuning::Get(Settings.Difficulty);
			FOpenStanceAITuner::Apply(Result.bImproved ? Result.Best : Result.Start, Level);
			Tuned.Add(Settings.Difficulty, Level);
		}
		const FString File = FPaths::Combine(Folder, FString::Printf(TEXT("%s_%s"), *Stamp, *Result.Name()));
		FFileHelper::SaveStringToFile(Result.ToReport(), *(File + TEXT(".txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		FFileHelper::SaveStringToFile(Result.ToJson(), *(File + TEXT(".json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		UE_LOG(LogOpenStanceAITune, Display, TEXT("Wrote %s.txt"), *File);
		Summary.Add(FString::Printf(TEXT("%-36s loss %6.2f -> %6.2f  %s"), *Result.Name(), Result.StartCheck.Loss, Result.BestCheck.Loss,
			Result.bImproved ? TEXT("tuned values better") : TEXT("keep current values")));
	}
	UE_LOG(LogOpenStanceAITune, Display, TEXT("AI tuning done:"));
	for (const FString& Line : Summary)
	{
		UE_LOG(LogOpenStanceAITune, Display, TEXT("  %s"), *Line);
	}
	return 0;
}
