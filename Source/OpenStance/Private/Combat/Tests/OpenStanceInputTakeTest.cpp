#include "Combat/OpenStanceInputDrill.h"
#include "Combat/OpenStanceInputTake.h"
#include "Combat/OpenStanceMatchSim.h"
#include "Combat/OpenStanceMoveData.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const float TestWindows[] = { 0.20f, 0.25f, 0.40f };
	const EOpenStanceStance Stances[] = { EOpenStanceStance::RightLead, EOpenStanceStance::LeftLead };

	const TCHAR* StanceName(EOpenStanceStance Stance) { return Stance == EOpenStanceStance::LeftLead ? TEXT("Left Lead") : TEXT("Right Lead"); }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceMappedMovesTest, "OpenStance.SkillStick.MappedMoves", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceMappedMovesTest::RunTest(const FString& Parameters)
{
	// The v1.0 move list (GDD 9.1-9.2): 34 kicks, each also faked, and the generic fake; nothing from the unmapped 9.4.
	const TArray<FOpenStanceDrillMove> Moves = FOpenStanceDrillMove::MakeMapped();
	TestEqual(TEXT("69 mapped inputs"), Moves.Num(), 69);
	TestEqual(TEXT("34 real kicks"), Moves.FilterByPredicate([](const FOpenStanceDrillMove& M) { return !M.bFake; }).Num(), 34);
	TestFalse(TEXT("no punch: X is not the Skill Stick"), Moves.ContainsByPredicate([](const FOpenStanceDrillMove& M) { return M.Technique == EOpenStanceTechnique::Punch; }));

	// Every one of them, in both stances, at the shortest, default and longest windows (GDD 7.8), from either side where
	// the arc mirrors, reads back as exactly what was thrown: technique, target, leg, jump and fake.
	int32 Cases = 0;
	int32 Wrong = 0;
	for (const FOpenStanceDrillMove& Move : Moves)
	{
		const int32 Variants = Move.IsGenericFake() ? 1 : FOpenStanceInputTake::CountVariants(Move.Technique);
		for (const EOpenStanceStance Stance : Stances)
		{
			for (const float Window : TestWindows)
			{
				for (int32 Variant = 0; Variant < Variants; ++Variant)
				{
					++Cases;
					const FOpenStanceInputTake Take = FOpenStanceInputTake::Synthesize(Move, Stance, Window, Variant);
					if (Take.ReadAtRecording != Move.ToKey())
					{
						++Wrong;
						AddError(FString::Printf(TEXT("%s, %s, %.2f s window, arc %d: read %s"), *Move.Describe(), StanceName(Stance), Window, Variant,
							*FOpenStanceInputDrill::DescribeRead(Take.ReadAtRecording)));
					}
				}
			}
		}
	}
	AddInfo(FString::Printf(TEXT("%d synthetic takes, %d read wrongly"), Cases, Wrong));

	// Keys and descriptions: every move has its own, and a key reads back as the move.
	TSet<FString> Keys;
	for (const FOpenStanceDrillMove& Move : Moves)
	{
		FOpenStanceDrillMove Back;
		TestTrue(FString::Printf(TEXT("%s reads back"), *Move.ToKey()), FOpenStanceDrillMove::FromKey(Move.ToKey(), Back) && Back == Move);
		Keys.Add(Move.ToKey());
	}
	TestEqual(TEXT("every move has its own key"), Keys.Num(), Moves.Num());

	// A take saved as text loads back frame for frame and reads the same.
	{
		FOpenStanceDrillMove Tornado;
		Tornado.Technique = EOpenStanceTechnique::Tornado;
		Tornado.Target = EOpenStanceTarget::Head;
		Tornado.bJump = true;
		FOpenStanceInputTake Take = FOpenStanceInputTake::Synthesize(Tornado, EOpenStanceStance::LeftLead, 0.40f, 1);
		Take.StartClock = 1234.5678901234;
		Take.Practitioner = TEXT("Test Practitioner");
		FOpenStanceInputTake Loaded;
		FString Error;
		if (TestTrue(TEXT("the text loads"), FOpenStanceInputTake::FromText(Take.ToText(), Loaded, &Error)))
		{
			TestEqual(TEXT("the frames"), Loaded.Frames.Num(), Take.Frames.Num());
			bool bSame = Loaded.Frames.Num() == Take.Frames.Num();
			for (int32 Index = 0; bSame && Index < Take.Frames.Num(); ++Index)
			{
				const FOpenStanceInputTakeFrame& A = Take.Frames[Index];
				const FOpenStanceInputTakeFrame& B = Loaded.Frames[Index];
				bSame = A.DeltaSeconds == B.DeltaSeconds && A.Input.RightStick == B.Input.RightStick && A.Input.bRT == B.Input.bRT
					&& A.Input.bRB == B.Input.bRB && A.Input.bLB == B.Input.bLB && A.Input.bLT == B.Input.bLT && A.Input.bY == B.Input.bY && A.Stance == B.Stance;
			}
			TestTrue(TEXT("bit for bit"), bSame);
			TestEqual(TEXT("the clock"), Loaded.StartClock, Take.StartClock);
			TestTrue(TEXT("the move asked"), Loaded.Asked == Tornado);
			TestEqual(TEXT("the practitioner"), Loaded.Practitioner, Take.Practitioner);
			TestEqual(TEXT("and reads the same"), Loaded.ReadNow(), Take.ReadAtRecording);
		}
		else
		{
			AddError(Error);
		}
		TestFalse(TEXT("a damaged take is refused"), FOpenStanceInputTake::FromText(Take.ToText().Replace(TEXT("frames"), TEXT("framez")), Loaded));
	}

	// A jump tap that no gesture follows runs out (GDD 7.4).
	{
		FOpenStanceInputTake Take;
		for (int32 Frame = 0; Frame < 60; ++Frame)
		{
			FOpenStanceInputTakeFrame& F = Take.Frames.AddDefaulted_GetRef();
			F.Input.bY = Frame >= 5 && Frame < 9;
		}
		TestEqual(TEXT("a lone jump tap expires"), Take.ReadNow(), FString(TEXT("JumpExpired")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceMappedMovesInMatchTest, "OpenStance.SkillStick.MappedMovesInMatch", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceMappedMovesInMatchTest::RunTest(const FString& Parameters)
{
	// Through the whole match: controller frames into the sim, the recognizer, the combat machine. Every mapped kick starts
	// its own row of the move table with the leg asked for; a fake, of any kick and of the generic kind, never has an
	// active (scoring) phase (GDD 7.4, 9.3).
	UDataTable* Table = FOpenStanceMoveData::CreateSeedTable(GetTransientPackage());
	for (const FOpenStanceDrillMove& Move : FOpenStanceDrillMove::MakeMapped())
	{
		FOpenStanceMatchSim Sim;
		Sim.SetMoveTable(Table);
		Sim.RoundRules.CeremonySeconds = 0.0f;
		Sim.PenaltyRules.PassivitySeconds = 0.0f;
		Sim.bInfiniteStamina = true;
		Sim.StartMatch(400.0f);
		const FOpenStanceFighterControls Idle;
		for (int32 Step = 0; Step < 12; ++Step)
		{
			Sim.Step(1.0f / 60.0f, Idle, Idle);
		}

		const FOpenStanceInputTake Take = FOpenStanceInputTake::Synthesize(Move, Sim.Fighters[0].State.Stance, 0.25f);
		bool bStarted = false;
		bool bActive = false;
		FOpenStanceAttackRequest Started;
		auto Watch = [&]()
		{
			if (const FOpenStanceAttackRequest* Attack = Sim.Fighters[0].Machine.GetCurrentAttack(); Attack && !bStarted)
			{
				bStarted = true;
				Started = *Attack;
			}
			bActive |= Sim.Fighters[0].State.CombatState == EOpenStanceCombatState::AttackActive;
		};
		for (const FOpenStanceInputTakeFrame& Frame : Take.Frames)
		{
			FOpenStanceFighterControls Controls;
			Controls.RightStick = Frame.Input.RightStick;
			Controls.bRT = Frame.Input.bRT;
			Controls.bRB = Frame.Input.bRB;
			Controls.bLB = Frame.Input.bLB;
			Controls.bLT = Frame.Input.bLT;
			Controls.bY = Frame.Input.bY;
			Sim.Step(Frame.DeltaSeconds, Controls, Idle);
			Watch();
		}
		for (int32 Step = 0; Step < 90; ++Step)
		{
			Sim.Step(1.0f / 60.0f, Idle, Idle);
			Watch();
		}

		const FString What = Move.Describe();
		if (!TestTrue(FString::Printf(TEXT("%s: something is thrown"), *What), bStarted))
		{
			continue;
		}
		TestEqual(FString::Printf(TEXT("%s: a fake is never active"), *What), bActive, !Move.bFake);
		TestEqual(FString::Printf(TEXT("%s: thrown as a fake or not"), *What), Started.bFake, Move.bFake);
		if (!Move.IsGenericFake())
		{
			TestEqual(FString::Printf(TEXT("%s: technique"), *What), Started.Row.Technique, Move.Technique);
			TestEqual(FString::Printf(TEXT("%s: target"), *What), Started.Row.Target, Move.Target);
			TestEqual(FString::Printf(TEXT("%s: the jump row"), *What), Started.Row.bJump, Move.bJump);
			// A spinning kick turns through, so the back leg throws it whatever the stick asked (the sim's ThrownByBackLeg).
			const bool bSpins = Move.Technique == EOpenStanceTechnique::SpinSide || Move.Technique == EOpenStanceTechnique::SpinHook;
			TestEqual(FString::Printf(TEXT("%s: leg"), *What), Started.LegRole, bSpins ? EOpenStanceLegRole::Back : Move.LegRole);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceMoveTableTiersTest, "OpenStance.SkillStick.MoveTableTiers", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceMoveTableTiersTest::RunTest(const FString& Parameters)
{
	using T = EOpenStanceTechnique;
	UDataTable* Table = FOpenStanceMoveData::CreateSeedTable(GetTransientPackage());

	// Every mapped kick has its row. Jump kicks score as their grounded versions; spinning kicks score 4 and 6 (GDD 9.2).
	// Stamina at GDD 8.9's tiers: basic kick 8, jump kick 14; axe 12, jump axe 18; spinning 20, jump spin hook 26; tornado 30.
	for (const FOpenStanceDrillMove& Move : FOpenStanceDrillMove::MakeMapped())
	{
		if (Move.bFake || (Move.LegRole == EOpenStanceLegRole::Back && Move.Technique != T::SpinHook))
		{
			continue;   // the same rows
		}
		const FString What = Move.Describe();
		const FOpenStanceMoveRow* Row = FOpenStanceMoveData::Find(*Table, Move.Technique, Move.Target, Move.bJump);
		if (!TestNotNull(FString::Printf(TEXT("%s has a row"), *What), Row))
		{
			continue;
		}
		const bool bSpinning = Move.Technique == T::SpinSide || Move.Technique == T::SpinHook || Move.Technique == T::Tornado;
		TestEqual(FString::Printf(TEXT("%s: points"), *What), Row->Points, (bSpinning ? 4 : 2) + (Move.Target == EOpenStanceTarget::Head ? (bSpinning ? 2 : 1) : 0));
		TestEqual(FString::Printf(TEXT("%s: spinning"), *What), Row->bSpinning, bSpinning);
		if (Move.bJump && Move.Technique != T::Tornado)
		{
			const FOpenStanceMoveRow* Grounded = FOpenStanceMoveData::Find(*Table, Move.Technique, Move.Target, false);
			TestTrue(FString::Printf(TEXT("%s: the grounded kick's points"), *What), Grounded && Grounded->Points == Row->Points);
		}
		const float Cost = Move.Technique == T::Tornado ? 30.0f
			: Move.Technique == T::Axe ? (Move.bJump ? 18.0f : 12.0f)
			: bSpinning ? (Move.bJump ? 26.0f : 20.0f)
			: (Move.bJump ? 14.0f : 8.0f);
		TestEqual(FString::Printf(TEXT("%s: stamina"), *What), Row->StaminaCost, Cost);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceInputDrillTest, "OpenStance.SkillStick.InputDrill", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceInputDrillTest::RunTest(const FString& Parameters)
{
	// A practitioner works through three moves in both stances; once they throw the wrong kick and once nothing at all.
	FOpenStanceDrillMove Roundhouse;
	Roundhouse.Technique = EOpenStanceTechnique::Roundhouse;
	Roundhouse.Target = EOpenStanceTarget::Head;
	Roundhouse.LegRole = EOpenStanceLegRole::Back;
	Roundhouse.bJump = true;
	FOpenStanceDrillMove Generic;
	Generic.bFake = true;
	FOpenStanceDrillMove SpinHook;
	SpinHook.Technique = EOpenStanceTechnique::SpinHook;
	SpinHook.LegRole = EOpenStanceLegRole::Back;
	FOpenStanceDrillMove Hook;
	Hook.Technique = EOpenStanceTechnique::Hook;

	FOpenStanceInputDrill Drill;
	Drill.TimeoutSeconds = 1.0f;
	const TArray<FOpenStanceInputDrill::FPrompt> Prompts = FOpenStanceInputDrill::MakePrompts({ Roundhouse, Generic, SpinHook },
		{ EOpenStanceStance::RightLead, EOpenStanceStance::LeftLead });
	TestEqual(TEXT("three moves in two stances"), Prompts.Num(), 6);
	TestTrue(TEXT("a stance's moves together"), Prompts[2].Stance == EOpenStanceStance::RightLead && Prompts[3].Stance == EOpenStanceStance::LeftLead);
	Drill.Start(Prompts, TEXT("Test"), 0.25f, 15.0f);

	// The game: a live recognizer, the fighter's state, and the drill watching each step as the sim's input tap does.
	FOpenStanceSkillStickRecognizer Live;
	Live.Config = FOpenStanceSkillStickConfig::FromSettings(15.0f, 0.25f);
	Live.SetClock(321.0);
	FOpenStanceFighterState State;
	State.Stance = EOpenStanceStance::RightLead;
	auto Feed = [&](const FOpenStanceInputTakeFrame& Frame)
	{
		TArray<FOpenStanceInputEvent> Events;
		const double Before = Live.GetClock();
		Live.Update(Frame.DeltaSeconds, Frame.Input, State, Events);
		Drill.Step(Frame.DeltaSeconds, Frame.Input, State, Before, Events);
	};
	const FOpenStanceInputTakeFrame Rest;
	bool bSawStanceWait = false;
	for (int32 Guard = 0; Drill.IsRunning() && Guard < 20000; ++Guard)
	{
		const FOpenStanceInputDrill::FPrompt Prompt = *Drill.GetPrompt();
		if (Drill.IsWaitingForStance())
		{
			bSawStanceWait = true;
			State.Stance = Prompt.Stance;   // the practitioner switches sides
		}
		if (Drill.GetPhase() == FOpenStanceInputDrill::EPhase::Settling)
		{
			Feed(Rest);
			continue;
		}
		// Recording: the fourth prompt (Left Lead roundhouse) is thrown as a hook by mistake; the fifth gets nothing.
		const int32 Index = Drill.GetPromptIndex();
		if (Index != 4)
		{
			const FOpenStanceDrillMove Thrown = Index == 3 ? Hook : Prompt.Move;
			for (const FOpenStanceInputTakeFrame& Frame : FOpenStanceInputTake::Synthesize(Thrown, State.Stance, 0.25f).Frames)
			{
				Feed(Frame);
			}
		}
		while (Drill.IsRunning() && Drill.GetPromptIndex() == Index)
		{
			Feed(Rest);
		}
	}
	TestTrue(TEXT("the drill waited for the stance to change"), bSawStanceWait);
	TestEqual(TEXT("the drill finished"), static_cast<int32>(Drill.GetPhase()), static_cast<int32>(FOpenStanceInputDrill::EPhase::Done));
	TestEqual(TEXT("a result per prompt"), Drill.GetResults().Num(), 6);
	TestEqual(TEXT("four read as asked"), Drill.CountReadAsAsked(), 4);
	TestEqual(TEXT("every replay reads as it did live"), Drill.CountReplayMatched(), 6);
	if (Drill.GetResults().Num() == 6)
	{
		TestEqual(TEXT("the wrong kick is read as what was thrown"), Drill.GetResults()[3].Read, Hook.ToKey());
		TestEqual(TEXT("no input: nothing"), Drill.GetResults()[4].Read, FString(TEXT("Nothing")));
	}
	const TArray<FOpenStanceInputTake> Takes = Drill.TakeFinished();
	TestEqual(TEXT("a take per prompt"), Takes.Num(), 6);
	for (const FOpenStanceInputTake& Take : Takes)
	{
		FOpenStanceInputTake Loaded;
		TestTrue(FString::Printf(TEXT("%s saves and loads"), *Take.Asked.ToKey()), FOpenStanceInputTake::FromText(Take.ToText(), Loaded) && Loaded.ReadNow() == Take.ReadAtRecording);
		TestTrue(FString::Printf(TEXT("%s keeps the live clock"), *Take.Asked.ToKey()), Take.StartClock > 321.0);
	}
	TestTrue(TEXT("the summary lists the miss"), Drill.MakeSummary().Contains(TEXT("MISS")));
	TestEqual(TEXT("nothing left to collect"), Drill.TakeFinished().Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStancePractitionerTakesTest, "OpenStance.SkillStick.PractitionerTakes", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStancePractitionerTakesTest::RunTest(const FString& Parameters)
{
	// Every take recorded with os.InputDrill, replayed (issue #18): a move a practitioner threw and the recognizer read as
	// asked must still read as asked. Misses at recording time are evidence for tuning, not failures.
	TArray<FString> Files;
	IFileManager::Get().FindFilesRecursive(Files, *FOpenStanceInputTake::GetTakesDir(), TEXT("*.take"), true, false);
	if (Files.IsEmpty())
	{
		AddInfo(FString::Printf(TEXT("No practitioner takes yet in %s: record some with os.InputDrill."), *FOpenStanceInputTake::GetTakesDir()));
		return true;
	}
	Files.Sort();
	TMap<FString, FIntPoint> ByWindow;   // read as asked, of all, by window and stance
	int32 AskedNow = 0;
	int32 AskedThen = 0;
	for (const FString& File : Files)
	{
		FOpenStanceInputTake Take;
		FString Error;
		if (!FOpenStanceInputTake::Load(File, Take, &Error))
		{
			AddError(FString::Printf(TEXT("%s: %s"), *FPaths::GetCleanFilename(File), *Error));
			continue;
		}
		const FString Now = Take.ReadNow();
		const bool bNow = Now == Take.Asked.ToKey();
		AskedNow += bNow ? 1 : 0;
		AskedThen += Take.WasReadAsAsked() ? 1 : 0;
		const FString Group = FString::Printf(TEXT("%.2f s %s"), Take.WindowSeconds, Take.Frames.IsEmpty() ? TEXT("?") : StanceName(Take.Frames[0].Stance));
		FIntPoint& Count = ByWindow.FindOrAdd(Group);
		Count.X += bNow ? 1 : 0;
		++Count.Y;
		if (Take.WasReadAsAsked() && !bNow)
		{
			AddError(FString::Printf(TEXT("%s: %s was read as asked when recorded, now %s"), *FPaths::GetCleanFilename(File), *Take.Asked.Describe(),
				*FOpenStanceInputDrill::DescribeRead(Now)));
		}
		else if (!Take.WasReadAsAsked() && bNow)
		{
			AddInfo(FString::Printf(TEXT("%s: %s now reads as asked (it was missed when recorded)"), *FPaths::GetCleanFilename(File), *Take.Asked.Describe()));
		}
	}
	AddInfo(FString::Printf(TEXT("%d practitioner takes: %d read as asked now, %d when recorded"), Files.Num(), AskedNow, AskedThen));
	ByWindow.KeySort([](const FString& A, const FString& B) { return A < B; });
	for (const TPair<FString, FIntPoint>& Group : ByWindow)
	{
		AddInfo(FString::Printf(TEXT("  %s: %d of %d"), *Group.Key, Group.Value.X, Group.Value.Y));
	}
	return true;
}

#endif
