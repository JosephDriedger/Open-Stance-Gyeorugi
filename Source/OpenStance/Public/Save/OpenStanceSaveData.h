#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Career/OpenStanceProgression.h"
#include "Combat/OpenStanceCombatTypes.h"
#include "Menu/OpenStanceMenuTypes.h"
#include "Menu/OpenStanceTournament.h"
#include "OpenStanceSaveData.generated.h"

/**
 * What Open Stance keeps between sessions (issue #28, GDD 7.8, 16.3, 16.6; Docs/Save_Data.md):
 *
 * - One profile save for the player: first-launch onboarding, Training lessons and best drill grades, and trophy and
 *   achievement progress.
 * - Three Career slots, each one created fighter: appearance, body type, style and defaults; XP, level, rank, earned
 *   attribute points and learned techniques; and the Career itself (season, week, calendar, results, rivals).
 *
 * Both are Unreal SaveGame objects. Each file wraps the object's bytes in a small envelope (OpenStance magic, schema
 * version, size and CRC), so a damaged file is caught before Unreal reads it, and each save keeps the previous good copy
 * as a backup to fall back on. Settings stay in the engine's GameUserSettings.ini (UOpenStanceUserSettings), as they were.
 */

/** A Training drill's grade (GDD 3.2); the top grade is S. Training XP runs 40 (D) to 120 (S) by grade (GDD 5.1). */
UENUM(BlueprintType)
enum class EOpenStanceDrillGrade : uint8
{
	None,
	D,
	C,
	B,
	A,
	S
};

/** What a Career week holds (GDD 4.1). Append only. */
UENUM(BlueprintType)
enum class EOpenStanceCareerWeekKind : uint8
{
	Training,
	Rest,
	Taper,
	Grading,
	Event
};

/** The created fighter a Career follows. */
USTRUCT(BlueprintType)
struct OPENSTANCE_API FOpenStanceCareerFighter
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	FString Name;

	/**
	 * Face, skin, hair, eyes, body type, sex, fighting style, nation and the starting lead leg and guard. The sex and body
	 * type are fixed for the Career (GDD 5.4.2) and the style changes once a season, at its start (GDD 5.4.3).
	 */
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	FOpenStanceFighterAppearance Look;
};

/** The two progression tracks (GDD 5): XP and level, and rank; attribute points earned; techniques learned. */
USTRUCT(BlueprintType)
struct OPENSTANCE_API FOpenStanceCareerProgress
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	int32 TotalXP = 0;

	/** Kept with the XP for menus; a load recomputes it from TotalXP (OpenStanceProgression::LevelForXP). */
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	int32 Level = 1;

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	EOpenStanceRank Rank = EOpenStanceRank::White;

	/** Points spent on each attribute, on top of 64 and the build and style modifiers (OpenStanceProgression::Ratings). */
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	FOpenStanceAttributeSet Earned;

	/** Level-up points not spent yet (2 a level, GDD 5.2). */
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	int32 UnspentPoints = 0;

	/** Techniques learned in their drill once their rank unlocked them (GDD 5.5), by technique ID. */
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	TArray<FName> LearnedTechniques;
};

/** One week on the season calendar. */
USTRUCT(BlueprintType)
struct OPENSTANCE_API FOpenStanceCareerWeek
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	int32 Week = 1;

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	EOpenStanceCareerWeekKind Kind = EOpenStanceCareerWeekKind::Training;

	/** The training block, grading or event's ID. */
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	FName Activity;

	/** An event's tier (1-6, GDD 4.2), 0 otherwise. */
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	int32 EventTier = 0;

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	bool bEntered = false;
};

/** An event the fighter competed in. */
USTRUCT(BlueprintType)
struct OPENSTANCE_API FOpenStanceCareerEventResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	int32 Season = 1;
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	int32 Week = 1;
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	int32 Tier = 1;
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	FString EventName;
	/** 1 for a win, 2 for the final's loser, and so on. */
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	int32 Placing = 0;
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	int32 MatchesWon = 0;
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	int32 MatchesLost = 0;
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	int32 RankingPoints = 0;
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	int32 XP = 0;
};

/** The record against one recurring rival (GDD 4.3). */
USTRUCT(BlueprintType)
struct OPENSTANCE_API FOpenStanceRivalRecord
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	FString Rival;
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	int32 Wins = 0;
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	int32 Losses = 0;
};

