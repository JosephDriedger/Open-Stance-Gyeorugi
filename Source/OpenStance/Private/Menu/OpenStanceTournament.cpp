#include "Menu/OpenStanceTournament.h"

#include "Menu/OpenStanceMenuContent.h"

namespace OpenStanceTournament
{
	bool IsValidSize(int32 Size)
	{
		return Size == 8 || Size == 16 || Size == 32;
	}

	int32 GetRoundCount(int32 Size)
	{
		return IsValidSize(Size) ? FMath::FloorLog2(Size) : 0;
	}

	int32 GetBoutsInRound(int32 Size, int32 Round)
	{
		return Round >= 0 && Round < GetRoundCount(Size) ? Size >> (Round + 1) : 0;
	}

	int32 GetFirstBout(int32 Size, int32 Round)
	{
		// Size / 2 + Size / 4 + ... for the rounds before it
		return Round <= 0 ? 0 : Size - (Size >> Round);
	}

	int32 GetRoundOfBout(int32 Size, int32 Bout)
	{
		for (int32 Round = 0; Round < GetRoundCount(Size); ++Round)
		{
			if (Bout < GetFirstBout(Size, Round + 1))
			{
				return Bout >= 0 ? Round : INDEX_NONE;
			}
		}
		return INDEX_NONE;
	}

	FString GetRoundName(int32 Size, int32 Round)
	{
		const int32 Left = Size >> Round;
		switch (Left)
		{
		case 2: return TEXT("Final");
		case 4: return TEXT("Semi-finals");
		case 8: return TEXT("Quarter-finals");
		default: return FString::Printf(TEXT("Round of %d"), Left);
		}
	}

	FOpenStanceTournamentState Create(int32 Size, const TArray<FOpenStanceTournamentEntrant>& Players, const TMap<FName, FString>& Choices, int32 Seed)
	{
		const int32 RosterCount = OpenStanceMenuContent::GetRoster().Num();
		if (!IsValidSize(Size) || Players.IsEmpty() || Players.Num() > MaxPlayers || RosterCount < 2)
		{
			return FOpenStanceTournamentState();
		}
		TSet<int32> Pads;
		TSet<int32> Picked;
		for (const FOpenStanceTournamentEntrant& Player : Players)
		{
			if (Player.Pad < 0 || Pads.Contains(Player.Pad) || Player.Fighter < 0 || Player.Fighter >= RosterCount)
			{
				return FOpenStanceTournamentState();
			}
			Pads.Add(Player.Pad);
			Picked.Add(Player.Fighter);
		}

		FOpenStanceTournamentState State;
		State.Size = Size;
		State.Choices = Choices;
		State.Seed = Seed;
		State.Entrants = Players;
		FRandomStream Random(Seed);

		// The players as far apart as the bracket goes: two only meet in the final.
		TArray<int32> Slots;
		Slots.Init(INDEX_NONE, Size);
		for (int32 Player = 0; Player < Players.Num(); ++Player)
		{
			Slots[Player * Size / Players.Num()] = Player;
		}

		// The AI field: every premade fighter the players did not pick, in a drawn order.
		TArray<int32> Pool;
		for (int32 Fighter = 0; Fighter < RosterCount; ++Fighter)
		{
			if (!Picked.Contains(Fighter))
			{
				Pool.Add(Fighter);
			}
		}
		for (int32 Index = Pool.Num() - 1; Index > 0; --Index)
		{
			Pool.Swap(Index, Random.RandRange(0, Index));
		}
		const int32 Half = Size / 2;
		int32 Next = 0;
		TArray<int32> Repeated;
		for (int32 Slot = 0; Slot < Size; ++Slot)
		{
			if (Slots[Slot] != INDEX_NONE)
			{
				continue;
			}
			int32 Fighter = INDEX_NONE;
			if (Pool.IsValidIndex(Next))
			{
				Fighter = Pool[Next++];
			}
			else
			{
				// More slots than fighters (a 32 bracket): a fighter from the other half, once each, never a player's.
				TArray<int32> Candidates;
				for (int32 Other = 0; Other < Size; ++Other)
				{
					const int32 Entrant = Slots[Other];
					if (Entrant != INDEX_NONE && (Other < Half) != (Slot < Half) && !State.Entrants[Entrant].IsPlayer()
						&& !Repeated.Contains(State.Entrants[Entrant].Fighter))
					{
						Candidates.Add(State.Entrants[Entrant].Fighter);
					}
				}
				Fighter = Candidates.IsEmpty() ? Random.RandRange(0, RosterCount - 1) : Candidates[Random.RandRange(0, Candidates.Num() - 1)];
				Repeated.Add(Fighter);
			}
			FOpenStanceTournamentEntrant AI;
			AI.Fighter = Fighter;
			Slots[Slot] = State.Entrants.Add(AI);
		}
		// The repeats land on the last slots: mix the bottom half's AI fighters so they are not always at the end.
		TArray<int32> BottomAI;
		for (int32 Slot = Half; Slot < Size; ++Slot)
		{
			if (!State.Entrants[Slots[Slot]].IsPlayer())
			{
				BottomAI.Add(Slots[Slot]);
			}
		}
		for (int32 Index = BottomAI.Num() - 1; Index > 0; --Index)
		{
			const int32 Other = Random.RandRange(0, Index);
			Swap(State.Entrants[BottomAI[Index]].Fighter, State.Entrants[BottomAI[Other]].Fighter);
		}

		State.Bouts.SetNum(Size - 1);
		for (int32 Bout = 0; Bout < Size / 2; ++Bout)
		{
			State.Bouts[Bout].Top = Slots[Bout * 2];
			State.Bouts[Bout].Bottom = Slots[Bout * 2 + 1];
		}
		return State;
	}

