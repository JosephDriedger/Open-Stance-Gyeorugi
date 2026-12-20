#include "Audio/OpenStanceAudioSettings.h"

#include "Misc/Crc.h"
#include "Sound/SoundBase.h"

namespace
{
	/** Where the generated placeholders are imported (Tools/Unreal/import_placeholder_sfx.py). */
	const TCHAR* PlaceholderFolder = TEXT("/Game/Audio/Placeholder");

	/** How many variants Tools/Audio/generate_placeholder_sfx.py writes for an effect; keep the two in step. */
	int32 PlaceholderVariants(EOpenStanceSfx Cue)
	{
		switch (Cue)
		{
		case EOpenStanceSfx::Step:
			return 10;
		case EOpenStanceSfx::KnockdownFall:
			return 3;
		case EOpenStanceSfx::KickBody:
		case EOpenStanceSfx::PunchBody:
		case EOpenStanceSfx::KickHead:
		case EOpenStanceSfx::SpinBody:
		case EOpenStanceSfx::SpinHead:
		case EOpenStanceSfx::LightContact:
		case EOpenStanceSfx::FoulContact:
		case EOpenStanceSfx::KickSwish:
		case EOpenStanceSfx::SpinSwish:
		case EOpenStanceSfx::PunchSwish:
		case EOpenStanceSfx::Dash:
		case EOpenStanceSfx::Switch:
		case EOpenStanceSfx::BlockBody:
		case EOpenStanceSfx::BlockHigh:
		case EOpenStanceSfx::Sway:
			return 5;
		default:
			return 1;   // the scoreboard and menu sounds: one each
		}
	}

	/** How many variants Tools/Audio/generate_placeholder_venue_audio.py writes per voice set; keep the two in step. */
	int32 PlaceholderVoiceVariants(EOpenStanceVoiceCue Cue)
	{
		switch (Cue)
		{
		case EOpenStanceVoiceCue::KihapShort:
		case EOpenStanceVoiceCue::KickExhale:
		case EOpenStanceVoiceCue::PunchExhale:
		case EOpenStanceVoiceCue::HitLight:
			return 3;
		case EOpenStanceVoiceCue::BreathTired:
			return 1;   // a loop
		default:
			return 2;
		}
	}

	/** Every crowd reaction has two placeholder variants per crowd size. */
	constexpr int32 PlaceholderCrowdVariants = 2;

	/** The impacts, swishes and footwork vary a little in pitch so repeats are not identical; the electronic sounds do not. */
	float PlaceholderPitchJitter(EOpenStanceSfx Cue)
	{
		return Cue < EOpenStanceSfx::Score1 ? 0.05f : 0.0f;
	}

	FOpenStanceSfxCue MakeCue(const FString& Stem, int32 Count, float Volume, float PitchJitter)
	{
		FOpenStanceSfxCue Out;
		for (int32 Variant = 1; Variant <= Count; ++Variant)
		{
			const FString Asset = FString::Printf(TEXT("SW_%s_%02d"), *Stem, Variant);
			Out.Variants.Add(TSoftObjectPtr<USoundBase>(FSoftObjectPath(FString::Printf(TEXT("%s/%s.%s"), PlaceholderFolder, *Asset, *Asset))));
		}
		Out.Volume = Volume;
		Out.PitchJitter = PitchJitter;
		return Out;
	}

	template <typename EnumType>
	FString EnumName(EnumType Value)
	{
		return StaticEnum<EnumType>()->GetNameStringByValue(static_cast<int64>(Value));
	}

	/** The placeholder fighter voices: two men's and two women's (GDD 1.10). */
	struct FPlaceholderVoice
	{
		const TCHAR* Name;
		EOpenStanceSex Sex;
	};
	const FPlaceholderVoice PlaceholderVoices[] = {
		{ TEXT("MaleA"), EOpenStanceSex::Male },
		{ TEXT("MaleB"), EOpenStanceSex::Male },
		{ TEXT("FemaleA"), EOpenStanceSex::Female },
		{ TEXT("FemaleB"), EOpenStanceSex::Female },
	};

