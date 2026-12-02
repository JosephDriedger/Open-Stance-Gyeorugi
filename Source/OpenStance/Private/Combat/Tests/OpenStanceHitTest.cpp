#include "Combat/OpenStanceHit.h"
#include "Combat/OpenStanceMoveData.h"
#include "Combat/OpenStanceProtectorProfiles.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	using S = EOpenStanceCombatState;

	/** One attacker and one defender on the mat: a reproducible hit scenario with no actors. */
	struct FHitRig
	{
		FOpenStanceCombatMachine Machine;
		FOpenStanceFighterState State;
		FOpenStanceMatchStatus Match;
		FOpenStanceHitRegistry Registry;
		FOpenStanceFighterBody Attacker;
		FOpenStanceFighterBody Defender;
		TArray<FOpenStanceCombatEvent> Events;
		TArray<FOpenStanceContact> Contacts;
		bool bContactOutsideActive = false;

		static constexpr float Tick = 1.0f / 120.0f;

		FHitRig(float Gap = 100.0f)
		{
			Match.State = EOpenStanceMatchState::Running;
			Attacker.Root = FVector::ZeroVector;
			Attacker.Side = EOpenStanceSide::Chung;
			Defender.Root = FVector(Gap, 0.0, 0.0);
			Defender.Side = EOpenStanceSide::Hong;
		}

		static FOpenStanceAttackRequest Request(const TCHAR* Row, bool bFake = false)
		{
			FOpenStanceAttackRequest Result;
			Result.MoveName = Row;
			Result.Row = FOpenStanceMoveData::BuildSeedRows()[Row];
			Result.bFake = bFake;
			return Result;
		}

		static FOpenStanceAttackRequest PunchRequest(EOpenStanceTarget Target)
		{
			FOpenStanceAttackRequest Result = Request(TEXT("SideKick_Trunk"));
			Result.MoveName = TEXT("Punch");
			Result.Row.Technique = EOpenStanceTechnique::Punch;
			Result.Row.Target = Target;
			Result.Row.Limb = EOpenStanceStrikeLimb::Glove;
			Result.Row.Points = 1;
			Result.Row.ReachCm = 70.0f;
			Result.Row.Impact = 20.0f;
			return Result;
		}

		/** Throws the technique and traces its synthetic tip every frame until it has finished. */
		void Throw(const FOpenStanceAttackRequest& Request, float TipHeightOverride = -1.0f)
		{
			Machine.RequestAttack(Request, State, Match, true, Events);
			const float Total = Request.Row.GetTotalSeconds() + 0.1f;
			FVector Previous = Attacker.Root;
			for (float Time = 0.0f; Time < Total; Time += Tick)
			{
				Machine.Tick(Tick, State, Match, Events);

				const bool bActive = State.CombatState == S::AttackActive;
				const float Progress = bActive ? FMath::Clamp((Machine.GetStateElapsed()) / FMath::Max(Request.Row.ActiveSeconds, 0.001f), 0.0f, 1.0f) : 0.0f;
				FOpenStanceHitContext Context;
				Context.Attack = Machine.GetCurrentAttack();
				Context.bCanScore = Machine.CanScore(State, Match);
				Context.AttackSerial = Machine.GetAttackSerial();
				Context.ImpactScale = Machine.GetImpactScale(State);
				Context.Attacker = Attacker;
				Context.Defender = Defender;

				// Trace the tip at full reach through the whole sequence, so startup and recovery frames are tested too.
				FVector Tip = FOpenStanceHitRegistry::SyntheticTip(Attacker, FVector(1.0, 0.0, 0.0), Request.Row, bActive ? Progress : 1.0f, Registry.Tuning);
				if (TipHeightOverride >= 0.0f)
				{
					Tip.Z = TipHeightOverride;
				}
				Context.Trace.Start = Previous;
				Context.Trace.End = Tip;
				Context.Trace.Limb = Request.Row.Limb;
				Previous = Tip;

				const int32 Before = Contacts.Num();
				Registry.Trace(Context, Contacts);
				bContactOutsideActive |= Contacts.Num() > Before && !bActive;
			}
		}

		int32 Count(EOpenStanceContactType Type) const
		{
			return Contacts.FilterByPredicate([Type](const FOpenStanceContact& C) { return C.Type == Type; }).Num();
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceHitPointsTest, "OpenStance.Hit.Points", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceHitPointsTest::RunTest(const FString& Parameters)
{
	struct FCase
	{
		const TCHAR* Name;
		FOpenStanceAttackRequest Request;
		float Gap;
		int32 Points;
		EOpenStanceBodyZone Zone;
	};
	const FCase Cases[] = {
		{ TEXT("punch to the trunk"), FHitRig::PunchRequest(EOpenStanceTarget::Trunk), 70.0f, 1, EOpenStanceBodyZone::Trunk },
		{ TEXT("body kick"), FHitRig::Request(TEXT("SideKick_Trunk")), 100.0f, 2, EOpenStanceBodyZone::Trunk },
		{ TEXT("head kick"), FHitRig::Request(TEXT("SideKick_Head")), 100.0f, 3, EOpenStanceBodyZone::Head },
		{ TEXT("spinning body kick"), FHitRig::Request(TEXT("SpinSide_Trunk")), 110.0f, 4, EOpenStanceBodyZone::Trunk },
		{ TEXT("spinning head kick"), FHitRig::Request(TEXT("SpinSide_Head")), 110.0f, 6, EOpenStanceBodyZone::Head },
	};

	for (const FCase& Case : Cases)
	{
		FHitRig Rig(Case.Gap);
		Rig.Throw(Case.Request);
		if (TestEqual(*FString::Printf(TEXT("%s: one score event"), Case.Name), Rig.Count(EOpenStanceContactType::Score), 1))
		{
			const FOpenStanceContact& Contact = Rig.Contacts[0];
			TestEqual(*FString::Printf(TEXT("%s: points"), Case.Name), Contact.Points, Case.Points);
			TestEqual(*FString::Printf(TEXT("%s: zone"), Case.Name), Contact.Zone, Case.Zone);
			TestEqual(*FString::Printf(TEXT("%s: technique"), Case.Name), Contact.Technique, Case.Request.Row.Technique);
			TestEqual(*FString::Printf(TEXT("%s: attacker"), Case.Name), Contact.Attacker, EOpenStanceSide::Chung);
			TestEqual(*FString::Printf(TEXT("%s: target"), Case.Name), Contact.Defender, EOpenStanceSide::Hong);
			TestEqual(*FString::Printf(TEXT("%s: spin classification"), Case.Name), Contact.bSpinning, Case.Request.Row.bSpinning);
		}
		TestFalse(*FString::Printf(TEXT("%s: nothing registered outside the active phase"), Case.Name), Rig.bContactOutsideActive);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceHitDedupTest, "OpenStance.Hit.Dedup", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceHitDedupTest::RunTest(const FString& Parameters)
{
	// The trace overlaps the defender on every active frame; the technique still scores once.
	FHitRig Rig;
	FOpenStanceAttackRequest Kick = FHitRig::Request(TEXT("SideKick_Trunk"));
	Kick.Row.AnimationSeconds = 0.0f; // this test is about scoring, not the animation cooldown that would delay the second kick
	Rig.Throw(Kick);
	TestEqual(TEXT("one score for the whole technique"), Rig.Contacts.Num(), 1);

	// The next technique is a new attack and can score again.
	Rig.Throw(Kick);
	TestEqual(TEXT("a second kick scores again"), Rig.Contacts.Num(), 2);

	// Directly: the same attack's traces after the first contact are ignored and say why.
	FHitRig Direct;
	Direct.Machine.RequestAttack(Kick, Direct.State, Direct.Match, true, Direct.Events);
	Direct.Machine.Tick(0.3f, Direct.State, Direct.Match, Direct.Events);
	TestEqual(TEXT("active"), Direct.State.CombatState, S::AttackActive);
	FOpenStanceHitContext Context;
	Context.Attack = Direct.Machine.GetCurrentAttack();
	Context.bCanScore = true;
	Context.AttackSerial = Direct.Machine.GetAttackSerial();
	Context.Attacker = Direct.Attacker;
	Context.Defender = Direct.Defender;
	Context.Trace.Start = FVector(90.0, 0.0, 120.0);
	Context.Trace.End = FVector(100.0, 0.0, 120.0);
	TestTrue(TEXT("first trace registers"), Direct.Registry.Trace(Context, Direct.Contacts));
	TestFalse(TEXT("second trace of the same attack does not"), Direct.Registry.Trace(Context, Direct.Contacts));
	TestTrue(TEXT("and the overlay is told why"), Direct.Registry.GetLastTrace().Ignored.Contains(TEXT("already")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceHitHeadKickRisesTest, "OpenStance.Hit.HeadKickRisesPastTrunk", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceHitHeadKickRisesTest::RunTest(const FString& Parameters)
{
	// A head kick's foot rises past the protector's edge as its active phase begins: that touch waits, and the head contact
	// a frame later is what registers. A head kick that only ever reaches the body scores the body once the phase ends.
	const auto Throw = [](const TCHAR* Row, FHitRig& Rig)
	{
		Rig.Machine.RequestAttack(FHitRig::Request(Row), Rig.State, Rig.Match, true, Rig.Events);
		Rig.Machine.Tick(Rig.Machine.GetCurrentAttack()->Row.StartupSeconds + 0.01f, Rig.State, Rig.Match, Rig.Events);
	};
	const auto Context = [](FHitRig& Rig, bool bCanScore, float FromZ, float ToZ)
	{
		FOpenStanceHitContext C;
		C.Attack = Rig.Machine.GetCurrentAttack();
		C.bCanScore = bCanScore;
		C.AttackSerial = Rig.Machine.GetAttackSerial();
		C.Attacker = Rig.Attacker;
		C.Defender = Rig.Defender;
		C.Trace.Start = FVector(80.0, 0.0, FromZ);
		C.Trace.End = FVector(100.0, 0.0, ToZ);
		return C;
	};
	const float H = 175.0f;

	{
		FHitRig Rig;
		Throw(TEXT("Roundhouse_Head"), Rig);
		TestFalse(TEXT("the rising foot brushing the protector does not register yet"), Rig.Registry.Trace(Context(Rig, true, 0.66f * H, 0.74f * H), Rig.Contacts));
		TestTrue(TEXT("it is held"), Rig.Registry.HasPending());
		TestTrue(TEXT("the head a frame later registers"), Rig.Registry.Trace(Context(Rig, true, 0.88f * H, 0.92f * H), Rig.Contacts));
		TestEqual(TEXT("one contact"), Rig.Contacts.Num(), 1);
		TestEqual(TEXT("on the head"), Rig.Contacts.Num() ? Rig.Contacts[0].Zone : EOpenStanceBodyZone::None, EOpenStanceBodyZone::Head);
		TestEqual(TEXT("for the head's 3 points"), Rig.Contacts.Num() ? Rig.Contacts[0].Points : 0, 3);
		TestFalse(TEXT("nothing more after the phase"), Rig.Registry.Trace(Context(Rig, false, 0.6f * H, 0.6f * H), Rig.Contacts));
	}
	{
		FHitRig Rig;
		Throw(TEXT("Roundhouse_Head"), Rig);
		Rig.Registry.Trace(Context(Rig, true, 0.66f * H, 0.74f * H), Rig.Contacts);
		TestEqual(TEXT("held through the active phase"), Rig.Contacts.Num(), 0);
		TestTrue(TEXT("the recovery's first trace registers the body"), Rig.Registry.Trace(Context(Rig, false, 0.6f * H, 0.6f * H), Rig.Contacts));
		TestEqual(TEXT("on the trunk"), Rig.Contacts.Num() ? Rig.Contacts[0].Zone : EOpenStanceBodyZone::None, EOpenStanceBodyZone::Trunk);
		TestEqual(TEXT("for a body kick's 2 points"), Rig.Contacts.Num() ? Rig.Contacts[0].Points : 0, 2);
	}
	{
		FHitRig Rig;
		Throw(TEXT("Roundhouse_Trunk"), Rig);
		TestTrue(TEXT("a body kick registers on the body at once"), Rig.Registry.Trace(Context(Rig, true, 0.66f * H, 0.74f * H), Rig.Contacts));
		TestFalse(TEXT("and holds nothing"), Rig.Registry.HasPending());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceHitNoScoreTest, "OpenStance.Hit.NoScore", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceHitNoScoreTest::RunTest(const FString& Parameters)
{
	// A clean miss: the defender is well out of reach.
	{
		FHitRig Rig(300.0f);
		Rig.Throw(FHitRig::Request(TEXT("SideKick_Trunk")));
		TestEqual(TEXT("a kick from 3 m registers nothing"), Rig.Contacts.Num(), 0);
	}
	// Close enough in range but the tip passes wide of the defender.
	{
		FHitRig Rig(100.0f);
		Rig.Defender.Root.Y = 80.0;
		Rig.Throw(FHitRig::Request(TEXT("SideKick_Trunk")));
		TestEqual(TEXT("a kick that goes past registers nothing"), Rig.Contacts.Num(), 0);
	}
	// A fake plays startup and recovery and never scores, even with the defender standing in its path.
	{
		FHitRig Rig;
		Rig.Throw(FHitRig::Request(TEXT("SideKick_Trunk"), true));
		TestEqual(TEXT("a fake registers nothing"), Rig.Contacts.Num(), 0);
	}
	// Startup and recovery frames are ignored; so is a stopped match.
	{
		FHitRig Rig;
		const FOpenStanceAttackRequest Kick = FHitRig::Request(TEXT("SideKick_Trunk"));
		Rig.Machine.RequestAttack(Kick, Rig.State, Rig.Match, true, Rig.Events);
		FOpenStanceHitContext Context;
		Context.Attack = Rig.Machine.GetCurrentAttack();
		Context.bCanScore = Rig.Machine.CanScore(Rig.State, Rig.Match);
		Context.AttackSerial = Rig.Machine.GetAttackSerial();
		Context.Attacker = Rig.Attacker;
		Context.Defender = Rig.Defender;
		Context.Trace.Start = FVector(90.0, 0.0, 120.0);
		Context.Trace.End = FVector(100.0, 0.0, 120.0);
		TestFalse(TEXT("startup does not register"), Rig.Registry.Trace(Context, Rig.Contacts));
		Rig.Machine.Tick(0.3f, Rig.State, Rig.Match, Rig.Events);
		Rig.Match.State = EOpenStanceMatchState::Stopped;
		Context.bCanScore = Rig.Machine.CanScore(Rig.State, Rig.Match);
		TestFalse(TEXT("a stopped match does not register"), Rig.Registry.Trace(Context, Rig.Contacts));
		TestEqual(TEXT("nothing was recorded"), Rig.Contacts.Num(), 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceHitIllegalTest, "OpenStance.Hit.Illegal", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceHitIllegalTest::RunTest(const FString& Parameters)
{
	// A punch to the head is illegal, not a score.
	{
		FHitRig Rig(70.0f);
		Rig.Throw(FHitRig::PunchRequest(EOpenStanceTarget::Head), 160.0f);
		TestEqual(TEXT("no score"), Rig.Count(EOpenStanceContactType::Score), 0);
		if (TestEqual(TEXT("an invalid-contact event for the referee"), Rig.Count(EOpenStanceContactType::PunchToHead), 1))
		{
			TestEqual(TEXT("worth nothing"), Rig.Contacts[0].Points, 0);
			TestEqual(TEXT("on the head"), Rig.Contacts[0].Zone, EOpenStanceBodyZone::Head);
		}
	}
	// A kick that lands below the belt line is a foul.
	{
		FHitRig Rig(100.0f);
		Rig.Throw(FHitRig::Request(TEXT("Roundhouse_Trunk")), 70.0f);
		TestEqual(TEXT("no score"), Rig.Count(EOpenStanceContactType::Score), 0);
		if (TestEqual(TEXT("a below-belt event for the referee"), Rig.Count(EOpenStanceContactType::KickBelowBelt), 1))
		{
			TestEqual(TEXT("below the belt"), Rig.Contacts[0].Zone, EOpenStanceBodyZone::BelowBelt);
		}
	}
	// A punch below the belt just misses the protector.
	{
		FHitRig Rig(70.0f);
		Rig.Throw(FHitRig::PunchRequest(EOpenStanceTarget::Trunk), 70.0f);
		TestEqual(TEXT("a low punch registers nothing"), Rig.Contacts.Num(), 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceHitImpactTest, "OpenStance.Hit.Impact", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceHitImpactTest::RunTest(const FString& Parameters)
{
	// The trunk protector needs impact at or above the threshold; the head does not.
	{
		FHitRig Rig;
		FOpenStanceAttackRequest Soft = FHitRig::Request(TEXT("SideKick_Trunk"));
		Soft.Row.Impact = 29.0f;
		Rig.Throw(Soft);
		TestEqual(TEXT("below the threshold there is contact but no score"), Rig.Count(EOpenStanceContactType::WeakImpact), 1);
		TestEqual(TEXT("and no points"), Rig.Count(EOpenStanceContactType::Score), 0);
	}
	{
		FHitRig Rig;
		FOpenStanceAttackRequest Edge = FHitRig::Request(TEXT("SideKick_Trunk"));
		Edge.Row.Impact = 30.0f;
		Rig.Throw(Edge);
		TestEqual(TEXT("at the threshold it scores"), Rig.Count(EOpenStanceContactType::Score), 1);
	}
	{
		FHitRig Rig;
		FOpenStanceAttackRequest Soft = FHitRig::Request(TEXT("SideKick_Head"));
		Soft.Row.Impact = 5.0f;
		Rig.Throw(Soft);
		TestEqual(TEXT("a head kick needs only valid contact"), Rig.Count(EOpenStanceContactType::Score), 1);
	}
	// Low stamina weakens the kick enough to drop under the threshold.
	{
		FHitRig Rig;
		Rig.State.Stamina = 30.0f;
		FOpenStanceAttackRequest Kick = FHitRig::Request(TEXT("SideKick_Trunk"));
		Kick.Row.Impact = 35.0f;
		Kick.Row.StaminaCost = 10.0f; // leaves 20: low stamina, impact 28
		Rig.Throw(Kick);
		TestEqual(TEXT("35 impact at low stamina is 28 and does not register"), Rig.Count(EOpenStanceContactType::WeakImpact), 1);
	}
	// A kick aimed at the trunk that lands on the head scores the head value.
	{
		FHitRig Rig;
		Rig.Throw(FHitRig::Request(TEXT("SideKick_Trunk")), 160.0f);
		if (TestEqual(TEXT("scored"), Rig.Count(EOpenStanceContactType::Score), 1))
		{
			TestEqual(TEXT("the zone touched sets the value"), Rig.Contacts[0].Points, 3);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceHitAlignmentTest, "OpenStance.Hit.Alignment", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceHitAlignmentTest::RunTest(const FString& Parameters)
{
	const FOpenStanceHitTuning Tuning;
	FOpenStanceFighterBody Body;
	Body.Root = FVector::ZeroVector;

	// Trunk radius 19.25 + foot 9 + alignment 8 = 36.25: a tip inside that is nudged in, outside it is not.
	FOpenStanceLimbTrace Near;
	Near.Start = Near.End = FVector(35.0, 0.0, 120.0);
	FVector Point;
	TestEqual(TEXT("a tip 35 cm from the centre is nudged into the trunk"), FOpenStanceHitRegistry::FindContact(Near, Body, Tuning, Point), EOpenStanceBodyZone::Trunk);

	FOpenStanceLimbTrace Far;
	Far.Start = Far.End = FVector(40.0, 0.0, 120.0);
	TestEqual(TEXT("a tip 40 cm out is not pulled in"), FOpenStanceHitRegistry::FindContact(Far, Body, Tuning, Point), EOpenStanceBodyZone::None);

	// The correction never makes an out-of-range attack reach: the move's reach gates the contact first.
	FHitRig Rig(148.0f); // reach 105 + trunk 19.25 + alignment 8 = 132 < 148
	FOpenStanceAttackRequest Kick = FHitRig::Request(TEXT("SideKick_Trunk"));
	Rig.Machine.RequestAttack(Kick, Rig.State, Rig.Match, true, Rig.Events);
	Rig.Machine.Tick(0.3f, Rig.State, Rig.Match, Rig.Events);
	FOpenStanceHitContext Context;
	Context.Attack = Rig.Machine.GetCurrentAttack();
	Context.bCanScore = true;
	Context.AttackSerial = Rig.Machine.GetAttackSerial();
	Context.Attacker = Rig.Attacker;
	Context.Defender = Rig.Defender;
	Context.Trace.Start = FVector(140.0, 0.0, 120.0); // a trace that sits on the defender regardless
	Context.Trace.End = FVector(148.0, 0.0, 120.0);
	TestFalse(TEXT("an attack from beyond its reach does not connect, even with a trace on the defender"), Rig.Registry.Trace(Context, Rig.Contacts));
	TestTrue(TEXT("and it is flagged out of range"), Rig.Registry.GetLastTrace().bOutOfRange);

	// A taller attacker reaches further with the same move.
	FHitRig Tall(140.0f);
	Tall.Attacker.HeightCm = 192.0f;
	Tall.Throw(FHitRig::Request(TEXT("SideKick_Trunk")));
	TestEqual(TEXT("a 192 cm fighter's scaled reach covers 140 cm"), Tall.Contacts.Num(), 1);
	FHitRig Short(140.0f);
	Short.Throw(FHitRig::Request(TEXT("SideKick_Trunk")));
	TestEqual(TEXT("the 175 cm fighter's does not"), Short.Contacts.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceHitProtectorTest, "OpenStance.Hit.Protector", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceHitProtectorTest::RunTest(const FString& Parameters)
{
	const FOpenStanceHitTuning Tuning;
	const FOpenStanceProtectorProfile* Tall = OpenStanceProtectorProfiles::Find(TEXT("Tall_Male"));
	if (!TestNotNull(TEXT("the Tall_Male build has a measured protector"), Tall))
	{
		return false;
	}

	// A 193 cm fighter facing +X, its torso frame upright at 130 cm: Lateral (its right) +Y, Forward +X.
	FOpenStanceFighterBody Body;
	Body.HeightCm = 193.0f;
	Body.Protector = Tall;
	Body.TorsoOrigin = FVector(0.0, 0.0, 130.0);
	Body.TorsoUp = FVector::UpVector;
	Body.TorsoLateral = FVector(0.0, 1.0, 0.0);
	Body.TorsoForward = FVector(1.0, 0.0, 0.0);
	const float Shell = Tall->RadiusAt(1.4f, PI * 0.5f);
	TestTrue(TEXT("the shell is there at the front of the chest"), Shell > 10.0f);

	const auto Zone = [&](const FVector& Point, EOpenStanceStrikeLimb Limb)
	{
		FOpenStanceLimbTrace Trace;
		Trace.Start = Trace.End = Point;
		Trace.Limb = Limb;
		FVector Hit;
		bool bBlocked = false;
		return FOpenStanceHitRegistry::FindContact(Trace, Body, Tuning, Hit, bBlocked);
	};
	const EOpenStanceStrikeLimb Foot = EOpenStanceStrikeLimb::FootGuard;

	TestEqual(TEXT("a foot guard against the front of the protector scores on the trunk"), Zone(FVector(Shell + 5.0f, 0.0, 131.4), Foot), EOpenStanceBodyZone::Trunk);
	TestEqual(TEXT("a foot guard 40 cm in front touches nothing"), Zone(FVector(40.0, 0.0, 131.4), Foot), EOpenStanceBodyZone::None);
	// The side panel, 20 degrees round from straight out at the fighter's right towards the front.
	const float SideAngle = FMath::DegreesToRadians(20.0f);
	const float Side = Tall->RadiusAt(1.4f, SideAngle);
	TestTrue(TEXT("the shell is there at the side"), Side > 10.0f);
	const FVector SidePoint = FVector(FMath::Sin(SideAngle), FMath::Cos(SideAngle), 0.0) * (Side + 6.0f) + FVector(0.0, 0.0, 131.4);
	TestEqual(TEXT("a foot guard against the side panel scores"), Zone(SidePoint, Foot), EOpenStanceBodyZone::Trunk);
	// The shell itself, with no alignment tolerance: the lacing over the spine is an opening between the back panels
	// (about 8 cm across on the rebuilt shell, Tools/Blender/build_protector.py), and so is the gap above the top edge.
	TestFalse(TEXT("a fingertip on the spine, in the lacing gap, touches no shell"), FOpenStanceHitRegistry::TouchesProtector(Body, FVector(-22.0, 0.0, 131.4), 2.0f));
	TestTrue(TEXT("a glove on a back panel does"), FOpenStanceHitRegistry::TouchesProtector(Body, FVector(-21.0, 12.0, 131.4), 7.0f));
	// The top edge at the front of the chest, measured off the shell: the highest point it is there.
	float Top = 60.0f;
	while (Top > 0.0f && Tall->RadiusAt(Top, PI * 0.5f) <= 0.0f)
	{
		Top -= 0.5f;
	}
	TestTrue(TEXT("the shell's top edge is up at the collarbones"), Top > 12.0f);
	const float TopFront = Tall->RadiusAt(Top - 1.0f, PI * 0.5f);
	TestFalse(TEXT("a foot guard at the throat, well above the top edge, touches no shell"), FOpenStanceHitRegistry::TouchesProtector(Body, FVector(TopFront, 0.0, 130.0 + Top + 20.0), 9.0f));
	TestTrue(TEXT("one resting on the top edge does"), FOpenStanceHitRegistry::TouchesProtector(Body, FVector(TopFront, 0.0, 130.0 + Top + 6.0), 9.0f));
	TestEqual(TEXT("and the throat is the head's zone, not the trunk"), Zone(FVector(20.0, 0.0, 130.0 + 42.0), Foot) == EOpenStanceBodyZone::Trunk, false);
	TestEqual(TEXT("the head is still the head"), Zone(FVector(5.0, 0.0, 180.0), Foot), EOpenStanceBodyZone::Head);
	TestEqual(TEXT("below the belt is still below the belt"), Zone(FVector(5.0, 0.0, 60.0), Foot), EOpenStanceBodyZone::BelowBelt);

	// The alignment tolerance widens the shell like any zone: 4 cm short of touching is nudged in, 12 cm is not.
	FOpenStanceLimbTrace Near;
	Near.Start = Near.End = FVector(Shell + 9.0f + 4.0f, 0.0, 131.4);
	FVector Point;
	TestEqual(TEXT("a near miss at the front is nudged onto the protector"), FOpenStanceHitRegistry::FindContact(Near, Body, Tuning, Point), EOpenStanceBodyZone::Trunk);
	FOpenStanceLimbTrace Far;
	Far.Start = Far.End = FVector(Shell + 9.0f + 12.0f, 0.0, 131.4);
	TestEqual(TEXT("a wider miss is not"), FOpenStanceHitRegistry::FindContact(Far, Body, Tuning, Point), EOpenStanceBodyZone::None);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceHitProtectorPlaceTest, "OpenStance.Hit.ProtectorPlace", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceHitProtectorPlaceTest::RunTest(const FString& Parameters)
{
	const FOpenStanceProtectorProfile* Tall = OpenStanceProtectorProfiles::Find(TEXT("Tall_Male"));
	if (!TestNotNull(TEXT("profile"), Tall))
	{
		return false;
	}
	// A made-up guard: the torso 5 cm forward, 3 cm to the right and 120 cm up on a build of the profile's height,
	// turned so its right points a little forward.
	FOpenStanceProtectorProfile Fake = *Tall;
	FOpenStanceProtectorProfile::FGuardTorso& Guard = Fake.Guards[static_cast<int32>(EOpenStanceGuard::Mixed)];
	const float Origin[3] = { 5.0f, 3.0f, 120.0f }, Up[3] = { 0.0f, 0.0f, 1.0f }, Lateral[3] = { 0.6f, 0.8f, 0.0f }, Forward[3] = { 0.8f, -0.6f, 0.0f };
	FMemory::Memcpy(Guard.Origin, Origin, sizeof(Origin));
	FMemory::Memcpy(Guard.Up, Up, sizeof(Up));
	FMemory::Memcpy(Guard.Lateral, Lateral, sizeof(Lateral));
	FMemory::Memcpy(Guard.Forward, Forward, sizeof(Forward));
	Fake.HeightCm = 200.0f;

	FOpenStanceFighterBody Body;
	Body.Root = FVector(100.0, 50.0, 0.0);
	Body.Facing = FVector2D(0.0, 1.0);      // facing +Y: its right is -X
	Body.HeightCm = 100.0f;                // half the build: everything halves
	Body.Protector = &Fake;
	FOpenStanceHitRegistry::PlaceProtector(Body, EOpenStanceGuard::Mixed, true);
	TestEqual(TEXT("scaled to the fighter"), Body.ProtectorScale, 0.5f);
	TestTrue(TEXT("right lead: origin forward, right and up from the floor point"), Body.TorsoOrigin.Equals(FVector(100.0 - 1.5, 50.0 + 2.5, 60.0), 0.01));
	TestTrue(TEXT("right lead: lateral as measured"), Body.TorsoLateral.Equals(FVector(-0.8, 0.6, 0.0), 0.001));
	TestTrue(TEXT("right lead: forward as measured"), Body.TorsoForward.Equals(FVector(0.6, 0.8, 0.0), 0.001));

	FOpenStanceHitRegistry::PlaceProtector(Body, EOpenStanceGuard::Mixed, false);
	TestTrue(TEXT("left lead: mirrored to the other side"), Body.TorsoOrigin.Equals(FVector(100.0 + 1.5, 50.0 + 2.5, 60.0), 0.01));
	TestTrue(TEXT("left lead: lateral still points to the fighter's anatomical right"), Body.TorsoLateral.Equals(FVector(-0.8, -0.6, 0.0), 0.001));
	TestTrue(TEXT("left lead: forward mirrored"), Body.TorsoForward.Equals(FVector(-0.6, 0.8, 0.0), 0.001));

	FOpenStanceFighterBody Unmeasured;
	Unmeasured.Protector = &Fake;
	Fake.Guards[static_cast<int32>(EOpenStanceGuard::Low)] = FOpenStanceProtectorProfile::FGuardTorso{};
	FOpenStanceHitRegistry::PlaceProtector(Unmeasured, EOpenStanceGuard::Low, true);
	TestNull(TEXT("an unmeasured guard falls back to the trunk cylinder"), Unmeasured.Protector);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceHitProtectorPointsTest, "OpenStance.Hit.ProtectorPoints", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceHitProtectorPointsTest::RunTest(const FString& Parameters)
{
	// The sim's standard trunk techniques still land when the defender wears a measured protector, in every build,
	// guard and lead: they aim at the protector's middle and the shell is where the fighter's torso is.
	struct FCase
	{
		const TCHAR* Name;
		FOpenStanceAttackRequest Request;
		float Gap;
	};
	const FCase Cases[] = {
		{ TEXT("punch to the trunk"), FHitRig::PunchRequest(EOpenStanceTarget::Trunk), 70.0f },
		{ TEXT("body kick"), FHitRig::Request(TEXT("SideKick_Trunk")), 100.0f },
		{ TEXT("spinning body kick"), FHitRig::Request(TEXT("SpinSide_Trunk")), 110.0f },
	};
	const TCHAR* Builds[] = { TEXT("Compact_Female"), TEXT("Stocky_Male"), TEXT("LeanTall_Female"), TEXT("Tall_Male") };
	const EOpenStanceGuard Guards[] = { EOpenStanceGuard::High, EOpenStanceGuard::Cross, EOpenStanceGuard::Mixed, EOpenStanceGuard::Low };
	for (const TCHAR* Build : Builds)
	{
		const FOpenStanceProtectorProfile* Profile = OpenStanceProtectorProfiles::Find(Build);
		if (!TestNotNull(*FString::Printf(TEXT("%s has a protector"), Build), Profile))
		{
			continue;
		}
		for (const EOpenStanceGuard Guard : Guards)
		{
			for (const bool bRightLead : { true, false })
			{
				for (const FCase& Case : Cases)
				{
					FHitRig Rig(Case.Gap);
					Rig.Defender.Facing = FVector2D(-1.0, 0.0);
					Rig.Defender.Protector = Profile;
					FOpenStanceHitRegistry::PlaceProtector(Rig.Defender, Guard, bRightLead);
					TestNotNull(TEXT("the guard is measured"), Rig.Defender.Protector);
					Rig.Throw(Case.Request);
					const FString Name = FString::Printf(TEXT("%s, %s, guard %d, %s lead"), Case.Name, Build, static_cast<int32>(Guard), bRightLead ? TEXT("right") : TEXT("left"));
					if (TestEqual(*FString::Printf(TEXT("%s: one score"), *Name), Rig.Count(EOpenStanceContactType::Score), 1))
					{
						TestEqual(*FString::Printf(TEXT("%s: on the trunk"), *Name), Rig.Contacts[0].Zone, EOpenStanceBodyZone::Trunk);
					}
				}
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceHeadKickHeightTest, "OpenStance.Hit.HeadKickHeight", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceHeadKickHeightTest::RunTest(const FString& Parameters)
{
	FOpenStanceHitTuning Tuning;
	FOpenStanceFighterBody Short, Tall;
	Short.HeightCm = 160.0f;
	Tall.HeightCm = 195.0f;
	const float TallHead = Tall.HeightCm * 0.5f * (Tuning.HeadBottomFraction + 1.0f);

	// The defender's real head, never lower: at the attribute floor exactly its middle.
	TestEqual(TEXT("Flexibility 40 kicks at the head's middle"), FOpenStanceHitRegistry::HeadKickHeightCm(Short, Tall, 40, Tuning), TallHead, 0.01f);
	TestEqual(TEXT("Flexibility 108 kicks the whole overshoot above it"), FOpenStanceHitRegistry::HeadKickHeightCm(Short, Tall, 108, Tuning), TallHead + Tuning.HeadKickOvershootMaxCm, 0.01f);
	const float Baseline = FOpenStanceHitRegistry::HeadKickHeightCm(Short, Tall, 70, Tuning);
	TestTrue(TEXT("Flexibility 70 is between"), Baseline > TallHead && Baseline < TallHead + Tuning.HeadKickOvershootMaxCm);
	TestEqual(TEXT("below the floor still reaches the head"), FOpenStanceHitRegistry::HeadKickHeightCm(Short, Tall, 20, Tuning), TallHead, 0.01f);
	TestTrue(TEXT("a taller defender's head is kicked higher"), FOpenStanceHitRegistry::HeadKickHeightCm(Tall, Tall, 70, Tuning) > FOpenStanceHitRegistry::HeadKickHeightCm(Tall, Short, 70, Tuning));

	// Measured from the attacker's root: a raised attacker kicks less far up.
	FOpenStanceFighterBody Raised = Short;
	Raised.Root.Z = 10.0f;
	TestEqual(TEXT("relative to the attacker's root"), FOpenStanceHitRegistry::HeadKickHeightCm(Raised, Tall, 40, Tuning), TallHead - 10.0f, 0.01f);

	// The head kick's tip goes there; with no height given a kick falls back to the kicker's own height.
	const TMap<FName, FOpenStanceMoveRow> Rows = FOpenStanceMoveData::BuildSeedRows();
	const float Height = FOpenStanceHitRegistry::HeadKickHeightCm(Short, Tall, 70, Tuning);
	const FVector Head = FOpenStanceHitRegistry::SyntheticTip(Short, FVector(1.0, 0.0, 0.0), Rows[TEXT("Roundhouse_Head")], 1.0f, Tuning, EOpenStanceLegSide::Right, Height);
	TestEqual(TEXT("the head kick's tip peaks at the height given"), static_cast<float>(Head.Z), Height, 0.01f);
	const FVector Body = FOpenStanceHitRegistry::SyntheticTip(Short, FVector(1.0, 0.0, 0.0), Rows[TEXT("Roundhouse_Trunk")], 1.0f, Tuning);
	TestEqual(TEXT("a body kick with no height given uses the kicker's"), static_cast<float>(Body.Z), Short.HeightCm * 0.70f, 0.01f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceTrunkKickHeightTest, "OpenStance.Hit.TrunkKickHeight", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceTrunkKickHeightTest::RunTest(const FString& Parameters)
{
	FOpenStanceHitTuning Tuning;
	FOpenStanceFighterBody Short, Tall;
	Short.HeightCm = 160.0f;
	Tall.HeightCm = 195.0f;

	// A body kick goes to the defender's protector, whoever throws it: the kicker's height does not move it.
	const float OnTall = FOpenStanceHitRegistry::TrunkKickHeightCm(Short, Tall, Tuning);
	const float OnShort = FOpenStanceHitRegistry::TrunkKickHeightCm(Tall, Short, Tuning);
	TestEqual(TEXT("a short kicker reaches a tall defender's protector"), OnTall, Tall.HeightCm * Tuning.TrunkKickAimFraction, 0.01f);
	TestEqual(TEXT("a tall kicker comes down to a short defender's"), OnShort, Short.HeightCm * Tuning.TrunkKickAimFraction, 0.01f);
	TestEqual(TEXT("the same for any kicker"), FOpenStanceHitRegistry::TrunkKickHeightCm(Tall, Tall, Tuning), OnTall, 0.01f);
	for (const FOpenStanceFighterBody* Defender : { &Short, &Tall })
	{
		const float Height = FOpenStanceHitRegistry::TrunkKickHeightCm(Short, *Defender, Tuning);
		TestTrue(TEXT("on the protector: above the belt line"), Height > Defender->HeightCm * Tuning.BeltLineFraction);
		TestTrue(TEXT("and below the head, with the foot guard"), Height + Tuning.FootGuardRadiusCm < Defender->HeightCm * Tuning.HeadBottomFraction);
	}

	// Measured from the attacker's root, like the head kick.
	FOpenStanceFighterBody Raised = Short;
	Raised.Root.Z = 10.0f;
	TestEqual(TEXT("relative to the attacker's root"), FOpenStanceHitRegistry::TrunkKickHeightCm(Raised, Tall, Tuning), OnTall - 10.0f, 0.01f);

	// The body kick's tip goes there, and a tall kicker's body kick on a short defender scores on the trunk, not the head.
	const TMap<FName, FOpenStanceMoveRow> Rows = FOpenStanceMoveData::BuildSeedRows();
	const FVector Tip = FOpenStanceHitRegistry::SyntheticTip(Tall, FVector(1.0, 0.0, 0.0), Rows[TEXT("Roundhouse_Trunk")], 1.0f, Tuning, EOpenStanceLegSide::Right, OnShort);
	TestEqual(TEXT("the body kick's tip peaks at the height given"), static_cast<float>(Tip.Z), OnShort, 0.01f);
	TestTrue(TEXT("which is below the short defender's head"), Tip.Z < Short.HeightCm * Tuning.HeadBottomFraction);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStancePosedZonesTest, "OpenStance.Hit.PosedZones", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStancePosedZonesTest::RunTest(const FString& Parameters)
{
	FOpenStanceHitTuning Tuning;
	FOpenStanceFighterBody Body;
	Body.HeightCm = 175.0f;
	const float HeadMiddle = Body.HeightCm * 0.91f;

	// Unposed: the head is the cylinder over the root.
	TestEqual(TEXT("unposed head over the root"), FOpenStanceHitRegistry::ZoneTouched(Body, Tuning, FVector(0.0, 0.0, HeadMiddle), 0.0f, 0.0f), EOpenStanceBodyZone::Head);

	// Posed and leaning back 30 cm (a sway): the head is where the skeleton put it, not over the root.
	Body.bPosed = true;
	Body.HeadCentre = FVector(-30.0, 0.0, HeadMiddle - 5.0);
	TestEqual(TEXT("posed: the old head spot is empty"), FOpenStanceHitRegistry::ZoneTouched(Body, Tuning, FVector(0.0, 0.0, HeadMiddle), 0.0f, 0.0f), EOpenStanceBodyZone::None);
	TestEqual(TEXT("posed: the real head is hit"), FOpenStanceHitRegistry::ZoneTouched(Body, Tuning, Body.HeadCentre + FVector(8.0, 0.0, 0.0), 0.0f, 0.0f), EOpenStanceBodyZone::Head);
	TestEqual(TEXT("posed: the foot guard's radius counts"), FOpenStanceHitRegistry::ZoneTouched(Body, Tuning, Body.HeadCentre + FVector(18.0, 0.0, 0.0), Tuning.FootGuardRadiusCm, 0.0f), EOpenStanceBodyZone::Head);
	return true;
}

#endif
