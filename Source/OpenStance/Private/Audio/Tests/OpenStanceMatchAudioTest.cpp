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
