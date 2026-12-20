#pragma once

#include "CoreMinimal.h"
#include "Audio/OpenStanceAudioMix.h"
#include "Audio/OpenStanceAudioSettings.h"
#include "Combat/OpenStanceCombatTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "OpenStanceMatchAudio.generated.h"

class FOpenStanceMatchSim;
class UAudioComponent;
class UReverbEffect;
struct FOpenStanceContact;

/** Plays the sound effects (UOpenStanceAudioSettings) on the player's Master and Effects sliders (FOpenStanceAudioMix). */
struct OPENSTANCE_API FOpenStanceSfx
{
	/** Plays an effect, not placed in the world, in WorldContext's world. Does nothing without a world or audio device. */
	static void Play(const UObject* WorldContext, EOpenStanceSfx Cue, float VolumeScale = 1.0f,
		EOpenStanceVolumeGroup Group = EOpenStanceVolumeGroup::Effects);

	/** A menu sound, from Slate: plays in the game viewport's world, on the Effects slider but out of the venue's reverb. */
	static void PlayUI(EOpenStanceSfx Cue);
};

/** One sound the match asks for: the effect and how long after this update it should start. */
struct OPENSTANCE_API FOpenStanceSfxRequest
{
	EOpenStanceSfx Cue = EOpenStanceSfx::KickBody;
	float DelaySeconds = 0.0f;

	bool operator==(const FOpenStanceSfxRequest& Other) const { return Cue == Other.Cue; }
};

/** A fighter's voice the match asks for: who (0 Chung, 1 Hong), the cue, and how long after this update it starts. */
struct OPENSTANCE_API FOpenStanceVoiceRequest
{
	int32 Fighter = 0;
	EOpenStanceVoiceCue Cue = EOpenStanceVoiceCue::KihapShort;
	float DelaySeconds = 0.0f;
};

/** A crowd reaction the match asks for, sized to the venue's crowd when it plays. */
struct OPENSTANCE_API FOpenStanceCrowdRequest
{
	EOpenStanceCrowdCue Cue = EOpenStanceCrowdCue::CheerSmall;
	float DelaySeconds = 0.0f;
};

/** A corner coach's shout or corner sound the match asks for: whose corner (0 Chung's, 1 Hong's), the cue, and when. */
struct OPENSTANCE_API FOpenStanceCoachRequest
{
	int32 Corner = 0;
	EOpenStanceCoachCue Cue = EOpenStanceCoachCue::Good;
	float DelaySeconds = 0.0f;
};

/** Everything the match asks to hear after one update. */
struct OPENSTANCE_API FOpenStanceMatchSounds
{
	TArray<FOpenStanceSfxRequest> Effects;
	TArray<FOpenStanceVoiceRequest> Voices;
	TArray<FOpenStanceCrowdRequest> Crowd;
	TArray<FOpenStanceCoachRequest> Coaches;
};

/**
 * Turns what changed in a match since the last look into sound effects, with no audio or world of its own, so it runs
 * the same in a game and in the automation tests. It reads the simulation only, never changes it:
 *
 * - each new contact: the protector or helmet impact (heavier for spinning kicks, duller for punches), a light tap
 *   below the impact threshold, a foul's slap, a block (high guard for head kicks) or a sway for an evasion;
 * - each fighter's score rising: the confirmation for the points (MAT-01), and a gam-jeom given (MAT-04);
 * - each technique reaching its active phase: the kick, spinning kick or punch swish, so a miss is heard too;
 * - footwork while play is live: a step every StepCm travelled, a dash, a side switch;
 * - a knockdown or failed landing: the fall, a moment later, as the body reaches the mat;
 * - the round starting (from the ceremony or the break) and ending (the break or the match's end): the buzzers.
 *
 * And the people (GDD 1.10):
 *
 * - the fighters: a breath out under every technique, a kihap with each kick that scores (held for 3 points and up),
 *   a grunt when a scoring hit lands on them (heavier for heavy reactions and head kicks) and the landing breath of a
 *   knockdown; breathing hard while stamina is low is IsBreathingHard, a loop the player keeps;
 * - the crowd: a cheer that grows with the points, a gasp at a knockdown, a groan at a gam-jeom, applause for the bow
 *   before the first round and for the winner. Never a boo or a jeer.
 * - the corner coaches, never over their own last shout, praise and warnings each at most once every CoachGapSeconds:
 *   "Good!" and "Again!" in turn when their fighter scores, "Yes!" for 3 points and up; "Distance!" when their fighter
 *   is scored on, a breath out for 3 and up or a gam-jeom against them; "Watch the clock!" from the one ahead and "Go!" from the one behind or level as the last
 *   ClockCallSeconds start; "Yes!" from the winner's corner at the end. Claps as each round starts, and the chair,
 *   bottle and towel in the break, whose murmured advice is IsCoachTalking, a loop the player keeps. Nothing is ever
 *   said about the referee or the other fighter (GDD 1.10).
 *
 * A restarted or reset match (fewer contacts than seen, fighters jumping to their marks) is taken in silently.
 */
