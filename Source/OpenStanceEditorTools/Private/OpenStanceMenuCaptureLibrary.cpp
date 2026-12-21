#include "OpenStanceMenuCaptureLibrary.h"

#include "Career/OpenStanceProgression.h"
#include "Editor.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/TextureRenderTarget2D.h"
#include "ImageUtils.h"
#include "ContentStreaming.h"
#include "ShaderCompiler.h"
#include "Menu/OpenStanceCreatedFighter.h"
#include "Menu/OpenStanceFighterStudio.h"
#include "Menu/OpenStanceMatchModel.h"
#include "Menu/OpenStanceMenuContent.h"
#include "Menu/OpenStanceMenuSubsystem.h"
#include "Menu/OpenStanceScreen.h"
#include "Misc/FileHelper.h"
#include "Save/OpenStanceSaveData.h"
#include "Save/OpenStanceSaveSubsystem.h"
#include "Slate/WidgetRenderer.h"
#include "Widgets/SOverlay.h"
#include "UObject/StrongObjectPtr.h"

DEFINE_LOG_CATEGORY_STATIC(LogOpenStanceMenuCapture, Log, All);

namespace
{
	/**
	 * saves=sample (or damaged): two Careers in slots 1 and 2, slot 3 empty (or damaged), slot 1 open. They are written behind
	 * a prefix of their own and removed when the capture is done, so the player's saves are never touched.
	 */
	struct FCaptureSaves
	{
		FString OldPrefix;
		int32 OldActive = INDEX_NONE;
		bool bActive = false;
		TStrongObjectPtr<UGameInstance> GameInstance;
		TStrongObjectPtr<UOpenStanceSaveSubsystem> Saves;

		~FCaptureSaves()
		{
			if (bActive)
			{
				Clear();
				FOpenStanceSaveStore::SetSlotPrefix(OldPrefix);
				FOpenStanceSaveStore::SetActiveCareerSlot(OldActive);
			}
		}

		static void Clear()
		{
			FOpenStanceSaveStore::Delete(FOpenStanceSaveStore::ProfileSlot());
			for (int32 Index = 0; Index < FOpenStanceSaveStore::CareerSlots; ++Index)
			{
				FOpenStanceSaveStore::Delete(FOpenStanceSaveStore::CareerSlot(Index));
			}
		}

		static void SetProgress(UOpenStanceCareerSave& Career, int32 Level, int32 IntoLevel, EOpenStanceRank Rank, int32 Season, int32 Week)
		{
			Career.Progress.TotalXP = OpenStanceProgression::TotalXPForLevel(Level) + IntoLevel;
			Career.Progress.Level = Level;
			Career.Progress.Rank = Rank;
			const int32 Points = (Level - 1) * OpenStanceProgression::PointsPerLevel;
			Career.Progress.Earned = FOpenStanceAttributeSet::Uniform(Points / FOpenStanceAttributeSet::Num);
			Career.Progress.UnspentPoints = Points % FOpenStanceAttributeSet::Num;
			Career.Career.Season = Season;
			Career.Career.Week = Week;
		}

