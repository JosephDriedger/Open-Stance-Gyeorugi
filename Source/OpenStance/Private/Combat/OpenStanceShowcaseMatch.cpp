#include "Combat/OpenStanceShowcaseMatch.h"

#include "Combat/OpenStanceCombatTypes.h"
#include "Combat/OpenStanceFootwork.h"

namespace
{
	using T = EOpenStanceTechnique;
	constexpr int32 StepFrames = 3;          // each stick direction of a gesture is held this many 60 Hz steps
	constexpr int32 SettleFrames = 36;       // both fighters free this long before the next item
	constexpr int32 ApproachLimit = 4 * 60;  // give up closing the distance after this
	constexpr float RangeToleranceCm = 12.0f;

	const TCHAR* TechniqueRow(T Technique)
	{
		switch (Technique)
		{
		case T::SideKick: return TEXT("SideKick");
		case T::Roundhouse: return TEXT("Roundhouse");
		case T::Hook: return TEXT("Hook");
		case T::Axe: return TEXT("Axe");
		case T::SpinSide: return TEXT("SpinSide");
		case T::SpinHook: return TEXT("SpinHook");
		case T::Tornado: return TEXT("Tornado");
		case T::Punch: return TEXT("Punch");
		default: return TEXT("None");
		}
	}

	bool IsFree(const FOpenStanceFighterSim& F)
	{
		return F.State.CombatState == EOpenStanceCombatState::IdleMovement && !F.Machine.GetCurrentAttack();
	}

	bool IsDown(const FOpenStanceFighterSim& F)
	{
		return F.State.CombatState == EOpenStanceCombatState::KnockedDown || F.State.CombatState == EOpenStanceCombatState::Recovering;
	}
}

FOpenStanceShowcaseMatch::FOpenStanceShowcaseMatch(EScript Script)
{
	switch (Script)
	{
	case EScript::Guards: BuildGuards(); break;
	case EScript::Blocks: BuildBlocks(); break;
	case EScript::Regression:
	case EScript::MirroredRegression: BuildRegression(Script == EScript::MirroredRegression); break;
	default: Build(); break;
	}
}

void FOpenStanceShowcaseMatch::UseShowcaseRules(FOpenStanceMatchSim& Sim)
{
	Sim.RoundRules.RoundCount = 1;
	Sim.RoundRules.RoundSeconds = 900.0f;
	Sim.RoundRules.GapToEnd = 0;
	Sim.bInfiniteStamina = true;
	// The footwork and guard items show no technique for longer than the passivity call (6 s): the referee would give
	// both fighters a gam-jeom for it, as in a real match, so the showcase turns the passivity timer off.
	Sim.PenaltyRules.PassivitySeconds = 0.0f;
}

TArray<FName> FOpenStanceShowcaseMatch::ExpectedRows()
{
	return {
		TEXT("SideKick_Trunk"), TEXT("SideKick_Head"), TEXT("Roundhouse_Trunk"), TEXT("Roundhouse_Head"), TEXT("SpinSide_Trunk"),
		TEXT("SpinSide_Head"), TEXT("Hook_Trunk"), TEXT("Hook_Head"), TEXT("Axe_Head"), TEXT("Punch_Trunk"), TEXT("SpinHook_Trunk"),
		TEXT("SpinHook_Head"), TEXT("Tornado_Trunk"), TEXT("Tornado_Head"), TEXT("SideKick_Trunk_Jump"), TEXT("SideKick_Head_Jump"),
		TEXT("Roundhouse_Trunk_Jump"), TEXT("Roundhouse_Head_Jump"), TEXT("Hook_Trunk_Jump"), TEXT("Hook_Head_Jump"),
		TEXT("Axe_Head_Jump"), TEXT("SpinHook_Trunk_Jump"), TEXT("SpinHook_Head_Jump") };
}

