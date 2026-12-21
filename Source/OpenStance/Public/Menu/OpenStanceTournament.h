#pragma once

#include "CoreMinimal.h"
#include "OpenStanceTournament.generated.h"

/**
 * A local Tournament (GDD 3.1): a single-elimination bracket of 8, 16 or 32 premade fighters. Local players enter with the
 * fighters they picked; AI fighters fill every other slot, so one player can run a whole bracket alone. The bracket is kept
 * in the profile save (UOpenStanceProfileSave::Tournament), so it survives the trips between the menu and the arena, a
 * return to the main menu and a relaunch.
 */

/** One fighter in the bracket. */
USTRUCT()
struct OPENSTANCE_API FOpenStanceTournamentEntrant
{
	GENERATED_BODY()

	/** Index into the premade roster (OpenStanceMenuContent::GetRoster). */
	UPROPERTY()
	int32 Fighter = INDEX_NONE;

	/** The controller a local player enters on (0 is player 1), or INDEX_NONE for an AI fighter. */
	UPROPERTY()
	int32 Pad = INDEX_NONE;

	bool IsPlayer() const { return Pad != INDEX_NONE; }
};

/** One pairing. The top entrant fights as Chung, the bottom as Hong. */
USTRUCT()
struct OPENSTANCE_API FOpenStanceTournamentBout
{
	GENERATED_BODY()

	/** Indices into the entrants; INDEX_NONE until the pairing above it is decided. */
	UPROPERTY()
	int32 Top = INDEX_NONE;

	UPROPERTY()
	int32 Bottom = INDEX_NONE;

	/** The entrant who went through, once the bout is decided. */
	UPROPERTY()
	int32 Winner = INDEX_NONE;

	/** Rounds won and points scored over the match. */
	UPROPERTY()
	int32 TopRounds = 0;

	UPROPERTY()
	int32 BottomRounds = 0;

	UPROPERTY()
	int32 TopPoints = 0;

	UPROPERTY()
	int32 BottomPoints = 0;

	bool IsDecided() const { return Winner != INDEX_NONE; }
	bool IsReady() const { return Top != INDEX_NONE && Bottom != INDEX_NONE; }
};

/** A bracket in play, or none (Size 0). */
USTRUCT()
struct OPENSTANCE_API FOpenStanceTournamentState
{
	GENERATED_BODY()

	/** 8, 16 or 32 fighters; 0 when no tournament is under way. */
	UPROPERTY()
	int32 Size = 0;

	UPROPERTY()
	TArray<FOpenStanceTournamentEntrant> Entrants;

	/**
	 * Every pairing, round by round: the first round's Size / 2 bouts in bracket order, then the next round's, down to the
	 * final. Bout i of a round sends its winner to bout i / 2 of the next, on top when i is even.
	 */
	UPROPERTY()
	TArray<FOpenStanceTournamentBout> Bouts;

	/**
	 * The setup chosen when the bracket was drawn (ruleset, AI difficulty, arena, bracket size), the same for every match
	 * of the tournament. Equal Terms is always on in Tournament (GDD 5.6).
	 */
	UPROPERTY()
	TMap<FName, FString> Choices;

	/** Draws the bracket and seeds the AI matches, so a saved tournament plays out the same after a reload. */
	UPROPERTY()
	int32 Seed = 0;

	bool IsActive() const { return Size > 0; }
};

/** How a bout ended, from the top entrant's point of view. */
struct OPENSTANCE_API FOpenStanceBoutResult
{
	bool bTopWon = true;
	int32 TopRounds = 0;
	int32 BottomRounds = 0;
	int32 TopPoints = 0;
	int32 BottomPoints = 0;
};

namespace OpenStanceTournament
{
	/** Local players who can enter one bracket: one on each controller the Versus screen takes (player 1 and player 2). */
	constexpr int32 MaxPlayers = 2;

	OPENSTANCE_API bool IsValidSize(int32 Size);

