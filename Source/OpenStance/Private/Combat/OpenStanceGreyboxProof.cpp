#include "Combat/OpenStanceGreyboxProof.h"

namespace
{
	constexpr float Tick = FOpenStanceGreyboxProof::StepSeconds;

	struct FProofRun
	{
		FOpenStanceMatchSim& Sim;
		FOpenStanceFighterControls Chung;
		FOpenStanceFighterControls Hong;
		TArray<FOpenStanceGreyboxProof::FStage> Stages;
		FOpenStanceGreyboxProof::FTrack* Track = nullptr;

		explicit FProofRun(FOpenStanceMatchSim& InSim) : Sim(InSim) {}

		/** One 60 Hz step, recorded for the live replay. */
		void Step()
		{
			if (Track)
			{
				Track->Chung.Add(Chung);
			}
			Sim.Step(Tick, Chung, Hong);
		}

		/** The on-screen caption for the stage that starts with the next step. */
		void Caption(const TCHAR* Text)
		{
			if (Track)
			{
				Track->Captions.Emplace(Track->Chung.Num(), Text);
			}
		}

		void Hold(float Seconds)
		{
			const int32 Count = FMath::Max(1, FMath::RoundToInt(Seconds / Tick));
			for (int32 Index = 0; Index < Count; ++Index)
			{
				Step();
			}
		}

		/** Pushes the right stick one way for a few frames, then back to centre. */
		void Flick(const FVector2D& Stick)
		{
			Chung.RightStick = Stick;
			Hold(0.05f);
			Chung.RightStick = FVector2D::ZeroVector;
			Hold(0.1f);
		}

		/** Lets both fighters finish whatever they are doing. */
		void Settle()
		{
			for (int32 Index = 0; Index < 400; ++Index)
			{
				Step();
				if (Sim.Fighters[0].State.CombatState == EOpenStanceCombatState::IdleMovement
					&& Sim.Fighters[1].State.CombatState == EOpenStanceCombatState::IdleMovement
					&& Sim.Fighters[0].Machine.GetCooldownLeft() <= 0.0f && Sim.Fighters[1].Machine.GetCooldownLeft() <= 0.0f)
				{
					return;
				}
			}
		}

		void Stage(const TCHAR* Name, bool bPassed, const FString& Detail)
		{
			FOpenStanceGreyboxProof::FStage& Entry = Stages.AddDefaulted_GetRef();
			Entry.Name = Name;
			Entry.bPassed = bPassed;
			Entry.Detail = Detail;
		}

		int32 ChungScore() const { return Sim.Fighters[0].State.Score; }
		const FOpenStanceFighterSim& Chung0() const { return Sim.Fighters[0]; }
	};
}

void FOpenStanceGreyboxProof::UseProofRules(FOpenStanceMatchSim& Sim)
{
	Sim.RoundRules = FOpenStanceRoundTuning();
	Sim.RoundRules.RoundCount = 1;
	Sim.RoundRules.CeremonySeconds = 0.0f;
	Sim.StaminaRules = FOpenStanceStaminaTuning();
	Sim.bEqualTerms = true;
}

