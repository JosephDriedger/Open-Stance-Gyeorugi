#include "Menu/Screens/OpenStanceCustomizeScreen.h"

#include "Menu/OpenStanceCreatedFighter.h"
#include "Menu/OpenStanceMenuContent.h"
#include "Menu/OpenStanceMenuSubsystem.h"
#include "Menu/OpenStanceMenuTheme.h"
#include "Menu/Slate/SOpenStanceArt.h"
#include "Menu/Slate/SOpenStanceFighterRender.h"
#include "Menu/Slate/SOpenStanceFrame.h"
#include "Menu/Slate/SOpenStanceItems.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"

using namespace OpenStanceMenu;
using namespace OpenStanceMenuWidgets;

TArray<FOpenStanceHint> UOpenStanceCustomizeScreen::GetHints() const
{
	return SelectHints();
}

FOpenStanceFighterAppearance& UOpenStanceCustomizeScreen::GetAppearance() const
{
	static FOpenStanceFighterAppearance Fallback;
	UOpenStanceMenuSubsystem* Menu = GetMenu();
	return Menu ? Menu->GetSession().CareerAppearance : Fallback;
}

TSharedRef<SOpenStanceOption> UOpenStanceCustomizeScreen::BuildChoiceRow(const FString& Label, const TArray<FString>& Values, TFunction<int32()> Get, TFunction<void(int32)> Set)
{
	const auto Cycle = [Values, Get, Set](int32 Direction)
	{
		Set((Get() + Direction + Values.Num()) % Values.Num());
	};
	return SNew(SOpenStanceOption)
		.Label(Label)
		.Value_Lambda([Values, Get]() { return Values.IsValidIndex(Get()) ? Values[Get()] : FString(); })
		.OnPressed(FSimpleDelegate::CreateWeakLambda(this, [Cycle]() { Cycle(1); }))
		.OnStep(FOpenStanceStepDelegate::CreateWeakLambda(this, [Cycle](int32 Direction) { Cycle(Direction); }));
}

TSharedRef<SWidget> UOpenStanceCustomizeScreen::BuildSwatchGroup(const FString& Title, const TArray<FLinearColor>& Colours, TFunction<int32()> Get, TFunction<void(int32)> Set)
{
	TSharedRef<SWrapBox> Swatches = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(U(0.6f), U(0.6f)));
	for (int32 Index = 0; Index < Colours.Num(); ++Index)
	{
		Swatches->AddSlot()
		[
			SNew(SOpenStanceSwatch)
			.Color(Colours[Index])
			.Selected_Lambda([Get, Index]() { return Get() == Index; })
			.OnPressed(FSimpleDelegate::CreateWeakLambda(this, [Set, Index]() { Set(Index); }))
		];
	}

	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, U(0.7f))
		[
			MakeText(Title, { EFont::Display, 1.6f, 0.08f, true }, Palette::Mute)
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			Swatches
		];
}

