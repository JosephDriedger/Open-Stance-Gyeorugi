#include "Audio/OpenStanceMatchAudio.h"

#include "Combat/OpenStanceCombatDebugSubsystem.h"
#include "Combat/OpenStanceMatchSim.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Menu/OpenStanceUserSettings.h"
#include "Sound/SoundBase.h"

// --- playing ---------------------------------------------------------------------------------------------------------

void FOpenStanceSfx::Play(const UObject* WorldContext, EOpenStanceSfx Cue, float VolumeScale)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World || !World->IsGameWorld() || !World->GetAudioDeviceRaw())
	{
		return;
	}
	float Volume = 1.0f;
	float Pitch = 1.0f;
	USoundBase* Sound = UOpenStanceAudioSettings::Get()->PickSound(Cue, Volume, Pitch);
	if (!Sound)
	{
		return;
	}
	const UOpenStanceUserSettings* Settings = UOpenStanceUserSettings::Get();
	const float Levels = Settings ? (Settings->MasterVolume / 100.0f) * (Settings->EffectsVolume / 100.0f) : 1.0f;
	const float Final = Volume * VolumeScale * Levels;
	if (Final > KINDA_SMALL_NUMBER)
	{
		UGameplayStatics::PlaySound2D(World, Sound, Final, Pitch);
	}
}

void FOpenStanceSfx::PlayUI(EOpenStanceSfx Cue)
{
	if (GEngine && GEngine->GameViewport)
	{
		Play(GEngine->GameViewport->GetWorld(), Cue);
	}
}

// --- what the match asks for -----------------------------------------------------------------------------------------

EOpenStanceSfx FOpenStanceMatchAudioWatcher::ContactSound(const FOpenStanceContact& Contact)
{
	const bool bHead = Contact.Zone == EOpenStanceBodyZone::Head;
	switch (Contact.Type)
	{
	case EOpenStanceContactType::Score:
		if (Contact.Technique == EOpenStanceTechnique::Punch)
		{
			return EOpenStanceSfx::PunchBody;
		}
		if (Contact.bSpinning)
		{
			return bHead ? EOpenStanceSfx::SpinHead : EOpenStanceSfx::SpinBody;
		}
		return bHead ? EOpenStanceSfx::KickHead : EOpenStanceSfx::KickBody;
	case EOpenStanceContactType::WeakImpact:
		return EOpenStanceSfx::LightContact;
	case EOpenStanceContactType::Blocked:
		return bHead ? EOpenStanceSfx::BlockHigh : EOpenStanceSfx::BlockBody;
	case EOpenStanceContactType::Evaded:
		return EOpenStanceSfx::Sway;
	case EOpenStanceContactType::PunchToHead:
	case EOpenStanceContactType::KickBelowBelt:
	default:
		return EOpenStanceSfx::FoulContact;
	}
}

EOpenStanceSfx FOpenStanceMatchAudioWatcher::ScoreSound(int32 Points)
{
	switch (Points)
	{
	case 1:
		return EOpenStanceSfx::Score1;
	case 2:
		return EOpenStanceSfx::Score2;
	case 3:
		return EOpenStanceSfx::Score3;
	case 4:
	case 5:
		return EOpenStanceSfx::Score4;
	default:
		return EOpenStanceSfx::Score6;
	}
}

void FOpenStanceMatchAudioWatcher::Sync(const FOpenStanceMatchSim& Sim)
{
	SeenContacts = Sim.Contacts.Num();
	PrevMatchState = Sim.Match.State;
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const FOpenStanceFighterSim& Fighter = Sim.Fighters[Index];
		FFighterSeen& F = Seen[Index];
		F.Score = Fighter.State.Score;
		F.GamJeom = Fighter.State.GamJeom;
		F.CombatState = Fighter.State.CombatState;
		F.Position = Fighter.Motion.Position;
		F.StepTravel = 0.0f;
		F.bDashing = Fighter.Motion.DashRemaining > 0.0f;
		F.bSwitching = Fighter.Motion.bSwitching;
	}
	PrevClockWhole = FMath::CeilToInt(Sim.Match.ClockSeconds);
	bSynced = true;
}

