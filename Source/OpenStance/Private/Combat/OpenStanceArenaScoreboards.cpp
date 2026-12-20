#include "Combat/OpenStanceArenaScoreboards.h"

#include "Combat/OpenStanceArenaMat.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Canvas.h"
#include "Engine/CanvasRenderTarget2D.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Menu/OpenStanceMatchModel.h"
#include "Menu/OpenStanceMenuSubsystem.h"

const TCHAR* UOpenStanceArenaScoreboards::ScreenMaterialName = TEXT("MI_ScreenScoreboard");

namespace
{
	/** 2.5 : 1, the screens' canvas (4 m × 1.6 m, 1.2 × 0.48, 6 × 2.4). */
	constexpr int32 TargetWidth = 1000;
	constexpr int32 TargetHeight = 400;

	/** Redraw checks per second: the clock shows whole seconds. */
	constexpr float CheckSeconds = 0.1f;

	const FLinearColor ChungBlue(0.03f, 0.18f, 0.75f);
	const FLinearColor HongRed(0.80f, 0.04f, 0.04f);
	const FLinearColor Panel(0.01f, 0.01f, 0.012f);
	const FLinearColor Amber(1.0f, 0.62f, 0.05f);

	FString ShortName(const FString& Name)
	{
		// Scoreboards show the family name, as WT broadcasts do: "Min-jun Park" is PARK.
		FString Last = Name;
		int32 Space = INDEX_NONE;
		if (Name.FindLastChar(TEXT(' '), Space))
		{
			Last = Name.Mid(Space + 1);
		}
		return Last.ToUpper().Left(12);
	}
}

FString FOpenStanceScoreboardFace::FormatClock(float Seconds)
{
	const int32 Whole = FMath::Max(0, FMath::CeilToInt(Seconds));
	return FString::Printf(TEXT("%d:%02d"), Whole / 60, Whole % 60);
}

FOpenStanceScoreboardFace FOpenStanceScoreboardFace::FromModel(const UOpenStanceMatchModel& Model)
{
	FOpenStanceScoreboardFace Face;
	Face.ChungName = ShortName(Model.GetFighterName(EOpenStanceSide::Chung));
	Face.HongName = ShortName(Model.GetFighterName(EOpenStanceSide::Hong));
	Face.ChungScore = Model.GetScore(EOpenStanceSide::Chung);
	Face.HongScore = Model.GetScore(EOpenStanceSide::Hong);
	Face.ChungGamJeom = Model.GetGamJeom(EOpenStanceSide::Chung);
	Face.HongGamJeom = Model.GetGamJeom(EOpenStanceSide::Hong);
	Face.ChungRoundWins = Model.GetRoundWins(EOpenStanceSide::Chung);
	Face.HongRoundWins = Model.GetRoundWins(EOpenStanceSide::Hong);

	if (Model.IsFinished())
	{
		Face.Status = TEXT("FINAL");
		Face.Clock = FormatClock(0.0f);
	}
	else if (Model.IsInCeremony())
	{
		Face.Status = TEXT("READY");
		Face.Clock = FormatClock(Model.GetTimeRemaining());
	}
	else if (Model.IsInBreak())
	{
		Face.Status = TEXT("BREAK");
		Face.Clock = FormatClock(Model.GetBreakSecondsLeft());
	}
	else
	{
		Face.Status = FString::Printf(TEXT("ROUND %d"), Model.GetRound());
		Face.Clock = FormatClock(Model.GetTimeRemaining());
	}
	return Face;
}

bool FOpenStanceScoreboardFace::operator==(const FOpenStanceScoreboardFace& Other) const
{
	return ChungName == Other.ChungName && HongName == Other.HongName && ChungScore == Other.ChungScore && HongScore == Other.HongScore
		&& ChungGamJeom == Other.ChungGamJeom && HongGamJeom == Other.HongGamJeom && ChungRoundWins == Other.ChungRoundWins
		&& HongRoundWins == Other.HongRoundWins && Status == Other.Status && Clock == Other.Clock;
}

bool UOpenStanceArenaScoreboards::IsMatchScreen(const FVector& Screen, const FVector& MatchMat, TConstArrayView<FVector> Mats)
{
	if (Mats.Num() < 2)
	{
		return true;
	}
	const FVector* Nearest = nullptr;
	for (const FVector& Mat : Mats)
	{
		if (!Nearest || FVector::DistSquared2D(Mat, Screen) < FVector::DistSquared2D(*Nearest, Screen))
		{
			Nearest = &Mat;
		}
	}
	return FVector::Dist2D(*Nearest, MatchMat) < 1.0;
}

bool UOpenStanceArenaScoreboards::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && !IsRunningDedicatedServer();
}

