#include "Combat/OpenStanceInputTake.h"

#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	using T = EOpenStanceTechnique;

	/** How each technique varies in the mapped move list (GDD 9.1-9.2). */
	struct FMapped
	{
		T Technique;
		TArray<EOpenStanceLegRole> Legs;
		TArray<EOpenStanceTarget> Targets;
		TArray<bool> Jumps;
	};

	const TArray<FMapped>& GetMappedTable()
	{
		using L = EOpenStanceLegRole;
		using G = EOpenStanceTarget;
		static const TArray<FMapped> Table = {
			{ T::SideKick, { L::Lead, L::Back }, { G::Trunk, G::Head }, { false, true } },
			{ T::Roundhouse, { L::Lead, L::Back }, { G::Trunk, G::Head }, { false, true } },
			{ T::Hook, { L::Lead, L::Back }, { G::Trunk, G::Head }, { false, true } },
			{ T::Axe, { L::Lead }, { G::Head }, { false, true } },               // head only, lead leg (9.1); jumped (9.2)
			{ T::SpinSide, { L::Lead }, { G::Trunk, G::Head }, { false } },      // no jump version (9.2)
			{ T::SpinHook, { L::Back }, { G::Trunk, G::Head }, { false, true } }, // RT is part of the input (9.1)
			{ T::Tornado, { L::Lead }, { G::Trunk, G::Head }, { true } },        // always after a tap of Y (9.2)
		};
		return Table;
	}

	TArray<FOpenStanceDrillMove> Expand(const FMapped& Row, bool bFake)
	{
		TArray<FOpenStanceDrillMove> Moves;
		for (const bool bJump : Row.Jumps)
		{
			for (const EOpenStanceLegRole Leg : Row.Legs)
			{
				for (const EOpenStanceTarget Target : Row.Targets)
				{
					FOpenStanceDrillMove& Move = Moves.AddDefaulted_GetRef();
					Move.Technique = Row.Technique;
					Move.Target = Target;
					Move.LegRole = Leg;
					Move.bJump = bJump;
					Move.bFake = bFake;
				}
			}
		}
		return Moves;
	}

	FOpenStanceDrillMove GenericFake()
	{
		FOpenStanceDrillMove Move;
		Move.bFake = true;
		return Move;
	}

	const TCHAR* DirName(EOpenStanceStickDir Dir)
	{
		switch (Dir)
		{
		case EOpenStanceStickDir::Up: return TEXT("Up");
		case EOpenStanceStickDir::Down: return TEXT("Down");
		case EOpenStanceStickDir::Left: return TEXT("Left");
		case EOpenStanceStickDir::Right: return TEXT("Right");
		default: return TEXT("Neutral");
		}
	}

	FVector2D DirVector(EOpenStanceStickDir Dir)
	{
		switch (Dir)
		{
		case EOpenStanceStickDir::Up: return FVector2D(0.0, 1.0);
		case EOpenStanceStickDir::Down: return FVector2D(0.0, -1.0);
		case EOpenStanceStickDir::Left: return FVector2D(-1.0, 0.0);
		case EOpenStanceStickDir::Right: return FVector2D(1.0, 0.0);
		default: return FVector2D::ZeroVector;
		}
	}

	TArray<FOpenStanceGestureDef> GesturesOf(EOpenStanceTechnique Technique)
	{
		return FOpenStanceSkillStickRecognizer::MakeDefaultGestures().FilterByPredicate(
			[Technique](const FOpenStanceGestureDef& Def) { return Def.Technique == Technique; });
	}

	/** The stick directions of a gesture for a stance and leg: Toward is the throwing leg's side (GDD 7.4, 18.2). */
	TArray<EOpenStanceStickDir> Resolve(const FOpenStanceGestureDef& Def, EOpenStanceStance Stance, EOpenStanceLegRole Leg)
	{
		FOpenStanceFighterState State;
		State.Stance = Stance;
		const EOpenStanceLegSide Throwing = Leg == EOpenStanceLegRole::Back ? State.GetBackLeg() : State.GetLeadLeg();
		const EOpenStanceStickDir Toward = Throwing == EOpenStanceLegSide::Right ? EOpenStanceStickDir::Right : EOpenStanceStickDir::Left;
		const EOpenStanceStickDir Away = Toward == EOpenStanceStickDir::Right ? EOpenStanceStickDir::Left : EOpenStanceStickDir::Right;
		TArray<EOpenStanceStickDir> Dirs;
		for (const EOpenStanceGestureStep Step : Def.Steps)
		{
			Dirs.Add(Step == EOpenStanceGestureStep::Up ? EOpenStanceStickDir::Up
				: Step == EOpenStanceGestureStep::Down ? EOpenStanceStickDir::Down
				: Step == EOpenStanceGestureStep::Toward ? Toward : Away);
		}
		return Dirs;
	}

	FString Buttons(const FOpenStanceInputFrame& Input)
	{
		FString Out;
		for (const bool bOn : { Input.bRT, Input.bRB, Input.bLB, Input.bLT, Input.bY })
		{
			Out.AppendChar(bOn ? TCHAR('1') : TCHAR('0'));
		}
		return Out;
	}
}

