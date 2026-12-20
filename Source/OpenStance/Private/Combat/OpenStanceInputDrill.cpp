#include "Combat/OpenStanceInputDrill.h"

#include "Combat/OpenStanceCombatDebugSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Menu/OpenStanceUserSettings.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

// --- the drill ---------------------------------------------------------------------------------------------------------

TArray<FOpenStanceInputDrill::FPrompt> FOpenStanceInputDrill::MakePrompts(const TArray<FOpenStanceDrillMove>& Moves,
	const TArray<EOpenStanceStance>& Stances, int32 Repeats)
{
	TArray<FPrompt> Out;
	for (const EOpenStanceStance Stance : Stances)
	{
		for (int32 Repeat = 0; Repeat < FMath::Max(1, Repeats); ++Repeat)
		{
			for (const FOpenStanceDrillMove& Move : Moves)
			{
				Out.Add({ Move, Stance });
			}
		}
	}
	return Out;
}

FString FOpenStanceInputDrill::DescribeRead(const FString& Read)
{
	FOpenStanceDrillMove Move;
	if (FOpenStanceDrillMove::FromKey(Read, Move))
	{
		return Move.Describe();
	}
	if (Read == TEXT("Rejected")) { return TEXT("rejected: the stick path matched no gesture"); }
	if (Read == TEXT("Expired")) { return TEXT("expired: the window closed partway through a gesture"); }
	if (Read == TEXT("JumpExpired")) { return TEXT("the jump tap ran out before a gesture"); }
	if (Read == TEXT("Cancelled")) { return TEXT("cancelled by LT"); }
	if (Read == TEXT("Defense")) { return TEXT("read as Active Defense (LT)"); }
	return TEXT("nothing read");
}

void FOpenStanceInputDrill::Start(const TArray<FPrompt>& InPrompts, const FString& InPractitioner, float InWindowSeconds, float InDeadZonePercent)
{
	Prompts = InPrompts;
	Results.Reset();
	Finished.Reset();
	Practitioner = InPractitioner;
	WindowSeconds = InWindowSeconds;
	DeadZonePercent = InDeadZonePercent;
	PromptIndex = 0;
	QuietSeconds = 0.0f;
	bWrongStance = false;
	Phase = Prompts.IsEmpty() ? EPhase::Done : EPhase::Settling;
}

void FOpenStanceInputDrill::Stop()
{
	Phase = Results.IsEmpty() ? EPhase::Idle : EPhase::Done;
}

void FOpenStanceInputDrill::Step(float DeltaSeconds, const FOpenStanceInputFrame& Frame, const FOpenStanceFighterState& State,
	double RecognizerClockBefore, const TArray<FOpenStanceInputEvent>& Events)
{
	const FPrompt* Prompt = GetPrompt();
	if (!IsRunning() || !Prompt)
	{
		return;
	}
	if (Phase == EPhase::Settling)
	{
		// Rest first, so the take starts from a recognizer with nothing in progress: a fresh one replays it exactly.
		bWrongStance = State.Stance != Prompt->Stance;
		const bool bQuiet = !bWrongStance && Frame.RightStick.Size() < 0.2 && !Frame.bRT && !Frame.bRB && !Frame.bLB && !Frame.bLT
			&& !Frame.bY && !State.bJumpPrimed && Events.IsEmpty();
		QuietSeconds = bQuiet ? QuietSeconds + DeltaSeconds : 0.0f;
		if (QuietSeconds >= SettleSeconds)
		{
			Current = FOpenStanceInputTake();
			Current.Practitioner = Practitioner;
			Current.Recorded = FDateTime::UtcNow().ToIso8601();
			Current.WindowSeconds = WindowSeconds;
			Current.DeadZonePercent = DeadZonePercent;
			Current.Asked = Prompt->Move;
			LiveEvents.Reset();
			LiveRead.Reset();
			Elapsed = 0.0f;
			Phase = EPhase::Recording;
		}
		return;
	}

	if (Current.Frames.IsEmpty())
	{
		Current.StartClock = RecognizerClockBefore;
	}
	FOpenStanceInputTakeFrame& Recorded = Current.Frames.AddDefaulted_GetRef();
	Recorded.DeltaSeconds = DeltaSeconds;
	Recorded.Input = Frame;
	Recorded.Stance = State.Stance;
	Elapsed += DeltaSeconds;

	if (Phase == EPhase::Recording)
	{
		LiveEvents.Append(Events);
		if (Events.ContainsByPredicate(&FOpenStanceInputTake::IsReading))
		{
			LiveRead = FOpenStanceInputTake::ReadOf(LiveEvents);
			Phase = EPhase::Tail;
			TailLeft = TailSeconds;
		}
		else if (Elapsed >= TimeoutSeconds)
		{
			Finish(TEXT("Nothing"));
		}
		return;
	}
	TailLeft -= DeltaSeconds;
	if (TailLeft <= 0.0f)
	{
		Finish(LiveRead);
	}
}

