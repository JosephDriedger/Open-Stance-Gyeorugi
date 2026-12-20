#pragma once

#include "CoreMinimal.h"
#include "Combat/OpenStanceSkillStick.h"

/**
 * One input of the mapped v1.0 move list (GDD 7.4, 9.1-9.2): a kick with its leg, target, jump and fake, or the generic
 * LB fake. The input drill asks for one, and the recognizer's reading of a take is one.
 */
struct OPENSTANCE_API FOpenStanceDrillMove
{
	/** None with bFake: the generic fake, LB held with no gesture (GDD 9.3). */
	EOpenStanceTechnique Technique = EOpenStanceTechnique::None;
	EOpenStanceTarget Target = EOpenStanceTarget::Trunk;
	EOpenStanceLegRole LegRole = EOpenStanceLegRole::Lead;
	bool bJump = false;
	bool bFake = false;

	bool IsGenericFake() const { return Technique == EOpenStanceTechnique::None && bFake; }
	bool operator==(const FOpenStanceDrillMove& Other) const;
	bool operator!=(const FOpenStanceDrillMove& Other) const { return !(*this == Other); }

	/** "Roundhouse Head Back Jump Fake", or "GenericFake": what a take file stores. */
	FString ToKey() const;
	static bool FromKey(const FString& Key, FOpenStanceDrillMove& Out);

	/** What the drill says to throw, for example "Jump back-leg roundhouse kick to the head, faked". */
	FString Describe() const;

	/** The buttons and stick steps for it in a stance, for example "Y, then RT + RB + RS Left". */
	FString HowTo(EOpenStanceStance Stance) const;

	/** What a recognizer Attack or GenericFake event threw. */
	static FOpenStanceDrillMove FromEvent(const FOpenStanceInputEvent& Event);

	/**
	 * Every mapped input: the 34 kicks of GDD 9.1-9.2 (side, roundhouse and hook with either leg, to body or head, grounded
	 * or jumped; the axe to the head with the lead leg, grounded or jumped; the spin side kick grounded; the spin hook with
	 * the back leg, grounded or jumped; the tornado, always jumped), each also faked with LB, and the generic fake.
	 */
	static TArray<FOpenStanceDrillMove> MakeMapped();

	/** A shorter drill: every kick once for real, each technique faked once (the tornado too), and the generic fake. */
	static TArray<FOpenStanceDrillMove> MakeCore();

	/** Technique names as a take stores them: "SideKick", "Roundhouse", ... */
	static FString TechniqueName(EOpenStanceTechnique Technique);
	static bool TechniqueFromName(const FString& Name, EOpenStanceTechnique& Out);
};

/** One frame of a take: the time step and what the recognizer saw, with the fighter's stance at that moment. */
struct OPENSTANCE_API FOpenStanceInputTakeFrame
{
	float DeltaSeconds = 1.0f / 60.0f;
	FOpenStanceInputFrame Input;
	EOpenStanceStance Stance = EOpenStanceStance::RightLead;
};

/**
 * A recorded attempt at one move: the controller frames from a settled stick until a little after the recognizer's
 * reading, with the window and dead zone it ran at (GDD 7.8). The input drill (os.InputDrill) records practitioners'
 * takes; the recognizer only reads the stick, the buttons and the stance, so a fresh recognizer replays a take exactly.
 *
 * Takes are plain text, one line per frame, kept in Resources/InputRecordings (GetTakesDir). The test
 * OpenStance.SkillStick.PractitionerTakes replays all of them: a move a practitioner threw cleanly must keep reading the same.
 */
struct OPENSTANCE_API FOpenStanceInputTake
{
	FString Practitioner;

	/** When it was recorded, ISO 8601. */
	FString Recorded;

	float WindowSeconds = 0.25f;
	float DeadZonePercent = 15.0f;

	/** The recognizer's clock as the take began; the replay starts there. */
	double StartClock = 0.0;

	FOpenStanceDrillMove Asked;

	/** What the recognizer read when the take was recorded (ReadOf). */
	FString ReadAtRecording;

	TArray<FOpenStanceInputTakeFrame> Frames;

	FOpenStanceSkillStickConfig MakeConfig() const;

	/** Plays the frames through a fresh recognizer with the take's window and dead zone. */
	TArray<FOpenStanceInputEvent> Replay() const;

	/**
	 * The reading of a run of events: the first attack's or generic fake's ToKey, or how the input ended without one
	 * ("Rejected", "Expired", "JumpExpired", "Cancelled", "Defense"), or "Nothing".
	 */
	static FString ReadOf(const TArray<FOpenStanceInputEvent>& Events);

	/** True for an event that ends a take: a reading, or a way of failing to make one. */
	static bool IsReading(const FOpenStanceInputEvent& Event);

	FString ReadNow() const { return ReadOf(Replay()); }
	bool WasReadAsAsked() const { return ReadAtRecording == Asked.ToKey(); }
	float GetSeconds() const;

	FString ToText() const;
	static bool FromText(const FString& Text, FOpenStanceInputTake& Out, FString* OutError = nullptr);
	bool Save(const FString& Path) const;
	static bool Load(const FString& Path, FOpenStanceInputTake& Out, FString* OutError = nullptr);

	/**
	 * A clean take of a move at 60 Hz, as a quick, practised thumb throws it: the modifiers pressed a moment ahead of the
	 * stick, a released tap of Y first for a jump, each stick step reached well inside the window, circles swept round
	 * the rim and Down to Up straight through the centre. Variant picks a mirrored arc (the gestures that start from
	 * either side); out-of-range variants wrap.
	 */
	static FOpenStanceInputTake Synthesize(const FOpenStanceDrillMove& Move, EOpenStanceStance Stance, float WindowSeconds, int32 Variant = 0);

	/** How many mirrored arcs a technique's gesture has (1 for a flick). */
	static int32 CountVariants(EOpenStanceTechnique Technique);

	/** Resources/InputRecordings in the project, where the drill writes and the replay test reads. */
	static FString GetTakesDir();
};