		UOpenStanceSaveSubsystem* Make(const FString& Kind, const FString& Name, const FOpenStanceFighterAppearance& Look)
		{
			OldPrefix = FOpenStanceSaveStore::GetSlotPrefix();
			OldActive = FOpenStanceSaveStore::GetActiveCareerSlot();
			bActive = true;
			FOpenStanceSaveStore::SetSlotPrefix(TEXT("Capture_"));
			Clear();
			GameInstance.Reset(NewObject<UGameInstance>());
			Saves.Reset(NewObject<UOpenStanceSaveSubsystem>(GameInstance.Get()));
			Saves->LoadAll();

			FOpenStanceFighterAppearance Other = Look;
			Other.Sex = Look.Sex == EOpenStanceSex::Male ? EOpenStanceSex::Female : EOpenStanceSex::Male;
			Other.BodyType = EOpenStanceBodyType::Tall;
			Other.Style = EOpenStanceFightingStyle::Pressure;
			OpenStanceCreatedFighter::Clamp(Other);
			if (UOpenStanceCareerSave* Second = Saves->StartCareer(1, TEXT("Mara Lindqvist"), Other))
			{
				SetProgress(*Second, 3, 140, EOpenStanceRank::White, 1, 2);
				Saves->SaveCareer(EOpenStanceAutosave::WeekEnded);
			}
			if (UOpenStanceCareerSave* First = Saves->StartCareer(0, Name, Look))
			{
				SetProgress(*First, 15, 900, EOpenStanceRank::Blue, 2, 6);
				Saves->SaveCareer(EOpenStanceAutosave::WeekEnded);
			}
			if (Kind == TEXT("damaged"))
			{
				TArray<uint8> Garbage;
				Garbage.Init(0xA5, 200);
				FOpenStanceSaveStore::WriteBytes(FOpenStanceSaveStore::CareerSlot(2), Garbage);
			}
			Saves->OpenCareer(0);
			return Saves.Get();
		}
	};

	TMap<FString, FString> ParseState(const FString& State)
	{
		TMap<FString, FString> Pairs;
		TArray<FString> Entries;
		State.ParseIntoArray(Entries, TEXT(";"));
		for (const FString& Entry : Entries)
		{
			FString Key;
			FString Value;
			if (Entry.Split(TEXT("="), &Key, &Value))
			{
				Pairs.Add(Key.TrimStartAndEnd().ToLower(), Value.TrimStartAndEnd().ToLower());
			}
		}
		return Pairs;
	}

	/** The creator's look keys of a capture state (UOpenStanceMenuCaptureLibrary::CaptureScreen). */
	void ApplyLookState(const TMap<FString, FString>& Options, FOpenStanceFighterAppearance& Look, EOpenStanceSide& Side)
	{
		if (const FString* Value = Options.Find(TEXT("sex")))
		{
			Look.Sex = *Value == TEXT("female") ? EOpenStanceSex::Female : EOpenStanceSex::Male;
		}
		if (const FString* Value = Options.Find(TEXT("body")))
		{
			Look.BodyType = *Value == TEXT("leantall") ? EOpenStanceBodyType::LeanTall : *Value == TEXT("stocky") ? EOpenStanceBodyType::Stocky
				: *Value == TEXT("tall") ? EOpenStanceBodyType::Tall : *Value == TEXT("medium") ? EOpenStanceBodyType::Medium : EOpenStanceBodyType::Compact;
		}
		if (const FString* Value = Options.Find(TEXT("gear")))
		{
			Look.bGearOn = *Value != TEXT("0");
		}
		const auto Index = [&Options](const TCHAR* Key, int32& Out)
		{
			if (const FString* Value = Options.Find(Key))
			{
				Out = FCString::Atoi(**Value);
			}
		};
		Index(TEXT("face"), Look.FaceIndex);
		Index(TEXT("skin"), Look.SkinIndex);
		Index(TEXT("hairstyle"), Look.HairStyleIndex);
		Index(TEXT("hair"), Look.HairIndex);
		Index(TEXT("eyes"), Look.EyeIndex);
		Index(TEXT("righteye"), Look.RightEyeIndex);
		if (const FString* Value = Options.Find(TEXT("style")))
		{
			Look.Style = *Value == TEXT("counter") ? EOpenStanceFightingStyle::Counter : *Value == TEXT("pressure") ? EOpenStanceFightingStyle::Pressure
				: *Value == TEXT("kicker") ? EOpenStanceFightingStyle::Kicker : *Value == TEXT("cutkicker") ? EOpenStanceFightingStyle::CutKicker
				: EOpenStanceFightingStyle::AllRounder;
		}
		if (const FString* Value = Options.Find(TEXT("lead")))
		{
			Look.LeadLeg = *Value == TEXT("left") ? EOpenStanceStance::LeftLead : EOpenStanceStance::RightLead;
		}
		if (const FString* Value = Options.Find(TEXT("guard")))
		{
			Look.StartingGuard = *Value == TEXT("mixed") ? EOpenStanceGuard::Mixed : *Value == TEXT("low") ? EOpenStanceGuard::Low
				: *Value == TEXT("cross") ? EOpenStanceGuard::Cross : EOpenStanceGuard::High;
		}
		if (const FString* Value = Options.Find(TEXT("nation")))
		{
			Look.CountryCode = Value->ToUpper();
		}
		if (const FString* Value = Options.Find(TEXT("preview")))
		{
			Side = *Value == TEXT("hong") ? EOpenStanceSide::Hong : EOpenStanceSide::Chung;
		}
		OpenStanceCreatedFighter::Clamp(Look);
	}