/** Where the Career is: the season, the week, the calendar, the ranking and the record (GDD 4). */
USTRUCT(BlueprintType)
struct OPENSTANCE_API FOpenStanceCareerState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	int32 Season = 1;

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	int32 Week = 1;

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	int32 RankingPoints = 0;

	/** 0-100: training without rest lowers it, a taper raises it (GDD 4.1). */
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	int32 Readiness = 100;

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	TArray<FOpenStanceCareerWeek> Calendar;

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	TArray<FOpenStanceCareerEventResult> History;

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	TArray<FOpenStanceRivalRecord> Rivals;

	/** The drill the coach's last note points to (GDD 4.1 Review). */
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	FName CoachDrill;

	/** The style may change once a season, at its start (GDD 5.4.3). */
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	bool bStyleChangedThisSeason = false;
};

/** First launch (GDD 2.1, 7.5): the first launch opens Training lesson 1, which the player can skip. */
USTRUCT(BlueprintType)
struct OPENSTANCE_API FOpenStanceOnboardingState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	bool bFirstLaunchDone = false;

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	bool bLessonOneSkipped = false;
};

/** Training (GDD 3.2): the six lessons finished and each drill's best grade. */
USTRUCT(BlueprintType)
struct OPENSTANCE_API FOpenStanceTrainingProgress
{
	GENERATED_BODY()

	static constexpr int32 LessonCount = 6;

	/** Lessons finished, 1-6. */
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	TArray<int32> LessonsFinished;

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	TMap<FName, EOpenStanceDrillGrade> BestGrades;

	bool IsLessonFinished(int32 Lesson) const { return LessonsFinished.Contains(Lesson); }
	bool AreAllLessonsFinished() const;

	/** True if this finished the lesson for the first time. */
	bool FinishLesson(int32 Lesson);

	/** True if the grade beats the drill's best. */
	bool RecordGrade(FName Drill, EOpenStanceDrillGrade Grade);

	EOpenStanceDrillGrade GetBestGrade(FName Drill) const;
};

/** A trophy or achievement earned, and when (UTC). */
USTRUCT(BlueprintType)
struct OPENSTANCE_API FOpenStanceAchievementUnlock
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	FName Id;

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	FDateTime UnlockedUtc;
};

/**
 * Trophy and achievement progress (GDD 5.7): what is earned, and counters for the ones that build up over time. The
 * development build records unlocks here and the platforms get them later; development builds with test cheats on never
 * record or report one (UOpenStanceSaveSubsystem::ReportAchievement).
 */
USTRUCT(BlueprintType)
struct OPENSTANCE_API FOpenStanceAchievementProgress
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	TArray<FOpenStanceAchievementUnlock> Unlocked;

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Save")
	TMap<FName, int32> Counters;

	bool IsUnlocked(FName Id) const;

	/** True if newly unlocked. */
	bool Unlock(FName Id, const FDateTime& WhenUtc);
};

/** A save with a schema version: older ones are migrated when loaded, and out-of-range values are put back in range. */
UCLASS(Abstract)
class OPENSTANCE_API UOpenStanceVersionedSave : public USaveGame
{
	GENERATED_BODY()

public:
	/** The schema the object was written with. Saving sets it to GetCurrentSchema(). */
	UPROPERTY()
	int32 SchemaVersion = 0;

	UPROPERTY()
	FDateTime SavedUtc;

	/** The schema this build writes. */
	virtual int32 GetCurrentSchema() const { return 1; }

	/** The envelope's kind tag: a profile file is never read as a Career. */
	virtual uint32 GetKind() const { return 0; }

	/** Brings a save from an older schema up to date, one step at a time. */
	virtual void Migrate(int32 FromSchema) {}

	/** Puts every value back in range (a hand-edited, older or partly read save). */
	virtual void Sanitize() {}
};

/** The player's own progress, outside any Career. */
UCLASS()
class OPENSTANCE_API UOpenStanceProfileSave : public UOpenStanceVersionedSave
{
	GENERATED_BODY()

public:
	static constexpr int32 CurrentSchema = 1;
	static constexpr uint32 Kind = 1;

	UPROPERTY()
	FOpenStanceOnboardingState Onboarding;

	UPROPERTY()
	FOpenStanceTrainingProgress Training;

	UPROPERTY()
	FOpenStanceAchievementProgress Achievements;

	/** The Career slot played last (0-2), or -1. */
	UPROPERTY()
	int32 LastCareerSlot = INDEX_NONE;

	/** The single created fighter of builds before the slots ("CareerFighter") was moved into a Career slot. */
	UPROPERTY()
	bool bLegacyFighterImported = false;

	/**
	 * The local Tournament under way, if any (issue #25): its bracket, results and setup, kept so the player can leave it
	 * and come back. Saves from before it load with none.
	 */
	UPROPERTY()
	FOpenStanceTournamentState Tournament;

