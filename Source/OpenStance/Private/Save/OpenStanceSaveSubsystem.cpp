#include "Save/OpenStanceSaveSubsystem.h"

#include "Combat/OpenStanceCombatDebugSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Menu/OpenStanceCreatedFighter.h"

DEFINE_LOG_CATEGORY_STATIC(LogOpenStanceSaves, Log, All);

void UOpenStanceSaveSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	TearDownHandle = FWorldDelegates::OnWorldBeginTearDown.AddUObject(this, &UOpenStanceSaveSubsystem::OnWorldTearDown);
	LoadAll();
}

void UOpenStanceSaveSubsystem::Deinitialize()
{
	FWorldDelegates::OnWorldBeginTearDown.Remove(TearDownHandle);
	Super::Deinitialize();
}

UOpenStanceSaveSubsystem* UOpenStanceSaveSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	return GameInstance ? GameInstance->GetSubsystem<UOpenStanceSaveSubsystem>() : nullptr;
}

void UOpenStanceSaveSubsystem::LoadAll()
{
	Career = nullptr;
	SetActiveSlot(INDEX_NONE);
	PendingNewSlot = INDEX_NONE;
	bProfileReadOnly = false;

	UOpenStanceProfileSave* Loaded = nullptr;
	ProfileStatus = FOpenStanceSaveStore::Load(FOpenStanceSaveStore::ProfileSlot(), Loaded);
	if (ProfileStatus == EOpenStanceSaveStatus::Corrupt)
	{
		// Keep the damaged file for a look later, and carry on with a fresh profile that saves over it.
		TArray<uint8> Damaged;
		if (FOpenStanceSaveStore::ReadBytes(FOpenStanceSaveStore::ProfileSlot(), Damaged))
		{
			FOpenStanceSaveStore::WriteBytes(FOpenStanceSaveStore::ProfileSlot() + TEXT("_Damaged"), Damaged);
		}
	}
	// A newer build's profile is never overwritten: this session keeps its progress in memory only.
	bProfileReadOnly = ProfileStatus == EOpenStanceSaveStatus::NewerVersion;
	Profile = Loaded ? Loaded : NewObject<UOpenStanceProfileSave>(this);
	UE_LOG(LogOpenStanceSaves, Log, TEXT("Profile %s"), FOpenStanceSaveStore::StatusName(ProfileStatus));

	ImportLegacyFighter();
	if (Profile->LastCareerSlot != INDEX_NONE && !OpenCareer(Profile->LastCareerSlot))
	{
		UE_LOG(LogOpenStanceSaves, Log, TEXT("The last Career (slot %d) could not be opened"), Profile->LastCareerSlot + 1);
	}
}

void UOpenStanceSaveSubsystem::SetActiveSlot(int32 Index)
{
	ActiveSlot = Index;
	FOpenStanceSaveStore::SetActiveCareerSlot(Index);
}

bool UOpenStanceSaveSubsystem::SaveProfile()
{
	if (bProfileReadOnly || !Profile)
	{
		return false;
	}
	return FOpenStanceSaveStore::Save(*Profile, FOpenStanceSaveStore::ProfileSlot());
}

void UOpenStanceSaveSubsystem::ImportLegacyFighter()
{
	if (!Profile || Profile->bLegacyFighterImported || bProfileReadOnly)
	{
		return;
	}
	// Before the slots the creator kept one fighter in "CareerFighter": it becomes the first empty slot's Career. The old
	// file stays, so an older build still finds it.
	const FString Legacy = FOpenStanceSaveStore::GetSlotPrefix() + TEXT("CareerFighter");
	FString Name;
	FOpenStanceFighterAppearance Look;
	if (OpenStanceCreatedFighter::Load(Name, Look, *Legacy))
	{
		for (int32 Index = 0; Index < FOpenStanceSaveStore::CareerSlots; ++Index)
		{
			if (!FOpenStanceSaveStore::Exists(FOpenStanceSaveStore::CareerSlot(Index)))
			{
				UOpenStanceCareerSave* Imported = NewObject<UOpenStanceCareerSave>(this);
				Imported->StartNew(Name, Look);
				if (FOpenStanceSaveStore::Save(*Imported, FOpenStanceSaveStore::CareerSlot(Index)))
				{
					UE_LOG(LogOpenStanceSaves, Log, TEXT("Moved the created fighter %s into Career slot %d"), *Name, Index + 1);
					if (Profile->LastCareerSlot == INDEX_NONE)
					{
						Profile->LastCareerSlot = Index;
					}
				}
				break;
			}
		}
	}
	Profile->bLegacyFighterImported = true;
	SaveProfile();
}

