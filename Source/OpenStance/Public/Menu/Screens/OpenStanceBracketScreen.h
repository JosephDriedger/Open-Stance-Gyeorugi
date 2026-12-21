#pragma once

#include "CoreMinimal.h"
#include "Menu/OpenStanceScreen.h"
#include "OpenStanceBracketScreen.generated.h"

/**
 * The bracket of the Tournament under way, shown between matches (GDD 3.1): a column for each round, each pairing with
 * the rounds its fighters won once it is decided, the local players marked 1P and 2P, and the next pairing with a player
 * in it outlined. A 32-fighter bracket shows one half at a time (LB and RB), with the final. A starts the next pairing,
 * or once the final is decided names the champion and finishes the tournament. B goes to the main menu and keeps the
 * tournament, to resume from the Tournament tile.
 */
UCLASS()
class OPENSTANCE_API UOpenStanceBracketScreen : public UOpenStanceScreen
{
	GENERATED_BODY()

protected:
	virtual TSharedRef<SWidget> BuildContent() override;
	virtual TArray<FOpenStanceHint> GetHints() const override;
	virtual void HandleBack() override;
	virtual void HandleTabStep(int32 Direction) override;
};
