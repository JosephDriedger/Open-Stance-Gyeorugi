#pragma once

#include "CoreMinimal.h"
#include "Menu/OpenStanceMenuTypes.h"

/**
 * The words and tables the menu screens show, taken from the prototype (Docs/Prototype/menu_prototype.html) and the
 * GDD it follows. Names, ratings and sample lists are placeholders the design marks as example content; they live
 * here, apart from the screen code, so the real roster and ruleset can replace them in one place.
 */
namespace OpenStanceMenuContent
{
	// Fighters

	OPENSTANCE_API const TArray<FOpenStanceFighterProfile>& GetRoster();

	/** Roster indices of the premade fighters of one sex, in list order. */
	OPENSTANCE_API TArray<int32> GetRosterIndices(EOpenStanceSex Sex);

	/**
	 * The fighter's portrait asset key: the name with spaces and punctuation removed ("Min-jun Park" is MinjunPark).
	 * Its look (skin tone, hair, eyebrows, head) is in Tools/Blender/portrait_roster.json under the same key.
	 */
	OPENSTANCE_API FString GetPortraitKey(const FOpenStanceFighterProfile& Fighter);

	OPENSTANCE_API FString GetBodyTypeName(EOpenStanceBodyType BodyType);

	/** A style's short name for tags ("Head Kicker"). */
	OPENSTANCE_API FString GetStyleName(EOpenStanceFightingStyle Style);

	/** A style's full name, as GDD 5.4.3 has it ("Head-Kick Specialist"). */
	OPENSTANCE_API FString GetStyleFullName(EOpenStanceFightingStyle Style);

	/** The five fighting styles in the GDD's order (5.4.3), All-Rounder first: the Fighter Creator's list. */
	OPENSTANCE_API const TArray<EOpenStanceFightingStyle>& GetFightingStyles();

	OPENSTANCE_API FString GetSexName(EOpenStanceSex Sex);

	struct FNation
	{
		/** The three-letter code on WT results sheets and the dobok's back (KOR). */
		FString Code;
		FString Name;
	};

	/** The nations a created fighter can represent, by name: the ones the game has a flag for (/Game/Menu/Flags). */
	OPENSTANCE_API const TArray<FNation>& GetNations();

	/** A nation's index in GetNations by code, INDEX_NONE if the game does not know it. */
	OPENSTANCE_API int32 FindNation(const FString& Code);

	// Main menu

	struct FHubTile
	{
		FString Title;
		FString Subtitle;
		/** The screen it opens; None with bQuit set asks to quit to the title screen. */
		EOpenStanceMenuScreen Target = EOpenStanceMenuScreen::None;
		bool bQuit = false;
		bool bFuture = false;
		bool bKick = false;
		FLinearColor From;
		FLinearColor To;
	};

	struct FHub
	{
		FString Name;
		TArray<FHubTile> Tiles;
	};

	OPENSTANCE_API const TArray<FHub>& GetHubs();

	// Venues

	/**
	 * The built venues (GDD 6.2) in setup order, the Competition Arena first as the default for Sparring and Tournament.
	 * bIncludeTraining adds the Training Dojang; bIncludeFuture adds the planned World Games Stadium, shown as [Future].
	 */
	OPENSTANCE_API TArray<FString> GetArenaNames(bool bIncludeTraining, bool bIncludeFuture);

	/** The level a venue name opens, such as L_SchoolGym; an unknown name opens the Competition Arena. */
	OPENSTANCE_API FString GetArenaMap(const FString& ArenaName);

	/** Career's tiers, from the club sparring night (1) to the world series final (6); tier 7 is the [Future] world games. */
	inline constexpr int32 CareerTierCount = 6;

	/**
	 * The venue a Career event of this tier is held in (GDD 6.2): Club Dojang for tier 1 up to World-Final Stage for
	 * tier 6, and the planned World Games Stadium for tier 7. Empty for any other tier.
	 */
	OPENSTANCE_API FString GetCareerVenue(int32 Tier);

	/**
	 * The level a Career event of this tier opens: its venue's, or the Competition Arena when that venue is not built
	 * into this game (tier 7's stadium, a level left out of the cook) or the tier is not a Career tier (GDD 6.2).
	 */
	OPENSTANCE_API FString GetCareerVenueMap(int32 Tier);

	// Setup, referee setup and information pages

	struct FChoiceRow
	{
		FName Id;
		FString Label;
		TArray<FString> Values;
		int32 DefaultIndex = 0;
	};

	struct FInfoCard
	{
		FString Title;
		TArray<FString> Paragraphs;
		bool bFutureTag = false;
	};

	struct FSetupDefinition
	{
		EOpenStanceMenuScreen Screen = EOpenStanceMenuScreen::None;
		FString Kicker;
		FString Title;
		bool bFuture = false;
		TArray<FChoiceRow> Rows;
		FString ContinueLabel;
		EOpenStanceMenuScreen Next = EOpenStanceMenuScreen::None;
		TArray<FInfoCard> Cards;
	};

	/** Sparring, Tournament and Referee setup; null for any other screen. */
	OPENSTANCE_API const FSetupDefinition* FindSetup(EOpenStanceMenuScreen Screen);

	struct FListItem
	{
		FString Label;
		FString Detail;
	};

	struct FListDefinition
	{
		FString Kicker;
		FString Title;
		float WidthUnits = 46.0f;
		TArray<FListItem> Items;
		TArray<FInfoCard> Cards;
	};

	/** The Future information pages: Team, Challenges, Online, Replays, Broadcast and Long-term career. */
	OPENSTANCE_API const FListDefinition* FindList(EOpenStanceMenuScreen Screen);

	// Controls

	struct FControlRow
	{
		FString Action;
		/** Button tokens (LS, RT, D-pad ...) and stick gestures in braces, e.g. "RS {qf}, down". */
		FString Input;
		FString Notes;
	};

	struct FControlTab
	{
		FString Name;
		FString Columns[3];
		TArray<FControlRow> Rows;
		bool bFuture = false;
	};

	OPENSTANCE_API const TArray<FControlTab>& GetControlTabs();

	/** Index of the tab with this name, or INDEX_NONE. */
	OPENSTANCE_API int32 FindControlTab(const FString& Name);
}
