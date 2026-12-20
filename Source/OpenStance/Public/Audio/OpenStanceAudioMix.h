#pragma once

#include "CoreMinimal.h"
#include "OpenStanceAudioMix.generated.h"

class UAudioComponent;
class USoundBase;
class USoundClass;

/** The player's volume groups (GDD 7.8): each is a slider on the Options screen, under Master (Menu shares Effects'). */
UENUM()
enum class EOpenStanceVolumeGroup : uint8
{
	Effects,        // impacts, footwork and the scoreboard
	RefereeVoice,   // the referee's Korean commands
	FighterVoice,   // fighters' kihap, efforts and breathing, and the coaches' cues
	Crowd,          // the venue's crowd and room tone
	Music,          // menus, loading and round breaks only (GDD 1.10)
	Menu,           // the menus' own sounds: on the Effects slider, but dry, never in a venue's reverb
	Count UMETA(Hidden)
};

/**
 * The game's mix. Each volume group plays through its own sound class, made at run time. The class's volume follows
 * the player's Master and group sliders, so a looping crowd or track changes as the slider moves. Its reverb send puts
 * the group in the venue's room (GDD 1.10: reverb grows with the venue); music sends none.
 */
struct OPENSTANCE_API FOpenStanceAudioMix
{
	/** Master times the group's slider, 0 to 1: 1 without the player's settings. */
	static float GetVolume(EOpenStanceVolumeGroup Group);

	/** The group's sound class, made and registered with the audio devices on first use. */
	static USoundClass* GetSoundClass(EOpenStanceVolumeGroup Group);

	/** How much of a group's sound goes to the venue's reverb (0 to 1). */
	static float GetReverbSend(EOpenStanceVolumeGroup Group);

	/** Copies the sliders into the groups' sound classes. The audio subsystems call it each tick. */
	static void Update();

	/**
	 * Plays a sound, not placed in the world, through a group's sound class. Volume and Pitch are the sound's own; the
	 * group's slider applies on top. Returns the component, which destroys itself when it ends unless bAutoDestroy is
	 * false; bPersist keeps it playing through a level change (music). Null without a world, an audio device or a sound.
	 */
	static UAudioComponent* Play2D(const UObject* WorldContext, USoundBase* Sound, EOpenStanceVolumeGroup Group, float Volume = 1.0f,
		float Pitch = 1.0f, bool bPersist = false, bool bAutoDestroy = true);
};
