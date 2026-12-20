#pragma once

#include "CoreMinimal.h"

class UWorld;

/**
 * Where a venue's contest area is (GDD 6.3): the centre of its painted mat, at the mat's top surface. The match places
 * the fighters, the referee's limit and the camera's limit from it, so they line up with the octagon the player sees.
 */
namespace OpenStanceArenaMat
{
	/** The competition mat's octagon, the same mesh in every venue built by Tools/Unreal/build_arenas.py and build_venues.py. */
	OPENSTANCE_API extern const TCHAR* const OctagonMeshName;

	/**
	 * Actor tag on the lines of a fighting ring that has no octagon (the training dojang's square). A tag, not the label:
	 * labels are editor-only, so a packaged build would not find them.
	 */
	OPENSTANCE_API extern const FName RingTag;

	/**
	 * Tags on the start marks the venue builds paint on each mat (Tools/Unreal/env_common.py start_marks): Chung's 1 m on
	 * the -X side of the centre, Hong's 1 m on the +X side, where the match starts the fighters (GDD 6.3, WT Article 3).
	 */
	OPENSTANCE_API extern const FName ChungStartMarkTag;
	OPENSTANCE_API extern const FName HongStartMarkTag;
	inline constexpr double StartMarkOffsetCm = 100.0;

	/**
	 * The centre of the mat nearest Near, at the mat's top: the octagon (a hall with several mats plays on the one nearest
	 * Near), else the box around the actors tagged RingTag. False if the level has neither.
	 */
	OPENSTANCE_API bool Find(UWorld* World, const FVector& Near, FVector& OutCentre);

	/** The centre of every octagon in the level, at its top: one per court in a hall with several mats. */
	OPENSTANCE_API TArray<FVector> FindOctagons(UWorld* World);
}
