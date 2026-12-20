#include "Audio/OpenStanceAudioSettings.h"
#include "Audio/OpenStanceMatchAudio.h"
#include "Combat/OpenStanceMatchSim.h"
#include "Combat/OpenStanceMoveData.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** A match at 60 Hz with the sound watcher following it; every sound it asks for is kept, in order. */
	struct FAudioRig
	{
		FOpenStanceMatchSim Sim;
		FOpenStanceMatchAudioWatcher Watcher;
		FOpenStanceFighterControls Chung;
		FOpenStanceFighterControls Hong;
		TArray<FOpenStanceSfxRequest> Sounds;
		TArray<FOpenStanceVoiceRequest> Voices;
		TArray<FOpenStanceCrowdRequest> Crowd;
		TArray<FOpenStanceCoachRequest> Coaches;

		explicit FAudioRig(float Distance = 90.0f, float CeremonySeconds = 0.0f)
		{
			Sim.SetMoveTable(FOpenStanceMoveData::CreateSeedTable(GetTransientPackage()));
			Sim.RoundRules.CeremonySeconds = CeremonySeconds;
			Sim.RoundRules.BreakSeconds = 1.0f;
			Sim.PenaltyRules.PassivitySeconds = 0.0f;
			Sim.StartMatch(Distance);
			Watcher.Update(Sim, Sounds);   // takes the match in
		}

		void Run(float Seconds)
		{
			for (int32 Step = 0; Step < FMath::Max(1, FMath::RoundToInt(Seconds * 60.0f)); ++Step)
			{
				Sim.Step(1.0f / 60.0f, Chung, Hong);
				Look();
			}
		}

		/** One look at the match, keeping everything it asks for. */
		void Look()
		{
			FOpenStanceMatchSounds Frame;
			Watcher.Update(Sim, Frame);
			Sounds.Append(Frame.Effects);
			Voices.Append(Frame.Voices);
			Crowd.Append(Frame.Crowd);
			Coaches.Append(Frame.Coaches);
		}

		int32 Count(int32 Corner, EOpenStanceCoachCue Cue) const
		{
			return Coaches.FilterByPredicate([Corner, Cue](const FOpenStanceCoachRequest& C) { return C.Corner == Corner && C.Cue == Cue; }).Num();
		}

		/** The corner's shouts and sounds that are its coach's voice, not the corner's foley. */
		int32 CountVoice(int32 Corner) const
		{
			return Coaches.FilterByPredicate([Corner](const FOpenStanceCoachRequest& C)
				{ return C.Corner == Corner && !UOpenStanceAudioSettings::IsCoachFoley(C.Cue); }).Num();
		}

		int32 Count(int32 Fighter, EOpenStanceVoiceCue Cue) const
		{
			return Voices.FilterByPredicate([Fighter, Cue](const FOpenStanceVoiceRequest& V) { return V.Fighter == Fighter && V.Cue == Cue; }).Num();
		}

		int32 Count(EOpenStanceCrowdCue Cue) const
		{
			return Crowd.FilterByPredicate([Cue](const FOpenStanceCrowdRequest& C) { return C.Cue == Cue; }).Num();
		}

		int32 Count(EOpenStanceSfx Cue) const
		{
			return Sounds.FilterByPredicate([Cue](const FOpenStanceSfxRequest& S) { return S.Cue == Cue; }).Num();
		}

		const FOpenStanceSfxRequest* Find(EOpenStanceSfx Cue) const
		{
			return Sounds.FindByPredicate([Cue](const FOpenStanceSfxRequest& S) { return S.Cue == Cue; });
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceAudioContactSoundsTest, "OpenStance.Audio.ContactSounds", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceAudioContactSoundsTest::RunTest(const FString& Parameters)
{
	using W = FOpenStanceMatchAudioWatcher;
	FOpenStanceContact C;
	C.Type = EOpenStanceContactType::Score;
	C.Technique = EOpenStanceTechnique::Roundhouse;
	C.Zone = EOpenStanceBodyZone::Trunk;
	TestEqual(TEXT("a body kick hits the protector"), W::ContactSound(C), EOpenStanceSfx::KickBody);
	C.Zone = EOpenStanceBodyZone::Head;
	TestEqual(TEXT("a head kick hits the helmet"), W::ContactSound(C), EOpenStanceSfx::KickHead);
	C.bSpinning = true;
	TestEqual(TEXT("a spinning head kick is the biggest"), W::ContactSound(C), EOpenStanceSfx::SpinHead);
	C.Zone = EOpenStanceBodyZone::Trunk;
	TestEqual(TEXT("a spinning body kick is heavier"), W::ContactSound(C), EOpenStanceSfx::SpinBody);
	C.bSpinning = false;
	C.Technique = EOpenStanceTechnique::Punch;
	TestEqual(TEXT("a punch thuds"), W::ContactSound(C), EOpenStanceSfx::PunchBody);
	C.Type = EOpenStanceContactType::WeakImpact;
	TestEqual(TEXT("under the threshold it only taps"), W::ContactSound(C), EOpenStanceSfx::LightContact);
	C.Type = EOpenStanceContactType::Blocked;
	TestEqual(TEXT("a body kick blocked"), W::ContactSound(C), EOpenStanceSfx::BlockBody);
	C.Zone = EOpenStanceBodyZone::Head;
	TestEqual(TEXT("a head kick blocked high"), W::ContactSound(C), EOpenStanceSfx::BlockHigh);
	C.Type = EOpenStanceContactType::Evaded;
	TestEqual(TEXT("an evasion sways"), W::ContactSound(C), EOpenStanceSfx::Sway);
	C.Type = EOpenStanceContactType::KickBelowBelt;
	TestEqual(TEXT("a foul slaps"), W::ContactSound(C), EOpenStanceSfx::FoulContact);

	TestEqual(TEXT("1 point"), W::ScoreSound(1), EOpenStanceSfx::Score1);
	TestEqual(TEXT("3 points"), W::ScoreSound(3), EOpenStanceSfx::Score3);
	TestEqual(TEXT("6 points"), W::ScoreSound(6), EOpenStanceSfx::Score6);

	// Every effect has placeholder sounds to fall back on, named as the generator writes them.
	const FOpenStanceSfxCue Kick = UOpenStanceAudioSettings::MakePlaceholderCue(EOpenStanceSfx::KickBody);
	TestEqual(TEXT("five kick variants"), Kick.Variants.Num(), 5);
	TestEqual(TEXT("named as imported"), Kick.Variants[0].ToSoftObjectPath().ToString(), FString(TEXT("/Game/Audio/Placeholder/SW_KickBody_01.SW_KickBody_01")));
	const UOpenStanceAudioSettings* Settings = GetDefault<UOpenStanceAudioSettings>();
	for (int32 Index = 0; Index < static_cast<int32>(EOpenStanceSfx::Count); ++Index)
	{
		const FOpenStanceSfxCue* Cue = Settings->Cues.Find(static_cast<EOpenStanceSfx>(Index));
		TestTrue(FString::Printf(TEXT("%s has a sound"), *UOpenStanceAudioSettings::GetCueName(static_cast<EOpenStanceSfx>(Index))), Cue && !Cue->Variants.IsEmpty());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceAudioMatchEventsTest, "OpenStance.Audio.MatchEvents", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceAudioMatchEventsTest::RunTest(const FString& Parameters)
{
	// A body kick that lands: the swish as it goes out, the protector, then the 2-point confirmation.
	{
		FAudioRig Rig;
		Rig.Sim.ThrowMove(0, TEXT("Roundhouse_Trunk"), EOpenStanceLegSide::Right);
		Rig.Run(1.6f);
		TestEqual(TEXT("the kick scores 2"), Rig.Sim.Fighters[0].State.Score, 2);
		TestEqual(TEXT("one swish"), Rig.Count(EOpenStanceSfx::KickSwish), 1);
		TestEqual(TEXT("one protector hit"), Rig.Count(EOpenStanceSfx::KickBody), 1);
		TestEqual(TEXT("the 2-point confirmation"), Rig.Count(EOpenStanceSfx::Score2), 1);
		const int32 Swish = Rig.Sounds.IndexOfByPredicate([](const FOpenStanceSfxRequest& S) { return S.Cue == EOpenStanceSfx::KickSwish; });
		const int32 Hit = Rig.Sounds.IndexOfByPredicate([](const FOpenStanceSfxRequest& S) { return S.Cue == EOpenStanceSfx::KickBody; });
		TestTrue(TEXT("the swish comes before the hit"), Swish != INDEX_NONE && Swish < Hit);
	}

	// Out of range: the swish only, nothing lands.
	{
		FAudioRig Rig(400.0f);
		Rig.Sim.ThrowMove(0, TEXT("Roundhouse_Trunk"), EOpenStanceLegSide::Right);
		Rig.Run(1.6f);
		TestEqual(TEXT("a miss still swishes"), Rig.Count(EOpenStanceSfx::KickSwish), 1);
		TestEqual(TEXT("and hits nothing"), Rig.Count(EOpenStanceSfx::KickBody) + Rig.Count(EOpenStanceSfx::Score2), 0);
	}

	// A gam-jeom: its own sound, not the opponent's +1 confirmation.
	{
		FAudioRig Rig;
		Rig.Sim.AddGamJeom(1, TEXT("Holding or pushing"));
		Rig.Watcher.Update(Rig.Sim, Rig.Sounds);
		TestEqual(TEXT("the gam-jeom sounds"), Rig.Count(EOpenStanceSfx::GamJeom), 1);
		TestEqual(TEXT("without a score beep"), Rig.Count(EOpenStanceSfx::Score1), 0);
	}

	// Footwork: holding the stick forward walks, with a step sound every StepCm.
	{
		FAudioRig Rig(300.0f);
		Rig.Chung.LeftStick = FVector2D(0.0, 1.0);
		Rig.Run(1.5f);
		const double Walked = (Rig.Sim.Fighters[0].Motion.Position - FVector2D(-150.0, 0.0)).Size();
		TestTrue(FString::Printf(TEXT("steps sound while walking (%.0f cm, %d steps)"), Walked, Rig.Count(EOpenStanceSfx::Step)), Rig.Count(EOpenStanceSfx::Step) >= 1);
	}

	// A knockdown: the fall plays a moment later, as the body reaches the mat.
	{
		FAudioRig Rig;
		Rig.Sim.Fighters[1].State.CombatState = EOpenStanceCombatState::KnockedDown;
		Rig.Watcher.Update(Rig.Sim, Rig.Sounds);
		const FOpenStanceSfxRequest* Fall = Rig.Find(EOpenStanceSfx::KnockdownFall);
		TestTrue(TEXT("the knocked-down fighter falls"), Fall != nullptr);
		TestTrue(TEXT("after the hit"), Fall && Fall->DelaySeconds > 0.0f);
	}

	// The round's buzzers: the start after the ceremony, the end when the clock runs out.
	{
		FAudioRig Rig(200.0f, 1.0f);
		Rig.Run(1.5f);
		TestEqual(TEXT("play starts on the buzzer"), Rig.Count(EOpenStanceSfx::RoundStart), 1);
		Rig.Sim.SetClock(0.5f);
		Rig.Run(1.0f);
		TestEqual(TEXT("the round ends on the buzzer"), Rig.Count(EOpenStanceSfx::RoundEnd), 1);
		Rig.Run(2.0f);
		TestEqual(TEXT("and the next round starts on one"), Rig.Count(EOpenStanceSfx::RoundStart), 2);
	}

	// The last 10 seconds: one quiet pulse a second, and none earlier in the round (GDD 1.10, MAT-07).
	{
		FAudioRig Rig(200.0f, 1.0f);
		Rig.Run(1.5f);
		Rig.Sim.SetClock(12.0f);
		Rig.Run(1.5f);
		TestEqual(TEXT("no pulse above 10 seconds"), Rig.Count(EOpenStanceSfx::ClockPulse), 0);
		Rig.Run(10.0f);
		TestEqual(TEXT("one pulse for each of the last 10 seconds"), Rig.Count(EOpenStanceSfx::ClockPulse), 10);
	}

	// A restarted match is taken in silently.
	{
		FAudioRig Rig;
		Rig.Sim.ThrowMove(0, TEXT("Roundhouse_Trunk"), EOpenStanceLegSide::Right);
		Rig.Run(1.6f);
		Rig.Sounds.Reset();
		Rig.Sim.StartMatch(90.0f);
		Rig.Watcher.Update(Rig.Sim, Rig.Sounds);
		TestEqual(TEXT("no sound for the restart"), Rig.Sounds.Num(), 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceAudioPeopleTest, "OpenStance.Audio.FightersAndCrowd", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceAudioPeopleTest::RunTest(const FString& Parameters)
{
	using W = FOpenStanceMatchAudioWatcher;

	// A body kick that lands (GDD 1.10): the kicker breathes out and kihaps as it scores, the defender grunts, the crowd
	// cheers a beat later.
	{
		FAudioRig Rig;
		Rig.Sim.ThrowMove(0, TEXT("Roundhouse_Trunk"), EOpenStanceLegSide::Right);
		Rig.Run(1.6f);
		TestEqual(TEXT("the kick scores 2"), Rig.Sim.Fighters[0].State.Score, 2);
		TestEqual(TEXT("Chung breathes out under the kick"), Rig.Count(0, EOpenStanceVoiceCue::KickExhale), 1);
		TestEqual(TEXT("and kihaps as it scores"), Rig.Count(0, EOpenStanceVoiceCue::KihapShort), 1);
		const FOpenStanceContact* Hit = Rig.Sim.Contacts.FindByPredicate([](const FOpenStanceContact& C) { return C.Type == EOpenStanceContactType::Score; });
		TestTrue(TEXT("the kick is a scoring contact"), Hit != nullptr);
		if (Hit)
		{
			TestEqual(TEXT("Hong grunts"), Rig.Count(1, W::HitVoice(*Hit)), 1);
		}
		TestEqual(TEXT("Hong does not kihap"), Rig.Count(1, EOpenStanceVoiceCue::KihapShort) + Rig.Count(1, EOpenStanceVoiceCue::KihapLong), 0);
		TestEqual(TEXT("a small cheer for 2 points"), Rig.Count(EOpenStanceCrowdCue::CheerSmall), 1);
		const FOpenStanceCrowdRequest* Cheer = Rig.Crowd.FindByPredicate([](const FOpenStanceCrowdRequest& C) { return C.Cue == EOpenStanceCrowdCue::CheerSmall; });
		TestTrue(TEXT("a beat after the point"), Cheer && Cheer->DelaySeconds > 0.0f);
	}

	// A miss: the breath out only, no kihap, grunt or cheer.
	{
		FAudioRig Rig(400.0f);
		Rig.Sim.ThrowMove(0, TEXT("Roundhouse_Trunk"), EOpenStanceLegSide::Right);
		Rig.Run(1.6f);
		TestEqual(TEXT("the breath out"), Rig.Count(0, EOpenStanceVoiceCue::KickExhale), 1);
		TestEqual(TEXT("nothing else from the fighters"), Rig.Voices.Num(), 1);
		TestEqual(TEXT("nothing from the crowd"), Rig.Crowd.Num(), 0);
	}

	// A knockdown: the landing breath as the body reaches the mat, and the crowd gasps.
	{
		FAudioRig Rig;
		Rig.Sim.Fighters[1].State.CombatState = EOpenStanceCombatState::KnockedDown;
		Rig.Look();
		TestEqual(TEXT("Hong's landing breath"), Rig.Count(1, EOpenStanceVoiceCue::FallEffort), 1);
		const FOpenStanceVoiceRequest* Fall = Rig.Voices.FindByPredicate([](const FOpenStanceVoiceRequest& V) { return V.Cue == EOpenStanceVoiceCue::FallEffort; });
		TestTrue(TEXT("once the fall lands"), Fall && Fall->DelaySeconds >= Rig.Watcher.FallDelaySeconds);
		TestEqual(TEXT("the crowd gasps"), Rig.Count(EOpenStanceCrowdCue::Gasp), 1);
	}

	// A gam-jeom: the crowd groans at the penalty; the opponent's point brings no kihap and no cheer.
	{
		FAudioRig Rig;
		Rig.Sim.AddGamJeom(1, TEXT("Holding or pushing"));
		Rig.Look();
		TestEqual(TEXT("a groan"), Rig.Count(EOpenStanceCrowdCue::Groan), 1);
		TestEqual(TEXT("no cheer"), Rig.Count(EOpenStanceCrowdCue::CheerSmall), 0);
		TestEqual(TEXT("no kihap"), Rig.Voices.Num(), 0);
	}

	// The bow: applause as the first round starts after the ceremony.
	{
		FAudioRig Rig(200.0f, 1.0f);
		Rig.Run(1.5f);
		TestEqual(TEXT("applause for the bow"), Rig.Count(EOpenStanceCrowdCue::Applause), 1);
	}

	TestEqual(TEXT("2 points: a short kihap"), W::KihapFor(2), EOpenStanceVoiceCue::KihapShort);
	TestEqual(TEXT("3 points: held"), W::KihapFor(3), EOpenStanceVoiceCue::KihapLong);
	TestEqual(TEXT("1 point: a small cheer"), W::CheerFor(1), EOpenStanceCrowdCue::CheerSmall);
	TestEqual(TEXT("4 points: a medium cheer"), W::CheerFor(4), EOpenStanceCrowdCue::CheerMedium);
	TestEqual(TEXT("6 points: the big one"), W::CheerFor(6), EOpenStanceCrowdCue::CheerBig);
	FOpenStanceContact C;
	C.Zone = EOpenStanceBodyZone::Trunk;
	C.Reaction = EOpenStanceReactionSeverity::Normal;
	TestEqual(TEXT("a body kick pushes the air out"), W::HitVoice(C), EOpenStanceVoiceCue::HitLight);
	C.Zone = EOpenStanceBodyZone::Head;
	TestEqual(TEXT("a head kick is heavy"), W::HitVoice(C), EOpenStanceVoiceCue::HitHeavy);
	C.Zone = EOpenStanceBodyZone::Trunk;
	C.Reaction = EOpenStanceReactionSeverity::Heavy;
	TestEqual(TEXT("so is a heavy reaction"), W::HitVoice(C), EOpenStanceVoiceCue::HitHeavy);

	// Breathing hard below 25 stamina while a round is on (GDD 8.9), not in the break.
	{
		FAudioRig Rig;
		Rig.Sim.Fighters[0].State.Stamina = 10.0f;
		TestTrue(TEXT("a tired fighter breathes hard"), W::IsBreathingHard(Rig.Sim, 0));
		TestFalse(TEXT("a fresh one does not"), W::IsBreathingHard(Rig.Sim, 1));
		Rig.Sim.Match.State = EOpenStanceMatchState::RoundBreak;
		TestFalse(TEXT("nor in the break"), W::IsBreathingHard(Rig.Sim, 0));
	}

	// Crowds cheer, gasp and applaud, but never boo (GDD 1.10): there is no such sound to play.
	for (int32 Index = 0; Index < static_cast<int32>(EOpenStanceCrowdCue::Count); ++Index)
	{
		const FString Name = UOpenStanceAudioSettings::GetCrowdCueName(static_cast<EOpenStanceCrowdCue>(Index));
		TestFalse(FString::Printf(TEXT("%s is not a jeer"), *Name), Name.Contains(TEXT("Boo")) || Name.Contains(TEXT("Jeer")) || Name.Contains(TEXT("Whistle")));
	}
	return true;
}

#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceAudioCoachesTest, "OpenStance.Audio.Coaches", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceAudioCoachesTest::RunTest(const FString& Parameters)
{
	using W = FOpenStanceMatchAudioWatcher;
	using C = EOpenStanceCoachCue;

	// A body kick that scores (GDD 1.10): Chung's coach praises it after the kihap, Hong's asks for distance.
	{
		FAudioRig Rig;
		Rig.Sim.ThrowMove(0, TEXT("Roundhouse_Trunk"), EOpenStanceLegSide::Right);
		Rig.Run(1.6f);
		TestEqual(TEXT("the kick scores 2"), Rig.Sim.Fighters[0].State.Score, 2);
		TestEqual(TEXT("Chung's coach: \"Good!\""), Rig.Count(0, C::Good), 1);
		TestEqual(TEXT("Hong's coach: \"Distance!\""), Rig.Count(1, C::Distance), 1);
		TestEqual(TEXT("nobody celebrates 2 points"), Rig.Count(0, C::Celebrate), 0);
		const FOpenStanceCoachRequest* Good = Rig.Coaches.FindByPredicate([](const FOpenStanceCoachRequest& R) { return R.Cue == C::Good; });
		TestTrue(TEXT("after the fighter's kihap"), Good && Good->DelaySeconds >= Rig.Watcher.CoachDelaySeconds);
	}

	// The next score once the coach has caught their breath: "Again!"; one inside the gap: nothing more.
	{
		FAudioRig Rig;
		Rig.Run(0.1f);
		Rig.Sim.Fighters[0].State.Score += 1;
		Rig.Look();
		Rig.Sim.Time += 1.0;
		Rig.Sim.Fighters[0].State.Score += 1;
		Rig.Look();
		TestEqual(TEXT("one shout inside the gap"), Rig.CountVoice(0), 1);
		Rig.Sim.Time += Rig.Watcher.CoachGapSeconds + 0.5;
		Rig.Sim.Fighters[0].State.Score += 2;
		Rig.Look();
		TestEqual(TEXT("then \"Again!\""), Rig.Count(0, C::Again), 1);
		TestEqual(TEXT("taking turns with \"Good!\""), Rig.Count(0, C::Good), 1);
	}

	// A head kick's 3 points: "Yes!" from the scorer's corner, a breath out from the other, no words at anyone.
	{
		FAudioRig Rig;
		Rig.Run(0.1f);
		Rig.Sim.Fighters[1].State.Score += 3;
		Rig.Look();
		TestEqual(TEXT("Hong's coach celebrates"), Rig.Count(1, C::Celebrate), 1);
		TestEqual(TEXT("Chung's coach breathes out"), Rig.Count(0, C::Frustrated), 1);
		TestEqual(TEXT("and says nothing else"), Rig.CountVoice(0), 1);
	}

	// An exchange: Chung scores, and a second later Hong scores 3. Hong's coach cheers it though they just asked for
	// distance, and Chung's breathes out though they just praised; no coach talks over their own last shout.
	{
		FAudioRig Rig;
		Rig.Run(0.1f);
		Rig.Sim.Fighters[0].State.Score += 2;
		Rig.Look();
		const int32 FirstLook = Rig.Coaches.Num();
		Rig.Sim.Time += 1.0;
		Rig.Sim.Fighters[1].State.Score += 3;
		Rig.Look();
		TestEqual(TEXT("Hong's coach cheers the head kick"), Rig.Count(1, C::Celebrate), 1);
		TestEqual(TEXT("Chung's coach breathes out"), Rig.Count(0, C::Frustrated), 1);
		for (int32 Corner = 0; Corner < 2; ++Corner)
		{
			TArray<float> Starts;   // from the first look
			for (int32 I = 0; I < Rig.Coaches.Num(); ++I)
			{
				if (Rig.Coaches[I].Corner == Corner)
				{
					Starts.Add(Rig.Coaches[I].DelaySeconds + (I >= FirstLook ? 1.0f : 0.0f));
				}
			}
			Starts.Sort();
			for (int32 K = 1; K < Starts.Num(); ++K)
			{
				TestTrue(FString::Printf(TEXT("corner %d: one shout ends before the next"), Corner),
					Starts[K] - Starts[K - 1] >= Rig.Watcher.CoachShoutSeconds - 0.01f);
			}
		}
	}

	// A gam-jeom against Hong: his coach only breathes out; Chung's coach does not praise a penalty point.
	{
		FAudioRig Rig;
		Rig.Run(0.1f);
		Rig.Sim.AddGamJeom(1, TEXT("Holding or pushing"));
		Rig.Look();
		TestEqual(TEXT("Hong's coach breathes out"), Rig.Count(1, C::Frustrated), 1);
		TestEqual(TEXT("Chung's coach is quiet"), Rig.CountVoice(0), 0);
	}

	// The last 15 seconds: the corner ahead calls the clock, the one behind calls the fighter on; level, both go.
	{
		FAudioRig Rig;
		Rig.Run(0.1f);
		Rig.Sim.Fighters[0].State.Score = 3;
		Rig.Sim.Fighters[1].State.Score = 1;
		Rig.Look();
		const int32 Before = Rig.Coaches.Num();
		Rig.Sim.Time += 10.0;
		Rig.Sim.Match.ClockSeconds = Rig.Watcher.ClockCallSeconds + 0.5f;
		Rig.Look();
		Rig.Sim.Match.ClockSeconds = Rig.Watcher.ClockCallSeconds - 0.1f;
		Rig.Look();
		Rig.Sim.Match.ClockSeconds = Rig.Watcher.ClockCallSeconds - 1.0f;
		Rig.Look();
		TestEqual(TEXT("Chung ahead: \"Watch the clock!\""), Rig.Count(0, C::WatchClock), 1);
		TestEqual(TEXT("Hong behind: \"Go!\""), Rig.Count(1, C::Go), 1);
		TestEqual(TEXT("called once"), Rig.Coaches.Num() - Before, 2);
	}
	// The clock run down while play is stopped (a count): the call comes as play goes on.
	{
		FAudioRig Rig;
		Rig.Run(0.1f);
		Rig.Sim.Match.State = EOpenStanceMatchState::Stopped;
		Rig.Sim.Match.ClockSeconds = 1.0f;
		Rig.Look();
		TestEqual(TEXT("no call while stopped"), Rig.Count(0, C::Go), 0);
		Rig.Sim.Match.State = EOpenStanceMatchState::Running;
		Rig.Look();
		TestEqual(TEXT("both corners call it as play goes on"), Rig.Count(0, C::Go) + Rig.Count(1, C::Go), 2);
	}
	TestEqual(TEXT("ahead: watch the clock"), W::ClockCall(3, 1), C::WatchClock);
	TestEqual(TEXT("behind: go"), W::ClockCall(1, 3), C::Go);
	TestEqual(TEXT("level: go"), W::ClockCall(2, 2), C::Go);

	// Claps as the first round starts; the chair, water and towel in the break, with the murmur; back for the round.
	{
		FAudioRig Rig(200.0f, 1.0f);
		Rig.Run(1.5f);
		TestEqual(TEXT("Chung's corner claps him in"), Rig.Count(0, C::Clap), 1);
		TestEqual(TEXT("and Hong's"), Rig.Count(1, C::Clap), 1);
		Rig.Sim.Match.State = EOpenStanceMatchState::RoundBreak;
		Rig.Look();
		for (int32 Corner = 0; Corner < 2; ++Corner)
		{
			TestEqual(FString::Printf(TEXT("corner %d: the chair"), Corner), Rig.Count(Corner, C::Chair), 1);
			TestEqual(FString::Printf(TEXT("corner %d: bottle and towel"), Corner), Rig.Count(Corner, C::BottleTowel), 1);
		}
		TestTrue(TEXT("the coaches murmur through the break"), W::IsCoachTalking(Rig.Sim));
		Rig.Sim.Match.State = EOpenStanceMatchState::Running;
		Rig.Look();
		TestFalse(TEXT("and stop for the round"), W::IsCoachTalking(Rig.Sim));
		TestEqual(TEXT("the chair goes back"), Rig.Count(0, C::Chair), 2);
		TestEqual(TEXT("and the next round is clapped in"), Rig.Count(0, C::Clap), 2);
	}

	// The match won: "Yes!" from the winner's corner only.
	{
		FAudioRig Rig;
		Rig.Run(0.1f);
		Rig.Sim.MatchWinner = EOpenStanceSide::Hong;
		Rig.Sim.Match.State = EOpenStanceMatchState::Finished;
		Rig.Look();
		TestEqual(TEXT("Hong's corner celebrates"), Rig.Count(1, C::Celebrate), 1);
		TestEqual(TEXT("Chung's does not"), Rig.Count(0, C::Celebrate), 0);
	}

	// A match ended by a point: the win's "Yes!" waits for the coach's shout at the point to finish.
	{
		FAudioRig Rig;
		Rig.Run(0.1f);
		Rig.Sim.Fighters[1].State.Score += 2;
		Rig.Look();
		Rig.Sim.MatchWinner = EOpenStanceSide::Hong;
		Rig.Sim.Match.State = EOpenStanceMatchState::Finished;
		Rig.Look();
		const FOpenStanceCoachRequest* Good = Rig.Coaches.FindByPredicate([](const FOpenStanceCoachRequest& R) { return R.Corner == 1 && R.Cue == C::Good; });
		const FOpenStanceCoachRequest* Win = Rig.Coaches.FindByPredicate([](const FOpenStanceCoachRequest& R) { return R.Corner == 1 && R.Cue == C::Celebrate; });
		TestTrue(TEXT("the point is praised and the win cheered"), Good && Win);
		TestTrue(TEXT("one after the other"), Good && Win && Win->DelaySeconds >= Good->DelaySeconds + 1.0f);
	}

	// The foley is the corner's, on the effects slider; the rest is the coach's voice.
	TestTrue(TEXT("claps are foley"), UOpenStanceAudioSettings::IsCoachFoley(C::Clap));
	TestTrue(TEXT("the chair is foley"), UOpenStanceAudioSettings::IsCoachFoley(C::Chair));
	TestFalse(TEXT("\"Good!\" is the voice"), UOpenStanceAudioSettings::IsCoachFoley(C::Good));
	TestFalse(TEXT("the murmur is the voice"), UOpenStanceAudioSettings::IsCoachFoley(C::BreakMurmur));

	// Respectful only (GDD 1.10, 1.5): there is no cue aimed at the referee or the other fighter.
	for (int32 Index = 0; Index < static_cast<int32>(C::Count); ++Index)
	{
		const FString Name = UOpenStanceAudioSettings::GetCoachCueName(static_cast<C>(Index));
		TestFalse(FString::Printf(TEXT("%s is not a complaint"), *Name),
			Name.Contains(TEXT("Referee")) || Name.Contains(TEXT("Boo")) || Name.Contains(TEXT("Jeer")) || Name.Contains(TEXT("Taunt")));
	}
	return true;
}