class OPENSTANCE_API FOpenStanceMatchAudioWatcher
{
public:
	/** Footwork distance between two step sounds, cm. */
	float StepCm = 45.0f;

	/** How long after a fighter goes down the fall plays (the ragdoll or kneel reaching the mat). */
	float FallDelaySeconds = 0.45f;

	/** How long after a scoring hit the crowd's cheer starts: a crowd reacts a beat after it sees the point. */
	float CheerDelaySeconds = 0.2f;

	/** How long after a score a coach shouts: after the fighter's kihap and the crowd's first cheer. */
	float CoachDelaySeconds = 0.45f;

	/** The least time between one coach's praises, and between their warnings, so a flurry of points is not a stream of
	 *  calls. Praise for their own fighter's point is never kept back by a warning about the other's. */
	float CoachGapSeconds = 3.0f;

	/** How long a coach's shout lasts: the next waits for it to end, at most CoachWaitSeconds, or is not heard. */
	float CoachShoutSeconds = 1.2f;
	float CoachWaitSeconds = 1.0f;

	/** The round's clock, seconds, at which the coaches call the end: "Watch the clock!" or "Go!". */
	float ClockCallSeconds = 15.0f;

	/** Forget everything seen: the next Update only takes the match in. */
	void Reset() { bSynced = false; }

	/** Appends the sounds for everything that changed since the last call. */
	void Update(const FOpenStanceMatchSim& Sim, FOpenStanceMatchSounds& Out);

	/** As Update, keeping the effects only. */
	void Update(const FOpenStanceMatchSim& Sim, TArray<FOpenStanceSfxRequest>& OutSounds);

	/** The impact for a contact (or the block, sway or foul sound), as Update picks it. */
	static EOpenStanceSfx ContactSound(const FOpenStanceContact& Contact);

	/** The score confirmation for points scored at once (1, 2, 3, 4 or 6; 5 plays the 4's and more the 6's). */
	static EOpenStanceSfx ScoreSound(int32 Points);

	/** The kihap for points scored at once: held for 3 and up. */
	static EOpenStanceVoiceCue KihapFor(int32 Points);

	/** The defender's grunt for a scoring hit: heavy for heavy and knockdown reactions, head kicks and spinning kicks. */
	static EOpenStanceVoiceCue HitVoice(const FOpenStanceContact& Contact);

	/** The crowd's cheer for points scored at once: small for 1 or 2, medium for 3 or 4, big for more. */
	static EOpenStanceCrowdCue CheerFor(int32 Points);

	/** True while a fighter breathes hard: stamina below its low mark (25, GDD 8.9) while a round is on. */
	static bool IsBreathingHard(const FOpenStanceMatchSim& Sim, int32 Fighter);

	/** True while the coaches murmur their advice: the round break (the advice itself is on-screen text, GDD 1.10). */
	static bool IsCoachTalking(const FOpenStanceMatchSim& Sim);

	/** A coach's call as the last seconds start: watch the clock when ahead, go when behind or level. */
	static EOpenStanceCoachCue ClockCall(int32 OwnScore, int32 OtherScore);

private:
	void Sync(const FOpenStanceMatchSim& Sim);

	bool bSynced = false;
	int32 SeenContacts = 0;
	EOpenStanceMatchState PrevMatchState = EOpenStanceMatchState::NotStarted;
	/** The whole seconds left when the clock was last seen, for the last-10-seconds pulse. */
	int32 PrevClockWhole = 0;
	float PrevClockSeconds = 0.0f;