// --- moves -----------------------------------------------------------------------------------------------------------

bool FOpenStanceDrillMove::operator==(const FOpenStanceDrillMove& Other) const
{
	return Technique == Other.Technique && Target == Other.Target && LegRole == Other.LegRole && bJump == Other.bJump && bFake == Other.bFake;
}

FString FOpenStanceDrillMove::TechniqueName(EOpenStanceTechnique Technique)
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

bool FOpenStanceDrillMove::TechniqueFromName(const FString& Name, EOpenStanceTechnique& Out)
{
	for (const T Technique : { T::None, T::SideKick, T::Roundhouse, T::Hook, T::Axe, T::SpinSide, T::SpinHook, T::Tornado, T::Punch })
	{
		if (Name == TechniqueName(Technique))
		{
			Out = Technique;
			return true;
		}
	}
	return false;
}

FString FOpenStanceDrillMove::ToKey() const
{
	if (IsGenericFake())
	{
		return TEXT("GenericFake");
	}
	return FString::Printf(TEXT("%s %s %s %s %s"), *TechniqueName(Technique), Target == EOpenStanceTarget::Head ? TEXT("Head") : TEXT("Trunk"),
		LegRole == EOpenStanceLegRole::Back ? TEXT("Back") : TEXT("Lead"), bJump ? TEXT("Jump") : TEXT("Ground"), bFake ? TEXT("Fake") : TEXT("Real"));
}

bool FOpenStanceDrillMove::FromKey(const FString& Key, FOpenStanceDrillMove& Out)
{
	Out = FOpenStanceDrillMove();
	if (Key == TEXT("GenericFake"))
	{
		Out = GenericFake();
		return true;
	}
	TArray<FString> Parts;
	Key.ParseIntoArrayWS(Parts);
	if (Parts.Num() != 5 || !TechniqueFromName(Parts[0], Out.Technique) || Out.Technique == T::None)
	{
		return false;
	}
	Out.Target = Parts[1] == TEXT("Head") ? EOpenStanceTarget::Head : EOpenStanceTarget::Trunk;
	Out.LegRole = Parts[2] == TEXT("Back") ? EOpenStanceLegRole::Back : EOpenStanceLegRole::Lead;
	Out.bJump = Parts[3] == TEXT("Jump");
	Out.bFake = Parts[4] == TEXT("Fake");
	return (Parts[1] == TEXT("Head") || Parts[1] == TEXT("Trunk")) && (Parts[2] == TEXT("Back") || Parts[2] == TEXT("Lead"))
		&& (Parts[3] == TEXT("Jump") || Parts[3] == TEXT("Ground")) && (Parts[4] == TEXT("Fake") || Parts[4] == TEXT("Real"));
}

