#include "Career/OpenStanceProgression.h"
#include "Engine/GameInstance.h"
#include "Kismet/GameplayStatics.h"
#include "Menu/OpenStanceCreatedFighter.h"
#include "Menu/OpenStanceMenuContent.h"
#include "Misc/AutomationTest.h"
#include "Save/OpenStanceSaveData.h"
#include "Save/OpenStanceSaveSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/**
	 * Every save a test makes goes behind its own prefix, so the player's saves are never touched, and is removed before and
	 * after. Restores the open Career slot the game had.
	 */
	struct FTestSaves
	{
		FString OldPrefix;
		int32 OldActive;

		explicit FTestSaves(const FString& Prefix)
			: OldPrefix(FOpenStanceSaveStore::GetSlotPrefix()), OldActive(FOpenStanceSaveStore::GetActiveCareerSlot())
		{
			FOpenStanceSaveStore::SetSlotPrefix(Prefix);
			Clear();
		}

		~FTestSaves()
		{
			Clear();
			FOpenStanceSaveStore::SetSlotPrefix(OldPrefix);
			FOpenStanceSaveStore::SetActiveCareerSlot(OldActive);
		}

		static void Clear()
		{
			FOpenStanceSaveStore::Delete(FOpenStanceSaveStore::ProfileSlot());
			UGameplayStatics::DeleteGameInSlot(FOpenStanceSaveStore::ProfileSlot() + TEXT("_Damaged"), 0);
			UGameplayStatics::DeleteGameInSlot(FOpenStanceSaveStore::GetSlotPrefix() + TEXT("CareerFighter"), 0);
			for (int32 Index = 0; Index < FOpenStanceSaveStore::CareerSlots; ++Index)
			{
				FOpenStanceSaveStore::Delete(FOpenStanceSaveStore::CareerSlot(Index));
			}
		}
	};

	/** A subsystem for a test: inside a game instance of its own, as the game's is (and with no world, so no match cheats). */
	UOpenStanceSaveSubsystem* MakeSaves()
	{
		return NewObject<UOpenStanceSaveSubsystem>(NewObject<UGameInstance>());
	}

	/** A game session's saves: a fresh subsystem that loads what is on disk, as a restart does. */
	UOpenStanceSaveSubsystem* Reopen()
	{
		UOpenStanceSaveSubsystem* Saves = MakeSaves();
		Saves->LoadAll();
		return Saves;
	}

	FOpenStanceFighterAppearance MakeLook(EOpenStanceBodyType BodyType, EOpenStanceFightingStyle Style, int32 Variant)
	{
		FOpenStanceFighterAppearance Look;
		Look.Sex = Variant % 2 ? EOpenStanceSex::Female : EOpenStanceSex::Male;
		Look.BodyType = BodyType;
		Look.Style = Style;
		Look.FaceIndex = Variant % 3;
		Look.SkinIndex = Variant % FMath::Max(1, OpenStanceCreatedFighter::GetSkins().Num());
		Look.HairStyleIndex = Variant % FMath::Max(1, OpenStanceCreatedFighter::GetHairStyles().Num());
		Look.RightEyeIndex = Variant % 3 == 2 ? (Look.EyeIndex + 1) % FMath::Max(2, OpenStanceCreatedFighter::GetEyeColours().Num()) : INDEX_NONE;
		Look.CountryCode = OpenStanceMenuContent::GetNations()[(Variant * 7) % OpenStanceMenuContent::GetNations().Num()].Code;
		OpenStanceCreatedFighter::Clamp(Look);
		return Look;
	}

	bool SameLook(const FOpenStanceFighterAppearance& A, const FOpenStanceFighterAppearance& B)
	{
		return A.Sex == B.Sex && A.BodyType == B.BodyType && A.Style == B.Style && A.FaceIndex == B.FaceIndex && A.SkinIndex == B.SkinIndex
			&& A.HairStyleIndex == B.HairStyleIndex && A.HairIndex == B.HairIndex && A.EyeIndex == B.EyeIndex && A.RightEyeIndex == B.RightEyeIndex
			&& A.CountryCode == B.CountryCode && A.LeadLeg == B.LeadLeg && A.StartingGuard == B.StartingGuard;
	}

	const EOpenStanceBodyType BodyTypes[] = { EOpenStanceBodyType::Compact, EOpenStanceBodyType::LeanTall, EOpenStanceBodyType::Stocky,
		EOpenStanceBodyType::Tall, EOpenStanceBodyType::Medium };
	const EOpenStanceFightingStyle Styles[] = { EOpenStanceFightingStyle::Counter, EOpenStanceFightingStyle::Kicker, EOpenStanceFightingStyle::Pressure,
		EOpenStanceFightingStyle::AllRounder, EOpenStanceFightingStyle::CutKicker };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceProgressionTest, "OpenStance.Save.Progression", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceProgressionTest::RunTest(const FString& Parameters)
{
	using namespace OpenStanceProgression;

	// GDD 5.2: 250 + 75 L to the next level; the table's totals; cap 40.
	TestEqual(TEXT("level 1 to 2"), XPToNextLevel(1), 325);
	TestEqual(TEXT("level 5 to 6"), XPToNextLevel(5), 625);
	TestEqual(TEXT("level 20 to 21"), XPToNextLevel(20), 1750);
	TestEqual(TEXT("nothing past the cap"), XPToNextLevel(40), 0);
	const TPair<int32, int32> Totals[] = { { 2, 325 }, { 5, 1750 }, { 10, 5625 }, { 20, 19000 }, { 30, 39875 }, { 40, 68250 } };
	for (const TPair<int32, int32>& Row : Totals)
	{
		TestEqual(FString::Printf(TEXT("total XP for level %d"), Row.Key), TotalXPForLevel(Row.Key), Row.Value);
		TestEqual(FString::Printf(TEXT("level %d at its XP"), Row.Key), LevelForXP(Row.Value), Row.Key);
		TestEqual(FString::Printf(TEXT("level %d one XP short"), Row.Key), LevelForXP(Row.Value - 1), Row.Key - 1);
	}
	TestEqual(TEXT("never past 40"), LevelForXP(10000000), 40);

	// GDD 5.3 level gates.
	TestEqual(TEXT("yellow at 4"), LevelGate(EOpenStanceRank::Yellow), 4);
	TestEqual(TEXT("blue at 14"), LevelGate(EOpenStanceRank::Blue), 14);
	TestEqual(TEXT("1st dan at 28"), LevelGate(EOpenStanceRank::FirstDan), 28);
	TestEqual(TEXT("3rd dan at 40"), LevelGate(EOpenStanceRank::ThirdDan), 40);

	// GDD 5.4.1: every build and style starts at OVR 64 and caps average 99; no attribute starts under the floor.
	for (const EOpenStanceBodyType BodyType : BodyTypes)
	{
		for (const EOpenStanceFightingStyle Style : Styles)
		{
			const FString What = FString::Printf(TEXT("body %d style %d"), static_cast<int32>(BodyType), static_cast<int32>(Style));
			TestEqual(What + TEXT(": the modifiers sum to zero"), Modifiers(BodyType, Style).Sum(), 0);
			TestEqual(What + TEXT(": starts at OVR 64"), Overall(StartingRatings(BodyType, Style)), 64);
			TestEqual(What + TEXT(": caps average 99"), Caps(BodyType, Style).Sum(), 99 * FOpenStanceAttributeSet::Num);
			TestEqual(What + TEXT(": every cap reached is OVR 99"), Overall(Ratings(BodyType, Style, FOpenStanceAttributeSet::Uniform(1000))), 99);
		}
	}
	// GDD 5.4.1's example: a lean tall head-kick specialist.
	const FOpenStanceAttributeSet Cap = Caps(EOpenStanceBodyType::LeanTall, EOpenStanceFightingStyle::Kicker);
	TestEqual(TEXT("Flexibility caps at 108"), Cap.Flexibility, 108);
	TestEqual(TEXT("Technique caps at 101"), Cap.Technique, 101);
	TestEqual(TEXT("Power caps at 94"), Cap.Power, 94);
	TestEqual(TEXT("Stamina caps at 92"), Cap.Stamina, 92);
	// GDD 5.4.2: a Compact body is Speed +4, Flexibility -4.
	const FOpenStanceAttributeSet Compact = StartingRatings(EOpenStanceBodyType::Compact, EOpenStanceFightingStyle::Pressure);
	TestEqual(TEXT("compact pressure Speed"), Compact.Speed, 68);
	TestEqual(TEXT("compact pressure Flexibility"), Compact.Flexibility, 56);

	// GDD 5.4.3: the All-Rounder has no modifiers; the Cut-Kick Blocker is Speed +3, Composure +2, Power -2, Flexibility -3.
	const FOpenStanceAttributeSet Body = Modifiers(EOpenStanceBodyType::Medium, EOpenStanceFightingStyle::AllRounder);
	const FOpenStanceAttributeSet Cut = Modifiers(EOpenStanceBodyType::Medium, EOpenStanceFightingStyle::CutKicker);
	TestTrue(TEXT("a medium all-rounder has no modifiers"), Body.Sum() == 0 && Body.Power == 0 && Body.Speed == 0 && Body.Flexibility == 0);
	TestTrue(TEXT("cut-kick blocker modifiers"), Cut.Speed - Body.Speed == 3 && Cut.Composure - Body.Composure == 2 && Cut.Power - Body.Power == -2
		&& Cut.Flexibility - Body.Flexibility == -3 && Cut.Stamina == Body.Stamina);

	// GDD 5.1 match XP: 300 a win scaled 1.0-2.0 by tier, 150 a loss, 50 a round won, 10 a distinct scoring technique up to
	// 100, and 50 for a match without gam-jeom.
	TestEqual(TEXT("a clean tier 1 win, 2 rounds, 3 techniques"), MatchXP(true, 1, 2, 3, 0).Total(), 300 + 100 + 30 + 50);
	TestEqual(TEXT("a tier 6 win"), MatchXP(true, 6, 0, 0, 1).Result, 600);
	TestEqual(TEXT("a tier 3 win"), MatchXP(true, 3, 0, 0, 1).Result, 420);
	TestEqual(TEXT("a loss is 150 at any tier"), MatchXP(false, 5, 0, 0, 1).Result, 150);
	TestEqual(TEXT("variety caps at 100"), MatchXP(false, 1, 1, 14, 0).Variety, 100);
	TestEqual(TEXT("a gam-jeom loses the clean bonus"), MatchXP(false, 1, 1, 2, 1).Total(), 150 + 50 + 20);
	return true;
}