bool UOpenStanceSaveSubsystem::IsFirstLaunch() const
{
	return Profile && !Profile->Onboarding.bFirstLaunchDone;
}

void UOpenStanceSaveSubsystem::MarkFirstLaunchDone(bool bSkippedLessonOne)
{
	if (Profile && !Profile->Onboarding.bFirstLaunchDone)
	{
		Profile->Onboarding.bFirstLaunchDone = true;
		Profile->Onboarding.bLessonOneSkipped = bSkippedLessonOne;
		SaveProfile();
	}
}

bool UOpenStanceSaveSubsystem::RecordLessonFinished(int32 Lesson)
{
	if (Profile && Profile->Training.FinishLesson(Lesson))
	{
		SaveProfile();
		return true;
	}
	return false;
}

bool UOpenStanceSaveSubsystem::RecordDrillGrade(FName Drill, EOpenStanceDrillGrade Grade)
{
	if (Profile && Profile->Training.RecordGrade(Drill, Grade))
	{
		SaveProfile();
		return true;
	}
	return false;
}

bool UOpenStanceSaveSubsystem::WorldUsedCheats(const UWorld* World)
{
	const UOpenStanceCombatDebugSubsystem* Debug = World ? World->GetSubsystem<UOpenStanceCombatDebugSubsystem>() : nullptr;
	return Debug && Debug->AreCheatsActive();
}

void UOpenStanceSaveSubsystem::OnWorldTearDown(UWorld* World)
{
	// The cheat flag lives with each level's match; it is remembered here so it outlasts travel back to the menu.
	if (World && World->GetGameInstance() == GetGameInstance() && WorldUsedCheats(World))
	{
		NoteCheatsUsed();
	}
}

void UOpenStanceSaveSubsystem::NoteCheatsUsed()
{
	if (!bCheatsUsed)
	{
		bCheatsUsed = true;
		UE_LOG(LogOpenStanceSaves, Display, TEXT("Test cheats were used: no achievement is recorded or reported until the game restarts"));
	}
}

bool UOpenStanceSaveSubsystem::AreAchievementsBlocked() const
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return bCheatsUsed || WorldUsedCheats(GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr);
#endif
}

bool UOpenStanceSaveSubsystem::ReportAchievement(FName Id)
{
	if (!Profile || Id.IsNone())
	{
		return false;
	}
	if (AreAchievementsBlocked())
	{
		UE_LOG(LogOpenStanceSaves, Display, TEXT("Achievement %s not recorded: test cheats are on"), *Id.ToString());
		return false;
	}
	if (!Profile->Achievements.Unlock(Id, FDateTime::UtcNow()))
	{
		return false;
	}
	// The development build records unlocks in the save; the platforms' achievement interfaces come with issue #36.
	UE_LOG(LogOpenStanceSaves, Display, TEXT("Achievement unlocked: %s"), *Id.ToString());
	SaveProfile();
	return true;
}

bool UOpenStanceSaveSubsystem::AddAchievementProgress(FName Id, int32 Amount, int32* OutValue)
{
	if (!Profile || Id.IsNone() || Amount <= 0 || AreAchievementsBlocked())
	{
		return false;
	}
	int32& Value = Profile->Achievements.Counters.FindOrAdd(Id);
	Value = static_cast<int32>(FMath::Min<int64>(static_cast<int64>(Value) + Amount, MAX_int32));
	if (OutValue)
	{
		*OutValue = Value;
	}
	SaveProfile();
	return true;
}