	int32 GetCurrentRound(const FOpenStanceTournamentState& State)
	{
		const int32 Rounds = GetRoundCount(State.Size);
		for (int32 Round = 0; Round < Rounds; ++Round)
		{
			const int32 First = GetFirstBout(State.Size, Round);
			for (int32 Bout = First; Bout < First + GetBoutsInRound(State.Size, Round); ++Bout)
			{
				if (State.Bouts.IsValidIndex(Bout) && !State.Bouts[Bout].IsDecided())
				{
					return Round;
				}
			}
		}
		return Rounds;
	}

	bool IsPlayerBout(const FOpenStanceTournamentState& State, int32 Bout)
	{
		if (!State.Bouts.IsValidIndex(Bout))
		{
			return false;
		}
		const FOpenStanceTournamentBout& Pairing = State.Bouts[Bout];
		return (State.Entrants.IsValidIndex(Pairing.Top) && State.Entrants[Pairing.Top].IsPlayer())
			|| (State.Entrants.IsValidIndex(Pairing.Bottom) && State.Entrants[Pairing.Bottom].IsPlayer());
	}

	bool IsTwoPlayerBout(const FOpenStanceTournamentState& State, int32 Bout)
	{
		if (!State.Bouts.IsValidIndex(Bout))
		{
			return false;
		}
		const FOpenStanceTournamentBout& Pairing = State.Bouts[Bout];
		return State.Entrants.IsValidIndex(Pairing.Top) && State.Entrants[Pairing.Top].IsPlayer()
			&& State.Entrants.IsValidIndex(Pairing.Bottom) && State.Entrants[Pairing.Bottom].IsPlayer();
	}

	int32 GetNextPlayerBout(const FOpenStanceTournamentState& State)
	{
		const int32 Round = GetCurrentRound(State);
		if (Round >= GetRoundCount(State.Size))
		{
			return INDEX_NONE;
		}
		const int32 First = GetFirstBout(State.Size, Round);
		for (int32 Bout = First; Bout < First + GetBoutsInRound(State.Size, Round); ++Bout)
		{
			if (!State.Bouts[Bout].IsDecided() && State.Bouts[Bout].IsReady() && IsPlayerBout(State, Bout))
			{
				return Bout;
			}
		}
		return INDEX_NONE;
	}

	bool HasPlayerLeft(const FOpenStanceTournamentState& State)
	{
		TSet<int32> Out;
		for (const FOpenStanceTournamentBout& Bout : State.Bouts)
		{
			if (Bout.IsDecided())
			{
				Out.Add(Bout.Winner == Bout.Top ? Bout.Bottom : Bout.Top);
			}
		}
		for (int32 Entrant = 0; Entrant < State.Entrants.Num(); ++Entrant)
		{
			if (State.Entrants[Entrant].IsPlayer() && !Out.Contains(Entrant))
			{
				return true;
			}
		}
		return false;
	}

	bool IsFinished(const FOpenStanceTournamentState& State)
	{
		return State.IsActive() && !State.Bouts.IsEmpty() && State.Bouts.Last().IsDecided();
	}

	int32 GetChampion(const FOpenStanceTournamentState& State)
	{
		return IsFinished(State) ? State.Bouts.Last().Winner : INDEX_NONE;
	}