void FOpenStanceShowcaseMatch::BuildGuards()
{
	// Each guard in turn on both fighters (D-pad: Down Low, Left Cross, Right Mixed, Up High): taken, held in the bounce,
	// moved in, and kicked from, so the arms can be checked in each.
	const auto Add = [this](EKind Kind, int32 Fighter, const TCHAR* Caption) -> FItem&
	{
		FItem& Item = Items.AddDefaulted_GetRef();
		Item.Kind = Kind;
		Item.Fighter = Fighter;
		Item.Caption = Caption;
		return Item;
	};
	Add(EKind::Wait, 0, TEXT("Opening ceremony: charyeot, kyeongrye, joon-bi, shi-jak"));
	struct FGuardStep
	{
		EOpenStanceDPad Pad;
		const TCHAR* Name;
	};
	const FGuardStep Guards[] = { { EOpenStanceDPad::Down, TEXT("Low") }, { EOpenStanceDPad::Left, TEXT("Cross") },
		{ EOpenStanceDPad::Right, TEXT("Mixed") }, { EOpenStanceDPad::Up, TEXT("High") } };
	for (const FGuardStep& G : Guards)
	{
		for (int32 Fighter = 0; Fighter < 2; ++Fighter)
		{
			FItem& Take = Add(EKind::Guard, Fighter, *FString::Printf(TEXT("%s: %s guard"), Fighter == 0 ? TEXT("Chung") : TEXT("Hong"), G.Name));
			Take.Pad = G.Pad;
		}
		Add(EKind::Wait, 0, *FString::Printf(TEXT("Both in the %s guard, bouncing"), G.Name)).Seconds = 2.0f;
		FItem& Circle = Add(EKind::Walk, 0, *FString::Printf(TEXT("Chung circles in the %s guard"), G.Name));
		Circle.Stick = FVector2D(1.0f, 0.0f);
		Circle.Seconds = 1.2f;
		for (int32 Fighter = 0; Fighter < 2; ++Fighter)
		{
			FItem& Kick = Add(EKind::Technique, Fighter, *FString::Printf(TEXT("%s: body roundhouse from the %s guard"),
				Fighter == 0 ? TEXT("Chung") : TEXT("Hong"), G.Name));
			Kick.Technique = T::Roundhouse;
		}
	}
}

void FOpenStanceShowcaseMatch::BuildRegression(bool bMirroredOnly)
{
	// Both fighters together, so each side's gear and build is seen in the same moment: the guard changes the regression
	// pass watches (Low to Mixed, into High, holding it, out of it to Cross and back), then a lead-leg and a back-leg body
	// roundhouse from High each; then both switch stance and it all plays again, now from the mirrored clips.
	const auto Add = [this](EKind Kind, int32 Fighter, const FString& Caption) -> FItem&
	{
		FItem& Item = Items.AddDefaulted_GetRef();
		Item.Kind = Kind;
		Item.Fighter = Fighter;
		Item.Caption = Caption;
		return Item;
	};
	const auto Both = [&](EOpenStanceDPad Pad, const TCHAR* Change, float HoldSeconds)
	{
		for (int32 Fighter = 0; Fighter < 2; ++Fighter)
		{
			Add(EKind::Guard, Fighter, FString::Printf(TEXT("Regression: %s %s"), Fighter == 0 ? TEXT("Chung") : TEXT("Hong"), Change)).Pad = Pad;
		}
		Add(EKind::Wait, 0, FString::Printf(TEXT("Regression: both hold after %s"), Change)).Seconds = HoldSeconds;
	};
	Add(EKind::Wait, 0, TEXT("Opening ceremony: charyeot, kyeongrye, joon-bi, shi-jak"));
	if (bMirroredOnly)
	{
		Add(EKind::Switch, 0, TEXT("Regression: Chung takes the left lead"));
		Add(EKind::Switch, 1, TEXT("Regression: Hong takes the left lead"));
	}
	for (int32 Pass = bMirroredOnly ? 1 : 0; Pass < 2; ++Pass)
	{
		Both(EOpenStanceDPad::Down, TEXT("to Low"), 1.0f);
		Both(EOpenStanceDPad::Right, TEXT("Low to Mixed"), 1.2f);
		Both(EOpenStanceDPad::Down, TEXT("Mixed to Low"), 1.0f);
		Both(EOpenStanceDPad::Up, TEXT("Low to High"), 2.0f);
		FItem& Circle = Add(EKind::Walk, 0, TEXT("Regression: Chung circles in the High guard"));
		Circle.Stick = FVector2D(1.0f, 0.0f);
		Circle.Seconds = 1.2f;
		Both(EOpenStanceDPad::Left, TEXT("High to Cross"), 1.5f);
		Both(EOpenStanceDPad::Up, TEXT("Cross to High"), 1.0f);
		for (int32 Fighter = 0; Fighter < 2; ++Fighter)
		{
			for (int32 Leg = 0; Leg < 2; ++Leg)
			{
				FItem& Kick = Add(EKind::Technique, Fighter, FString::Printf(TEXT("Regression: %s %s body roundhouse from High"),
					Fighter == 0 ? TEXT("Chung") : TEXT("Hong"), Leg ? TEXT("back-leg") : TEXT("lead-leg")));
				Kick.Technique = T::Roundhouse;
				Kick.bBackLeg = Leg == 1;
			}
		}
		Both(EOpenStanceDPad::Down, TEXT("High to Low"), 1.0f);
		if (Pass == 0)
		{
			// Both back-leg roundhouses landed in the opposite stance. A switch here would
			// restore the opening stance and replay the original takes a second time.
			Add(EKind::Wait, 0, TEXT("Regression: hold the landing stance for the mirrored pass")).Seconds = 1.0f;
		}
	}
}

