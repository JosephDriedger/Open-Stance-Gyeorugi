#include "Save/OpenStanceSaveData.h"

#include "Kismet/GameplayStatics.h"
#include "Menu/OpenStanceCreatedFighter.h"
#include "Menu/OpenStanceMenuContent.h"
#include "Misc/Crc.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

DEFINE_LOG_CATEGORY_STATIC(LogOpenStanceSave, Log, All);

// --- the data -----------------------------------------------------------------------------------------------------------

bool FOpenStanceTrainingProgress::AreAllLessonsFinished() const
{
	for (int32 Lesson = 1; Lesson <= LessonCount; ++Lesson)
	{
		if (!IsLessonFinished(Lesson))
		{
			return false;
		}
	}
	return true;
}

bool FOpenStanceTrainingProgress::FinishLesson(int32 Lesson)
{
	if (Lesson < 1 || Lesson > LessonCount || IsLessonFinished(Lesson))
	{
		return false;
	}
	LessonsFinished.Add(Lesson);
	LessonsFinished.Sort();
	return true;
}

bool FOpenStanceTrainingProgress::RecordGrade(FName Drill, EOpenStanceDrillGrade Grade)
{
	if (Drill.IsNone() || Grade == EOpenStanceDrillGrade::None || Grade <= GetBestGrade(Drill))
	{
		return false;
	}
	BestGrades.Add(Drill, Grade);
	return true;
}

EOpenStanceDrillGrade FOpenStanceTrainingProgress::GetBestGrade(FName Drill) const
{
	const EOpenStanceDrillGrade* Grade = BestGrades.Find(Drill);
	return Grade ? *Grade : EOpenStanceDrillGrade::None;
}

bool FOpenStanceAchievementProgress::IsUnlocked(FName Id) const
{
	return Unlocked.ContainsByPredicate([Id](const FOpenStanceAchievementUnlock& Unlock) { return Unlock.Id == Id; });
}

bool FOpenStanceAchievementProgress::Unlock(FName Id, const FDateTime& WhenUtc)
{
	if (Id.IsNone() || IsUnlocked(Id))
	{
		return false;
	}
	Unlocked.Add({ Id, WhenUtc });
	return true;
}

void UOpenStanceProfileSave::Sanitize()
{
	Training.LessonsFinished.RemoveAll([](int32 Lesson) { return Lesson < 1 || Lesson > FOpenStanceTrainingProgress::LessonCount; });
	Training.LessonsFinished.Sort();
	for (int32 Index = Training.LessonsFinished.Num() - 1; Index > 0; --Index)
	{
		if (Training.LessonsFinished[Index] == Training.LessonsFinished[Index - 1])
		{
			Training.LessonsFinished.RemoveAt(Index);
		}
	}
	for (auto It = Training.BestGrades.CreateIterator(); It; ++It)
	{
		if (It.Key().IsNone() || It.Value() == EOpenStanceDrillGrade::None || It.Value() > EOpenStanceDrillGrade::S)
		{
			It.RemoveCurrent();
		}
	}
	TSet<FName> Seen;
	Achievements.Unlocked.RemoveAll([&Seen](const FOpenStanceAchievementUnlock& Unlock)
	{
		bool bAlready = false;
		Seen.Add(Unlock.Id, &bAlready);
		return Unlock.Id.IsNone() || bAlready;
	});
	for (auto It = Achievements.Counters.CreateIterator(); It; ++It)
	{
		It.Value() = FMath::Max(0, It.Value());
	}
	if (LastCareerSlot < INDEX_NONE || LastCareerSlot >= FOpenStanceSaveStore::CareerSlots)
	{
		LastCareerSlot = INDEX_NONE;
	}
	// A bracket that does not hold together (fighters off the roster, pairings that do not follow the results) is dropped.
	OpenStanceTournament::Sanitize(Tournament, OpenStanceMenuContent::GetRoster().Num());
}

void UOpenStanceCareerSave::StartNew(const FString& Name, const FOpenStanceFighterAppearance& Look)
{
	Fighter = FOpenStanceCareerFighter();
	Fighter.Name = Name;
	Fighter.Look = Look;
	Progress = FOpenStanceCareerProgress();
	Career = FOpenStanceCareerState();
	CreatedUtc = FDateTime::UtcNow();
	Sanitize();
}

