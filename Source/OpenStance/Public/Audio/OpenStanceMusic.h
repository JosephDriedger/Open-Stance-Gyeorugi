#pragma once

#include "CoreMinimal.h"
#include "Audio/OpenStanceAudioSettings.h"
#include "Combat/OpenStanceCombatTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "OpenStanceMusic.generated.h"

class UAudioComponent;
class UWorld;

/** Where the player is, as the music sees it. */
struct OPENSTANCE_API FOpenStanceMusicContext
{
	/** A level is loading. */
	bool bLoading = false;

	/** The menu level (L_MainMenu). */
	bool bMenuLevel = false;

	/** A match is on in this world, in MatchState. */
	bool bMatch = false;
	EOpenStanceMatchState MatchState = EOpenStanceMatchState::NotStarted;

	/** A menu screen is up outside the menu level, with no match on (an arena's results, say). */
	bool bMenuShown = false;
};

/**
 * The music (GDD 1.10): it plays in menus, loading screens and round breaks only. Rounds have no music, so impacts and
 * footwork stay readable; only the quiet pulse marks a round's last 10 seconds (MAT-07, an effect). Each cue loops on
 * the Music slider and crossfades into the next; the break music fades out on the next shi-jak. A track carries on
 * through a level change, so it does not cut out while the next level loads.
 */
UCLASS()
class OPENSTANCE_API UOpenStanceMusicSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	/** The cue for where the player is: Playing carries on through a load. */
	static EOpenStanceMusicCue ChooseMusic(const FOpenStanceMusicContext& Context, EOpenStanceMusicCue Playing);

	/** Where the player is in this world. */
	static FOpenStanceMusicContext ReadContext(UWorld* World, bool bLoading);

	/** The cue playing now. */
	EOpenStanceMusicCue GetPlaying() const { return Playing; }

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	virtual void Tick(float DeltaTime) override;
	virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Conditional; }
	virtual bool IsTickable() const override { return bReady; }
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual TStatId GetStatId() const override;

private:
	/** Fades the playing cue out and the new one in. */
	void Switch(EOpenStanceMusicCue Cue);

	void HandlePreLoadMap(const FString& MapName);
	void HandlePostLoadMap(UWorld* World);

	bool bReady = false;
	bool bLoading = false;
	EOpenStanceMusicCue Playing = EOpenStanceMusicCue::None;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> Track;

	FDelegateHandle PreLoadHandle;
	FDelegateHandle PostLoadHandle;
};