FString FOpenStanceDrillMove::Describe() const
{
	if (IsGenericFake())
	{
		return TEXT("Generic fake (LB alone)");
	}
	static const TMap<T, FString> Names = { { T::SideKick, TEXT("side kick") }, { T::Roundhouse, TEXT("roundhouse kick") },
		{ T::Hook, TEXT("hook kick") }, { T::Axe, TEXT("axe kick") }, { T::SpinSide, TEXT("spin side kick") },
		{ T::SpinHook, TEXT("spin hook kick") }, { T::Tornado, TEXT("tornado kick") }, { T::Punch, TEXT("punch") } };
	const bool bBothLegs = Technique == T::SideKick || Technique == T::Roundhouse || Technique == T::Hook;
	FString Text;
	if (bJump && Technique != T::Tornado)
	{
		Text += TEXT("jump ");
	}
	if (bBothLegs && LegRole == EOpenStanceLegRole::Back)
	{
		Text += TEXT("back-leg ");
	}
	Text += Names.FindRef(Technique);
	if (Technique != T::Axe)
	{
		Text += Target == EOpenStanceTarget::Head ? TEXT(" to the head") : TEXT(" to the body");
	}
	if (bFake)
	{
		Text += TEXT(", faked");
	}
	return Text.Left(1).ToUpper() + Text.Mid(1);
}

FString FOpenStanceDrillMove::HowTo(EOpenStanceStance Stance) const
{
	if (IsGenericFake())
	{
		return TEXT("Tap LB with no stick");
	}
	const TArray<FOpenStanceGestureDef> Defs = GesturesOf(Technique);
	if (Defs.IsEmpty())
	{
		return FString();
	}
	TArray<FString> Held;
	if (bFake)
	{
		Held.Add(TEXT("LB"));
	}
	if (LegRole == EOpenStanceLegRole::Back)
	{
		Held.Add(TEXT("RT"));
	}
	if (Target == EOpenStanceTarget::Head && Technique != T::Axe)
	{
		Held.Add(TEXT("RB"));
	}
	TArray<FString> Steps;
	for (const EOpenStanceStickDir Dir : Resolve(Defs[0], Stance, LegRole))
	{
		Steps.Add(DirName(Dir));
	}
	FString Text = bJump ? TEXT("Tap Y, then ") : TEXT("");
	for (const FString& Button : Held)
	{
		Text += Button + TEXT(" + ");
	}
	Text += TEXT("RS ") + FString::Join(Steps, TEXT(", "));
	if (Defs.Num() > 1)
	{
		Text += TEXT(" (or the mirrored arc)");
	}
	return Text;
}

FOpenStanceDrillMove FOpenStanceDrillMove::FromEvent(const FOpenStanceInputEvent& Event)
{
	if (Event.Type == EOpenStanceInputEventType::GenericFake)
	{
		return GenericFake();
	}
	FOpenStanceDrillMove Move;
	Move.Technique = Event.Technique;
	Move.Target = Event.Target;
	Move.LegRole = Event.LegRole;
	Move.bJump = Event.bJump;
	Move.bFake = Event.bFake;
	return Move;
}

TArray<FOpenStanceDrillMove> FOpenStanceDrillMove::MakeMapped()
{
	TArray<FOpenStanceDrillMove> Moves;
	for (const FMapped& Row : GetMappedTable())
	{
		Moves.Append(Expand(Row, false));
	}
	for (const FMapped& Row : GetMappedTable())
	{
		Moves.Append(Expand(Row, true));
	}
	Moves.Add(GenericFake());
	return Moves;
}

TArray<FOpenStanceDrillMove> FOpenStanceDrillMove::MakeCore()
{
	TArray<FOpenStanceDrillMove> Moves;
	for (const FMapped& Row : GetMappedTable())
	{
		Moves.Append(Expand(Row, false));
	}
	for (const FMapped& Row : GetMappedTable())
	{
		Moves.Add(Expand(Row, true)[0]);
	}
	Moves.Add(GenericFake());
	return Moves;
}