TArray<FOpenStanceGreyboxProof::FStage> FOpenStanceGreyboxProof::Run(FOpenStanceMatchSim& Sim, FTrack* OutTrack)
{
	FProofRun Run(Sim);
	if (OutTrack)
	{
		*OutTrack = FTrack();
		Run.Track = OutTrack;
	}
	UseProofRules(Sim);
	Sim.StartMatch(StartDistanceCm);
	Run.Caption(TEXT("Milestone 1 Greybox Proof · Chung on the Skill Stick, Hong Idle"));
	Run.Hold(0.2f);

	const FVector2D Up(0.0, 1.0), Down(0.0, -1.0), Left(-1.0, 0.0), Right(1.0, 0.0);
	auto Scored = [&](const TCHAR* Name, int32 Before, int32 Points, const TCHAR* LegContains, const TCHAR* MoveContains)
	{
		const FOpenStanceFighterSim& F = Run.Chung0();
		const bool bPassed = Run.ChungScore() == Before + Points && F.LastLeg.Contains(LegContains) && F.LastMove.Contains(MoveContains);
		Run.Stage(Name, bPassed, FString::Printf(TEXT("%s with the %s, %s; score %d -> %d"), *F.LastMove, *F.LastLeg, *F.LastResult, Before, Run.ChungScore()));
	};

	// 1. RS Up: the side kick with the lead leg.
	Run.Caption(TEXT("1. Side Kick · RS Up · Lead Leg · 2 Points"));
	int32 Before = Run.ChungScore();
	Run.Flick(Up);
	Run.Settle();
	Scored(TEXT("Side kick (RS Up)"), Before, 2, TEXT("Right (lead)"), TEXT("Side Kick"));

	// 2. RS toward the lead leg: the roundhouse.
	Run.Caption(TEXT("2. Roundhouse Kick · RS Toward the Lead Leg · 2 Points"));
	Before = Run.ChungScore();
	Run.Flick(Right);
	Run.Settle();
	Scored(TEXT("Roundhouse (RS toward the lead leg)"), Before, 2, TEXT("Right (lead)"), TEXT("Roundhouse"));

	// 3. RS Down then Up: the spin side kick, 4 points.
	Run.Caption(TEXT("3. Spin Side Kick · RS Down, Up · 4 Points · Switches Sides"));
	Before = Run.ChungScore();
	Run.Chung.RightStick = Down;
	Run.Hold(0.05f);
	Run.Chung.RightStick = Up;
	Run.Hold(0.05f);
	Run.Chung.RightStick = FVector2D::ZeroVector;
	Run.Hold(0.1f);
	Run.Settle();
	// The spin turns on the lead foot and throws the back leg, without RT too.
	Scored(TEXT("Spin side kick (RS Down, Up)"), Before, 4, TEXT("Left (back)"), TEXT("Spin Side"));

	// 4. A spin side kick lands facing the front, so it switches sides: the other leg leads when the fighter has settled.
	Run.Stage(TEXT("Spin side kick lands in front: sides switched"), Run.Chung0().State.Stance == EOpenStanceStance::LeftLead && !Run.Chung0().Motion.bSwitching,
		FString::Printf(TEXT("the spin side kick left the fighter in %s"), Run.Chung0().State.Stance == EOpenStanceStance::LeftLead ? TEXT("Left Lead") : TEXT("Right Lead")));

	// 5. The same RT roundhouse from the other side: the back leg is now the right one and RS Right throws it.
	Run.Caption(TEXT("4. Back-Leg Roundhouse Kick · RT + RS Toward the Back Leg · 2 Points"));
	Run.Chung.bRT = true;
	Before = Run.ChungScore();
	Run.Flick(Right);
	Run.Chung.bRT = false;
	Run.Settle();
	Scored(TEXT("Back-leg roundhouse after switching (RT + RS toward the back leg)"), Before, 2, TEXT("Right (back)"), TEXT("Roundhouse"));

	// 6. Step back out of range and kick: a clean miss.
	Run.Caption(TEXT("5. Side Kick out of Range · Miss · No Points"));
	Run.Chung.LeftStick = FVector2D(0.0, -1.0);
	Run.Hold(1.0f);
	Run.Chung.LeftStick = FVector2D::ZeroVector;
	Run.Hold(0.2f);
	Before = Run.ChungScore();
	Run.Flick(Up);
	Run.Settle();
	Run.Stage(TEXT("Side kick from too far: a miss"), Run.ChungScore() == Before && Run.Chung0().LastResult == TEXT("MISS"),
		FString::Printf(TEXT("%s, %s; score stays %d"), *Run.Chung0().LastMove, *Run.Chung0().LastResult, Run.ChungScore()));

	// 7. Close in and score a spinning head kick: 6 points.
	Run.Caption(TEXT("6. Spin Side Kick to the Head · RB + RS Down, Up · 6 Points"));
	Run.Chung.LeftStick = FVector2D(0.0, 1.0);
	Run.Hold(0.8f);
	Run.Chung.LeftStick = FVector2D::ZeroVector;
	Run.Hold(0.2f);
	Run.Chung.bRB = true;
	Before = Run.ChungScore();
	Run.Chung.RightStick = Down;
	Run.Hold(0.05f);
	Run.Chung.RightStick = Up;
	Run.Hold(0.05f);
	Run.Chung.RightStick = FVector2D::ZeroVector;
	Run.Hold(0.1f);
	Run.Chung.bRB = false;
	Run.Settle();
	Scored(TEXT("Spin side kick to the head (RB, RS Down, Up)"), Before, 6, TEXT("Left (back)"), TEXT("Spin Side"));

	Run.Caption(TEXT("Final Score · Chung 16, Hong 0"));
	Run.Hold(1.5f);
	const bool bTotals = Run.ChungScore() == ExpectedChungScore && Sim.Fighters[1].State.Score == 0;
	Run.Stage(TEXT("Final score"), bTotals, FString::Printf(TEXT("Chung %d, Hong %d (expected 16 to 0)"), Run.ChungScore(), Sim.Fighters[1].State.Score));
	return Run.Stages;
}

bool FOpenStanceGreyboxProof::AllPassed(const TArray<FStage>& Stages)
{
	for (const FStage& Stage : Stages)
	{
		if (!Stage.bPassed)
		{
			return false;
		}
	}
	return Stages.Num() > 0;
}

FString FOpenStanceGreyboxProof::Format(const TArray<FStage>& Stages, const FOpenStanceMatchSim& Sim)
{
	FString Text = TEXT("Open Stance M1 greybox proof\n");
	for (const FStage& Stage : Stages)
	{
		Text += FString::Printf(TEXT("[%s] %s: %s\n"), Stage.bPassed ? TEXT("PASS") : TEXT("FAIL"), *Stage.Name, *Stage.Detail);
	}
	Text += TEXT("\nMatch log\n");
	for (const FOpenStanceMatchLogEntry& Entry : Sim.Log)
	{
		Text += FString::Printf(TEXT("%7.2f s  %s  %s\n"), Entry.Time, Entry.Side == EOpenStanceSide::Chung ? TEXT("Chung") : TEXT("Hong "), *Entry.Text);
	}
	return Text;
}