void UOpenStanceArenaScoreboards::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (UWorld::RemovePIEPrefix(InWorld.GetMapName()) == TEXT("L_MainMenu"))
	{
		return;
	}

	// The match's mat: the one nearest the player's start, as the match places itself (FindArenaOrigin).
	const TArray<FVector> Mats = OpenStanceArenaMat::FindOctagons(&InWorld);
	FVector Start = FVector::ZeroVector;
	if (TActorIterator<APlayerStart> PlayerStart(&InWorld); PlayerStart)
	{
		Start = PlayerStart->GetActorLocation();
	}
	FVector MatchMat = Start;
	OpenStanceArenaMat::Find(&InWorld, Start, MatchMat);

	int32 OtherCourts = 0;
	for (TActorIterator<AActor> It(&InWorld); It; ++It)
	{
		TInlineComponentArray<UStaticMeshComponent*> Meshes(*It);
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			bool bOtherCourt = false;
			for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot)
			{
				UMaterialInterface* Material = Mesh->GetMaterial(Slot);
				if (!Material || !Material->GetName().StartsWith(ScreenMaterialName))
				{
					continue;
				}
				if (!IsMatchScreen(Mesh->GetComponentLocation(), MatchMat, Mats))
				{
					bOtherCourt = true;
					continue;
				}
				if (!Target)
				{
					Target = Cast<UCanvasRenderTarget2D>(UCanvasRenderTarget2D::CreateCanvasRenderTarget2D(this, UCanvasRenderTarget2D::StaticClass(), TargetWidth, TargetHeight));
					if (!Target)
					{
						return;
					}
					Target->OnCanvasRenderTargetUpdate.AddDynamic(this, &UOpenStanceArenaScoreboards::DrawFace);
				}
				UMaterialInstanceDynamic* Screen = Mesh->CreateDynamicMaterialInstance(Slot, Material);
				Screen->SetTextureParameterValue(TEXT("Texture"), Target);
				Screens.Add(Screen);
			}
			OtherCourts += bOtherCourt ? 1 : 0;
		}
	}
	UE_LOG(LogTemp, Log, TEXT("OpenStance: %d arena scoreboard screen(s) live in %s, %d on other courts left as they are"),
		Screens.Num(), *InWorld.GetMapName(), OtherCourts);
}

UOpenStanceMatchModel* UOpenStanceArenaScoreboards::FindModel() const
{
	const UWorld* World = GetWorld();
	ULocalPlayer* LocalPlayer = World ? World->GetFirstLocalPlayerFromController() : nullptr;
	UOpenStanceMenuSubsystem* Menu = LocalPlayer ? LocalPlayer->GetSubsystem<UOpenStanceMenuSubsystem>() : nullptr;
	return Menu ? Menu->GetMatchModel() : nullptr;
}

void UOpenStanceArenaScoreboards::Tick(float DeltaTime)
{
	SinceCheck += DeltaTime;
	if (!Target || (bDrawnOnce && SinceCheck < CheckSeconds))
	{
		return;
	}
	SinceCheck = 0.0f;

	const UOpenStanceMatchModel* Model = FindModel();
	const FOpenStanceScoreboardFace Face = Model ? FOpenStanceScoreboardFace::FromModel(*Model) : FOpenStanceScoreboardFace();
	if (!bDrawnOnce || Face != Shown)
	{
		Shown = Face;
		bDrawnOnce = true;
		Target->UpdateResource();
	}
}

TStatId UOpenStanceArenaScoreboards::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UOpenStanceArenaScoreboards, STATGROUP_Tickables);
}

void UOpenStanceArenaScoreboards::DrawFace(UCanvas* Canvas, int32 Width, int32 Height)
{
	UFont* Font = GEngine ? GEngine->GetLargeFont() : nullptr;
	if (!Canvas || !Font)
	{
		return;
	}
	const float W = Width;
	const float H = Height;
	const float Top = H * 0.24f;

	auto Box = [Canvas](float X, float Y, float BoxW, float BoxH, const FLinearColor& Colour)
	{
		FCanvasTileItem Tile(FVector2D(X, Y), FVector2D(BoxW, BoxH), Colour);
		Tile.BlendMode = SE_BLEND_Opaque;
		Canvas->DrawItem(Tile);
	};
	auto Text = [Canvas, Font](const FString& Words, float X, float Y, float Scale, const FLinearColor& Colour, bool bCentre)
	{
		FCanvasTextItem Item(FVector2D(X, Y), FText::FromString(Words), Font, Colour);
		Item.Scale = FVector2D(Scale, Scale);
		Item.bCentreX = bCentre;
		Item.bCentreY = true;
		Canvas->DrawItem(Item);
	};

	// Black panel, Chung on the left in blue, Hong on the right in red (GDD 1.10), the clock in the middle band.
	Box(0, 0, W, H, Panel);
	Box(0, Top, W * 0.40f, H - Top, ChungBlue);
	Box(W * 0.60f, Top, W * 0.40f, H - Top, HongRed);

	Text(Shown.Status, W * 0.5f, Top * 0.5f, 2.2f, Amber, true);
	Text(Shown.ChungName, W * 0.20f, Top * 0.5f, 2.0f, FLinearColor::White, true);
	Text(Shown.HongName, W * 0.80f, Top * 0.5f, 2.0f, FLinearColor::White, true);

	const float ScoreY = Top + (H - Top) * 0.45f;
	Text(FString::FromInt(Shown.ChungScore), W * 0.20f, ScoreY, 9.0f, FLinearColor::White, true);
	Text(FString::FromInt(Shown.HongScore), W * 0.80f, ScoreY, 9.0f, FLinearColor::White, true);
	Text(Shown.Clock, W * 0.5f, ScoreY, 5.0f, Amber, true);

	const float FootY = H - (H - Top) * 0.12f;
	Text(FString::Printf(TEXT("GJ %d   W %d"), Shown.ChungGamJeom, Shown.ChungRoundWins), W * 0.20f, FootY, 1.6f, FLinearColor::White, true);
	Text(FString::Printf(TEXT("GJ %d   W %d"), Shown.HongGamJeom, Shown.HongRoundWins), W * 0.80f, FootY, 1.6f, FLinearColor::White, true);
}
