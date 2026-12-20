#include "Menu/Screens/OpenStanceCareerScreen.h"

#include "Menu/OpenStanceMenuContent.h"
#include "Menu/OpenStanceMenuSubsystem.h"
#include "Menu/OpenStanceMenuTheme.h"
#include "Menu/Slate/SOpenStanceFrame.h"
#include "Menu/Slate/SOpenStanceItems.h"
#include "Career/OpenStanceProgression.h"
#include "Save/OpenStanceSaveSubsystem.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"

using namespace OpenStanceMenu;
using namespace OpenStanceMenuWidgets;

namespace
{
	enum class EWeekKind : uint8
	{
		Training,
		Event,
		Grading
	};

	struct FWeek
	{
		FString Label;
		EWeekKind Kind;
		FString Name;
	};

	/** One week in the season calendar (.wk). */
	TSharedRef<SWidget> MakeWeek(const FWeek& Week, bool bCurrent)
	{
		FLinearColor Fill = Palette::Panel2;
		FLinearColor TextColor = Palette::Bone;
		if (Week.Kind == EWeekKind::Event)
		{
			Fill = Palette::HongDark;
			TextColor = FLinearColor::White;
		}
		else if (Week.Kind == EWeekKind::Grading)
		{
			Fill = Palette::ChungDark;
			TextColor = FLinearColor::White;
		}

		return SNew(SOpenStanceFrame)
			.Fill(Palette::Panel)
			.OutlineColor(bCurrent ? Palette::Warn : FLinearColor::Transparent)
			.OutlineThickness(U(0.25f))
			.Padding(FMargin(U(0.8f)))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeText(Week.Label, { EFont::Display, 1.2f, 0.1f, false }, Palette::Bone)
				]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0.0f, U(0.4f), 0.0f, 0.0f)
				[
					SNew(SOpenStanceFrame)
					.Fill(Fill)
					.Padding(FMargin(U(0.5f), U(0.3f)))
					[
						MakeText(Week.Name, { EFont::Body, 1.0f }, TextColor)
					]
				]
			];
	}
}