	/** Shaders compiled and textures streamed in, so a capture shows the real materials (not the default checker). */
	void WaitForRendering()
	{
		if (GShaderCompilingManager)
		{
			GShaderCompilingManager->FinishAllCompilation();
		}
		IStreamingManager::Get().StreamAllResources(5.0f);
		FlushRenderingCommands();
	}

	/** The prototype's in-progress match: 7 to 4 in round 2 with 1:12 left, Chung's stamina 58% and Hong's 22%. */
	void ApplyHudSample(UOpenStanceMatchModel& Model)
	{
		const TArray<FOpenStanceFighterProfile>& Roster = OpenStanceMenuContent::GetRoster();
		Model.Reset(Roster[0].Name, Roster[1].Name);
		Model.SetClock(2, 72.0f);
		Model.AddPoints(EOpenStanceSide::Chung, 3, TEXT("Axe kick"), true);
		Model.AddPoints(EOpenStanceSide::Chung, 4, TEXT("Spinning hook"), false);
		Model.AddPoints(EOpenStanceSide::Hong, 4, TEXT("Back kick"), false);
		Model.SetStamina(EOpenStanceSide::Chung, 0.58f);
		Model.SetStamina(EOpenStanceSide::Hong, 0.22f);
		Model.SetCall(TEXT("Head kick"), TEXT("3 points"), TEXT(" · "));
	}
}

