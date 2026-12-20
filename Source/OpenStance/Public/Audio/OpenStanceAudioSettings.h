#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Menu/OpenStanceMenuTypes.h"
#include "OpenStanceAudioSettings.generated.h"

class USoundBase;

/**
 * Every sound effect the game plays on a match or menu event. Each is a row in Docs/Open_Stance_Audio_Recording_List.docx
 * (the item ID is on each entry); until the real sounds are sourced they play the generated placeholders in
 * /Game/Audio/Placeholder (Tools/Audio/generate_placeholder_sfx.py, and generate_placeholder_venue_audio.py for the
 * voices, crowds and music). Referee voice lines are not here: the referee loads them itself from
 * /Game/Audio/Referee/<Referee>/<Cue>.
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

/**
 * A fighter's voice (GDD 1.10, 8.9; FVO in the recording list), on the Fighter & Coach Voice slider. Fighters kihap
 * when a kick scores, breathe out under every technique, grunt when hit and breathe harder below 25 stamina. Efforts
 * only: no pain screams and nothing that mocks a fighter (E10+, GDD 1.5).
 */
UENUM()
enum class EOpenStanceVoiceCue : uint8
{
	KihapShort,    // FVO-01 the sharp shout with a kick that scores
	KihapLong,     // FVO-02 the held shout after a big score (3 points and up: head and spinning kicks)
	KickExhale,    // FVO-03 under every kick, quieter than a kihap
	PunchExhale,   // FVO-04
	HitLight,      // FVO-05 air pushed out by a body kick: minor and normal reactions
	HitHeavy,      // FVO-06 heavy and knockdown reactions, and head kicks
	FallEffort,    // FVO-07 the landing breath of a knockdown
	BreathTired,   // FVO-08 the tired breathing loop, while stamina is below 25 (GDD 8.9)
	Count UMETA(Hidden)
};

/**
 * The crowd's reactions (CRD-09 to 12), sized to the venue's crowd. There is no boo or jeer: crowds cheer, gasp and
 * applaud, and a groan is for a penalty, never aimed at a fighter (GDD 1.10).
 */
UENUM()
enum class EOpenStanceCrowdCue : uint8
{
	CheerSmall,    // CRD-09 a 1- or 2-point score
	CheerMedium,   // 3 or 4 points
	CheerBig,      // 5 points and up: the spinning head kicks
	Gasp,          // CRD-10 a knockdown
	Groan,         // CRD-11 a gam-jeom
	Applause,      // CRD-12 the bow before the first round, and the winner declared
	Count UMETA(Hidden)
};

/** How big a venue's crowd is, which sizes its reactions (GDD 6.2): the training dojang has none. */
UENUM()
enum class EOpenStanceCrowdSize : uint8
{
	None,
	Small,    // the club dojang's 10 to 20 club mates
	Medium,   // the school gym, the provincial hall and the competition arena
	Large     // the national, continental and world-final arenas
};

/** A music cue (MUS in the recording list). Music plays in menus, loading and round breaks only, never in a round (GDD 1.10). */
UENUM()
enum class EOpenStanceMusicCue : uint8
{
	None,
	Menu,      // MUS-01 title and main menu
	Loading,   // MUS-03
	Break,     // MUS-04 the round break, ending on the next shi-jak
	Results,   // MUS-05 the match's end and its results
	Count UMETA(Hidden)
};

/** One fighter voice: the sounds for each cue, and whose voice it is. Both fighters in a match never share one. */
USTRUCT()
struct OPENSTANCE_API FOpenStanceVoiceSet
{
	GENERATED_BODY()

	UPROPERTY(Config, EditAnywhere, Category = "Audio")
	FString Name;

	UPROPERTY(Config, EditAnywhere, Category = "Audio")
	EOpenStanceSex Sex = EOpenStanceSex::Male;

	UPROPERTY(Config, EditAnywhere, Category = "Audio")
	TMap<EOpenStanceVoiceCue, FOpenStanceSfxCue> Cues;
};

/** A crowd size's reactions. */
USTRUCT()
struct OPENSTANCE_API FOpenStanceCrowdSet
{
	GENERATED_BODY()

	UPROPERTY(Config, EditAnywhere, Category = "Audio")
	TMap<EOpenStanceCrowdCue, FOpenStanceSfxCue> Cues;
};

/** A venue's sound: its crowd bed, the size of its crowd and its room's reverb, which all grow with the venue (GDD 1.10). */
USTRUCT()
struct OPENSTANCE_API FOpenStanceVenueSound
{
	GENERATED_BODY()

	/** The venue's loop on the Crowd slider: its crowd bed (CRD-01, 03 to 08), or the training dojang's room tone (CRD-02). */
	UPROPERTY(Config, EditAnywhere, Category = "Audio")
	FOpenStanceSfxCue Bed;

	UPROPERTY(Config, EditAnywhere, Category = "Audio")
	EOpenStanceCrowdSize Crowd = EOpenStanceCrowdSize::Medium;

	/** How long the room rings, seconds (the reverb's decay). */
	UPROPERTY(Config, EditAnywhere, Category = "Audio", meta = (ClampMin = "0.1", ClampMax = "20"))
	float ReverbDecaySeconds = 1.5f;

	/** How much of the room is heard, 0 to 1. */
	UPROPERTY(Config, EditAnywhere, Category = "Audio", meta = (ClampMin = "0", ClampMax = "1"))
	float ReverbWet = 0.3f;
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