void FOpenStanceShowcaseMatch::BuildBlocks()
{
	// Chung kicks into each of Hong's guards (D-pad: Down Low, Left Cross, Right Mixed, Up High) with each leg, to the body
	// and the head, and punches; then Hong holds each defence with LT against what it is for, and the roles swap.
	const auto Add = [this](EKind Kind, int32 Fighter, const FString& Caption) -> FItem&
	{
		FItem& Item = Items.AddDefaulted_GetRef();
		Item.Kind = Kind;
		Item.Fighter = Fighter;
		Item.Caption = Caption;
		return Item;
	};
	const auto Kick = [&](int32 Fighter, const FString& Caption, T Technique, bool bHead, bool bBackLeg) -> FItem&
	{
		FItem& I = Add(EKind::Technique, Fighter, Caption);
		I.Technique = Technique;
		I.bHead = bHead;
		I.bBackLeg = bBackLeg;
		return I;
	};
	const TCHAR* Names[] = { TEXT("Chung"), TEXT("Hong") };
	Add(EKind::Wait, 0, TEXT("Opening ceremony: charyeot, kyeongrye, joon-bi, shi-jak"));
	struct FGuardStep
	{
		EOpenStanceDPad Pad;
		const TCHAR* Name;
	};
	const FGuardStep Guards[] = { { EOpenStanceDPad::Down, TEXT("Low") }, { EOpenStanceDPad::Left, TEXT("Cross") },
		{ EOpenStanceDPad::Right, TEXT("Mixed") }, { EOpenStanceDPad::Up, TEXT("High") } };
	for (int32 Attacker = 0; Attacker < 2; ++Attacker)
	{
		const int32 Defender = 1 - Attacker;
		for (const FGuardStep& G : Guards)
		{
			Add(EKind::Guard, Defender, FString::Printf(TEXT("%s: %s guard"), Names[Defender], G.Name)).Pad = G.Pad;
			for (int32 Target = 0; Target < 2; ++Target)
			{
				for (int32 Leg = 0; Leg < 2; ++Leg)
				{
					Kick(Attacker, FString::Printf(TEXT("Block test: %s %s roundhouse to the %s into the %s guard"), Names[Attacker],
						Leg ? TEXT("back-leg") : TEXT("lead-leg"), Target ? TEXT("head") : TEXT("body"), G.Name), T::Roundhouse, Target == 1, Leg == 1);
				}
			}
			Kick(Attacker, FString::Printf(TEXT("Block test: %s punch to the body into the %s guard"), Names[Attacker], G.Name), T::Punch, false, false);
		}
		// The defences held with LT (GDD 8.8), from the guard the match starts in.
		Add(EKind::Guard, Defender, FString::Printf(TEXT("%s: Mixed guard"), Names[Defender])).Pad = EOpenStanceDPad::Right;
		for (int32 Leg = 0; Leg < 2; ++Leg)
		{
			const TCHAR* LegName = Leg ? TEXT("back-leg") : TEXT("lead-leg");
			Kick(Attacker, FString::Printf(TEXT("Block test: %s %s roundhouse to the body, %s covers (LT)"), Names[Attacker], LegName, Names[Defender]),
				T::Roundhouse, false, Leg == 1).Defend = EDefend::ClosedGuard;
			Kick(Attacker, FString::Printf(TEXT("Block test: %s %s roundhouse to the head, %s high-blocks (LT + RS up)"), Names[Attacker], LegName, Names[Defender]),
				T::Roundhouse, true, Leg == 1).Defend = EDefend::HighBlock;
			Kick(Attacker, FString::Printf(TEXT("Block test: %s %s roundhouse to the body, %s checks it (LT + RS down)"), Names[Attacker], LegName, Names[Defender]),
				T::Roundhouse, false, Leg == 1).Defend = EDefend::LegCheck;
		}
		Kick(Attacker, FString::Printf(TEXT("Block test: %s side kick to the body, %s sways (LT + RS sideways)"), Names[Attacker], Names[Defender]),
			T::SideKick, false, false).Defend = EDefend::Sway;
		Kick(Attacker, FString::Printf(TEXT("Block test: %s punch to the body, %s covers (LT)"), Names[Attacker], Names[Defender]),
			T::Punch, false, false).Defend = EDefend::ClosedGuard;
		Kick(Attacker, FString::Printf(TEXT("Block test: %s punch to the body, %s sways (LT + RS sideways)"), Names[Attacker], Names[Defender]),
			T::Punch, false, false).Defend = EDefend::Sway;
	}
}

