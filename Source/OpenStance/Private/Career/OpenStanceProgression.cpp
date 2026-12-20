#include "Career/OpenStanceProgression.h"

int32& FOpenStanceAttributeSet::operator[](EOpenStanceAttribute Attribute)
{
	switch (Attribute)
	{
	case EOpenStanceAttribute::Power: return Power;
	case EOpenStanceAttribute::Speed: return Speed;
	case EOpenStanceAttribute::Flexibility: return Flexibility;
	case EOpenStanceAttribute::Stamina: return Stamina;
	case EOpenStanceAttribute::Recovery: return Recovery;
	case EOpenStanceAttribute::Footwork: return Footwork;
	case EOpenStanceAttribute::Technique: return Technique;
	default: return Composure;
	}
}

int32 FOpenStanceAttributeSet::operator[](EOpenStanceAttribute Attribute) const
{
	return const_cast<FOpenStanceAttributeSet&>(*this)[Attribute];
}

int32 FOpenStanceAttributeSet::Sum() const
{
	return Power + Speed + Flexibility + Stamina + Recovery + Footwork + Technique + Composure;
}

bool FOpenStanceAttributeSet::operator==(const FOpenStanceAttributeSet& Other) const
{
	for (int32 Index = 0; Index < Num; ++Index)
	{
		if ((*this)[static_cast<EOpenStanceAttribute>(Index)] != Other[static_cast<EOpenStanceAttribute>(Index)])
		{
			return false;
		}
	}
	return true;
}

FOpenStanceAttributeSet FOpenStanceAttributeSet::Uniform(int32 Value)
{
	FOpenStanceAttributeSet Set;
	for (int32 Index = 0; Index < Num; ++Index)
	{
		Set[static_cast<EOpenStanceAttribute>(Index)] = Value;
	}
	return Set;
}

namespace OpenStanceProgression
{
	const TCHAR* AttributeName(EOpenStanceAttribute Attribute)
	{
		switch (Attribute)
		{
		case EOpenStanceAttribute::Power: return TEXT("Power");
		case EOpenStanceAttribute::Speed: return TEXT("Speed");
		case EOpenStanceAttribute::Flexibility: return TEXT("Flexibility");
		case EOpenStanceAttribute::Stamina: return TEXT("Stamina");
		case EOpenStanceAttribute::Recovery: return TEXT("Recovery");
		case EOpenStanceAttribute::Footwork: return TEXT("Footwork");
		case EOpenStanceAttribute::Technique: return TEXT("Technique");
		default: return TEXT("Composure");
		}
	}

	const TCHAR* RankName(EOpenStanceRank Rank)
	{
		switch (Rank)
		{
		case EOpenStanceRank::White: return TEXT("White Belt");
		case EOpenStanceRank::Yellow: return TEXT("Yellow Belt");
		case EOpenStanceRank::Green: return TEXT("Green Belt");
		case EOpenStanceRank::Blue: return TEXT("Blue Belt");
		case EOpenStanceRank::Red: return TEXT("Red Belt");
		case EOpenStanceRank::FirstDan: return TEXT("1st Dan");
		case EOpenStanceRank::SecondDan: return TEXT("2nd Dan");
		default: return TEXT("3rd Dan");
		}
	}

	int32 XPToNextLevel(int32 Level)
	{
		return Level >= LevelCap ? 0 : 250 + 75 * FMath::Max(1, Level);
	}

	int32 TotalXPForLevel(int32 Level)
	{
		int32 Total = 0;
		for (int32 L = 1; L < FMath::Clamp(Level, 1, LevelCap); ++L)
		{
			Total += XPToNextLevel(L);
		}
		return Total;
	}

	int32 LevelForXP(int32 TotalXP)
	{
		int32 Level = 1;
		while (Level < LevelCap && TotalXP >= TotalXPForLevel(Level + 1))
		{
			++Level;
		}
		return Level;
	}

	int32 LevelGate(EOpenStanceRank Rank)
	{
		switch (Rank)
		{
		case EOpenStanceRank::White: return 1;
		case EOpenStanceRank::Yellow: return 4;
		case EOpenStanceRank::Green: return 8;
		case EOpenStanceRank::Blue: return 14;
		case EOpenStanceRank::Red: return 20;
		case EOpenStanceRank::FirstDan: return 28;
		case EOpenStanceRank::SecondDan: return 34;
		default: return 40;
		}
	}

