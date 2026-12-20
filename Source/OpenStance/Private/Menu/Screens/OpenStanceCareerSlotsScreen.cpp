#include "Menu/Screens/OpenStanceCareerSlotsScreen.h"

#include "Menu/OpenStanceMenuSubsystem.h"
#include "Menu/OpenStanceMenuTheme.h"
#include "Menu/Slate/OpenStanceMenuWidgets.h"
#include "Menu/Slate/SOpenStanceFrame.h"
#include "Menu/Slate/SOpenStanceItems.h"
#include "Save/OpenStanceSaveSubsystem.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"

using namespace OpenStanceMenu;
using namespace OpenStanceMenuWidgets;

namespace
{
	FString SavedDate(const FDateTime& Utc)
	{
		if (Utc.GetTicks() == 0)
		{
			return FString();
		}
		// Shown in the player's own time, as "20 Dec 2026".
		static const TCHAR* const Months[] = { TEXT("Jan"), TEXT("Feb"), TEXT("Mar"), TEXT("Apr"), TEXT("May"), TEXT("Jun"), TEXT("Jul"),
			TEXT("Aug"), TEXT("Sep"), TEXT("Oct"), TEXT("Nov"), TEXT("Dec") };
		const FDateTime Local = Utc + (FDateTime::Now() - FDateTime::UtcNow());
		return FString::Printf(TEXT("%d %s %d"), Local.GetDay(), Months[FMath::Clamp(Local.GetMonth(), 1, 12) - 1], Local.GetYear());
	}
}

TSharedRef<SWidget> UOpenStanceCareerSlotsScreen::BuildContent()
{
	const UOpenStanceMenuSubsystem* Menu = GetMenu();
	const UOpenStanceSaveSubsystem* Saves = Menu ? Menu->GetSaves() : nullptr;
	const int32 LastPlayed = Saves && Saves->GetProfile() ? Saves->GetProfile()->LastCareerSlot : INDEX_NONE;

	TSharedPtr<SOpenStanceInteractive> FirstItem;
	TSharedRef<SVerticalBox> Slots = SNew(SVerticalBox);
	for (int32 Index = 0; Index < FOpenStanceSaveStore::CareerSlots; ++Index)
	{
		const FOpenStanceCareerSlotInfo Info = Saves ? Saves->DescribeSlot(Index) : FOpenStanceCareerSlotInfo();
		FString Label = FString::Printf(TEXT("Slot %d · "), Index + 1);
		FString Small;
		TSharedPtr<SWidget> TagWidget;
		switch (Info.Status)
		{
		case EOpenStanceSaveStatus::Loaded:
		case EOpenStanceSaveStatus::Recovered:
			Label += Info.Name;
			Small = Info.Detail;
			if (Info.SavedUtc.GetTicks() > 0)
			{
				Small += TEXT(" · ") + SavedDate(Info.SavedUtc);
			}
			if (Index == LastPlayed)
			{
				TagWidget = Tag(TEXT("Last Played"));
			}
			break;
		case EOpenStanceSaveStatus::Corrupt:
			Label += TEXT("Damaged Save");
			Small = TEXT("Cannot be read · delete it to use this slot");
			TagWidget = Tag(TEXT("Damaged"), EOpenStanceTagLook::Future);
			break;
		case EOpenStanceSaveStatus::NewerVersion:
			Label += TEXT("Newer Save");
			Small = TEXT("Made by a newer version of Open Stance");
			TagWidget = Tag(TEXT("Update"), EOpenStanceTagLook::Future);
			break;
		default:
			Label += TEXT("Empty");
			Small = TEXT("New Career · make your fighter");
			break;
		}
		TSharedRef<SOpenStanceOption> Item = SNew(SOpenStanceOption)
			.Label(Label)
			.Small(Small)
			.TagWidget(TagWidget)
			.OnPressed(FSimpleDelegate::CreateWeakLambda(this, [this, Index]() { PressSlot(Index); }));
		if (!FirstItem.IsValid() || Index == LastPlayed)
		{
			FirstItem = Item;
		}
		Slots->AddSlot().AutoHeight().Padding(0.0f, Index == 0 ? 0.0f : U(0.8f), 0.0f, 0.0f)
		[
			Item
		];
	}
	SetDefaultFocus(FirstItem);

	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			Head(TEXT("Career"), TEXT("Career Slots"))
		]
		+ SVerticalBox::Slot().FillHeight(1.0f).Padding(0.0f, U(1.6f), 0.0f, 0.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SBox).WidthOverride(U(62.0f))
				[
					Slots
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(U(2.4f), 0.0f, 0.0f, 0.0f)
			[
				SNew(SBox).VAlign(VAlign_Top)
				[
					TextCard(TEXT("Saving"), {
						TEXT("Each slot holds one created fighter's Career, from white belt on."),
						TEXT("A Career saves itself after every event and at the end of every week, and the Fighter Creator saves your fighter when you leave it.") })
				]
			]
		];
}