void FOpenStanceShowcaseMatch::Build()
{
	const auto Add = [this](EKind Kind, int32 Fighter, const TCHAR* Caption) -> FItem&
	{
		FItem& Item = Items.AddDefaulted_GetRef();
		Item.Kind = Kind;
		Item.Fighter = Fighter;
		Item.Caption = Caption;
		return Item;
	};
	const auto Walk = [&](int32 Fighter, const TCHAR* Caption, float X, float Y, float Seconds)
	{
		FItem& I = Add(EKind::Walk, Fighter, Caption);
		I.Stick = FVector2D(X, Y);
		I.Seconds = Seconds;
	};
	const auto Dash = [&](int32 Fighter, const TCHAR* Caption, float X, float Y)
	{
		FItem& I = Add(EKind::Dash, Fighter, Caption);
		I.Stick = FVector2D(X, Y);
	};
	const auto Guard = [&](int32 Fighter, const TCHAR* Caption, EOpenStanceDPad Pad)
	{
		FItem& I = Add(EKind::Guard, Fighter, Caption);
		I.Pad = Pad;
	};
	const auto Kick = [&](int32 Fighter, const TCHAR* Caption, T Technique, bool bHead, bool bBackLeg = false, bool bJump = false) -> FItem&
	{
		FItem& I = Add(EKind::Technique, Fighter, Caption);
		I.Technique = Technique;
		I.bHead = bHead;
		I.bBackLeg = bBackLeg || Technique == T::SpinHook;
		I.bJump = bJump || Technique == T::Tornado;
		return I;
	};
	constexpr int32 C = 0;
	constexpr int32 H = 1;

	Add(EKind::Wait, C, TEXT("Opening ceremony: charyeot, kyeongrye, joon-bi, shi-jak"));
	// Footwork
	Walk(C, TEXT("Chung advances"), 0.0f, 1.0f, 0.8f);
	Walk(H, TEXT("Hong advances"), 0.0f, 1.0f, 0.8f);
	Walk(H, TEXT("Hong retreats a step"), 0.0f, -1.0f, 0.4f);
	Walk(C, TEXT("Chung circles right"), 1.0f, 0.0f, 1.2f);
	Walk(H, TEXT("Hong circles left"), -1.0f, 0.0f, 1.2f);
	Dash(C, TEXT("Chung dashes in (B)"), 0.0f, 0.0f);
	Dash(H, TEXT("Hong dashes in"), 0.0f, 0.0f);
	Dash(H, TEXT("Hong dashes back"), 0.0f, -1.0f);
	Dash(C, TEXT("Chung dashes to the side"), 1.0f, 0.0f);
	Add(EKind::Switch, H, TEXT("Hong switches stance (A)"));
	Add(EKind::Switch, H, TEXT("and back"));
	// Guards: every captured change, one fighter each way
	Guard(C, TEXT("Chung: High to Cross guard"), EOpenStanceDPad::Left);
	Guard(C, TEXT("Chung: Cross to Low"), EOpenStanceDPad::Down);
	Guard(C, TEXT("Chung: Low to Mixed"), EOpenStanceDPad::Right);
	Guard(H, TEXT("Hong: High to Low"), EOpenStanceDPad::Down);
	Guard(H, TEXT("Hong: Low to Cross"), EOpenStanceDPad::Left);
	Guard(H, TEXT("Hong: Cross to High"), EOpenStanceDPad::Up);
	Guard(C, TEXT("Chung: Mixed to Low"), EOpenStanceDPad::Down);
	Guard(C, TEXT("Chung: Low to High"), EOpenStanceDPad::Up);

	// Every technique: Chung and Hong take turns
	Kick(C, TEXT("Chung: back-leg roundhouse to the trunk (RT + RS toward the back leg)"), T::Roundhouse, false, true);
	Kick(H, TEXT("Hong: lead-leg roundhouse to the head (RB + RS toward the lead leg)"), T::Roundhouse, true);
	Kick(C, TEXT("Chung: side kick to the trunk (RS up)"), T::SideKick, false);
	Kick(H, TEXT("Hong: side kick to the head (RB + RS up)"), T::SideKick, true);
	Kick(C, TEXT("Chung: hook kick to the trunk (RS away from the leg)"), T::Hook, false);
	Kick(H, TEXT("Hong: back-leg hook kick to the head"), T::Hook, true, true);
	Kick(C, TEXT("Chung: axe kick (quarter circle up, then down)"), T::Axe, true);
	Kick(H, TEXT("Hong: punch to the trunk (X)"), T::Punch, false);
	Kick(C, TEXT("Chung: spin side kick to the trunk (RS down, up)"), T::SpinSide, false);
	Kick(H, TEXT("Hong: spin side kick to the head"), T::SpinSide, true);
	Kick(C, TEXT("Chung: spin hook kick to the trunk (RT + half circle down)"), T::SpinHook, false);
	Kick(H, TEXT("Hong: spin hook kick to the head"), T::SpinHook, true);
	Kick(C, TEXT("Chung: tornado kick to the trunk (Y, full circle)"), T::Tornado, false);
	Kick(H, TEXT("Hong: tornado kick to the head"), T::Tornado, true);
	Kick(C, TEXT("Chung: jump side kick to the trunk (Y, RS up)"), T::SideKick, false, false, true);
	Kick(H, TEXT("Hong: jump side kick to the head"), T::SideKick, true, false, true);
	Kick(C, TEXT("Chung: jump roundhouse to the trunk"), T::Roundhouse, false, false, true);
	Kick(H, TEXT("Hong: jump roundhouse to the head"), T::Roundhouse, true, false, true);
	Kick(C, TEXT("Chung: jump hook kick to the trunk"), T::Hook, false, false, true);
	Kick(H, TEXT("Hong: jump hook kick to the head"), T::Hook, true, false, true);
	Kick(C, TEXT("Chung: jump axe kick"), T::Axe, true, false, true);
	Kick(H, TEXT("Hong: jump spin hook kick to the trunk"), T::SpinHook, false, true, true);
	Kick(C, TEXT("Chung: jump spin hook kick to the head"), T::SpinHook, true, true, true);
	Kick(H, TEXT("Hong: back-leg roundhouse to the trunk"), T::Roundhouse, false, true);
	Kick(C, TEXT("Chung: lead-leg roundhouse to the head"), T::Roundhouse, true);

	// Defence (LT held with RS)
	Kick(C, TEXT("Chung's head kick, Hong high-blocks (LT + RS up)"), T::Roundhouse, true).Defend = EDefend::HighBlock;
	Kick(H, TEXT("Hong's body kick, Chung checks it with his leg (LT + RS down)"), T::Roundhouse, false, true).Defend = EDefend::LegCheck;
	Kick(C, TEXT("Chung's side kick, Hong sways out of it (LT + RS sideways)"), T::SideKick, false).Defend = EDefend::Sway;
	Kick(H, TEXT("Hong's body kick, Chung covers with a closed guard (LT)"), T::Roundhouse, false).Defend = EDefend::ClosedGuard;

	// Knockdowns, each from a hit that lands. A High guard blocks a roundhouse to the head, so Hong drops his guard first.
	Guard(H, TEXT("Hong drops his guard low: his head is open"), EOpenStanceDPad::Down);
	Kick(C, TEXT("Chung's head kick knocks Hong down: the ragdoll falls, then he gets up"), T::Roundhouse, true).bKnockdown = true;
	Kick(H, TEXT("Hong's body kick knocks Chung down: no ragdoll, he folds onto a knee and gets up"), T::SideKick, false).bKnockdown = true;
	{
		FItem& Air = Kick(H, TEXT("Hong is punched in the middle of a jump kick: hit in the air, he falls as a ragdoll"), T::Roundhouse, false, false, true);
		Air.bCounterPunch = true;
	}
	Add(EKind::Wait, C, TEXT("Kal-yeo"));
	Items.Last().Seconds = 1.5f;
}