	virtual int32 GetCurrentSchema() const override { return CurrentSchema; }
	virtual uint32 GetKind() const override { return Kind; }
	virtual void Sanitize() override;
};

/** One Career slot. */
UCLASS()
class OPENSTANCE_API UOpenStanceCareerSave : public UOpenStanceVersionedSave
{
	GENERATED_BODY()

public:
	static constexpr int32 CurrentSchema = 1;
	static constexpr uint32 Kind = 2;

	UPROPERTY()
	FOpenStanceCareerFighter Fighter;

	UPROPERTY()
	FOpenStanceCareerProgress Progress;

	UPROPERTY()
	FOpenStanceCareerState Career;

	UPROPERTY()
	FDateTime CreatedUtc;

	/** A new Career for a created fighter: white belt, level 1, season 1 week 1. */
	void StartNew(const FString& Name, const FOpenStanceFighterAppearance& Look);

	/** The ratings the fighter fights with in Career. */
	FOpenStanceAttributeSet GetRatings() const;

	/** One line for the slot list: belt, level, season and week. */
	FString Describe() const;

	virtual int32 GetCurrentSchema() const override { return CurrentSchema; }
	virtual uint32 GetKind() const override { return Kind; }
	virtual void Sanitize() override;
};

/** How a load went. */
UENUM(BlueprintType)
enum class EOpenStanceSaveStatus : uint8
{
	Loaded,
	/** No save there. */
	Missing,
	/** The save was damaged or missing, and its backup was loaded. */
	Recovered,
	/** Damaged, with no usable backup. The file is left as it was. */
	Corrupt,
	/** Written by a newer build: not read, and never overwritten by this one. */
	NewerVersion
};

/**
 * Reads and writes the saves through the platform's save system (UGameplayStatics' slots), user 0. Every write keeps the
 * previous good file as <slot>_Backup.
 */
struct OPENSTANCE_API FOpenStanceSaveStore
{
	static constexpr int32 CareerSlots = 3;

	static FString ProfileSlot();
	static FString CareerSlot(int32 Index);
	static FString BackupOf(const FString& Slot);

	/** Puts every slot name behind a prefix (tests, so they never touch the player's saves); empty goes back. */
	static void SetSlotPrefix(const FString& Prefix);
	static const FString& GetSlotPrefix();

	static const TCHAR* StatusName(EOpenStanceSaveStatus Status);

	/** The Career slot open for play (0-2, or -1), kept by UOpenStanceSaveSubsystem for code with no game instance at hand. */
	static int32 GetActiveCareerSlot();
	static void SetActiveCareerSlot(int32 Index);

	/** Wraps the object in the envelope, at its current schema (or WriteSchema: tests write older ones to migrate). */
	static bool Encode(UOpenStanceVersionedSave& Save, TArray<uint8>& OutBytes, int32 WriteSchema = INDEX_NONE);

	/**
	 * Reads an envelope into a new object of Class: checks the magic, kind, size and CRC, refuses a newer schema, migrates
	 * an older one (bOutMigrated) and sanitizes.
	 */
	static EOpenStanceSaveStatus Decode(const TArray<uint8>& Bytes, TSubclassOf<UOpenStanceVersionedSave> Class, UOpenStanceVersionedSave*& Out,
		bool* bOutMigrated = nullptr);

	/** Writes the save, after copying the previous good file to the backup. */
	static bool Save(UOpenStanceVersionedSave& Save, const FString& Slot);

	/** Loads the slot, falling back on its backup when the slot is missing or damaged. */
	static EOpenStanceSaveStatus Load(const FString& Slot, TSubclassOf<UOpenStanceVersionedSave> Class, UOpenStanceVersionedSave*& Out,
		bool* bOutMigrated = nullptr);

	template <typename T>
	static EOpenStanceSaveStatus Load(const FString& Slot, T*& Out, bool* bOutMigrated = nullptr)
	{
		UOpenStanceVersionedSave* Loaded = nullptr;
		const EOpenStanceSaveStatus Status = Load(Slot, T::StaticClass(), Loaded, bOutMigrated);
		Out = Cast<T>(Loaded);
		return Status;
	}

	/** The slot or its backup is there. */
	static bool Exists(const FString& Slot);

	/** Deletes the slot and its backup. */
	static bool Delete(const FString& Slot);

	/** The raw file (tests, and the corrupt-file checks). */
	static bool ReadBytes(const FString& Slot, TArray<uint8>& OutBytes);
	static bool WriteBytes(const FString& Slot, const TArray<uint8>& Bytes);
};
