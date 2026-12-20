#include "Audio/OpenStanceAudioMix.h"

#include "AudioDeviceManager.h"
#include "Components/AudioComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Menu/OpenStanceUserSettings.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"
#include "UObject/Package.h"

namespace
{
	/** The groups' sound classes: rooted, so they last the whole run, and kept as raw pointers so nothing frees them late. */
	USoundClass* GroupClasses[static_cast<int32>(EOpenStanceVolumeGroup::Count)] = {};

	float SliderPercent(const UOpenStanceUserSettings& Settings, EOpenStanceVolumeGroup Group)
	{
		switch (Group)
		{
		case EOpenStanceVolumeGroup::Effects:
		case EOpenStanceVolumeGroup::Menu:
			return Settings.EffectsVolume;
		case EOpenStanceVolumeGroup::RefereeVoice:
			return Settings.RefereeVoiceVolume;
		case EOpenStanceVolumeGroup::FighterVoice:
			return Settings.FighterVoiceVolume;
		case EOpenStanceVolumeGroup::Crowd:
			return Settings.CrowdVolume;
		case EOpenStanceVolumeGroup::Music:
		default:
			return Settings.MusicVolume;
		}
	}
}

float FOpenStanceAudioMix::GetVolume(EOpenStanceVolumeGroup Group)
{
	const UOpenStanceUserSettings* Settings = UOpenStanceUserSettings::Get();
	if (!Settings)
	{
		return 1.0f;
	}
	return FMath::Clamp(Settings->MasterVolume / 100.0f, 0.0f, 1.0f) * FMath::Clamp(SliderPercent(*Settings, Group) / 100.0f, 0.0f, 1.0f);
}

float FOpenStanceAudioMix::GetReverbSend(EOpenStanceVolumeGroup Group)
{
	switch (Group)
	{
	case EOpenStanceVolumeGroup::Music:
	case EOpenStanceVolumeGroup::Menu:
		return 0.0f;    // music and the menus are not in the room
	case EOpenStanceVolumeGroup::Crowd:
		return 0.15f;   // the crowd beds carry their own room; a little more joins them to the fighters' space
	default:
		return 0.35f;   // impacts, footwork and voices ring in the venue
	}
}

USoundClass* FOpenStanceAudioMix::GetSoundClass(EOpenStanceVolumeGroup Group)
{
	const int32 Index = static_cast<int32>(Group);
	if (Index < 0 || Index >= static_cast<int32>(EOpenStanceVolumeGroup::Count))
	{
		return nullptr;
	}
	USoundClass*& Class = GroupClasses[Index];
	if (!Class)
	{
		const FString Name = FString::Printf(TEXT("SC_OpenStance_%s"), *StaticEnum<EOpenStanceVolumeGroup>()->GetNameStringByValue(Index));
		Class = NewObject<USoundClass>(GetTransientPackage(), FName(*Name), RF_Transient);
		Class->AddToRoot();
		Class->Properties.Volume = GetVolume(Group);
		Class->Properties.Default2DReverbSendAmount = GetReverbSend(Group);
		// A class loaded from disk registers itself in PostLoad; one made here has to be registered by hand.
		if (FAudioDeviceManager* Devices = GEngine ? GEngine->GetAudioDeviceManager() : nullptr)
		{
			Devices->RegisterSoundClass(Class);
		}
	}
	return Class;
}

void FOpenStanceAudioMix::Update()
{
	for (int32 Index = 0; Index < static_cast<int32>(EOpenStanceVolumeGroup::Count); ++Index)
	{
		if (USoundClass* Class = GroupClasses[Index])
		{
			Class->Properties.Volume = GetVolume(static_cast<EOpenStanceVolumeGroup>(Index));
		}
	}
}

UAudioComponent* FOpenStanceAudioMix::Play2D(const UObject* WorldContext, USoundBase* Sound, EOpenStanceVolumeGroup Group, float Volume,
	float Pitch, bool bPersist, bool bAutoDestroy)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!Sound || !World || !World->IsGameWorld() || !World->GetAudioDeviceRaw())
	{
		return nullptr;
	}
	UAudioComponent* Component = UGameplayStatics::CreateSound2D(World, Sound, Volume, Pitch, 0.0f, nullptr, bPersist, bAutoDestroy);
	if (!Component)
	{
		return nullptr;
	}
	Component->SoundClassOverride = GetSoundClass(Group);
	// As PlaySound2D does: the pause menu's own sounds play while the game is paused, and the music, the crowd and the
	// referee carry on under it (the match itself is paused, so it asks for nothing new).
	Component->bIsUISound = true;
	Component->Play();
	return Component;
}