void FOpenStanceMatchAudioWatcher::Update(const FOpenStanceMatchSim& Sim, TArray<FOpenStanceSfxRequest>& OutSounds)
{
	// A restarted match starts its contacts again: take it in without a sound.
	if (!bSynced || Sim.Contacts.Num() < SeenContacts || Sim.Match.State == EOpenStanceMatchState::NotStarted)
	{
		Sync(Sim);
		return;
	}

	auto Add = [&OutSounds](EOpenStanceSfx Cue, float Delay = 0.0f)
	{
		FOpenStanceSfxRequest Request;
		Request.Cue = Cue;
		Request.DelaySeconds = Delay;
		OutSounds.Add(Request);
	};

	// The round's buzzers: play starting from the ceremony or the break, and the round ending.
	const EOpenStanceMatchState State = Sim.Match.State;
	if (State != PrevMatchState)
	{
		const bool bWasOver = PrevMatchState == EOpenStanceMatchState::RoundBreak || PrevMatchState == EOpenStanceMatchState::Finished;
		if (State == EOpenStanceMatchState::Running
			&& (PrevMatchState == EOpenStanceMatchState::Ready || PrevMatchState == EOpenStanceMatchState::RoundBreak))
		{
			Add(EOpenStanceSfx::RoundStart);
		}
		else if ((State == EOpenStanceMatchState::RoundBreak || State == EOpenStanceMatchState::Finished) && !bWasOver)
		{
			Add(EOpenStanceSfx::RoundEnd);
		}
		PrevMatchState = State;
	}

	// The last 10 seconds of a live round: one quiet pulse as each second starts (10, 9 ... 1), and no other clock sound.
	const int32 ClockWhole = FMath::CeilToInt(Sim.Match.ClockSeconds);
	if (Sim.Match.IsPlayLive() && ClockWhole < PrevClockWhole && ClockWhole >= 1 && ClockWhole <= 10)
	{
		Add(EOpenStanceSfx::ClockPulse);
	}
	PrevClockWhole = ClockWhole;

	// Every new contact: the impact, block, sway or foul.
	for (int32 Index = SeenContacts; Index < Sim.Contacts.Num(); ++Index)
	{
		Add(ContactSound(Sim.Contacts[Index]));
	}
	SeenContacts = Sim.Contacts.Num();

	const bool bLive = Sim.Match.IsPlayLive();
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const FOpenStanceFighterSim& Fighter = Sim.Fighters[Index];
		FFighterSeen& F = Seen[Index];

		// The scoreboard: a gam-jeom given to the other fighter adds this one's point with the gam-jeom's own sound.
		const FFighterSeen& Other = Seen[1 - Index];
		const int32 OtherGamJeom = FMath::Max(0, Sim.Fighters[1 - Index].State.GamJeom - Other.GamJeom);
		const int32 Gained = Fighter.State.Score - F.Score - OtherGamJeom;
		if (Gained > 0)
		{
			Add(ScoreSound(Gained));
		}

		// The swish as a technique reaches its active phase, whether it lands or not.
		const EOpenStanceCombatState Combat = Fighter.State.CombatState;
		if (Combat != F.CombatState)
		{
			if (Combat == EOpenStanceCombatState::AttackActive)
			{
				const FOpenStanceAttackRequest* Attack = Fighter.Machine.GetCurrentAttack();
				const EOpenStanceTechnique Technique = Attack ? Attack->Row.Technique : EOpenStanceTechnique::Roundhouse;
				const bool bSpinning = Attack && (Attack->Row.bSpinning || FOpenStanceMoveData::IsSpinning(Technique));
				Add(Technique == EOpenStanceTechnique::Punch ? EOpenStanceSfx::PunchSwish
					: bSpinning ? EOpenStanceSfx::SpinSwish
					: EOpenStanceSfx::KickSwish);
			}
			else if (Combat == EOpenStanceCombatState::KnockedDown)
			{
				Add(EOpenStanceSfx::KnockdownFall, FallDelaySeconds);
			}
		}

		// Footwork, while play is live and the fighter is on its feet and free to move.
		const FVector2D Moved = Fighter.Motion.Position - F.Position;
		const bool bDashing = Fighter.Motion.DashRemaining > 0.0f;
		const bool bOnFeet = Combat == EOpenStanceCombatState::IdleMovement || Combat == EOpenStanceCombatState::ActiveDefense;
		if (Moved.Size() > 60.0f)
		{
			F.StepTravel = 0.0f;   // placed on a mark, not walked there
		}
		else if (bLive && bOnFeet)
		{
			if (bDashing && !F.bDashing)
			{
				Add(EOpenStanceSfx::Dash);
				F.StepTravel = 0.0f;
			}
			else if (Fighter.Motion.bSwitching && !F.bSwitching)
			{
				Add(EOpenStanceSfx::Switch);
				F.StepTravel = 0.0f;
			}
			else if (!bDashing)
			{
				F.StepTravel += static_cast<float>(Moved.Size());
				if (F.StepTravel >= StepCm)
				{
					Add(EOpenStanceSfx::Step);
					F.StepTravel = FMath::Fmod(F.StepTravel, StepCm);
				}
			}
		}

		F.Score = Fighter.State.Score;
		F.CombatState = Combat;
		F.Position = Fighter.Motion.Position;
		F.bDashing = bDashing;
		F.bSwitching = Fighter.Motion.bSwitching;
	}

	// Gam-jeom counts after both fighters' scores are read, since each reads the other's.
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const int32 GamJeom = Sim.Fighters[Index].State.GamJeom;
		if (GamJeom > Seen[Index].GamJeom)
		{
			Add(EOpenStanceSfx::GamJeom);
		}
		Seen[Index].GamJeom = GamJeom;
	}
}