void FOpenStanceInputDrill::Finish(const FString& Read)
{
	Current.ReadAtRecording = Read;
	FResult& Result = Results.AddDefaulted_GetRef();
	Result.Prompt = Prompts[PromptIndex];
	Result.Read = Read;
	Result.bReplayMatched = Current.ReadNow() == Read;
	Result.Seconds = Current.GetSeconds();
	Finished.Add(MoveTemp(Current));
	Current = FOpenStanceInputTake();
	++PromptIndex;
	QuietSeconds = 0.0f;
	Phase = Prompts.IsValidIndex(PromptIndex) ? EPhase::Settling : EPhase::Done;
}

TArray<FOpenStanceInputTake> FOpenStanceInputDrill::TakeFinished()
{
	TArray<FOpenStanceInputTake> Out = MoveTemp(Finished);
	Finished.Reset();
	return Out;
}

int32 FOpenStanceInputDrill::CountReadAsAsked() const
{
	return Results.FilterByPredicate([](const FResult& R) { return R.Read == R.Prompt.Move.ToKey(); }).Num();
}

int32 FOpenStanceInputDrill::CountReplayMatched() const
{
	return Results.FilterByPredicate([](const FResult& R) { return R.bReplayMatched; }).Num();
}

TArray<FString> FOpenStanceInputDrill::GetScreenLines() const
{
	TArray<FString> Lines;
	if (const FResult* Last = Results.IsEmpty() ? nullptr : &Results.Last())
	{
		const bool bOk = Last->Read == Last->Prompt.Move.ToKey();
		Lines.Add(FString::Printf(TEXT("Last: %s  %s"), bOk ? TEXT("read as asked") : TEXT("MISSED, read"), bOk ? TEXT("") : *DescribeRead(Last->Read)));
	}
	const FPrompt* Prompt = GetPrompt();
	if (!IsRunning() || !Prompt)
	{
		Lines.Add(FString::Printf(TEXT("Input drill finished: %d of %d read as asked"), CountReadAsAsked(), Results.Num()));
		return Lines;
	}
	const TCHAR* Stance = Prompt->Stance == EOpenStanceStance::LeftLead ? TEXT("Left Lead") : TEXT("Right Lead");
	Lines.Add(FString::Printf(TEXT("Input drill %d / %d   window %.2f s   %s"), PromptIndex + 1, Prompts.Num(), WindowSeconds, Stance));
	Lines.Add(FString::Printf(TEXT("Throw: %s"), *Prompt->Move.Describe()));
	Lines.Add(FString::Printf(TEXT("       %s"), *Prompt->Move.HowTo(Prompt->Stance)));
	if (bWrongStance)
	{
		Lines.Add(FString::Printf(TEXT("Switch sides (A) to %s first"), Stance));
	}
	else if (Phase == EPhase::Settling)
	{
		Lines.Add(TEXT("Let go of the stick and buttons..."));
	}
	else
	{
		Lines.Add(TEXT("Go"));
	}
	return Lines;
}

