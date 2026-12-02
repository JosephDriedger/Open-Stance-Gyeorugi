#include "Combat/OpenStanceCombatDebugSubsystem.h"
#include "Combat/OpenStanceCombatMachine.h"
#include "Combat/OpenStanceFighterState.h"
#include "Combat/OpenStanceHit.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenStanceHitReactionClipsTest, "OpenStance.Hit.ReactionClips", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FOpenStanceHitReactionClipsTest::RunTest(const FString& Parameters)
{
	// UOpenStanceCombatDebugSubsystem::ReactionClipName: the captured reaction a defender shows for each kind of contact.
	FOpenStanceFighterState Defender;
	Defender.Stance = EOpenStanceStance::RightLead;
	Defender.CombatState = EOpenStanceCombatState::HitReaction;
	const auto Name = [&Defender](EOpenStanceContactType Type, EOpenStanceBodyZone Zone, EOpenStanceReactionSeverity Severity,
		const FOpenStanceAttackRequest* Attack = nullptr, bool bChambered = false, bool bSpinning = false, EOpenStanceTechnique Technique = EOpenStanceTechnique::Roundhouse)
	{
		FOpenStanceContact Contact;
		Contact.Type = Type;
		Contact.Zone = Zone;
		Contact.Reaction = Severity;
		Contact.Technique = Technique;
		const TCHAR* Clip = UOpenStanceCombatDebugSubsystem::ReactionClipName(Contact, Defender, Attack, bChambered, bSpinning);
		return FString(Clip ? Clip : TEXT("none"));
	};
	using C = EOpenStanceContactType;
	using Z = EOpenStanceBodyZone;
	using R = EOpenStanceReactionSeverity;

	// Each area, by how hard it was hit.
	TestEqual(TEXT("a light head hit"), Name(C::Score, Z::Head, R::Minor), FString(TEXT("Hit_Minor_Head")));
	TestEqual(TEXT("a head hit"), Name(C::Score, Z::Head, R::Normal), FString(TEXT("Hit_Head")));
	TestEqual(TEXT("a heavy head hit staggers"), Name(C::Score, Z::Head, R::Heavy), FString(TEXT("Hit_Heavy_Head")));
	TestEqual(TEXT("a light body hit"), Name(C::Score, Z::Trunk, R::Minor), FString(TEXT("Hit_Minor_Trunk")));
	TestEqual(TEXT("a body hit"), Name(C::Score, Z::Trunk, R::Normal), FString(TEXT("Hit_Trunk")));
	TestEqual(TEXT("a heavy body hit staggers"), Name(C::Score, Z::Trunk, R::Heavy), FString(TEXT("Hit_Heavy_Trunk")));
	TestEqual(TEXT("below the belt"), Name(C::KickBelowBelt, Z::BelowBelt, R::Normal), FString(TEXT("Hit_Groin")));
	TestEqual(TEXT("a punch to the head (a foul)"), Name(C::PunchToHead, Z::Head, R::Normal), FString(TEXT("Hit_Minor_Head")));
	TestEqual(TEXT("a touch that does not score"), Name(C::WeakImpact, Z::Trunk, R::Normal), FString(TEXT("Hit_Minor_Trunk")));
	TestEqual(TEXT("a knockdown falls instead"), Name(C::Score, Z::Head, R::Knockdown), FString(TEXT("none")));

	// How the hit catches the defender.
	TestEqual(TEXT("caught chambering a kick"), Name(C::Score, Z::Trunk, R::Normal, nullptr, true), FString(TEXT("Hit_Chambered")));
	TestEqual(TEXT("knocked back off one leg"), Name(C::Score, Z::Trunk, R::Heavy, nullptr, true), FString(TEXT("Hit_Chambered_Back")));
	TestEqual(TEXT("caught mid-spin"), Name(C::Score, Z::Head, R::Normal, nullptr, false, true), FString(TEXT("Hit_DuringSpin")));

	// Blocks: the arm on the side the kick comes from. Right lead, a kick with the attacker's right leg arrives on the
	// defender's left: the rear arm. Their left leg arrives on the right, the lead arm.
	FOpenStanceAttackRequest Right;
	Right.Leg = EOpenStanceLegSide::Right;
	FOpenStanceAttackRequest Left;
	Left.Leg = EOpenStanceLegSide::Left;
	TestEqual(TEXT("a roundhouse to the head from the right leg"), Name(C::Blocked, Z::Head, R::Normal, &Right), FString(TEXT("Block_Head_Rear")));
	TestEqual(TEXT("from the left leg"), Name(C::Blocked, Z::Head, R::Normal, &Left), FString(TEXT("Block_Head_Lead")));
	TestEqual(TEXT("a body kick from the left leg"), Name(C::Blocked, Z::Trunk, R::Normal, &Left), FString(TEXT("Block_Body_Lead")));
	TestEqual(TEXT("a side kick meets the lead arm"), Name(C::Blocked, Z::Trunk, R::Normal, &Right, false, false, EOpenStanceTechnique::SideKick),
		FString(TEXT("Block_Body_Lead")));
	Defender.Stance = EOpenStanceStance::LeftLead;
	TestEqual(TEXT("left lead: the right leg's kick meets the lead arm"), Name(C::Blocked, Z::Head, R::Normal, &Right), FString(TEXT("Block_Head_Lead")));
	TestEqual(TEXT("a sway"), Name(C::Evaded, Z::Trunk, R::Normal), FString(TEXT("Evade_Sway")));
	return true;
}

#endif