FReply UOpenStanceCareerScreen::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Gamepad_FaceButton_Top || Key == EKeys::Y)
	{
		UOpenStanceMenuSubsystem* Menu = GetMenu();
		UOpenStanceSaveSubsystem* Saves = Menu ? Menu->GetSaves() : nullptr;
		if (Saves && Saves->EndCareerWeek())
		{
			Menu->ReplaceScreen(EOpenStanceMenuScreen::Career);   // shows the new week
		}
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

TArray<FOpenStanceHint> UOpenStanceCareerScreen::GetHints() const
{
	return
	{
		{ TEXT("A"), EOpenStanceGlyphLook::A, TEXT("Select") },
		{ TEXT("B"), EOpenStanceGlyphLook::B, TEXT("Back") },
		{ TEXT("Y"), EOpenStanceGlyphLook::Y, TEXT("Advance Week") }
	};
}

TSharedRef<SWidget> UOpenStanceCareerScreen::BuildContent()
{
	const UOpenStanceMenuSubsystem* Menu = GetMenu();
	const FString Name = Menu ? Menu->GetSession().CareerName : FString(TEXT("Jae-won Choi"));

	// The open Career's fighter: rank, overall rating, level and week (Save/OpenStanceSaveData.h).
	const UOpenStanceSaveSubsystem* Saves = Menu ? Menu->GetSaves() : nullptr;
	const UOpenStanceCareerSave* Career = Saves ? Saves->GetCareer() : nullptr;
	const FString Rank = OpenStanceProgression::RankName(Career ? Career->Progress.Rank : EOpenStanceRank::White);
	const int32 Overall = OpenStanceProgression::Overall(Career ? Career->GetRatings() : OpenStanceProgression::StartingRatings(
		Menu ? Menu->GetSession().CareerAppearance.BodyType : EOpenStanceBodyType::Medium, Menu ? Menu->GetSession().CareerAppearance.Style : EOpenStanceFightingStyle::Counter));
	const int32 Level = Career ? Career->Progress.Level : 1;
	const int32 IntoLevel = Career ? Career->Progress.TotalXP - OpenStanceProgression::TotalXPForLevel(Level) : 0;
	const int32 LevelSpan = OpenStanceProgression::XPToNextLevel(Level);
	const float LevelFraction = LevelSpan > 0 ? FMath::Clamp(static_cast<float>(IntoLevel) / LevelSpan, 0.0f, 1.0f) : 1.0f;
	const int32 Season = Career ? Career->Career.Season : 1;
	const int32 Week = Career ? Career->Career.Week : 1;
	FString Initials;
	TArray<FString> Words;
	Name.ParseIntoArrayWS(Words);
	for (int32 Index = 0; Index < FMath::Min(2, Words.Num()); ++Index)
	{
		Initials += Words[Index].Left(1).ToUpper();
	}

	const auto Open = [this](EOpenStanceMenuScreen Screen)
	{
		return FSimpleDelegate::CreateWeakLambda(this, [this, Screen]()
		{
			if (UOpenStanceMenuSubsystem* MenuSubsystem = GetMenu())
			{
				MenuSubsystem->ShowScreen(Screen);
			}
		});
	};

	TSharedPtr<SOpenStanceInteractive> FirstItem;
	TSharedRef<SVerticalBox> Actions = SNew(SVerticalBox);
	const auto AddAction = [&Actions, &FirstItem](const TSharedRef<SOpenStanceOption>& Item)
	{
		if (!FirstItem.IsValid())
		{
			FirstItem = Item;
		}
		Actions->AddSlot().AutoHeight().Padding(0.0f, U(0.55f), 0.0f, 0.0f)
		[
			Item
		];
	};
	// A friendly with a club mate (GDD 4.3) at the club, in the fighter's own dobok and look, for XP (GDD 5.1).
	// Seven actions fit above the hint bar with a little less padding than an option's default.
	const FMargin ActionPadding(U(1.6f), U(0.8f));
	AddAction(SNew(SOpenStanceOption).Padding(ActionPadding).Label(TEXT("Club Sparring")).Small(OpenStanceMenuContent::GetCareerVenue(1))
		.Locked(!Career)
		.OnPressed(FSimpleDelegate::CreateWeakLambda(this, [this]()
		{
			if (UOpenStanceMenuSubsystem* MenuSubsystem = GetMenu())
			{
				MenuSubsystem->StartCareerBout(1, TEXT("Club Sparring"));
			}
		})));
	AddAction(SNew(SOpenStanceOption).Padding(ActionPadding).Label(TEXT("Training Slots")));
	AddAction(SNew(SOpenStanceOption).Padding(ActionPadding).Label(TEXT("Enter Event")).Small(TEXT("City Open")));
	AddAction(SNew(SOpenStanceOption).Padding(ActionPadding).Label(TEXT("Grading")));
	AddAction(SNew(SOpenStanceOption).Padding(ActionPadding).Label(TEXT("Post-Match Review")));
	AddAction(SNew(SOpenStanceOption).Padding(ActionPadding).Label(TEXT("Fighter Creator")).Small(TEXT("Look and Gear")).OnPressed(Open(EOpenStanceMenuScreen::Customize)));
	AddAction(SNew(SOpenStanceOption).Padding(ActionPadding).Label(TEXT("Long-Term Career")).TagWidget(FutureTag()).OnPressed(Open(EOpenStanceMenuScreen::LongTerm)));
	SetDefaultFocus(FirstItem);

	const TArray<FWeek> Weeks =
	{
		{ TEXT("Wk 1"), EWeekKind::Training, TEXT("Footwork Block") },
		{ TEXT("Wk 2"), EWeekKind::Training, TEXT("Sparring Block") },
		{ TEXT("Wk 3"), EWeekKind::Event, TEXT("City Open") },
		{ TEXT("Wk 4"), EWeekKind::Training, TEXT("Rest") },
		{ TEXT("Wk 5"), EWeekKind::Training, TEXT("Kick Power") },
		{ TEXT("Wk 6"), EWeekKind::Grading, TEXT("Grading: Blue Belt") },
		{ TEXT("Wk 7"), EWeekKind::Training, TEXT("Counter Drills") },
		{ TEXT("Wk 8"), EWeekKind::Event, TEXT("Regional Cup") }
	};
	// The sample calendar until the Career calendar arrives (issue #31): the current week on its eight-week strip.
	const int32 CurrentWeek = (Week - 1) % Weeks.Num();

	TSharedRef<SVerticalBox> Calendar = SNew(SVerticalBox);
	for (int32 Row = 0; Row < 2; ++Row)
	{
		TSharedRef<SHorizontalBox> RowBox = SNew(SHorizontalBox);
		for (int32 Column = 0; Column < 4; ++Column)
		{
			const int32 WeekIndex = Row * 4 + Column;
			RowBox->AddSlot().FillWidth(1.0f).Padding(Column == 0 ? 0.0f : U(0.6f), 0.0f, 0.0f, 0.0f)
			[
				MakeWeek(Weeks[WeekIndex], WeekIndex == CurrentWeek)
			];
		}
		Calendar->AddSlot().FillHeight(1.0f).Padding(0.0f, Row == 0 ? 0.0f : U(0.6f), 0.0f, 0.0f)
		[
			RowBox
		];
	}

	TSharedRef<SWidget> Body = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			Head(TEXT("Progress"), TEXT("Career"))
		]
		+ SVerticalBox::Slot().FillHeight(1.0f).Padding(0.0f, U(1.6f), 0.0f, 0.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SBox).WidthOverride(U(26.0f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						Card(Name,
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, U(0.8f), 0.0f)[Tag(TEXT("Your Fighter"))]
								+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, U(0.8f), 0.0f)[Tag(Rank)]
								+ SHorizontalBox::Slot().AutoWidth()[Tag(FString::Printf(TEXT("OVR %d"), Overall))]
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, U(0.7f), 0.0f, 0.0f)
							[
								StatRow(FString::Printf(TEXT("Level %d"), Level), Bar(LevelFraction, Palette::Ok),
									LevelSpan > 0 ? FString::Printf(TEXT("%d%%"), FMath::FloorToInt(LevelFraction * 100.0f)) : FString(TEXT("Max")))
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, U(0.5f), 0.0f, 0.0f)
							[
								Paragraph(LevelSpan > 0
									? FString::Printf(TEXT("Season %d · Week %d · %d XP to level %d"), Season, Week, LevelSpan - IntoLevel, Level + 1)
									: FString::Printf(TEXT("Season %d · Week %d"), Season, Week), 1.0f, Palette::Mute)
							])
					]
					+ SVerticalBox::Slot().AutoHeight()
					[
						Actions
					]
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(U(2.4f), 0.0f, 0.0f, 0.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, U(0.8f))
				[
					Kicker(TEXT("Season Calendar · Sample"))
				]
				+ SVerticalBox::Slot().FillHeight(1.0f)
				[
					Calendar
				]
			]
		];

	return SNew(SOverlay)
		+ SOverlay::Slot()
		[
			Body
		]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top)
		[
			PlayerBar(Name, FString::Printf(TEXT("Your Fighter · %s · OVR %d"), *Rank, Overall), Initials)
		];
}