FName FOpenStanceShowcaseMatch::ExpectedRow(const FItem& Item)
{
	if (Item.Kind != EKind::Technique)
	{
		return NAME_None;
	}
	const bool bHead = Item.bHead || Item.Technique == T::Axe;
	return FName(FString::Printf(TEXT("%s_%s%s"), TechniqueRow(Item.Technique), bHead ? TEXT("Head") : TEXT("Trunk"),
		Item.bJump && Item.Technique != T::Tornado ? TEXT("_Jump") : TEXT("")));
}

float FOpenStanceShowcaseMatch::WantDistanceCm(const FItem& Item)
{
	// Never inside the clinch range (FOpenStanceClinchTuning::ContactRangeCm, 76 cm between centres), and from where the
	// captured technique reaches the protector: a lead-leg kick reaches about 90-100 cm, a back-leg or spinning kick steps
	// in 40-60 cm on the way (UOpenStanceCombatDebugSubsystem::UpdateTechniqueTravel), jumps and the tornado kick in place.
	// Thrown from 84-90 cm as before, the captured back-leg and spin kicks went through the opponent. Every distance stays
	// inside the move's reach for the headless match (FOpenStanceHitRegistry's range check).
	if (Item.bCounterPunch)
	{
		return 86.0f;
	}
	switch (Item.Technique)
	{
	case T::Punch: return 84.0f;
	case T::Axe: return 95.0f;
	case T::SpinSide:
	case T::SpinHook: return Item.bJump ? 105.0f : 125.0f;
	case T::Tornado: return 105.0f;
	default: return Item.bJump ? 105.0f : (Item.bBackLeg ? 125.0f : 100.0f);
	}
}

