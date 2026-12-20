#include "Combat/OpenStanceAI.h"

#include "Combat/OpenStanceMoveData.h"
#include "Engine/DataTable.h"

namespace
{
	using T = EOpenStanceTechnique;

	/** Each stick direction of a gesture is held this many 60 Hz steps: well inside the recognizer's window. */
	constexpr int32 GestureStepFrames = 3;

	/** The perception buffer keeps this much history; the slowest reaction is 450 ms. */
	constexpr double HistorySeconds = 1.0;

	/** An opponent further than this cannot reach with anything: no need to answer what they throw. */
	constexpr float ThreatRangeCm = 175.0f;

	/** Within this of its own edge a fighter stops backing up and circles toward the centre instead (feet included). */
	constexpr float EdgeWarningCm = 110.0f;

	/** Give up closing in for a technique after this long, and choose again. */
	constexpr float ApproachLimitSeconds = 2.5f;

	bool IsFree(const FOpenStanceFighterSim& F)
	{
		return F.State.CombatState == EOpenStanceCombatState::IdleMovement && !F.Machine.GetCurrentAttack();
	}

	bool CanAct(const FOpenStanceFighterSim& F)
	{
		switch (F.State.CombatState)
		{
		case EOpenStanceCombatState::IdleMovement:
		case EOpenStanceCombatState::ActiveDefense:
			return true;
		default:
			return false;
		}
	}

	EOpenStanceDPad GuardPad(EOpenStanceGuard Guard)
	{
		switch (Guard)
		{
		case EOpenStanceGuard::High: return EOpenStanceDPad::Up;
		case EOpenStanceGuard::Cross: return EOpenStanceDPad::Left;
		case EOpenStanceGuard::Low: return EOpenStanceDPad::Down;
		default: return EOpenStanceDPad::Right;
		}
	}

	FVector2D RightOf(const FVector2D& Facing)
	{
		// As the footwork's ToWorld: Unreal is left-handed, so with X forward Y is to the fighter's right.
		return FVector2D(-Facing.Y, Facing.X);
	}
}

FOpenStanceAIDifficultyTuning FOpenStanceAIDifficultyTuning::Get(EOpenStanceAIDifficulty Difficulty)
{
	// GDD 16.7: reaction 450 / 360 / 270 / 180 ms, and each level adds tactics and techniques. Novice holds its starting
	// values; Normal, Advanced and Master come from the tuning search (OpenStanceAITune -Goal=Ladder), each against the level
	// below. Retune in playtests.
	FOpenStanceAIDifficultyTuning Tn;
	switch (Difficulty)
	{
	case EOpenStanceAIDifficulty::Novice:
		// Keeps distance and pressures with grounded body kicks; never fakes, rarely counters, spends stamina freely.
		Tn.ReactionSeconds = 0.45f;
		Tn.ReadAccuracy = 0.45f;
		Tn.StaminaReserve = 0.0f;
		Tn.Variety = 0.25f;
		Tn.CounterChance = 0.1f;
		Tn.RangeErrorCm = 28.0f;
		Tn.DecisionSeconds = 1.4f;
		Tn.PassivityAttackSeconds = 4.0f;
		Tn.GetUpPressesPerSecond = 4.0f;
		Tn.bHeadKicks = false;
		Tn.bDash = false;
		break;
	case EOpenStanceAIDifficulty::Normal:
		// Adds counters and head kicks.
		Tn.ReactionSeconds = 0.36f;
		Tn.ReadAccuracy = 0.5f;
		Tn.StaminaReserve = 12.89f;
		Tn.Variety = 0.47f;
		Tn.CounterChance = 0.38f;
		Tn.RangeErrorCm = 13.0f;
		Tn.DecisionSeconds = 1.09f;
		Tn.PassivityAttackSeconds = 2.84f;
		Tn.GetUpPressesPerSecond = 6.0f;
		break;
	case EOpenStanceAIDifficulty::Advanced:
		// Adds fakes, spinning and jump kicks, Active Defense, and guard changes.
		Tn.ReactionSeconds = 0.27f;
		Tn.ReadAccuracy = 0.7f;
		Tn.StaminaReserve = 12.0f;
		Tn.Variety = 0.56f;
		Tn.CounterChance = 0.63f;
		Tn.RangeErrorCm = 8.0f;
		Tn.DecisionSeconds = 0.98f;
		Tn.PassivityAttackSeconds = 2.63f;
		Tn.GetUpPressesPerSecond = 8.0f;
		Tn.Adapt = 0.7f;
		Tn.bFakes = true;
		Tn.bSpinAndJump = true;
		Tn.bActiveDefense = true;
		Tn.bGuardChanges = true;
		break;
	case EOpenStanceAIDifficulty::Master:
		// The full move list, and it plays the score and the clock.
		Tn.ReactionSeconds = 0.18f;
		Tn.ReadAccuracy = 0.97f;
		Tn.StaminaReserve = 28.07f;
		Tn.Variety = 0.75f;
		Tn.CounterChance = 0.68f;
		Tn.RangeErrorCm = 7.0f;
		Tn.DecisionSeconds = 0.63f;
		Tn.PassivityAttackSeconds = 1.88f;
		Tn.GetUpPressesPerSecond = 10.0f;
		Tn.Adapt = 1.0f;
		Tn.bFakes = true;
		Tn.bSpinAndJump = true;
		Tn.bActiveDefense = true;
		Tn.bFullMoveList = true;
		Tn.bGuardChanges = true;
		Tn.bPlaysScoreAndClock = true;
		break;
	}
	return Tn;
}

FOpenStanceAIStyleTuning FOpenStanceAIStyleTuning::Get(EOpenStanceAIStyle Style)
{
	// GDD 5.4.3. The counter, head-kick and cut-kick styles come from the tuning search (OpenStanceAITune -Goal=Style), for an
	// even match with the all-rounder at Advanced; the pressure fighter's starting values already were. Retune in playtests.
	FOpenStanceAIStyleTuning S;
	switch (Style)
	{
	case EOpenStanceAIStyle::Counter:
		// Waits just outside reach and answers in the opponent's recovery.
		S.PreferredGapCm = 150.0f;
		S.PressureWeight = 0.39f;
		S.CounterWeight = 1.94f;
		S.KeepDistanceWeight = 1.72f;
		S.FakeWeight = 0.89f;
		S.HeadWeight = 0.96f;
		S.CutKickWeight = 1.16f;
		S.SpinWeight = 0.78f;
		S.PunchWeight = 1.43f;
		S.Guard = EOpenStanceGuard::Cross;
		break;
	case EOpenStanceAIStyle::Pressure:
		// Walks the opponent down to the edge and keeps throwing.
		S.PreferredGapCm = 130.0f;
		S.PressureWeight = 2.2f;
		S.CounterWeight = 0.5f;
		S.KeepDistanceWeight = 0.4f;
		S.FakeWeight = 1.2f;
		S.PunchWeight = 1.6f;
		S.Guard = EOpenStanceGuard::Low;
		break;
	case EOpenStanceAIStyle::HeadKicker:
		S.PreferredGapCm = 173.0f;
		S.HeadWeight = 1.98f;
		S.PunchWeight = 0.69f;
		S.PressureWeight = 1.88f;
		S.CounterWeight = 0.3f;
		S.KeepDistanceWeight = 0.71f;
		S.FakeWeight = 1.54f;
		S.CutKickWeight = 1.28f;
		S.SpinWeight = 1.35f;
		S.Guard = EOpenStanceGuard::High;
		break;
	case EOpenStanceAIStyle::CutKicker:
		// Blocks the opponent's way in with the front-leg side kick.
		S.PreferredGapCm = 156.0f;
		S.PressureWeight = 0.97f;
		S.CounterWeight = 0.99f;
		S.CutKickWeight = 2.54f;
		S.KeepDistanceWeight = 1.28f;
		S.FakeWeight = 1.37f;
		S.HeadWeight = 1.34f;
		S.SpinWeight = 1.06f;
		S.PunchWeight = 1.26f;
		S.Guard = EOpenStanceGuard::Mixed;
		break;
	default:
		break;
	}
	return S;
}

