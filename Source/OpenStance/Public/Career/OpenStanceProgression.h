#pragma once

#include "CoreMinimal.h"
#include "Menu/OpenStanceMenuTypes.h"
#include "OpenStanceProgression.generated.h"

/**
 * Career progression numbers from the GDD (section 5): the level curve, ranks and their level gates, and the eight
 * attributes with their body type and style modifiers. Plain rules with no state; the save (OpenStanceSaveData.h) keeps
 * what a fighter has earned, and these turn it into levels, ratings and caps.
 */

/** The eight attributes, in the GDD 5.4 order. */
UENUM(BlueprintType)
enum class EOpenStanceAttribute : uint8
{
	Power,
	Speed,
	Flexibility,
	Stamina,
	Recovery,
	Footwork,
	Technique,
	Composure
};

/** A rank as the GDD 5.3 table lists it: a belt covers two gup grades, so a grading moves one row. Append only (saves). */
UENUM(BlueprintType)
enum class EOpenStanceRank : uint8
{
	/** 10th-9th gup. */
	White,
	/** 8th-7th gup. */
	Yellow,
	/** 6th-5th gup. */
	Green,
	/** 4th-3rd gup. */
	Blue,
	/** 2nd-1st gup. */
	Red,
	FirstDan,
	SecondDan,
	ThirdDan
};

/** One value per attribute: earned points, modifiers or ratings. */
USTRUCT(BlueprintType)
struct OPENSTANCE_API FOpenStanceAttributeSet
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Career")
	int32 Power = 0;
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Career")
	int32 Speed = 0;
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Career")
	int32 Flexibility = 0;
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Career")
	int32 Stamina = 0;
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Career")
	int32 Recovery = 0;
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Career")
	int32 Footwork = 0;
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Career")
	int32 Technique = 0;
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Career")
	int32 Composure = 0;

	static constexpr int32 Num = 8;

	int32& operator[](EOpenStanceAttribute Attribute);
	int32 operator[](EOpenStanceAttribute Attribute) const;
	int32 Sum() const;
	bool operator==(const FOpenStanceAttributeSet& Other) const;
	static FOpenStanceAttributeSet Uniform(int32 Value);
};

namespace OpenStanceProgression
{
	constexpr int32 LevelCap = 40;
	constexpr int32 PointsPerLevel = 2;
	/** Every Career attribute starts here before modifiers; Equal Terms is 70; nothing goes below 40 (GDD 5.4). */
	constexpr int32 CareerStart = 64;
	constexpr int32 EqualTerms = 70;
	constexpr int32 Floor = 40;
	constexpr int32 BaseCap = 99;

	OPENSTANCE_API const TCHAR* AttributeName(EOpenStanceAttribute Attribute);
	OPENSTANCE_API const TCHAR* RankName(EOpenStanceRank Rank);

	/** XP to go from level L to L + 1: 250 + 75 L (GDD 5.2); 0 at the cap. */
	OPENSTANCE_API int32 XPToNextLevel(int32 Level);

	/** Total XP needed to reach a level (1 needs none, 40 needs 68,250). */
	OPENSTANCE_API int32 TotalXPForLevel(int32 Level);

	/** The level a total XP reaches, at most the cap. */
	OPENSTANCE_API int32 LevelForXP(int32 TotalXP);

	/** The level a grading to this rank needs (GDD 5.3). */
	OPENSTANCE_API int32 LevelGate(EOpenStanceRank Rank);

	/** The body type's and the style's modifiers together; they sum to zero (GDD 5.4.2, 5.4.3). */
	OPENSTANCE_API FOpenStanceAttributeSet Modifiers(EOpenStanceBodyType BodyType, EOpenStanceFightingStyle Style);

	/** A new Career fighter's ratings: 64 plus the modifiers, OVR 64 (GDD 5.4.1). */
	OPENSTANCE_API FOpenStanceAttributeSet StartingRatings(EOpenStanceBodyType BodyType, EOpenStanceFightingStyle Style);

	/** Each attribute's cap: 99 plus the modifiers, so the caps average 99. */
	OPENSTANCE_API FOpenStanceAttributeSet Caps(EOpenStanceBodyType BodyType, EOpenStanceFightingStyle Style);

	/**
	 * The ratings from what a fighter has earned: start plus earned, at most each cap. Earned points are kept apart from
	 * the modifiers, so a style change moves the modifiers and never the points earned (GDD 5.4.3).
	 */
	OPENSTANCE_API FOpenStanceAttributeSet Ratings(EOpenStanceBodyType BodyType, EOpenStanceFightingStyle Style, const FOpenStanceAttributeSet& Earned);

	/** Overall rating: the ratings' average, rounded down. */
	OPENSTANCE_API int32 Overall(const FOpenStanceAttributeSet& Ratings);

	/** What a Career match earns its fighter (GDD 5.1). */
	struct FMatchXP
	{
		int32 Result = 0;
		int32 Rounds = 0;
		int32 Variety = 0;
		int32 Clean = 0;

		int32 Total() const { return Result + Rounds + Variety + Clean; }
	};

	/**
	 * A match's XP (GDD 5.1): 300 for a win, times 1.0 at tier 1 up to 2.0 at tier 6, or 150 for a loss; 50 a round won;
	 * 10 a distinct scoring technique, at most 100; 50 for a match without gam-jeom.
	 */
	OPENSTANCE_API FMatchXP MatchXP(bool bWon, int32 Tier, int32 RoundsWon, int32 DistinctTechniques, int32 GamJeom);
}
