#include "Audio/OpenStanceMusic.h"

#include "Audio/OpenStanceAudioMix.h"
#include "Combat/OpenStanceCombatDebugSubsystem.h"
#include "Combat/OpenStanceMatchSim.h"
#include "Components/AudioComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Menu/OpenStanceMenuSubsystem.h"
#include "Sound/SoundBase.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	/** The menu level (UOpenStanceCombatDebugSubsystem's MenuMapName). */
	const TCHAR* MenuMapName = TEXT("L_MainMenu");

	/** The break music gives way quickly when play starts again: shi-jak is heard, and the round has no music. */
	constexpr float ShijakFadeSeconds = 0.6f;
}

EOpenStanceMusicCue UOpenStanceMusicSubsystem::ChooseMusic(const FOpenStanceMusicContext& Context, EOpenStanceMusicCue Playing)
{
	if (Context.bLoading)
	{
		return Playing != EOpenStanceMusicCue::None ? Playing : EOpenStanceMusicCue::Loading;
	}
	if (Context.bMenuLevel)
	{
		return EOpenStanceMusicCue::Menu;
	}
	if (Context.bMatch)
	{
		switch (Context.MatchState)
		{
		case EOpenStanceMatchState::RoundBreak:
			return EOpenStanceMusicCue::Break;
		case EOpenStanceMatchState::Finished:
			return EOpenStanceMusicCue::Results;
		default:
			return EOpenStanceMusicCue::None;   // the bow, the rounds and every stop in them: no music (GDD 1.10)
		}
	}
	return Context.bMenuShown ? EOpenStanceMusicCue::Menu : EOpenStanceMusicCue::None;
}

FOpenStanceMusicContext UOpenStanceMusicSubsystem::ReadContext(UWorld* World, bool bLoading)
{
	FOpenStanceMusicContext Context;
	Context.bLoading = bLoading;
	if (!World || !World->IsGameWorld())
	{
		return Context;
	}
	Context.bMenuLevel = UWorld::RemovePIEPrefix(World->GetMapName()) == MenuMapName;
	if (UOpenStanceCombatDebugSubsystem* Combat = World->GetSubsystem<UOpenStanceCombatDebugSubsystem>(); Combat && Combat->IsGreyboxActive())
	{
		Context.bMatch = true;
		Context.MatchState = Combat->GetSim().Match.State;
	}
	ULocalPlayer* LocalPlayer = World->GetFirstLocalPlayerFromController();
	if (const UOpenStanceMenuSubsystem* Menu = LocalPlayer ? LocalPlayer->GetSubsystem<UOpenStanceMenuSubsystem>() : nullptr)
	{
		Context.bMenuShown = Menu->GetCurrentScreen() != EOpenStanceMenuScreen::None;
	}
	return Context;
}

void UOpenStanceMusicSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	PreLoadHandle = FCoreUObjectDelegates::PreLoadMap.AddUObject(this, &UOpenStanceMusicSubsystem::HandlePreLoadMap);
	PostLoadHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UOpenStanceMusicSubsystem::HandlePostLoadMap);
	bReady = true;
}

void UOpenStanceMusicSubsystem::Deinitialize()
{
	bReady = false;
	FCoreUObjectDelegates::PreLoadMap.Remove(PreLoadHandle);
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadHandle);
	if (Track)
	{
		Track->Stop();
		Track = nullptr;
	}
	Playing = EOpenStanceMusicCue::None;
	Super::Deinitialize();
}

void UOpenStanceMusicSubsystem::HandlePreLoadMap(const FString& MapName)
{
	bLoading = true;
}

void UOpenStanceMusicSubsystem::HandlePostLoadMap(UWorld* World)
{
	bLoading = false;
}

void UOpenStanceMusicSubsystem::Switch(EOpenStanceMusicCue Cue)
{
	UOpenStanceAudioSettings* Settings = UOpenStanceAudioSettings::Get();
	const float Fade = Settings->MusicFadeSeconds;
	if (Track)
	{
		const bool bShijak = Playing == EOpenStanceMusicCue::Break && Cue == EOpenStanceMusicCue::None;
		Track->FadeOut(bShijak ? ShijakFadeSeconds : Fade, 0.0f);   // stops itself when the fade ends
		Track = nullptr;
	}
	Playing = Cue;
	float Volume = 1.0f;
	USoundBase* Sound = Settings->PickMusic(Cue, Volume);
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (!Sound || !World)
	{
		return;
	}
	Track = FOpenStanceAudioMix::Play2D(World, Sound, EOpenStanceVolumeGroup::Music, Volume, 1.0f, true, false);
	if (Track)
	{
		Track->FadeIn(Fade);   // up to the volume Play2D set: a fade level multiplies it
	}
}

void UOpenStanceMusicSubsystem::Tick(float DeltaTime)
{
	FOpenStanceAudioMix::Update();
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (!World || !World->GetAudioDeviceRaw())
	{
		return;
	}
	const EOpenStanceMusicCue Want = ChooseMusic(ReadContext(World, bLoading), Playing);
	if (Want != Playing)
	{
		UE_LOG(LogTemp, Log, TEXT("OpenStance music: %s -> %s"), *UOpenStanceAudioSettings::GetMusicCueName(Playing),
			*UOpenStanceAudioSettings::GetMusicCueName(Want));
		Switch(Want);
	}
}

TStatId UOpenStanceMusicSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UOpenStanceMusicSubsystem, STATGROUP_Tickables);
}