	FOpenStanceAttributeSet Modifiers(EOpenStanceBodyType BodyType, EOpenStanceFightingStyle Style)
	{
		FOpenStanceAttributeSet Set;
		switch (BodyType)
		{
		case EOpenStanceBodyType::Compact:
			Set.Speed += 4; Set.Footwork += 2; Set.Recovery += 1; Set.Power -= 3; Set.Flexibility -= 4;
			break;
		case EOpenStanceBodyType::Stocky:
			Set.Power += 4; Set.Stamina += 3; Set.Speed -= 2; Set.Flexibility -= 5;
			break;
		case EOpenStanceBodyType::LeanTall:
			Set.Flexibility += 4; Set.Footwork += 1; Set.Power -= 2; Set.Stamina -= 3;
			break;
		case EOpenStanceBodyType::Tall:
			Set.Flexibility += 3; Set.Power += 3; Set.Speed -= 3; Set.Footwork -= 3;
			break;
		default:
			break;   // Medium: the base fighter
		}
		switch (Style)
		{
		case EOpenStanceFightingStyle::Counter:
			Set.Composure += 4; Set.Technique += 2; Set.Footwork -= 3; Set.Stamina -= 3;
			break;
		case EOpenStanceFightingStyle::Pressure:
			Set.Stamina += 4; Set.Footwork += 3; Set.Composure -= 3; Set.Flexibility -= 4;
			break;
		case EOpenStanceFightingStyle::Kicker:
			// The GDD's head-kick specialist.
			Set.Flexibility += 5; Set.Technique += 2; Set.Power -= 3; Set.Stamina -= 4;
			break;
		case EOpenStanceFightingStyle::CutKicker:
			Set.Speed += 3; Set.Composure += 2; Set.Power -= 2; Set.Flexibility -= 3;
			break;
		default:
			break;   // All-Rounder: no weak spot, no modifiers
		}
		return Set;
	}

	FMatchXP MatchXP(bool bWon, int32 Tier, int32 RoundsWon, int32 DistinctTechniques, int32 GamJeom)
	{
		FMatchXP XP;
		const float TierScale = 1.0f + 0.2f * (FMath::Clamp(Tier, 1, 6) - 1);
		XP.Result = bWon ? FMath::RoundToInt(300.0f * TierScale) : 150;
		XP.Rounds = 50 * FMath::Max(0, RoundsWon);
		XP.Variety = FMath::Min(100, 10 * FMath::Max(0, DistinctTechniques));
		XP.Clean = GamJeom == 0 ? 50 : 0;
		return XP;
	}

	FOpenStanceAttributeSet StartingRatings(EOpenStanceBodyType BodyType, EOpenStanceFightingStyle Style)
	{
		return Ratings(BodyType, Style, FOpenStanceAttributeSet());
	}

	FOpenStanceAttributeSet Caps(EOpenStanceBodyType BodyType, EOpenStanceFightingStyle Style)
	{
		const FOpenStanceAttributeSet Mods = Modifiers(BodyType, Style);
		FOpenStanceAttributeSet Set;
		for (int32 Index = 0; Index < FOpenStanceAttributeSet::Num; ++Index)
		{
			const EOpenStanceAttribute Attribute = static_cast<EOpenStanceAttribute>(Index);
			Set[Attribute] = BaseCap + Mods[Attribute];
		}
		return Set;
	}

	FOpenStanceAttributeSet Ratings(EOpenStanceBodyType BodyType, EOpenStanceFightingStyle Style, const FOpenStanceAttributeSet& Earned)
	{
		const FOpenStanceAttributeSet Mods = Modifiers(BodyType, Style);
		const FOpenStanceAttributeSet Cap = Caps(BodyType, Style);
		FOpenStanceAttributeSet Set;
		for (int32 Index = 0; Index < FOpenStanceAttributeSet::Num; ++Index)
		{
			const EOpenStanceAttribute Attribute = static_cast<EOpenStanceAttribute>(Index);
			Set[Attribute] = FMath::Clamp(CareerStart + Mods[Attribute] + FMath::Max(0, Earned[Attribute]), Floor, Cap[Attribute]);
		}
		return Set;
	}

	int32 Overall(const FOpenStanceAttributeSet& Ratings)
	{
		return Ratings.Sum() / FOpenStanceAttributeSet::Num;
	}
}