	/** Rounds in a bracket: 3, 4 or 5. */
	OPENSTANCE_API int32 GetRoundCount(int32 Size);

	OPENSTANCE_API int32 GetBoutsInRound(int32 Size, int32 Round);

	/** Index of a round's first bout in FOpenStanceTournamentState::Bouts. */
	OPENSTANCE_API int32 GetFirstBout(int32 Size, int32 Round);

	OPENSTANCE_API int32 GetRoundOfBout(int32 Size, int32 Bout);

	/** "Round of 32", "Round of 16", "Quarter-finals", "Semi-finals" or "Final". */
	OPENSTANCE_API FString GetRoundName(int32 Size, int32 Round);

	/**
	 * Draws a bracket. Players are entrants with a Pad and the fighter they picked; they are placed as far apart as the
	 * bracket allows (two players can only meet in the final). AI fighters fill the other slots from the roster, each
	 * fighter once while the roster lasts: a 32 bracket has two more slots than the 30 premade fighters, and those repeats
	 * go to the half the fighter is not already in. Returns an empty state when the size is not 8, 16 or 32, there are no
	 * players or too many, or a player's fighter is not on the roster.
	 */
	OPENSTANCE_API FOpenStanceTournamentState Create(int32 Size, const TArray<FOpenStanceTournamentEntrant>& Players, const TMap<FName, FString>& Choices,
		int32 Seed);

	/** The first round with a bout still to decide, or the round count once the final is decided. */
	OPENSTANCE_API int32 GetCurrentRound(const FOpenStanceTournamentState& State);

	OPENSTANCE_API bool IsPlayerBout(const FOpenStanceTournamentState& State, int32 Bout);

	/** Both entrants are local players: match trophies do not count it (GDD 5.7). */
	OPENSTANCE_API bool IsTwoPlayerBout(const FOpenStanceTournamentState& State, int32 Bout);

	/** The next bout a local player fights: the first undecided one of the current round with a player in it, or INDEX_NONE. */
	OPENSTANCE_API int32 GetNextPlayerBout(const FOpenStanceTournamentState& State);

	/** A local player is still in the bracket. */
	OPENSTANCE_API bool HasPlayerLeft(const FOpenStanceTournamentState& State);

	OPENSTANCE_API bool IsFinished(const FOpenStanceTournamentState& State);

	/** The entrant who won the final, or INDEX_NONE. */
	OPENSTANCE_API int32 GetChampion(const FOpenStanceTournamentState& State);

	/** Decides a ready bout and sends the winner on to the next round. False when the bout is not ready or already decided. */
	OPENSTANCE_API bool RecordResult(FOpenStanceTournamentState& State, int32 Bout, const FOpenStanceBoutResult& Result);

	/**
	 * The AI-only bouts to play next: the current round's ready, undecided ones. None while that round has only players'
	 * bouts left. They do not depend on each other, so they can be played at once (in parallel) and then recorded.
	 */
	OPENSTANCE_API TArray<int32> GetAIBoutsToPlay(const FOpenStanceTournamentState& State);

	/** Plays out an AI-only bout. */
	using FResolver = TFunctionRef<FOpenStanceBoutResult(const FOpenStanceTournamentState& State, int32 Bout)>;

	/**
	 * Decides the AI-only bouts round by round, as far as the players' own bouts allow: the current round's AI bouts, then
	 * the next round's once the current one is over, stopping at a round with a player's bout still to fight. With no
	 * player left in, it plays through to the final. Returns the number of bouts decided.
	 */
	OPENSTANCE_API int32 ResolveAIBouts(FOpenStanceTournamentState& State, FResolver Resolve);

	/** The seed for one bout's AI match, from the tournament's own. */
	OPENSTANCE_API uint32 GetBoutSeed(const FOpenStanceTournamentState& State, int32 Bout);

	/** Checks a loaded bracket; a broken one is cleared (no tournament). Returns false when it was cleared. */
	OPENSTANCE_API bool Sanitize(FOpenStanceTournamentState& State, int32 RosterCount);
}