bool UOpenStanceMenuCaptureLibrary::CaptureScreen(EOpenStanceMenuScreen Screen, const FString& OutputPath, const FString& State, int32 Width, int32 Height)
{
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!World)
	{
		UE_LOG(LogOpenStanceMenuCapture, Error, TEXT("No editor world to create the widget in"));
		return false;
	}

	// A subsystem on a local player that was never added to a game is enough: it only holds the menu session and the match model
	TStrongObjectPtr<ULocalPlayer> LocalPlayer(NewObject<ULocalPlayer>(GEngine, GEngine->LocalPlayerClass));
	TStrongObjectPtr<UOpenStanceMenuSubsystem> Menu(NewObject<UOpenStanceMenuSubsystem>(LocalPlayer.Get()));
	const TMap<FString, FString> Options = ParseState(State);

	FOpenStanceMenuSession& Session = Menu->GetSession();
	FCaptureSaves CaptureSaves;
	if (const FString* Value = Options.Find(TEXT("saves")))
	{
		Menu->SetSavesForCapture(CaptureSaves.Make(*Value, Session.CareerName, Session.CareerAppearance));
		Menu->SyncCareerFighter();
	}
	if (const FString* Value = Options.Find(TEXT("hub")))
	{
		Session.MainHubIndex = FCString::Atoi(**Value);
	}
	if (const FString* Value = Options.Find(TEXT("controls_tab")))
	{
		Session.ControlsTabIndex = FCString::Atoi(**Value);
	}
	if (const FString* Value = Options.Find(TEXT("options_tab")))
	{
		Session.OptionsTabIndex = FCString::Atoi(**Value);
	}
	if (const FString* Value = Options.Find(TEXT("creator_tab")))
	{
		Session.CreatorTabIndex = FCString::Atoi(**Value);
	}
	if (const FString* Value = Options.Find(TEXT("category")))
	{
		const EOpenStanceSex Sex = *Value == TEXT("women") ? EOpenStanceSex::Female : EOpenStanceSex::Male;
		const TArray<int32> Indices = OpenStanceMenuContent::GetRosterIndices(Sex);
		Session.Category = Sex;
		Session.ChungFighter = Indices[0];
		Session.HongFighter = Indices[1];
		// chung=<n>, hong=<n>: the category's nth fighter on that side
		for (const TCHAR* Side : { TEXT("chung"), TEXT("hong") })
		{
			if (const FString* Pick = Options.Find(Side))
			{
				const int32 Index = FCString::Atoi(**Pick);
				if (Indices.IsValidIndex(Index))
				{
					(FCString::Strcmp(Side, TEXT("chung")) == 0 ? Session.ChungFighter : Session.HongFighter) = Indices[Index];
				}
			}
		}
	}
	ApplyLookState(Options, Session.CareerAppearance, Session.CreatorPreviewSide);
	if (const FString* Value = Options.Find(TEXT("mode")))
	{
		Session.Mode = *Value == TEXT("tournament") ? EOpenStanceMatchMode::Tournament
			: *Value == TEXT("referee") ? EOpenStanceMatchMode::Referee
			: *Value == TEXT("spectator") ? EOpenStanceMatchMode::Spectator
			: EOpenStanceMatchMode::Sparring;
	}
	if (const FString* Value = Options.Find(TEXT("side")))
	{
		Session.PlayerSide = *Value == TEXT("hong") ? EOpenStanceSide::Hong : EOpenStanceSide::Chung;
	}
	if (const FString* Value = Options.Find(TEXT("p2")))
	{
		// A second controller on the Versus screen: in the middle, or on a side (which makes it 1P vs 2P)
		Session.bPlayerTwoHere = true;
		Session.bPlayerTwoSideChosen = *Value != TEXT("middle");
		Session.PlayerTwoSide = *Value == TEXT("chung") ? EOpenStanceSide::Chung : EOpenStanceSide::Hong;
		Menu->SetChoiceIndex(EOpenStanceMenuScreen::Sparring, TEXT("Players"), Session.bPlayerTwoSideChosen ? 1 : 0);
	}
	if (const FString* Value = Options.Find(TEXT("p3")))
	{
		// A third controller (Referee and Spectator Mode): in the middle, or on a side
		Session.bPlayerThreeHere = true;
		Session.bPlayerThreeSideChosen = *Value != TEXT("middle");
		Session.PlayerThreeSide = *Value == TEXT("chung") ? EOpenStanceSide::Chung : EOpenStanceSide::Hong;
	}
	if (const FString* Value = Options.Find(TEXT("p1")))
	{
		// Player 1 in the middle (to officiate) or on a side, overriding versus=side's default of Chung
		Session.bSideChosen = *Value != TEXT("middle");
		Session.PlayerSide = *Value == TEXT("hong") ? EOpenStanceSide::Hong : EOpenStanceSide::Chung;
	}
	if (const FString* Value = Options.Find(TEXT("ready")))
	{
		Session.bPlayerOneReady = Value->Contains(TEXT("1"));
		Session.bPlayerTwoReady = Value->Contains(TEXT("2"));
	}
	if (const FString* Value = Options.Find(TEXT("versus")))
	{
		if (!Options.Contains(TEXT("p1")))
		{
			Session.bSideChosen = *Value != TEXT("sides");
		}
		Session.VersusStage = *Value == TEXT("pick") ? EOpenStanceVersusStage::PickYours
			: *Value == TEXT("opponent") ? EOpenStanceVersusStage::PickOpponent
			: *Value == TEXT("ready") ? EOpenStanceVersusStage::Ready
			: EOpenStanceVersusStage::Sides;
	}
	if (const FString* Value = Options.Find(TEXT("tournament")))
	{
		// A bracket drawn from a fixed seed in the capture's own saves, played on with the players winning (or losing) their
		// pairings; there is no player controller, so the match screen does not come up.
		if (!Options.Contains(TEXT("saves")))
		{
			Menu->SetSavesForCapture(CaptureSaves.Make(TEXT("tournament"), Session.CareerName, Session.CareerAppearance));
		}
		const int32 Size = FCString::Atoi(**Value);
		const TArray<int32> Men = OpenStanceMenuContent::GetRosterIndices(EOpenStanceSex::Male);
		const TArray<int32> Women = OpenStanceMenuContent::GetRosterIndices(EOpenStanceSex::Female);
		Session.Mode = EOpenStanceMatchMode::Tournament;
		Session.bSideChosen = true;
		Session.PlayerSide = EOpenStanceSide::Chung;
		Session.ChungFighter = Men[0];
		if (Options.FindRef(TEXT("players")) == TEXT("2"))
		{
			Session.bPlayerTwoHere = true;
			Session.bPlayerTwoSideChosen = true;
			Session.PlayerTwoSide = EOpenStanceSide::Hong;
			Session.HongFighter = Women[0];
		}
		Menu->SetChoiceIndex(EOpenStanceMenuScreen::Tournament, TEXT("BracketSize"), Size >= 32 ? 2 : Size >= 16 ? 1 : 0);
		Menu->StartTournament(25);
		const FString Progress = Options.FindRef(TEXT("progress"));
		const bool bOut = Progress == TEXT("out");
		int32 Wins = bOut ? 0 : Progress == TEXT("champion") ? MAX_int32 : FCString::Atoi(*Progress);
		while (Menu->GetTournament() && (Wins > 0 || bOut) && Menu->StartNextTournamentMatch())
		{
			// The player's side wins two rounds to one, or (out) loses
			UOpenStanceMatchModel* Model = Menu->GetMatchModel();
			const EOpenStanceSide Player = Session.PlayerSide;
			const EOpenStanceSide Winner = bOut ? (Player == EOpenStanceSide::Chung ? EOpenStanceSide::Hong : EOpenStanceSide::Chung) : Player;
			const EOpenStanceSide Loser = Winner == EOpenStanceSide::Chung ? EOpenStanceSide::Hong : EOpenStanceSide::Chung;
			Model->AddPoints(Winner, 3, TEXT("Head kick"), true);
			Model->AddPoints(Winner, 2, TEXT("Roundhouse kick"), false);
			Model->AddPoints(Loser, 2, TEXT("Roundhouse kick"), false);
			Model->SetRoundResult(1, Winner, TEXT("Points"));
			Model->SetRoundResult(2, Loser, TEXT("Points"));
			Model->SetRoundResult(3, Winner, TEXT("Points"));
			Model->SetMatchResult(Winner, TEXT("Points"));
			Menu->ResumeTournament();
			if (bOut)
			{
				break;
			}
			--Wins;
		}
		if (const FString* Half = Options.Find(TEXT("half")))
		{
			Session.BracketHalf = FCString::Atoi(**Half);
		}
		if (Options.FindRef(TEXT("match")) == TEXT("next"))
		{
			Menu->StartNextTournamentMatch();
		}
	}
	if (const FString* Value = Options.Find(TEXT("sample")))
	{
		UOpenStanceMatchModel* Model = Menu->GetMatchModel();
		const TArray<FOpenStanceFighterProfile>& Roster = OpenStanceMenuContent::GetRoster();
		if (*Value == TEXT("results"))
		{
			Model->Reset(Roster[0].Name, Roster[1].Name);
			Model->PopulateSample();
		}
		else if (*Value == TEXT("career"))
		{
			// The open sample Career's fighter beats a club mate 2-0 with three techniques and no gam-jeom: the XP goes to the
			// capture's own saves, removed afterwards. There is no player controller, so the match screen does not come up.
			Menu->StartCareerBout(1, TEXT("Club Sparring"));
			Model->SetClock(1, 41.0f);
			Model->AddPoints(EOpenStanceSide::Chung, 2, TEXT("Roundhouse kick"), false);
			Model->AddPoints(EOpenStanceSide::Hong, 1, TEXT("Punch"), false);
			Model->AddPoints(EOpenStanceSide::Chung, 3, TEXT("Head kick"), true);
			Model->SetRoundResult(1, EOpenStanceSide::Chung, TEXT("Points"));
			Model->SetClock(2, 28.0f);
			Model->AddPoints(EOpenStanceSide::Chung, 4, TEXT("Back kick"), false);
			Model->AddPoints(EOpenStanceSide::Hong, 2, TEXT("Roundhouse kick"), false);
			Model->SetRoundResult(2, EOpenStanceSide::Chung, TEXT("Points"));
			Model->SetMatchResult(EOpenStanceSide::Chung, TEXT("Points"));
		}
		else
		{
			ApplyHudSample(*Model);
		}
	}

	const FString* FocusOption = Options.Find(TEXT("focus"));
	const bool bShowFocus = !FocusOption || *FocusOption != TEXT("0");

	// A screen, a dialog over a screen (dialog=pause, quit_game or quit_match), or a dialog alone (Screen None)
	TStrongObjectPtr<UOpenStanceScreen> Widget;
	TStrongObjectPtr<UOpenStanceScreen> Dialog;
	TSharedRef<SOverlay> Composite = SNew(SOverlay);
	if (Screen != EOpenStanceMenuScreen::None)
	{
		Widget.Reset(Menu->CreateScreenForCapture(World, Screen));
		if (!Widget.IsValid())
		{
			UE_LOG(LogOpenStanceMenuCapture, Error, TEXT("No screen class for %s"), *UEnum::GetValueAsString(Screen));
			return false;
		}
		Composite->AddSlot()[Widget->TakeWidget()];
		if (bShowFocus)
		{
			Widget->PreviewFocus();
		}
	}
	if (const FString* DialogOption = Options.Find(TEXT("dialog")))
	{
		FOpenStanceDialogRequest Request = *DialogOption == TEXT("quit_game") ? Menu->MakeQuitGameRequest()
			: *DialogOption == TEXT("quit_match") ? Menu->MakeQuitMatchRequest()
			: *DialogOption == TEXT("tournament") ? Menu->MakeTournamentRequest()
			: Menu->MakePauseRequest();
		Dialog.Reset(Menu->CreateDialogForCapture(World, MoveTemp(Request)));
		Composite->AddSlot()[Dialog->TakeWidget()];
		if (bShowFocus)
		{
			Dialog->PreviewFocus();
		}
	}
	const TSharedRef<SWidget> SlateWidget = Composite;

	// Slate applies the display gamma itself, so the target is linear: a gamma-tagged target would encode twice
	TStrongObjectPtr<UTextureRenderTarget2D> Target(NewObject<UTextureRenderTarget2D>());
	Target->InitCustomFormat(Width, Height, PF_B8G8R8A8, true);

	FWidgetRenderer Renderer(true);

	// Wrapped text and flow layouts size themselves from the width they were given the frame before, so draw a few
	// frames and keep the last, as a running game would show
	for (int32 Frame = 0; Frame < 3; ++Frame)
	{
		Renderer.DrawWidget(Target.Get(), SlateWidget, FVector2D(Width, Height), 0.0f);
		// Materials drawn by Slate (the fighter portraits) compile on first use; wait so the kept frame shows them
		WaitForRendering();
	}
	FlushRenderingCommands();

	IFileManager::Get().MakeDirectory(*FPaths::GetPath(OutputPath), true);
	const TUniquePtr<FArchive> Archive(IFileManager::Get().CreateFileWriter(*OutputPath));
	if (!Archive.IsValid() || !FImageUtils::ExportRenderTarget2DAsPNG(Target.Get(), *Archive))
	{
		UE_LOG(LogOpenStanceMenuCapture, Error, TEXT("Could not write %s"), *OutputPath);
		return false;
	}
	return true;
}

