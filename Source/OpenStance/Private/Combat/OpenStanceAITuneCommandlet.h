#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "OpenStanceAITuneCommandlet.generated.h"

/**
 * Runs the AI tuning search (FOpenStanceAITuner) headless and writes each result to Saved/AITuning as a report with the
 * C++ lines to paste and a JSON file. It changes no source and no assets.
 *
 *   UnrealEditor-Cmd.exe OpenStance.uproject -run=OpenStanceAITune -Goal=Style -Style=Pressure -Difficulty=Advanced
 *   UnrealEditor-Cmd.exe OpenStance.uproject -run=OpenStanceAITune -Goal=Ladder -Difficulty=All
 *
 * -Goal=Style|Ladder|All|Features   Style balances one style against the all-rounder; Ladder spaces one level from its neighbours;
 *                          All runs every style (at -Difficulty) and then every level.
 *                          Features plays each level (default Normal, Advanced, Master) against the one below with each
 *                          thing it adds switched off in turn, to show what helps and what hurts (-Matches=400).
 * -Style=Pressure|Counter|HeadKicker|CutKicker|All   (Style goal; default All)
 * -Difficulty=Novice|Normal|Advanced|Master|All      (the Style goal's level, default Advanced; the Ladder goal's level, default All)
 * -Generations=20 -Offspring=4 -Matches=8 -Checks=16 -Seed=1 -Step=0.15
 * -Rounds=3 -RoundSeconds=120   (WT's rules; shorter rounds run faster and tune less faithfully)
 * -Threads=0                    (0 plays matches in parallel; 1 one after another; results are the same)
 */
UCLASS()
class UOpenStanceAITuneCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UOpenStanceAITuneCommandlet();

	virtual int32 Main(const FString& Params) override;
};