/**
 * The Career's fighter rules (GDD 5.4.2, 5.4.3, 7.8): the creator's changes to an open Career keep its sex and body type;
 * the style changes once a season at its start, moving the modifiers and keeping the points earned; the name is cleaned;
 * XP raises the level and gives 2 points a level; all of it saves.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceCareerFighterRulesTest, "OpenStance.Save.CareerFighterRules", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceCareerFighterRulesTest::RunTest(const FString& Parameters)
{
	using namespace OpenStanceProgression;
	const FTestSaves Guard(TEXT("Test_CareerRules_"));
	UOpenStanceSaveSubsystem* Saves = Reopen();
	FOpenStanceFighterAppearance Look = MakeLook(EOpenStanceBodyType::Medium, EOpenStanceFightingStyle::AllRounder, 0);
	UOpenStanceCareerSave* Career = Saves->StartCareer(0, TEXT("Ji-ho Park"), Look);
	if (!TestNotNull(TEXT("a Career"), Career))
	{
		return false;
	}
	Career->Progress.Earned.Power = 4;
	Career->Progress.Earned.Speed = 2;
	TestTrue(TEXT("the style may change in week 1"), Saves->CanChangeStyle());

	// Sex and body type stay; the first style change of the season goes through; the name is cleaned.
	FOpenStanceFighterAppearance Changed = Look;
	Changed.Sex = EOpenStanceSex::Female;
	Changed.BodyType = EOpenStanceBodyType::Tall;
	Changed.Style = EOpenStanceFightingStyle::Counter;
	Changed.HairIndex = 3;
	Changed.LeadLeg = EOpenStanceStance::LeftLead;
	TestTrue(TEXT("the creator's changes save"), Saves->SaveCreatedFighter(TEXT("  Ji-ho   Park2! "), Changed));
	TestEqual(TEXT("sex is fixed"), static_cast<int32>(Career->Fighter.Look.Sex), static_cast<int32>(Look.Sex));
	TestEqual(TEXT("body type is fixed"), static_cast<int32>(Career->Fighter.Look.BodyType), static_cast<int32>(Look.BodyType));
	TestEqual(TEXT("the style changed"), static_cast<int32>(Career->Fighter.Look.Style), static_cast<int32>(EOpenStanceFightingStyle::Counter));
	TestTrue(TEXT("the look and defaults changed"), Career->Fighter.Look.HairIndex == 3 && Career->Fighter.Look.LeadLeg == EOpenStanceStance::LeftLead);
	TestEqual(TEXT("the name is cleaned"), Career->Fighter.Name, FString(TEXT("Ji-ho Park")));
	TestTrue(TEXT("earned points stay"), Career->Progress.Earned.Power == 4 && Career->Progress.Earned.Speed == 2);
	TestEqual(TEXT("the new style's modifiers apply to them"), Career->GetRatings().Composure,
		Ratings(Look.BodyType, EOpenStanceFightingStyle::Counter, Career->Progress.Earned).Composure);
	TestFalse(TEXT("once a season"), Saves->CanChangeStyle());

	// A second change in the same season is refused; the rest of the save goes through.
	Changed.Style = EOpenStanceFightingStyle::Pressure;
	Changed.HairIndex = 1;
	TestTrue(TEXT("saves again"), Saves->SaveCreatedFighter(TEXT("Ji-ho Park"), Changed));
	TestEqual(TEXT("the style stays"), static_cast<int32>(Career->Fighter.Look.Style), static_cast<int32>(EOpenStanceFightingStyle::Counter));
	TestEqual(TEXT("the hair changes"), Career->Fighter.Look.HairIndex, 1);
	TestEqual(TEXT("an empty name keeps the old one"), (Saves->SaveCreatedFighter(TEXT(" 42 "), Changed), Career->Fighter.Name), FString(TEXT("Ji-ho Park")));

	// Past week 1 the style waits for the next season, which opens it again.
	Saves->EndCareerWeek();
	TestFalse(TEXT("not in week 2"), Saves->CanChangeStyle());
	TestTrue(TEXT("a new season"), Saves->StartCareerSeason());
	TestTrue(TEXT("the next season's week 1"), Saves->CanChangeStyle() && Career->Career.Season == 2 && Career->Career.Week == 1);

	// XP: a level at 325, 2 points a level, nothing for nothing.
	TestEqual(TEXT("no XP, no level"), Saves->AddCareerXP(0), 0);
	const int32 Points = Career->Progress.UnspentPoints;
	TestEqual(TEXT("325 XP is level 2"), Saves->AddCareerXP(325), 1);
	TestTrue(TEXT("level 2 and 2 points"), Career->Progress.Level == 2 && Career->Progress.UnspentPoints == Points + PointsPerLevel);
	TestEqual(TEXT("1425 more is level 5"), Saves->AddCareerXP(1425), 3);

	// All of it comes back after a restart.
	UOpenStanceSaveSubsystem* After = Reopen();
	const UOpenStanceCareerSave* Loaded = After->GetCareer();
	if (TestNotNull(TEXT("reloaded"), Loaded))
	{
		TestTrue(TEXT("style, sex, body and look"), Loaded->Fighter.Look.Style == EOpenStanceFightingStyle::Counter && Loaded->Fighter.Look.Sex == Look.Sex
			&& Loaded->Fighter.Look.BodyType == Look.BodyType && Loaded->Fighter.Look.HairIndex == 1 && Loaded->Fighter.Look.LeadLeg == EOpenStanceStance::LeftLead);
		TestTrue(TEXT("XP and level"), Loaded->Progress.TotalXP == 1750 && Loaded->Progress.Level == 5 && Loaded->Progress.UnspentPoints == Points + 4 * PointsPerLevel);
		TestTrue(TEXT("season state"), Loaded->Career.Season == 2 && !Loaded->Career.bStyleChangedThisSeason);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceSaveReopenTest, "OpenStance.Save.CloseReopen", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceSaveReopenTest::RunTest(const FString& Parameters)
{
	const FTestSaves Guard(TEXT("Test_SaveReopen_"));

	// A first launch: nothing saved, onboarding still to do.
	UOpenStanceSaveSubsystem* First = Reopen();
	TestEqual(TEXT("no profile yet"), static_cast<int32>(First->GetProfileStatus()), static_cast<int32>(EOpenStanceSaveStatus::Missing));
	TestTrue(TEXT("first launch"), First->IsFirstLaunch());
	TestNull(TEXT("no Career open"), First->GetCareer());

	// A session: onboarding, Training, an achievement, a Career with progress, an event and the end of a week.
	First->MarkFirstLaunchDone(true);
	TestTrue(TEXT("lesson 1"), First->RecordLessonFinished(1));
	TestTrue(TEXT("lesson 3"), First->RecordLessonFinished(3));
	TestTrue(TEXT("a drill grade"), First->RecordDrillGrade(TEXT("KickingPaddles"), EOpenStanceDrillGrade::B));
	TestTrue(TEXT("an achievement"), First->ReportAchievement(TEXT("PureAndWithoutKnowledge")));
	int32 Counter = 0;
	TestTrue(TEXT("a counter"), First->AddAchievementProgress(TEXT("WaxOnWaxOff"), 2, &Counter) && Counter == 2);

	FOpenStanceFighterAppearance Look = MakeLook(EOpenStanceBodyType::Tall, EOpenStanceFightingStyle::Kicker, 4);
	Look.LeadLeg = EOpenStanceStance::LeftLead;
	Look.StartingGuard = EOpenStanceGuard::Low;
	UOpenStanceCareerSave* Career = First->StartCareer(1, TEXT("Seo-yeon Han"), Look);
	if (!TestNotNull(TEXT("a Career starts in slot 2"), Career))
	{
		return false;
	}
	Career->Progress.TotalXP = 1800;
	Career->Progress.Rank = EOpenStanceRank::Yellow;
	Career->Progress.Earned.Flexibility = 6;
	Career->Progress.UnspentPoints = 2;
	Career->Progress.LearnedTechniques = { TEXT("RoundhouseBody"), TEXT("SideKick") };
	Career->Career.Rivals.Add({ TEXT("Rival_Kim"), 1, 2 });
	FOpenStanceCareerEventResult Event;
	Event.Tier = 1;
	Event.EventName = TEXT("Dojang Fight Night");
	Event.Placing = 1;
	Event.MatchesWon = 3;
	Event.RankingPoints = 40;
	TestTrue(TEXT("the event autosaves"), First->RecordCareerEvent(Event));
	TestTrue(TEXT("the week's end autosaves"), First->EndCareerWeek());
	TestEqual(TEXT("the open slot is known without a game instance"), FOpenStanceSaveStore::GetActiveCareerSlot(), 1);

	// Restart: everything comes back as it was, and the last Career played is open.
	UOpenStanceSaveSubsystem* Second = Reopen();
	TestEqual(TEXT("profile loaded"), static_cast<int32>(Second->GetProfileStatus()), static_cast<int32>(EOpenStanceSaveStatus::Loaded));
	TestFalse(TEXT("not a first launch now"), Second->IsFirstLaunch());
	const UOpenStanceProfileSave* Profile = Second->GetProfile();
	TestTrue(TEXT("lesson 1 skipped on the first launch"), Profile->Onboarding.bLessonOneSkipped);
	TestTrue(TEXT("lessons kept"), Profile->Training.IsLessonFinished(1) && Profile->Training.IsLessonFinished(3) && !Profile->Training.IsLessonFinished(2));
	TestEqual(TEXT("best grade kept"), static_cast<int32>(Profile->Training.GetBestGrade(TEXT("KickingPaddles"))), static_cast<int32>(EOpenStanceDrillGrade::B));
	TestTrue(TEXT("achievement kept"), Profile->Achievements.IsUnlocked(TEXT("PureAndWithoutKnowledge")));
	TestEqual(TEXT("counter kept"), Profile->Achievements.Counters.FindRef(TEXT("WaxOnWaxOff")), 2);
	TestEqual(TEXT("the last Career is open"), Second->GetActiveSlot(), 1);
	const UOpenStanceCareerSave* Loaded = Second->GetCareer();
	if (TestNotNull(TEXT("and loaded"), Loaded))
	{
		TestEqual(TEXT("name"), Loaded->Fighter.Name, FString(TEXT("Seo-yeon Han")));
		TestTrue(TEXT("look"), SameLook(Loaded->Fighter.Look, Look));
		TestEqual(TEXT("stance"), static_cast<int32>(Loaded->Fighter.Look.LeadLeg), static_cast<int32>(EOpenStanceStance::LeftLead));
		TestEqual(TEXT("guard"), static_cast<int32>(Loaded->Fighter.Look.StartingGuard), static_cast<int32>(EOpenStanceGuard::Low));
		TestEqual(TEXT("XP"), Loaded->Progress.TotalXP, 1800);
		TestEqual(TEXT("level from the XP"), Loaded->Progress.Level, 5);
		TestEqual(TEXT("rank"), static_cast<int32>(Loaded->Progress.Rank), static_cast<int32>(EOpenStanceRank::Yellow));
		TestEqual(TEXT("earned"), Loaded->Progress.Earned.Flexibility, 6);
		TestEqual(TEXT("unspent"), Loaded->Progress.UnspentPoints, 2);
		TestEqual(TEXT("techniques"), Loaded->Progress.LearnedTechniques.Num(), 2);
		TestEqual(TEXT("week"), Loaded->Career.Week, 2);
		TestEqual(TEXT("ranking points"), Loaded->Career.RankingPoints, 40);
		TestTrue(TEXT("the event"), Loaded->Career.History.Num() == 1 && Loaded->Career.History[0].EventName == TEXT("Dojang Fight Night")
			&& Loaded->Career.History[0].Week == 1);
		TestTrue(TEXT("the rival"), Loaded->Career.Rivals.Num() == 1 && Loaded->Career.Rivals[0].Losses == 2);
		TestEqual(TEXT("ratings from the build, style and points"), Loaded->GetRatings().Flexibility, 64 + 3 + 5 + 6);
	}

	// The creator's fighter: the game resolves it from the open Career (os.Fighters chung=created).
	FString Name;
	FOpenStanceFighterAppearance Resolved;
	TestTrue(TEXT("the created fighter is the open Career's"), OpenStanceCreatedFighter::Load(Name, Resolved) && Name == TEXT("Seo-yeon Han"));

	// Changing the fighter saves it straight away.
	FOpenStanceFighterAppearance Changed = Look;
	Changed.HairIndex = (Look.HairIndex + 1) % FMath::Max(1, OpenStanceCreatedFighter::GetHairColours().Num());
	TestTrue(TEXT("the creator saves"), Second->SaveCreatedFighter(TEXT("Seo-yeon Han"), Changed));
	TestTrue(TEXT("and it is there after a restart"), SameLook(Reopen()->GetCareer()->Fighter.Look, Changed));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceSaveSlotsTest, "OpenStance.Save.Slots", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceSaveSlotsTest::RunTest(const FString& Parameters)
{
	const FTestSaves Guard(TEXT("Test_SaveSlots_"));
	UOpenStanceSaveSubsystem* Saves = Reopen();
	for (int32 Index = 0; Index < FOpenStanceSaveStore::CareerSlots; ++Index)
	{
		TestEqual(FString::Printf(TEXT("slot %d starts empty"), Index + 1), static_cast<int32>(Saves->DescribeSlot(Index).Status),
			static_cast<int32>(EOpenStanceSaveStatus::Missing));
	}

	// Three Careers, one each.
	const TCHAR* Names[] = { TEXT("Ji-ho Park"), TEXT("Lena Vogt"), TEXT("Kofi Asante") };
	for (int32 Index = 0; Index < 3; ++Index)
	{
		TestNotNull(FString::Printf(TEXT("Career %d"), Index + 1), Saves->StartCareer(Index, Names[Index], MakeLook(BodyTypes[Index], Styles[Index], Index)));
	}
	TestFalse(TEXT("a fourth slot does not exist"), Saves->OpenCareer(3));
	UOpenStanceSaveSubsystem* NothingOpen = MakeSaves();
	TestFalse(TEXT("a fourth new fighter finds no free slot"), NothingOpen->SaveCreatedFighter(TEXT("Fourth"), MakeLook(EOpenStanceBodyType::Medium, EOpenStanceFightingStyle::Counter, 3)));

	// Progress in slot 2 leaves slots 1 and 3 alone.
	TestTrue(TEXT("open slot 2"), Saves->OpenCareer(1));
	for (int32 Week = 0; Week < 4; ++Week)
	{
		Saves->EndCareerWeek();
	}
	UOpenStanceSaveSubsystem* After = Reopen();
	TestEqual(TEXT("slot 2 played"), After->GetCareer() ? After->GetCareer()->Career.Week : 0, 5);
	for (const int32 Other : { 0, 2 })
	{
		TestTrue(FString::Printf(TEXT("slot %d untouched"), Other + 1), After->OpenCareer(Other) && After->GetCareer()->Career.Week == 1
			&& After->GetCareer()->Fighter.Name == Names[Other]);
	}

	// Overwrite: a new Career over slot 1 replaces it entirely, with no backup of the old one.
	TestNotNull(TEXT("a new Career over slot 1"), After->StartCareer(0, TEXT("Mira Sato"), MakeLook(EOpenStanceBodyType::Medium, EOpenStanceFightingStyle::Pressure, 1)));
	UOpenStanceCareerSave* Slot1 = nullptr;
	FOpenStanceSaveStore::Load(FOpenStanceSaveStore::CareerSlot(0), Slot1);
	TestTrue(TEXT("slot 1 is the new Career"), Slot1 && Slot1->Fighter.Name == TEXT("Mira Sato") && Slot1->Career.Week == 1);
	TestFalse(TEXT("the replaced Career leaves no backup"), UGameplayStatics::DoesSaveGameExist(FOpenStanceSaveStore::BackupOf(FOpenStanceSaveStore::CareerSlot(0)), 0));

	// Delete: the open slot closes, the others stay.
	TestTrue(TEXT("open slot 3"), After->OpenCareer(2));
	TestTrue(TEXT("delete slot 3"), After->DeleteCareer(2));
	TestNull(TEXT("its Career is closed"), After->GetCareer());
	TestEqual(TEXT("slot 3 is empty"), static_cast<int32>(After->DescribeSlot(2).Status), static_cast<int32>(EOpenStanceSaveStatus::Missing));
	TestFalse(TEXT("no backup left"), FOpenStanceSaveStore::Exists(FOpenStanceSaveStore::CareerSlot(2)));
	TestTrue(TEXT("slots 1 and 2 stay"), After->DescribeSlot(0).HasCareer() && After->DescribeSlot(1).HasCareer());
	UOpenStanceSaveSubsystem* Restarted = Reopen();
	TestNull(TEXT("after a restart no Career opens: the last one was deleted"), Restarted->GetCareer());

	// A new fighter goes into the chosen slot, or the first empty one.
	Restarted->SetPendingNewSlot(2);
	TestTrue(TEXT("the creator's new fighter starts a Career"), Restarted->SaveCreatedFighter(TEXT("Ana Ruiz"), MakeLook(EOpenStanceBodyType::Compact, EOpenStanceFightingStyle::Counter, 2)));
	TestEqual(TEXT("in the chosen slot"), Restarted->GetActiveSlot(), 2);
	TestEqual(TEXT("which is no longer pending"), Restarted->GetPendingNewSlot(), static_cast<int32>(INDEX_NONE));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceSaveDamageTest, "OpenStance.Save.DamagedFiles", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceSaveDamageTest::RunTest(const FString& Parameters)
{
	const FTestSaves Guard(TEXT("Test_SaveDamage_"));
	const FString Slot = FOpenStanceSaveStore::CareerSlot(0);
	UOpenStanceCareerSave* Read = nullptr;

	TestEqual(TEXT("missing"), static_cast<int32>(FOpenStanceSaveStore::Load(Slot, Read)), static_cast<int32>(EOpenStanceSaveStatus::Missing));

	// Two saves: the second keeps the first as its backup.
	UOpenStanceSaveSubsystem* Saves = Reopen();
	Saves->StartCareer(0, TEXT("First Save"), MakeLook(EOpenStanceBodyType::Stocky, EOpenStanceFightingStyle::Pressure, 0));
	Saves->EndCareerWeek();
	TArray<uint8> Good;
	TestTrue(TEXT("the file reads"), FOpenStanceSaveStore::ReadBytes(Slot, Good) && Good.Num() > 24);

	// Damage of every kind falls back on the backup, a week behind.
	const auto ExpectRecovered = [&](const TCHAR* What, const TArray<uint8>& Damaged)
	{
		FOpenStanceSaveStore::WriteBytes(Slot, Damaged);
		UOpenStanceCareerSave* Loaded = nullptr;
		const EOpenStanceSaveStatus Status = FOpenStanceSaveStore::Load(Slot, Loaded);
		TestEqual(FString::Printf(TEXT("%s: recovered"), What), static_cast<int32>(Status), static_cast<int32>(EOpenStanceSaveStatus::Recovered));
		TestTrue(FString::Printf(TEXT("%s: the backup's week"), What), Loaded && Loaded->Career.Week == 1);
	};
	TArray<uint8> Truncated = Good;
	Truncated.SetNum(Good.Num() / 2);
	ExpectRecovered(TEXT("cut short"), Truncated);
	TArray<uint8> Flipped = Good;
	Flipped[Flipped.Num() - 10] ^= 0x5A;
	ExpectRecovered(TEXT("one byte changed"), Flipped);
	TArray<uint8> Garbage;
	for (int32 Index = 0; Index < 300; ++Index)
	{
		Garbage.Add(static_cast<uint8>((Index * 37 + 11) & 0xFF));
	}
	ExpectRecovered(TEXT("garbage"), Garbage);
	ExpectRecovered(TEXT("empty"), TArray<uint8>());
	{
		// A profile written where a Career belongs, and a plain Unreal SaveGame with no envelope.
		UOpenStanceProfileSave* Profile = NewObject<UOpenStanceProfileSave>();
		TArray<uint8> ProfileBytes;
		FOpenStanceSaveStore::Encode(*Profile, ProfileBytes);
		ExpectRecovered(TEXT("the wrong kind of save"), ProfileBytes);
		UOpenStanceCareerSave* Plain = NewObject<UOpenStanceCareerSave>();
		TArray<uint8> PlainBytes;
		UGameplayStatics::SaveGameToMemory(Plain, PlainBytes);
		ExpectRecovered(TEXT("no envelope"), PlainBytes);
	}

	// Opening a recovered Career writes the backup back as the slot.
	FOpenStanceSaveStore::WriteBytes(Slot, Garbage);
	UOpenStanceSaveSubsystem* Again = Reopen();
	TestTrue(TEXT("a recovered Career opens"), Again->OpenCareer(0) && Again->GetCareer()->Career.Week == 1);
	TestEqual(TEXT("and the slot is whole again"), static_cast<int32>(FOpenStanceSaveStore::Load(Slot, Read)), static_cast<int32>(EOpenStanceSaveStatus::Loaded));

	// With no backup either, the slot is damaged: listed as such, never opened, left as it was until deleted.
	FOpenStanceSaveStore::WriteBytes(Slot, Garbage);
	FOpenStanceSaveStore::WriteBytes(FOpenStanceSaveStore::BackupOf(Slot), Truncated);
	TestEqual(TEXT("damaged"), static_cast<int32>(FOpenStanceSaveStore::Load(Slot, Read)), static_cast<int32>(EOpenStanceSaveStatus::Corrupt));
	UOpenStanceSaveSubsystem* Third = Reopen();
	TestEqual(TEXT("listed as damaged"), static_cast<int32>(Third->DescribeSlot(0).Status), static_cast<int32>(EOpenStanceSaveStatus::Corrupt));
	TestFalse(TEXT("not opened"), Third->OpenCareer(0));
	TArray<uint8> Still;
	TestTrue(TEXT("left as it was"), FOpenStanceSaveStore::ReadBytes(Slot, Still) && Still == Garbage);
	TestTrue(TEXT("a damaged slot can be deleted"), Third->DeleteCareer(0) && Third->DescribeSlot(0).Status == EOpenStanceSaveStatus::Missing);

	// A damaged profile: kept aside, and a fresh one carries on.
	FOpenStanceSaveStore::WriteBytes(FOpenStanceSaveStore::ProfileSlot(), Garbage);
	FOpenStanceSaveStore::Delete(FOpenStanceSaveStore::BackupOf(FOpenStanceSaveStore::ProfileSlot()));
	UOpenStanceSaveSubsystem* Fresh = Reopen();
	TestEqual(TEXT("profile damaged"), static_cast<int32>(Fresh->GetProfileStatus()), static_cast<int32>(EOpenStanceSaveStatus::Corrupt));
	TestTrue(TEXT("a fresh profile"), Fresh->GetProfile() && Fresh->IsFirstLaunch());
	TestTrue(TEXT("the damaged one kept aside"), UGameplayStatics::DoesSaveGameExist(FOpenStanceSaveStore::ProfileSlot() + TEXT("_Damaged"), 0));
	TestTrue(TEXT("and the fresh one saves"), Fresh->RecordLessonFinished(2) && Reopen()->GetProfile()->Training.IsLessonFinished(2));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceSaveMigrationTest, "OpenStance.Save.Migration", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceSaveMigrationTest::RunTest(const FString& Parameters)
{
	const FTestSaves Guard(TEXT("Test_SaveMigration_"));

	// Builds before the slots kept one created fighter in "CareerFighter": it becomes slot 1's Career, once.
	const FString Legacy = FOpenStanceSaveStore::GetSlotPrefix() + TEXT("CareerFighter");
	const FOpenStanceFighterAppearance Look = MakeLook(EOpenStanceBodyType::LeanTall, EOpenStanceFightingStyle::Counter, 5);
	TestTrue(TEXT("an old build's fighter"), OpenStanceCreatedFighter::Save(TEXT("Old Build Fighter"), Look, *Legacy));
	UOpenStanceSaveSubsystem* Saves = Reopen();
	TestTrue(TEXT("imported"), Saves->GetProfile()->bLegacyFighterImported);
	TestEqual(TEXT("into slot 1, which is open"), Saves->GetActiveSlot(), 0);
	TestTrue(TEXT("with its name and look"), Saves->GetCareer() && Saves->GetCareer()->Fighter.Name == TEXT("Old Build Fighter")
		&& SameLook(Saves->GetCareer()->Fighter.Look, Look));
	TestTrue(TEXT("the old file stays for older builds"), UGameplayStatics::DoesSaveGameExist(Legacy, 0));
	Saves->DeleteCareer(0);
	TestNull(TEXT("never imported twice"), Reopen()->GetCareer());
	TestFalse(TEXT("slot 1 stays empty"), FOpenStanceSaveStore::Exists(FOpenStanceSaveStore::CareerSlot(0)));

	// An older schema is migrated step by step and put back in range.
	UOpenStanceCareerSave* Old = NewObject<UOpenStanceCareerSave>();
	Old->StartNew(TEXT("Schema Zero"), MakeLook(EOpenStanceBodyType::Compact, EOpenStanceFightingStyle::Kicker, 0));
	Old->Progress.TotalXP = 5625;
	Old->Progress.Level = 2;                       // out of step with the XP
	Old->Progress.Earned.Speed = 50;               // 35 is all the room any attribute has
	Old->Career.Readiness = 250;
	Old->Career.Week = 0;
	TArray<uint8> Bytes;
	TestTrue(TEXT("written at schema 0"), FOpenStanceSaveStore::Encode(*Old, Bytes, 0));
	UOpenStanceVersionedSave* Decoded = nullptr;
	bool bMigrated = false;
	TestEqual(TEXT("reads"), static_cast<int32>(FOpenStanceSaveStore::Decode(Bytes, UOpenStanceCareerSave::StaticClass(), Decoded, &bMigrated)),
		static_cast<int32>(EOpenStanceSaveStatus::Loaded));
	const UOpenStanceCareerSave* Migrated = Cast<UOpenStanceCareerSave>(Decoded);
	TestTrue(TEXT("migrated"), bMigrated);
	if (TestNotNull(TEXT("a Career"), Migrated))
	{
		TestEqual(TEXT("at the current schema"), Migrated->SchemaVersion, UOpenStanceCareerSave::CurrentSchema);
		TestEqual(TEXT("level from the XP"), Migrated->Progress.Level, 10);
		TestEqual(TEXT("points within the cap"), Migrated->Progress.Earned.Speed, 35);
		TestEqual(TEXT("the rest unspent"), Migrated->Progress.UnspentPoints, 15);
		TestEqual(TEXT("readiness in range"), Migrated->Career.Readiness, 100);
		TestEqual(TEXT("week in range"), Migrated->Career.Week, 1);
	}

	// A newer build's save is never read or overwritten by this one.
	UOpenStanceProfileSave* Newer = NewObject<UOpenStanceProfileSave>();
	Newer->Training.FinishLesson(6);
	TArray<uint8> NewerBytes;
	FOpenStanceSaveStore::Encode(*Newer, NewerBytes, UOpenStanceProfileSave::CurrentSchema + 1);
	FOpenStanceSaveStore::WriteBytes(FOpenStanceSaveStore::ProfileSlot(), NewerBytes);
	UOpenStanceSaveSubsystem* Older = Reopen();
	TestEqual(TEXT("newer profile"), static_cast<int32>(Older->GetProfileStatus()), static_cast<int32>(EOpenStanceSaveStatus::NewerVersion));
	TestFalse(TEXT("this build does not save over it"), Older->RecordLessonFinished(1) && Older->SaveProfile());
	TArray<uint8> After;
	TestTrue(TEXT("the newer file is untouched"), FOpenStanceSaveStore::ReadBytes(FOpenStanceSaveStore::ProfileSlot(), After) && After == NewerBytes);
	UOpenStanceCareerSave* NewerCareer = nullptr;
	UOpenStanceCareerSave* Template = NewObject<UOpenStanceCareerSave>();
	TArray<uint8> NewerCareerBytes;
	FOpenStanceSaveStore::Encode(*Template, NewerCareerBytes, UOpenStanceCareerSave::CurrentSchema + 3);
	FOpenStanceSaveStore::WriteBytes(FOpenStanceSaveStore::CareerSlot(2), NewerCareerBytes);
	TestEqual(TEXT("newer Career"), static_cast<int32>(FOpenStanceSaveStore::Load(FOpenStanceSaveStore::CareerSlot(2), NewerCareer)),
		static_cast<int32>(EOpenStanceSaveStatus::NewerVersion));
	TestFalse(TEXT("and it does not open"), Older->OpenCareer(2));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceSaveAchievementsTest, "OpenStance.Save.AchievementsAndTraining", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceSaveAchievementsTest::RunTest(const FString& Parameters)
{
	const FTestSaves Guard(TEXT("Test_SaveAchievements_"));
	UOpenStanceSaveSubsystem* Saves = Reopen();

	// Training: six lessons, and a grade only counts when it beats the best.
	TestFalse(TEXT("no lesson 0"), Saves->RecordLessonFinished(0));
	TestFalse(TEXT("no lesson 7"), Saves->RecordLessonFinished(7));
	for (int32 Lesson = 1; Lesson <= 6; ++Lesson)
	{
		TestTrue(FString::Printf(TEXT("lesson %d"), Lesson), Saves->RecordLessonFinished(Lesson));
	}
	TestFalse(TEXT("a lesson finishes once"), Saves->RecordLessonFinished(4));
	TestTrue(TEXT("all six"), Saves->GetProfile()->Training.AreAllLessonsFinished());
	TestTrue(TEXT("C"), Saves->RecordDrillGrade(TEXT("ReactionTargets"), EOpenStanceDrillGrade::C));
	TestFalse(TEXT("D does not replace C"), Saves->RecordDrillGrade(TEXT("ReactionTargets"), EOpenStanceDrillGrade::D));
	TestTrue(TEXT("S does"), Saves->RecordDrillGrade(TEXT("ReactionTargets"), EOpenStanceDrillGrade::S));

	// Achievements: once each; counters add up.
	TestTrue(TEXT("unlocked"), Saves->ReportAchievement(TEXT("IKnowKungFu")));
	TestFalse(TEXT("only once"), Saves->ReportAchievement(TEXT("IKnowKungFu")));
	int32 Value = 0;
	Saves->AddAchievementProgress(TEXT("WaxOnWaxOff"), 1, &Value);
	Saves->AddAchievementProgress(TEXT("WaxOnWaxOff"), 2, &Value);
	TestEqual(TEXT("counter"), Value, 3);

	// Test cheats: nothing is recorded or reported until the game restarts (GDD 5.7, 16.8).
	Saves->NoteCheatsUsed();
	TestTrue(TEXT("blocked"), Saves->AreAchievementsBlocked());
	TestFalse(TEXT("no unlock with cheats"), Saves->ReportAchievement(TEXT("SweepTheLeg")));
	TestFalse(TEXT("no progress with cheats"), Saves->AddAchievementProgress(TEXT("WaxOnWaxOff"), 5));
	const UOpenStanceProfileSave* Profile = Reopen()->GetProfile();
	TestFalse(TEXT("not in the save"), Profile->Achievements.IsUnlocked(TEXT("SweepTheLeg")));
	TestEqual(TEXT("the counter kept its honest value"), Profile->Achievements.Counters.FindRef(TEXT("WaxOnWaxOff")), 3);
	TestTrue(TEXT("what was earned before stays"), Profile->Achievements.IsUnlocked(TEXT("IKnowKungFu")));
	TestEqual(TEXT("grades kept"), static_cast<int32>(Profile->Training.GetBestGrade(TEXT("ReactionTargets"))), static_cast<int32>(EOpenStanceDrillGrade::S));
	TestFalse(TEXT("a restart clears the cheat mark"), Reopen()->AreAchievementsBlocked());
	return true;
}

#endif
