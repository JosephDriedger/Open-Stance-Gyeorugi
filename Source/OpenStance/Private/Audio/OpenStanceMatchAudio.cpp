#include "Audio/OpenStanceMatchAudio.h"

#include "Combat/OpenStanceCombatDebugSubsystem.h"
#include "Combat/OpenStanceMatchSim.h"
#include "Components/AudioComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Menu/OpenStanceMenuSubsystem.h"
#include "Sound/ReverbEffect.h"
#include "Sound/SoundBase.h"

namespace
{
	/** The tag the venue's reverb is activated under, so it can be taken off again when the venue's world ends. */
	const FName VenueReverbTag(TEXT("OpenStanceVenue"));

	/** Seconds the tired breathing takes to fade in, and out once the fighter has its breath back. */
	constexpr float BreathFadeInSeconds = 1.2f;
	constexpr float BreathFadeOutSeconds = 2.0f;

	/** Plays a picked sound in a group, unless the player has turned that group (or Master) off. */
	UAudioComponent* PlayPicked(const UObject* WorldContext, USoundBase* Sound, EOpenStanceVolumeGroup Group, float Volume, float Pitch,
		bool bAutoDestroy = true)
	{
		if (!Sound || Volume * FOpenStanceAudioMix::GetVolume(Group) <= KINDA_SMALL_NUMBER)
		{
			return nullptr;
		}
		return FOpenStanceAudioMix::Play2D(WorldContext, Sound, Group, Volume, Pitch, false, bAutoDestroy);
	}
}

// --- playing ---------------------------------------------------------------------------------------------------------

void FOpenStanceSfx::Play(const UObject* WorldContext, EOpenStanceSfx Cue, float VolumeScale, EOpenStanceVolumeGroup Group)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World || !World->IsGameWorld() || !World->GetAudioDeviceRaw())
	{
		return;
	}
	float Volume = 1.0f;
	float Pitch = 1.0f;
	USoundBase* Sound = UOpenStanceAudioSettings::Get()->PickSound(Cue, Volume, Pitch);
	PlayPicked(World, Sound, Group, Volume * VolumeScale, Pitch);
}

