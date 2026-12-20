#include "Audio/OpenStanceAudioMix.h"
#include "Audio/OpenStanceAudioSettings.h"
#include "Audio/OpenStanceMusic.h"
#include "Menu/OpenStanceMenuContent.h"
#include "Menu/OpenStanceUserSettings.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Sound/SoundClass.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** Every variant of a cue is a sound the game ships with: its package exists. */
	void CheckSounds(FAutomationTestBase& Test, const FString& What, const FOpenStanceSfxCue* Cue)
	{
		Test.TestTrue(FString::Printf(TEXT("%s has a sound"), *What), Cue && !Cue->Variants.IsEmpty());
		if (!Cue)
		{
			return;
		}
		for (const TSoftObjectPtr<USoundBase>& Variant : Cue->Variants)
		{
			const FString Package = Variant.ToSoftObjectPath().GetLongPackageName();
			Test.TestTrue(FString::Printf(TEXT("%s: %s is imported"), *What, *Package), FPackageName::DoesPackageExist(Package));
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceAudioVoiceSetsTest, "OpenStance.Audio.VoiceSets", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceAudioVoiceSetsTest::RunTest(const FString& Parameters)
{
	const UOpenStanceAudioSettings* Settings = GetDefault<UOpenStanceAudioSettings>();
	const TArray<FOpenStanceVoiceSet>& Sets = Settings->VoiceSets;

	// At least two men's and two women's voices, so the two fighters in a match never sound alike (GDD 1.10, 18.1).
	int32 Men = 0;
	int32 Women = 0;
	for (const FOpenStanceVoiceSet& Set : Sets)
	{
		(Set.Sex == EOpenStanceSex::Female ? Women : Men) += 1;
		for (int32 Index = 0; Index < static_cast<int32>(EOpenStanceVoiceCue::Count); ++Index)
		{
			const EOpenStanceVoiceCue Cue = static_cast<EOpenStanceVoiceCue>(Index);
			CheckSounds(*this, FString::Printf(TEXT("%s %s"), *Set.Name, *UOpenStanceAudioSettings::GetVoiceCueName(Cue)), Set.Cues.Find(Cue));
		}
	}
	TestTrue(FString::Printf(TEXT("two men's voices or more (%d)"), Men), Men >= 2);
	TestTrue(FString::Printf(TEXT("two women's voices or more (%d)"), Women), Women >= 2);

	using S = UOpenStanceAudioSettings;
	const FString Names[] = { TEXT("Daeho Kim"), TEXT("Ana Silva"), TEXT("Chung"), TEXT("Hong"), TEXT("Mei Lin"), TEXT("Kofi Mensah") };
	for (const FString& Name : Names)
	{
		for (const EOpenStanceSex Sex : { EOpenStanceSex::Male, EOpenStanceSex::Female })
		{
			const int32 Mine = S::PickVoiceSet(Sets, Sex, Name);
			TestTrue(FString::Printf(TEXT("%s speaks in a voice of their sex"), *Name), Sets.IsValidIndex(Mine) && Sets[Mine].Sex == Sex);
			TestEqual(FString::Printf(TEXT("%s always sounds the same"), *Name), S::PickVoiceSet(Sets, Sex, Name), Mine);
			for (const FString& Other : Names)
			{
				const int32 Theirs = S::PickVoiceSet(Sets, Sex, Other, Mine);
				TestTrue(FString::Printf(TEXT("%s and %s do not share a voice"), *Name, *Other), Theirs != Mine && Sets[Theirs].Sex == Sex);
			}
		}
	}

	// With one voice of a sex, the opponent takes another rather than the same one.
	TArray<FOpenStanceVoiceSet> One;
	One.AddDefaulted_GetRef().Sex = EOpenStanceSex::Female;
	One.AddDefaulted_GetRef().Sex = EOpenStanceSex::Male;
	TestEqual(TEXT("the second woman gets the other voice"), S::PickVoiceSet(One, EOpenStanceSex::Female, TEXT("Hong"), 0), 1);
	TestEqual(TEXT("no sets, no voice"), S::PickVoiceSet(TArray<FOpenStanceVoiceSet>(), EOpenStanceSex::Male, TEXT("Chung")), static_cast<int32>(INDEX_NONE));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceAudioVenueSoundsTest, "OpenStance.Audio.VenueSounds", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceAudioVenueSoundsTest::RunTest(const FString& Parameters)
{
	const UOpenStanceAudioSettings* Settings = GetDefault<UOpenStanceAudioSettings>();

	// Every venue has its sound; the crowd and the reverb grow with the Career tier, from a quiet club night to a full
	// arena (GDD 1.10, 6.2).
	float LastDecay = 0.0f;
	EOpenStanceCrowdSize LastCrowd = EOpenStanceCrowdSize::None;
	for (int32 Tier = 1; Tier <= OpenStanceMenuContent::CareerTierCount; ++Tier)
	{
		const FString Map = OpenStanceMenuContent::GetCareerVenueMap(Tier);
		const FOpenStanceVenueSound* Venue = Settings->FindVenue(FName(*Map));
		TestTrue(FString::Printf(TEXT("tier %d's %s has its sound"), Tier, *Map), Venue != nullptr);
		if (!Venue)
		{
			continue;
		}
		TestTrue(FString::Printf(TEXT("%s rings longer than the tier below (%.1f s)"), *Map, Venue->ReverbDecaySeconds), Venue->ReverbDecaySeconds > LastDecay);
		TestTrue(FString::Printf(TEXT("%s's crowd is no smaller"), *Map), Venue->Crowd >= LastCrowd);
		TestTrue(FString::Printf(TEXT("%s has a crowd"), *Map), Venue->Crowd != EOpenStanceCrowdSize::None);
		LastDecay = Venue->ReverbDecaySeconds;
		LastCrowd = Venue->Crowd;
	}
	const FOpenStanceVenueSound* Dojang = Settings->FindVenue(TEXT("L_TrainingDojang"));
	TestTrue(TEXT("the training dojang has room tone and nobody watching"), Dojang && Dojang->Crowd == EOpenStanceCrowdSize::None);
	TestTrue(TEXT("the competition arena, the default venue, has its crowd"), Settings->FindVenue(TEXT("L_CompetitionArena")) != nullptr);
	TestTrue(TEXT("the menu has no venue sound"), Settings->FindVenue(TEXT("L_MainMenu")) == nullptr);

	for (const TPair<FName, FOpenStanceVenueSound>& Venue : Settings->Venues)
	{
		CheckSounds(*this, Venue.Key.ToString() + TEXT(" bed"), &Venue.Value.Bed);
	}
	for (const EOpenStanceCrowdSize Size : { EOpenStanceCrowdSize::Small, EOpenStanceCrowdSize::Medium, EOpenStanceCrowdSize::Large })
	{
		const FOpenStanceCrowdSet* Crowd = Settings->Crowds.Find(Size);
		TestTrue(FString::Printf(TEXT("a %s crowd reacts"), *UOpenStanceAudioSettings::GetCrowdSizeName(Size)), Crowd != nullptr);
		for (int32 Index = 0; Crowd && Index < static_cast<int32>(EOpenStanceCrowdCue::Count); ++Index)
		{
			const EOpenStanceCrowdCue Cue = static_cast<EOpenStanceCrowdCue>(Index);
			CheckSounds(*this, FString::Printf(TEXT("%s crowd %s"), *UOpenStanceAudioSettings::GetCrowdSizeName(Size),
				*UOpenStanceAudioSettings::GetCrowdCueName(Cue)), Crowd->Cues.Find(Cue));
		}
	}
	for (int32 Index = 0; Index < static_cast<int32>(EOpenStanceSfx::Count); ++Index)
	{
		const EOpenStanceSfx Cue = static_cast<EOpenStanceSfx>(Index);
		CheckSounds(*this, UOpenStanceAudioSettings::GetCueName(Cue), Settings->Cues.Find(Cue));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceAudioCoachSetsTest, "OpenStance.Audio.CoachSets", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceAudioCoachSetsTest::RunTest(const FString& Parameters)
{
	using S = UOpenStanceAudioSettings;
	const S* Settings = GetDefault<S>();

	// Two coach voices (GDD 1.10: the voice casting asks for two), a man's and a woman's, each with every cue imported.
	const TArray<FOpenStanceCoachSet>& Sets = Settings->CoachSets;
	TestTrue(FString::Printf(TEXT("two coach voices or more (%d)"), Sets.Num()), Sets.Num() >= 2);
	TestTrue(TEXT("a man's"), Sets.ContainsByPredicate([](const FOpenStanceCoachSet& Set) { return Set.Sex == EOpenStanceSex::Male; }));
	TestTrue(TEXT("and a woman's"), Sets.ContainsByPredicate([](const FOpenStanceCoachSet& Set) { return Set.Sex == EOpenStanceSex::Female; }));
	for (const FOpenStanceCoachSet& Set : Sets)
	{
		for (int32 Index = 0; Index < static_cast<int32>(EOpenStanceCoachCue::Count); ++Index)
		{
			const EOpenStanceCoachCue Cue = static_cast<EOpenStanceCoachCue>(Index);
			CheckSounds(*this, FString::Printf(TEXT("%s %s"), *Set.Name, *S::GetCoachCueName(Cue)), Set.Cues.Find(Cue));
		}
	}

	// A corner each, never the same voice in both, and the same pairing every time for the same fighters.
	const FString Names[] = { TEXT("Daeho Kim"), TEXT("Ana Silva"), TEXT("Chung"), TEXT("Mei Lin") };
	for (const FString& Name : Names)
	{
		const int32 Blue = S::PickCoachSet(Sets.Num(), 0, Name);
		const int32 Red = S::PickCoachSet(Sets.Num(), 1, Name);
		TestTrue(FString::Printf(TEXT("%s: both corners have a coach"), *Name), Sets.IsValidIndex(Blue) && Sets.IsValidIndex(Red));
		TestNotEqual(FString::Printf(TEXT("%s: the corners sound different"), *Name), Blue, Red);
		TestEqual(FString::Printf(TEXT("%s: the same pairing again"), *Name), S::PickCoachSet(Sets.Num(), 0, Name), Blue);
	}
	TestEqual(TEXT("no sets, no coach"), S::PickCoachSet(0, 0, TEXT("Chung")), INDEX_NONE);
	TestEqual(TEXT("one set: both corners share it"), S::PickCoachSet(1, 1, TEXT("Chung")), 0);

	// The coach chairs (GDD 6.3): in every competition venue, not the training dojang.
	for (const TPair<FName, FOpenStanceVenueSound>& Venue : Settings->Venues)
	{
		const bool bTraining = Venue.Key == FName(TEXT("L_TrainingDojang"));
		TestEqual(FString::Printf(TEXT("%s coaches"), *Venue.Key.ToString()), Venue.Value.bCoaches, !bTraining);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceAudioMusicTest, "OpenStance.Audio.Music", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceAudioMusicTest::RunTest(const FString& Parameters)
{
	using M = UOpenStanceMusicSubsystem;
	using C = EOpenStanceMusicCue;
	FOpenStanceMusicContext Context;

	// Menus, loading and round breaks only; rounds have no music (GDD 1.10).
	Context.bMenuLevel = true;
	TestEqual(TEXT("the menus have music"), M::ChooseMusic(Context, C::None), C::Menu);
	Context = FOpenStanceMusicContext();
	Context.bMatch = true;
	for (const EOpenStanceMatchState State : { EOpenStanceMatchState::NotStarted, EOpenStanceMatchState::Ready, EOpenStanceMatchState::Running,
		EOpenStanceMatchState::Stopped })
	{
		Context.MatchState = State;
		TestEqual(FString::Printf(TEXT("no music in a match's state %d"), static_cast<int32>(State)), M::ChooseMusic(Context, C::Break), C::None);
	}
	Context.MatchState = EOpenStanceMatchState::RoundBreak;
	TestEqual(TEXT("the round break has music"), M::ChooseMusic(Context, C::None), C::Break);
	Context.MatchState = EOpenStanceMatchState::Finished;
	TestEqual(TEXT("so does the result"), M::ChooseMusic(Context, C::None), C::Results);
	Context.bMenuShown = true;
	Context.MatchState = EOpenStanceMatchState::Running;
	TestEqual(TEXT("the pause menu in a round stays quiet"), M::ChooseMusic(Context, C::None), C::None);

	Context = FOpenStanceMusicContext();
	Context.bLoading = true;
	TestEqual(TEXT("a track carries on through a load"), M::ChooseMusic(Context, C::Results), C::Results);
	TestEqual(TEXT("from a round, the load has its own"), M::ChooseMusic(Context, C::None), C::Loading);
	Context = FOpenStanceMusicContext();
	Context.bMenuShown = true;
	TestEqual(TEXT("a menu over an arena with no match"), M::ChooseMusic(Context, C::None), C::Menu);
	TestEqual(TEXT("an arena with no menu and no match is quiet"), M::ChooseMusic(FOpenStanceMusicContext(), C::Menu), C::None);

	const UOpenStanceAudioSettings* Settings = GetDefault<UOpenStanceAudioSettings>();
	for (int32 Index = 1; Index < static_cast<int32>(C::Count); ++Index)
	{
		const C Cue = static_cast<C>(Index);
		CheckSounds(*this, TEXT("music ") + UOpenStanceAudioSettings::GetMusicCueName(Cue), Settings->Music.Find(Cue));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceAudioVolumeGroupsTest, "OpenStance.Audio.VolumeGroups", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceAudioVolumeGroupsTest::RunTest(const FString& Parameters)
{
	using G = EOpenStanceVolumeGroup;
	UOpenStanceUserSettings* Settings = UOpenStanceUserSettings::Get();
	if (!TestNotNull(TEXT("the player's settings"), Settings))
	{
		return false;
	}

	// The six groups of GDD 7.8: Master and the five under it, each through its own sound class.
	const float Saved[] = { Settings->MasterVolume, Settings->EffectsVolume, Settings->RefereeVoiceVolume, Settings->FighterVoiceVolume,
		Settings->CrowdVolume, Settings->MusicVolume };
	Settings->MasterVolume = 80.0f;
	Settings->EffectsVolume = 90.0f;
	Settings->RefereeVoiceVolume = 100.0f;
	Settings->FighterVoiceVolume = 70.0f;
	Settings->CrowdVolume = 60.0f;
	Settings->MusicVolume = 50.0f;
	TestEqual(TEXT("effects: Master x Effects"), FOpenStanceAudioMix::GetVolume(G::Effects), 0.72f, 1e-4f);
	TestEqual(TEXT("referee: Master x Referee Voice"), FOpenStanceAudioMix::GetVolume(G::RefereeVoice), 0.8f, 1e-4f);
	TestEqual(TEXT("fighters: Master x Fighter & Coach Voice"), FOpenStanceAudioMix::GetVolume(G::FighterVoice), 0.56f, 1e-4f);
	TestEqual(TEXT("crowd: Master x Crowd"), FOpenStanceAudioMix::GetVolume(G::Crowd), 0.48f, 1e-4f);
	TestEqual(TEXT("music: Master x Music"), FOpenStanceAudioMix::GetVolume(G::Music), 0.4f, 1e-4f);
	TestEqual(TEXT("the menus' sounds follow Effects"), FOpenStanceAudioMix::GetVolume(G::Menu), 0.72f, 1e-4f);

	// A slider moved: the group's class follows at the next update, so a looping crowd or track changes as it moves.
	for (int32 Index = 0; Index < static_cast<int32>(G::Count); ++Index)
	{
		TestNotNull(TEXT("each group has its sound class"), FOpenStanceAudioMix::GetSoundClass(static_cast<G>(Index)));
	}
	Settings->MusicVolume = 25.0f;
	FOpenStanceAudioMix::Update();
	TestEqual(TEXT("the music class follows its slider"), FOpenStanceAudioMix::GetSoundClass(G::Music)->Properties.Volume, 0.2f, 1e-4f);
	Settings->MasterVolume = 0.0f;
	FOpenStanceAudioMix::Update();
	TestEqual(TEXT("Master at 0 silences the crowd"), FOpenStanceAudioMix::GetSoundClass(G::Crowd)->Properties.Volume, 0.0f, 1e-4f);

	// Music and the menus stay out of the venue's reverb; the match is in it.
	TestEqual(TEXT("music is dry"), FOpenStanceAudioMix::GetSoundClass(G::Music)->Properties.Default2DReverbSendAmount, 0.0f);
	TestEqual(TEXT("the menus are dry"), FOpenStanceAudioMix::GetSoundClass(G::Menu)->Properties.Default2DReverbSendAmount, 0.0f);
	TestTrue(TEXT("impacts ring in the venue"), FOpenStanceAudioMix::GetSoundClass(G::Effects)->Properties.Default2DReverbSendAmount > 0.0f);
	TestTrue(TEXT("so do the fighters"), FOpenStanceAudioMix::GetSoundClass(G::FighterVoice)->Properties.Default2DReverbSendAmount > 0.0f);

	Settings->MasterVolume = Saved[0];
	Settings->EffectsVolume = Saved[1];
	Settings->RefereeVoiceVolume = Saved[2];
	Settings->FighterVoiceVolume = Saved[3];
	Settings->CrowdVolume = Saved[4];
	Settings->MusicVolume = Saved[5];
	FOpenStanceAudioMix::Update();
	return true;
}

#endif
