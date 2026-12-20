#include "Menu/Screens/OpenStanceCustomizeScreen.h"

#include "Career/OpenStanceProgression.h"
#include "InputCoreTypes.h"
#include "Menu/OpenStanceCreatedFighter.h"
#include "Menu/OpenStanceMenuContent.h"
#include "Menu/OpenStanceMenuSubsystem.h"
#include "Menu/OpenStanceMenuTheme.h"
#include "Menu/Slate/SOpenStanceArt.h"
#include "Menu/Slate/SOpenStanceFighterRender.h"
#include "Menu/Slate/SOpenStanceFrame.h"
#include "Menu/Slate/SOpenStanceItems.h"
#include "Save/OpenStanceSaveSubsystem.h"
#include "Widgets/Input/SEditableText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"

using namespace OpenStanceMenu;
using namespace OpenStanceMenuWidgets;

namespace
{
	const TCHAR* const CreatorTabNames[] = { TEXT("Fighter"), TEXT("Look") };

	/** GDD 5.4.2's order, shortest to tallest, which is not the enum's (Medium was added last so saves keep their values). */
	const EOpenStanceBodyType BodyOrder[] = { EOpenStanceBodyType::Compact, EOpenStanceBodyType::Medium, EOpenStanceBodyType::Stocky,
		EOpenStanceBodyType::LeanTall, EOpenStanceBodyType::Tall };

	/** GDD 8.7's guards, in the order the D-pad cycles them. */
	const EOpenStanceGuard GuardOrder[] = { EOpenStanceGuard::High, EOpenStanceGuard::Mixed, EOpenStanceGuard::Low, EOpenStanceGuard::Cross };

	/** The body type's and style's modifiers as one line ("Speed +4 · Flexibility −4"), or that there are none. */
	FString DescribeModifiers(EOpenStanceBodyType BodyType, EOpenStanceFightingStyle Style)
	{
		const FOpenStanceAttributeSet Mods = OpenStanceProgression::Modifiers(BodyType, Style);
		TArray<FString> Parts;
		for (int32 Index = 0; Index < FOpenStanceAttributeSet::Num; ++Index)
		{
			const EOpenStanceAttribute Attribute = static_cast<EOpenStanceAttribute>(Index);
			if (Mods[Attribute] != 0)
			{
				Parts.Add(FString::Printf(TEXT("%s %s%d"), OpenStanceProgression::AttributeName(Attribute), Mods[Attribute] > 0 ? TEXT("+") : TEXT("−"),
					FMath::Abs(Mods[Attribute])));
			}
		}
		return Parts.IsEmpty() ? FString(TEXT("No modifiers")) : FString::Join(Parts, TEXT(" · "));
	}
}

TArray<FOpenStanceHint> UOpenStanceCustomizeScreen::GetHints() const
{
	return TabHints(TEXT("Fighter"), TEXT("Look"));
}

void UOpenStanceCustomizeScreen::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	NameBox.Reset();
	NameRow.Reset();
	FirstRows.Reset();
	bEditingName = false;
}