FOpenStanceCareerSlotInfo UOpenStanceSaveSubsystem::DescribeSlot(int32 Index) const
{
	FOpenStanceCareerSlotInfo Info;
	if (Index < 0 || Index >= FOpenStanceSaveStore::CareerSlots)
	{
		return Info;
	}
	const UOpenStanceCareerSave* Saved = Index == ActiveSlot ? Career.Get() : nullptr;
	if (Saved)
	{
		Info.Status = EOpenStanceSaveStatus::Loaded;
	}
	else
	{
		UOpenStanceCareerSave* Read = nullptr;
		Info.Status = FOpenStanceSaveStore::Load(FOpenStanceSaveStore::CareerSlot(Index), Read);
		Saved = Read;
	}
	if (Saved)
	{
		Info.Name = Saved->Fighter.Name;
		Info.Detail = Saved->Describe();
		Info.SavedUtc = Saved->SavedUtc;
	}
	return Info;
}

bool UOpenStanceSaveSubsystem::OpenCareer(int32 Index)
{
	if (Index < 0 || Index >= FOpenStanceSaveStore::CareerSlots)
	{
		return false;
	}
	UOpenStanceCareerSave* Loaded = nullptr;
	const EOpenStanceSaveStatus Status = FOpenStanceSaveStore::Load(FOpenStanceSaveStore::CareerSlot(Index), Loaded);
	if (!Loaded)
	{
		return false;
	}
	Career = Loaded;
	SetActiveSlot(Index);
	PendingNewSlot = INDEX_NONE;
	UE_LOG(LogOpenStanceSaves, Log, TEXT("Career slot %d %s: %s, %s"), Index + 1, FOpenStanceSaveStore::StatusName(Status), *Career->Fighter.Name,
		*Career->Describe());
	if (Status == EOpenStanceSaveStatus::Recovered)
	{
		SaveCareer(EOpenStanceAutosave::FighterChanged);   // the backup becomes the slot again
	}
	if (Profile && Profile->LastCareerSlot != Index)
	{
		Profile->LastCareerSlot = Index;
		SaveProfile();
	}
	return true;
}

UOpenStanceCareerSave* UOpenStanceSaveSubsystem::StartCareer(int32 Index, const FString& Name, const FOpenStanceFighterAppearance& Look)
{
	if (Index < 0 || Index >= FOpenStanceSaveStore::CareerSlots)
	{
		return nullptr;
	}
	UOpenStanceCareerSave* Started = NewObject<UOpenStanceCareerSave>(this);
	Started->StartNew(Name, Look);
	// Over a damaged file or an old Career the player chose to replace: no backup of what was there.
	FOpenStanceSaveStore::Delete(FOpenStanceSaveStore::CareerSlot(Index));
	Career = Started;
	SetActiveSlot(Index);
	PendingNewSlot = INDEX_NONE;
	if (!SaveCareer(EOpenStanceAutosave::NewCareer))
	{
		return nullptr;
	}
	if (Profile)
	{
		Profile->LastCareerSlot = Index;
		SaveProfile();
	}
	return Started;
}

bool UOpenStanceSaveSubsystem::DeleteCareer(int32 Index)
{
	if (Index < 0 || Index >= FOpenStanceSaveStore::CareerSlots)
	{
		return false;
	}
	if (Index == ActiveSlot)
	{
		Career = nullptr;
		SetActiveSlot(INDEX_NONE);
	}
	if (Profile && Profile->LastCareerSlot == Index)
	{
		Profile->LastCareerSlot = INDEX_NONE;
		SaveProfile();
	}
	const bool bDeleted = FOpenStanceSaveStore::Delete(FOpenStanceSaveStore::CareerSlot(Index));
	UE_LOG(LogOpenStanceSaves, Log, TEXT("Deleted Career slot %d: %s"), Index + 1, bDeleted ? TEXT("ok") : TEXT("FAILED"));
	return bDeleted;
}

bool UOpenStanceSaveSubsystem::SaveCareer(EOpenStanceAutosave Reason)
{
	if (!Career || ActiveSlot == INDEX_NONE)
	{
		return false;
	}
	Career->Sanitize();
	return FOpenStanceSaveStore::Save(*Career, FOpenStanceSaveStore::CareerSlot(ActiveSlot));
}