// --- the world subsystem ---------------------------------------------------------------------------------------------

bool UOpenStanceMatchAudioSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld();
}

void UOpenStanceMatchAudioSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.GetAudioDeviceRaw())
	{
		UOpenStanceAudioSettings::Get()->PreloadAll();
	}
}

void UOpenStanceMatchAudioSubsystem::Tick(float DeltaTime)
{
	UWorld* World = GetWorld();
	UOpenStanceCombatDebugSubsystem* Combat = World ? World->GetSubsystem<UOpenStanceCombatDebugSubsystem>() : nullptr;
	if (!Combat || !Combat->IsGreyboxActive())
	{
		bWatching = false;
		Pending.Reset();
		return;
	}
	if (!bWatching)
	{
		Watcher.Reset();
		bWatching = true;
	}

	const double Now = World->GetTimeSeconds();
	TArray<FOpenStanceSfxRequest> Sounds;
	Watcher.Update(Combat->GetSim(), Sounds);
	for (const FOpenStanceSfxRequest& Sound : Sounds)
	{
		if (Sound.DelaySeconds <= 0.0f)
		{
			FOpenStanceSfx::Play(this, Sound.Cue);
		}
		else
		{
			Pending.Add({ Sound.Cue, Now + Sound.DelaySeconds });
		}
	}
	for (int32 Index = Pending.Num() - 1; Index >= 0; --Index)
	{
		if (Pending[Index].PlayAt <= Now)
		{
			FOpenStanceSfx::Play(this, Pending[Index].Cue);
			Pending.RemoveAt(Index);
		}
	}
}

TStatId UOpenStanceMatchAudioSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UOpenStanceMatchAudioSubsystem, STATGROUP_Tickables);
}
