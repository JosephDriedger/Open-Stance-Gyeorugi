#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Combat/OpenStanceInputTake.h"
#include "Combat/OpenStanceMatchSim.h"
#include "OpenStanceInputDrill.generated.h"

/**
 * A guided recording session for the Skill Stick (issue #18): it asks a practitioner for one mapped move at a time, in a
 * given stance, and records each attempt as an FOpenStanceInputTake with what the recognizer read.
 *
 * Plain data in, takes out, so a test drives it with scripted frames. For each prompt it waits for the fighter to be in
 * the asked stance with the stick and buttons at rest (SettleSeconds with nothing read), records from there until the
 * recognizer's first reading (an attack, a generic fake, or a way of failing to make one) plus TailSeconds, or
 * TimeoutSeconds with none, then checks that a fresh replay of the take reads the same, and moves to the next prompt.
 */
class OPENSTANCE_API FOpenStanceInputDrill
{
public:
	struct FPrompt
	{
		FOpenStanceDrillMove Move;
		EOpenStanceStance Stance = EOpenStanceStance::RightLead;
	};

	struct FResult
	{
		FPrompt Prompt;
		FString Read;
		bool bReplayMatched = false;
		float Seconds = 0.0f;
	};

	enum class EPhase : uint8
	{
		Idle,
		Settling,
		Recording,
		Tail,
		Done
	};

	float SettleSeconds = 0.3f;
	float TimeoutSeconds = 8.0f;
	float TailSeconds = 0.3f;

	/** Every move in each stance, Repeats times; a stance's moves together, so the fighter switches stance once. */
	static TArray<FPrompt> MakePrompts(const TArray<FOpenStanceDrillMove>& Moves, const TArray<EOpenStanceStance>& Stances, int32 Repeats = 1);

	/** The words for a reading: a move's description, or what went wrong ("rejected: ..."). */
	static FString DescribeRead(const FString& Read);

	void Start(const TArray<FPrompt>& InPrompts, const FString& InPractitioner, float InWindowSeconds, float InDeadZonePercent);
	void Stop();

	/** One sim step of the drilled fighter, after its recognizer ran (IOpenStanceInputTap). */
	void Step(float DeltaSeconds, const FOpenStanceInputFrame& Frame, const FOpenStanceFighterState& State, double RecognizerClockBefore,
		const TArray<FOpenStanceInputEvent>& Events);

	EPhase GetPhase() const { return Phase; }
	bool IsRunning() const { return Phase == EPhase::Settling || Phase == EPhase::Recording || Phase == EPhase::Tail; }
	const FPrompt* GetPrompt() const { return Prompts.IsValidIndex(PromptIndex) ? &Prompts[PromptIndex] : nullptr; }
	int32 GetPromptIndex() const { return PromptIndex; }
	int32 NumPrompts() const { return Prompts.Num(); }
	bool IsWaitingForStance() const { return bWrongStance; }
	float GetWindowSeconds() const { return WindowSeconds; }
	float GetDeadZonePercent() const { return DeadZonePercent; }
	const FString& GetPractitioner() const { return Practitioner; }
	const TArray<FResult>& GetResults() const { return Results; }

	/** Takes finished since the last call, oldest first. */
	TArray<FOpenStanceInputTake> TakeFinished();

	int32 CountReadAsAsked() const;
	int32 CountReplayMatched() const;

	/** The lines to show on screen now: the prompt, how to throw it, the last result, progress. */
	TArray<FString> GetScreenLines() const;

	/** A plain-text report of the session: totals, every take, and the moves that were missed. */
	FString MakeSummary() const;

private:
	void Finish(const FString& Read);

	TArray<FPrompt> Prompts;
	TArray<FResult> Results;
	TArray<FOpenStanceInputTake> Finished;
	FOpenStanceInputTake Current;
	TArray<FOpenStanceInputEvent> LiveEvents;
	FString Practitioner;
	FString LiveRead;
	EPhase Phase = EPhase::Idle;
	int32 PromptIndex = 0;
	float WindowSeconds = 0.25f;
	float DeadZonePercent = 15.0f;
	float QuietSeconds = 0.0f;
	float Elapsed = 0.0f;
	float TailLeft = 0.0f;
	bool bWrongStance = false;
};

/**
 * os.InputDrill: records practitioners' Skill Stick takes in a running match (start one with os.Greybox), the player's
 * fighter against an idle opponent, with stamina and the clock held. Prompts show on screen; each take is written to
 * Resources/InputRecordings/<date>_<name>_w<window ms>/ with a summary.txt. Development builds only.
 *
 *   os.InputDrill [core|mapped|<Technique>] [window=0.25] [stance=both|right|left] [reps=1] [name=<practitioner>]
 *   os.InputDrill stop
 */
UCLASS()
class OPENSTANCE_API UOpenStanceInputDrillSubsystem : public UTickableWorldSubsystem, public IOpenStanceInputTap
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	virtual void OnFighterInput(int32 Fighter, float DeltaSeconds, const FOpenStanceInputFrame& Frame, const FOpenStanceFighterState& State,
		double RecognizerClockBefore, const TArray<FOpenStanceInputEvent>& Events) override;

	/** Starts a drill; false, with the reason, if there is no match to drill in or no move matches the set. */
	bool StartDrill(const TArray<FString>& Args, FString& OutMessage);
	void StopDrill(const FString& Why);

	const FOpenStanceInputDrill& GetDrill() const { return Drill; }
	const FString& GetSessionDir() const { return SessionDir; }

private:
	class UOpenStanceCombatDebugSubsystem* FindMatch() const;
	void SaveFinished();
	void ShowScreen() const;
	void EndSession();

	FOpenStanceInputDrill Drill;
	FString SessionDir;
	int32 SavedTakes = 0;
	int32 DrilledFighter = 0;
	bool bWasInfiniteStamina = false;
	double LastInputTime = 0.0;
	double SummaryUntil = 0.0;
	FString SummaryLine;
};