FOpenStanceAIOpponent::FOpenStanceAIOpponent(EOpenStanceAIDifficulty InDifficulty, EOpenStanceAIStyle InStyle, int32 Seed)
	: Difficulty(InDifficulty)
	, Style(InStyle)
	, Tuning(FOpenStanceAIDifficultyTuning::Get(InDifficulty))
	, StyleTuning(FOpenStanceAIStyleTuning::Get(InStyle))
	, Random(Seed)
	, InitialSeed(Seed)
{
	SeedRows = FOpenStanceMoveData::BuildSeedRows();
}

void FOpenStanceAIOpponent::Reset()
{
	Random.Initialize(InitialSeed);
	FMemory::Memzero(PickValue);
	FMemory::Memzero(PickTries);
	FMemory::Memzero(TacticValue);
	FMemory::Memzero(TacticTries);
	QueuedKey = -1;
	SeenAttacks = SeenHeadAttacks = 0;
	FakesWatched = FakeBites = 0;
	FakeWatchUntil = -1.0;
	bFakeBit = false;
	bOpponentDefends = false;
	Exchanges.Reset();
	TacticMine = TacticTheirs = 0;
	LearnRound = 0;
	Clock = 0.0;
	History.Reset();
	Tactic = EOpenStanceAITactic::KeepDistance;
	TacticLeft = 0.0f;
	Action = EAction::None;
	ActionElapsed = 0.0f;
	Planned = FPick();
	bPlannedCounter = false;
	bPlannedFollowUp = false;
	bPlannedCounter = false;
	Queue.Reset();
	QueueIndex = 0;
	AnsweredSerial = 0;
	DefendLeft = 0.0f;
	bCounterArmed = false;
	LastRound = 0;
	bGuardSet = false;
	GuardCooldown = 0.0f;
	TechniquesThrown = FakesThrown = DefensesRaised = CountersThrown = 0;
	FMemory::Memzero(TacticCounts);
	LastOwnSerial = 0;
	Doing.Reset();
}

FString FOpenStanceAIOpponent::DifficultyName(EOpenStanceAIDifficulty Value)
{
	switch (Value)
	{
	case EOpenStanceAIDifficulty::Novice: return TEXT("Novice");
	case EOpenStanceAIDifficulty::Advanced: return TEXT("Advanced");
	case EOpenStanceAIDifficulty::Master: return TEXT("Master");
	default: return TEXT("Normal");
	}
}

FString FOpenStanceAIOpponent::StyleName(EOpenStanceAIStyle Value)
{
	switch (Value)
	{
	case EOpenStanceAIStyle::Counter: return TEXT("Counter Fighter");
	case EOpenStanceAIStyle::Pressure: return TEXT("Pressure Fighter");
	case EOpenStanceAIStyle::HeadKicker: return TEXT("Head-Kick Specialist");
	case EOpenStanceAIStyle::CutKicker: return TEXT("Cut-Kick Blocker");
	default: return TEXT("All-Rounder");
	}
}

FString FOpenStanceAIOpponent::TacticName(EOpenStanceAITactic Value)
{
	switch (Value)
	{
	case EOpenStanceAITactic::Pressure: return TEXT("Pressure");
	case EOpenStanceAITactic::Fake: return TEXT("Fake");
	case EOpenStanceAITactic::Counter: return TEXT("Counter");
	case EOpenStanceAITactic::Recover: return TEXT("Recover");
	default: return TEXT("Keep Distance");
	}
}

bool FOpenStanceAIOpponent::ParseDifficulty(const FString& Text, EOpenStanceAIDifficulty& Out)
{
	const FString V = Text.TrimStartAndEnd();
	if (V.Equals(TEXT("Novice"), ESearchCase::IgnoreCase) || V.Equals(TEXT("Easy"), ESearchCase::IgnoreCase) || V == TEXT("0"))
	{
		Out = EOpenStanceAIDifficulty::Novice;
	}
	else if (V.Equals(TEXT("Normal"), ESearchCase::IgnoreCase) || V == TEXT("1"))
	{
		Out = EOpenStanceAIDifficulty::Normal;
	}
	else if (V.Equals(TEXT("Advanced"), ESearchCase::IgnoreCase) || V.Equals(TEXT("Hard"), ESearchCase::IgnoreCase) || V == TEXT("2"))
	{
		Out = EOpenStanceAIDifficulty::Advanced;
	}
	else if (V.Equals(TEXT("Master"), ESearchCase::IgnoreCase) || V == TEXT("3"))
	{
		Out = EOpenStanceAIDifficulty::Master;
	}
	else
	{
		return false;
	}
	return true;
}

bool FOpenStanceAIOpponent::ParseStyle(const FString& Text, EOpenStanceAIStyle& Out)
{
	const FString V = Text.TrimStartAndEnd().Replace(TEXT("-"), TEXT("")).Replace(TEXT(" "), TEXT(""));
	if (V.Equals(TEXT("AllRounder"), ESearchCase::IgnoreCase) || V.Equals(TEXT("All"), ESearchCase::IgnoreCase))
	{
		Out = EOpenStanceAIStyle::AllRounder;
	}
	else if (V.StartsWith(TEXT("Counter"), ESearchCase::IgnoreCase))
	{
		Out = EOpenStanceAIStyle::Counter;
	}
	else if (V.StartsWith(TEXT("Pressure"), ESearchCase::IgnoreCase))
	{
		Out = EOpenStanceAIStyle::Pressure;
	}
	else if (V.StartsWith(TEXT("Head"), ESearchCase::IgnoreCase) || V.Equals(TEXT("Kicker"), ESearchCase::IgnoreCase))
	{
		Out = EOpenStanceAIStyle::HeadKicker;
	}
	else if (V.StartsWith(TEXT("Cut"), ESearchCase::IgnoreCase))
	{
		Out = EOpenStanceAIStyle::CutKicker;
	}
	else
	{
		return false;
	}
	return true;
}

EOpenStanceAIStyle FOpenStanceAIOpponent::FromFightingStyle(EOpenStanceFightingStyle Value)
{
	switch (Value)
	{
	case EOpenStanceFightingStyle::Counter: return EOpenStanceAIStyle::Counter;
	case EOpenStanceFightingStyle::Kicker: return EOpenStanceAIStyle::HeadKicker;
	case EOpenStanceFightingStyle::Pressure: return EOpenStanceAIStyle::Pressure;
	case EOpenStanceFightingStyle::CutKicker: return EOpenStanceAIStyle::CutKicker;
	default: return EOpenStanceAIStyle::AllRounder;
	}
}

FString FOpenStanceAIOpponent::Describe() const
{
	return FString::Printf(TEXT("AI %s, %s: %s%s%s"), *DifficultyName(Difficulty), *StyleName(Style), *TacticName(Tactic),
		Doing.IsEmpty() ? TEXT("") : TEXT(" - "), *Doing);
}

float FOpenStanceAIOpponent::RangeCm(const FPick& Pick)
{
	// As the showcase director's distances: never inside the clinch range, and from where the technique reaches the
	// protector for a 175 cm kicker and opponent. Back-leg and spinning kicks step in on the way; jumps kick in place.
	switch (Pick.Technique)
	{
	case T::Punch: return 84.0f;
	case T::Axe: return 95.0f;
	case T::SpinSide:
	case T::SpinHook: return Pick.bJump ? 105.0f : 125.0f;
	case T::Tornado: return 105.0f;
	default: return Pick.bJump ? 105.0f : (Pick.bBackLeg ? 125.0f : 100.0f);
	}
}