	/** Each venue's crowd and room: both grow with the venue, from the club's few club mates to a full arena (GDD 1.10, 6.2). */
	struct FPlaceholderVenue
	{
		const TCHAR* Level;
		EOpenStanceCrowdSize Crowd;
		float BedVolume;
		float DecaySeconds;
		float Wet;
	};
	const FPlaceholderVenue PlaceholderVenues[] = {
		{ TEXT("L_TrainingDojang"), EOpenStanceCrowdSize::None, 0.5f, 0.7f, 0.15f },     // CRD-02 room tone, no crowd
		{ TEXT("L_ClubDojang"), EOpenStanceCrowdSize::Small, 0.55f, 0.9f, 0.2f },        // CRD-03 Career tier 1
		{ TEXT("L_SchoolGym"), EOpenStanceCrowdSize::Medium, 0.7f, 1.8f, 0.35f },        // CRD-04 tier 2: gym echo
		{ TEXT("L_ProvincialHall"), EOpenStanceCrowdSize::Medium, 0.8f, 2.0f, 0.35f },   // CRD-05 tier 3: several mats
		{ TEXT("L_CompetitionArena"), EOpenStanceCrowdSize::Medium, 0.65f, 1.6f, 0.3f }, // CRD-01 the default venue
		{ TEXT("L_NationalArena"), EOpenStanceCrowdSize::Large, 0.9f, 2.4f, 0.4f },      // CRD-06 tier 4
		{ TEXT("L_ContinentalArena"), EOpenStanceCrowdSize::Large, 1.0f, 2.8f, 0.45f },  // CRD-07 tier 5
		{ TEXT("L_WorldFinalStage"), EOpenStanceCrowdSize::Large, 1.0f, 3.2f, 0.5f },    // CRD-08 tier 6
	};

	/** Quieter under a kick than a kihap (FVO-03); the breathing loop sits under the match. */
	float VoiceVolume(EOpenStanceVoiceCue Cue)
	{
		switch (Cue)
		{
		case EOpenStanceVoiceCue::KickExhale:
		case EOpenStanceVoiceCue::PunchExhale:
			return 0.55f;
		case EOpenStanceVoiceCue::BreathTired:
			return 0.7f;
		default:
			return 1.0f;
		}
	}
}

UOpenStanceAudioSettings::UOpenStanceAudioSettings()
{
	CategoryName = TEXT("Game");
	for (int32 Index = 0; Index < static_cast<int32>(EOpenStanceSfx::Count); ++Index)
	{
		const EOpenStanceSfx Cue = static_cast<EOpenStanceSfx>(Index);
		Cues.Add(Cue, MakePlaceholderCue(Cue));
	}
	for (const FPlaceholderVoice& Voice : PlaceholderVoices)
	{
		FOpenStanceVoiceSet& Set = VoiceSets.AddDefaulted_GetRef();
		Set.Name = Voice.Name;
		Set.Sex = Voice.Sex;
		for (int32 Index = 0; Index < static_cast<int32>(EOpenStanceVoiceCue::Count); ++Index)
		{
			const EOpenStanceVoiceCue Cue = static_cast<EOpenStanceVoiceCue>(Index);
			Set.Cues.Add(Cue, MakePlaceholderVoiceCue(Set.Name, Cue));
		}
	}
	for (const EOpenStanceCrowdSize Size : { EOpenStanceCrowdSize::Small, EOpenStanceCrowdSize::Medium, EOpenStanceCrowdSize::Large })
	{
		FOpenStanceCrowdSet& Set = Crowds.Add(Size);
		for (int32 Index = 0; Index < static_cast<int32>(EOpenStanceCrowdCue::Count); ++Index)
		{
			const EOpenStanceCrowdCue Cue = static_cast<EOpenStanceCrowdCue>(Index);
			Set.Cues.Add(Cue, MakePlaceholderCrowdCue(Size, Cue));
		}
	}
	for (const FPlaceholderVenue& Venue : PlaceholderVenues)
	{
		FOpenStanceVenueSound& Sound = Venues.Add(FName(Venue.Level));
		Sound.Bed = MakePlaceholderLoop(FString(TEXT("Bed_")) + FString(Venue.Level).RightChop(2), Venue.BedVolume);
		Sound.Crowd = Venue.Crowd;
		Sound.ReverbDecaySeconds = Venue.DecaySeconds;
		Sound.ReverbWet = Venue.Wet;
	}
	for (int32 Index = 1; Index < static_cast<int32>(EOpenStanceMusicCue::Count); ++Index)
	{
		const EOpenStanceMusicCue Cue = static_cast<EOpenStanceMusicCue>(Index);
		Music.Add(Cue, MakePlaceholderLoop(FString(TEXT("Music_")) + GetMusicCueName(Cue), 0.8f));
	}
}