FString UOpenStanceMenuCaptureLibrary::CaptureCreatedFighter(const FString& State, bool bFaceLeft, float Seconds, const FString& OutputPath)
{
	FOpenStanceFighterAppearance Look;
	EOpenStanceSide Side = EOpenStanceSide::Chung;
	ApplyLookState(ParseState(State), Look, Side);
	return CaptureStudio([&Look, Side](UOpenStanceFighterStudio& Studio) { Studio.SetCreatedFighter(Look, Side); }, bFaceLeft, Seconds, OutputPath)
		+ FString::Printf(TEXT("; face %s"), *OpenStanceCreatedFighter::GetFaceKey(Look));
}

FString UOpenStanceMenuCaptureLibrary::CaptureFighterStudio(EOpenStanceBodyType BodyType, EOpenStanceSex Sex, bool bFaceLeft, float Seconds, const FString& OutputPath)
{
	return CaptureStudio([BodyType, Sex](UOpenStanceFighterStudio& Studio) { Studio.SetFighter(BodyType, Sex); }, bFaceLeft, Seconds, OutputPath);
}

FString UOpenStanceMenuCaptureLibrary::CaptureStudio(TFunctionRef<void(UOpenStanceFighterStudio&)> Show, bool bFaceLeft, float Seconds, const FString& OutputPath)
{
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	TStrongObjectPtr<UOpenStanceFighterStudio> Studio(NewObject<UOpenStanceFighterStudio>());
	if (!Studio->Init(World, bFaceLeft))
	{
		return TEXT("studio could not be built");
	}
	Show(*Studio);
	// The first frames compile the fighter's materials and stream its textures (and make the grooms' render data); the
	// rest let temporal anti-aliasing settle the hair cards' dithered edges, as a live preview does over its frames.
	for (int32 Frame = 0; Frame < 16; ++Frame)
	{
		Studio->Update(Seconds);
		WaitForRendering();
	}

	FString Summary;
	TArray<FLinearColor> Depth;
	if (FTextureRenderTargetResource* Resource = Studio->GetDepthTarget()->GameThread_GetRenderTargetResource())
	{
		Resource->ReadLinearColorPixels(Depth);
	}
	float Min = TNumericLimits<float>::Max(), Max = TNumericLimits<float>::Lowest();
	int32 Near = 0;
	for (const FLinearColor& Pixel : Depth)
	{
		Min = FMath::Min(Min, Pixel.R);
		Max = FMath::Max(Max, Pixel.R);
		Near += Pixel.R < 10000.0f ? 1 : 0;
	}
	Summary = FString::Printf(TEXT("depth %d px, min %.1f, max %.1f, fighter %.1f%%"), Depth.Num(), Min, Max,
		Depth.Num() ? 100.0f * Near / Depth.Num() : 0.0f);

	IFileManager::Get().MakeDirectory(*FPaths::GetPath(OutputPath), true);
	const TUniquePtr<FArchive> Archive(IFileManager::Get().CreateFileWriter(*OutputPath));
	if (!Archive.IsValid() || !FImageUtils::ExportRenderTarget2DAsPNG(Studio->GetColorTarget(), *Archive))
	{
		Summary += TEXT("; colour PNG not written");
	}
	Studio->Shutdown();
	return Summary;
}