TArray<FOpenStanceFighterControls> FOpenStanceShowcaseMatch::GestureFrames(const FItem& Item, const FOpenStanceFighterState& State) const
{
	TArray<FOpenStanceFighterControls> Out;
	FOpenStanceFighterControls Base;
	Base.bRB = Item.bHead;
	Base.bRT = Item.bBackLeg;
	if (Item.Technique == T::Punch)
	{
		FOpenStanceFighterControls Punch;
		Punch.bX = true;
		Out.Add(Punch);
		Out.Add(FOpenStanceFighterControls());
		return Out;
	}
	if (Item.bJump)
	{
		FOpenStanceFighterControls Y;
		Y.bY = true;
		Out.Add(Y);
		Out.Add(Y);
		Out.Add(FOpenStanceFighterControls());
		Out.Add(FOpenStanceFighterControls());
	}
	// Toward is the side of the leg throwing the kick (FOpenStanceSkillStickRecognizer::ResolveStep)
	const EOpenStanceLegSide Leg = Item.bBackLeg ? State.GetBackLeg() : State.GetLeadLeg();
	const float Toward = Leg == EOpenStanceLegSide::Right ? 1.0f : -1.0f;
	const FVector2D U(0.0f, 1.0f), D(0.0f, -1.0f), To(Toward, 0.0f), Away(-Toward, 0.0f);
	TArray<FVector2D> Path;
	switch (Item.Technique)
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
		for (int32 i = 0; i < StepFrames; ++i)
		{
			Out.Add(C);
		}
	}
	Out.Add(Base);   // released, the buttons still held
	Out.Add(Base);
	return Out;
}

void FOpenStanceShowcaseMatch::Log(const FString& Line) const
{
	if (LogSink)
	{
		LogSink(Line);
	}
}