// --- takes -----------------------------------------------------------------------------------------------------------

FOpenStanceSkillStickConfig FOpenStanceInputTake::MakeConfig() const
{
	return FOpenStanceSkillStickConfig::FromSettings(DeadZonePercent, WindowSeconds);
}

TArray<FOpenStanceInputEvent> FOpenStanceInputTake::Replay() const
{
	FOpenStanceSkillStickRecognizer Recognizer;
	Recognizer.Config = MakeConfig();
	Recognizer.SetClock(StartClock);
	FOpenStanceFighterState State;
	TArray<FOpenStanceInputEvent> Events;
	for (const FOpenStanceInputTakeFrame& Frame : Frames)
	{
		State.Stance = Frame.Stance;
		Recognizer.Update(Frame.DeltaSeconds, Frame.Input, State, Events);
	}
	return Events;
}

bool FOpenStanceInputTake::IsReading(const FOpenStanceInputEvent& Event)
{
	return Event.Type != EOpenStanceInputEventType::JumpPrimed;
}

FString FOpenStanceInputTake::ReadOf(const TArray<FOpenStanceInputEvent>& Events)
{
	using E = EOpenStanceInputEventType;
	for (const FOpenStanceInputEvent& Event : Events)
	{
		switch (Event.Type)
		{
		case E::Attack:
		case E::GenericFake: return FOpenStanceDrillMove::FromEvent(Event).ToKey();
		case E::GestureRejected: return TEXT("Rejected");
		case E::GestureExpired: return TEXT("Expired");
		case E::JumpPrimeExpired: return TEXT("JumpExpired");
		case E::GestureCancelled: return TEXT("Cancelled");
		case E::Defense: return TEXT("Defense");
		default: break;
		}
	}
	return TEXT("Nothing");
}

float FOpenStanceInputTake::GetSeconds() const
{
	float Seconds = 0.0f;
	for (const FOpenStanceInputTakeFrame& Frame : Frames)
	{
		Seconds += Frame.DeltaSeconds;
	}
	return Seconds;
}

FString FOpenStanceInputTake::ToText() const
{
	// %.9g writes a float that reads back bit for bit, %.17g a double (the stick): the replay sees exactly what the game saw.
	FString Text = TEXT("open-stance-take 1\n");
	Text += FString::Printf(TEXT("practitioner %s\n"), *Practitioner.Replace(TEXT("\n"), TEXT(" ")));
	Text += FString::Printf(TEXT("recorded %s\n"), *Recorded);
	Text += FString::Printf(TEXT("window %.9g\n"), WindowSeconds);
	Text += FString::Printf(TEXT("deadzone %.9g\n"), DeadZonePercent);
	Text += FString::Printf(TEXT("clock %.17g\n"), StartClock);
	Text += FString::Printf(TEXT("asked %s\n"), *Asked.ToKey());
	Text += FString::Printf(TEXT("read %s\n"), *ReadAtRecording);
	Text += FString::Printf(TEXT("frames %d\n"), Frames.Num());
	Text += TEXT("# seconds, right stick x, y, buttons RT RB LB LT Y, stance (R right lead, L left lead)\n");
	for (const FOpenStanceInputTakeFrame& Frame : Frames)
	{
		Text += FString::Printf(TEXT("%.9g %.17g %.17g %s %s\n"), Frame.DeltaSeconds, Frame.Input.RightStick.X, Frame.Input.RightStick.Y,
			*Buttons(Frame.Input), Frame.Stance == EOpenStanceStance::LeftLead ? TEXT("L") : TEXT("R"));
	}
	return Text;
}

