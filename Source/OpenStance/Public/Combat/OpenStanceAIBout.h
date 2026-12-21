#pragma once

#include "CoreMinimal.h"
#include "Menu/OpenStanceMenuTypes.h"

class UDataTable;

/** How a match between two AI fighters ended. */
struct OPENSTANCE_API FOpenStanceAIBoutResult
{
	EOpenStanceSide Winner = EOpenStanceSide::Chung;
	int32 RoundWins[2] = { 0, 0 };
	/** Points over the whole match. */
	int32 Points[2] = { 0, 0 };
	/** The simulation reached its result (always, short of a fault); otherwise the winner is the one ahead on points. */
	bool bFinished = false;
	float SimulatedSeconds = 0.0f;
};

/**
 * A match between two AI fighters, played out on the combat simulation with nothing drawn: the same rules, Equal Terms,
 * stamina, protector profiles and AI levels and styles as a match the player watches, at the fixed 60 Hz step, with the
 * ceremony and breaks cut short. A Tournament plays the pairings without a local player this way (GDD 3.1).
 */
namespace OpenStanceAIBout
{
	/** The reviewed move table (/Game/Combat/DT_MoveData), or the built-in Milestone 1 moves when the project has none. */
	OPENSTANCE_API const UDataTable* GetMoveTable();

	/**
	 * Plays the match. Choices are setup rows (Ruleset, Rounds, RoundLength, PointGap, Difficulty), as the match setup
	 * carries them; the AI level comes from Difficulty (Normal without one) and each fighter's AI style from its own
	 * fighting style. The same seed plays the same match.
	 */
	OPENSTANCE_API FOpenStanceAIBoutResult Play(const FOpenStanceFighterProfile& Chung, const FOpenStanceFighterProfile& Hong,
		const TMap<FName, FString>& Choices, uint32 Seed, const UDataTable* Table = nullptr);
}
