#pragma once

#include "CoreMinimal.h"
#include "Combat/OpenStanceCombatTypes.h"
#include "OpenStanceMenuTypes.generated.h"

/**
 * Every full screen in the menu flow (GDD 7.5 to 7.8, Docs/Prototype/menu_prototype.html).
 * Screens the design tags Future are listed so the flow is complete; they open as greyed information pages.
 */
UENUM(BlueprintType)
enum class EOpenStanceMenuScreen : uint8
{
	None,
	Title,
	Main,
	Sparring,
	Tournament,
	/** Sparring and Tournament: choose sides, pick both fighters and start, on one screen. */
	Versus,
	FighterSelect,
	Match,
	Results,
	Bracket,
	Training,
	Career,
	Customize,
	Options,
	Controls,
	Team,
	Challenges,
	Online,
	Replays,
	Broadcast,
	LongTerm,
	RefereeSetup,
	RefereeMatch,
	RefereeGrade,
	SpectatorSetup,
	/** The three Career slots, before the Career hub (GDD 7.8). */
	CareerSlots
};

/** Which mode the player entered from the Play hub. Decides what follows fighter select and the results page. */
UENUM(BlueprintType)
enum class EOpenStanceMatchMode : uint8
{
	Sparring,
	Tournament,
	Career,
	Referee,
	/** Watch a match with the spectator's cameras; the fighters on controllers 2 and 3, or the AI. */
	Spectator
};

/** How far the Versus screen has got. B undoes each step. */
enum class EOpenStanceVersusStage : uint8
{
	/** Player 1's controller moves left or right to a side. */
	Sides,
	/** Up and down pick the player's own fighter. */
	PickYours,
	/** Up and down pick the opponent's fighter (the AI's, or player 2's). */
	PickOpponent,
	/** Both sides are ready: Start Match, Match Settings or Change Fighters. */
	Ready
};

/** Chung is blue and starts on the left, Hong is red and starts on the right (GDD 4.1). The player picks a side on the Versus screen. */
UENUM(BlueprintType)
enum class EOpenStanceSide : uint8
{
	Chung,
	Hong
};

UENUM(BlueprintType)
enum class EOpenStanceSex : uint8
{
	Male,
	Female
};

/** The four body types the fighter rig supports (GDD 5.4.2); Medium is the base and is not offered in the creator. */
UENUM(BlueprintType)
enum class EOpenStanceBodyType : uint8
{
	Compact,
	LeanTall,
	Stocky,
	Tall,
	/** 175 cm, 68 kg: the base fighter (GDD 5.4.2). Last so saved fighters keep their values. */
	Medium
};

/**
 * The five fighting styles (GDD 5.4.3). Append only: saved fighters keep their values, so the creator lists them in the
 * GDD's order (OpenStanceMenuContent::GetFightingStyles) rather than the enum's.
 */
UENUM(BlueprintType)
enum class EOpenStanceFightingStyle : uint8
{
	Counter,
	/** The head-kick specialist. */
	Kicker,
	Pressure,
	AllRounder,
	/** The cut-kick blocker. */
	CutKicker
};

/** A premade fighter for Sparring and Tournament. The created fighter is Career only. */
USTRUCT(BlueprintType)
struct OPENSTANCE_API FOpenStanceFighterProfile
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Open Stance|Menu")
	FString Name;

	UPROPERTY(BlueprintReadOnly, Category = "Open Stance|Menu")
	EOpenStanceSex Sex = EOpenStanceSex::Male;

	UPROPERTY(BlueprintReadOnly, Category = "Open Stance|Menu")
	EOpenStanceBodyType BodyType = EOpenStanceBodyType::Compact;

	UPROPERTY(BlueprintReadOnly, Category = "Open Stance|Menu")
	EOpenStanceFightingStyle Style = EOpenStanceFightingStyle::Counter;

	/** Overall rating shown on the select screen. */
	UPROPERTY(BlueprintReadOnly, Category = "Open Stance|Menu")
	int32 Overall = 70;

	/** The nation the fighter represents: its three-letter code (as on a WT results sheet) and its name. */
	UPROPERTY(BlueprintReadOnly, Category = "Open Stance|Menu")
	FString CountryCode;

	UPROPERTY(BlueprintReadOnly, Category = "Open Stance|Menu")
	FString CountryName;
};

