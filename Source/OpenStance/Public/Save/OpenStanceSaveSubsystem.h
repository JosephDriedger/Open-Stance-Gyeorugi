#pragma once

#include "CoreMinimal.h"
#include "Save/OpenStanceSaveData.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "OpenStanceSaveSubsystem.generated.h"

class UWorld;

/** Why a Career is being saved; GDD 7.8 autosaves after every event and at the end of every week. */
enum class EOpenStanceAutosave : uint8
{
	FighterChanged,
	EventFinished,
	WeekEnded,
	NewCareer
};

/** A Career slot as the slot list shows it. */
struct FOpenStanceCareerSlotInfo
{
	EOpenStanceSaveStatus Status = EOpenStanceSaveStatus::Missing;
	FString Name;
	FString Detail;
	FDateTime SavedUtc;

	bool HasCareer() const { return Status == EOpenStanceSaveStatus::Loaded || Status == EOpenStanceSaveStatus::Recovered; }
};

/**
 * Keeps the player's saves for the session (issue #28): the profile (onboarding, Training, achievements) and the active
 * Career slot, saving each as it changes. Loads the profile at start-up and moves the single created fighter of earlier
 * builds into a Career slot. Docs/Save_Data.md.
 */
UCLASS()
class OPENSTANCE_API UOpenStanceSaveSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	static UOpenStanceSaveSubsystem* Get(const UObject* WorldContext);

	/** Loads the profile and the last Career played, importing an earlier build's created fighter once. */
	void LoadAll();

	// --- profile ---

	UOpenStanceProfileSave* GetProfile() const { return Profile; }
	EOpenStanceSaveStatus GetProfileStatus() const { return ProfileStatus; }
	bool SaveProfile();

	/** True until the first launch has been handled (it opens Training lesson 1, GDD 2.1). */
	bool IsFirstLaunch() const;
	void MarkFirstLaunchDone(bool bSkippedLessonOne);

	/** Records a Training lesson as finished; saves if it is new. */
	bool RecordLessonFinished(int32 Lesson);

	/** Records a drill grade; saves if it beats the best. */
	bool RecordDrillGrade(FName Drill, EOpenStanceDrillGrade Grade);

	// --- achievements ---

	/** Development builds with test cheats on never record or report an achievement (GDD 5.7, 16.8). */
	bool AreAchievementsBlocked() const;

	/** Unlocks an achievement and saves; false if it already was, or cheats block it. */
	bool ReportAchievement(FName Id);

	/** Adds to a build-up achievement's counter and saves; false if cheats block it. */
	bool AddAchievementProgress(FName Id, int32 Amount, int32* OutValue = nullptr);

	/** Marks the session as having used test cheats, until the game restarts. */
	void NoteCheatsUsed();

	// --- Career slots ---

	/** Reads a slot for the slot list. */
	FOpenStanceCareerSlotInfo DescribeSlot(int32 Index) const;

	/** The slot open for play, or -1. */
	int32 GetActiveSlot() const { return ActiveSlot; }

	/** The open Career, or null. */
	UOpenStanceCareerSave* GetCareer() const { return Career; }

	/** Opens a slot's Career for play; false if it is empty, damaged or from a newer build. */
	bool OpenCareer(int32 Index);

	/** Starts a new Career in a slot (over whatever was there) for a created fighter, opens and saves it. */
	UOpenStanceCareerSave* StartCareer(int32 Index, const FString& Name, const FOpenStanceFighterAppearance& Look);

	/** Deletes a slot's Career and its backup; closes it if it was open. */
	bool DeleteCareer(int32 Index);

	/** Picks the slot the next created fighter starts a Career in, without opening anything (a new Career). */
	void SetPendingNewSlot(int32 Index) { PendingNewSlot = Index; }
	int32 GetPendingNewSlot() const { return PendingNewSlot; }

	/** Saves the open Career. */
	bool SaveCareer(EOpenStanceAutosave Reason);

	/**
	 * The Fighter Creator's changes: into the open Career, or a new Career in the pending slot (else the first empty one).
	 * Saved straight away (GDD 7.8: created fighters save automatically when changed). An open Career keeps its sex and
	 * body type (GDD 5.4.2) and takes a new style only when CanChangeStyle allows it (GDD 5.4.3).
	 */
	bool SaveCreatedFighter(const FString& Name, const FOpenStanceFighterAppearance& Look);

	/**
	 * True when the open Career's fighter may change style: once a season, at its start, with the coach (GDD 5.4.3). The
	 * points it has earned stay where they are; only the style's modifiers move (OpenStanceProgression::Ratings).
	 */
	bool CanChangeStyle() const;

	/**
	 * Adds XP to the open Career (GDD 5.1, 5.2): the level follows it, each level gained adds 2 points to spend, and the
	 * Career saves. Returns the levels gained.
	 */
	int32 AddCareerXP(int32 XP);

	/**
	 * Starts the open Career's next season at week 1, when the fighter may change style again (GDD 5.4.3). The season
	 * calendar (issue #32) calls it; saved straight away.
	 */
	bool StartCareerSeason();

	/** An event finished: added to the Career's record, and saved. */
	bool RecordCareerEvent(const FOpenStanceCareerEventResult& Result);

	/** The week ended: the calendar moves on, and the Career is saved. */
	bool EndCareerWeek();

private:
	void ImportLegacyFighter();
	void SetActiveSlot(int32 Index);
	void OnWorldTearDown(UWorld* World);
	static bool WorldUsedCheats(const UWorld* World);

	UPROPERTY()
	TObjectPtr<UOpenStanceProfileSave> Profile;

	UPROPERTY()
	TObjectPtr<UOpenStanceCareerSave> Career;

	EOpenStanceSaveStatus ProfileStatus = EOpenStanceSaveStatus::Missing;
	int32 ActiveSlot = INDEX_NONE;
	int32 PendingNewSlot = INDEX_NONE;
	bool bProfileReadOnly = false;
	bool bCheatsUsed = false;
	FDelegateHandle TearDownHandle;
};
