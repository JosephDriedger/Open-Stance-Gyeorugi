#include "Career/OpenStanceProgression.h"
#include "Combat/OpenStanceMatchSim.h"
#include "Combat/OpenStanceMoveData.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Menu/OpenStanceCreatedFighter.h"
#include "Menu/OpenStanceMatchModel.h"
#include "Menu/OpenStanceMenuContent.h"
#include "Menu/OpenStanceMenuSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Save/OpenStanceSaveData.h"
#include "Save/OpenStanceSaveSubsystem.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** Saves behind the test's own prefix, removed before and after; the player's saves and open slot are left alone. */
	struct FCareerBoutSaves
	{
		FString OldPrefix;
		int32 OldActive;

		FCareerBoutSaves() : OldPrefix(FOpenStanceSaveStore::GetSlotPrefix()), OldActive(FOpenStanceSaveStore::GetActiveCareerSlot())
		{
			FOpenStanceSaveStore::SetSlotPrefix(TEXT("Test_CareerBout_"));
			Clear();
		}

		~FCareerBoutSaves()
		{
			Clear();
			FOpenStanceSaveStore::SetSlotPrefix(OldPrefix);
			FOpenStanceSaveStore::SetActiveCareerSlot(OldActive);
		}

		static void Clear()
		{
			FOpenStanceSaveStore::Delete(FOpenStanceSaveStore::ProfileSlot());
			for (int32 Index = 0; Index < FOpenStanceSaveStore::CareerSlots; ++Index)
			{
				FOpenStanceSaveStore::Delete(FOpenStanceSaveStore::CareerSlot(Index));
			}
		}
	};
}

