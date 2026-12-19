#pragma once

#include "CoreMinimal.h"
#include "Audio/OpenStanceAudioSettings.h"
#include "Combat/OpenStanceCombatTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "OpenStanceMatchAudio.generated.h"

class FOpenStanceMatchSim;

/** Plays the sound effects (UOpenStanceAudioSettings) at the player's Master and Effects levels. */
struct OPENSTANCE_API FOpenStanceSfx
{
	/** Plays an effect, not placed in the world, in WorldContext's world. Does nothing without a world or audio device. */
	static void Play(const UObject* WorldContext, EOpenStanceSfx Cue, float VolumeScale = 1.0f);

	/** A menu sound, from Slate: plays in the game viewport's world. */
	static void PlayUI(EOpenStanceSfx Cue);
};

/** One sound the match asks for: the effect and how long after this update it should start. */
struct OPENSTANCE_API FOpenStanceSfxRequest
{
	EOpenStanceSfx Cue = EOpenStanceSfx::KickBody;
	float DelaySeconds = 0.0f;

	bool operator==(const FOpenStanceSfxRequest& Other) const { return Cue == Other.Cue; }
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
 * A restarted or reset match (fewer contacts than seen, fighters jumping to their marks) is taken in silently.
 */
class OPENSTANCE_API FOpenStanceMatchAudioWatcher
{
public:
	/** Footwork distance between two step sounds, cm. */
	float StepCm = 45.0f;

	/** How long after a fighter goes down the fall plays (the ragdoll or kneel reaching the mat). */
	float FallDelaySeconds = 0.45f;

	/** Forget everything seen: the next Update only takes the match in. */
	void Reset() { bSynced = false; }

	/** Appends the sounds for everything that changed since the last call. */
	void Update(const FOpenStanceMatchSim& Sim, TArray<FOpenStanceSfxRequest>& OutSounds);

	/** The impact for a contact (or the block, sway or foul sound), as Update picks it. */
	static EOpenStanceSfx ContactSound(const struct FOpenStanceContact& Contact);

	/** The score confirmation for points scored at once (1, 2, 3, 4 or 6; 5 plays the 4's and more the 6's). */
	static EOpenStanceSfx ScoreSound(int32 Points);

private:
	void Sync(const FOpenStanceMatchSim& Sim);

	bool bSynced = false;
	int32 SeenContacts = 0;
	EOpenStanceMatchState PrevMatchState = EOpenStanceMatchState::NotStarted;
	/** The whole seconds left when the clock was last seen, for the last-10-seconds pulse. */
	int32 PrevClockWhole = 0;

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
 * Plays the match's sound effects in a game world: watches the greybox match (UOpenStanceCombatDebugSubsystem's
 * simulation) each tick through FOpenStanceMatchAudioWatcher and plays what it asks for. It only reads the match, so
 * gameplay code needs no sound calls of its own.
 */
UCLASS()
class OPENSTANCE_API UOpenStanceMatchAudioSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

private:
	FOpenStanceMatchAudioWatcher Watcher;
	bool bWatching = false;

	struct FPending
	{
		EOpenStanceSfx Cue;
		double PlayAt;
	};
	TArray<FPending> Pending;
};