FReply UOpenStanceCustomizeScreen::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (bEditingName)
	{
		// While the name is typed, letters are not shortcuts (Q and E switch tabs, Backspace goes back): Escape or B cancels.
		const FKey Key = InKeyEvent.GetKey();
		if (Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right)
		{
			EndNameEntry(false);
		}
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

void UOpenStanceCustomizeScreen::HandleBack()
{
	if (UOpenStanceMenuSubsystem* Menu = GetMenu())
	{
		UOpenStanceSaveSubsystem* Saves = Menu->GetSaves();
		if (Saves && Saves->GetPendingNewSlot() != INDEX_NONE)
		{
			// A new Career starts when its fighter is kept: backing out of an unkept one keeps the open Career's fighter.
			Saves->SetPendingNewSlot(INDEX_NONE);
			Menu->SyncCareerFighter();
		}
		else if (Saves && Saves->GetCareer())
		{
			Menu->SaveCreatedFighter();
			Menu->SyncCareerFighter();   // what the Career kept (a fixed body type, a style it may not change yet)
		}
	}
	Super::HandleBack();
}

void UOpenStanceCustomizeScreen::HandleTabStep(int32 Direction)
{
	if (const UOpenStanceMenuSubsystem* Menu = GetMenu())
	{
		const int32 Count = UE_ARRAY_COUNT(CreatorTabNames);
		SelectTab((Menu->GetSession().CreatorTabIndex + Direction + Count) % Count);
	}
}

void UOpenStanceCustomizeScreen::SelectTab(int32 TabIndex)
{
	UOpenStanceMenuSubsystem* Menu = GetMenu();
	if (!Menu || !FirstRows.IsValidIndex(TabIndex))
	{
		return;
	}
	Menu->GetSession().CreatorTabIndex = TabIndex;
	FocusWidget(FirstRows[TabIndex].Pin());
}

FOpenStanceFighterAppearance& UOpenStanceCustomizeScreen::GetAppearance() const
{
	static FOpenStanceFighterAppearance Fallback;
	UOpenStanceMenuSubsystem* Menu = GetMenu();
	return Menu ? Menu->GetSession().CareerAppearance : Fallback;
}

bool UOpenStanceCustomizeScreen::IsNewCareer() const
{
	const UOpenStanceMenuSubsystem* Menu = GetMenu();
	const UOpenStanceSaveSubsystem* Saves = Menu ? Menu->GetSaves() : nullptr;
	return !Saves || Saves->GetPendingNewSlot() != INDEX_NONE || !Saves->GetCareer();
}

bool UOpenStanceCustomizeScreen::IsCareerFighter() const
{
	return !IsNewCareer();
}

void UOpenStanceCustomizeScreen::BeginNameEntry()
{
	const UOpenStanceMenuSubsystem* Menu = GetMenu();
	if (!Menu || !NameBox.IsValid())
	{
		return;
	}
	bEditingName = true;
	NameBox->SetText(FText::FromString(Menu->GetSession().CareerName));
	FocusWidget(NameBox);
}

void UOpenStanceCustomizeScreen::EndNameEntry(bool bKeep)
{
	if (!bEditingName)
	{
		return;
	}
	bEditingName = false;   // before the focus moves: losing focus commits the text box again
	UOpenStanceMenuSubsystem* Menu = GetMenu();
	if (bKeep && Menu && NameBox.IsValid())
	{
		const FString Clean = OpenStanceCreatedFighter::CleanName(NameBox->GetText().ToString());
		if (!Clean.IsEmpty())
		{
			Menu->GetSession().CareerName = Clean;
		}
	}
	FocusWidget(NameRow.Pin());
}

TSharedRef<SOpenStanceOption> UOpenStanceCustomizeScreen::BuildChoiceRow(const FString& Label, const TArray<FString>& Values, TFunction<int32()> Get,
	TFunction<void(int32)> Set, bool bLocked, const FString& Small, float FontSize)
{
	const auto Cycle = [Values, Get, Set](int32 Direction)
	{
		Set((Get() + Direction + Values.Num()) % Values.Num());
	};
	return SNew(SOpenStanceOption)
		.Label(Label)
		.Small(Small)
		.FontSize(FontSize)
		.Padding(FMargin(U(1.4f), U(0.8f)))
		.Locked(bLocked)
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
			MakeText(Title, { EFont::Display, 1.4f, 0.08f, true }, Palette::Mute)
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			Swatches
		];
}