float FOpenStanceAIOpponent::OpponentReach(const FOpenStanceMatchSim& Sim, int32 Self) const
{
	const FOpenStanceFighterSim& Me = Sim.Fighters[Self];
	const FOpenStanceFighterSim& Opp = Sim.Fighters[1 - Self];
	FPick Reach;
	Reach.Technique = T::Roundhouse;
	Reach.bBackLeg = true;
	const float Reference = FOpenStanceMovementTuning().ReferenceHeightCm;
	return RangeCm(Reach) * Opp.Motion.HeightCm / Reference + Sim.Hits.TrunkRadiusFraction * (Me.Motion.HeightCm - Reference) + 20.0f;
}

float FOpenStanceAIOpponent::WantRange(const FOpenStanceMatchSim& Sim, int32 Self, const FPick& Pick) const
{
	const FOpenStanceFighterSim& Me = Sim.Fighters[Self];
	const FOpenStanceFighterSim& Opp = Sim.Fighters[1 - Self];
	const float Reference = FOpenStanceMovementTuning().ReferenceHeightCm;
	const float Want = RangeCm(Pick) * Me.Motion.HeightCm / Reference + Sim.Hits.TrunkRadiusFraction * (Opp.Motion.HeightCm - Reference);
	return FMath::Max(Want, Sim.ClinchRules.ContactRangeCm + 6.0f);
}

TArray<FOpenStanceFighterControls> FOpenStanceAIOpponent::GestureFrames(const FPick& Pick, const FOpenStanceFighterState& State)
{
	TArray<FOpenStanceFighterControls> Out;
	if (Pick.Technique == T::Punch)
	{
		FOpenStanceFighterControls Punch;
		Punch.bX = true;
		Punch.bLB = Pick.bFake;
		Out.Add(Punch);
		Out.Add(FOpenStanceFighterControls());
		return Out;
	}
	FOpenStanceFighterControls Base;
	Base.bRB = Pick.bHead;
	Base.bRT = Pick.bBackLeg;
	Base.bLB = Pick.bFake;
	if (Pick.bJump)
	{
		// A tap of Y, released, then the gesture inside the jump window.
		FOpenStanceFighterControls Y;
		Y.bY = true;
		Out.Add(Y);
		Out.Add(Y);
		Out.Add(FOpenStanceFighterControls());
		Out.Add(FOpenStanceFighterControls());
	}
	// Toward is the side of the leg throwing the kick (FOpenStanceSkillStickRecognizer::ResolveStep).
	const EOpenStanceLegSide Leg = Pick.bBackLeg ? State.GetBackLeg() : State.GetLeadLeg();
	const float Toward = Leg == EOpenStanceLegSide::Right ? 1.0f : -1.0f;
	const FVector2D U(0.0f, 1.0f), D(0.0f, -1.0f), To(Toward, 0.0f), Away(-Toward, 0.0f);
	TArray<FVector2D> Path;
	switch (Pick.Technique)
	{
	case T::SideKick: Path = { U }; break;
	case T::Roundhouse: Path = { To }; break;
	case T::Hook: Path = { Away }; break;
	case T::SpinSide: Path = { D, U }; break;
	case T::Axe: Path = { To, U, D }; break;
	case T::SpinHook: Path = { To, D, Away }; break;
	case T::Tornado: Path = { To, D, Away, U, To }; break;
	default: break;
	}
	for (const FVector2D& Dir : Path)
	{
		FOpenStanceFighterControls C = Base;
		C.RightStick = Dir;
		for (int32 i = 0; i < GestureStepFrames; ++i)
		{
			Out.Add(C);
		}
	}
	// Released with the modifiers still held, then everything let go for longer than the recognizer's neutral grace
	// (0.06 s), so the next gesture starts a new path instead of extending this one (a roundhouse and a side kick
	// thrown back to back would otherwise read as the axe kick's quarter circle).
	Out.Add(Base);
	Out.Add(Base);
	for (int32 i = 0; i < 6; ++i)
	{
		Out.Add(FOpenStanceFighterControls());
	}
	return Out;
}

const FOpenStanceMoveRow* FOpenStanceAIOpponent::FindRow(const FPick& Pick) const
{
	const EOpenStanceTarget Target = Pick.bHead ? EOpenStanceTarget::Head : EOpenStanceTarget::Trunk;
	if (MoveTable)
	{
		return FOpenStanceMoveData::Find(*MoveTable, Pick.Technique, Target, Pick.bJump);
	}
	for (const TPair<FName, FOpenStanceMoveRow>& Pair : SeedRows)
	{
		if (Pair.Value.Technique == Pick.Technique && Pair.Value.Target == Target && Pair.Value.bJump == Pick.bJump)
		{
			return &Pair.Value;
		}
	}
	return nullptr;
}

float FOpenStanceAIOpponent::Cost(const FPick& Pick) const
{
	const FOpenStanceMoveRow* Row = FindRow(Pick);
	return Row ? Row->StaminaCost : 10.0f;
}

bool FOpenStanceAIOpponent::IsAllowed(const FPick& Pick) const
{
	// The gestures' own rules (FOpenStanceSkillStickRecognizer::MakeDefaultGestures): the axe is head only, the spin
	// hook needs the back leg, the tornado is always airborne, the spin side kick has no jump version, and a punch is X.
	switch (Pick.Technique)
	{
	case T::Punch:
		if (Pick.bHead || Pick.bBackLeg || Pick.bJump)
		{
			return false;
		}
		break;
	case T::Axe:
		if (!Pick.bHead)
		{
			return false;
		}
		break;
	case T::SpinHook:
		if (!Pick.bBackLeg)
		{
			return false;
		}
		break;
	case T::SpinSide:
		if (Pick.bJump || Pick.bBackLeg)
		{
			return false;
		}
		break;
	case T::Tornado:
		if (!Pick.bJump || Pick.bBackLeg)
		{
			return false;
		}
		break;
	default:
		break;
	}
	// What each level adds (GDD 16.7).
	const bool bSpinning = FOpenStanceMoveData::IsSpinning(Pick.Technique);
	if (Difficulty == EOpenStanceAIDifficulty::Novice && Pick.Technique == T::Punch)
	{
		return false;   // Novice pressures with kicks to the body
	}
	if (Pick.bHead && !Tuning.bHeadKicks)
	{
		return false;
	}
	if ((bSpinning || Pick.bJump) && !Tuning.bSpinAndJump)
	{
		return false;
	}
	const bool bRest = Pick.Technique == T::Axe || Pick.Technique == T::Tornado || (Pick.Technique == T::SpinHook && Pick.bJump);
	if (bRest && !Tuning.bFullMoveList)
	{
		return false;
	}
	return FindRow(Pick) != nullptr;
}

void FOpenStanceAIOpponent::Observe(const FOpenStanceMatchSim& Sim, int32 Self)
{
	// Only what shows on the mat: the opponent's body, the technique it has started (a fake looks the same), its guard
	// and its stamina bar. Never its controller.
	const FOpenStanceFighterSim& Opp = Sim.Fighters[1 - Self];
	FSeen Seen;
	Seen.Time = Clock;
	Seen.State = Opp.State.CombatState;
	Seen.Position = Opp.Motion.Position;
	Seen.Velocity = Opp.Motion.Velocity;
	Seen.Stamina = Opp.State.Stamina;
	Seen.Guarding = Opp.Guarding;
	if (const FOpenStanceAttackRequest* Attack = Opp.Machine.GetCurrentAttack())
	{
		Seen.bAttack = true;
		Seen.AttackSerial = Opp.Machine.GetAttackSerial();
		Seen.Technique = Attack->Row.Technique;
		Seen.Target = Attack->Row.Target;
		Seen.bSpinning = Attack->Row.bSpinning;
	}
	History.Add(Seen);
	int32 Drop = 0;
	while (Drop < History.Num() - 1 && History[Drop].Time < Clock - HistorySeconds)
	{
		++Drop;
	}
	if (Drop > 0)
	{
		History.RemoveAt(0, Drop, EAllowShrinking::No);
	}
}