/**
 * The Career fighter's Fighter Creator choices (GDD 10.1) apart from the name: the look, the build and style, the nation
 * printed on the dobok and the starting defaults. Colour rules (Docs/Character_Customization.md): skin, hair and eyes are
 * natural presets only, and the protector and helmet are only Chung blue or Hong red. Appearance never changes attributes.
 */
USTRUCT(BlueprintType)
struct OPENSTANCE_API FOpenStanceFighterAppearance
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Menu")
	EOpenStanceSex Sex = EOpenStanceSex::Male;

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Menu")
	EOpenStanceBodyType BodyType = EOpenStanceBodyType::Compact;

	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Menu")
	EOpenStanceFightingStyle Style = EOpenStanceFightingStyle::Counter;

	/** Which of the build's premade faces (OpenStanceCreatedFighter::GetFaceKeys). */
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Menu")
	int32 FaceIndex = 0;

	/** Index into OpenStanceCreatedFighter::GetSkins (real skins, lightest first). */
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Menu")
	int32 SkinIndex = 2;

	/** Index into OpenStanceCreatedFighter::GetHairStyles. */
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Menu")
	int32 HairStyleIndex = 0;

	/** Index into OpenStanceCreatedFighter::GetHairColours (natural pigments only). */
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Menu")
	int32 HairIndex = 0;

	/** Index into OpenStanceCreatedFighter::GetEyeColours (natural iris colours only): the left eye, and the right too. */
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Menu")
	int32 EyeIndex = 0;

	/** The right eye's own colour (GDD 10.1: iris colour per eye); INDEX_NONE matches the left eye. */
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Menu")
	int32 RightEyeIndex = INDEX_NONE;

	/** The nation, by the three-letter code printed on the dobok's back with the name (OpenStanceMenuContent::GetNations). */
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Menu")
	FString CountryCode = TEXT("KOR");

	/** The lead leg the fighter starts a match with (GDD 10.1 Defaults: the starting state only). */
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Menu")
	EOpenStanceStance LeadLeg = EOpenStanceStance::RightLead;

	/** The guard the fighter starts a match in (GDD 8.7, 10.1). */
	UPROPERTY(BlueprintReadWrite, Category = "Open Stance|Menu")
	EOpenStanceGuard StartingGuard = EOpenStanceGuard::High;

	/**
	 * Preview with the protective gear on or the plain dobok. Not part of the look: the gear's colour is the side the
	 * match gives the fighter (Chung blue, Hong red), never a choice.
	 */
	UPROPERTY(Transient, BlueprintReadWrite, Category = "Open Stance|Menu")
	bool bGearOn = true;
};

/** The choices a player made on the setup and fighter select screens, handed to the match when it starts. */
USTRUCT(BlueprintType)
struct OPENSTANCE_API FOpenStanceMatchSetup
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Open Stance|Menu")
	EOpenStanceMatchMode Mode = EOpenStanceMatchMode::Sparring;

	UPROPERTY(BlueprintReadOnly, Category = "Open Stance|Menu")
	FOpenStanceFighterProfile Chung;

	UPROPERTY(BlueprintReadOnly, Category = "Open Stance|Menu")
	FOpenStanceFighterProfile Hong;

	/** The side player 1's controller drives, chosen on the Versus screen; player 2, or the AI, takes the other. */
	UPROPERTY(BlueprintReadOnly, Category = "Open Stance|Menu")
	EOpenStanceSide PlayerSide = EOpenStanceSide::Chung;

	/** Setup row values as shown on screen: Players, Ruleset, AI difficulty, Arena, Bracket size. */
	UPROPERTY(BlueprintReadOnly, Category = "Open Stance|Menu")
	TMap<FName, FString> Choices;

	/**
	 * Both fighters are local players: 1P vs 2P in Sparring, a Tournament bout between two players, or Referee and
	 * Spectator Mode with both fighters on controllers.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Open Stance|Menu")
	bool bTwoPlayers = false;

	/**
	 * Trophies (GDD 5.7): match trophies count a match one local player fights against the AI (Sparring, Tournament and
	 * Career, Equal Terms on or off); a match between two local players, a Tournament bout included, counts only for Here
	 * Comes a New Challenger; nobody earns match trophies officiating or watching.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Open Stance|Menu")
	bool bCountsForMatchTrophies = false;

	UPROPERTY(BlueprintReadOnly, Category = "Open Stance|Menu")
	bool bCountsForNewChallenger = false;

	/**
	 * The controller that plays PlayerSide when one local player fights the AI: player 1's (0), or player 2's (1) in their
	 * own Tournament bout. In a two-player match player 1 is on controller 0 and player 2 on 1.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Open Stance|Menu")
	int32 PlayerPad = 0;
};

/** What the menu remembers between screens, like the prototype's state object. Not reflected: it only lives in the menu subsystem. */
struct FOpenStanceMenuSession
{
	EOpenStanceMatchMode Mode = EOpenStanceMatchMode::Sparring;