bool FOpenStanceShowcaseMatch::Step(FOpenStanceMatchSim& Sim, FOpenStanceFighterControls OutControls[2])
{
	OutControls[0] = FOpenStanceFighterControls();
	OutControls[1] = FOpenStanceFighterControls();

	// What the match did this step: techniques started, knockdowns
	for (int32 F = 0; F < 2; ++F)
	{
		const FOpenStanceFighterSim& Fighter = Sim.Fighters[F];
		if (const FOpenStanceAttackRequest* Attack = Fighter.Machine.GetCurrentAttack())
		{
			if (Fighter.Machine.GetAttackSerial() != LastSerial[F])
			{
				LastSerial[F] = Fighter.Machine.GetAttackSerial();
				Thrown.Add(Attack->MoveName);
				if (Items.IsValidIndex(Index) && F == Items[Index].Fighter && Attack->MoveName == ExpectedRow(Items[Index]))
				{
					bThrewExpected = true;
				}
				Log(FString::Printf(TEXT("Showcase thrown: %d %s"), F, *Attack->MoveName.ToString()));
			}
		}
		const int32 Stance = static_cast<int32>(Fighter.State.Stance);
		if (Stance != LastStance[F])
		{
			if (LastStance[F] >= 0)
			{
				Log(FString::Printf(TEXT("Showcase stance: %d %s (%s)"), F, Fighter.State.Stance == EOpenStanceStance::RightLead ? TEXT("right lead") : TEXT("left lead"),
					Items.IsValidIndex(Index) ? *Items[Index].Caption.Left(40) : TEXT("-")));
			}
			LastStance[F] = Stance;
		}
		const bool bDown = IsDown(Fighter);
		if (bDown && !bWasDown[F])
		{
			const FString Cause = Fighter.Machine.WasKnockedDownAirborne() ? TEXT("Air") : Sim.Fighters[1 - F].LastTarget;
			Knockdowns.Add(FString::Printf(TEXT("%d %s"), F, *Cause));
			Log(FString::Printf(TEXT("Showcase knockdown: %d %s"), F, *Cause));
		}
		bWasDown[F] = bDown;
	}

	if (!Items.IsValidIndex(Index))
	{
		return false;
	}
	const FItem& Item = Items[Index];
	const int32 A = Item.Fighter;
	const int32 Other = 1 - A;
	FOpenStanceFighterSim& Attacker = Sim.Fighters[A];
	FOpenStanceFighterSim& Defender = Sim.Fighters[Other];
	const bool bLive = Sim.Match.IsPlayLive();

	// The defender holds its defence from the approach to the end of the item
	const auto Defend = [&](bool bOn)
	{
		if (bOn && Item.Defend != EDefend::None && Phase >= 1)
		{
			FOpenStanceFighterControls& D = OutControls[Other];
			D.bLT = true;
			D.RightStick = Item.Defend == EDefend::HighBlock ? FVector2D(0.0f, 1.0f)
				: Item.Defend == EDefend::LegCheck ? FVector2D(0.0f, -1.0f)
				: Item.Defend == EDefend::ClosedGuard ? FVector2D::ZeroVector : FVector2D(1.0f, 0.0f);
		}
	};

	switch (Phase)
	{
	case 0:   // start: the caption, and wait for play and for both fighters to be free
		if (!bStarted)
		{
			bStarted = true;
			bThrewExpected = false;
			KnockdownsAtStart = Knockdowns.Num();
			Log(FString::Printf(TEXT("Showcase caption: %s%s"), *Item.Caption, Tries ? TEXT(" (again)") : TEXT("")));
		}
		if (Item.Kind == EKind::Wait && Index == 0)
		{
			// the opening ceremony: until play starts
			if (bLive)
			{
				++Index;
				bStarted = false;
				SettleSteps = 0;
			}
			return true;
		}
		if (!bLive || !IsFree(Attacker) || !IsFree(Defender))
		{
			return true;
		}
		Phase = Item.Kind == EKind::Technique ? 1 : 2;
		PhaseSteps = 0;
		break;
	case 1:   // into range: the attacker steps in or out
	{
		const float Distance = FVector2D::Distance(Attacker.Motion.Position, Defender.Motion.Position);
		// The distances are for a 175 cm kicker against a 175 cm opponent, as the move table's reach is: a taller kicker
		// reaches (and steps) further in proportion, and a taller opponent's protector stands out further from its centre.
		// Never inside the clinch's contact range.
		const float Reference = FOpenStanceMovementTuning().ReferenceHeightCm;
		const float Want = FMath::Max(WantDistanceCm(Item) * Attacker.Motion.HeightCm / Reference
			+ Sim.Hits.TrunkRadiusFraction * (Defender.Motion.HeightCm - Reference), Sim.ClinchRules.ContactRangeCm + 6.0f);
		if (FMath::Abs(Distance - Want) > RangeToleranceCm && PhaseSteps < ApproachLimit)
		{
			OutControls[A].LeftStick = FVector2D(0.0f, Distance > Want ? 1.0f : -1.0f);
			++PhaseSteps;
			Defend(true);
			return true;
		}
		Phase = 2;
		PhaseSteps = 0;
		break;
	}
	default:
		break;
	}

	if (Phase == 2)
	{
		// queue the item's input
		Queue[0].Reset();
		Queue[1].Reset();
		TArray<FOpenStanceFighterControls>& Q = Queue[A];
		switch (Item.Kind)
		{
		case EKind::Wait:
			Q.SetNum(FMath::RoundToInt(Item.Seconds * 60.0f));
			break;
		case EKind::Walk:
		{
			FOpenStanceFighterControls C;
			C.LeftStick = Item.Stick;
			Q.Init(C, FMath::RoundToInt(Item.Seconds * 60.0f));
			break;
		}
		case EKind::Dash:
		{
			FOpenStanceFighterControls C;
			C.bB = true;
			C.LeftStick = Item.Stick;
			Q.Add(C);
			break;
		}
		case EKind::Switch:
		{
			FOpenStanceFighterControls C;
			C.bA = true;
			Q.Add(C);
			break;
		}
		case EKind::Guard:
		{
			FOpenStanceFighterControls C;
			C.DPad = Item.Pad;
			Q.Add(C);
			break;
		}
		case EKind::Technique:
			Q = GestureFrames(Item, Attacker.State);
			if (Item.bKnockdown)
			{
				Defender.bNextHitKnocksDown = true;
			}
			if (Item.bCounterPunch)
			{
				// the defender punches as the jump kick leaves the ground: it lands while the attacker is in the air
				Queue[Other].SetNum(Q.Num() + 4);
				FOpenStanceFighterControls Punch;
				Punch.bX = true;
				Queue[Other].Add(Punch);
				Queue[Other].Add(FOpenStanceFighterControls());
			}
			break;
		}
		Phase = 3;
		PhaseSteps = 0;
	}
	if (Phase == 3)
	{
		// play the queued input; then wait until both fighters are free for a moment
		bool bPlaying = false;
		for (int32 F = 0; F < 2; ++F)
		{
			if (PhaseSteps < Queue[F].Num())
			{
				OutControls[F] = Queue[F][PhaseSteps];
				bPlaying = true;
			}
		}
		// the defence is held through the technique (its input and a moment after), then let go
		Defend(bPlaying || PhaseSteps < Queue[A].Num() + 40);
		++PhaseSteps;
		if (bPlaying)
		{
			return true;
		}
		const bool bFree = bLive && IsFree(Attacker) && IsFree(Defender);
		SettleSteps = bFree ? SettleSteps + 1 : 0;
		if (SettleSteps >= SettleFrames || PhaseSteps > 12 * 60)
		{
			Defender.bNextHitKnocksDown = false;
			// the technique did not come out, or the knockdown hit did not land: the item again (three tries in all)
			const bool bMissed = Item.Kind == EKind::Technique && (!bThrewExpected || (Item.bKnockdown || Item.bCounterPunch) && Knockdowns.Num() == KnockdownsAtStart);
			if (bMissed && ++Tries < 3)
			{
				Log(FString::Printf(TEXT("Showcase retry: %s"), bThrewExpected ? TEXT("no knockdown") : *FString::Printf(TEXT("%s not thrown"), *ExpectedRow(Item).ToString())));
				Phase = 0;
				bStarted = false;
				SettleSteps = 0;
				return true;
			}
			Tries = 0;
			++Index;
			Phase = 0;
			bStarted = false;
			SettleSteps = 0;
			if (!Items.IsValidIndex(Index))
			{
				TArray<FString> Missing;
				for (const FName& Row : ExpectedRows())
				{
					if (!Thrown.Contains(Row))
					{
						Missing.Add(Row.ToString());
					}
				}
				Log(FString::Printf(TEXT("Showcase coverage: %d of %d rows thrown; knockdowns: %s; never thrown: %s"),
					ExpectedRows().Num() - Missing.Num(), ExpectedRows().Num(), *FString::Join(Knockdowns, TEXT(", ")),
					Missing.Num() ? *FString::Join(Missing, TEXT(", ")) : TEXT("none")));
				return false;
			}
		}
	}
	return true;
}