/**
 * The created fighter plays in the game (issue #29): only in Career, never on the Sparring or Tournament roster.
 *
 * With a Career open, the hub's Club Sparring starts a Career bout: the created fighter is player 1 on Chung, the opponent
 * a premade club mate of the same sex who does not wear the fighter's face (a different one the next week); the match is
 * under World Taekwondo rules at the tier's venue and AI level. When it ends the fighter earns the GDD 5.1 XP once, and
 * the Career saves it. A quit from the pause menu goes back to the Career, not the main menu. A match sim starts each
 * fighter in its own lead leg and guard.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceCareerBoutTest, "OpenStance.Creator.CareerBout", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceCareerBoutTest::RunTest(const FString& Parameters)
{
	using namespace OpenStanceProgression;
	const FCareerBoutSaves Guard;
	// No player controller here: the menu cannot put the match screen up, and says so.
	AddExpectedMessage(TEXT("Cannot show menu screen"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
	AddExpectedMessage(TEXT("No Career is open"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);

	UOpenStanceSaveSubsystem* Saves = NewObject<UOpenStanceSaveSubsystem>(NewObject<UGameInstance>());
	Saves->LoadAll();
	// A menu on a local player that was never added to a game, as the menu captures use: it holds the session and match model.
	TStrongObjectPtr<ULocalPlayer> LocalPlayer(NewObject<ULocalPlayer>(GEngine, GEngine->LocalPlayerClass));
	TStrongObjectPtr<UOpenStanceMenuSubsystem> MenuOwner(NewObject<UOpenStanceMenuSubsystem>(LocalPlayer.Get()));
	UOpenStanceMenuSubsystem* Menu = MenuOwner.Get();
	Menu->SetSavesForCapture(Saves);
	TestFalse(TEXT("no Career, no Career bout"), Menu->StartCareerBout(1, TEXT("Club Sparring")));

	FOpenStanceFighterAppearance Look;
	Look.Sex = EOpenStanceSex::Female;
	Look.BodyType = EOpenStanceBodyType::Compact;
	Look.Style = EOpenStanceFightingStyle::CutKicker;
	Look.LeadLeg = EOpenStanceStance::LeftLead;
	Look.StartingGuard = EOpenStanceGuard::Cross;
	Look.CountryCode = TEXT("CAN");
	UOpenStanceCareerSave* Career = Saves->StartCareer(0, TEXT("Mira Sato"), Look);
	if (!TestNotNull(TEXT("a Career"), Career))
	{
		return false;
	}

	// The bout: the Career's fighter against a club mate.
	if (!TestTrue(TEXT("Club Sparring starts"), Menu->StartCareerBout(1, TEXT("Club Sparring"))))
	{
		return false;
	}
	const FOpenStanceMenuSession& Session = Menu->GetSession();
	TestEqual(TEXT("a Career match"), Session.Mode, EOpenStanceMatchMode::Career);
	TestEqual(TEXT("the fighter is on Chung"), Session.CreatedFighterSide, static_cast<int32>(EOpenStanceSide::Chung));
	TestEqual(TEXT("player 1 plays it"), Session.PlayerSide, EOpenStanceSide::Chung);
	const FOpenStanceFighterProfile Mine = Menu->GetSideFighter(EOpenStanceSide::Chung);
	TestTrue(TEXT("with its name, build, style and nation"), Mine.Name == TEXT("Mira Sato") && Mine.Sex == Look.Sex && Mine.BodyType == Look.BodyType
		&& Mine.Style == Look.Style && Mine.CountryCode == TEXT("CAN"));
	const TArray<FOpenStanceFighterProfile>& Roster = OpenStanceMenuContent::GetRoster();
	const FString Face = OpenStanceCreatedFighter::GetFaceKey(Session.CareerAppearance);
	if (TestTrue(TEXT("against a roster fighter"), Roster.IsValidIndex(Session.HongFighter)))
	{
		TestEqual(TEXT("of the same sex"), Roster[Session.HongFighter].Sex, Look.Sex);
		TestNotEqual(TEXT("who does not wear the fighter's face"), OpenStanceMenuContent::GetPortraitKey(Roster[Session.HongFighter]), Face);
	}

	FOpenStanceMatchSetup Setup = Menu->BuildMatchSetup();
	TestEqual(TEXT("World Taekwondo rules"), Setup.Choices.FindRef(TEXT("Ruleset")), FString(TEXT("World Taekwondo")));
	TestEqual(TEXT("best of three"), Setup.Choices.FindRef(TEXT("Rounds")), FString(TEXT("Best of 3")));
	TestEqual(TEXT("a novice club mate"), Setup.Choices.FindRef(TEXT("Difficulty")), FString(TEXT("Novice")));
	TestEqual(TEXT("at the club"), Setup.Choices.FindRef(TEXT("Arena")), OpenStanceMenuContent::GetCareerVenue(1));
	TestFalse(TEXT("the club is a real venue"), Setup.Choices.FindRef(TEXT("Arena")).IsEmpty());
	Menu->GetSession().CareerBoutTier = 5;
	Setup = Menu->BuildMatchSetup();
	TestEqual(TEXT("tier 5 is a master"), Setup.Choices.FindRef(TEXT("Difficulty")), FString(TEXT("Master")));
	TestEqual(TEXT("at the tier's venue"), Setup.Choices.FindRef(TEXT("Arena")), OpenStanceMenuContent::GetCareerVenue(5));
	Menu->GetSession().CareerBoutTier = 1;

	// A quit goes back to the Career.
	const FOpenStanceDialogRequest Quit = Menu->MakeQuitMatchRequest();
	TestTrue(TEXT("quit to the Career"), !Quit.Buttons.IsEmpty() && Quit.Buttons[0].Label == TEXT("Quit to Career"));

	// The match ends: a clean 2-0 win with three techniques is 300 + 100 + 30 + 50 XP, awarded once and saved.
	UOpenStanceMatchModel* Model = Menu->GetMatchModel();
	Model->AddPoints(EOpenStanceSide::Chung, 2, TEXT("Roundhouse Kick"), false);
	Model->AddPoints(EOpenStanceSide::Chung, 1, TEXT("Punch"), false);
	Model->AddPoints(EOpenStanceSide::Chung, 3, TEXT("Back Kick"), false);
	Model->AddPoints(EOpenStanceSide::Chung, 2, TEXT("Roundhouse Kick"), false);
	Model->AddPoints(EOpenStanceSide::Hong, 2, TEXT("Roundhouse Kick"), false);
	Model->SetRoundResult(1, EOpenStanceSide::Chung, TEXT("Points"));
	Model->SetRoundResult(2, EOpenStanceSide::Chung, TEXT("Points"));
	Model->SetMatchResult(EOpenStanceSide::Chung, TEXT("Points"));
	Model->ForceFinish();
	TestEqual(TEXT("the bout's XP"), Menu->GetLastCareerBoutXP().Total(), 480);
	TestEqual(TEXT("in the Career"), Career->Progress.TotalXP, 480);
	TestTrue(TEXT("a level gained"), Menu->GetLastCareerBoutLevels() == 1 && Career->Progress.Level == 2);
	UOpenStanceCareerSave* Saved = nullptr;
	FOpenStanceSaveStore::Load(FOpenStanceSaveStore::CareerSlot(0), Saved);
	TestTrue(TEXT("and saved"), Saved && Saved->Progress.TotalXP == 480);

	// Continue goes back to the Career; the next match is the roster's again.
	Menu->ReturnToCareer();
	TestEqual(TEXT("no created fighter in the next match"), Menu->GetSession().CreatedFighterSide, -1);
	TestEqual(TEXT("no bout open"), Menu->GetSession().CareerBoutTier, 0);

	// The next week's club mate is someone else.
	const int32 FirstMate = Menu->GetSession().HongFighter;
	Saves->EndCareerWeek();
	Menu->StartCareerBout(1, TEXT("Club Sparring"));
	TestNotEqual(TEXT("a different club mate next week"), Menu->GetSession().HongFighter, FirstMate);
	Menu->ReturnToCareer();

	// In the match the fighter starts in its own lead leg and guard; a premade fighter in right lead, high guard.
	FOpenStanceMatchSim Sim;
	Sim.SetMoveTable(FOpenStanceMoveData::CreateSeedTable(GetTransientPackage()));
	Sim.Fighters[0].StartStance = Look.LeadLeg;
	Sim.Fighters[0].StartGuard = Look.StartingGuard;
	Sim.StartMatch(200.0f);
	TestEqual(TEXT("its lead leg"), Sim.Fighters[0].State.Stance, EOpenStanceStance::LeftLead);
	TestEqual(TEXT("its guard"), Sim.Fighters[0].State.Guard, EOpenStanceGuard::Cross);
	TestEqual(TEXT("the opponent's lead leg"), Sim.Fighters[1].State.Stance, EOpenStanceStance::RightLead);
	TestEqual(TEXT("the opponent's guard"), Sim.Fighters[1].State.Guard, EOpenStanceGuard::High);
	return true;
}

/**
 * The created fighter's dobok shows its rank (GDD 5.3, 7.5): below 1st dan the rank's belt colour and a white collar; a
 * dan the black belt and collar the dobok is made with.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceBeltRankTest, "OpenStance.Creator.BeltRank", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceBeltRankTest::RunTest(const FString& Parameters)
{
	using namespace OpenStanceCreatedFighter;
	const auto LoadPiece = [](const TCHAR* Garment)
	{
		const FString Name = FString::Printf(TEXT("SK_Dobok_Medium_Male_%s"), Garment);
		return LoadObject<USkeletalMesh>(nullptr, *FString::Printf(TEXT("/Game/Characters/Fighters/Pieces/Dobok/Medium_Male/%s.%s"), *Name, *Name), nullptr,
			LOAD_NoWarn | LOAD_Quiet);
	};
	USkeletalMesh* JacketMesh = LoadPiece(TEXT("Jacket"));
	USkeletalMesh* BeltMesh = LoadPiece(TEXT("Belt"));
	if (!TestNotNull(TEXT("the jacket"), JacketMesh) || !TestNotNull(TEXT("the belt"), BeltMesh))
	{
		return false;
	}
	USkeletalMeshComponent* Jacket = NewObject<USkeletalMeshComponent>(GetTransientPackage());
	USkeletalMeshComponent* Belt = NewObject<USkeletalMeshComponent>(GetTransientPackage());
	Jacket->SetSkeletalMesh(JacketMesh);
	Belt->SetSkeletalMesh(BeltMesh);
	const int32 Collar = Jacket->GetMaterialIndex(TEXT("Dobok_Collar"));
	const int32 Cotton = Jacket->GetMaterialIndex(TEXT("Dobok_White_Cotton"));
	TestTrue(TEXT("the jacket has a collar and a body"), Collar != INDEX_NONE && Cotton != INDEX_NONE);

	TSet<FString> Colours;
	for (const EOpenStanceRank Rank : { EOpenStanceRank::White, EOpenStanceRank::Yellow, EOpenStanceRank::Green, EOpenStanceRank::Blue, EOpenStanceRank::Red })
	{
		ApplyRank(Jacket, Belt, Rank);
		const UMaterialInstanceDynamic* Coloured = Cast<UMaterialInstanceDynamic>(Belt->GetMaterial(0));
		FLinearColor Colour;
		const FString What = OpenStanceProgression::RankName(Rank);
		TestTrue(What + TEXT(": the rank's belt"), Coloured && Coloured->Parent && Coloured->Parent->GetName() == TEXT("M_Belt_Rank")
			&& Coloured->GetVectorParameterValue(FHashedMaterialParameterInfo(TEXT("BeltColour")), Colour) && Colour.Equals(GetBeltColour(Rank)));
		TestTrue(What + TEXT(": a white collar"), Jacket->GetMaterial(Collar) == Jacket->GetMaterial(Cotton));
		Colours.Add(GetBeltColour(Rank).ToString());
	}
	TestEqual(TEXT("each gup rank its own colour"), Colours.Num(), 5);

	ApplyRank(Jacket, Belt, EOpenStanceRank::SecondDan);
	TestTrue(TEXT("a dan's black belt"), Belt->GetMaterial(0) && Belt->GetMaterial(0)->GetName() == TEXT("Belt_Black_Woven"));
	TestTrue(TEXT("and black collar"), Jacket->GetMaterial(Collar) && Jacket->GetMaterial(Collar)->GetName() == TEXT("Dobok_Collar"));
	return true;
}

/**
 * The creator's rules for what a player may enter: names (letters, hyphens, apostrophes, full stops and single spaces, at
 * most 20), the five fighting styles, the nations (each with a flag), per-eye colours, and values a save may hold that
 * are out of range.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceCreatorRulesTest, "OpenStance.Creator.Rules", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceCreatorRulesTest::RunTest(const FString& Parameters)
{
	using namespace OpenStanceCreatedFighter;
	TestEqual(TEXT("spaces trimmed and joined"), CleanName(TEXT("  Ji-ho   Park ")), FString(TEXT("Ji-ho Park")));
	TestEqual(TEXT("apostrophes and full stops"), CleanName(TEXT("Seán O'Neill Jr.")), FString(TEXT("Seán O'Neill Jr.")));
	TestEqual(TEXT("digits and symbols dropped"), CleanName(TEXT("Kim<b>2024</b>!")), FString(TEXT("Kimbb")));
	TestEqual(TEXT("Hangul kept"), CleanName(TEXT("김 지호")), FString(TEXT("김 지호")));
	TestEqual(TEXT("20 letters at most"), CleanName(TEXT("Abcdefghijklmnopqrstuvwxyz")).Len(), MaxNameLength);
	TestTrue(TEXT("nothing left is empty"), CleanName(TEXT(" 123 !? ")).IsEmpty());

	const TArray<EOpenStanceFightingStyle>& Styles = OpenStanceMenuContent::GetFightingStyles();
	TestEqual(TEXT("five styles"), Styles.Num(), 5);
	TSet<FString> Names;
	for (const EOpenStanceFightingStyle Style : Styles)
	{
		Names.Add(OpenStanceMenuContent::GetStyleFullName(Style));
	}
	TestEqual(TEXT("each with its own name"), Names.Num(), 5);
	TestTrue(TEXT("the GDD's names"), Names.Contains(TEXT("All-Rounder")) && Names.Contains(TEXT("Counter Fighter")) && Names.Contains(TEXT("Pressure Fighter"))
		&& Names.Contains(TEXT("Head-Kick Specialist")) && Names.Contains(TEXT("Cut-Kick Blocker")));

	const TArray<OpenStanceMenuContent::FNation>& Nations = OpenStanceMenuContent::GetNations();
	TestTrue(TEXT("nations to choose"), Nations.Num() >= 20);
	for (const OpenStanceMenuContent::FNation& Nation : Nations)
	{
		const FString Flag = FString::Printf(TEXT("/Game/Menu/Flags/T_Flag_%s.T_Flag_%s"), *Nation.Code, *Nation.Code);
		TestNotNull(*FString::Printf(TEXT("%s has a flag"), *Nation.Name), LoadObject<UObject>(nullptr, *Flag, nullptr, LOAD_NoWarn | LOAD_Quiet));
	}
	TestEqual(TEXT("codes match in any case"), OpenStanceMenuContent::FindNation(TEXT("can")), OpenStanceMenuContent::FindNation(TEXT("CAN")));

	// A save from an older or damaged file comes back in range.
	FOpenStanceFighterAppearance Look;
	Look.Style = static_cast<EOpenStanceFightingStyle>(200);
	Look.Sex = static_cast<EOpenStanceSex>(9);
	Look.LeadLeg = static_cast<EOpenStanceStance>(7);
	Look.StartingGuard = static_cast<EOpenStanceGuard>(12);
	Look.CountryCode = TEXT("XYZ");
	Look.EyeIndex = 1;
	Look.RightEyeIndex = 1;
	Clamp(Look);
	TestEqual(TEXT("an unknown style is the All-Rounder"), Look.Style, EOpenStanceFightingStyle::AllRounder);
	TestTrue(TEXT("sex, lead leg and guard in range"), static_cast<int32>(Look.Sex) <= 1 && static_cast<int32>(Look.LeadLeg) <= 1
		&& static_cast<int32>(Look.StartingGuard) <= static_cast<int32>(EOpenStanceGuard::Cross));
	TestEqual(TEXT("an unknown nation is Korea"), Look.CountryCode, FString(TEXT("KOR")));
	TestEqual(TEXT("a right eye like the left matches it"), Look.RightEyeIndex, static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("so both eyes are the left's"), GetEyeIndex(Look, true), 1);
	Look.RightEyeIndex = 3;
	Clamp(Look);
	TestTrue(TEXT("a right eye of its own"), GetEyeIndex(Look, false) == 1 && GetEyeIndex(Look, true) == 3);
	return true;
}

#endif
