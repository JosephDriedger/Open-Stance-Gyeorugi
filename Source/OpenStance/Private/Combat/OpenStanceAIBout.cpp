#include "Combat/OpenStanceAIBout.h"

#include "Combat/OpenStanceAI.h"
#include "Combat/OpenStanceCombatSettings.h"
#include "Combat/OpenStanceMatchGear.h"
#include "Combat/OpenStanceMatchSim.h"
#include "Combat/OpenStanceMoveData.h"
#include "Combat/OpenStanceProtectorProfiles.h"
#include "Engine/DataTable.h"
#include "UObject/StrongObjectPtr.h"

namespace OpenStanceAIBout
{
	const UDataTable* GetMoveTable()
	{
		static TStrongObjectPtr<UDataTable> Table;
		if (!Table.IsValid())
		{
			UDataTable* Loaded = Cast<UDataTable>(FSoftObjectPath(TEXT("/Game/Combat/DT_MoveData.DT_MoveData")).TryLoad());
			if (!Loaded || Loaded->RowStruct != FOpenStanceMoveRow::StaticStruct())
			{
				Loaded = FOpenStanceMoveData::CreateSeedTable(GetTransientPackage());
			}
			Table.Reset(Loaded);
		}
		return Table.Get();
	}

	FOpenStanceAIBoutResult Play(const FOpenStanceFighterProfile& Chung, const FOpenStanceFighterProfile& Hong, const TMap<FName, FString>& Choices,
		uint32 Seed, const UDataTable* Table)
	{
		constexpr float StepSeconds = 1.0f / 60.0f;
		if (!Table)
		{
			Table = GetMoveTable();
		}
		// The sim is large: keep it off the stack.
		TUniquePtr<FOpenStanceMatchSim> SimPtr = MakeUnique<FOpenStanceMatchSim>();
		FOpenStanceMatchSim& Sim = *SimPtr;
		Sim.SetMoveTable(Table);
		Sim.ApplyChoices(Choices);
		Sim.StaminaRules = UOpenStanceCombatSettings::GetStamina();
		Sim.bEqualTerms = true;
		// Nobody watches the ceremony or the breaks.
		Sim.RoundRules.CeremonySeconds = 1.0f;
		Sim.RoundRules.BreakSeconds = 1.0f;
		const FOpenStanceFighterProfile* Profiles[2] = { &Chung, &Hong };
		for (int32 Fighter = 0; Fighter < 2; ++Fighter)
		{
			// Each fighter's own build: its protector and its height (reach).
			Sim.Fighters[Fighter].Protector = OpenStanceProtectorProfiles::Find(OpenStanceMatchGear::BuildKey(Profiles[Fighter]->BodyType, Profiles[Fighter]->Sex));
		}
		Sim.StartMatch();

		EOpenStanceAIDifficulty Difficulty = EOpenStanceAIDifficulty::Normal;
		if (const FString* Choice = Choices.Find(TEXT("Difficulty")))
		{
			FOpenStanceAIOpponent::ParseDifficulty(*Choice, Difficulty);
		}
		FOpenStanceAIOpponent AI[2] =
		{
			FOpenStanceAIOpponent(Difficulty, FOpenStanceAIOpponent::FromFightingStyle(Chung.Style), static_cast<int32>(Seed & 0x7fffffff)),
			FOpenStanceAIOpponent(Difficulty, FOpenStanceAIOpponent::FromFightingStyle(Hong.Style), static_cast<int32>((Seed ^ 0x9E3779B9u) & 0x7fffffff))
		};
		AI[0].SetMoveTable(Table);
		AI[1].SetMoveTable(Table);

		FOpenStanceAIBoutResult Result;
		int32 LastRound = Sim.Match.Round;
		int32 RoundPoints[2] = { 0, 0 };
		// Every round, a golden round and the breaks, with room to spare.
		const float MaxSeconds = (Sim.RoundRules.RoundCount + 1) * (Sim.RoundRules.RoundSeconds + 30.0f) + 60.0f;
		const int32 Steps = FMath::RoundToInt(MaxSeconds / StepSeconds);
		int32 Step = 0;
		for (; Step < Steps; ++Step)
		{
			const FOpenStanceFighterControls C = AI[0].Step(Sim, 0, StepSeconds);
			const FOpenStanceFighterControls H = AI[1].Step(Sim, 1, StepSeconds);
			RoundPoints[0] = Sim.Fighters[0].State.Score;
			RoundPoints[1] = Sim.Fighters[1].State.Score;
			Sim.Step(StepSeconds, C, H);
			if (Sim.Match.Round != LastRound)
			{
				// A round's score is cleared when the next one starts: bank it.
				Result.Points[0] += RoundPoints[0];
				Result.Points[1] += RoundPoints[1];
				LastRound = Sim.Match.Round;
			}
			if (Sim.Match.State == EOpenStanceMatchState::Finished)
			{
				Result.bFinished = true;
				break;
			}
		}
		Result.Points[0] += Sim.Fighters[0].State.Score;
		Result.Points[1] += Sim.Fighters[1].State.Score;
		Result.RoundWins[0] = Sim.Fighters[0].RoundWins;
		Result.RoundWins[1] = Sim.Fighters[1].RoundWins;
		Result.SimulatedSeconds = (Step + 1) * StepSeconds;
		if (Result.bFinished)
		{
			Result.Winner = Sim.MatchWinner;
		}
		else
		{
			// Never seen: the one ahead on rounds, then points, then Chung.
			const bool bHong = Result.RoundWins[1] != Result.RoundWins[0] ? Result.RoundWins[1] > Result.RoundWins[0] : Result.Points[1] > Result.Points[0];
			Result.Winner = bHong ? EOpenStanceSide::Hong : EOpenStanceSide::Chung;
		}
		return Result;
	}
}