FString FOpenStanceInputDrill::MakeSummary() const
{
	FString Text = TEXT("Open Stance input drill (issue #18)\n");
	Text += FString::Printf(TEXT("practitioner: %s   window: %.2f s   dead zone: %.0f%%   finished: %s\n"), *Practitioner, WindowSeconds,
		DeadZonePercent, *FDateTime::UtcNow().ToIso8601());
	const int32 Asked = CountReadAsAsked();
	Text += FString::Printf(TEXT("read as asked: %d of %d (%.0f%%)\n"), Asked, Results.Num(), Results.IsEmpty() ? 0.0 : 100.0 * Asked / Results.Num());
	Text += FString::Printf(TEXT("replays reading the same as live: %d of %d\n\n"), CountReplayMatched(), Results.Num());
	Text += TEXT("  #  stance  result  seconds  asked / read\n");
	for (int32 Index = 0; Index < Results.Num(); ++Index)
	{
		const FResult& R = Results[Index];
		const bool bOk = R.Read == R.Prompt.Move.ToKey();
		Text += FString::Printf(TEXT("%3d  %s       %s  %6.2f   %s%s%s\n"), Index + 1, R.Prompt.Stance == EOpenStanceStance::LeftLead ? TEXT("L") : TEXT("R"),
			bOk ? TEXT("ok  ") : TEXT("MISS"), R.Seconds, *R.Prompt.Move.Describe(), bOk ? TEXT("") : TEXT("  ->  "), bOk ? TEXT("") : *DescribeRead(R.Read));
		if (!R.bReplayMatched)
		{
			Text += TEXT("           (the replay of this take reads differently: report it)\n");
		}
	}
	return Text;
}

// --- the subsystem -----------------------------------------------------------------------------------------------------

namespace
{
	constexpr uint64 DrillScreenKey = 0x05D2111;
}

bool UOpenStanceInputDrillSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
#if UE_BUILD_SHIPPING
	return false;
#else
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld();
#endif
}

void UOpenStanceInputDrillSubsystem::Deinitialize()
{
	// The match's sim must not keep a pointer to a drill that is gone.
	if (UOpenStanceCombatDebugSubsystem* Match = FindMatch(); Match && Match->GetSim().InputTap == this)
	{
		Match->GetSim().InputTap = nullptr;
	}
	Super::Deinitialize();
}

TStatId UOpenStanceInputDrillSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UOpenStanceInputDrillSubsystem, STATGROUP_Tickables);
}

UOpenStanceCombatDebugSubsystem* UOpenStanceInputDrillSubsystem::FindMatch() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UOpenStanceCombatDebugSubsystem>() : nullptr;
}

void UOpenStanceInputDrillSubsystem::OnFighterInput(int32 Fighter, float DeltaSeconds, const FOpenStanceInputFrame& Frame,
	const FOpenStanceFighterState& State, double RecognizerClockBefore, const TArray<FOpenStanceInputEvent>& Events)
{
	if (Fighter == DrilledFighter && Drill.IsRunning())
	{
		Drill.Step(DeltaSeconds, Frame, State, RecognizerClockBefore, Events);
		LastInputTime = FPlatformTime::Seconds();
	}
}