	/** Roster tab on the fighter select screen; sets which sex of premade fighters is listed. */
	EOpenStanceSex Category = EOpenStanceSex::Male;

	/** Indices into the premade roster. */
	int32 ChungFighter = 0;
	int32 HongFighter = 1;

	/** The side player 1's controller drives. Chung (blue, left) until the player moves the controller on the Versus screen. */
	EOpenStanceSide PlayerSide = EOpenStanceSide::Chung;

	/** Versus screen state, kept here so it survives a trip to Match Settings and back. */
	EOpenStanceVersusStage VersusStage = EOpenStanceVersusStage::Sides;

	/** False while player 1's controller sits in the middle of the Versus screen, on neither side. */
	bool bSideChosen = false;

	/**
	 * A second controller on the Versus screen (Sparring): it shows up in the middle when it is connected or pressed,
	 * and the match is 1P vs 2P once it takes a side. Left in the middle, the AI plays the other side.
	 */
	bool bPlayerTwoHere = false;
	bool bPlayerTwoSideChosen = false;
	EOpenStanceSide PlayerTwoSide = EOpenStanceSide::Hong;

	/**
	 * A third controller (Referee and Spectator Mode only, where three can play: the official and two fighters).
	 * In those modes a controller left in the middle is the referee or spectator, and one on a side plays that fighter.
	 */
	bool bPlayerThreeHere = false;
	bool bPlayerThreeSideChosen = false;
	EOpenStanceSide PlayerThreeSide = EOpenStanceSide::Hong;

	/** With two players both pick at once; each locks in with A. */
	bool bPlayerOneReady = false;
	bool bPlayerTwoReady = false;

	/** The row highlighted in the Versus screen's Ready menu. */
	int32 VersusMenuIndex = 0;

	/** Selected value index per setup or options row, keyed by row id. */
	TMap<FName, int32> Choices;

	int32 MainHubIndex = 0;
	int32 OptionsTabIndex = 0;
	int32 ControlsTabIndex = 0;
	/** The Fighter Creator's tab: 0 Fighter, 1 Look. */
	int32 CreatorTabIndex = 0;

	FString CareerName = TEXT("Jae-won Choi");
	FOpenStanceFighterAppearance CareerAppearance;

	/** The side the Fighter Creator previews the gear in (its colour is the match's to give, so this is only a preview). */
	EOpenStanceSide CreatorPreviewSide = EOpenStanceSide::Chung;

	/**
	 * The side the created Career fighter fights on in the next match instead of the premade fighter picked there
	 * (-1: none). Set for a Career bout (UOpenStanceMenuSubsystem::StartCareerBout).
	 */
	int32 CreatedFighterSide = -1;

	/** The Career event the bout being played belongs to: its tier (1-6) and name, for the record (0: not a Career bout). */
	int32 CareerBoutTier = 0;
	FString CareerBoutEvent;

	/** The Tournament bout being played (an index into the bracket's bouts), or INDEX_NONE. */
	int32 TournamentBout = INDEX_NONE;

	/** On the bracket screen: the half of a 32 bracket shown (0 top, 1 bottom); the other sizes show the whole bracket. */
	int32 BracketHalf = 0;
};