FOpenStanceAttributeSet UOpenStanceCareerSave::GetRatings() const
{
	return OpenStanceProgression::Ratings(Fighter.Look.BodyType, Fighter.Look.Style, Progress.Earned);
}

FString UOpenStanceCareerSave::Describe() const
{
	return FString::Printf(TEXT("%s · Level %d · Season %d, Week %d"), OpenStanceProgression::RankName(Progress.Rank), Progress.Level, Career.Season,
		Career.Week);
}

void UOpenStanceCareerSave::Sanitize()
{
	using namespace OpenStanceProgression;
	Fighter.Name = OpenStanceCreatedFighter::CleanName(Fighter.Name);
	if (Fighter.Name.IsEmpty())
	{
		Fighter.Name = TEXT("Fighter");
	}
	// Body type, style, stance, guard and nation in range too (Clamp).
	OpenStanceCreatedFighter::Clamp(Fighter.Look);

	Progress.TotalXP = FMath::Clamp(Progress.TotalXP, 0, TotalXPForLevel(LevelCap));
	Progress.Level = LevelForXP(Progress.TotalXP);
	if (Progress.Rank > EOpenStanceRank::ThirdDan)
	{
		Progress.Rank = EOpenStanceRank::ThirdDan;
	}
	// Points over an attribute's cap cannot be spent there; they go back to the unspent pool.
	const FOpenStanceAttributeSet Mods = Modifiers(Fighter.Look.BodyType, Fighter.Look.Style);
	const FOpenStanceAttributeSet Cap = Caps(Fighter.Look.BodyType, Fighter.Look.Style);
	for (int32 Index = 0; Index < FOpenStanceAttributeSet::Num; ++Index)
	{
		const EOpenStanceAttribute Attribute = static_cast<EOpenStanceAttribute>(Index);
		const int32 Room = FMath::Max(0, Cap[Attribute] - (CareerStart + Mods[Attribute]));
		const int32 Kept = FMath::Clamp(Progress.Earned[Attribute], 0, Room);
		Progress.UnspentPoints += FMath::Max(0, Progress.Earned[Attribute] - Kept);
		Progress.Earned[Attribute] = Kept;
	}
	Progress.UnspentPoints = FMath::Max(0, Progress.UnspentPoints);
	Progress.LearnedTechniques.RemoveAll([](const FName& Id) { return Id.IsNone(); });

	Career.Season = FMath::Max(1, Career.Season);
	Career.Week = FMath::Max(1, Career.Week);
	Career.RankingPoints = FMath::Max(0, Career.RankingPoints);
	Career.Readiness = FMath::Clamp(Career.Readiness, 0, 100);
	for (FOpenStanceCareerWeek& Week : Career.Calendar)
	{
		Week.Week = FMath::Max(1, Week.Week);
		Week.EventTier = FMath::Clamp(Week.EventTier, 0, 6);
		if (Week.Kind > EOpenStanceCareerWeekKind::Event)
		{
			Week.Kind = EOpenStanceCareerWeekKind::Training;
		}
	}
}

// --- the store ----------------------------------------------------------------------------------------------------------

namespace
{
	/** "OSSV" in the file's first four bytes. */
	constexpr uint32 Magic = 0x5653534F;
	constexpr uint32 EnvelopeVersion = 1;
	constexpr int32 HeaderBytes = 6 * sizeof(uint32);

	struct FHeader
	{
		uint32 Magic = 0;
		uint32 Envelope = 0;
		uint32 Kind = 0;
		uint32 Schema = 0;
		uint32 PayloadSize = 0;
		uint32 PayloadCrc = 0;
	};

	bool ReadHeader(const TArray<uint8>& Bytes, FHeader& Out)
	{
		if (Bytes.Num() < HeaderBytes)
		{
			return false;
		}
		FMemoryReader Reader(Bytes);
		Reader << Out.Magic << Out.Envelope << Out.Kind << Out.Schema << Out.PayloadSize << Out.PayloadCrc;
		return !Reader.IsError() && Out.Magic == Magic && Out.Envelope == EnvelopeVersion
			&& static_cast<int64>(Out.PayloadSize) == static_cast<int64>(Bytes.Num()) - HeaderBytes
			&& FCrc::MemCrc32(Bytes.GetData() + HeaderBytes, Out.PayloadSize) == Out.PayloadCrc;
	}