void FOpenStanceSfx::PlayUI(EOpenStanceSfx Cue)
{
	if (GEngine && GEngine->GameViewport)
	{
		Play(GEngine->GameViewport->GetWorld(), Cue, 1.0f, EOpenStanceVolumeGroup::Menu);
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

EOpenStanceVoiceCue FOpenStanceMatchAudioWatcher::KihapFor(int32 Points)
{
	return Points >= 3 ? EOpenStanceVoiceCue::KihapLong : EOpenStanceVoiceCue::KihapShort;
}

EOpenStanceVoiceCue FOpenStanceMatchAudioWatcher::HitVoice(const FOpenStanceContact& Contact)
{
	const bool bHeavy = Contact.Reaction == EOpenStanceReactionSeverity::Heavy || Contact.Reaction == EOpenStanceReactionSeverity::Knockdown
		|| Contact.Zone == EOpenStanceBodyZone::Head || Contact.bSpinning;
	return bHeavy ? EOpenStanceVoiceCue::HitHeavy : EOpenStanceVoiceCue::HitLight;
}

EOpenStanceCrowdCue FOpenStanceMatchAudioWatcher::CheerFor(int32 Points)
{
	return Points >= 5 ? EOpenStanceCrowdCue::CheerBig : Points >= 3 ? EOpenStanceCrowdCue::CheerMedium : EOpenStanceCrowdCue::CheerSmall;
}

bool FOpenStanceMatchAudioWatcher::IsBreathingHard(const FOpenStanceMatchSim& Sim, int32 Fighter)
{
	const EOpenStanceMatchState State = Sim.Match.State;
	return (Fighter == 0 || Fighter == 1) && (State == EOpenStanceMatchState::Running || State == EOpenStanceMatchState::Stopped)
		&& Sim.Fighters[Fighter].State.IsLowStamina();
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
	FOpenStanceMatchSounds Sounds;
	Update(Sim, Sounds);
	OutSounds.Append(Sounds.Effects);
}

void FOpenStanceMatchAudioWatcher::Update(const FOpenStanceMatchSim& Sim, FOpenStanceMatchSounds& Out)
{
	// A restarted match starts its contacts again: take it in without a sound.
	if (!bSynced || Sim.Contacts.Num() < SeenContacts || Sim.Match.State == EOpenStanceMatchState::NotStarted)
	{
		Sync(Sim);
		return;
	}

	auto Add = [&Out](EOpenStanceSfx Cue, float Delay = 0.0f)
	{
		FOpenStanceSfxRequest Request;
		Request.Cue = Cue;
		Request.DelaySeconds = Delay;
		Out.Effects.Add(Request);
	};
	auto Voice = [&Out](int32 Fighter, EOpenStanceVoiceCue Cue, float Delay = 0.0f)
	{
		FOpenStanceVoiceRequest Request;
		Request.Fighter = Fighter;
		Request.Cue = Cue;
		Request.DelaySeconds = Delay;
		Out.Voices.Add(Request);
	};
	auto Crowd = [&Out](EOpenStanceCrowdCue Cue, float Delay = 0.0f)
	{
		FOpenStanceCrowdRequest Request;
		Request.Cue = Cue;
		Request.DelaySeconds = Delay;
		Out.Crowd.Add(Request);
	};

	// The round's buzzers: play starting from the ceremony or the break, and the round ending. The crowd applauds the
	// bow as the first round starts, and the winner as the match ends.
	const EOpenStanceMatchState State = Sim.Match.State;
	if (State != PrevMatchState)
	{
		const bool bWasOver = PrevMatchState == EOpenStanceMatchState::RoundBreak || PrevMatchState == EOpenStanceMatchState::Finished;
		if (State == EOpenStanceMatchState::Running
			&& (PrevMatchState == EOpenStanceMatchState::Ready || PrevMatchState == EOpenStanceMatchState::RoundBreak))
		{
			Add(EOpenStanceSfx::RoundStart);
			if (PrevMatchState == EOpenStanceMatchState::Ready && Sim.Match.Round == 1)
			{
				Crowd(EOpenStanceCrowdCue::Applause);
			}
		}
		else if ((State == EOpenStanceMatchState::RoundBreak || State == EOpenStanceMatchState::Finished) && !bWasOver)
		{
			Add(EOpenStanceSfx::RoundEnd);
		}
		if (State == EOpenStanceMatchState::Finished && PrevMatchState != EOpenStanceMatchState::Finished)
		{
			Crowd(EOpenStanceCrowdCue::Applause, 0.6f);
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

	// Every new contact: the impact, block, sway or foul, and the defender's grunt when it scores.
	for (int32 Index = SeenContacts; Index < Sim.Contacts.Num(); ++Index)
	{
		const FOpenStanceContact& Contact = Sim.Contacts[Index];
		Add(ContactSound(Contact));
		if (Contact.Type == EOpenStanceContactType::Score)
		{
			Voice(static_cast<int32>(Contact.Defender), HitVoice(Contact), 0.03f);
		}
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
			Voice(Index, KihapFor(Gained));
			Crowd(CheerFor(Gained), CheerDelaySeconds);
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
				Voice(Index, Technique == EOpenStanceTechnique::Punch ? EOpenStanceVoiceCue::PunchExhale : EOpenStanceVoiceCue::KickExhale);
			}
			else if (Combat == EOpenStanceCombatState::KnockedDown)
			{
				Add(EOpenStanceSfx::KnockdownFall, FallDelaySeconds);
				Voice(Index, EOpenStanceVoiceCue::FallEffort, FallDelaySeconds + 0.1f);
				Crowd(EOpenStanceCrowdCue::Gasp, 0.1f);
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
			Crowd(EOpenStanceCrowdCue::Groan, 0.35f);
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
	if (!InWorld.GetAudioDeviceRaw())
	{
		return;
	}
	UOpenStanceAudioSettings* Settings = UOpenStanceAudioSettings::Get();
	Settings->PreloadAll();

	// The venue: its crowd bed or room tone, looping on the Crowd slider, and its room's reverb (GDD 1.10).
	const FName Level(*UWorld::RemovePIEPrefix(InWorld.GetMapName()));
	const FOpenStanceVenueSound* Venue = Settings->FindVenue(Level);
	if (!Venue)
	{
		return;
	}
	CrowdSize = Venue->Crowd;
	float Volume = 1.0f;
	if (USoundBase* Sound = Settings->PickVenueBed(Level, Volume))
	{
		Bed = FOpenStanceAudioMix::Play2D(this, Sound, EOpenStanceVolumeGroup::Crowd, Volume, 1.0f, false, false);
		if (Bed)
		{
			Bed->FadeIn(2.0f);   // fades up to the component's own volume (a fade level is a multiplier on it)
		}
	}

	// The reverb: a longer, later tail for a bigger room. Every group but music and the menus sends to it
	// (FOpenStanceAudioMix::GetReverbSend).
	Reverb = NewObject<UReverbEffect>(this);
	Reverb->DecayTime = Venue->ReverbDecaySeconds;
	Reverb->Density = 1.0f;
	Reverb->Diffusion = 1.0f;
	Reverb->ReflectionsDelay = FMath::Clamp(0.004f + 0.012f * Venue->ReverbDecaySeconds, 0.0f, 0.3f);
	Reverb->LateDelay = FMath::Clamp(0.008f + 0.01f * Venue->ReverbDecaySeconds, 0.0f, 0.1f);
	Reverb->DecayHFRatio = 0.75f;
	UGameplayStatics::ActivateReverbEffect(&InWorld, Reverb, VenueReverbTag, 1.0f, Venue->ReverbWet, 0.5f);
	bReverbOn = true;
	UE_LOG(LogTemp, Log, TEXT("OpenStance: venue sound for %s: %s crowd, bed %s, reverb %.1f s at %.2f"), *Level.ToString(),
		*UOpenStanceAudioSettings::GetCrowdSizeName(CrowdSize), Bed ? *GetNameSafe(Bed->Sound) : TEXT("none"), Venue->ReverbDecaySeconds,
		Venue->ReverbWet);
}

void UOpenStanceMatchAudioSubsystem::Deinitialize()
{
	StopVenue();
	Super::Deinitialize();
}

void UOpenStanceMatchAudioSubsystem::StopVenue()
{
	if (bReverbOn)
	{
		// The audio device outlives the world: without this the menu would keep the arena's reverb.
		UGameplayStatics::DeactivateReverbEffect(GetWorld(), VenueReverbTag);
		bReverbOn = false;
	}
	if (Bed)
	{
		Bed->Stop();
		Bed = nullptr;
	}
	for (TObjectPtr<UAudioComponent>& Breath : Breathing)
	{
		if (Breath)
		{
			Breath->Stop();
			Breath = nullptr;
		}
	}
}

void UOpenStanceMatchAudioSubsystem::PickVoices()
{
	TConstArrayView<FOpenStanceVoiceSet> Sets = UOpenStanceAudioSettings::Get()->VoiceSets;
	EOpenStanceSex Sex[2] = { EOpenStanceSex::Male, EOpenStanceSex::Male };
	FString Name[2] = { TEXT("Chung"), TEXT("Hong") };
	const UWorld* World = GetWorld();
	ULocalPlayer* LocalPlayer = World ? World->GetFirstLocalPlayerFromController() : nullptr;
	if (const UOpenStanceMenuSubsystem* Menu = LocalPlayer ? LocalPlayer->GetSubsystem<UOpenStanceMenuSubsystem>() : nullptr)
	{
		for (int32 Index = 0; Index < 2; ++Index)
		{
			const FOpenStanceFighterProfile Fighter = Menu->GetSideFighter(Index == 0 ? EOpenStanceSide::Chung : EOpenStanceSide::Hong);
			Sex[Index] = Fighter.Sex;
			Name[Index] = Fighter.Name.IsEmpty() ? Name[Index] : Fighter.Name;
		}
	}
	VoiceSet[0] = UOpenStanceAudioSettings::PickVoiceSet(Sets, Sex[0], Name[0]);
	VoiceSet[1] = UOpenStanceAudioSettings::PickVoiceSet(Sets, Sex[1], Name[1], VoiceSet[0]);
}

void UOpenStanceMatchAudioSubsystem::PlayVoice(int32 Fighter, EOpenStanceVoiceCue Cue)
{
	float Volume = 1.0f;
	float Pitch = 1.0f;
	USoundBase* Sound = UOpenStanceAudioSettings::Get()->PickVoice(GetVoiceSet(Fighter), Cue, Volume, Pitch);
	PlayPicked(this, Sound, EOpenStanceVolumeGroup::FighterVoice, Volume, Pitch);
}

void UOpenStanceMatchAudioSubsystem::PlayCrowd(EOpenStanceCrowdCue Cue)
{
	if (CrowdSize == EOpenStanceCrowdSize::None)
	{
		return;   // the training dojang: nobody watching
	}
	float Volume = 1.0f;
	float Pitch = 1.0f;
	USoundBase* Sound = UOpenStanceAudioSettings::Get()->PickCrowd(CrowdSize, Cue, Volume, Pitch);
	PlayPicked(this, Sound, EOpenStanceVolumeGroup::Crowd, Volume, Pitch);
}

void UOpenStanceMatchAudioSubsystem::UpdateBreathing(const FOpenStanceMatchSim& Sim)
{
	for (int32 Index = 0; Index < 2; ++Index)
	{
		TObjectPtr<UAudioComponent>& Breath = Breathing[Index];
		const bool bHard = FOpenStanceMatchAudioWatcher::IsBreathingHard(Sim, Index);
		if (bHard && !Breath)
		{
			float Volume = 1.0f;
			float Pitch = 1.0f;
			USoundBase* Sound = UOpenStanceAudioSettings::Get()->PickVoice(GetVoiceSet(Index), EOpenStanceVoiceCue::BreathTired, Volume, Pitch);
			Breath = PlayPicked(this, Sound, EOpenStanceVolumeGroup::FighterVoice, Volume, Pitch, false);
			if (Breath)
			{
				Breath->FadeIn(BreathFadeInSeconds);
			}
		}
		else if (!bHard && Breath)
		{
			Breath->FadeOut(BreathFadeOutSeconds, 0.0f);   // stops itself at the end of the fade
			Breath = nullptr;
		}
	}
}

void UOpenStanceMatchAudioSubsystem::Tick(float DeltaTime)
{
	FOpenStanceAudioMix::Update();
	UWorld* World = GetWorld();
	UOpenStanceCombatDebugSubsystem* Combat = World ? World->GetSubsystem<UOpenStanceCombatDebugSubsystem>() : nullptr;
	if (!Combat || !Combat->IsGreyboxActive())
	{
		bWatching = false;
		Pending.Reset();
		for (TObjectPtr<UAudioComponent>& Breath : Breathing)
		{
			if (Breath)
			{
				Breath->FadeOut(BreathFadeOutSeconds, 0.0f);
				Breath = nullptr;
			}
		}
		return;
	}
	if (!bWatching)
	{
		Watcher.Reset();
		PickVoices();
		bWatching = true;
	}

	const double Now = World->GetTimeSeconds();
	FOpenStanceMatchSounds Sounds;
	Watcher.Update(Combat->GetSim(), Sounds);
	for (const FOpenStanceSfxRequest& Sound : Sounds.Effects)
	{
		if (Sound.DelaySeconds <= 0.0f)
		{
			FOpenStanceSfx::Play(this, Sound.Cue);
		}
		else
		{
			FPending& Later = Pending.AddDefaulted_GetRef();
			Later.Kind = FPending::EKind::Effect;
			Later.Effect = Sound;
			Later.PlayAt = Now + Sound.DelaySeconds;
		}
	}
	for (const FOpenStanceVoiceRequest& Sound : Sounds.Voices)
	{
		if (Sound.DelaySeconds <= 0.0f)
		{
			PlayVoice(Sound.Fighter, Sound.Cue);
		}
		else
		{
			FPending& Later = Pending.AddDefaulted_GetRef();
			Later.Kind = FPending::EKind::Voice;
			Later.Voice = Sound;
			Later.PlayAt = Now + Sound.DelaySeconds;
		}
	}
	for (const FOpenStanceCrowdRequest& Sound : Sounds.Crowd)
	{
		if (Sound.DelaySeconds <= 0.0f)
		{
			PlayCrowd(Sound.Cue);
		}
		else
		{
			FPending& Later = Pending.AddDefaulted_GetRef();
			Later.Kind = FPending::EKind::Crowd;
			Later.Crowd = Sound;
			Later.PlayAt = Now + Sound.DelaySeconds;
		}
	}
	for (int32 Index = Pending.Num() - 1; Index >= 0; --Index)
	{
		const FPending Due = Pending[Index];
		if (Due.PlayAt > Now)
		{
			continue;
		}
		Pending.RemoveAt(Index);
		switch (Due.Kind)
		{
		case FPending::EKind::Voice:
			PlayVoice(Due.Voice.Fighter, Due.Voice.Cue);
			break;
		case FPending::EKind::Crowd:
			PlayCrowd(Due.Crowd.Cue);
			break;
		default:
			FOpenStanceSfx::Play(this, Due.Effect.Cue);
			break;
		}
	}
	UpdateBreathing(Combat->GetSim());
}

TStatId UOpenStanceMatchAudioSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UOpenStanceMatchAudioSubsystem, STATGROUP_Tickables);
}