const FOpenStanceAIOpponent::FSeen* FOpenStanceAIOpponent::Perceived() const
{
	// The newest moment at least ReactionSeconds old: the AI acts on the opponent as they were then.
	const double SeenAt = Clock - Tuning.ReactionSeconds;
	for (int32 Index = History.Num() - 1; Index >= 0; --Index)
	{
		if (History[Index].Time <= SeenAt + KINDA_SMALL_NUMBER)
		{
			return &History[Index];
		}
	}
	return nullptr;
}

void FOpenStanceAIOpponent::ChooseTactic(const FOpenStanceMatchSim& Sim, int32 Self)
{
	const FOpenStanceFighterSim& Me = Sim.Fighters[Self];
	const FOpenStanceFighterSim& Opp = Sim.Fighters[1 - Self];
	float Weights[5] = {};
	auto W = [&Weights](EOpenStanceAITactic Tactic) -> float& { return Weights[static_cast<int32>(Tactic)]; };
	W(EOpenStanceAITactic::KeepDistance) = 0.6f * StyleTuning.KeepDistanceWeight;
	W(EOpenStanceAITactic::Pressure) = 1.0f * StyleTuning.PressureWeight;
	W(EOpenStanceAITactic::Counter) = Tuning.CounterChance * 1.2f * StyleTuning.CounterWeight;
	W(EOpenStanceAITactic::Fake) = Tuning.bFakes ? 0.6f * StyleTuning.FakeWeight : 0.0f;
	// A fake only pays against an opponent who reacts to it: as often as this one has bitten (Advanced and Master).
	if (Tuning.Adapt > 0.0f)
	{
		// An opponent who never reacts makes every fake a free look at a fighter who has spent the stamina of a real kick and
		// is recovering: after a few ignored fakes it all but stops faking.
		const float BiteRate = (FakeBites + 1.0f) / (FakesWatched + 2.0f);
		W(EOpenStanceAITactic::Fake) *= bOpponentDefends ? FMath::Clamp(FMath::Square(BiteRate * 2.0f), 0.02f, 1.5f) : 0.0f;
	}

	// Stamina management: below the reserve (and a margin) it backs off to recover. Novice keeps no reserve.
	if (Tuning.StaminaReserve > 0.0f && Me.State.Stamina < Tuning.StaminaReserve + 10.0f)
	{
		W(EOpenStanceAITactic::Recover) = 3.0f;
		W(EOpenStanceAITactic::Pressure) *= 0.3f;
		W(EOpenStanceAITactic::Fake) *= 0.2f;
	}
	// A tired opponent is a target.
	if (Opp.State.Stamina < Opp.State.LowStaminaThreshold && Tuning.StaminaReserve > 0.0f)
	{
		W(EOpenStanceAITactic::Pressure) *= 1.5f;
	}

	// Master plays the score and the clock: late in the last round, keep away when ahead, take risks when behind.
	if (Tuning.bPlaysScoreAndClock)
	{
		const int32 Lead = Me.State.Score - Opp.State.Score;
		const bool bLate = Sim.Match.ClockSeconds < 40.0f;
		if (bLate && Lead > 0)
		{
			W(EOpenStanceAITactic::KeepDistance) *= 3.0f;
			W(EOpenStanceAITactic::Counter) *= 1.5f;
			W(EOpenStanceAITactic::Pressure) *= 0.4f;
			W(EOpenStanceAITactic::Fake) *= 0.5f;
		}
		else if (bLate && Lead < 0)
		{
			W(EOpenStanceAITactic::Pressure) *= 2.5f;
			W(EOpenStanceAITactic::Fake) *= 1.5f;
			W(EOpenStanceAITactic::KeepDistance) *= 0.2f;
			W(EOpenStanceAITactic::Counter) *= 0.5f;
		}
	}

	// What it has learned: the spell of the tactic in force ends here, and tactics that have paid off against this
	// opponent weigh more, those that cost points less (Advanced and Master).
	if (Tuning.Adapt > 0.0f)
	{
		const int32 Was = static_cast<int32>(Tactic);
		const int32 Net = (Me.State.Score - TacticMine) - (Opp.State.Score - TacticTheirs);
		TacticValue[Was] += (static_cast<float>(Net) - TacticValue[Was]) * 0.2f;
		++TacticTries[Was];
		TacticMine = Me.State.Score;
		TacticTheirs = Opp.State.Score;
		for (int32 Index = 0; Index < 5; ++Index)
		{
			if (Index != static_cast<int32>(EOpenStanceAITactic::Recover))
			{
				Weights[Index] *= FMath::Exp(FMath::Clamp(Tuning.Adapt * Learned(TacticValue[Index], TacticTries[Index]) * 0.6f, -2.0f, 1.5f));
			}
		}
	}

	float Total = 0.0f;
	for (const float Weight : Weights)
	{
		Total += Weight;
	}
	float Roll = Random.FRand() * Total;
	EOpenStanceAITactic Chosen = EOpenStanceAITactic::KeepDistance;
	for (int32 Index = 0; Index < 5; ++Index)
	{
		if (Roll < Weights[Index])
		{
			Chosen = static_cast<EOpenStanceAITactic>(Index);
			break;
		}
		Roll -= Weights[Index];
	}
	if (Chosen != Tactic)
	{
		Planned = FPick();
		bPlannedCounter = false;
		Action = EAction::None;
	}
	Tactic = Chosen;
	++TacticCounts[static_cast<int32>(Chosen)];
	TacticLeft = Tuning.DecisionSeconds * Random.FRandRange(0.67f, 1.33f);
}