	FString& Prefix()
	{
		static FString Value;
		return Value;
	}

	constexpr int32 UserIndex = 0;
}

FString FOpenStanceSaveStore::ProfileSlot()
{
	return Prefix() + TEXT("OpenStance_Profile");
}

FString FOpenStanceSaveStore::CareerSlot(int32 Index)
{
	return Prefix() + FString::Printf(TEXT("OpenStance_Career%d"), FMath::Clamp(Index, 0, CareerSlots - 1) + 1);
}

FString FOpenStanceSaveStore::BackupOf(const FString& Slot)
{
	return Slot + TEXT("_Backup");
}

void FOpenStanceSaveStore::SetSlotPrefix(const FString& InPrefix)
{
	Prefix() = InPrefix;
}

const FString& FOpenStanceSaveStore::GetSlotPrefix()
{
	return Prefix();
}

namespace
{
	int32& ActiveCareerSlot()
	{
		static int32 Value = INDEX_NONE;
		return Value;
	}
}

int32 FOpenStanceSaveStore::GetActiveCareerSlot()
{
	return ActiveCareerSlot();
}

void FOpenStanceSaveStore::SetActiveCareerSlot(int32 Index)
{
	ActiveCareerSlot() = Index >= 0 && Index < CareerSlots ? Index : INDEX_NONE;
}

const TCHAR* FOpenStanceSaveStore::StatusName(EOpenStanceSaveStatus Status)
{
	switch (Status)
	{
	case EOpenStanceSaveStatus::Loaded: return TEXT("loaded");
	case EOpenStanceSaveStatus::Missing: return TEXT("missing");
	case EOpenStanceSaveStatus::Recovered: return TEXT("recovered from the backup");
	case EOpenStanceSaveStatus::Corrupt: return TEXT("damaged");
	default: return TEXT("made by a newer version");
	}
}

bool FOpenStanceSaveStore::Encode(UOpenStanceVersionedSave& Save, TArray<uint8>& OutBytes, int32 WriteSchema)
{
	Save.SchemaVersion = WriteSchema >= 0 ? WriteSchema : Save.GetCurrentSchema();
	Save.SavedUtc = FDateTime::UtcNow();
	TArray<uint8> Payload;
	if (!UGameplayStatics::SaveGameToMemory(&Save, Payload) || Payload.IsEmpty())
	{
		return false;
	}
	FHeader Header;
	Header.Magic = Magic;
	Header.Envelope = EnvelopeVersion;
	Header.Kind = Save.GetKind();
	Header.Schema = static_cast<uint32>(Save.SchemaVersion);
	Header.PayloadSize = static_cast<uint32>(Payload.Num());
	Header.PayloadCrc = FCrc::MemCrc32(Payload.GetData(), Payload.Num());
	OutBytes.Reset(HeaderBytes + Payload.Num());
	FMemoryWriter Writer(OutBytes);
	Writer << Header.Magic << Header.Envelope << Header.Kind << Header.Schema << Header.PayloadSize << Header.PayloadCrc;
	OutBytes.Append(Payload);
	return true;
}

EOpenStanceSaveStatus FOpenStanceSaveStore::Decode(const TArray<uint8>& Bytes, TSubclassOf<UOpenStanceVersionedSave> Class, UOpenStanceVersionedSave*& Out,
	bool* bOutMigrated)
{
	Out = nullptr;
	if (bOutMigrated)
	{
		*bOutMigrated = false;
	}
	const UOpenStanceVersionedSave* Default = Class ? Class->GetDefaultObject<UOpenStanceVersionedSave>() : nullptr;
	FHeader Header;
	if (!Default || !ReadHeader(Bytes, Header) || Header.Kind != Default->GetKind())
	{
		return EOpenStanceSaveStatus::Corrupt;
	}
	if (static_cast<int32>(Header.Schema) > Default->GetCurrentSchema())
	{
		return EOpenStanceSaveStatus::NewerVersion;
	}
	const TArray<uint8> Payload(Bytes.GetData() + HeaderBytes, Header.PayloadSize);
	UOpenStanceVersionedSave* Loaded = Cast<UOpenStanceVersionedSave>(UGameplayStatics::LoadGameFromMemory(Payload));
	if (!Loaded || !Loaded->IsA(Class))
	{
		return EOpenStanceSaveStatus::Corrupt;
	}
	// Step by step from the schema it was written with: each step fills what the next schema added.
	for (int32 Schema = Loaded->SchemaVersion; Schema < Loaded->GetCurrentSchema(); ++Schema)
	{
		Loaded->Migrate(Schema);
		if (bOutMigrated)
		{
			*bOutMigrated = true;
		}
	}
	Loaded->SchemaVersion = Loaded->GetCurrentSchema();
	Loaded->Sanitize();
	Out = Loaded;
	return EOpenStanceSaveStatus::Loaded;
}