bool UOpenStanceInputDrillSubsystem::StartDrill(const TArray<FString>& Args, FString& OutMessage)
{
	UOpenStanceCombatDebugSubsystem* Match = FindMatch();
	if (!Match || !Match->IsGreyboxActive())
	{
		OutMessage = TEXT("no match is running: start one first (os.Greybox 1, or Play Now)");
		return false;
	}
	FString Set = TEXT("core");
	FString Name = TEXT("practitioner");
	FString StanceArg = TEXT("both");
	float Window = 0.0f;
	int32 Repeats = 1;
	for (const FString& Arg : Args)
	{
		FString Key, Value;
		if (Arg.Split(TEXT("="), &Key, &Value))
		{
			if (Key == TEXT("window")) { Window = FCString::Atof(*Value); }
			else if (Key == TEXT("stance")) { StanceArg = Value; }
			else if (Key == TEXT("reps")) { Repeats = FMath::Clamp(FCString::Atoi(*Value), 1, 10); }
			else if (Key == TEXT("name")) { Name = Value; }
		}
		else
		{
			Set = Arg;
		}
	}

	TArray<FOpenStanceDrillMove> Moves;
	EOpenStanceTechnique Technique;
	if (Set.Equals(TEXT("core"), ESearchCase::IgnoreCase))
	{
		Moves = FOpenStanceDrillMove::MakeCore();
	}
	else if (Set.Equals(TEXT("mapped"), ESearchCase::IgnoreCase) || Set.Equals(TEXT("full"), ESearchCase::IgnoreCase))
	{
		Moves = FOpenStanceDrillMove::MakeMapped();
	}
	else if (FOpenStanceDrillMove::TechniqueFromName(Set, Technique))
	{
		Moves = FOpenStanceDrillMove::MakeMapped().FilterByPredicate([Technique](const FOpenStanceDrillMove& M) { return M.Technique == Technique; });
	}
	if (Moves.IsEmpty())
	{
		OutMessage = FString::Printf(TEXT("no moves in '%s': use core, mapped, or a technique (SideKick, Roundhouse, Hook, Axe, SpinSide, SpinHook, Tornado)"), *Set);
		return false;
	}
	TArray<EOpenStanceStance> Stances;
	if (!StanceArg.Equals(TEXT("left"), ESearchCase::IgnoreCase))
	{
		Stances.Add(EOpenStanceStance::RightLead);
	}
	if (!StanceArg.Equals(TEXT("right"), ESearchCase::IgnoreCase))
	{
		Stances.Add(EOpenStanceStance::LeftLead);
	}

	// The player's own dead zone; the window from the command, or the Options screen's (GDD 7.8).
	const UOpenStanceUserSettings* Settings = UOpenStanceUserSettings::Get();
	const float DeadZone = Settings ? Settings->SkillStickDeadZone : 15.0f;
	Window = FMath::Clamp(Window > 0.0f ? Window : (Settings ? Settings->StickInputWindow : 0.25f), FOpenStanceSkillStickConfig::MinWindowSeconds,
		FOpenStanceSkillStickConfig::MaxWindowSeconds);

	FOpenStanceMatchSim& Sim = Match->GetSim();
	DrilledFighter = Match->GetPlayerIndex();
	Sim.Fighters[DrilledFighter].Recognizer.Config = FOpenStanceSkillStickConfig::FromSettings(DeadZone, Window);
	Sim.InputTap = this;
	bWasInfiniteStamina = Sim.bInfiniteStamina;
	Match->SetInfiniteStamina(true);
	FString Ignored;
	Match->SetAIMode(TEXT("idle"), Ignored);

	const FString SafeName = FPaths::MakeValidFileName(Name.Replace(TEXT(" "), TEXT("-")));
	SessionDir = FPaths::Combine(FOpenStanceInputTake::GetTakesDir(), FString::Printf(TEXT("%s_%s_w%03d"), *FDateTime::Now().ToString(TEXT("%Y-%m-%d_%H%M%S")),
		*SafeName, FMath::RoundToInt(Window * 1000.0f)));
	SavedTakes = 0;
	Drill.Start(FOpenStanceInputDrill::MakePrompts(Moves, Stances, Repeats), Name, Window, DeadZone);
	OutMessage = FString::Printf(TEXT("input drill: %d prompts at a %.2f s window; takes go to %s"), Drill.NumPrompts(), Window, *SessionDir);
	UE_LOG(LogTemp, Display, TEXT("OpenStance: %s"), *OutMessage);
	return true;
}

void UOpenStanceInputDrillSubsystem::StopDrill(const FString& Why)
{
	if (!Drill.IsRunning() && Drill.GetPhase() != FOpenStanceInputDrill::EPhase::Done)
	{
		return;
	}
	Drill.Stop();
	UE_LOG(LogTemp, Display, TEXT("OpenStance: input drill stopped (%s)"), *Why);
	EndSession();
}

void UOpenStanceInputDrillSubsystem::SaveFinished()
{
	for (const FOpenStanceInputTake& Take : Drill.TakeFinished())
	{
		++SavedTakes;
		const FString Stance = Take.Frames.IsEmpty() || Take.Frames[0].Stance == EOpenStanceStance::RightLead ? TEXT("R") : TEXT("L");
		const FString File = FPaths::Combine(SessionDir, FString::Printf(TEXT("%03d_%s_%s.take"), SavedTakes, *Stance, *Take.Asked.ToKey().Replace(TEXT(" "), TEXT("-"))));
		const bool bSaved = Take.Save(File);
		UE_LOG(LogTemp, Display, TEXT("OpenStance: input drill take %d: asked %s, read %s%s"), SavedTakes, *Take.Asked.ToKey(), *Take.ReadAtRecording,
			bSaved ? TEXT("") : TEXT(" (could not save)"));
	}
}