	/** The fighters' voices: at least two men's and two women's, so the two fighters in a match never sound alike (GDD 1.10). */
	UPROPERTY(Config, EditAnywhere, Category = "Fighter Voice")
	TArray<FOpenStanceVoiceSet> VoiceSets;

	/** The crowd's reactions for each crowd size. */
	UPROPERTY(Config, EditAnywhere, Category = "Crowd")
	TMap<EOpenStanceCrowdSize, FOpenStanceCrowdSet> Crowds;

	/** Each venue's bed, crowd and reverb, by level name (L_ClubDojang). A level not listed has none. */
	UPROPERTY(Config, EditAnywhere, Category = "Crowd")
	TMap<FName, FOpenStanceVenueSound> Venues;

	/** The music for each cue: a loop each. */
	UPROPERTY(Config, EditAnywhere, Category = "Music")
	TMap<EOpenStanceMusicCue, FOpenStanceSfxCue> Music;

	/** How long music takes to fade in, or out when play starts, seconds. */
	UPROPERTY(Config, EditAnywhere, Category = "Music", meta = (ClampMin = "0", ClampMax = "5"))
	float MusicFadeSeconds = 1.5f;

	/** The default sounds for an effect: the placeholders the generator writes, SW_<Name>_01 to SW_<Name>_<Count>. */
	static FOpenStanceSfxCue MakePlaceholderCue(EOpenStanceSfx Cue);

	/** The placeholders for a voice set's cue: SW_Voice<Set>_<Cue>_<NN> (Tools/Audio/generate_placeholder_venue_audio.py). */
	static FOpenStanceSfxCue MakePlaceholderVoiceCue(const FString& SetName, EOpenStanceVoiceCue Cue);

	/** The placeholders for a crowd reaction: SW_Crowd<Size>_<Cue>_<NN>. */
	static FOpenStanceSfxCue MakePlaceholderCrowdCue(EOpenStanceCrowdSize Size, EOpenStanceCrowdCue Cue);

	/** A one-sound placeholder loop: SW_<Name>_01 (SW_Bed_ClubDojang_01, SW_Music_Menu_01). */
	static FOpenStanceSfxCue MakePlaceholderLoop(const FString& Name, float Volume = 1.0f);

	/** The placeholder asset name stem for an effect (KickBody for SW_KickBody_01). */
	static FString GetCueName(EOpenStanceSfx Cue);
	static FString GetVoiceCueName(EOpenStanceVoiceCue Cue);
	static FString GetCrowdCueName(EOpenStanceCrowdCue Cue);
	static FString GetCrowdSizeName(EOpenStanceCrowdSize Size);
	static FString GetMusicCueName(EOpenStanceMusicCue Cue);

	/**
	 * The voice set a fighter speaks with: one of its sex's, picked by its name so a fighter always sounds the same, and
	 * never Avoid (the opponent's) while another of that sex is left. Any set when none is of that sex; INDEX_NONE when
	 * there are no sets.
	 */
	static int32 PickVoiceSet(TConstArrayView<FOpenStanceVoiceSet> Sets, EOpenStanceSex Sex, const FString& FighterName, int32 Avoid = INDEX_NONE);

	/** A level's venue sound, or null for a level that has none (the menu). */
	const FOpenStanceVenueSound* FindVenue(FName Level) const;

	/**
	 * A sound to play for the effect now, loaded and kept loaded: one of its variants at random, never the one it played
	 * last time. Null if the effect has none or none of them load. OutVolume and OutPitch are the cue's own.
	 */
	USoundBase* PickSound(EOpenStanceSfx Cue, float& OutVolume, float& OutPitch);

	/** As PickSound, for a voice set's cue (VoiceSet indexes VoiceSets). */
	USoundBase* PickVoice(int32 VoiceSet, EOpenStanceVoiceCue Cue, float& OutVolume, float& OutPitch);

	/** As PickSound, for a crowd reaction of this size. */
	USoundBase* PickCrowd(EOpenStanceCrowdSize Size, EOpenStanceCrowdCue Cue, float& OutVolume, float& OutPitch);

	/** A level's crowd bed, loaded; null for a level with none. */
	USoundBase* PickVenueBed(FName Level, float& OutVolume);

	/** A music cue's loop, loaded; null for None or a cue with no sound. */
	USoundBase* PickMusic(EOpenStanceMusicCue Cue, float& OutVolume);

	/** Loads every effect's, voice's and crowd reaction's sounds now, so the first kick of a match does not hitch on a load. */
	void PreloadAll();

	/** The settings object that plays: the class default. */
	static UOpenStanceAudioSettings* Get();

private:
	/**
	 * The loaded sounds per cue, by a key naming it (KickBody, Voice.MaleA.KihapShort, Crowd.Large.Gasp, Bed.L_ClubDojang,
	 * Music.Menu). Each is rooted when it loads: the class default sits in the disregard-for-GC pool and does not keep them.
	 */
	UPROPERTY(Transient)
	TMap<FString, FOpenStanceLoadedSfx> Loaded;

	TMap<FString, int32> LastVariant;

	const FOpenStanceLoadedSfx& Load(const FString& Key, const FOpenStanceSfxCue* Cue);

	/** One of a cue's sounds at random, never the one it played last; its volume and a jittered pitch. */
	USoundBase* Pick(const FString& Key, const FOpenStanceSfxCue* Cue, float& OutVolume, float& OutPitch);
};