bool FOpenStanceSaveStore::Save(UOpenStanceVersionedSave& SaveObject, const FString& Slot)
{
	TArray<uint8> Bytes;
	if (!Encode(SaveObject, Bytes))
	{
		UE_LOG(LogOpenStanceSave, Warning, TEXT("Could not encode %s"), *Slot);
		return false;
	}
	// The previous file becomes the backup, but only a good one: a damaged file never replaces a good backup.
	TArray<uint8> Previous;
	FHeader Header;
	if (ReadBytes(Slot, Previous) && ReadHeader(Previous, Header) && Header.Kind == SaveObject.GetKind())
	{
		WriteBytes(BackupOf(Slot), Previous);
	}
	const bool bSaved = WriteBytes(Slot, Bytes);
	UE_LOG(LogOpenStanceSave, Log, TEXT("Saved %s (%d bytes, schema %d): %s"), *Slot, Bytes.Num(), SaveObject.SchemaVersion, bSaved ? TEXT("ok") : TEXT("FAILED"));
	return bSaved;
}

EOpenStanceSaveStatus FOpenStanceSaveStore::Load(const FString& Slot, TSubclassOf<UOpenStanceVersionedSave> Class, UOpenStanceVersionedSave*& Out,
	bool* bOutMigrated)
{
	Out = nullptr;
	TArray<uint8> Bytes;
	const bool bHasMain = ReadBytes(Slot, Bytes);
	EOpenStanceSaveStatus Status = bHasMain ? Decode(Bytes, Class, Out, bOutMigrated) : EOpenStanceSaveStatus::Missing;
	if (Status == EOpenStanceSaveStatus::Loaded || Status == EOpenStanceSaveStatus::NewerVersion)
	{
		return Status;
	}
	// Missing or damaged: the last good copy, if there is one.
	TArray<uint8> Backup;
	if (ReadBytes(BackupOf(Slot), Backup) && Decode(Backup, Class, Out, bOutMigrated) == EOpenStanceSaveStatus::Loaded)
	{
		UE_LOG(LogOpenStanceSave, Warning, TEXT("%s was %s: loaded its backup"), *Slot, StatusName(Status));
		return EOpenStanceSaveStatus::Recovered;
	}
	if (Status == EOpenStanceSaveStatus::Corrupt)
	{
		UE_LOG(LogOpenStanceSave, Warning, TEXT("%s is damaged and has no usable backup"), *Slot);
	}
	return Status;
}

bool FOpenStanceSaveStore::Exists(const FString& Slot)
{
	return UGameplayStatics::DoesSaveGameExist(Slot, UserIndex) || UGameplayStatics::DoesSaveGameExist(BackupOf(Slot), UserIndex);
}

bool FOpenStanceSaveStore::Delete(const FString& Slot)
{
	UGameplayStatics::DeleteGameInSlot(BackupOf(Slot), UserIndex);
	UGameplayStatics::DeleteGameInSlot(Slot, UserIndex);
	return !Exists(Slot);
}

bool FOpenStanceSaveStore::ReadBytes(const FString& Slot, TArray<uint8>& OutBytes)
{
	OutBytes.Reset();
	return UGameplayStatics::DoesSaveGameExist(Slot, UserIndex) && UGameplayStatics::LoadDataFromSlot(OutBytes, Slot, UserIndex);
}

bool FOpenStanceSaveStore::WriteBytes(const FString& Slot, const TArray<uint8>& Bytes)
{
	return UGameplayStatics::SaveDataToSlot(Bytes, Slot, UserIndex);
}
