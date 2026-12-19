#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "OpenStanceAudioSettings.generated.h"

class USoundBase;

/**
 * Every sound effect the game plays on a match or menu event. Each is a row in Docs/Open_Stance_Audio_Recording_List.docx
 * (the item ID is on each entry); until the real sounds are sourced they play the generated placeholders in
 * /Game/Audio/Placeholder (Tools/Audio/generate_placeholder_sfx.py). Referee voice lines are not here: the referee loads
 * them itself from /Game/Audio/Referee/<Referee>/<Cue>.
 */
UENUM()
enum class EOpenStanceSfx : uint8
{
	KickBody,       // IMP-01 kick to the trunk protector
	PunchBody,      // IMP-02 punch to the trunk protector
	KickHead,       // IMP-03 kick to the helmet
	SpinBody,       // IMP-04 spinning kick to the trunk
	SpinHead,       // IMP-05 spinning kick to the helmet
	LightContact,   // IMP-06 contact below the impact threshold
	FoulContact,    // IMP-09/10 kick below the belt, punch to the head
	KickSwish,      // MOV-01 to 03
	SpinSwish,      // MOV-04
	PunchSwish,     // MOV-05
	Step,           // FTW-02
	Dash,           // FTW-04
	Switch,         // FTW-06
	KnockdownFall,  // FTW-11, FTW-12
	BlockBody,      // DEF-01 arm block of a body kick
	BlockHigh,      // DEF-02 high guard block
	Sway,           // DEF-05 sway or step off the line
	Score1,         // MAT-01 score confirmation, by points
	Score2,
	Score3,
	Score4,
	Score6,
	GamJeom,        // MAT-04
	RoundStart,     // MAT-02
	RoundEnd,       // MAT-03
	UIMove,         // UI-01
	UIConfirm,      // UI-02
	UIBack,         // UI-03
	UITab,          // UI-04
	UIStep,         // UI-05 slider and value-row step
	ClockPulse,     // MAT-07 the quiet pulse each second of a round's last 10 (the only clock sound, GDD 1.10)
	Count UMETA(Hidden)
};

/** One effect: its variants (one is picked at random, never the same twice running) and how loud it plays. */
USTRUCT()
struct OPENSTANCE_API FOpenStanceSfxCue
{
	GENERATED_BODY()

	UPROPERTY(Config, EditAnywhere, Category = "Audio")
	TArray<TSoftObjectPtr<USoundBase>> Variants;

	/** Multiplies the player's Master and Effects levels. */
	UPROPERTY(Config, EditAnywhere, Category = "Audio", meta = (ClampMin = "0", ClampMax = "4"))
	float Volume = 1.0f;

	/** Random pitch change each time it plays, as a fraction (0.04 is up to 4 % up or down), so repeats vary. */
	UPROPERTY(Config, EditAnywhere, Category = "Audio", meta = (ClampMin = "0", ClampMax = "0.5"))
	float PitchJitter = 0.0f;
};

/** An effect's sounds once loaded. */
USTRUCT()
struct OPENSTANCE_API FOpenStanceLoadedSfx
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundBase>> Sounds;
};

/**
 * Which sound plays for each effect: Project Settings > Game > Open Stance Audio, saved to Config/DefaultGame.ini.
 * Defaults point at the generated placeholders (/Game/Audio/Placeholder/SW_<Cue>_<NN>). To swap one for the final
 * sound, set its Variants here, or import the new sound over the placeholder's asset name.
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Open Stance Audio"))
class OPENSTANCE_API UOpenStanceAudioSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UOpenStanceAudioSettings();

	UPROPERTY(Config, EditAnywhere, Category = "Effects")
	TMap<EOpenStanceSfx, FOpenStanceSfxCue> Cues;

	/** The default sounds for an effect: the placeholders the generator writes, SW_<Name>_01 to SW_<Name>_<Count>. */
	static FOpenStanceSfxCue MakePlaceholderCue(EOpenStanceSfx Cue);

	/** The placeholder asset name stem for an effect (KickBody for SW_KickBody_01). */
	static FString GetCueName(EOpenStanceSfx Cue);

	/**
	 * A sound to play for the effect now, loaded and kept loaded: one of its variants at random, never the one it played
	 * last time. Null if the effect has none or none of them load. OutVolume and OutPitch are the cue's own.
	 */
	USoundBase* PickSound(EOpenStanceSfx Cue, float& OutVolume, float& OutPitch);

	/** Loads every effect's sounds now, so the first kick of a match does not hitch on a load. */
	void PreloadAll();

	/** The settings object that plays: the class default. */
	static UOpenStanceAudioSettings* Get();

private:
	/** The loaded sounds per effect. Each is rooted when it loads: the class default sits in the disregard-for-GC pool and does not keep them. */
	UPROPERTY(Transient)
	TMap<EOpenStanceSfx, FOpenStanceLoadedSfx> Loaded;

	TMap<EOpenStanceSfx, int32> LastVariant;

	const FOpenStanceLoadedSfx& Load(EOpenStanceSfx Cue);
};