TSharedRef<SWidget> UOpenStanceCustomizeScreen::BuildContent()
{
	TWeakObjectPtr<UOpenStanceCustomizeScreen> WeakThis(this);
	const auto Appearance = [WeakThis]() -> FOpenStanceFighterAppearance&
	{
		static FOpenStanceFighterAppearance Fallback;
		const UOpenStanceCustomizeScreen* Screen = WeakThis.Get();
		return Screen ? Screen->GetAppearance() : Fallback;
	};
	const auto PreviewSide = [WeakThis]() -> EOpenStanceSide
	{
		const UOpenStanceCustomizeScreen* Screen = WeakThis.Get();
		const UOpenStanceMenuSubsystem* Menu = Screen ? Screen->GetMenu() : nullptr;
		return Menu ? Menu->GetSession().CreatorPreviewSide : EOpenStanceSide::Chung;
	};
	// "Saved" until the next change.
	const TSharedRef<FString> Status = MakeShared<FString>();
	const auto Change = [Appearance, Status](TFunction<void(FOpenStanceFighterAppearance&)> Edit)
	{
		Edit(Appearance());
		OpenStanceCreatedFighter::Clamp(Appearance());
		Status->Reset();
	};
	OpenStanceCreatedFighter::Clamp(Appearance());

	// Preview: the fighter itself (UOpenStanceFighterStudio), the flat silhouette where it cannot be rendered.
	const TArray<OpenStanceCreatedFighter::FSkin>& Skins = OpenStanceCreatedFighter::GetSkins();
	const TArray<OpenStanceCreatedFighter::FHairColour>& HairColours = OpenStanceCreatedFighter::GetHairColours();
	const TArray<OpenStanceCreatedFighter::FEyeColour>& EyeColours = OpenStanceCreatedFighter::GetEyeColours();
	const auto Swatch = [](const auto& List, int32 Index, const FLinearColor& Default) { return List.IsValidIndex(Index) ? List[Index].Swatch : Default; };
	const TSharedRef<SWidget> Silhouette = SNew(SOpenStanceFighterFigure)
		.BodyColor_Lambda([PreviewSide]() { return PreviewSide() == EOpenStanceSide::Hong ? Palette::Hong : Palette::Chung; })
		.TrimColor_Lambda([PreviewSide]() { return PreviewSide() == EOpenStanceSide::Hong ? Palette::HongDark : Palette::ChungDark; })
		.SkinColor_Lambda([Appearance, &Skins, Swatch]() { return Swatch(Skins, Appearance().SkinIndex, FLinearColor::Gray); })
		.HairColor_Lambda([Appearance, &HairColours, Swatch]() { return Swatch(HairColours, Appearance().HairIndex, FLinearColor::Black); })
		.GearOn_Lambda([Appearance]() { return Appearance().bGearOn; })
		.Sex_Lambda([Appearance]() { return Appearance().Sex; });
	const TSharedRef<SWidget> Preview = SNew(SOpenStanceFighterRender)
		.BodyType_Lambda([Appearance]() { return Appearance().BodyType; })
		.Sex_Lambda([Appearance]() { return Appearance().Sex; })
		.CreatedLook_Lambda([Appearance]() { return TOptional<FOpenStanceFighterAppearance>(Appearance()); })
		.Side_Lambda(PreviewSide)
		.World(GetWorld())
		.Fallback()
		[
			Silhouette
		];

	const auto MakeToggle = [this](const FString& Label, TFunction<bool()> IsCurrent, TFunction<void()> Pick)
	{
		return SNew(SOpenStanceOption)
			.Label(Label)
			.CenterLabel(true)
			.FontSize(1.5f)
			.Current_Lambda([IsCurrent]() { return IsCurrent(); })
			.OnPressed(FSimpleDelegate::CreateWeakLambda(this, [Pick]() { Pick(); }));
	};
	const auto SetSide = [WeakThis](EOpenStanceSide Side)
	{
		UOpenStanceCustomizeScreen* Screen = WeakThis.Get();
		if (UOpenStanceMenuSubsystem* Menu = Screen ? Screen->GetMenu() : nullptr)
		{
			Menu->GetSession().CreatorPreviewSide = Side;
		}
	};

	TSharedRef<SOpenStanceOption> SexRow = BuildChoiceRow(TEXT("Sex"), { TEXT("Male"), TEXT("Female") },
		[Appearance]() { return static_cast<int32>(Appearance().Sex); },
		[Change](int32 Index) { Change([Index](FOpenStanceFighterAppearance& Look) { Look.Sex = static_cast<EOpenStanceSex>(Index); }); });
	// GDD 5.4.2's order, shortest to tallest, which is not the enum's (Medium was added last so saves keep their values).
	static const EOpenStanceBodyType BodyOrder[] = { EOpenStanceBodyType::Compact, EOpenStanceBodyType::Medium, EOpenStanceBodyType::Stocky,
		EOpenStanceBodyType::LeanTall, EOpenStanceBodyType::Tall };
	TArray<FString> BodyNames;
	for (const EOpenStanceBodyType Body : BodyOrder)
	{
		BodyNames.Add(OpenStanceMenuContent::GetBodyTypeName(Body));
	}
	TSharedRef<SWidget> BodyRow = BuildChoiceRow(TEXT("Body Type"), BodyNames,
		[Appearance]()
		{
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(BodyOrder); ++Index)
			{
				if (BodyOrder[Index] == Appearance().BodyType)
				{
					return Index;
				}
			}
			return 0;
		},
		[Change](int32 Index) { Change([Index](FOpenStanceFighterAppearance& Look) { Look.BodyType = BodyOrder[FMath::Clamp(Index, 0, static_cast<int32>(UE_ARRAY_COUNT(BodyOrder)) - 1)]; }); });
	// The build's premade faces (MetaHuman faces are made in MetaHuman Creator, not blended in the game).
	TSharedRef<SWidget> FaceRow = BuildChoiceRow(TEXT("Face"), { TEXT("Face 1"), TEXT("Face 2"), TEXT("Face 3") },
		[Appearance]() { return Appearance().FaceIndex; },
		[Change](int32 Index) { Change([Index](FOpenStanceFighterAppearance& Look) { Look.FaceIndex = Index; }); });
	TArray<FString> StyleNames;
	for (const OpenStanceCreatedFighter::FHairStyle& Style : OpenStanceCreatedFighter::GetHairStyles())
	{
		StyleNames.Add(Style.Name);
	}
	if (StyleNames.IsEmpty())
	{
		StyleNames.Add(TEXT("Own"));
	}
	TSharedRef<SWidget> HairRow = BuildChoiceRow(TEXT("Hairstyle"), StyleNames,
		[Appearance]() { return Appearance().HairStyleIndex; },
		[Change](int32 Index) { Change([Index](FOpenStanceFighterAppearance& Look) { Look.HairStyleIndex = Index; }); });
	TSharedRef<SWidget> StyleRow = BuildChoiceRow(TEXT("Fighting Style"), { TEXT("Counter"), TEXT("Kicker"), TEXT("Pressure") },
		[Appearance]() { return static_cast<int32>(Appearance().Style); },
		[Change](int32 Index) { Change([Index](FOpenStanceFighterAppearance& Look) { Look.Style = static_cast<EOpenStanceFightingStyle>(Index); }); });
	SetDefaultFocus(SexRow);

	TArray<FLinearColor> SkinSwatches, HairSwatches, EyeSwatches;
	for (const OpenStanceCreatedFighter::FSkin& Skin : Skins) { SkinSwatches.Add(Skin.Swatch); }
	for (const OpenStanceCreatedFighter::FHairColour& Colour : HairColours) { HairSwatches.Add(Colour.Swatch); }
	for (const OpenStanceCreatedFighter::FEyeColour& Colour : EyeColours) { EyeSwatches.Add(Colour.Swatch); }
	const TSharedRef<SWidget> Palettes = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			BuildSwatchGroup(TEXT("Skin"), SkinSwatches,
				[Appearance]() { return Appearance().SkinIndex; },
				[Change](int32 Index) { Change([Index](FOpenStanceFighterAppearance& Look) { Look.SkinIndex = Index; }); })
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, U(1.0f), 0.0f, 0.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, U(1.5f), 0.0f)
			[
				BuildSwatchGroup(TEXT("Hair Colour"), HairSwatches,
					[Appearance]() { return Appearance().HairIndex; },
					[Change](int32 Index) { Change([Index](FOpenStanceFighterAppearance& Look) { Look.HairIndex = Index; }); })
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(U(1.5f), 0.0f, 0.0f, 0.0f)
			[
				BuildSwatchGroup(TEXT("Eyes"), EyeSwatches,
					[Appearance]() { return Appearance().EyeIndex; },
					[Change](int32 Index) { Change([Index](FOpenStanceFighterAppearance& Look) { Look.EyeIndex = Index; }); })
			]
		];

	const TSharedRef<SWidget> SaveButton = SNew(SOpenStanceOption)
		.Label(TEXT("Save Fighter"))
		.Value_Lambda([Status]() { return *Status; })
		.OnPressed(FSimpleDelegate::CreateWeakLambda(this, [WeakThis, Status]()
		{
			UOpenStanceCustomizeScreen* Screen = WeakThis.Get();
			UOpenStanceMenuSubsystem* Menu = Screen ? Screen->GetMenu() : nullptr;
			*Status = Menu && Menu->SaveCreatedFighter() ? TEXT("Saved") : TEXT("Not saved");
		}));
	const TSharedRef<SWidget> SparButton = SNew(SOpenStanceOption)
		.Label(TEXT("Spar as This Fighter"))
		.Small(TEXT("Sparring · Chung"))
		.Look(EOpenStanceOptionLook::Primary)
		.OnPressed(FSimpleDelegate::CreateWeakLambda(this, [WeakThis]()
		{
			UOpenStanceCustomizeScreen* Screen = WeakThis.Get();
			if (UOpenStanceMenuSubsystem* Menu = Screen ? Screen->GetMenu() : nullptr)
			{
				Menu->SaveCreatedFighter();
				Menu->SparAsCreatedFighter();
			}
		}));

	const UOpenStanceMenuSubsystem* Menu = GetMenu();
	const FString Name = Menu ? Menu->GetSession().CareerName : FString(TEXT("Jae-won Choi"));
	const auto Row = [](const TSharedRef<SWidget>& Widget, float Top = 0.6f) -> SVerticalBox::FSlot::FSlotArguments
	{
		return MoveTemp(SVerticalBox::Slot().AutoHeight().Padding(0.0f, U(Top), 0.0f, 0.0f)[Widget]);
	};
	TSharedRef<SWidget> Body = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			Head(TEXT("Career · Created Fighter"), TEXT("Fighter Creator"))
		]
		+ SVerticalBox::Slot().FillHeight(1.0f).Padding(0.0f, U(1.2f), 0.0f, 0.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SBox).WidthOverride(U(26.0f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().FillHeight(1.0f)
					[
						SNew(SOpenStanceFrame)
						.Fill(Palette::Panel)
						.Padding(FMargin(U(1.0f)))
						[
							Preview
						]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, U(0.8f), 0.0f, 0.0f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.0f)
						[
							MakeToggle(TEXT("Gear On"), [Appearance]() { return Appearance().bGearOn; }, [Appearance]() { Appearance().bGearOn = true; })
						]
						+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(U(0.4f), 0.0f, 0.0f, 0.0f)
						[
							MakeToggle(TEXT("Gear Off"), [Appearance]() { return !Appearance().bGearOn; }, [Appearance]() { Appearance().bGearOn = false; })
						]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, U(0.4f), 0.0f, 0.0f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.0f)
						[
							MakeToggle(TEXT("Chung"), [PreviewSide]() { return PreviewSide() == EOpenStanceSide::Chung; }, [SetSide]() { SetSide(EOpenStanceSide::Chung); })
						]
						+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(U(0.4f), 0.0f, 0.0f, 0.0f)
						[
							MakeToggle(TEXT("Hong"), [PreviewSide]() { return PreviewSide() == EOpenStanceSide::Hong; }, [SetSide]() { SetSide(EOpenStanceSide::Hong); })
						]
					]
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(U(2.4f), 0.0f, 0.0f, 0.0f)
			[
				SNew(SVerticalBox)
				+ Row(SexRow, 0.0f)
				+ Row(BodyRow)
				+ Row(FaceRow)
				+ Row(HairRow)
				+ Row(StyleRow)
				+ Row(SNew(SOpenStanceFrame)
					.Fill(Palette::Panel)
					.Padding(FMargin(U(1.2f)))
					[
						Palettes
					], 0.8f)
				+ Row(MakeText(TEXT("Natural skin, hair and eye colours only. The protector and helmet take the side the match gives you. Appearance never changes attributes."),
					{ EFont::Body, 1.0f }, Palette::Mute), 0.6f)
				+ Row(SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0f)
					[
						SaveButton
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(U(0.8f), 0.0f, 0.0f, 0.0f)
					[
						SparButton
					], 0.8f)
			]
		];

	return SNew(SOverlay)
		+ SOverlay::Slot()
		[
			Body
		]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top)
		[
			PlayerBar(Name, TEXT("Your Fighter · Green Belt · OVR 74"), TEXT("JC"))
		];
}