bool FOpenStanceAIOpponent::ChooseTechnique(const FOpenStanceMatchSim& Sim, int32 Self, bool bCounter, FPick& Out)
{
	const FOpenStanceFighterSim& Me = Sim.Fighters[Self];
	const FOpenStanceFighterSim& Opp = Sim.Fighters[1 - Self];
	const FSeen* Seen = Perceived();
	const float Distance = static_cast<float>(FVector2D::Distance(Me.Motion.Position, Opp.Motion.Position));
	const int32 Lead = Me.State.Score - Opp.State.Score;
	const bool bRisky = Tuning.bPlaysScoreAndClock && Lead < 0 && Sim.Match.ClockSeconds < 40.0f;
	const bool bSafe = Tuning.bPlaysScoreAndClock && Lead > 0 && Sim.Match.ClockSeconds < 40.0f;

	struct FOption
	{
		FPick Pick;
		float Utility = 0.0f;
	};
	TArray<FOption> Options;
	const T Techniques[] = { T::SideKick, T::Roundhouse, T::Hook, T::Axe, T::SpinSide, T::SpinHook, T::Tornado, T::Punch };
	for (const T Technique : Techniques)
	{
		for (int32 Head = 0; Head < 2; ++Head)
		{
			for (int32 Back = 0; Back < 2; ++Back)
			{
				for (int32 Jump = 0; Jump < 2; ++Jump)
				{
					FPick Pick;
					Pick.Technique = Technique;
					Pick.bHead = Head == 1;
					Pick.bBackLeg = Back == 1;
					Pick.bJump = Jump == 1;
					if (!IsAllowed(Pick))
					{
						continue;
					}
					const FOpenStanceMoveRow* Row = FindRow(Pick);
					const float StaminaCost = Row->StaminaCost;
					// Stamina management: never start what would spend the reserve. Novice keeps none.
					if (Me.State.Stamina - StaminaCost < Tuning.StaminaReserve && Tuning.StaminaReserve > 0.0f)
					{
						continue;
					}
					const bool bSpinning = FOpenStanceMoveData::IsSpinning(Technique);
					// A spinning or jumping kick is slow to start and long to recover: a fighter who reads the match keeps
					// it for an opening, an opponent recovering, reeling or caught mid-technique, or as a counter.
					if (Tuning.Adapt > 0.0f && (bSpinning || Pick.bJump) && !bCounter)
					{
						const bool bOpening = Seen && (Seen->State == EOpenStanceCombatState::AttackRecovery || Seen->State == EOpenStanceCombatState::HitReaction
							|| Seen->State == EOpenStanceCombatState::Staggered || Seen->State == EOpenStanceCombatState::AttackStartup);
						if (!bOpening)
						{
							continue;
						}
					}
					const float Points = static_cast<float>(FOpenStanceMoveData::PointsFor(Technique, Pick.bHead ? EOpenStanceTarget::Head : EOpenStanceTarget::Trunk, bSpinning));
					// Quick techniques land more often; slow ones are read and blocked.
					float Land = FMath::Clamp(1.0f - Row->StartupSeconds * 1.3f, 0.15f, 1.0f) * (1.0f - Row->SelfFallChance * 2.0f);
					// The head is the smaller target and the one a guard covers first: head kicks land less often.
					Land *= Pick.bHead ? 0.7f : 1.0f;
					if (Seen)
					{
						// What the opponent's guard covers right now (as seen).
						if (Seen->State == EOpenStanceCombatState::ActiveDefense)
						{
							const bool bCovered = Pick.bHead ? Seen->Guarding == EOpenStanceGuarding::HighBlock : Seen->Guarding != EOpenStanceGuarding::HighBlock;
							Land *= bCovered ? 0.5f : 1.2f;
						}
						// A recovering opponent cannot answer.
						if (Seen->State == EOpenStanceCombatState::AttackRecovery || Seen->State == EOpenStanceCombatState::HitReaction)
						{
							Land *= 1.4f;
						}
					}
					// Closer to the range it already has is better: less walking in.
					const float Walk = FMath::Abs(Distance - WantRange(Sim, Self, Pick));
					Land *= FMath::Clamp(1.0f - Walk / 260.0f, 0.3f, 1.0f);

					float StyleScale = 1.0f;
					StyleScale *= Pick.bHead ? StyleTuning.HeadWeight : 1.0f;
					StyleScale *= bSpinning ? StyleTuning.SpinWeight : 1.0f;
					StyleScale *= Technique == T::Punch ? StyleTuning.PunchWeight : 1.0f;
					if (Technique == T::SideKick && !Pick.bHead && !Pick.bBackLeg && !Pick.bJump)
					{
						StyleScale *= StyleTuning.CutKickWeight;
					}
					// The guard it stands in makes some techniques quicker (GDD 8.7).
					StyleScale /= Sim.GuardRules.GetStartupScale(Me.State.Guard, Pick.bHead);

					const float PointExp = bRisky ? 1.4f : (bSafe ? 0.5f : 0.85f);
					float Utility = FMath::Pow(Points, PointExp) * Land * StyleScale;
					// What has scored against this opponent, and what has been punished (Advanced and Master).
					if (Tuning.Adapt > 0.0f)
					{
						const int32 Key = PickKey(Pick);
						Utility *= FMath::Exp(FMath::Clamp(Tuning.Adapt * Learned(PickValue[Key], PickTries[Key]) * 0.5f, -2.0f, 1.5f));
					}
					if (bCounter)
					{
						// A counter has to land before the opponent recovers: quick first.
						Utility *= FMath::Clamp(1.6f - Row->StartupSeconds * 2.5f, 0.1f, 1.5f);
					}
					// Spending stamina is costlier the less there is.
					const float Tired = 1.0f - Me.State.Stamina / FMath::Max(Me.State.MaxStamina, 1.0f);
					Utility -= StaminaCost / 100.0f * (0.5f + 2.0f * Tired) * (Tuning.StaminaReserve > 0.0f ? 1.0f : 0.2f);
					if (Utility > 0.0f)
					{
						Options.Add({ Pick, Utility });
					}
				}
			}
		}
	}
	if (Options.IsEmpty())
	{
		return false;
	}
	Options.Sort([](const FOption& A, const FOption& B) { return A.Utility > B.Utility; });
	// Variety: it chooses among the options nearly as good as the best, a wider band and a flatter weighting the higher
	// the variety. Variety makes it hard to read, not careless: it never reaches for a clearly worse technique.
	const float Band = Options[0].Utility * (1.0f - (0.1f + 0.3f * Tuning.Variety));
	int32 Considered = 1;
	while (Considered < Options.Num() && Options[Considered].Utility >= Band)
	{
		++Considered;
	}
	const float Sharpness = 1.0f + 3.0f * (1.0f - Tuning.Variety);
	float Total = 0.0f;
	for (int32 Index = 0; Index < Considered; ++Index)
	{
		Options[Index].Utility = FMath::Pow(Options[Index].Utility, Sharpness);
		Total += Options[Index].Utility;
	}
	float Roll = Random.FRand() * Total;
	for (int32 Index = 0; Index < Considered; ++Index)
	{
		if (Roll < Options[Index].Utility || Index == Considered - 1)
		{
			Out = Options[Index].Pick;
			return true;
		}
		Roll -= Options[Index].Utility;
	}
	return false;
}

int32 FOpenStanceAIOpponent::PickKey(const FPick& Pick)
{
	const int32 Technique = FMath::Clamp(static_cast<int32>(Pick.Technique), 0, 15);
	return Technique * 8 + (Pick.bHead ? 4 : 0) + (Pick.bBackLeg ? 2 : 0) + (Pick.bJump ? 1 : 0);
}

void FOpenStanceAIOpponent::Learn(const FOpenStanceMatchSim& Sim, int32 Self)
{
	if (Tuning.Adapt <= 0.0f)
	{
		return;
	}
	const FOpenStanceFighterSim& Me = Sim.Fighters[Self];
	const FOpenStanceFighterSim& Opp = Sim.Fighters[1 - Self];
	// The score starts again each round: what was being watched is dropped, what was learned is kept.
	if (Sim.Match.Round != LearnRound)
	{
		LearnRound = Sim.Match.Round;
		Exchanges.Reset();
		TacticMine = Me.State.Score;
		TacticTheirs = Opp.State.Score;
		return;
	}
	for (int32 Index = Exchanges.Num() - 1; Index >= 0; --Index)
	{
		const FExchange& Exchange = Exchanges[Index];
		if (Clock < Exchange.EndClock)
		{
			continue;
		}
		const float Net = static_cast<float>((Me.State.Score - Exchange.Mine) - (Opp.State.Score - Exchange.Theirs));
		PickValue[Exchange.Key] += (Net - PickValue[Exchange.Key]) * 0.25f;
		++PickTries[Exchange.Key];
		Exchanges.RemoveAtSwap(Index);
	}
}

