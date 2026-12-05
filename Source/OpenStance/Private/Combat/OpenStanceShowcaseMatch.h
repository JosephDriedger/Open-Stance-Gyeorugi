#pragma once

#include "CoreMinimal.h"
#include "Combat/OpenStanceMatchSim.h"

/**
 * os.PlayShowcase match: a real two-fighter match that shows everything the fighters can do at least once. Both are
 * driven by pad input, frame by frame, as two players would drive them: every technique in DT_MoveData (each fighter
 * throwing half, lead and back leg, jumps, spins), the footwork, the stance switch, the guard changes, the three
 * defences, and a knockdown of each kind (a head kick, a body kick, a hit taken in the air). Points and knockdowns come
 * from the match as it plays (collision on the posed skeletons in the greybox); the director only reads the match to
 * keep the fighters in range and to wait until both are free before the next item. The three knockdown items mark the
 * defender so the hit that lands is a knockdown (FOpenStanceFighterSim::bNextHitKnocksDown): the hit itself must land.
 *
 * Logs, for the recording (Tools/Mocap/make_showcase_video.py, check_showcase_motion.py):
 *   Showcase caption: <text>          each item as it starts
 *   Showcase thrown: <fighter> <row>  each technique the match started, as named in DT_MoveData
 *   Showcase knockdown: <fighter> ... each knockdown and what caused it
 *   Showcase coverage: ...            at the end, the rows thrown and any never thrown
 */
class FOpenStanceShowcaseMatch
{
public:
	/** Which script plays (os.PlayShowcase match|guards|blocks|regress). */
	enum class EScript : uint8
	{
		/** The whole match: footwork, every guard change, every technique, the defences and the knockdowns. */
		Match,
		/** Each guard held, moved in and kicked from, for checking the arms. */
		Guards,
		/** Every kick into every guard, then every defence held with LT, for checking what blocks. */
		Blocks,
		/** The visual regression pass: Low to Mixed, into, holding and out of High, High to Cross and back, and body
		 *  roundhouses from High, on both fighters at once, then the same after both switch stance (the mirrored clips). */
		Regression,
		MirroredRegression
	};

	explicit FOpenStanceShowcaseMatch(EScript Script = EScript::Match);

	/** Rules for the showcase: one long round and no point-gap win, so the match runs until everything is shown. */
	static void UseShowcaseRules(FOpenStanceMatchSim& Sim);

	/** Sets both fighters' controls for this step (0 Chung, 1 Hong). False once every item is done. */
	bool Step(FOpenStanceMatchSim& Sim, FOpenStanceFighterControls OutControls[2]);

	/** Rows of DT_MoveData the match has thrown so far. */
	const TSet<FName>& GetThrown() const { return Thrown; }

	/** Knockdowns so far: "<fighter> <Head|Trunk|Air>". */
	const TArray<FString>& GetKnockdowns() const { return Knockdowns; }

	/** Where the director's lines go (the subsystem logs them under its own category, which the recording tools read). */
	TFunction<void(const FString&)> LogSink;

	/** Every row the showcase means to throw (the move table's 23). */
	static TArray<FName> ExpectedRows();

	enum class EKind : uint8
	{
		Wait,
		Walk,
		Dash,
		Switch,
		Guard,
		Technique
	};

	enum class EDefend : uint8
	{
		None,
		HighBlock,
		LegCheck,
		Sway,
		ClosedGuard
	};

	struct FItem
	{
		EKind Kind = EKind::Wait;
		int32 Fighter = 0;
		FString Caption;
		float Seconds = 0.0f;
		FVector2D Stick = FVector2D::ZeroVector;
		EOpenStanceDPad Pad = EOpenStanceDPad::None;

		EOpenStanceTechnique Technique = EOpenStanceTechnique::None;
		bool bHead = false;
		bool bBackLeg = false;
		bool bJump = false;
		/** What the other fighter does meanwhile: holds a defence, or throws Counter mid-way (the hit in the air). */
		EDefend Defend = EDefend::None;
		bool bCounterPunch = false;
		/** The hit that lands this item knocks the defender down (FOpenStanceFighterSim::bNextHitKnocksDown). */
		bool bKnockdown = false;
	};

private:
	void Build();
	void BuildGuards();
	void BuildBlocks();
	void BuildRegression(bool bMirroredOnly);
	TArray<FOpenStanceFighterControls> GestureFrames(const FItem& Item, const FOpenStanceFighterState& State) const;
	static float WantDistanceCm(const FItem& Item);
	void Log(const FString& Line) const;

	TArray<FItem> Items;
	int32 Index = 0;
	int32 Phase = 0;
	int32 PhaseSteps = 0;
	int32 SettleSteps = 0;
	TArray<FOpenStanceFighterControls> Queue[2];
	int32 LastSerial[2] = { -1, -1 };
	bool bWasDown[2] = { false, false };
	int32 LastStance[2] = { -1, -1 };
	bool bStarted = false;
	TSet<FName> Thrown;
	TArray<FString> Knockdowns;
	/** The item's tries so far, and what the match had done when this try began (to see whether it happened). */
	int32 Tries = 0;
	int32 KnockdownsAtStart = 0;
	bool bThrewExpected = false;
	static FName ExpectedRow(const FItem& Item);
};