void UOpenStanceInputDrillSubsystem::EndSession()
{
	SaveFinished();
	if (!Drill.GetResults().IsEmpty())
	{
		FFileHelper::SaveStringToFile(Drill.MakeSummary(), *FPaths::Combine(SessionDir, TEXT("summary.txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}
	SummaryLine = FString::Printf(TEXT("Input drill: %d of %d read as asked. Summary in %s"), Drill.CountReadAsAsked(), Drill.GetResults().Num(), *SessionDir);
	SummaryUntil = FPlatformTime::Seconds() + 30.0;
	UE_LOG(LogTemp, Display, TEXT("OpenStance: %s"), *SummaryLine);
	if (UOpenStanceCombatDebugSubsystem* Match = FindMatch())
	{
		if (Match->GetSim().InputTap == this)
		{
			Match->GetSim().InputTap = nullptr;
		}
		Match->SetInfiniteStamina(bWasInfiniteStamina);
		if (const UOpenStanceUserSettings* Settings = UOpenStanceUserSettings::Get())
		{
			Match->GetSim().Fighters[DrilledFighter].Recognizer.Config = FOpenStanceSkillStickConfig::FromSettings(Settings->SkillStickDeadZone, Settings->StickInputWindow);
		}
	}
	Drill = FOpenStanceInputDrill();
}

void UOpenStanceInputDrillSubsystem::ShowScreen() const
{
	if (!GEngine)
	{
		return;
	}
	TArray<FString> Lines = Drill.IsRunning() ? Drill.GetScreenLines() : TArray<FString>{ SummaryLine };
	if (Drill.IsRunning() && FPlatformTime::Seconds() - LastInputTime > 1.0)
	{
		Lines.Add(TEXT("(waiting for play: the drill records while the round is running)"));
	}
	for (int32 Index = 0; Index < 6; ++Index)
	{
		GEngine->AddOnScreenDebugMessage(DrillScreenKey + Index, 0.5f, Index == 1 ? FColor::Yellow : FColor::White,
			Lines.IsValidIndex(Index) ? Lines[Index] : FString(TEXT(" ")), false, FVector2D(1.4f, 1.4f));
	}
}

void UOpenStanceInputDrillSubsystem::Tick(float DeltaTime)
{
	if (Drill.IsRunning() || Drill.GetPhase() == FOpenStanceInputDrill::EPhase::Done)
	{
		UOpenStanceCombatDebugSubsystem* Match = FindMatch();
		if (!Match || !Match->IsGreyboxActive())
		{
			StopDrill(TEXT("the match ended"));
			return;
		}
		FOpenStanceMatchSim& Sim = Match->GetSim();
		Sim.InputTap = this;
		if (Sim.Match.ClockSeconds < 60.0f)
		{
			Match->SetClockCheat(600.0f);   // the round never runs out mid-drill
		}
		SaveFinished();
		if (Drill.GetPhase() == FOpenStanceInputDrill::EPhase::Done)
		{
			EndSession();
		}
		ShowScreen();
	}
	else if (FPlatformTime::Seconds() < SummaryUntil)
	{
		ShowScreen();
	}
}

#if !UE_BUILD_SHIPPING
namespace
{
	FAutoConsoleCommandWithWorldAndArgs InputDrillCommand(TEXT("os.InputDrill"),
		TEXT("os.InputDrill [core|mapped|<Technique>] [window=0.25] [stance=both|right|left] [reps=1] [name=<practitioner>] | stop - ")
		TEXT("records Skill Stick takes for each move in a running match, to Resources/InputRecordings"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UOpenStanceInputDrillSubsystem* Drill = World ? World->GetSubsystem<UOpenStanceInputDrillSubsystem>() : nullptr;
			if (!Drill)
			{
				return;
			}
			if (Args.Num() >= 1 && Args[0].Equals(TEXT("stop"), ESearchCase::IgnoreCase))
			{
				Drill->StopDrill(TEXT("os.InputDrill stop"));
				return;
			}
			FString Message;
			if (!Drill->StartDrill(Args, Message))
			{
				UE_LOG(LogTemp, Warning, TEXT("OpenStance: os.InputDrill: %s"), *Message);
			}
		}));
}
#endif