bool FOpenStanceInputTake::FromText(const FString& Text, FOpenStanceInputTake& Out, FString* OutError)
{
	Out = FOpenStanceInputTake();
	auto Fail = [OutError](const FString& Why)
	{
		if (OutError)
		{
			*OutError = Why;
		}
		return false;
	};
	TArray<FString> Lines;
	Text.Replace(TEXT("\r"), TEXT("")).ParseIntoArrayLines(Lines, false);
	if (Lines.IsEmpty() || !Lines[0].StartsWith(TEXT("open-stance-take 1")))
	{
		return Fail(TEXT("not an Open Stance take (version 1)"));
	}
	int32 Expected = -1;
	bool bAsked = false;
	for (const FString& Line : Lines)
	{
		if (Line.IsEmpty() || Line.StartsWith(TEXT("#")) || Line.StartsWith(TEXT("open-stance-take")))
		{
			continue;
		}
		FString Key, Value;
		if (Expected < 0)
		{
			if (!Line.Split(TEXT(" "), &Key, &Value))
			{
				Key = Line;
			}
			if (Key == TEXT("practitioner")) { Out.Practitioner = Value; }
			else if (Key == TEXT("recorded")) { Out.Recorded = Value; }
			else if (Key == TEXT("window")) { Out.WindowSeconds = static_cast<float>(FCString::Atod(*Value)); }
			else if (Key == TEXT("deadzone")) { Out.DeadZonePercent = static_cast<float>(FCString::Atod(*Value)); }
			else if (Key == TEXT("clock")) { Out.StartClock = FCString::Atod(*Value); }
			else if (Key == TEXT("asked")) { bAsked = FOpenStanceDrillMove::FromKey(Value, Out.Asked); }
			else if (Key == TEXT("read")) { Out.ReadAtRecording = Value; }
			else if (Key == TEXT("frames")) { Expected = FCString::Atoi(*Value); }
			continue;
		}
		TArray<FString> Parts;
		Line.ParseIntoArrayWS(Parts);
		if (Parts.Num() != 5 || Parts[3].Len() != 5)
		{
			return Fail(FString::Printf(TEXT("bad frame line %d: %s"), Out.Frames.Num() + 1, *Line));
		}
		FOpenStanceInputTakeFrame& Frame = Out.Frames.AddDefaulted_GetRef();
		Frame.DeltaSeconds = static_cast<float>(FCString::Atod(*Parts[0]));
		Frame.Input.RightStick = FVector2D(FCString::Atod(*Parts[1]), FCString::Atod(*Parts[2]));
		Frame.Input.bRT = Parts[3][0] == TCHAR('1');
		Frame.Input.bRB = Parts[3][1] == TCHAR('1');
		Frame.Input.bLB = Parts[3][2] == TCHAR('1');
		Frame.Input.bLT = Parts[3][3] == TCHAR('1');
		Frame.Input.bY = Parts[3][4] == TCHAR('1');
		Frame.Stance = Parts[4] == TEXT("L") ? EOpenStanceStance::LeftLead : EOpenStanceStance::RightLead;
	}
	if (!bAsked)
	{
		return Fail(TEXT("no move asked for"));
	}
	if (Expected != Out.Frames.Num())
	{
		return Fail(FString::Printf(TEXT("%d frames, the header says %d"), Out.Frames.Num(), Expected));
	}
	return true;
}

bool FOpenStanceInputTake::Save(const FString& Path) const
{
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	return FFileHelper::SaveStringToFile(ToText(), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

bool FOpenStanceInputTake::Load(const FString& Path, FOpenStanceInputTake& Out, FString* OutError)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		if (OutError)
		{
			*OutError = TEXT("cannot read the file");
		}
		return false;
	}
	return FromText(Text, Out, OutError);
}

FString FOpenStanceInputTake::GetTakesDir()
{
	return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("Resources/InputRecordings")));
}

int32 FOpenStanceInputTake::CountVariants(EOpenStanceTechnique Technique)
{
	return FMath::Max(1, GesturesOf(Technique).Num());
}