	bool RecordResult(FOpenStanceTournamentState& State, int32 Bout, const FOpenStanceBoutResult& Result)
	{
		if (!State.Bouts.IsValidIndex(Bout) || !State.Bouts[Bout].IsReady() || State.Bouts[Bout].IsDecided())
		{
			return false;
		}
		FOpenStanceTournamentBout& Pairing = State.Bouts[Bout];
		Pairing.Winner = Result.bTopWon ? Pairing.Top : Pairing.Bottom;
		Pairing.TopRounds = Result.TopRounds;
		Pairing.BottomRounds = Result.BottomRounds;
		Pairing.TopPoints = Result.TopPoints;
		Pairing.BottomPoints = Result.BottomPoints;
		const int32 Round = GetRoundOfBout(State.Size, Bout);
		if (Round + 1 < GetRoundCount(State.Size))
		{
			const int32 Index = Bout - GetFirstBout(State.Size, Round);
			FOpenStanceTournamentBout& Next = State.Bouts[GetFirstBout(State.Size, Round + 1) + Index / 2];
			(Index % 2 == 0 ? Next.Top : Next.Bottom) = Pairing.Winner;
		}
		return true;
	}

	TArray<int32> GetAIBoutsToPlay(const FOpenStanceTournamentState& State)
	{
		TArray<int32> Bouts;
		const int32 Round = GetCurrentRound(State);
		if (Round >= GetRoundCount(State.Size))
		{
			return Bouts;
		}
		const int32 First = GetFirstBout(State.Size, Round);
		for (int32 Bout = First; Bout < First + GetBoutsInRound(State.Size, Round); ++Bout)
		{
			if (!State.Bouts[Bout].IsDecided() && State.Bouts[Bout].IsReady() && !IsPlayerBout(State, Bout))
			{
				Bouts.Add(Bout);
			}
		}
		return Bouts;
	}

	int32 ResolveAIBouts(FOpenStanceTournamentState& State, FResolver Resolve)
	{
		// Round by round: once a round's AI bouts are decided the next round is current, unless a player's bout holds it.
		int32 Decided = 0;
		for (TArray<int32> Bouts = GetAIBoutsToPlay(State); !Bouts.IsEmpty(); Bouts = GetAIBoutsToPlay(State))
		{
			const int32 Before = Decided;
			for (const int32 Bout : Bouts)
			{
				Decided += RecordResult(State, Bout, Resolve(State, Bout)) ? 1 : 0;
			}
			if (Decided == Before)
			{
				break;
			}
		}
		return Decided;
	}

	uint32 GetBoutSeed(const FOpenStanceTournamentState& State, int32 Bout)
	{
		return HashCombine(GetTypeHash(State.Seed), GetTypeHash(Bout * 2654435761u + 17u));
	}

	bool Sanitize(FOpenStanceTournamentState& State, int32 RosterCount)
	{
		if (State.Size == 0 && State.Entrants.IsEmpty() && State.Bouts.IsEmpty())
		{
			return true;
		}
		const auto Broken = [&State]()
		{
			State = FOpenStanceTournamentState();
			return false;
		};
		if (!IsValidSize(State.Size) || State.Entrants.Num() != State.Size || State.Bouts.Num() != State.Size - 1)
		{
			return Broken();
		}
		int32 Players = 0;
		TSet<int32> Pads;
		for (const FOpenStanceTournamentEntrant& Entrant : State.Entrants)
		{
			if (Entrant.Fighter < 0 || Entrant.Fighter >= RosterCount || Entrant.Pad < INDEX_NONE || (Entrant.IsPlayer() && Pads.Contains(Entrant.Pad)))
			{
				return Broken();
			}
			if (Entrant.IsPlayer())
			{
				Pads.Add(Entrant.Pad);
				++Players;
			}
		}
		if (Players < 1 || Players > MaxPlayers)
		{
			return Broken();
		}
		// Each round's pairings must be the winners of the two bouts feeding them, and every winner one of the pair.
		TSet<int32> Seen;
		for (int32 Bout = 0; Bout < State.Bouts.Num(); ++Bout)
		{
			const FOpenStanceTournamentBout& Pairing = State.Bouts[Bout];
			const int32 Round = GetRoundOfBout(State.Size, Bout);
			if (Round == 0)
			{
				if (!State.Entrants.IsValidIndex(Pairing.Top) || !State.Entrants.IsValidIndex(Pairing.Bottom) || Seen.Contains(Pairing.Top)
					|| Seen.Contains(Pairing.Bottom) || Pairing.Top == Pairing.Bottom)
				{
					return Broken();
				}
				Seen.Add(Pairing.Top);
				Seen.Add(Pairing.Bottom);
			}
			else
			{
				const int32 Index = Bout - GetFirstBout(State.Size, Round);
				const int32 Feed = GetFirstBout(State.Size, Round - 1) + Index * 2;
				if (Pairing.Top != State.Bouts[Feed].Winner || Pairing.Bottom != State.Bouts[Feed + 1].Winner)
				{
					return Broken();
				}
			}
			if (Pairing.IsDecided() && (!Pairing.IsReady() || (Pairing.Winner != Pairing.Top && Pairing.Winner != Pairing.Bottom)))
			{
				return Broken();
			}
		}
		return true;
	}
}
