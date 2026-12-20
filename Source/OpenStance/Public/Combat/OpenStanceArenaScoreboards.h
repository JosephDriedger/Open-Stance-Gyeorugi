#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "OpenStanceArenaScoreboards.generated.h"

class UCanvas;
class UCanvasRenderTarget2D;
class UMaterialInstanceDynamic;
class UOpenStanceMatchModel;

/** What an arena scoreboard shows, worked out from the match model so it can be tested without drawing. */
struct OPENSTANCE_API FOpenStanceScoreboardFace
{
	FString ChungName;
	FString HongName;
	int32 ChungScore = 0;
	int32 HongScore = 0;
	int32 ChungGamJeom = 0;
	int32 HongGamJeom = 0;
	int32 ChungRoundWins = 0;
	int32 HongRoundWins = 0;
	/** "ROUND 2", "BREAK", "READY" or "FINAL". */
	FString Status;
	/** The round clock or the break clock, "1:07". */
	FString Clock;

	static FOpenStanceScoreboardFace FromModel(const UOpenStanceMatchModel& Model);
	static FString FormatClock(float Seconds);

	bool operator==(const FOpenStanceScoreboardFace& Other) const;
	bool operator!=(const FOpenStanceScoreboardFace& Other) const { return !(*this == Other); }
};

/**
 * Drives the venues' physical scoreboards from the live match (GDD 6.2, 13): every mesh slot that uses a
 * MI_ScreenScoreboard screen material (SM_Scoreboard, SM_ScoreboardPortable, SM_VideoCube's score face) gets one dynamic
 * material showing a canvas render target, redrawn only when what it shows changes. In a hall with several mats only
 * the boards of the match's own mat show it (IsMatchScreen); the other courts' boards keep their printed face. The menu
 * level is left alone.
 */
UCLASS()
class OPENSTANCE_API UOpenStanceArenaScoreboards : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/**
	 * The screen material's name in the venue builders (Tools/Unreal/build_arenas.py): any material whose name starts
	 * with it is a live screen, so the arenas' brighter MI_ScreenScoreboard_Arena is one too.
	 */
	static const TCHAR* ScreenMaterialName;

	/**
	 * Whether a scoreboard at Screen shows the match played on MatchMat: the mat nearest the board, of every mat in the
	 * level (Mats), is the match's. True in a venue with one mat or none found.
	 */
	static bool IsMatchScreen(const FVector& Screen, const FVector& MatchMat, TConstArrayView<FVector> Mats);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override { return Screens.Num() > 0; }

	/** How many screen slots were found in this level (for tests and os.Scoreboards). */
	int32 GetScreenCount() const { return Screens.Num(); }

private:
	UFUNCTION()
	void DrawFace(UCanvas* Canvas, int32 Width, int32 Height);

	UOpenStanceMatchModel* FindModel() const;

	UPROPERTY(Transient)
	TObjectPtr<UCanvasRenderTarget2D> Target;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Screens;

	FOpenStanceScoreboardFace Shown;
	bool bDrawnOnce = false;
	float SinceCheck = 0.0f;
};