FVector2D FOpenStanceAIOpponent::MoveStick(const FOpenStanceMatchSim& Sim, int32 Self, float WantGapCm) const
{
	// The left stick in the fighter's own frame (X right, Y forward), toward the gap it wants, steering off the edge.
	const FOpenStanceFighterSim& Me = Sim.Fighters[Self];
	const FOpenStanceFighterSim& Opp = Sim.Fighters[1 - Self];
	const float Distance = static_cast<float>(FVector2D::Distance(Me.Motion.Position, Opp.Motion.Position));
	FVector2D Stick = FVector2D::ZeroVector;
	if (Distance > WantGapCm + 10.0f)
	{
		Stick.Y = 1.0f;
	}
	else if (Distance < WantGapCm - 20.0f)
	{
		Stick.Y = -1.0f;
	}
	// Never into the clinch.
	if (Distance < Sim.ClinchRules.ContactRangeCm + 8.0f)
	{
		Stick.Y = -1.0f;
	}
	// Boundary awareness (GDD 8.4): near the edge, a step back that would go further out becomes a circle toward the centre.
	const FVector2D Facing = Me.Motion.Facing.GetSafeNormal();
	const FVector2D Right = RightOf(Facing);
	const float Overhang = Sim.PenaltyRules.GetOverhangCm(Me.Motion.Position) + Sim.PenaltyRules.FootReachCm;
	if (Overhang > -EdgeWarningCm)
	{
		const FVector2D World = Facing * Stick.Y + Right * Stick.X;
		const FVector2D Outward = Me.Motion.Position.GetSafeNormal();
		if (FVector2D::DotProduct(World, Outward) > -0.1f || Stick.IsNearlyZero())
		{
			const float SideToCentre = FVector2D::DotProduct(Right, -Me.Motion.Position) >= 0.0f ? 1.0f : -1.0f;
			Stick.X = SideToCentre;
			// With the opponent between it and the centre, circling alone keeps it on the line; push past if very close.
			Stick.Y = FMath::Max(Stick.Y, Overhang > -EdgeWarningCm * 0.5f ? 0.5f : 0.0f);
		}
	}
	else if (Stick.Y == 0.0f && CircleLeft > 0.0f)
	{
		Stick.X = CircleSign;
	}
	return Stick;
}

void FOpenStanceAIOpponent::QueueTechnique(const FOpenStanceMatchSim& Sim, int32 Self, const FPick& Pick)
{
	Queue = GestureFrames(Pick, Sim.Fighters[Self].State);
	QueueIndex = 0;
	QueuedKey = Pick.bFake ? -1 : PickKey(Pick);
	CountersThrown += bPlannedCounter && !Pick.bFake ? 1 : 0;
	bPlannedCounter = false;
	Action = EAction::Technique;
	Doing = FString::Printf(TEXT("%s%s%s%s%s"), Pick.bFake ? TEXT("fake ") : TEXT(""), Pick.bJump ? TEXT("jump ") : TEXT(""),
		Pick.bBackLeg ? TEXT("back-leg ") : TEXT(""), *StaticEnum<EOpenStanceTechnique>()->GetNameStringByValue(static_cast<int64>(Pick.Technique)),
		Pick.bHead ? TEXT(" to the head") : TEXT(" to the body"));
}

void FOpenStanceAIOpponent::React(const FOpenStanceMatchSim& Sim, int32 Self, const FSeen& Seen)
{
	AnsweredSerial = Seen.AttackSerial;
	++SeenAttacks;
	SeenHeadAttacks += Seen.Target == EOpenStanceTarget::Head ? 1 : 0;
	const FOpenStanceFighterSim& Me = Sim.Fighters[Self];
	const float Distance = static_cast<float>(FVector2D::Distance(Me.Motion.Position, Seen.Position));
	if (Distance > ThreatRangeCm)
	{
		return;   // out of reach: let it miss
	}
	const bool bRead = Random.FRand() < Tuning.ReadAccuracy;
	// Whatever the read, a counter may follow once the technique is spent.
	bCounterArmed = Tuning.bAttacks && Random.FRand() < Tuning.CounterChance * (Tactic == EOpenStanceAITactic::Counter ? 1.5f : 1.0f);

	if (Tuning.bActiveDefense)
	{
		// Active Defense (GDD 8.8): the right answer for what was seen, or on a misread a wrong one, or none.
		EOpenStanceGuarding Answer = EOpenStanceGuarding::ClosedGuard;
		if (Seen.Target == EOpenStanceTarget::Head)
		{
			Answer = EOpenStanceGuarding::HighBlock;
		}
		else if (Seen.bSpinning)
		{
			Answer = EOpenStanceGuarding::Sway;
		}
		else if (Seen.Technique == T::Roundhouse && Random.FRand() < 0.3f)
		{
			Answer = EOpenStanceGuarding::LegCheck;
		}
		if (!bRead)
		{
			if (Random.FRand() < 0.5f)
			{
				return;   // did not see it coming
			}
			const EOpenStanceGuarding Wrong[] = { EOpenStanceGuarding::ClosedGuard, EOpenStanceGuarding::HighBlock, EOpenStanceGuarding::LegCheck };
			EOpenStanceGuarding Pick = Wrong[Random.RandRange(0, 2)];
			if (Pick == Answer)
			{
				Pick = Answer == EOpenStanceGuarding::HighBlock ? EOpenStanceGuarding::LegCheck : EOpenStanceGuarding::HighBlock;
			}
			Answer = Pick;
		}
		DefendControls = FOpenStanceFighterControls();
		DefendControls.bLT = true;
		switch (Answer)
		{
		case EOpenStanceGuarding::HighBlock: DefendControls.RightStick = FVector2D(0.0f, 1.0f); break;
		case EOpenStanceGuarding::LegCheck: DefendControls.RightStick = FVector2D(0.0f, -1.0f); break;
		case EOpenStanceGuarding::Sway: DefendControls.RightStick = FVector2D(Random.FRand() < 0.5f ? -1.0f : 1.0f, 0.0f); break;
		default: break;
		}
		// Held through the technique's active phase, then let go (a sway is quick: held long it covers nothing).
		DefendLeft = Answer == EOpenStanceGuarding::Sway ? 0.3f : 0.55f;
		Action = EAction::Defend;
		Queue.Reset();
		QueueIndex = 0;
		Planned = FPick();
		bPlannedCounter = false;
		++DefensesRaised;
		Doing = FString::Printf(TEXT("defends (%s)"), bRead ? TEXT("read") : TEXT("misread"));
		return;
	}

	// Without Active Defense (Novice, Normal) distance is the defense: step or dash out of reach.
	if (!bRead)
	{
		return;
	}
	Queue.Reset();
	QueueIndex = 0;
	Planned = FPick();
	bPlannedCounter = false;
	const FVector2D Back = MoveStick(Sim, Self, Distance + 200.0f);
	if (Tuning.bDash && Random.FRand() < 0.6f)
	{
		FOpenStanceFighterControls Dash;
		Dash.bB = true;
		Dash.LeftStick = Back;
		Queue.Add(Dash);
		Queue.Add(FOpenStanceFighterControls());
	}
	else
	{
		FOpenStanceFighterControls StepBack;
		StepBack.LeftStick = Back;
		Queue.Init(StepBack, 22);
	}
	Action = EAction::Retreat;
	Doing = TEXT("steps out of reach");
}