TSharedRef<SWidget> UOpenStanceCustomizeScreen::BuildContent()
{
	TWeakObjectPtr<UOpenStanceCustomizeScreen> WeakThis(this);
	FirstRows.Reset();
	bEditingName = false;
	const auto Appearance = [WeakThis]() -> FOpenStanceFighterAppearance&
	{
		static FOpenStanceFighterAppearance Fallback;
		const UOpenStanceCustomizeScreen* Screen = WeakThis.Get();
		return Screen ? Screen->GetAppearance() : Fallback;
	};
	const auto Session = [WeakThis]() -> FOpenStanceMenuSession*
	{
		const UOpenStanceCustomizeScreen* Screen = WeakThis.Get();
		UOpenStanceMenuSubsystem* Menu = Screen ? Screen->GetMenu() : nullptr;
		return Menu ? &Menu->GetSession() : nullptr;
	};
	const auto PreviewSide = [Session]() -> EOpenStanceSide
	{
		const FOpenStanceMenuSession* State = Session();
		return State ? State->CreatorPreviewSide : EOpenStanceSide::Chung;
	};
	const auto Change = [Appearance](TFunction<void(FOpenStanceFighterAppearance&)> Edit)
	{
		Edit(Appearance());
		OpenStanceCreatedFighter::Clamp(Appearance());
	};
	OpenStanceCreatedFighter::Clamp(Appearance());

	UOpenStanceMenuSubsystem* Menu = GetMenu();
	const UOpenStanceSaveSubsystem* Saves = Menu ? Menu->GetSaves() : nullptr;
	const UOpenStanceCareerSave* Career = Saves ? Saves->GetCareer() : nullptr;
	const bool bNewCareer = IsNewCareer();
	const bool bFixedBuild = !bNewCareer;
	const bool bStyleLocked = !bNewCareer && !(Saves && Saves->CanChangeStyle());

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
		.BeltRank_Lambda([WeakThis]()
		{
			// The open Career's earned belt; a new fighter starts at white.
			const UOpenStanceCustomizeScreen* Screen = WeakThis.Get();
			const UOpenStanceMenuSubsystem* Owner = Screen ? Screen->GetMenu() : nullptr;
			const UOpenStanceSaveSubsystem* Store = Owner ? Owner->GetSaves() : nullptr;
			const UOpenStanceCareerSave* Open = Store && Store->GetPendingNewSlot() == INDEX_NONE ? Store->GetCareer() : nullptr;
			return Open ? Open->Progress.Rank : EOpenStanceRank::White;
		})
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
	const auto SetSide = [Session](EOpenStanceSide Side)
	{
		if (FOpenStanceMenuSession* State = Session())
		{
			State->CreatorPreviewSide = Side;
		}
	};

	// --- Fighter tab ---

	// Name: the row shows it; pressing it opens a text box over the value (a keyboard, or the platform's on-screen one).
	NameBox = SNew(SEditableText)
		.Font(MakeFont(EFont::DisplayItalic, 1.6f, 0.07f))
		.ColorAndOpacity(Palette::Bone)
		.SelectAllTextWhenFocused(true)
		.ClearKeyboardFocusOnCommit(false)
		.HintText(FText::FromString(TEXT("Type a name")))
		.OnTextCommitted_Lambda([WeakThis](const FText&, ETextCommit::Type Commit)
		{
			if (UOpenStanceCustomizeScreen* Screen = WeakThis.Get())
			{
				Screen->EndNameEntry(Commit == ETextCommit::OnEnter || Commit == ETextCommit::OnUserMovedFocus);
			}
		});
	const auto Editing = [WeakThis]() { const UOpenStanceCustomizeScreen* Screen = WeakThis.Get(); return Screen && Screen->bEditingName; };
	const TSharedRef<SOpenStanceOption> NameOption = SNew(SOpenStanceOption)
		.Label(TEXT("Name"))
		.FontSize(1.6f)
		.Padding(FMargin(U(1.4f), U(0.8f)))
		.Small(FString::Printf(TEXT("Printed on the dobok · %d letters at most"), OpenStanceCreatedFighter::MaxNameLength))
		.Value_Lambda([Session, Editing]() { const FOpenStanceMenuSession* State = Session(); return State && !Editing() ? State->CareerName : FString(); })
		.OnPressed(FSimpleDelegate::CreateWeakLambda(this, [WeakThis]()
		{
			if (UOpenStanceCustomizeScreen* Screen = WeakThis.Get())
			{
				Screen->BeginNameEntry();
			}
		}));
	NameRow = NameOption;
	const TSharedRef<SWidget> NameField = SNew(SOverlay)
		+ SOverlay::Slot()
		[
			NameOption
		]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Center).Padding(0.0f, 0.0f, U(1.4f), 0.0f)
		[
			SNew(SBox)
			.WidthOverride(U(24.0f))
			.Visibility_Lambda([Editing]() { return Editing() ? EVisibility::Visible : EVisibility::Collapsed; })
			[
				SNew(SOpenStanceFrame)
				.Fill(Palette::Panel2)
				.OutlineColor(Palette::Chung)
				.OutlineThickness(U(0.15f))
				.Padding(FMargin(U(0.8f), U(0.3f)))
				[
					NameBox.ToSharedRef()
				]
			]
		];

	TArray<FString> NationNames;
	for (const OpenStanceMenuContent::FNation& Nation : OpenStanceMenuContent::GetNations())
	{
		NationNames.Add(FString::Printf(TEXT("%s · %s"), *Nation.Name, *Nation.Code));
	}
	TSharedRef<SOpenStanceOption> NationRow = SNew(SOpenStanceOption)
		.Label(TEXT("Nation"))
		.FontSize(1.6f)
		.Padding(FMargin(U(1.4f), U(0.8f)))
		.TagWidget(LiveFlag([Appearance]() { return Appearance().CountryCode; }, 1.4f))
		.Value_Lambda([Appearance, NationNames]()
		{
			const int32 Index = OpenStanceMenuContent::FindNation(Appearance().CountryCode);
			return NationNames.IsValidIndex(Index) ? NationNames[Index] : FString();
		})
		.OnPressed(FSimpleDelegate::CreateWeakLambda(this, [Change]()
		{
			Change([](FOpenStanceFighterAppearance& Look)
			{
				const int32 Count = OpenStanceMenuContent::GetNations().Num();
				Look.CountryCode = OpenStanceMenuContent::GetNations()[(OpenStanceMenuContent::FindNation(Look.CountryCode) + 1) % Count].Code;
			});
		}))
		.OnStep(FOpenStanceStepDelegate::CreateWeakLambda(this, [Change](int32 Direction)
		{
			Change([Direction](FOpenStanceFighterAppearance& Look)
			{
				const int32 Count = OpenStanceMenuContent::GetNations().Num();
				Look.CountryCode = OpenStanceMenuContent::GetNations()[(OpenStanceMenuContent::FindNation(Look.CountryCode) + Direction + Count) % Count].Code;
			});
		}));

	const FString FixedNote = bFixedBuild ? FString(TEXT("Fixed for the Career")) : FString();
	TSharedRef<SOpenStanceOption> SexRow = BuildChoiceRow(TEXT("Sex"), { TEXT("Male"), TEXT("Female") },
		[Appearance]() { return static_cast<int32>(Appearance().Sex); },
		[Change](int32 Index) { Change([Index](FOpenStanceFighterAppearance& Look) { Look.Sex = static_cast<EOpenStanceSex>(Index); }); },
		bFixedBuild, FixedNote);
	TArray<FString> BodyNames;
	for (const EOpenStanceBodyType Body : BodyOrder)
	{
		BodyNames.Add(OpenStanceMenuContent::GetBodyTypeName(Body));
	}
	TSharedRef<SOpenStanceOption> BodyRow = BuildChoiceRow(TEXT("Body Type"), BodyNames,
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
		[Change](int32 Index) { Change([Index](FOpenStanceFighterAppearance& Look) { Look.BodyType = BodyOrder[FMath::Clamp(Index, 0, static_cast<int32>(UE_ARRAY_COUNT(BodyOrder)) - 1)]; }); },
		bFixedBuild, FixedNote);
	const TArray<EOpenStanceFightingStyle>& Styles = OpenStanceMenuContent::GetFightingStyles();
	TArray<FString> StyleNames;
	for (const EOpenStanceFightingStyle Style : Styles)
	{
		StyleNames.Add(OpenStanceMenuContent::GetStyleFullName(Style));
	}
	FString StyleNote;
	if (!bNewCareer)
	{
		StyleNote = bStyleLocked ? (Career && Career->Career.bStyleChangedThisSeason ? TEXT("Changed this season") : TEXT("Changes at a season's start"))
			: TEXT("May change once this season");
	}
	TSharedRef<SOpenStanceOption> StyleRow = BuildChoiceRow(TEXT("Fighting Style"), StyleNames,
		[Appearance, &Styles]() { return FMath::Max(0, Styles.IndexOfByKey(Appearance().Style)); },
		[Change, &Styles](int32 Index) { Change([Index, &Styles](FOpenStanceFighterAppearance& Look) { Look.Style = Styles[FMath::Clamp(Index, 0, Styles.Num() - 1)]; }); },
		bStyleLocked, StyleNote);
	TSharedRef<SOpenStanceOption> LeadRow = BuildChoiceRow(TEXT("Lead Leg"), { TEXT("Left"), TEXT("Right") },
		[Appearance]() { return Appearance().LeadLeg == EOpenStanceStance::LeftLead ? 0 : 1; },
		[Change](int32 Index) { Change([Index](FOpenStanceFighterAppearance& Look) { Look.LeadLeg = Index == 0 ? EOpenStanceStance::LeftLead : EOpenStanceStance::RightLead; }); });
	TArray<FString> GuardNames = { TEXT("High"), TEXT("Mixed"), TEXT("Low"), TEXT("Cross") };
	TSharedRef<SOpenStanceOption> GuardRow = BuildChoiceRow(TEXT("Starting Guard"), GuardNames,
		[Appearance]() { return FMath::Max(0, static_cast<int32>(MakeArrayView(GuardOrder).IndexOfByKey(Appearance().StartingGuard))); },
		[Change](int32 Index) { Change([Index](FOpenStanceFighterAppearance& Look) { Look.StartingGuard = GuardOrder[FMath::Clamp(Index, 0, 3)]; }); });

	const auto Pair = [](const TSharedRef<SWidget>& Left, const TSharedRef<SWidget>& Right)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f)[Left]
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(U(0.6f), 0.0f, 0.0f, 0.0f)[Right];
	};
	const auto Row = [](const TSharedRef<SWidget>& Widget, float Top = 0.6f) -> SVerticalBox::FSlot::FSlotArguments
	{
		return MoveTemp(SVerticalBox::Slot().AutoHeight().Padding(0.0f, U(Top), 0.0f, 0.0f)[Widget]);
	};
	const TSharedRef<SWidget> FighterTab = SNew(SVerticalBox)
		+ Row(NameField, 0.0f)
		+ Row(NationRow)
		+ Row(Pair(SexRow, BodyRow))
		+ Row(StyleRow)
		+ Row(Pair(LeadRow, GuardRow))
		+ Row(SNew(SOpenStanceFrame)
			.Fill(Palette::Panel)
			.Padding(FMargin(U(1.2f), U(0.9f)))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeText(TEXT("Body type and style"), { EFont::Display, 1.2f, 0.08f, true }, Palette::Mute)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, U(0.4f), 0.0f, 0.0f)
				[
					MakeLiveText([Appearance]() { return DescribeModifiers(Appearance().BodyType, Appearance().Style); }, { EFont::BodyMedium, 1.1f },
						FSlateColor(Palette::Bone))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, U(0.3f), 0.0f, 0.0f)
				[
					MakeText(TEXT("They move points between attributes: every Career fighter starts at OVR 64."), { EFont::Body, 1.0f }, Palette::Mute)
				]
			], 0.8f);
	FirstRows.Add(NameOption);

	// --- Look tab ---

	// The build's premade faces (MetaHuman faces are made in MetaHuman Creator, not blended in the game).
	const auto FaceCount = [Appearance]() { return FMath::Max(1, OpenStanceCreatedFighter::GetFaceKeys(Appearance().BodyType, Appearance().Sex).Num()); };
	const auto StepFace = [Change, FaceCount](int32 Direction)
	{
		const int32 Count = FaceCount();
		Change([Direction, Count](FOpenStanceFighterAppearance& Look) { Look.FaceIndex = (Look.FaceIndex + Direction + Count) % Count; });
	};
	TSharedRef<SOpenStanceOption> FaceRow = SNew(SOpenStanceOption)
		.Label(TEXT("Face"))
		.FontSize(1.6f)
		.Padding(FMargin(U(1.4f), U(0.8f)))
		.Value_Lambda([Appearance, FaceCount]() { return FString::Printf(TEXT("%d of %d"), Appearance().FaceIndex + 1, FaceCount()); })
		.OnPressed(FSimpleDelegate::CreateWeakLambda(this, [StepFace]() { StepFace(1); }))
		.OnStep(FOpenStanceStepDelegate::CreateWeakLambda(this, [StepFace](int32 Direction) { StepFace(Direction); }));
	TArray<FString> HairStyleNames;
	for (const OpenStanceCreatedFighter::FHairStyle& Style : OpenStanceCreatedFighter::GetHairStyles())
	{
		HairStyleNames.Add(Style.Name);
	}
	if (HairStyleNames.IsEmpty())
	{
		HairStyleNames.Add(TEXT("Own"));
	}
	TSharedRef<SOpenStanceOption> HairRow = BuildChoiceRow(TEXT("Hairstyle"), HairStyleNames,
		[Appearance]() { return Appearance().HairStyleIndex; },
		[Change](int32 Index) { Change([Index](FOpenStanceFighterAppearance& Look) { Look.HairStyleIndex = Index; }); });

	TArray<FLinearColor> SkinSwatches, HairSwatches, EyeSwatches;
	for (const OpenStanceCreatedFighter::FSkin& Skin : Skins) { SkinSwatches.Add(Skin.Swatch); }
	for (const OpenStanceCreatedFighter::FHairColour& Colour : HairColours) { HairSwatches.Add(Colour.Swatch); }
	for (const OpenStanceCreatedFighter::FEyeColour& Colour : EyeColours) { EyeSwatches.Add(Colour.Swatch); }
	const TSharedRef<SWidget> Palettes = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, U(1.5f), 0.0f)
			[
				BuildSwatchGroup(TEXT("Skin"), SkinSwatches,
					[Appearance]() { return Appearance().SkinIndex; },
					[Change](int32 Index) { Change([Index](FOpenStanceFighterAppearance& Look) { Look.SkinIndex = Index; }); })
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(U(1.5f), 0.0f, 0.0f, 0.0f)
			[
				BuildSwatchGroup(TEXT("Hair and Brows"), HairSwatches,
					[Appearance]() { return Appearance().HairIndex; },
					[Change](int32 Index) { Change([Index](FOpenStanceFighterAppearance& Look) { Look.HairIndex = Index; }); })
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, U(1.0f), 0.0f, 0.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0.0f, 0.0f, U(1.5f), 0.0f)
			[
				// The left eye sets both while they match; the right then picks its own (GDD 10.1: iris colour per eye).
				BuildSwatchGroup(TEXT("Left Eye"), EyeSwatches,
					[Appearance]() { return Appearance().EyeIndex; },
					[Change](int32 Index) { Change([Index](FOpenStanceFighterAppearance& Look) { Look.EyeIndex = Index; }); })
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(U(1.5f), 0.0f, 0.0f, 0.0f)
			[
				BuildSwatchGroup(TEXT("Right Eye"), EyeSwatches,
					[Appearance]() { return OpenStanceCreatedFighter::GetEyeIndex(Appearance(), true); },
					[Change](int32 Index) { Change([Index](FOpenStanceFighterAppearance& Look) { Look.RightEyeIndex = Index; }); })
			]
		];
	const TSharedRef<SWidget> LookTab = SNew(SVerticalBox)
		+ Row(Pair(FaceRow, HairRow), 0.0f)
		+ Row(SNew(SOpenStanceFrame)
			.Fill(Palette::Panel)
			.Padding(FMargin(U(1.2f)))
			[
				Palettes
			], 0.8f)
		+ Row(MakeText(TEXT("Natural skin, hair and eye colours only. The protector and helmet take the side the match gives you. Appearance never changes attributes."),
			{ EFont::Body, 1.0f }, Palette::Mute), 0.6f);
	FirstRows.Add(FaceRow);

	const auto GetTab = [Session]()
	{
		const FOpenStanceMenuSession* State = Session();
		return State ? FMath::Clamp(State->CreatorTabIndex, 0, static_cast<int32>(UE_ARRAY_COUNT(CreatorTabNames)) - 1) : 0;
	};
	TSharedRef<SHorizontalBox> Strip = SNew(SHorizontalBox);
	for (int32 TabIndex = 0; TabIndex < UE_ARRAY_COUNT(CreatorTabNames); ++TabIndex)
	{
		Strip->AddSlot().AutoWidth().Padding(TabIndex == 0 ? 0.0f : U(0.4f), 0.0f, 0.0f, 0.0f)
		[
			SNew(SOpenStanceOption)
			.Label(CreatorTabNames[TabIndex])
			.FontSize(1.5f)
			.Padding(FMargin(U(2.0f), U(0.6f)))
			.Current_Lambda([GetTab, TabIndex]() { return GetTab() == TabIndex; })
			.OnPressed(FSimpleDelegate::CreateWeakLambda(this, [this, TabIndex]() { SelectTab(TabIndex); }))
		];
	}

	// A new Career starts when its fighter is kept, and opens its hub; an open Career's fighter is kept and the hub shown.
	const TSharedRef<FString> Status = MakeShared<FString>();
	const TSharedRef<SWidget> KeepButton = SNew(SOpenStanceOption)
		.Label(bNewCareer ? TEXT("Start Career") : TEXT("Done"))
		.Small(bNewCareer ? TEXT("Saves to the slot you chose") : TEXT("Saved automatically"))
		.Look(EOpenStanceOptionLook::Primary)
		.FontSize(1.7f)
		.Value_Lambda([Status]() { return *Status; })
		.OnPressed(FSimpleDelegate::CreateWeakLambda(this, [WeakThis, Status, bNewCareer]()
		{
			UOpenStanceCustomizeScreen* Screen = WeakThis.Get();
			UOpenStanceMenuSubsystem* Owner = Screen ? Screen->GetMenu() : nullptr;
			if (!Owner)
			{
				return;
			}
			if (!Owner->SaveCreatedFighter())
			{
				*Status = TEXT("Not saved");
				return;
			}
			Owner->SyncCareerFighter();
			if (bNewCareer)
			{
				Owner->EnterCareerHub();
			}
			else
			{
				Owner->GoBack();
			}
		}));

	const int32 TabAtStart = GetTab();
	SetDefaultFocus(FirstRows.IsValidIndex(TabAtStart) ? FirstRows[TabAtStart].Pin() : nullptr);

	const FString Name = Menu ? Menu->GetSession().CareerName : FString();
	FString Initials;
	TArray<FString> Words;
	Name.ParseIntoArrayWS(Words);
	for (int32 Index = 0; Index < FMath::Min(2, Words.Num()); ++Index)
	{
		Initials += Words[Index].Left(1).ToUpper();
	}
	const FString Detail = Career && !bNewCareer
		? FString::Printf(TEXT("Your Fighter · %s · OVR %d"), OpenStanceProgression::RankName(Career->Progress.Rank), OpenStanceProgression::Overall(Career->GetRatings()))
		: FString::Printf(TEXT("New Career · Slot %d"), Saves && Saves->GetPendingNewSlot() != INDEX_NONE ? Saves->GetPendingNewSlot() + 1 : 1);

	TSharedRef<SWidget> Body = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			Head(bNewCareer ? TEXT("Career · New Fighter") : TEXT("Career · Your Fighter"), TEXT("Fighter Creator"))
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
				+ SVerticalBox::Slot().AutoHeight()
				[
					Strip
				]
				+ SVerticalBox::Slot().FillHeight(1.0f).Padding(0.0f, U(1.0f), 0.0f, 0.0f)
				[
					SNew(SWidgetSwitcher)
					.WidgetIndex_Lambda(GetTab)
					+ SWidgetSwitcher::Slot()[FighterTab]
					+ SWidgetSwitcher::Slot()[LookTab]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, U(0.8f), 0.0f, 0.0f)
				[
					KeepButton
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
			PlayerBar(Name, Detail, Initials)
		];
}