FString UOpenStanceAudioSettings::GetCueName(EOpenStanceSfx Cue)
{
	return EnumName(Cue);
}

FString UOpenStanceAudioSettings::GetVoiceCueName(EOpenStanceVoiceCue Cue)
{
	return EnumName(Cue);
}

FString UOpenStanceAudioSettings::GetCrowdCueName(EOpenStanceCrowdCue Cue)
{
	return EnumName(Cue);
}

FString UOpenStanceAudioSettings::GetCrowdSizeName(EOpenStanceCrowdSize Size)
{
	return EnumName(Size);
}

FString UOpenStanceAudioSettings::GetMusicCueName(EOpenStanceMusicCue Cue)
{
	return EnumName(Cue);
}

FOpenStanceSfxCue UOpenStanceAudioSettings::MakePlaceholderCue(EOpenStanceSfx Cue)
{
	return MakeCue(GetCueName(Cue), PlaceholderVariants(Cue), 1.0f, PlaceholderPitchJitter(Cue));
}

FOpenStanceSfxCue UOpenStanceAudioSettings::MakePlaceholderVoiceCue(const FString& SetName, EOpenStanceVoiceCue Cue)
{
	const bool bLoop = Cue == EOpenStanceVoiceCue::BreathTired;
	return MakeCue(FString::Printf(TEXT("Voice%s_%s"), *SetName, *GetVoiceCueName(Cue)), PlaceholderVoiceVariants(Cue), VoiceVolume(Cue),
		bLoop ? 0.0f : 0.04f);
}

FOpenStanceSfxCue UOpenStanceAudioSettings::MakePlaceholderCrowdCue(EOpenStanceCrowdSize Size, EOpenStanceCrowdCue Cue)
{
	return MakeCue(FString::Printf(TEXT("Crowd%s_%s"), *GetCrowdSizeName(Size), *GetCrowdCueName(Cue)), PlaceholderCrowdVariants, 1.0f, 0.03f);
}

FOpenStanceSfxCue UOpenStanceAudioSettings::MakePlaceholderLoop(const FString& Name, float Volume)
{
	return MakeCue(Name, 1, Volume, 0.0f);
}

int32 UOpenStanceAudioSettings::PickVoiceSet(TConstArrayView<FOpenStanceVoiceSet> Sets, EOpenStanceSex Sex, const FString& FighterName, int32 Avoid)
{
	if (Sets.IsEmpty())
	{
		return INDEX_NONE;
	}
	TArray<int32> Choices;
	for (int32 Index = 0; Index < Sets.Num(); ++Index)
	{
		if (Sets[Index].Sex == Sex && Index != Avoid)
		{
			Choices.Add(Index);
		}
	}
	if (Choices.IsEmpty())
	{
		// No other voice of this sex: any other set, and the opponent's own only when there is no other at all.
		for (int32 Index = 0; Index < Sets.Num(); ++Index)
		{
			if (Index != Avoid)
			{
				Choices.Add(Index);
			}
		}
		if (Choices.IsEmpty())
		{
			return 0;
		}
	}
	return Choices[FCrc::StrCrc32(*FighterName) % Choices.Num()];
}

const FOpenStanceVenueSound* UOpenStanceAudioSettings::FindVenue(FName Level) const
{
	return Venues.Find(Level);
}

UOpenStanceAudioSettings* UOpenStanceAudioSettings::Get()
{
	return GetMutableDefault<UOpenStanceAudioSettings>();
}

const FOpenStanceLoadedSfx& UOpenStanceAudioSettings::Load(const FString& Key, const FOpenStanceSfxCue* Cue)
{
	if (const FOpenStanceLoadedSfx* Found = Loaded.Find(Key))
	{
		return *Found;
	}
	FOpenStanceLoadedSfx& Entry = Loaded.Add(Key);
	if (Cue)
	{
		for (const TSoftObjectPtr<USoundBase>& Variant : Cue->Variants)
		{
			if (USoundBase* Sound = Variant.LoadSynchronous())
			{
				// Rooted: the class default is in the disregard-for-GC pool, so its references are not traced, and an
				// unrooted sound was collected under it (the GC assumption check then stopped the game at the first collection)
				Sound->AddToRoot();
				Entry.Sounds.Add(Sound);
			}
		}
	}
	if (Entry.Sounds.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("Open Stance audio: no sound loads for %s (Project Settings > Game > Open Stance Audio)."), *Key);
	}
	return Entry;
}

