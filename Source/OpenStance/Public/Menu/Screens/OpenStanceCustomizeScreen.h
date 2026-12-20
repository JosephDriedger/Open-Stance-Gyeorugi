#pragma once

#include "CoreMinimal.h"
#include "Menu/OpenStanceMenuTypes.h"
#include "Menu/OpenStanceScreen.h"
#include "OpenStanceCustomizeScreen.generated.h"

class SEditableText;
class SOpenStanceInteractive;
class SOpenStanceOption;

/**
 * The Fighter Creator for the Career fighter (GDD 7.5, 10.1; issue #29), in two tabs. Fighter: name and nation (printed
 * on the dobok's back), sex, body type, fighting style, lead leg and starting guard. Look: face, hairstyle, and natural
 * skin, hair and per-eye iris colours. The 3D preview shows the gear on or off, in either side's colours; the protector
 * and helmet are only Chung blue or Hong red (Docs/Character_Customization.md), and appearance never changes attributes.
 *
 * A new Career starts when its fighter is first kept. In an open Career the sex and body type are fixed (GDD 5.4.2) and
 * the style changes only once a season, at its start (GDD 5.4.3); leaving the creator saves the fighter (GDD 7.8).
 * Edits go straight to the menu session's name and FOpenStanceFighterAppearance.
 */
UCLASS()
class OPENSTANCE_API UOpenStanceCustomizeScreen : public UOpenStanceScreen
{
	GENERATED_BODY()

protected:
	virtual TSharedRef<SWidget> BuildContent() override;
	virtual TArray<FOpenStanceHint> GetHints() const override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

	/** Leaving saves the open Career's fighter (GDD 7.8); leaving a new fighter unkept starts no Career. */
	virtual void HandleBack() override;

	/** LB and RB switch between the Fighter and Look tabs. */
	virtual void HandleTabStep(int32 Direction) override;

private:
	FOpenStanceFighterAppearance& GetAppearance() const;

	/** A new Career's fighter: nothing is locked, and keeping it starts the Career. */
	bool IsNewCareer() const;

	/** The open Career's fighter (not a new one): its sex and body type are fixed. */
	bool IsCareerFighter() const;

	void SelectTab(int32 TabIndex);

	/** The name row's text entry: typed on a keyboard, or the platform's on-screen keyboard. */
	void BeginNameEntry();
	void EndNameEntry(bool bKeep);

	TSharedRef<SOpenStanceOption> BuildChoiceRow(const FString& Label, const TArray<FString>& Values, TFunction<int32()> Get, TFunction<void(int32)> Set,
		bool bLocked = false, const FString& Small = FString(), float FontSize = 1.6f);
	TSharedRef<SWidget> BuildSwatchGroup(const FString& Title, const TArray<FLinearColor>& Colours, TFunction<int32()> Get, TFunction<void(int32)> Set);

	TSharedPtr<SEditableText> NameBox;
	TWeakPtr<SOpenStanceInteractive> NameRow;
	TArray<TWeakPtr<SOpenStanceInteractive>> FirstRows;
	bool bEditingName = false;
};