	/** Each corner coach, in match time: until when they are still shouting, and until when their praise [0] and their
	 *  warnings [1] keep quiet; and whether "Good!" was their last praise. */
	double CoachBusyUntil[2] = { 0.0, 0.0 };
	double CoachQuietUntil[2][2] = { { 0.0, 0.0 }, { 0.0, 0.0 } };
	bool bCoachSaidGood[2] = { false, false };

	struct FFighterSeen
	{
		int32 Score = 0;
		int32 GamJeom = 0;
		EOpenStanceCombatState CombatState = EOpenStanceCombatState::IdleMovement;
		FVector2D Position = FVector2D::ZeroVector;
		float StepTravel = 0.0f;
		bool bDashing = false;
		bool bSwitching = false;
	};
	FFighterSeen Seen[2];
};

/**
 * Plays the match's sound in a game world. It watches the greybox match (UOpenStanceCombatDebugSubsystem's
 * simulation) each tick through FOpenStanceMatchAudioWatcher and plays what it asks for: the effects, both fighters'
 * voices (each with its own voice set, never the same one) and the crowd's reactions, sized to the venue. It also
 * plays the venue itself, from UOpenStanceAudioSettings::Venues by level name: the crowd bed or room tone on the Crowd
 * slider and the room's reverb, both growing with the venue (GDD 1.10). In a venue with coach chairs, the two corner
 * coaches (a different coach voice in each) shout and murmur on the Fighter & Coach Voice slider, their corner foley on
 * Effects. It only reads the match, so gameplay code needs no sound calls of its own.
 */
UCLASS()
class OPENSTANCE_API UOpenStanceMatchAudioSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** The voice set each fighter speaks with this match (indexes UOpenStanceAudioSettings::VoiceSets), INDEX_NONE before one starts. */
	int32 GetVoiceSet(int32 Fighter) const { return Fighter == 0 || Fighter == 1 ? VoiceSet[Fighter] : INDEX_NONE; }

	/** The venue's crowd size, None outside a venue. */
	EOpenStanceCrowdSize GetCrowdSize() const { return CrowdSize; }

	/** The coach set in each corner this match (indexes UOpenStanceAudioSettings::CoachSets); INDEX_NONE with no coaches. */
	int32 GetCoachSet(int32 Corner) const { return bCoaches && (Corner == 0 || Corner == 1) ? CoachSet[Corner] : INDEX_NONE; }

private:
	/** Picks each fighter's voice: from the menu's fighters when there is a menu, else Chung and Hong as men. */
	void PickVoices();

	void PlayVoice(int32 Fighter, EOpenStanceVoiceCue Cue);
	void PlayCrowd(EOpenStanceCrowdCue Cue);
	void PlayCoach(int32 Corner, EOpenStanceCoachCue Cue);

	/** Fades the corners' murmured advice in through the break and out when it ends (IsCoachTalking). */
	void UpdateCoachMurmur(const FOpenStanceMatchSim& Sim);

	/** Fades each fighter's hard breathing in or out with IsBreathingHard. */
	void UpdateBreathing(const FOpenStanceMatchSim& Sim);

	/** Stops the venue's sound: the bed, the reverb, the breathing and the coaches' murmur. */
	void StopVenue();

	FOpenStanceMatchAudioWatcher Watcher;
	bool bWatching = false;

	struct FPending
	{
		FOpenStanceSfxRequest Effect;
		FOpenStanceVoiceRequest Voice;
		FOpenStanceCrowdRequest Crowd;
		FOpenStanceCoachRequest Coach;
		enum class EKind : uint8 { Effect, Voice, Crowd, Coach } Kind = EKind::Effect;
		double PlayAt = 0.0;
	};
	TArray<FPending> Pending;

	int32 VoiceSet[2] = { INDEX_NONE, INDEX_NONE };
	EOpenStanceCrowdSize CrowdSize = EOpenStanceCrowdSize::None;
	bool bReverbOn = false;
	int32 CoachSet[2] = { INDEX_NONE, INDEX_NONE };
	bool bCoaches = false;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> Bed;

	UPROPERTY(Transient)
	TObjectPtr<UReverbEffect> Reverb;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> Breathing[2];

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> Murmur[2];
};