void UOpenStanceCareerSlotsScreen::PressSlot(int32 Index)
{
	UOpenStanceMenuSubsystem* Menu = GetMenu();
	UOpenStanceSaveSubsystem* Saves = Menu ? Menu->GetSaves() : nullptr;
	if (!Saves)
	{
		return;
	}
	const FOpenStanceCareerSlotInfo Info = Saves->DescribeSlot(Index);
	TWeakObjectPtr<UOpenStanceCareerSlotsScreen> WeakThis(this);
	FOpenStanceDialogRequest Request;
	switch (Info.Status)
	{
	case EOpenStanceSaveStatus::Missing:
		Menu->NewCareerInSlot(Index);
		return;
	case EOpenStanceSaveStatus::Corrupt:
		Request.Title = TEXT("Damaged Save");
		Request.Message = FString::Printf(TEXT("Slot %d cannot be read, and it has no backup to fall back on. Delete it to start a new Career here."), Index + 1);
		Request.Buttons =
		{
			{ TEXT("Delete Save"), [WeakThis, Index]() { if (UOpenStanceCareerSlotsScreen* Screen = WeakThis.Get()) { Screen->ConfirmDelete(Index, TEXT("the damaged save")); } }, true },
			{ TEXT("Cancel"), nullptr, false }
		};
		break;
	case EOpenStanceSaveStatus::NewerVersion:
		Request.Title = TEXT("Newer Save");
		Request.Message = FString::Printf(TEXT("Slot %d was saved by a newer version of Open Stance. Update the game to continue this Career; this version leaves it untouched."), Index + 1);
		Request.Buttons = { { TEXT("OK"), nullptr, false } };
		break;
	default:
		Request.Title = Info.Name;
		Request.Message = FString::Printf(TEXT("Slot %d · %s"), Index + 1, *Info.Detail);
		Request.Buttons =
		{
			{ TEXT("Continue Career"), [WeakThis, Index]() { if (UOpenStanceCareerSlotsScreen* Screen = WeakThis.Get()) { if (UOpenStanceMenuSubsystem* M = Screen->GetMenu()) { M->OpenCareerSlot(Index); } } }, false },
			{ TEXT("Delete Career"), [WeakThis, Index, Name = Info.Name]() { if (UOpenStanceCareerSlotsScreen* Screen = WeakThis.Get()) { Screen->ConfirmDelete(Index, Name); } }, true },
			{ TEXT("Cancel"), nullptr, false }
		};
		break;
	}
	Menu->ShowDialog(MoveTemp(Request));
}

void UOpenStanceCareerSlotsScreen::ConfirmDelete(int32 Index, const FString& Name)
{
	UOpenStanceMenuSubsystem* Menu = GetMenu();
	if (!Menu)
	{
		return;
	}
	TWeakObjectPtr<UOpenStanceCareerSlotsScreen> WeakThis(this);
	FOpenStanceDialogRequest Request;
	Request.Title = TEXT("Delete Career?");
	Request.Message = FString::Printf(TEXT("Delete %s from slot %d? This cannot be undone."), *Name, Index + 1);
	Request.Buttons =
	{
		{ TEXT("Delete"), [WeakThis, Index]()
		{
			UOpenStanceCareerSlotsScreen* Screen = WeakThis.Get();
			UOpenStanceMenuSubsystem* M = Screen ? Screen->GetMenu() : nullptr;
			if (M && M->GetSaves())
			{
				M->GetSaves()->DeleteCareer(Index);
				M->ReplaceScreen(EOpenStanceMenuScreen::CareerSlots);   // the list again, with the slot empty
			}
		}, true },
		{ TEXT("Keep"), nullptr, false }
	};
	Menu->ShowDialog(MoveTemp(Request));
}
