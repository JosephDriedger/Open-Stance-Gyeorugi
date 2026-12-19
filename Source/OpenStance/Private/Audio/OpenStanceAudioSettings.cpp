#include "Audio/OpenStanceAudioSettings.h"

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

	/** The impacts, swishes and footwork vary a little in pitch so repeats are not identical; the electronic sounds do not. */
	float PlaceholderPitchJitter(EOpenStanceSfx Cue)
	{
		return Cue < EOpenStanceSfx::Score1 ? 0.05f : 0.0f;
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
}

FString UOpenStanceAudioSettings::GetCueName(EOpenStanceSfx Cue)
{
	return StaticEnum<EOpenStanceSfx>()->GetNameStringByValue(static_cast<int64>(Cue));
}

FOpenStanceSfxCue UOpenStanceAudioSettings::MakePlaceholderCue(EOpenStanceSfx Cue)
{
	FOpenStanceSfxCue Out;
	const FString Name = GetCueName(Cue);
	for (int32 Variant = 1; Variant <= PlaceholderVariants(Cue); ++Variant)
	{
		const FString Asset = FString::Printf(TEXT("SW_%s_%02d"), *Name, Variant);
		Out.Variants.Add(TSoftObjectPtr<USoundBase>(FSoftObjectPath(FString::Printf(TEXT("%s/%s.%s"), PlaceholderFolder, *Asset, *Asset))));
	}
	Out.PitchJitter = PlaceholderPitchJitter(Cue);
	return Out;
}

UOpenStanceAudioSettings* UOpenStanceAudioSettings::Get()
{
	return GetMutableDefault<UOpenStanceAudioSettings>();
}

const FOpenStanceLoadedSfx& UOpenStanceAudioSettings::Load(EOpenStanceSfx Cue)
{
	if (const FOpenStanceLoadedSfx* Found = Loaded.Find(Cue))
	{
		return *Found;
	}
	FOpenStanceLoadedSfx& Entry = Loaded.Add(Cue);
	if (const FOpenStanceSfxCue* Settings = Cues.Find(Cue))
	{
		for (const TSoftObjectPtr<USoundBase>& Variant : Settings->Variants)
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
		UE_LOG(LogTemp, Warning, TEXT("Open Stance audio: no sound loads for %s (Project Settings > Game > Open Stance Audio)."), *GetCueName(Cue));
	}
	return Entry;
}

void UOpenStanceAudioSettings::PreloadAll()
{
	for (int32 Index = 0; Index < static_cast<int32>(EOpenStanceSfx::Count); ++Index)
	{
		Load(static_cast<EOpenStanceSfx>(Index));
	}
}

USoundBase* UOpenStanceAudioSettings::PickSound(EOpenStanceSfx Cue, float& OutVolume, float& OutPitch)
{
	const FOpenStanceLoadedSfx& Entry = Load(Cue);
	if (Entry.Sounds.IsEmpty())
	{
		return nullptr;
	}

	int32 Pick = FMath::RandRange(0, Entry.Sounds.Num() - 1);
	int32& Last = LastVariant.FindOrAdd(Cue, INDEX_NONE);
	if (Entry.Sounds.Num() > 1 && Pick == Last)
	{
		Pick = (Pick + FMath::RandRange(1, Entry.Sounds.Num() - 1)) % Entry.Sounds.Num();
	}
	Last = Pick;

	const FOpenStanceSfxCue* Settings = Cues.Find(Cue);
	OutVolume = Settings ? Settings->Volume : 1.0f;
	const float Jitter = Settings ? Settings->PitchJitter : 0.0f;
	OutPitch = 1.0f + FMath::FRandRange(-Jitter, Jitter);
	return Entry.Sounds[Pick];
}