FOpenStanceFighterControls FOpenStanceAIOpponent::Step(const FOpenStanceMatchSim& Sim, int32 Self, float DeltaSeconds)
{
	Clock += DeltaSeconds;
	Observe(Sim, Self);
	FOpenStanceFighterControls Out;
	const FOpenStanceFighterSim& Me = Sim.Fighters[Self];
	const FOpenStanceFighterSim& Opp = Sim.Fighters[1 - Self];

	// Counts what it actually started (its own fighter, not the opponent's).
	if (const FOpenStanceAttackRequest* Attack = Me.Machine.GetCurrentAttack())
	{
		if (Me.Machine.GetAttackSerial() != LastOwnSerial)
		{
			LastOwnSerial = Me.Machine.GetAttackSerial();
			++TechniquesThrown;
			FakesThrown += Attack->bFake ? 1 : 0;
			if (Tuning.Adapt > 0.0f && Attack->bFake)
			{
				FakeWatchUntil = Clock + 0.6;
				bFakeBit = false;
			}
			if (Tuning.Adapt > 0.0f && QueuedKey >= 0 && !Attack->bFake)
			{
				// Watch this exchange: what it scores, and what comes back, until its recovery is well over.
				FExchange& Exchange = Exchanges.AddDefaulted_GetRef();
				Exchange.Key = QueuedKey;
				Exchange.EndClock = Clock + Attack->Row.StartupSeconds + Attack->Row.ActiveSeconds + Attack->Row.RecoverySeconds + 0.4;
				Exchange.Mine = Me.State.Score;
				Exchange.Theirs = Opp.State.Score;
			}
			QueuedKey = -1;
		}
	}
	// Did the opponent bite on the fake: a defence raised against it, which leaves the opening the real kick goes into?
	bOpponentDefends |= Opp.State.CombatState == EOpenStanceCombatState::ActiveDefense;
	if (FakeWatchUntil >= 0.0)
	{
		bFakeBit |= Opp.State.CombatState == EOpenStanceCombatState::ActiveDefense;
		if (Clock >= FakeWatchUntil)
		{
			++FakesWatched;
			FakeBites += bFakeBit ? 1 : 0;
			FakeWatchUntil = -1.0;
		}
	}
	Learn(Sim, Self);

	// Outside play every control is ignored, and one held over kye-sok waits for its release: let everything go, and
	// start each round fresh (its guard again, no plan).
	if (!Sim.Match.IsPlayLive())
	{
		// Knocked down under the count: tap A to get up before YEODEOL, faster at higher levels (GDD 8.10).
		if (Sim.IsCountedFighter(Self) && Me.State.CombatState == EOpenStanceCombatState::KnockedDown)
		{
			Out.bA = FMath::Frac(Clock * Tuning.GetUpPressesPerSecond) < 0.5f;
			Doing = TEXT("fights to get up");
			return Out;
		}
		if (Sim.Match.Round != LastRound || Sim.Match.State == EOpenStanceMatchState::RoundBreak)
		{
			bGuardSet = false;
		}
		LastRound = Sim.Match.Round;
		Queue.Reset();
		QueueIndex = 0;
		Action = EAction::None;
		Planned = FPick();
		bPlannedCounter = false;
		bPlannedFollowUp = false;
		DefendLeft = 0.0f;
		bCounterArmed = false;
		Doing = TEXT("waits for play");
		return Out;
	}
	LastRound = Sim.Match.Round;
	GuardCooldown = FMath::Max(0.0f, GuardCooldown - DeltaSeconds);
	CircleLeft -= DeltaSeconds;
	if (CircleLeft <= -Random.FRandRange(0.5f, 1.5f))
	{
		CircleSign = Random.FRand() < 0.5f ? -1.0f : 1.0f;
		CircleLeft = Random.FRandRange(0.6f, 1.6f);
	}

	// Hit, staggered or down: nothing to do until it is back on its feet.
	if (!CanAct(Me) && !Me.Machine.GetCurrentAttack())
	{
		Queue.Reset();
		QueueIndex = 0;
		Action = EAction::None;
		DefendLeft = 0.0f;
		Doing = TEXT("recovers from the hit");
		return Out;
	}

	// The style's guard, taken at the start of each round (GDD 8.7).
	if (!bGuardSet && IsFree(Me) && Queue.IsEmpty())
	{
		bGuardSet = true;
		if (Me.State.Guard != StyleTuning.Guard)
		{
			Out.DPad = GuardPad(StyleTuning.Guard);
			return Out;
		}
	}

	// A queued gesture, step or dash plays out frame by frame.
	if (QueueIndex < Queue.Num())
	{
		Out = Queue[QueueIndex++];
		return Out;
	}
	if (Queue.Num() > 0)
	{
		Queue.Reset();
		QueueIndex = 0;
		if (Action == EAction::Technique)
		{
			Planned = FPick();
			bPlannedCounter = false;
		}
		Action = EAction::None;
	}

	// Holding a defense.
	if (DefendLeft > 0.0f)
	{
		DefendLeft -= DeltaSeconds;
		Out = DefendControls;
		return Out;
	}

	// Its own technique is still running: nothing new until it is over.
	if (Me.Machine.GetCurrentAttack())
	{
		return Out;
	}

	const FSeen* Seen = Perceived();
	const float Distance = static_cast<float>(FVector2D::Distance(Me.Motion.Position, Opp.Motion.Position));

	// An attack it has now seen gets one read.
	if (Seen && Seen->bAttack && Seen->AttackSerial != AnsweredSerial
		&& (Seen->State == EOpenStanceCombatState::AttackStartup || Seen->State == EOpenStanceCombatState::AttackActive))
	{
		React(Sim, Self, *Seen);
		if (QueueIndex < Queue.Num())
		{
			Out = Queue[QueueIndex++];
			return Out;
		}
		if (DefendLeft > 0.0f)
		{
			DefendLeft -= DeltaSeconds;
			Out = DefendControls;
			return Out;
		}
	}

	// A counter, once the opponent's technique is spent (its recovery, as seen).
	if (bCounterArmed && Seen && (Seen->State == EOpenStanceCombatState::AttackRecovery || (!Seen->bAttack && Seen->State == EOpenStanceCombatState::IdleMovement)))
	{
		bCounterArmed = false;
		FPick Counter;
		if (Seen->State == EOpenStanceCombatState::AttackRecovery && IsFree(Me) && ChooseTechnique(Sim, Self, true, Counter))
		{
			// Whatever the tactic was, this is a counter now: close in and throw it, or let it go if it cannot be reached.
			Planned = Counter;
			bPlannedFollowUp = false;
			bPlannedCounter = true;
			Tactic = EOpenStanceAITactic::Pressure;
			TacticLeft = 1.0f;
			Action = EAction::Approach;
			ActionElapsed = ApproachLimitSeconds - 0.6f;   // a counter is now or never
			RangeError = Random.FRandRange(-Tuning.RangeErrorCm, Tuning.RangeErrorCm);
		}
	}

	// The follow-up of a fake: the real technique as soon as the fake has finished.
	if (bPlannedFollowUp && IsFree(Me))
	{
		bPlannedFollowUp = false;
		bool bFollow = true;
		// A fighter who reads the match throws the real kick at what the reaction left open: a high block leaves the body,
		// a closed guard the head. If the opponent attacked into the fake instead, it defends rather than trading.
		if (Tuning.Adapt > 0.0f && Seen)
		{
			if (Seen->bAttack && (Seen->State == EOpenStanceCombatState::AttackStartup || Seen->State == EOpenStanceCombatState::AttackActive))
			{
				bFollow = false;
			}
			else if (Seen->State == EOpenStanceCombatState::ActiveDefense)
			{
				FPick Open = FollowUp;
				Open.bHead = Seen->Guarding == EOpenStanceGuarding::HighBlock ? false
					: Seen->Guarding == EOpenStanceGuarding::ClosedGuard ? true : FollowUp.bHead;
				if (Open.bHead != FollowUp.bHead && IsAllowed(Open))
				{
					FollowUp = Open;
				}
			}
		}
		if (bFollow && Distance < WantRange(Sim, Self, FollowUp) + 40.0f)
		{
			QueueTechnique(Sim, Self, FollowUp);
			Out = Queue[QueueIndex++];
			return Out;
		}
	}

	// The State Tree's tactic, chosen every second or so; the passivity call forces an attack whatever it was.
	TacticLeft -= DeltaSeconds;
	if (TacticLeft <= 0.0f && Action != EAction::Approach)
	{
		ChooseTactic(Sim, Self);
	}
	if (!Tuning.bAttacks)
	{
		Tactic = EOpenStanceAITactic::KeepDistance;   // a partner that only defends
		bCounterArmed = false;
	}
	else if (Sim.PassivityElapsed >= Tuning.PassivityAttackSeconds && Tactic != EOpenStanceAITactic::Pressure && Tactic != EOpenStanceAITactic::Fake)
	{
		Tactic = EOpenStanceAITactic::Pressure;
		TacticLeft = Tuning.DecisionSeconds;
		Planned = FPick();
		bPlannedCounter = false;
	}

	switch (Tactic)
	{
	case EOpenStanceAITactic::Pressure:
	case EOpenStanceAITactic::Fake:
	{
		if (Planned.Technique == T::None)
		{
			if (!ChooseTechnique(Sim, Self, false, Planned))
			{
				Tactic = EOpenStanceAITactic::Recover;
				Doing = TEXT("too tired to attack");
				break;
			}
			Action = EAction::Approach;
			ActionElapsed = 0.0f;
			RangeError = Random.FRandRange(-Tuning.RangeErrorCm, Tuning.RangeErrorCm);
		}
		// The guard that starts this technique quickest (GDD 8.7), if it has time to change: only well out of the opponent's
		// reach, since hands moving between guards cover nothing.
		if (Tuning.bGuardChanges && GuardCooldown <= 0.0f && Distance > FMath::Max(WantRange(Sim, Self, Planned) + 40.0f, OpponentReach(Sim, Self) + 50.0f))
		{
			// The guard also has to cover what this opponent throws: against a head kicker it keeps the hands up, and only
			// against one who goes to the body does it drop to the guard its body kicks start quickest from.
			const float HeadShare = (SeenHeadAttacks + 1.0f) / (SeenAttacks + 2.0f);
			EOpenStanceGuard Want = Planned.bHead ? EOpenStanceGuard::High : StyleTuning.Guard == EOpenStanceGuard::High ? EOpenStanceGuard::Mixed : StyleTuning.Guard;
			if (HeadShare > 0.6f)
			{
				Want = EOpenStanceGuard::High;
			}
			else if (HeadShare > 0.4f && Want == EOpenStanceGuard::Low)
			{
				Want = EOpenStanceGuard::Mixed;
			}
			GuardCooldown = 3.0f;
			if (Me.State.Guard != Want)
			{
				Out.DPad = GuardPad(Want);
				return Out;
			}
		}
		ActionElapsed += DeltaSeconds;
		const float Want = WantRange(Sim, Self, Planned) + RangeError;
		const float Gap = Distance - Want;
		// In range, or nearly and the opponent is stepping into it.
		const bool bClosing = Seen && FVector2D::DotProduct(Seen->Velocity, (Me.Motion.Position - Seen->Position).GetSafeNormal()) > 40.0f;
		const bool bInRange = FMath::Abs(Gap) <= 15.0f || (Gap > 0.0f && Gap <= 35.0f && bClosing);
		if (Me.Motion.DashRemaining > 0.0f)
		{
			Doing = TEXT("dashes in");
			return Out;   // the dash runs its course, then the technique
		}
		if (!bInRange && ActionElapsed < ApproachLimitSeconds)
		{
			Out.LeftStick = MoveStick(Sim, Self, Want);
			// An opponent who keeps backing away is caught with a dash: a fixed 100 cm, so only from about that far out.
			const float DashCm = Sim.Movement.DashDistanceCm;
			if (Tuning.bDash && Gap > 40.0f && Gap < DashCm + 25.0f && ActionElapsed > 0.2f && Random.FRand() < 0.12f
				&& (Tuning.StaminaReserve <= 0.0f || Me.State.Stamina - Sim.Movement.DashStaminaCost - Cost(Planned) >= Tuning.StaminaReserve))
			{
				Out.bB = true;
				Out.LeftStick = FVector2D(0.0f, 1.0f);
			}
			Doing = TEXT("closes in");
			return Out;
		}
		if (ActionElapsed >= ApproachLimitSeconds && FMath::Abs(Distance - Want) > 40.0f)
		{
			Planned = FPick();   // could not get there: choose again
			bPlannedCounter = false;
			Action = EAction::None;
			break;
		}
		FPick Throw = Planned;
		if (Tactic == EOpenStanceAITactic::Fake && Tuning.bFakes && Throw.Technique != T::Punch)
		{
			// Show this one with LB, then throw a real one into the reaction.
			FollowUp = Planned;
			if (Random.FRand() < 0.5f)
			{
				FPick Other;
				if (ChooseTechnique(Sim, Self, true, Other))
				{
					FollowUp = Other;
				}
			}
			Throw.bFake = true;
			bPlannedFollowUp = true;
			Tactic = EOpenStanceAITactic::Pressure;
		}
		QueueTechnique(Sim, Self, Throw);
		Out = Queue[QueueIndex++];
		return Out;
	}
	case EOpenStanceAITactic::Counter:
	{
		// Just outside the opponent's reach, waiting for them to commit; the cut-kick style meets an approach.
		bCounterArmed = true;
		Out.LeftStick = MoveStick(Sim, Self, FMath::Max(StyleTuning.PreferredGapCm - 10.0f, 135.0f));
		Doing = TEXT("waits to counter");
		break;
	}
	case EOpenStanceAITactic::Recover:
	{
		if (Me.State.Stamina >= FMath::Min(Me.State.MaxStamina, Tuning.StaminaReserve + 35.0f))
		{
			TacticLeft = 0.0f;
		}
		Out.LeftStick = MoveStick(Sim, Self, StyleTuning.PreferredGapCm + 40.0f);
		Doing = TEXT("gets its breath back");
		break;
	}
	default:
	{
		Out.LeftStick = MoveStick(Sim, Self, StyleTuning.PreferredGapCm);
		Doing = TEXT("keeps distance");
		// Advanced and Master switch stance now and then, so their lead leg is not one the opponent can learn; out of
		// reach, as the switch is an opening.
		if (Tuning.bGuardChanges && IsFree(Me) && Distance > OpponentReach(Sim, Self) + 50.0f && Random.FRand() < 0.002f)
		{
			Out.bA = true;
		}
		break;
	}
	}

	// The cut kick: an opponent seen stepping in, inside side-kick range, is met with the front-leg side kick.
	if (!Tuning.bMoves)
	{
		Out.LeftStick = FVector2D::ZeroVector;
		Out.bA = false;
	}
	if (Tuning.bAttacks && Seen && !Seen->bAttack && IsFree(Me) && Tactic != EOpenStanceAITactic::Recover)
	{
		const FVector2D ToMe = (Me.Motion.Position - Seen->Position).GetSafeNormal();
		const float Closing = static_cast<float>(FVector2D::DotProduct(Seen->Velocity, ToMe));
		FPick Cut;
		Cut.Technique = T::SideKick;
		const float CutRange = WantRange(Sim, Self, Cut);
		const float Chance = (StyleTuning.CutKickWeight > 1.0f ? 0.25f : 0.04f) * (Tuning.CounterChance + 0.2f);
		if (Closing > 60.0f && Distance < CutRange + 25.0f && Distance > CutRange - 25.0f && IsAllowed(Cut)
			&& (Tuning.StaminaReserve <= 0.0f || Me.State.Stamina - Cost(Cut) >= Tuning.StaminaReserve) && Random.FRand() < Chance)
		{
			QueueTechnique(Sim, Self, Cut);
			Doing = TEXT("cut kick into the approach");
			Out = Queue[QueueIndex++];
			return Out;
		}
	}
	return Out;
}