USoundBase* UOpenStanceAudioSettings::Pick(const FString& Key, const FOpenStanceSfxCue* Cue, float& OutVolume, float& OutPitch)
{
	const FOpenStanceLoadedSfx& Entry = Load(Key, Cue);
	if (Entry.Sounds.IsEmpty())
	{
		return nullptr;
	}

	int32 Pick = FMath::RandRange(0, Entry.Sounds.Num() - 1);
	int32& Last = LastVariant.FindOrAdd(Key, INDEX_NONE);
	if (Entry.Sounds.Num() > 1 && Pick == Last)
	{
		Pick = (Pick + FMath::RandRange(1, Entry.Sounds.Num() - 1)) % Entry.Sounds.Num();
	}
	Last = Pick;

	OutVolume = Cue ? Cue->Volume : 1.0f;
	const float Jitter = Cue ? Cue->PitchJitter : 0.0f;
	OutPitch = 1.0f + FMath::FRandRange(-Jitter, Jitter);
	return Entry.Sounds[Pick];
}

void UOpenStanceAudioSettings::PreloadAll()
{
	for (int32 Index = 0; Index < static_cast<int32>(EOpenStanceSfx::Count); ++Index)
	{
		const EOpenStanceSfx Cue = static_cast<EOpenStanceSfx>(Index);
		Load(GetCueName(Cue), Cues.Find(Cue));
	}
	for (int32 Set = 0; Set < VoiceSets.Num(); ++Set)
	{
		for (const TPair<EOpenStanceVoiceCue, FOpenStanceSfxCue>& Cue : VoiceSets[Set].Cues)
		{
			Load(FString::Printf(TEXT("Voice.%s.%s"), *VoiceSets[Set].Name, *GetVoiceCueName(Cue.Key)), &Cue.Value);
		}
	}
	for (const TPair<EOpenStanceCrowdSize, FOpenStanceCrowdSet>& Crowd : Crowds)
	{
		for (const TPair<EOpenStanceCrowdCue, FOpenStanceSfxCue>& Cue : Crowd.Value.Cues)
		{
			Load(FString::Printf(TEXT("Crowd.%s.%s"), *GetCrowdSizeName(Crowd.Key), *GetCrowdCueName(Cue.Key)), &Cue.Value);
		}
	}
}

USoundBase* UOpenStanceAudioSettings::PickSound(EOpenStanceSfx Cue, float& OutVolume, float& OutPitch)
{
	return Pick(GetCueName(Cue), Cues.Find(Cue), OutVolume, OutPitch);
}

USoundBase* UOpenStanceAudioSettings::PickVoice(int32 VoiceSet, EOpenStanceVoiceCue Cue, float& OutVolume, float& OutPitch)
{
	if (!VoiceSets.IsValidIndex(VoiceSet))
	{
		return nullptr;
	}
	const FOpenStanceVoiceSet& Set = VoiceSets[VoiceSet];
	return Pick(FString::Printf(TEXT("Voice.%s.%s"), *Set.Name, *GetVoiceCueName(Cue)), Set.Cues.Find(Cue), OutVolume, OutPitch);
}

USoundBase* UOpenStanceAudioSettings::PickCrowd(EOpenStanceCrowdSize Size, EOpenStanceCrowdCue Cue, float& OutVolume, float& OutPitch)
{
	const FOpenStanceCrowdSet* Set = Crowds.Find(Size);
	if (!Set)
	{
		return nullptr;
	}
	return Pick(FString::Printf(TEXT("Crowd.%s.%s"), *GetCrowdSizeName(Size), *GetCrowdCueName(Cue)), Set->Cues.Find(Cue), OutVolume, OutPitch);
}

USoundBase* UOpenStanceAudioSettings::PickVenueBed(FName Level, float& OutVolume)
{
	const FOpenStanceVenueSound* Venue = FindVenue(Level);
	if (!Venue)
	{
		return nullptr;
	}
	float Pitch = 1.0f;
	return Pick(FString(TEXT("Bed.")) + Level.ToString(), &Venue->Bed, OutVolume, Pitch);
}

USoundBase* UOpenStanceAudioSettings::PickMusic(EOpenStanceMusicCue Cue, float& OutVolume)
{
	const FOpenStanceSfxCue* Found = Music.Find(Cue);
	if (Cue == EOpenStanceMusicCue::None || !Found)
	{
		return nullptr;
	}
	float Pitch = 1.0f;
	return Pick(FString(TEXT("Music.")) + GetMusicCueName(Cue), Found, OutVolume, Pitch);
}
