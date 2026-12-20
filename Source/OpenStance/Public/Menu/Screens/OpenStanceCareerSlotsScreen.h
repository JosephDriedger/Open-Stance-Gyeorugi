#pragma once

#include "CoreMinimal.h"
#include "Menu/OpenStanceScreen.h"
#include "OpenStanceCareerSlotsScreen.generated.h"

/**
 * The three Career slots (GDD 7.8), opened from Career on the main menu: continue a Career, start one in an empty slot
 * (the Fighter Creator makes its fighter), or delete one. Saves come from UOpenStanceSaveSubsystem.
 */
UCLASS()
class OPENSTANCE_API UOpenStanceCareerSlotsScreen : public UOpenStanceScreen
{
	GENERATED_BODY()

protected:
	virtual TSharedRef<SWidget> BuildContent() override;

private:
	void PressSlot(int32 Index);
	void ConfirmDelete(int32 Index, const FString& Name);
};