bool UOpenStanceSaveSubsystem::SaveCreatedFighter(const FString& Name, const FOpenStanceFighterAppearance& Look)
{
	if (Career && PendingNewSlot == INDEX_NONE)
	{
		// The sex and body type are the Career's for good (GDD 5.4.2); the style changes once a season, at its start (5.4.3).
		FOpenStanceFighterAppearance Kept = Look;
		Kept.Sex = Career->Fighter.Look.Sex;
		Kept.BodyType = Career->Fighter.Look.BodyType;
		if (Kept.Style != Career->Fighter.Look.Style)
		{
			if (CanChangeStyle())
			{
				Career->Career.bStyleChangedThisSeason = true;
				UE_LOG(LogOpenStanceSaves, Log, TEXT("%s changes style for season %d"), *Career->Fighter.Name, Career->Career.Season);
			}
			else
			{
				Kept.Style = Career->Fighter.Look.Style;
			}
		}
		OpenStanceCreatedFighter::Clamp(Kept);
		const FString Clean = OpenStanceCreatedFighter::CleanName(Name);
		if (!Clean.IsEmpty())
		{
			Career->Fighter.Name = Clean;
		}
		Career->Fighter.Look = Kept;
		return SaveCareer(EOpenStanceAutosave::FighterChanged);
	}
	int32 Slot = PendingNewSlot;
	for (int32 Index = 0; Slot == INDEX_NONE && Index < FOpenStanceSaveStore::CareerSlots; ++Index)
	{
		if (!FOpenStanceSaveStore::Exists(FOpenStanceSaveStore::CareerSlot(Index)))
		{
			Slot = Index;
		}
	}
	if (Slot == INDEX_NONE)
	{
		UE_LOG(LogOpenStanceSaves, Warning, TEXT("No Career slot is free for %s: open or delete one first"), *Name);
		return false;
	}
	return StartCareer(Slot, Name, Look) != nullptr;
}

bool UOpenStanceSaveSubsystem::CanChangeStyle() const
{
	return Career && Career->Career.Week == 1 && !Career->Career.bStyleChangedThisSeason;
}

int32 UOpenStanceSaveSubsystem::AddCareerXP(int32 XP)
{
	if (!Career || XP <= 0)
	{
		return 0;
	}
	using namespace OpenStanceProgression;
	FOpenStanceCareerProgress& Progress = Career->Progress;
	const int32 Before = LevelForXP(Progress.TotalXP);
	Progress.TotalXP = FMath::Min(Progress.TotalXP + XP, TotalXPForLevel(LevelCap));
	Progress.Level = LevelForXP(Progress.TotalXP);
	const int32 Gained = FMath::Max(0, Progress.Level - Before);
	Progress.UnspentPoints += PointsPerLevel * Gained;
	SaveCareer(EOpenStanceAutosave::EventFinished);
	return Gained;
}

bool UOpenStanceSaveSubsystem::StartCareerSeason()
{
	if (!Career)
	{
		return false;
	}
	++Career->Career.Season;
	Career->Career.Week = 1;
	Career->Career.bStyleChangedThisSeason = false;
	return SaveCareer(EOpenStanceAutosave::WeekEnded);
}

bool UOpenStanceSaveSubsystem::RecordCareerEvent(const FOpenStanceCareerEventResult& Result)
{
	if (!Career)
	{
		return false;
	}
	FOpenStanceCareerEventResult& Added = Career->Career.History.Add_GetRef(Result);
	Added.Season = Career->Career.Season;
	Added.Week = Career->Career.Week;
	Career->Career.RankingPoints += FMath::Max(0, Result.RankingPoints);
	return SaveCareer(EOpenStanceAutosave::EventFinished);
}

bool UOpenStanceSaveSubsystem::EndCareerWeek()
{
	if (!Career)
	{
		return false;
	}
	++Career->Career.Week;
	return SaveCareer(EOpenStanceAutosave::WeekEnded);
}