FOpenStanceInputTake FOpenStanceInputTake::Synthesize(const FOpenStanceDrillMove& Move, EOpenStanceStance Stance, float WindowSeconds, int32 Variant)
{
	constexpr float FrameSeconds = 1.0f / 60.0f;
	FOpenStanceInputTake Take;
	Take.Practitioner = TEXT("synthetic");
	Take.WindowSeconds = WindowSeconds;
	Take.Asked = Move;

	FOpenStanceInputFrame Held;
	auto Add = [&Take, Stance, &Held](int32 Count, const FVector2D& Stick)
	{
		for (int32 Index = 0; Index < Count; ++Index)
		{
			FOpenStanceInputTakeFrame& Frame = Take.Frames.AddDefaulted_GetRef();
			Frame.DeltaSeconds = FrameSeconds;
			Frame.Input = Held;
			Frame.Input.RightStick = Stick;
			Frame.Stance = Stance;
		}
	};

	Add(6, FVector2D::ZeroVector);   // a settled stick
	if (Move.IsGenericFake())
	{
		Held.bLB = true;
		Add(8, FVector2D::ZeroVector);
		Held.bLB = false;
		Add(20, FVector2D::ZeroVector);
		Take.ReadAtRecording = Take.ReadNow();
		return Take;
	}
	if (Move.bJump)
	{
		Held.bY = true;   // a released tap of Y primes the jump (GDD 7.4)
		Add(4, FVector2D::ZeroVector);
		Held.bY = false;
		Add(4, FVector2D::ZeroVector);
	}
	Held.bRT = Move.LegRole == EOpenStanceLegRole::Back;
	Held.bRB = Move.Target == EOpenStanceTarget::Head && Move.Technique != EOpenStanceTechnique::Axe;
	Held.bLB = Move.bFake;
	Add(3, FVector2D::ZeroVector);   // the modifiers a moment ahead of the stick

	const TArray<FOpenStanceGestureDef> Defs = GesturesOf(Move.Technique);
	if (!Defs.IsEmpty())
	{
		const TArray<EOpenStanceStickDir> Dirs = Resolve(Defs[((Variant % Defs.Num()) + Defs.Num()) % Defs.Num()], Stance, Move.LegRole);
		// Each step is reached a little under half a window after the last, the pace of a practised thumb.
		const int32 Segment = FMath::Max(4, FMath::RoundToInt(0.45f * WindowSeconds / FrameSeconds));
		for (int32 Step = 0; Step < Dirs.Num(); ++Step)
		{
			const FVector2D To = DirVector(Dirs[Step]);
			if (Step == 0)
			{
				Add(1, To * 0.4);
				Add(Segment - 1, To);
				continue;
			}
			const FVector2D From = DirVector(Dirs[Step - 1]);
			if (FVector2D::DotProduct(From, To) < -0.5)
			{
				// Straight across through the centre, quickly: two frames inside the release, under the neutral grace.
				for (int32 Frame = 1; Frame <= 4; ++Frame)
				{
					Add(1, FMath::Lerp(From, To, Frame / 5.0));
				}
				Add(FMath::Max(1, Segment - 4), To);
			}
			else
			{
				// Round the rim, a quarter turn the shorter way.
				const double A0 = FMath::Atan2(From.Y, From.X);
				double A1 = FMath::Atan2(To.Y, To.X);
				A1 = A0 + FMath::UnwindRadians(A1 - A0);
				const int32 Sweep = FMath::Max(3, Segment - 2);
				for (int32 Frame = 1; Frame <= Sweep; ++Frame)
				{
					const double Angle = FMath::Lerp(A0, A1, static_cast<double>(Frame) / Sweep);
					Add(1, FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)));
				}
				Add(Segment - Sweep, To);
			}
		}
		Add(1, DirVector(Dirs.Last()) * 0.3);
	}
	Add(14, FVector2D::ZeroVector);   // back at rest, modifiers still down
	Held = FOpenStanceInputFrame();
	Add(12, FVector2D::ZeroVector);
	Take.ReadAtRecording = Take.ReadNow();
	return Take;
}
