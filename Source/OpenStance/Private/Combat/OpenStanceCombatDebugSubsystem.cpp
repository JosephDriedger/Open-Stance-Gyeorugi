#include "Combat/OpenStanceCombatDebugSubsystem.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Audio/OpenStanceAudioMix.h"
#include "Combat/OpenStanceArenaMat.h"
#include "Combat/OpenStanceFighterAnimInstance.h"
#include "Combat/OpenStanceMatchGear.h"
#include "Combat/OpenStanceProtectorProfiles.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Combat/OpenStanceCameraPresets.h"
#include "Combat/OpenStanceCombatOverlay.h"
#include "Combat/OpenStanceCombatSettings.h"
#include "Combat/OpenStanceGreyboxProof.h"
#include "Combat/OpenStanceShowcaseMatch.h"
#include "DrawDebugHelpers.h"
#include "Engine/Canvas.h"
#include "Debug/DebugDrawService.h"
#include "Components/SceneComponent.h"
#include "Components/BoxComponent.h"
#include "Animation/AnimSequence.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "ContentStreaming.h"
#include "ShaderCompiler.h"
#include "EngineUtils.h"
#include "UObject/StrongObjectPtr.h"
#include "GameFramework/PlayerStart.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/GameViewportClient.h"
#include "Sound/SoundBase.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/DataTable.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "InputCoreTypes.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Kismet/GameplayStatics.h"
#include "Menu/OpenStanceMatchModel.h"
#include "Menu/OpenStanceCreatedFighter.h"
#include "Menu/OpenStanceMenuContent.h"
#include "Menu/OpenStanceMenuSubsystem.h"
#include "Menu/Screens/OpenStanceVersusScreen.h"
#include "Save/OpenStanceSaveSubsystem.h"
#include "Menu/OpenStanceUserSettings.h"
#include "AnimationRuntime.h"
#include "GroomAsset.h"
#include "GroomBindingAsset.h"
#include "GroomComponent.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Combat/OpenStanceArmPush.h"
#include "Engine/StaticMesh.h"

DEFINE_LOG_CATEGORY_STATIC(LogOpenStanceCombat, Log, All);

namespace
{
	constexpr float CombatDebugFixedStepSeconds = 1.0f / 60.0f;
	constexpr int32 InputLogLines = 8;

	// How fast the match camera catches up with its preset's pose (OpenStanceCameraPresets places it).
	constexpr float FollowCameraSpeed = 6.0f;
	const TCHAR* MoveTablePath = TEXT("/Game/Combat/DT_MoveData.DT_MoveData");
	const TCHAR* MenuMapName = TEXT("L_MainMenu");
	const TCHAR* InvertConfigSection = TEXT("OpenStance.Greybox");
	const TCHAR* InvertConfigKey = TEXT("InvertRightStickY");

#if !UE_BUILD_SHIPPING
	TAutoConsoleVariable<int32> CVarInvertRightStickY(TEXT("os.InvertRightStickY"), 0,
		TEXT("1 flips the right stick's Y axis before the greybox reads it, if the controller path reports up as negative. The View button toggles it and saves the choice."), ECVF_Default);

	TAutoConsoleVariable<int32> CVarFighterPieces(TEXT("os.FighterPieces"), 1,
		TEXT("1: a fighter whose pieces are built (Tools/Unreal/import_fighter_pieces.py) is spawned as the bare animated body with its ")
		TEXT("trousers, jacket, belt and gear as separate components; the garments and trunk protector are cloth that collides with ")
		TEXT("the real surfaces under them, and the arm solver is off. 0: the older split or merged match fighter."),
		ECVF_Default);

	// Off by default (2026-12-06): in every match guard the push lifted both elbows to shoulder height and shook the arms
	// (hands at 800-950 cm/s while holding a guard), with the shell's collision as the trigger (no flare with it off) and no
	// change from stiffer drives, no friction, a hull shell or upper arms not colliding. The anim solver
	// (os.PiecesArmRest) keeps the fists in front of the protector instead.
	// For checking techniques (Tools/Unreal/check_techniques.py): the match starts with the fighters this far apart instead
	// of on the 200 cm marks, so a thrown move can reach without the stick closing the distance first.
	TAutoConsoleVariable<float> CVarStartDistance(TEXT("os.StartDistance"), 0.0f,
		TEXT("Above 0: the next match (os.MatchMode restarts one) starts with the fighters this many cm apart instead of on the marks."));

	TAutoConsoleVariable<int32> CVarFighterArmPush(TEXT("os.FighterArmPush"), 0,
		TEXT("1: a fighter in pieces has its arms pushed off its trunk protector by physics (UOpenStanceArmPush: the arms are rigid ")
		TEXT("bodies driven to the clip, the protector's shell a collider on spine_04). 0: the arms play the clips, rested on ")
		TEXT("the protector by the anim solver (os.PiecesArmRest)."));

	// The clips put the guards' fists inside a protector (they were captured without one); the push alone could only lift
	// them out over its top, so every guard came out with the elbows up at shoulder height. The anim solver first rests the
	// fists in front of the build's protector (RestArmsOnProtector, its measured profile), and the push only settles contact.
	TAutoConsoleVariable<int32> CVarPiecesArmRest(TEXT("os.PiecesArmRest"), 1,
		TEXT("1: a fighter in pieces also gets its build's protector profile, so the anim solver puts the fists in front of the ")
		TEXT("protector before the arm push. 0: the push gets the clip's own arms."));

	/** Fighters whose arm push could not be turned on (assets missing): not tried again every tick. */
	TSet<TWeakObjectPtr<const USkeletalMeshComponent>> ArmPushFailed;

	/** Whether the fighter wears its protector as a piece of its own (Pieces/Gear). */
	bool FighterIsInPieces(const USkeletalMeshComponent* Body)
	{
		TArray<USkeletalMeshComponent*> Parts;
		if (AActor* Owner = Body ? Body->GetOwner() : nullptr)
		{
			Owner->GetComponents<USkeletalMeshComponent>(Parts);
		}
		return Parts.ContainsByPredicate([](const USkeletalMeshComponent* Part)
		{
			return Part->GetFName() == TEXT("FighterProtector") && Part->GetSkeletalMeshAsset()
				&& Part->GetSkeletalMeshAsset()->GetPathName().Contains(TEXT("/Pieces/Gear/"));
		});
	}

	/** The arm push on or off for a fighter in pieces: its build from the protector it wears (Pieces/Gear/<Build>/...). */
	FString SetPiecesArmPush(USkeletalMeshComponent* Body, bool bOn)
	{
		AActor* Owner = Body ? Body->GetOwner() : nullptr;
		if (!Owner)
		{
			return TEXT("no body");
		}
		if (!bOn || CVarFighterArmPush.GetValueOnGameThread() == 0)
		{
			UOpenStanceArmPush::DisableArmPush(Body);
			return TEXT("arm push off");
		}
		TArray<USkeletalMeshComponent*> Parts;
		Owner->GetComponents<USkeletalMeshComponent>(Parts);
		FString Build;
		for (const USkeletalMeshComponent* Part : Parts)
		{
			const USkeletalMesh* Mesh = Part->GetSkeletalMeshAsset();
			const FString Path = Mesh ? Mesh->GetPathName() : FString();
			const int32 At = Path.Find(TEXT("/Pieces/Gear/"));
			if (Part->GetFName() == TEXT("FighterProtector") && At != INDEX_NONE)
			{
				Path.Mid(At + 13).Split(TEXT("/"), &Build, nullptr);
			}
		}
		if (Build.IsEmpty())
		{
			return TEXT("arm push: no protector in pieces");
		}
		const FString Folder = FString::Printf(TEXT("/Game/Characters/Fighters/Pieces/Gear/%s/"), *Build);
		UStaticMesh* Shell = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("%sSM_Gear_%s_ProtectorShell.SM_Gear_%s_ProtectorShell"), *Folder, *Build, *Build),
			nullptr, LOAD_NoWarn | LOAD_Quiet);
		UPhysicsAsset* Arms = LoadObject<UPhysicsAsset>(nullptr, *FString::Printf(TEXT("%sPA_Gear_%s_ArmBodies.PA_Gear_%s_ArmBodies"), *Folder, *Build, *Build),
			nullptr, LOAD_NoWarn | LOAD_Quiet);
		return UOpenStanceArmPush::EnableArmPush(Body, Shell, Arms, 1.0f);
	}
	TAutoConsoleVariable<int32> CVarGreyboxAutoStart(TEXT("os.GreyboxAutoStart"), 1,
		TEXT("1 starts the greybox when Play begins on any map except the main menu, so no console command is needed; 0 leaves it to os.Greybox."), ECVF_Default);

	TAutoConsoleVariable<int32> CVarGuardArmLayer(TEXT("os.GuardArmLayer"), 1,
		TEXT("1: kicks and footwork keep the guard's arms (default); 0: they show their own captured arms, for comparison"), ECVF_Default);

	TAutoConsoleVariable<int32> CVarReferee(TEXT("os.Referee"), -1,
		TEXT("-1 picks the match's referee at random (GDD 11.2); 0-5 puts that one on the mat (Bo, Jorge, Kelvin, Omari, Vivian, Walter). Takes effect when a match starts."), ECVF_Default);
#endif

	// Shown on every build, so a demo can switch between the character fighters and the shapes.
	TAutoConsoleVariable<int32> CVarGreyboxFighterMesh(TEXT("os.GreyboxFighterMesh"), 1,
		TEXT("1 shows the greybox fighters as characters playing the technique animations (placeholders until mocap); 0 shows the shape fighters. Takes effect when the greybox starts."), ECVF_Default);

	// The character the greybox fighters wear: the production Medium body, its head and the Medium gear.
	const TCHAR* FighterBodyPath = TEXT("/Game/Characters/Fighters/Export/MH_FighterBase_Body.MH_FighterBase_Body");
	const TCHAR* FighterHeadPath = TEXT("/Game/Characters/Fighters/Export/MH_FighterBase_Head.MH_FighterBase_Head");
	const TCHAR* FighterGearFolder = TEXT("/Game/Characters/Fighters/Gear/Medium");
	const TCHAR* FighterGearParts[] = { TEXT("Jacket"), TEXT("Pants"), TEXT("Belt"), TEXT("Protector"), TEXT("Helmet"), TEXT("Gloves"), TEXT("FootGuards") };
	const TCHAR* TeamGearMaterials[2] = { TEXT("/Game/Characters/Fighters/Gear/Clean/MI_FighterGear_Chung.MI_FighterGear_Chung"),
		TEXT("/Game/Characters/Fighters/Gear/Clean/MI_FighterGear_Hong.MI_FighterGear_Hong") };
	const TCHAR* StanceAnimationPath = TEXT("/Game/Animation/Moves/Placeholder/AS_Placeholder_Stance.AS_Placeholder_Stance");

	// The captured guard clips (Tools/Mocap/prepare_guard_takes.py, retarget_guard_takes.py, Tools/Unreal/import_mocap_clip.py),
	// recorded right lead; each has a _Mirror copy beside it for left lead. Indexed like EOpenStanceGuard.
	const TCHAR* GuardLoopNames[4] = { TEXT("Guard_High"), TEXT("Guard_Cross"), TEXT("Guard_Mixed"), TEXT("Guard_Low") };
	const TCHAR* MocapFolder = TEXT("/Game/Animation/Mocap");

	UAnimSequenceBase* LoadMocapClip(const TCHAR* Name)
	{
		return LoadObject<UAnimSequenceBase>(nullptr, *FString::Printf(TEXT("%s/AS_Mocap_%s.AS_Mocap_%s"), MocapFolder, Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	// Crossfade times (seconds) for the fighter body (UOpenStanceFighterAnimInstance).
	constexpr float BlendIntoTechnique = 0.10f;
	constexpr float BlendOutOfTechnique = 0.20f;
	// A defence held with LT (but the high block, which comes up in the fighter's own time) is fully up this long after LT.
	constexpr float DefenseRaiseSeconds = 0.25f;
	constexpr float BlendGuardChange = 0.25f;      // a change with no captured clip: about the simulation's 0.15-0.25 s
	constexpr float BlendStance = 0.20f;           // stance switch (the mirror clip) and flat-footed <-> guard

	// The captured changes are cut with 0.3 s held either side of the hands moving (prepare_guard_takes.py): the game starts
	// a little into that lead-in, so the hands answer the press at once, and leaves the settle to the blend into the loop.
	constexpr float GuardChangeLeadIn = 0.22f;
	constexpr float GuardChangeSettle = 0.15f;

	// The other captured clips (Tools/Mocap/prepare_takes.py, Resources/Mocap/Session_2026-11-23/Prepared/prepared_takes.json).
	// Times are seconds from the clip's start: the one-shots are cut 0.5 s before their event (the step, the switch) and
	// held 0.8 s after it; the travel loops' speeds are what the performer travelled.
	// The captured hit reactions, blocks, covers and evades (Session 2026-11-23, HIT-xx and DEF-xx), all recorded right lead
	// and in place. Start is where the game starts the clip: just before the head first moves for a hit (the contact), a
	// little before the arms are fully up for a block (they are already up when the kick arrives), and the first move for a
	// held defence. Peak is where a held defence holds (the cover or the check at its fullest; < 0: played through). End is
	// where the body has settled back into the guard. Measured from Saved/Logs/mocap_takes_poses.
	struct FReactionClipInfo
	{
		const TCHAR* Name;
		float Start;
		float Peak;
		float End;
		// A held defence whose clip goes on past the pose it holds: where its way back down passes that pose again. Released,
		// it plays out from there (< 0: on from where it held).
		float Resume = -1.0f;
	};
	const FReactionClipInfo ReactionClipInfo[] = {
		{ TEXT("Hit_Minor_Trunk"), 0.49f, -1.0f, 1.10f },
		{ TEXT("Hit_Minor_Head"), 0.56f, -1.0f, 1.29f },
		{ TEXT("Hit_Trunk"), 0.48f, -1.0f, 1.56f },
		{ TEXT("Hit_Head"), 0.52f, -1.0f, 1.67f },
		{ TEXT("Hit_Heavy_Trunk"), 0.23f, -1.0f, 2.08f },
		{ TEXT("Hit_Heavy_Head"), 0.32f, -1.0f, 2.02f },
		{ TEXT("Hit_Groin"), 0.47f, -1.0f, 2.67f },
		{ TEXT("Hit_Chambered"), 0.09f, -1.0f, 2.10f },
		{ TEXT("Hit_Chambered_Back"), 0.13f, -1.0f, 2.12f },
		{ TEXT("Hit_DuringSpin"), 0.39f, -1.0f, 1.80f },
		{ TEXT("Block_Body_Lead"), 0.64f, -1.0f, 1.82f },
		{ TEXT("Block_Body_Rear"), 0.63f, -1.0f, 1.87f },
		{ TEXT("Block_Head_Lead"), 0.66f, -1.0f, 1.95f },
		{ TEXT("Block_Head_Rear"), 0.82f, -1.0f, 2.08f },
		{ TEXT("Evade_Sway"), 0.52f, -1.0f, 1.50f },
	};
	// The defences held with LT (GDD 8.8), from their first move to their peak, held there while LT is, then played out.
	// The closed guard closes the arms over the body (GDD 8.8: it blocks punches and body kicks). The shot list's double-arm
	// cover (DEF-05) is a head cover: at its fullest (0.79 s) both gloves are 10-15 cm above the head, and held there LT
	// put the arms over the head. On the way up and again on the way down it passes the closed guard: at 0.68 s and 1.35 s
	// the gloves are at the chin and the elbows on the protector. LT holds that and, released, plays out from 1.35 s.
	const FReactionClipInfo DefenseClipInfo[] = {
		{ TEXT("Cover_Double"), 0.07f, 0.68f, 2.38f, 1.35f },   // ClosedGuard
		{ TEXT("Block_Head_Lead"), 0.02f, 0.78f, 1.95f },  // HighBlock
		{ TEXT("LegCheck"), 0.03f, 1.01f, 2.33f },         // LegCheck
		{ TEXT("Evade_Sway"), 0.52f, -1.0f, 1.50f },       // Sway: played through
	};

	const FReactionClipInfo* FindReactionInfo(const TCHAR* Name)
	{
		for (const FReactionClipInfo& Info : ReactionClipInfo)
		{
			if (FCString::Strcmp(Info.Name, Name) == 0)
			{
				return &Info;
			}
		}
		return nullptr;
	}

	struct FMotionClipInfo
	{
		const TCHAR* Name;
		float EventStart;
		float EventEnd;
		float SpeedCmPerSec;
	};
	const FMotionClipInfo MotionClipInfo[] = {
		{ TEXT("Charyeot"), 0.0f, 0.0f, 0.0f },
		{ TEXT("Bow"), 0.5f, 1.008f, 0.0f },
		{ TEXT("Joonbi"), 0.0f, 0.0f, 0.0f },
		{ TEXT("Joonbi_ToGuard"), 0.5f, 1.283f, 0.0f },
		{ TEXT("StanceSwitch"), 0.5f, 0.833f, 0.0f },
		{ TEXT("Step_Forward"), 0.5f, 1.025f, 0.0f },
		{ TEXT("Step_Back"), 0.5f, 1.133f, 0.0f },
		{ TEXT("SideStep_Left"), 0.5f, 1.333f, 0.0f },
		{ TEXT("SideStep_Right"), 0.5f, 1.967f, 0.0f },
		{ TEXT("Advance"), 0.0f, 0.0f, 67.1f },
		{ TEXT("Retreat"), 0.0f, 0.0f, 62.7f },
		{ TEXT("Strafe_Left"), 0.0f, 0.0f, 63.6f },
		{ TEXT("Strafe_Right"), 0.0f, 0.0f, 71.3f },
		{ TEXT("GuardChange_CrossToLow"), 0.0f, 0.0f, 0.0f },
		{ TEXT("GuardChange_HighToCross"), 0.0f, 0.0f, 0.0f },
		{ TEXT("GuardChange_CrossToHigh"), 0.0f, 0.0f, 0.0f },
		{ TEXT("GuardChange_LowToMixed"), 0.0f, 0.0f, 0.0f },
		{ TEXT("GuardChange_MixedToLow"), 0.0f, 0.0f, 0.0f },
	};

	const FMotionClipInfo* FindMotionInfo(const UAnimSequenceBase* Clip)
	{
		if (!Clip)
		{
			return nullptr;
		}
		const FString Name = Clip->GetName();
		for (const FMotionClipInfo& Info : MotionClipInfo)
		{
			if (Name == FString(TEXT("AS_Mocap_")) + Info.Name)
			{
				return &Info;
			}
		}
		return nullptr;
	}

	constexpr float BlendIntoTravel = 0.15f;
	constexpr float BlendCeremony = 0.30f;
	constexpr float TravelMinSpeed = 25.0f;   // cm/s: slower than this is standing (the bounce)

	/**
	 * The match fighter for a roster fighter and side: the suite body in the layered dobok with its sparring gear in the
	 * side's colour (Tools/Blender/build_match_fighters.sh, Tools/Unreal/import_match_fighters.py), on the rig the
	 * placeholder clips are authored on, so the techniques play on it without stretching the body out of the gear.
	 */
	FString MatchFighterPath(const FString& PortraitKey, int32 Side)
	{
		const FString Name = FString::Printf(TEXT("SK_Match_%s_%s"), *PortraitKey, Side == 0 ? TEXT("Chung") : TEXT("Hong"));
		return FString::Printf(TEXT("/Game/Characters/Fighters/Match/%s/%s.%s"), *Name.RightChop(9), *Name, *Name);
	}

	/** The match build a fighter is made on (OpenStanceMatchGear::BuildKey). */
	FString MatchBuildKey(const FOpenStanceFighterProfile& Fighter)
	{
		return OpenStanceMatchGear::BuildKey(Fighter.BodyType, Fighter.Sex);
	}

	/**
	 * The mirrored copy of a placeholder clip (<clip>_Mirror beside it: left leg and right lead), or null. Playing it
	 * replaces scaling the fighter by -1, which turned the gear's faces inside out (it read as see-through from behind).
	 */
	UAnimSequenceBase* MirrorClip(UAnimSequenceBase* Clip)
	{
		// Held strongly: a weakly held mirror was garbage-collected between uses, the lookup then answered "no mirror",
		// and the fighter fell back to the -1 scale, which flips the stance at once, unblended (the first frames of every
		// step after a collection showed the legs swapped).
		static TMap<TWeakObjectPtr<UAnimSequenceBase>, TStrongObjectPtr<UAnimSequenceBase>> Mirrors;
		if (!Clip)
		{
			return nullptr;
		}
		if (const TStrongObjectPtr<UAnimSequenceBase>* Found = Mirrors.Find(Clip))
		{
			if (Found->IsValid())
			{
				return Found->Get();
			}
		}
		const FString Package = Clip->GetOutermost()->GetName() + TEXT("_Mirror");
		const FString Name = Clip->GetName() + TEXT("_Mirror");
		UAnimSequenceBase* Mirror = LoadObject<UAnimSequenceBase>(nullptr, *(Package + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (Mirror)
		{
			Mirrors.Add(Clip, TStrongObjectPtr<UAnimSequenceBase>(Mirror));
		}
		return Mirror;
	}

	/** The animation a montage plays (its first segment), so the greybox can scrub it frame by frame. */
	UAnimSequenceBase* MontageClip(UAnimMontage* Montage)
	{
		if (!Montage || Montage->SlotAnimTracks.Num() == 0 || Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() == 0)
		{
			return nullptr;
		}
		return Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0].GetAnimReference();
	}

	struct FPadButton
	{
		FKey Key;
		const TCHAR* Name;
	};

	// Built on use: FKey statics are not safe to read from another file's static initializers.
	TArray<FPadButton> GetPadButtons()
	{
		return {
			{ EKeys::Gamepad_FaceButton_Bottom, TEXT("A") }, { EKeys::Gamepad_FaceButton_Right, TEXT("B") },
			{ EKeys::Gamepad_FaceButton_Left, TEXT("X") }, { EKeys::Gamepad_FaceButton_Top, TEXT("Y") },
			{ EKeys::Gamepad_LeftShoulder, TEXT("LB") }, { EKeys::Gamepad_RightShoulder, TEXT("RB") },
			{ EKeys::Gamepad_LeftTrigger, TEXT("LT") }, { EKeys::Gamepad_RightTrigger, TEXT("RT") },
			{ EKeys::Gamepad_LeftThumbstick, TEXT("L3") }, { EKeys::Gamepad_RightThumbstick, TEXT("R3") },
			{ EKeys::Gamepad_DPad_Up, TEXT("D-pad Up") }, { EKeys::Gamepad_DPad_Down, TEXT("D-pad Down") },
			{ EKeys::Gamepad_DPad_Left, TEXT("D-pad Left") }, { EKeys::Gamepad_DPad_Right, TEXT("D-pad Right") },
			{ EKeys::Gamepad_Special_Right, TEXT("Menu") }, { EKeys::Gamepad_Special_Left, TEXT("View") }
		};
	}
}

bool UOpenStanceCombatDebugSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->IsGameWorld());
}

void UOpenStanceCombatDebugSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	DebugDrawHandle = UDebugDrawService::Register(TEXT("Game"), FDebugDrawDelegate::CreateUObject(this, &UOpenStanceCombatDebugSubsystem::DrawOverlay));
#if !UE_BUILD_SHIPPING
	// The View button's saved choice (HandleInvertToggle) outlives the session; the config path is per user and not in Git.
	bool bSavedInvert = false;
	if (GConfig && GConfig->GetBool(InvertConfigSection, InvertConfigKey, bSavedInvert, GGameUserSettingsIni) && bSavedInvert)
	{
		CVarInvertRightStickY->Set(1, ECVF_SetByConsole);
	}
#endif
}

void UOpenStanceCombatDebugSubsystem::Deinitialize()
{
	if (UOpenStanceMenuSubsystem* Menu = GetMenu())
	{
		Menu->OnMatchRequested.RemoveDynamic(this, &UOpenStanceCombatDebugSubsystem::HandleMatchRequested);
		Menu->OnLeaveMatch.Remove(LeaveMatchHandle);
	}
	if (DeviceConnectionHandle.IsValid())
	{
		IPlatformInputDeviceMapper::Get().GetOnInputDeviceConnectionChange().Remove(DeviceConnectionHandle);
		DeviceConnectionHandle.Reset();
	}
	// Leaving an arena where player 1's local player read another controller (the official's, or player 2's in their own
	// Tournament pairing): the menu in the next level is controller 0's again.
	if (const UGameInstance* GameInstance = GetWorld() ? GetWorld()->GetGameInstance() : nullptr)
	{
		ULocalPlayer* First = GameInstance->GetFirstGamePlayer();
		if (bGreybox && First && First->GetControllerId() != 0)
		{
			First->SetControllerId(0);
		}
	}
	DestroyBodies();
	UDebugDrawService::Unregister(DebugDrawHandle);
	Super::Deinitialize();
}

void UOpenStanceCombatDebugSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	// The menu raises a match when one is chosen and again when the pause menu restarts it, and tells us when the player
	// goes back to the main menu. This is how the menu levels and the arenas hand over to each other.
	if (UOpenStanceMenuSubsystem* Menu = GetMenu())
	{
		if (!Menu->OnMatchRequested.IsAlreadyBound(this, &UOpenStanceCombatDebugSubsystem::HandleMatchRequested))
		{
			Menu->OnMatchRequested.AddDynamic(this, &UOpenStanceCombatDebugSubsystem::HandleMatchRequested);
		}
		LeaveMatchHandle = Menu->OnLeaveMatch.AddUObject(this, &UOpenStanceCombatDebugSubsystem::HandleLeaveMatch);
	}
#if !UE_BUILD_SHIPPING
	// Started from the first tick, not here: possessing the default pawn would take the view back from the greybox camera.
	bAutoStartPending = CVarGreyboxAutoStart.GetValueOnGameThread() != 0 && UWorld::RemovePIEPrefix(InWorld.GetMapName()) != MenuMapName;
#endif
}

TStatId UOpenStanceCombatDebugSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UOpenStanceCombatDebugSubsystem, STATGROUP_Tickables);
}

const UDataTable* UOpenStanceCombatDebugSubsystem::GetMoveTable()
{
	if (!MoveTable)
	{
		// The reviewed table when it exists in the project, the built-in Milestone 1 moves otherwise.
		MoveTable = Cast<UDataTable>(FSoftObjectPath(MoveTablePath).TryLoad());
		if (!MoveTable || MoveTable->RowStruct != FOpenStanceMoveRow::StaticStruct())
		{
			MoveTable = FOpenStanceMoveData::CreateSeedTable(this);
		}
	}
	return MoveTable;
}

FVector UOpenStanceCombatDebugSubsystem::ToWorld(const FVector2D& Position, float Z) const
{
	return Origin + FVector(Position.X, Position.Y, Z);
}

void UOpenStanceCombatDebugSubsystem::SetGreyboxActive(bool bActive)
{
	bGreybox = bActive;
	UWorld* World = GetWorld();
	if (!bActive)
	{
		if (Camera)
		{
			Camera->Destroy();
			Camera = nullptr;
		}
		if (CameraTwo)
		{
			CameraTwo->Destroy();
			CameraTwo = nullptr;
		}
		DestroyBodies();
		SetDefaultPawnHidden(false);
		bModelLinked = false;
		bPlayingProof = false;
		bShowcase = false;
		ProofCaption.Reset();
		RemovePlayerTwo();
		RemoveFighterPads();
		bTwoPlayers = false;
		bRefereeMode = bSpectatorMode = bFighterPads = false;
		Sim.bRefereeCalls = false;
		return;
	}

	// The overlay is what shows which move the Skill Stick produced, so starting the greybox turns it on.
	bCombatDebug = true;

	// The side chosen on Side Select: the controller drives that fighter and the other side is idle (or blocking, os.AIMode).
	// os.PlayProof starts the match the way the scripted proof does: Chung is the player, Hong idle, the proof's distance
	// and default Skill Stick settings, so the recorded input plays out exactly as it did when it was checked.
	if (bPlayingProof)
	{
		PlayerIndex = 0;
		ProofFrame = 0;
		ProofCaption.Reset();
	}
	else if (const UOpenStanceMenuSubsystem* Menu = GetMenu())
	{
		PlayerIndex = Menu->GetSession().PlayerSide == EOpenStanceSide::Hong ? 1 : 0;
	}
	else
	{
		PlayerIndex = 0;
	}
	Sim.SetMoveTable(GetMoveTable());
	// A real match runs WT rules (GDD 8.2): opening ceremony, best of three, 1:00 breaks. The proof plays one round from
	// the first step, as it was recorded.
	if (bPlayingProof)
	{
		FOpenStanceGreyboxProof::UseProofRules(Sim);
		if (bShowcase)
		{
			Sim.RoundRules.CeremonySeconds = FOpenStanceRoundTuning().CeremonySeconds;   // the showcase opens with the ceremony
			if (ShowcaseMatch.IsValid())
			{
				FOpenStanceShowcaseMatch::UseShowcaseRules(Sim);
			}
		}
	}
	else
	{
		// The setup screen's rules (GDD 8.2): ruleset, rounds, round length and point gap; Equal Terms is always on here.
		const UOpenStanceMenuSubsystem* SetupMenu = GetMenu();
		Sim.ApplyChoices(SetupMenu ? SetupMenu->BuildMatchSetup().Choices : TMap<FName, FString>());
		Sim.StaminaRules = UOpenStanceCombatSettings::GetStamina();
		Sim.bEqualTerms = true;
	}
	// 1P vs 2P: player 2's pad drives the other side; otherwise the AI stand-in does.
	// os.PlayShowcase split plays the showcase the same way, so the split screen can be recorded.
	bTwoPlayers = ((!bPlayingProof && IsTwoPlayerMatch()) || (bShowcase && bShowcaseSplit)) && GetPlayerTwo(true) != nullptr;
	if (!bTwoPlayers)
	{
		RemovePlayerTwo();
	}
	// Referee Mode and Spectator Mode (GDD 3.5): the first controller officiates or watches with a full-screen camera; the
	// fighters are played on the controllers chosen on the Versus screen, or by the AI (SetUpAIFighters).
	{
		const UOpenStanceMenuSubsystem* ModeMenu = bPlayingProof ? nullptr : GetMenu();
		const EOpenStanceMatchMode Mode = ModeMenu ? ModeMenu->GetSession().Mode : EOpenStanceMatchMode::Sparring;
		bRefereeMode = Mode == EOpenStanceMatchMode::Referee;
		bSpectatorMode = Mode == EOpenStanceMatchMode::Spectator;
		const TMap<FName, FString> ModeChoices = ModeMenu ? ModeMenu->BuildMatchSetup().Choices : TMap<FName, FString>();
		const FString* CameraChoice = ModeChoices.Find(TEXT("Camera"));
		// Which controller officiates and which play Chung and Hong, as chosen on the Versus screen (the pad left in the
		// middle officiates); a fighter with no controller stands.
		const OpenStanceVersus::FPadAssignment Pads = ModeMenu ? OpenStanceVersus::GetPadAssignment(ModeMenu->GetSession()) : OpenStanceVersus::FPadAssignment();
		FighterPadIds[0] = Pads.Chung;
		FighterPadIds[1] = Pads.Hong;
		bFighterPads = (bRefereeMode || bSpectatorMode) && (Pads.Chung != INDEX_NONE || Pads.Hong != INDEX_NONE);
		RefereeCameraMode = !bRefereeMode || !CameraChoice ? 0 : CameraChoice->StartsWith(TEXT("Third")) ? 1 : CameraChoice->StartsWith(TEXT("Side")) ? 2 : 0;
		ShownViewerView.Reset();
		ViewerCamera = bSpectatorMode && CameraChoice ? FMath::Max(0, GetSpectatorCameraNames().IndexOfByKey(*CameraChoice)) : 0;
		ViewerZoom = 1.0f;
		ViewerOrbitDeg = 0.0f;
		bViewerFlip = false;
		bViewerPrompts = true;
		RefereeSelected = 0;
		bReasonWheelOpen = false;
		ReasonIndex = 0;
		LastRefereeCall.Reset();
		PrevViewer = FOpenStanceFighterControls();
		RemoveFighterPads();
		if (bRefereeMode || bSpectatorMode)
		{
			bTwoPlayers = false;
			RemovePlayerTwo();
			PlayerIndex = 0;
			// The official is the first local player (the full-screen view and the menu), moved to their controller
			// before the fighters' pads join, so no two players ever share a controller.
			if (ULocalPlayer* First = World->GetFirstLocalPlayerFromController())
			{
				if (First->GetControllerId() != Pads.Official)
				{
					First->SetControllerId(Pads.Official);
				}
			}
			GetFighterPad(0, true);
			GetFighterPad(1, true);
		}
		else if (ModeMenu && !bTwoPlayers)
		{
			// A Tournament pairing player 2 fights alone against the AI: the first local player reads player 2's controller
			// (RemoveFighterPads gives the menu back controller 0).
			const int32 SoloPad = ModeMenu->BuildMatchSetup().PlayerPad;
			ULocalPlayer* First = World->GetFirstLocalPlayerFromController();
			if (SoloPad > 0 && First && First->GetControllerId() != SoloPad)
			{
				First->SetControllerId(SoloPad);
			}
		}
		Sim.bRefereeCalls = bRefereeMode;
	}
	if (!DeviceConnectionHandle.IsValid())
	{
		DeviceConnectionHandle = IPlatformInputDeviceMapper::Get().GetOnInputDeviceConnectionChange().AddUObject(this, &UOpenStanceCombatDebugSubsystem::HandleInputDeviceConnection);
	}
	// Each fighter scores on its own build's chest protector and stands at that build's height (the match bodies'
	// measured shells, OpenStanceProtectorProfiles), the same build BuildBodies shows.
	{
		// A Career bout is not under Equal Terms (GDD 5.6): the created fighter brings its own ratings, for the attributes the
		// match simulation uses; its opponent fights at the Equal Terms value of 70.
		const UOpenStanceMenuSubsystem* CareerMenu = bPlayingProof || bShowcase ? nullptr : GetMenu();
		const UOpenStanceSaveSubsystem* Saves = UOpenStanceSaveSubsystem::Get(this);
		const UOpenStanceCareerSave* Career = CareerMenu && CareerMenu->GetSession().Mode == EOpenStanceMatchMode::Career && Saves ? Saves->GetCareer() : nullptr;
		if (Career)
		{
			Sim.bEqualTerms = false;
		}
		for (int32 Fighter = 0; Fighter < 2; ++Fighter)
		{
			FOpenStanceFighterProfile Profile;
			FString Key;
			const FOpenStanceFighterAppearance* Look = nullptr;
			const bool bResolved = ResolveFighter(Fighter, Profile, Key, Look);
			Sim.Fighters[Fighter].Protector = bResolved ? OpenStanceProtectorProfiles::Find(MatchBuildKey(Profile)) : nullptr;
			// The created fighter starts in its own lead leg and guard (GDD 10.1 Defaults); premade fighters in right lead, high guard.
			Sim.Fighters[Fighter].StartStance = bResolved && Look ? Look->LeadLeg : EOpenStanceStance::RightLead;
			Sim.Fighters[Fighter].StartGuard = bResolved && Look ? Look->StartingGuard : EOpenStanceGuard::High;
			const FOpenStanceAttributeSet Ratings = Career && Look ? Career->GetRatings() : FOpenStanceAttributeSet();
			const auto Rating = [&Ratings, Career, Look](EOpenStanceAttribute Attribute) { return Career && Look ? Ratings[Attribute] : 70; };
			Sim.Fighters[Fighter].PowerAttribute = Rating(EOpenStanceAttribute::Power);
			Sim.Fighters[Fighter].FlexibilityAttribute = Rating(EOpenStanceAttribute::Flexibility);
			Sim.Fighters[Fighter].ComposureAttribute = Rating(EOpenStanceAttribute::Composure);
			Sim.Fighters[Fighter].StaminaAttribute = Rating(EOpenStanceAttribute::Stamina);
			Sim.Fighters[Fighter].RecoveryAttribute = Rating(EOpenStanceAttribute::Recovery);
		}
	}
	SetUpAIFighters();
	Sim.StartMatch(bShowcase ? 300.0f : bPlayingProof ? FOpenStanceGreyboxProof::StartDistanceCm
		: CVarStartDistance.GetValueOnGameThread() > 0.0f ? CVarStartDistance.GetValueOnGameThread() : 200.0f);
	UE_CLOG(bShowcase, LogOpenStanceCombat, Display, TEXT("Showcase fighters: Chung %s %.0f cm, Hong %s %.0f cm"),
		Sim.Fighters[0].Protector ? Sim.Fighters[0].Protector->Build : TEXT("-"), Sim.Fighters[0].Motion.HeightCm,
		Sim.Fighters[1].Protector ? Sim.Fighters[1].Protector->Build : TEXT("-"), Sim.Fighters[1].Motion.HeightCm);
	Director.Reset(Sim);
	// A referee picked at random for each match (GDD 11.2).
	Referee.Reset(Sim, PlayerIndex, FMath::Rand());
#if !UE_BUILD_SHIPPING
	if (CVarReferee.GetValueOnGameThread() >= 0)
	{
		Referee.SetRefereeIndex(CVarReferee.GetValueOnGameThread());
	}
#endif
	Referee.SetPlayerControl(bRefereeMode);
	Referee.SetPlayerInput(FVector2D::ZeroVector, 0.0f);

	// The Skill Stick follows the Options screen: the dead zone and the input window, 0.20 to 0.40 s (GDD 7.8).
	if (const UOpenStanceUserSettings* Settings = bPlayingProof ? nullptr : UOpenStanceUserSettings::Get())
	{
		Sim.Fighters[PlayerIndex].Recognizer.Config = FOpenStanceSkillStickConfig::FromSettings(Settings->SkillStickDeadZone, Settings->StickInputWindow);
	}
	else if (bPlayingProof)
	{
		for (FOpenStanceFighterSim& Fighter : Sim.Fighters)
		{
			Fighter.Recognizer.Config = FOpenStanceSkillStickConfig();
		}
	}
	Accumulator = 0.0f;
	PrintedInputEvents = 0;

	// The mat plane: the floor where the player spawned, inside the level, not under the world origin.
	Origin = FindArenaOrigin();

	// The camera follows the controlling fighter with the Match preset (OpenStanceCameraPresets): behind and out to the
	// side, looking at the point between the fighters, so the opponent stays in frame and the sticks match the screen.
	// UpdateCamera keeps it there every tick; os.CameraPreset previews the replay angles.
	if (APlayerController* Controller = World->GetFirstPlayerController())
	{
		BuildBodies();
		BuildReferee();
		SetDefaultPawnHidden(true);
		FVector Position;
		FRotator Rotation;
		GetFollowCameraPose(Position, Rotation);
		Camera = World->SpawnActor<ACameraActor>(Position, Rotation);
		Camera->FindComponentByClass<UCameraComponent>()->SetFieldOfView(GetCameraPreset().FieldOfViewDeg);
		// A camera actor holds 16:9 by default, which letterboxes each 8:9 half of the split screen: fill the view instead.
		Camera->FindComponentByClass<UCameraComponent>()->SetConstraintAspectRatio(false);
		FreeCameraPosition = Position;
		FreeCameraRotation = Rotation;
		Controller->SetViewTargetWithBlend(Camera);

		// Split screen: each half is 8:9, and player 2 gets a camera of their own behind their fighter.
		const float Aspect = bTwoPlayers ? 8.0f / 9.0f : 16.0f / 9.0f;
		Director.Tuning.AspectRatio = DirectorTwo.Tuning.AspectRatio = Aspect;
		Director.Tuning.MaxFieldOfViewDeg = DirectorTwo.Tuning.MaxFieldOfViewDeg = bTwoPlayers ? 95.0f : 80.0f;
		if (CameraTwo)
		{
			CameraTwo->Destroy();
			CameraTwo = nullptr;
		}
		if (bTwoPlayers)
		{
			DirectorTwo.Reset(Sim);
			CameraTwo = World->SpawnActor<ACameraActor>(Position, Rotation);
			CameraTwo->FindComponentByClass<UCameraComponent>()->SetConstraintAspectRatio(false);
			if (APlayerController* Two = GetPlayerTwo(false))
			{
				Two->SetViewTarget(CameraTwo);
			}
		}
		LinkMatchModel();

		// With the match HUD showing the side bars sit lower, under its name plates and stamina; they stay off in a normal
		// match (os.CombatDebug 1 brings them back) and on for os.PlayProof, which shows what every input resolved to.
		if (bModelLinked)
		{
			bCombatDebug = bPlayingProof;
		}
	}
}

namespace
{
	// The parts of a greybox fighter, in the order they are stored per fighter.
	enum EBodyPart : int32
	{
		PartTorso, PartHead, PartBelt, PartLegLeft, PartLegRight, PartFootLeft, PartFootRight,
		PartArmLeft, PartArmRight, PartFistLeft, PartFistRight, BodyPartCount
	};

	enum class EBodyShape : uint8 { Cube, Sphere, Cylinder };

	EBodyShape ShapeOf(int32 Part)
	{
		switch (Part)
		{
		case PartTorso: case PartBelt: return EBodyShape::Cube;
		case PartLegLeft: case PartLegRight: case PartArmLeft: case PartArmRight: return EBodyShape::Cylinder;
		default: return EBodyShape::Sphere;
		}
	}

	FLinearColor BodyColour(int32 Fighter)
	{
		return Fighter == 0 ? FLinearColor(0.05f, 0.22f, 0.95f) : FLinearColor(0.95f, 0.06f, 0.06f);
	}

	FLinearColor PartColour(int32 Fighter, int32 Part)
	{
		switch (Part)
		{
		case PartHead: case PartFistLeft: case PartFistRight: return FLinearColor(0.80f, 0.55f, 0.38f);
		case PartBelt: return FLinearColor(0.01f, 0.01f, 0.01f);
		case PartFootLeft: case PartFootRight: return BodyColour(Fighter) * 0.45f;
		default: return BodyColour(Fighter);
		}
	}

	float Smooth01(float Alpha)
	{
		Alpha = FMath::Clamp(Alpha, 0.0f, 1.0f);
		return Alpha * Alpha * (3.0f - 2.0f * Alpha);
	}
}

void UOpenStanceCombatDebugSubsystem::BuildBodies()
{
	DestroyBodies();
	UWorld* World = GetWorld();
	UStaticMesh* Meshes[3] = {
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")),
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")),
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"))
	};
	UMaterialInterface* BaseMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (!World || !Meshes[0] || !Meshes[1] || !Meshes[2])
	{
		return;
	}

	for (int32 Fighter = 0; Fighter < 2; ++Fighter)
	{
		AActor* Actor = World->SpawnActor<AActor>();
		USceneComponent* Root = NewObject<USceneComponent>(Actor, TEXT("Root"));
		Root->SetMobility(EComponentMobility::Movable);
		Actor->SetRootComponent(Root);
		Root->RegisterComponent();
		BodyActors.Add(Actor);

		for (int32 Part = 0; Part < BodyPartCount; ++Part)
		{
			UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(Actor);
			Component->SetMobility(EComponentMobility::Movable);
			Component->SetStaticMesh(Meshes[static_cast<int32>(ShapeOf(Part))]);
			Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Component->SetupAttachment(Root);
			Component->RegisterComponent();

			UMaterialInstanceDynamic* Material = BaseMaterial ? UMaterialInstanceDynamic::Create(BaseMaterial, this) : nullptr;
			if (Material)
			{
				Material->SetVectorParameterValue(TEXT("Color"), PartColour(Fighter, Part));
				Component->SetMaterial(0, Material);
			}
			BodyParts.Add(Component);
			BodyMaterials.Add(Material);
		}
	}
	SeenContacts = 0;
	bFlashing[0] = bFlashing[1] = false;
	FlashUntil[0] = FlashUntil[1] = 0.0;

	// The character fighters replace the shapes when their assets load; the shapes keep updating underneath, hidden.
	if (CVarGreyboxFighterMesh.GetValueOnGameThread() != 0 && BuildFighterMeshes())
	{
		for (UStaticMeshComponent* Component : BodyParts)
		{
			Component->SetVisibility(false);
		}
	}
}

bool UOpenStanceCombatDebugSubsystem::BuildFighterMeshes()
{
	USkeletalMesh* BodyMesh = LoadObject<USkeletalMesh>(nullptr, FighterBodyPath);
	StanceAnimation = LoadObject<UAnimSequenceBase>(nullptr, StanceAnimationPath);
	for (int32 Guard = 0; Guard < 4; ++Guard)
	{
		GuardLoops[Guard] = LoadMocapClip(GuardLoopNames[Guard]);
	}
	FlatFootedLoop = LoadMocapClip(TEXT("Guard_FlatFooted"));
	{
		static const TCHAR* GetUps[8] = { TEXT("Back"), TEXT("Front"), TEXT("Side"), TEXT("Back_Mirror"), TEXT("Front_Mirror"), TEXT("Side_Mirror"),
			TEXT("Kneel"), TEXT("Kneel_Mirror") };
		for (int32 i = 0; i < 8; ++i)
		{
			GetUpClips[i] = LoadObject<UAnimSequenceBase>(nullptr, *FString::Printf(TEXT("/Game/Animation/GetUps/AS_GetUp_%s.AS_GetUp_%s"), GetUps[i], GetUps[i]),
				nullptr, LOAD_NoWarn | LOAD_Quiet);
		}
		FallView[0] = FallView[1] = FFallView();
	}
	GuardChangeLowToHigh = LoadMocapClip(TEXT("GuardChange_LowToHigh"));
	GuardChangeLowToCross = LoadMocapClip(TEXT("GuardChange_LowToCross"));
	for (FGuardView& View : GuardView)
	{
		View = FGuardView();
	}
	MotionClips.Reset();
	int32 MotionFound = 0;
	for (const FMotionClipInfo& Info : MotionClipInfo)
	{
		UAnimSequenceBase* Clip = LoadMocapClip(Info.Name);
		MotionClips.Add(Info.Name, Clip);
		MotionFound += Clip ? 1 : 0;
	}
	// The hit reactions, blocks and held defences too, loaded once and held here: a reaction played from a clip nothing
	// held was garbage-collected mid-match and the next frame read a freed object (a crash in PickReactionClip).
	for (const FReactionClipInfo& Info : ReactionClipInfo)
	{
		MotionClips.Add(Info.Name, LoadMocapClip(Info.Name));
	}
	for (const FReactionClipInfo& Info : DefenseClipInfo)
	{
		MotionClips.Add(Info.Name, LoadMocapClip(Info.Name));
	}
	for (FReactionView& View : ReactionView)
	{
		View = FReactionView();
	}
	for (FMotionView& View : MotionView)
	{
		View = FMotionView();
	}
	UE_LOG(LogOpenStanceCombat, Log, TEXT("Greybox: %d of %d captured footwork, switch, ceremony and guard-change clips found."), MotionFound, UE_ARRAY_COUNT(MotionClipInfo));
	UE_LOG(LogOpenStanceCombat, Log, TEXT("Greybox: captured guard loops High %s, Cross %s, Mixed %s, Low %s, flat-footed %s; changes Low-High %s, Low-Cross %s."),
		GuardLoops[0] ? TEXT("yes") : TEXT("no"), GuardLoops[1] ? TEXT("yes") : TEXT("no"), GuardLoops[2] ? TEXT("yes") : TEXT("no"),
		GuardLoops[3] ? TEXT("yes") : TEXT("no"), FlatFootedLoop ? TEXT("yes") : TEXT("no"), GuardChangeLowToHigh ? TEXT("yes") : TEXT("no"),
		GuardChangeLowToCross ? TEXT("yes") : TEXT("no"));
	if (!BodyMesh || !StanceAnimation || BodyActors.Num() != 2)
	{
		UE_LOG(LogTemp, Warning, TEXT("Greybox: character fighters unavailable (body %s, stance animation %s); showing the shapes."),
			BodyMesh ? TEXT("found") : TEXT("missing"), StanceAnimation ? TEXT("found") : TEXT("missing"));
		return false;
	}
	USkeletalMesh* HeadMesh = LoadObject<USkeletalMesh>(nullptr, FighterHeadPath);
	// The fighters chosen on Fighter Select, as match fighters in their side's colour, when those are built
	for (int32 Fighter = 0; Fighter < 2; ++Fighter)
	{
		// The fighter: premade, or the created Career fighter in one of its build's premade bodies and faces with its own
		// skin, eyes and hair colour (OpenStanceCreatedFighter).
		FOpenStanceFighterProfile Profile;
		FString Key;
		const FOpenStanceFighterAppearance* FighterLook = nullptr;
		const bool bHasFighter = ResolveFighter(Fighter, Profile, Key, FighterLook);
		// The match fighter as separate assets when they are built: its body with the dobok, and its build's gear
		// (Tools/Unreal/import_match_split.py). Otherwise the older single mesh with everything in the side's colour.
		const FString Build = bHasFighter ? MatchBuildKey(Profile) : FString();
		// The fighter as pieces (Tools/Unreal/import_fighter_pieces.py): the bare body the animation drives, and each
		// garment and gear piece its own mesh worn over it.
		USkeletalMesh* PiecesBody = Key.IsEmpty() || CVarFighterPieces.GetValueOnGameThread() == 0 ? nullptr
			: LoadObject<USkeletalMesh>(nullptr, *FString::Printf(TEXT("/Game/Characters/Fighters/Pieces/%s/SK_Fighter_%s_Body.SK_Fighter_%s_Body"), *Key, *Key, *Key), nullptr, LOAD_NoWarn | LOAD_Quiet);
		USkeletalMesh* SplitBody = Key.IsEmpty() || PiecesBody ? nullptr
			: LoadObject<USkeletalMesh>(nullptr, *FString::Printf(TEXT("/Game/Characters/Fighters/Match/%s/SK_Match_%s_Body.SK_Match_%s_Body"), *Key, *Key, *Key), nullptr, LOAD_NoWarn | LOAD_Quiet);
		USkeletalMesh* MatchMesh = PiecesBody ? PiecesBody : SplitBody ? SplitBody : Key.IsEmpty() ? nullptr
			: LoadObject<USkeletalMesh>(nullptr, *MatchFighterPath(Key, Fighter), nullptr, LOAD_NoWarn | LOAD_Quiet);
		AActor* Actor = BodyActors[Fighter];
		USceneComponent* Pivot = NewObject<USceneComponent>(Actor, TEXT("FighterPivot"));
		Pivot->SetMobility(EComponentMobility::Movable);
		Pivot->SetupAttachment(Actor->GetRootComponent());
		Pivot->RegisterComponent();

		USkeletalMeshComponent* Body = NewObject<USkeletalMeshComponent>(Actor, TEXT("FighterBody"));
		Body->SetSkeletalMesh(MatchMesh ? MatchMesh : BodyMesh);
		Body->SetupAttachment(Pivot);
		// The fighter faces the mesh's +Y; the pivot's forward is +X.
		Body->SetRelativeRotation(FRotator(0.0, -90.0, 0.0));
		Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
		// The greybox picks the clip and time every tick; the anim instance crossfades when the clip changes.
		Body->SetAnimationMode(EAnimationMode::AnimationBlueprint);
		Body->SetAnimInstanceClass(UOpenStanceFighterAnimInstance::StaticClass());
		Body->RegisterComponent();
		if (UOpenStanceFighterAnimInstance* Anim = Cast<UOpenStanceFighterAnimInstance>(Body->GetAnimInstance()))
		{
			Anim->ShowClip(StanceAnimation, 0.0f, 0.0f);
			// The match fighter's arms rest on its build's chest protector (each build has its own fit). Not for a fighter
			// in pieces: its clips play as captured and the protector, as cloth, is pushed by the arms instead.
			if (MatchMesh && (!PiecesBody || CVarPiecesArmRest.GetValueOnGameThread() != 0))
			{
				Anim->SetProtectorProfile(OpenStanceProtectorProfiles::Find(Build));
			}
		}

		const auto Follower = [Actor, Body](USkeletalMesh* Mesh, const TCHAR* Name) -> USkeletalMeshComponent*
		{
			if (!Mesh)
			{
				return nullptr;
			}
			USkeletalMeshComponent* Part = NewObject<USkeletalMeshComponent>(Actor, Name);
			Part->SetSkeletalMesh(Mesh);
			Part->SetupAttachment(Body);
			Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Part->RegisterComponent();
			Part->SetLeaderPoseComponent(Body);
			return Part;
		};
		if (PiecesBody)
		{
			// Worn in order, each over the last: trousers, jacket (skirt and collar), belt, then the gear; Hong wears the red
			// protector and helmet. The cloth on each (setup_fighter_pieces.py) collides with the pieces under it.
			static const TCHAR* const Garments[] = { TEXT("Trousers"), TEXT("Jacket"), TEXT("Belt") };
			USkeletalMeshComponent* WornJacket = nullptr;
			USkeletalMeshComponent* WornBelt = nullptr;
			for (const TCHAR* Part : Garments)
			{
				const FString Name = FString::Printf(TEXT("SK_Dobok_%s_%s"), *Build, Part);
				USkeletalMesh* Garment = LoadObject<USkeletalMesh>(nullptr,
					*FString::Printf(TEXT("/Game/Characters/Fighters/Pieces/Dobok/%s/%s.%s"), *Build, *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
				USkeletalMeshComponent* Clothing = Follower(Garment, *FString::Printf(TEXT("Fighter%s"), Part));
				if (FCString::Strcmp(Part, TEXT("Jacket")) == 0)
				{
					WornJacket = Clothing;
				}
				else if (FCString::Strcmp(Part, TEXT("Belt")) == 0)
				{
					WornBelt = Clothing;
				}
				UE_LOG(LogOpenStanceCombat, Display, TEXT("FighterPiece %s %s %s %s"), Fighter == 0 ? TEXT("Chung") : TEXT("Hong"), *Key, Part,
					Garment ? *Garment->GetPathName() : TEXT("missing"));
			}
			// The created Career fighter wears the belt and collar it has earned (GDD 5.3); premade fighters their black belts.
			const UOpenStanceSaveSubsystem* RankSaves = FighterLook ? UOpenStanceSaveSubsystem::Get(this) : nullptr;
			if (const UOpenStanceCareerSave* RankCareer = RankSaves ? RankSaves->GetCareer() : nullptr)
			{
				OpenStanceCreatedFighter::ApplyRank(WornJacket, WornBelt, RankCareer->Progress.Rank);
			}
			static const TCHAR* const GearParts[] = { TEXT("Protector"), TEXT("Helmet"), TEXT("Gloves"), TEXT("FootGuards") };
			for (const TCHAR* Part : GearParts)
			{
				const bool bHongColour = Fighter == 1 && (FCString::Strcmp(Part, TEXT("Protector")) == 0 || FCString::Strcmp(Part, TEXT("Helmet")) == 0);
				const FString Name = FString::Printf(TEXT("SK_Gear_%s_%s%s"), *Build, Part, bHongColour ? TEXT("_Hong") : TEXT(""));
				USkeletalMesh* Gear = LoadObject<USkeletalMesh>(nullptr,
					*FString::Printf(TEXT("/Game/Characters/Fighters/Pieces/Gear/%s/%s%s.%s"), *Build, bHongColour ? TEXT("Hong/") : TEXT(""), *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
				Follower(Gear, *FString::Printf(TEXT("Fighter%s"), Part));
				UE_LOG(LogOpenStanceCombat, Display, TEXT("FighterPiece %s %s %s %s"), Fighter == 0 ? TEXT("Chung") : TEXT("Hong"), *Key, Part,
					Gear ? *Gear->GetPathName() : TEXT("missing"));
			}
			// A MetaHuman fighter (Tools/Unreal/create_fighter_metahumans.py, its skin from MetaHumans/Materials) wears its
			// eyebrows and eyelashes as MetaHuman grooms (Tools/Unreal/make_fighter_grooms.py), riding the head bone
			// rigidly at the fit DefaultGame.ini [OpenStance.FighterGrooms] gives (<Key>_<Slot>=x y z qx qy qz qw sx sy sz,
			// relative to the head bone at the bind pose), as the referees' grooms do. Its hair stays off: the match
			// fighter always wears its helmet.
			bool bMetaHuman = false;
			for (const FSkeletalMaterial& Material : PiecesBody->GetMaterials())
			{
				bMetaHuman |= Material.MaterialInterface && Material.MaterialInterface->GetPathName().StartsWith(TEXT("/Game/Characters/Fighters/MetaHumans/"));
			}
			if (bMetaHuman)
			{
				for (const UGroomComponent* Groom : OpenStanceCreatedFighter::AddGrooms(Actor, Body, Key, false, FighterLook))
				{
					UE_LOG(LogOpenStanceCombat, Display, TEXT("FighterPiece %s %s groom %s"), Fighter == 0 ? TEXT("Chung") : TEXT("Hong"), *Key, *Groom->GetName());
				}
				if (FighterLook)
				{
					OpenStanceCreatedFighter::ApplyLook(Body, *FighterLook);
					UE_LOG(LogOpenStanceCombat, Display, TEXT("FighterPiece %s created fighter %s: face %s, skin %d, eyes %d, hair colour %d"),
						Fighter == 0 ? TEXT("Chung") : TEXT("Hong"), *Profile.Name, *Key, FighterLook->SkinIndex, FighterLook->EyeIndex, FighterLook->HairIndex);
				}
			}
			// The arms must start outside the protector's shell, so the fighter stands at charyeot (arms down at its sides)
			// and the match's first clip blends in from there, the arms pushed off the shell on the way.
			if (UOpenStanceFighterAnimInstance* Anim = Cast<UOpenStanceFighterAnimInstance>(Body->GetAnimInstance()))
			{
				if (UAnimSequenceBase* Charyeot = MotionClip(TEXT("Charyeot")))
				{
					Anim->ShowClip(Charyeot, 0.0f, 0.0f);
				}
			}
			UE_LOG(LogOpenStanceCombat, Display, TEXT("FighterPiece %s %s ArmPush %s"), Fighter == 0 ? TEXT("Chung") : TEXT("Hong"), *Key,
				*SetPiecesArmPush(Body, true));
		}
		else if (SplitBody)
		{
			// The build's sparring gear, each piece its own asset following the body's pose, by build and side alone
			// (OpenStanceMatchGear): Hong wears the red protector and helmet.
			for (const TCHAR* Part : OpenStanceMatchGear::Parts())
			{
				USkeletalMesh* Gear = OpenStanceMatchGear::Load(Build, Part, Fighter);
				Follower(Gear, *FString::Printf(TEXT("Fighter%s"), Part));
				// Which asset each side wears, for checking gear by build and side apart from the clips' mirroring.
				UE_LOG(LogOpenStanceCombat, Display, TEXT("MatchGear %s %s %s %s %s"), Fighter == 0 ? TEXT("Chung") : TEXT("Hong"), *Key, *Build, Part,
					Gear ? *Gear->GetPathName() : TEXT("missing"));
			}
		}
		if (MatchMesh)
		{
			// One mesh: body, head, hair, dobok and gear (already in the side's colour), or the split body with its gear
			FighterPivots.Add(Pivot);
			FighterBodies.Add(Body);
			ShownAnimation[Fighter] = StanceAnimation;
			continue;
		}
		Follower(HeadMesh, TEXT("FighterHead"));
		UMaterialInterface* Team = LoadObject<UMaterialInterface>(nullptr, TeamGearMaterials[Fighter]);
		for (const TCHAR* Part : FighterGearParts)
		{
			const FString Path = FString::Printf(TEXT("%s/SK_Fighter_%s.SK_Fighter_%s"), FighterGearFolder, Part, Part);
			USkeletalMeshComponent* Gear = Follower(LoadObject<USkeletalMesh>(nullptr, *Path), *FString::Printf(TEXT("Fighter%s"), Part));
			// The protector and helmet take the side's colour (Chung blue, Hong red): their team-coloured slots only.
			if (Gear && Team && (FCString::Strcmp(Part, TEXT("Protector")) == 0 || FCString::Strcmp(Part, TEXT("Helmet")) == 0))
			{
				for (int32 Slot = 0; Slot < Gear->GetNumMaterials(); ++Slot)
				{
					const UMaterialInterface* Current = Gear->GetMaterial(Slot);
					if (Current && Current->GetName().Contains(TEXT("FighterGear")))
					{
						Gear->SetMaterial(Slot, Team);
					}
				}
			}
		}
		FighterPivots.Add(Pivot);
		FighterBodies.Add(Body);
		ShownAnimation[Fighter] = StanceAnimation;
	}
	return true;
}

UAnimSequenceBase* UOpenStanceCombatDebugSubsystem::PickGuardClip(int32 Index, const FOpenStanceFighterSim& Fighter, float& OutTime, float& OutBlend)
{
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	FGuardView& View = GuardView[Index];
	const EOpenStanceGuard Guard = Fighter.State.Guard;
	const bool bLive = Sim.Match.IsPlayLive();
	OutBlend = BlendStance;

	// A new guard plays the captured change into it when there is one for the pair (forwards from Low, backwards into
	// Low); any other pair crossfades between the two loops.
	if (!View.bStarted)
	{
		View.bStarted = true;
		View.Shown = Guard;
	}
	else if (Guard != View.Shown)
	{
		const EOpenStanceGuard From = View.Shown;
		// A captured change starts from its first guard's pose: only from that guard as shown, settled. Taken while the
		// arms were still blending into it (just after the ceremony) or partway through another change, the 0.08 s blend
		// into the change's start rushed the hands up 40 cm and back down; from there it crossfades to the new loop.
		const UOpenStanceFighterAnimInstance* Shown = FighterBodies.IsValidIndex(Index) && FighterBodies[Index]
			? Cast<UOpenStanceFighterAnimInstance>(FighterBodies[Index]->GetAnimInstance()) : nullptr;
		bool bSettled = !Shown || Shown->GetBlendAlpha() >= 0.999f;
		if (View.Change)
		{
			const float ChangeLength = View.Change->GetPlayLength();
			const float ChangeFirst = FMath::Min(GuardChangeLeadIn, ChangeLength);
			bSettled = bSettled && Now - View.ChangeStart >= FMath::Max(ChangeFirst, ChangeLength - GuardChangeSettle) - ChangeFirst;
		}
		View.Shown = Guard;
		View.Change = nullptr;
		const auto Pair = [From, Guard](EOpenStanceGuard A, EOpenStanceGuard B) { return From == A && Guard == B; };
		// A change captured in this direction plays forwards; otherwise the opposite capture plays backwards.
		using G = EOpenStanceGuard;
		UAnimSequenceBase* Direct = Pair(G::Cross, G::Low) ? MotionClip(TEXT("GuardChange_CrossToLow"))
			: Pair(G::High, G::Cross) ? MotionClip(TEXT("GuardChange_HighToCross"))
			: Pair(G::Cross, G::High) ? MotionClip(TEXT("GuardChange_CrossToHigh"))
			: Pair(G::Low, G::Mixed) ? MotionClip(TEXT("GuardChange_LowToMixed"))
			: Pair(G::Mixed, G::Low) ? MotionClip(TEXT("GuardChange_MixedToLow")) : nullptr;
		View.bReverse = false;
		if (Direct)
		{
			View.Change = Direct;
		}
		else if (Pair(G::Low, G::High) || Pair(G::High, G::Low))
		{
			View.Change = GuardChangeLowToHigh;
			View.bReverse = Guard == G::Low;
		}
		else if (Pair(G::Low, G::Cross))
		{
			View.Change = GuardChangeLowToCross;
		}
		if (!bSettled)
		{
			View.Change = nullptr;
		}
		View.ChangeStart = Now;
		OutBlend = BlendGuardChange;
	}

	if (View.Change && bLive)
	{
		const float Length = View.Change->GetPlayLength();
		const float First = FMath::Min(GuardChangeLeadIn, Length);
		const float Last = FMath::Max(First, Length - GuardChangeSettle);
		const float Elapsed = static_cast<float>(Now - View.ChangeStart);
		if (Elapsed < Last - First)
		{
			OutTime = View.bReverse ? Last - Elapsed : First + Elapsed;
			OutBlend = 0.08f;
			return View.Change;
		}
		View.Change = nullptr;
	}

	UAnimSequenceBase* Loop = bLive ? GuardLoops[static_cast<int32>(Guard)].Get() : FlatFootedLoop.Get();
	if (!Loop)
	{
		return nullptr;
	}
	// Each fighter starts the loop at a different point so the two do not bounce in step.
	const float Length = FMath::Max(Loop->GetPlayLength(), 0.01f);
	OutTime = FMath::Fmod(static_cast<float>(Now) + 0.37f * Length * Index, Length);
	return Loop;
}

UAnimSequenceBase* UOpenStanceCombatDebugSubsystem::MotionClip(const TCHAR* Name) const
{
	const TObjectPtr<UAnimSequenceBase>* Found = MotionClips.Find(Name);
	return Found ? Found->Get() : nullptr;
}

UAnimSequenceBase* UOpenStanceCombatDebugSubsystem::PickMotionClip(int32 Index, const FOpenStanceFighterSim& Fighter, float& OutTime, float& OutBlend,
	bool& bOutMirror)
{
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	FMotionView& View = MotionView[Index];
	const float Delta = View.LastTime < 0.0 ? 0.0f : FMath::Clamp(static_cast<float>(Now - View.LastTime), 0.0f, 0.1f);
	View.LastTime = Now;
	const FOpenStanceMotionState& Motion = Fighter.Motion;
	const FOpenStanceMovementTuning& Tuning = Sim.Movement;
	const bool bRightLead = Fighter.State.Stance == EOpenStanceStance::RightLead;
	const auto Info = [](const UAnimSequenceBase* Clip) { return FindMotionInfo(Clip); };
	// The guard view follows along, so the guard picked meanwhile does not play its change late.
	const auto Settle = [this, Index, &Fighter]()
	{
		GuardView[Index].bStarted = true;
		GuardView[Index].Shown = Fighter.State.Guard;
		GuardView[Index].Change = nullptr;
	};

	// The opening ceremony, timed to the referee's commands (OpenStanceMatchSim: charyeot, kyeongrye at a third,
	// joon-bi at two thirds, shi-jak at the end): attention, the bow, the ready stance, and into the guard on shi-jak.
	if (Sim.Match.State == EOpenStanceMatchState::Ready)
	{
		View.OneShot = nullptr;
		View.Travel = nullptr;
		const float Length = FMath::Max(Sim.RoundRules.CeremonySeconds, 0.01f);
		const float T = Length - Sim.GetPauseSecondsLeft();
		UAnimSequenceBase* Charyeot = MotionClip(TEXT("Charyeot"));
		UAnimSequenceBase* Bow = MotionClip(TEXT("Bow"));
		UAnimSequenceBase* Joonbi = MotionClip(TEXT("Joonbi"));
		UAnimSequenceBase* ToGuard = MotionClip(TEXT("Joonbi_ToGuard"));
		const float BowStart = Length / 3.0f;
		const float BowLength = Bow ? Bow->GetPlayLength() : 0.0f;
		const float IntoGuard = 0.9f;   // the step into the guard, from just before Joonbi_ToGuard's event, ends on shi-jak
		OutBlend = BlendCeremony;
		bOutMirror = false;
		Settle();
		if (ToGuard && T >= Length - IntoGuard)
		{
			OutTime = FMath::Min(0.4f + (T - (Length - IntoGuard)), ToGuard->GetPlayLength());
			bOutMirror = !bRightLead;   // it ends in the guard: in the fighter's stance
			return ToGuard;
		}
		if (Bow && T >= BowStart && T < BowStart + BowLength)
		{
			OutTime = T - BowStart;
			return Bow;
		}
		UAnimSequenceBase* Hold = T < BowStart ? Charyeot : Joonbi;
		if (Hold)
		{
			OutTime = FMath::Fmod(T + 0.5f * Index, FMath::Max(Hold->GetPlayLength(), 0.01f));
			return Hold;
		}
		return nullptr;
	}
	if (!Sim.Match.IsPlayLive())
	{
		View.OneShot = nullptr;
		View.Travel = nullptr;
		return nullptr;
	}

	// Fighter frame: forward toward the opponent, right as the footwork has it (Unreal is left-handed).
	const FVector2D Facing = Motion.Facing.GetSafeNormal();
	const FVector2D Right(-Facing.Y, Facing.X);

	// Switch Sides: the captured switch (recorded right lead to left lead) over the simulation's switch time; the legs swap
	// halfway in both. It starts in the stance the fighter had when the switch began, so its mirror is fixed for it.
	if (Motion.bSwitching)
	{
		UAnimSequenceBase* Switch = MotionClip(TEXT("StanceSwitch"));
		if (Switch)
		{
			const float Duration = FMath::Max(Tuning.StanceSwitchSeconds, UE_SMALL_NUMBER);
			const bool bStartedRight = (Motion.SwitchElapsed < 0.5f * Duration) == bRightLead;
			const FMotionClipInfo* I = Info(Switch);
			const float Alpha = FMath::Clamp(Motion.SwitchElapsed / Duration, 0.0f, 1.0f);
			View.OneShot = Switch;
			View.OneShotTime = FMath::Lerp(I->EventStart - 0.05f, I->EventEnd + 0.05f, Alpha);
			View.OneShotEnd = FMath::Min(I->EventEnd + 0.35f, Switch->GetPlayLength());
			View.bOneShotMirror = !bStartedRight;
			View.Travel = nullptr;
			Settle();
			OutTime = View.OneShotTime;
			OutBlend = 0.06f;
			bOutMirror = View.bOneShotMirror;
			return Switch;
		}
	}

	// Dash: a captured step in the dash's direction, its step squeezed into the dash's time.
	if (Motion.DashRemaining > 0.0f)
	{
		const float Ahead = FVector2D::DotProduct(Motion.DashDirection, Facing);
		const float Side = FVector2D::DotProduct(Motion.DashDirection, Right);
		const TCHAR* Name = nullptr;
		if (FMath::Abs(Ahead) >= FMath::Abs(Side))
		{
			Name = Ahead >= 0.0f ? TEXT("Step_Forward") : TEXT("Step_Back");
		}
		else
		{
			// The mirror (left lead) steps the other way: pick the capture that, mirrored or not, goes where the dash goes.
			Name = (Side > 0.0f) == bRightLead ? TEXT("SideStep_Right") : TEXT("SideStep_Left");
		}
		if (UAnimSequenceBase* Step = MotionClip(Name))
		{
			const FMotionClipInfo* I = Info(Step);
			const float Progress = 1.0f - Motion.DashRemaining / FMath::Max(Tuning.DashSeconds, UE_SMALL_NUMBER);
			const bool bNew = View.OneShot != Step;
			View.OneShot = Step;
			View.OneShotTime = FMath::Lerp(I->EventStart - 0.1f, I->EventEnd, FMath::Clamp(Progress, 0.0f, 1.0f));
			View.OneShotEnd = FMath::Min(I->EventEnd + 0.4f, Step->GetPlayLength());
			View.bOneShotMirror = !bRightLead;
			View.Travel = nullptr;
			Settle();
			OutTime = View.OneShotTime;
			OutBlend = bNew ? 0.08f : 0.0f;
			bOutMirror = View.bOneShotMirror;
			return Step;
		}
	}

	// Held movement: the travel loop for the direction, played on by the distance covered, so the steps keep pace.
	const FVector2D Velocity = Motion.Velocity;
	const float Speed = Velocity.Size();
	if (Speed > TravelMinSpeed)
	{
		const float Ahead = FVector2D::DotProduct(Velocity, Facing);
		const float Side = FVector2D::DotProduct(Velocity, Right);
		const TCHAR* Name = FMath::Abs(Ahead) >= FMath::Abs(Side) ? (Ahead >= 0.0f ? TEXT("Advance") : TEXT("Retreat"))
			: ((Side > 0.0f) == bRightLead ? TEXT("Strafe_Right") : TEXT("Strafe_Left"));
		if (UAnimSequenceBase* Loop = MotionClip(Name))
		{
			const FMotionClipInfo* I = Info(Loop);
			const float Length = FMath::Max(Loop->GetPlayLength(), 0.01f);
			if (View.Travel != Loop)
			{
				OutBlend = BlendIntoTravel;
				if (!View.Travel)
				{
					View.TravelTime = 0.0f;
				}
			}
			else
			{
				OutBlend = 0.0f;
			}
			View.Travel = Loop;
			View.TravelTime = FMath::Fmod(View.TravelTime + Delta * Speed / FMath::Max(I->SpeedCmPerSec, 1.0f), Length);
			View.OneShot = nullptr;
			Settle();
			OutTime = View.TravelTime;
			bOutMirror = !bRightLead;
			return Loop;
		}
	}
	View.Travel = nullptr;

	// A switch or dash step that has finished plays on at its own speed into its settle, then the guard blends in.
	if (View.OneShot)
	{
		View.OneShotTime += Delta;
		if (View.OneShotTime < View.OneShotEnd)
		{
			Settle();
			OutTime = View.OneShotTime;
			OutBlend = 0.0f;
			bOutMirror = View.bOneShotMirror;
			return View.OneShot;
		}
		View.OneShot = nullptr;
	}
	return nullptr;
}

void UOpenStanceCombatDebugSubsystem::PushFighterPoses()
{
	for (int32 Index = 0; Index < 2; ++Index)
	{
		FOpenStanceFighterPose Pose;
		const USkeletalMeshComponent* Body = FighterBodies.IsValidIndex(Index) ? FighterBodies[Index].Get() : nullptr;
		if (Body && Body->IsVisible() && Body->GetSkeletalMeshAsset() && Body->GetNumBones() > 0)
		{
			// The last evaluated pose, in the match's space (the arena origin taken off): one frame behind at most.
			const auto At = [Body, this](const TCHAR* Bone)
			{
				const FName Name(Bone);
				return Body->GetBoneIndex(Name) == INDEX_NONE ? FVector(NAN) : Body->GetBoneLocation(Name, EBoneSpaces::WorldSpace) - Origin;
			};
			const FVector Head = At(TEXT("head")), Neck = At(TEXT("neck_01"));
			const FVector Spine3 = At(TEXT("spine_03")), Spine4 = At(TEXT("spine_04")), Spine5 = At(TEXT("spine_05"));
			const FVector ClavL = At(TEXT("clavicle_l")), ClavR = At(TEXT("clavicle_r"));
			const FVector FootL = At(TEXT("foot_l")), BallL = At(TEXT("ball_l")), FootR = At(TEXT("foot_r")), BallR = At(TEXT("ball_r"));
			const FVector HandL = At(TEXT("hand_l")), KnuckleL = At(TEXT("middle_01_l")), HandR = At(TEXT("hand_r")), KnuckleR = At(TEXT("middle_01_r"));
			const FVector UpperL = At(TEXT("upperarm_l")), ElbowL = At(TEXT("lowerarm_l")), UpperR = At(TEXT("upperarm_r")), ElbowR = At(TEXT("lowerarm_r"));
			const FVector ThighL = At(TEXT("thigh_l")), KneeL = At(TEXT("calf_l")), ThighR = At(TEXT("thigh_r")), KneeR = At(TEXT("calf_r"));
			const bool bAll = !(Head.ContainsNaN() || Neck.ContainsNaN() || Spine3.ContainsNaN() || Spine4.ContainsNaN() || Spine5.ContainsNaN()
				|| ClavL.ContainsNaN() || ClavR.ContainsNaN() || FootL.ContainsNaN() || BallL.ContainsNaN() || FootR.ContainsNaN() || BallR.ContainsNaN()
				|| HandL.ContainsNaN() || HandR.ContainsNaN() || KnuckleL.ContainsNaN() || KnuckleR.ContainsNaN()
				|| UpperL.ContainsNaN() || ElbowL.ContainsNaN() || UpperR.ContainsNaN() || ElbowR.ContainsNaN()
				|| ThighL.ContainsNaN() || KneeL.ContainsNaN() || ThighR.ContainsNaN() || KneeR.ContainsNaN());
			if (bAll)
			{
				const float H = Sim.Fighters[Index].Motion.HeightCm;
				// The head ball: the KickTarget_Head socket, where head kicks also aim (GetKickTargets); without it the
				// head's middle, a little up the neck-to-head line from the head bone, which pivots at the skull's base.
				FVector HeadTarget, BodyTarget;
				Pose.HeadCentre = GetKickTargets(Index, HeadTarget, BodyTarget) ? HeadTarget - Origin
					: Head + (Head - Neck).GetSafeNormal() * (0.055f * H);
				Pose.TorsoOrigin = Spine4;
				Pose.TorsoUp = (Spine5 - Spine3).GetSafeNormal();
				FVector Lateral = ClavR - ClavL;
				Lateral = (Lateral - Pose.TorsoUp * (Lateral | Pose.TorsoUp)).GetSafeNormal();
				// Facing the opponent: the forward that points along the fighter's facing (the mesh may be mirrored).
				FVector Forward = FVector::CrossProduct(Pose.TorsoUp, Lateral).GetSafeNormal();
				const FVector2D Facing = Sim.Fighters[Index].Motion.Facing;
				if ((Forward | FVector(Facing.X, Facing.Y, 0.0)) < 0.0)
				{
					Forward = -Forward;
				}
				Pose.TorsoLateral = Lateral;
				Pose.TorsoForward = Forward;
				Pose.FootLeft = (FootL + BallL) * 0.5;
				Pose.FootRight = (FootR + BallR) * 0.5;
				Pose.GloveLeft = KnuckleL;
				Pose.GloveRight = KnuckleR;
				Pose.Shoulder[0] = UpperL;
				Pose.Shoulder[1] = UpperR;
				Pose.Elbow[0] = ElbowL;
				Pose.Elbow[1] = ElbowR;
				Pose.Wrist[0] = HandL;
				Pose.Wrist[1] = HandR;
				Pose.Hip[0] = ThighL;
				Pose.Hip[1] = ThighR;
				Pose.Knee[0] = KneeL;
				Pose.Knee[1] = KneeR;
				Pose.bValid = true;
			}
		}
		Sim.SetFighterPose(Index, Pose);
	}
}

namespace
{
	/** Component-space position of Bone in Clip at Time (the mesh's skeleton, the reference pose for untracked bones). */
	FVector ClipBoneCS(const UAnimSequence* Clip, const USkeletalMesh* Mesh, const TCHAR* BoneName, float Time)
	{
		const USkeleton* Skeleton = Mesh ? Mesh->GetSkeleton() : nullptr;
		if (!Clip || !Skeleton)
		{
			return FVector::ZeroVector;
		}
		const FReferenceSkeleton& Ref = Skeleton->GetReferenceSkeleton();
		FTransform Accum = FTransform::Identity;
		for (int32 Bone = Ref.FindBoneIndex(FName(BoneName)); Bone != INDEX_NONE; Bone = Ref.GetParentIndex(Bone))
		{
			FTransform Local;
			Clip->GetBoneTransform(Local, FSkeletonPoseBoneIndex(Bone), FAnimExtractContext(static_cast<double>(Time)), false);
			Accum = Accum * Local;
		}
		return Accum.GetLocation();
	}

	float Smooth01Fall(float X)
	{
		X = FMath::Clamp(X, 0.0f, 1.0f);
		return X * X * (3.0f - 2.0f * X);
	}
}

bool UOpenStanceCombatDebugSubsystem::StartRagdoll(int32 Index, const FOpenStanceFighterSim& Fighter)
{
	USkeletalMeshComponent* Body = FighterBodies[Index];
	USkeletalMesh* Mesh = Body ? Body->GetSkeletalMeshAsset() : nullptr;
	if (!Mesh)
	{
		return false;
	}
	UPhysicsAsset* Ragdoll = LoadObject<UPhysicsAsset>(nullptr, *FString::Printf(TEXT("/Game/Characters/Fighters/Ragdoll/PHYS_%s.PHYS_%s"), *Mesh->GetName(), *Mesh->GetName()),
		nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Ragdoll)
	{
		Ragdoll = LoadObject<UPhysicsAsset>(nullptr, TEXT("/Game/Characters/Fighters/Ragdoll/PHYS_MH_FighterBase_Body.PHYS_MH_FighterBase_Body"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
	UWorld* World = GetWorld();
	if (!Ragdoll || !World)
	{
		return false;
	}
	// A fighter in pieces: its arms' physics gives way to the whole ragdoll (back on at the get-up).
	SetPiecesArmPush(Body, false);
	// The mat to land on.
	if (!FallFloor)
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		FallFloor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform(Origin), Params);
		UBoxComponent* Floor = NewObject<UBoxComponent>(FallFloor, TEXT("FallFloor"));
		Floor->SetBoxExtent(FVector(3000.0, 3000.0, 10.0));
		Floor->SetCollisionProfileName(TEXT("BlockAll"));
		Floor->SetHiddenInGame(true);
		FallFloor->SetRootComponent(Floor);
		Floor->RegisterComponent();
		Floor->SetWorldLocation(Origin - FVector(0.0, 0.0, 10.0));
	}
	// Mirrored clips, not a -1 scale, are what a ragdoll can take.
	Body->SetRelativeScale3D(FVector::OneVector);
	Body->SetPhysicsAsset(Ragdoll, true);
	Body->SetCollisionProfileName(TEXT("Ragdoll"));
	Body->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Body->SetSimulatePhysics(true);
	Body->WakeAllRigidBodies();

	// The push: away from the attacker, at the head for a head kick or the chest for a body kick; a failed landing only
	// lets the body go (a small push back off its own facing).
	const FOpenStanceFighterSim& Other = Sim.Fighters[1 - Index];
	FVector Away(Fighter.Motion.Position - Other.Motion.Position, 0.0);
	Away = Away.IsNearlyZero() ? -FVector(Fighter.Motion.Facing, 0.0) : Away.GetSafeNormal();
	const bool bHit = Fighter.Machine.GetKnockdownCause() == EOpenStanceKnockdownCause::Hit;
	if (bHit)
	{
		const bool bHead = Other.LastTarget == TEXT("Head");
		Body->AddImpulse((Away + FVector(0.0, 0.0, 0.10)) * (bHead ? 330.0 : 260.0), bHead ? FName(TEXT("head")) : FName(TEXT("spine_03")), true);
		Body->AddImpulse(Away * 120.0, FName(TEXT("pelvis")), true);
	}
	else
	{
		Body->AddImpulse(-FVector(Fighter.Motion.Facing, 0.0).GetSafeNormal() * 70.0, FName(TEXT("spine_03")), true);
	}
	FallView[Index] = FFallView();
	FallView[Index].bRagdoll = true;
	return true;
}

namespace
{
	// AS_GetUp_Kneel (Tools/Blender/build_getups.py KNEEL_DOWN_S, KNEEL_HOLD_S): down on the knee by 0.80 s; the pose
	// from there to 1.10 s is the hold, stretched over the time the fighter stays down; the rest is the rise.
	constexpr float KneelDownSeconds = 0.80f;
	constexpr float KneelHoldSeconds = 1.10f;
}

bool UOpenStanceCombatDebugSubsystem::StartKneel(int32 Index, const FOpenStanceFighterSim& Fighter)
{
	const bool bRightLead = Fighter.State.Stance == EOpenStanceStance::RightLead;
	UAnimSequenceBase* Kneel = GetUpClips[bRightLead ? 7 : 6];
	USkeletalMeshComponent* Body = FighterBodies.IsValidIndex(Index) ? FighterBodies[Index].Get() : nullptr;
	if (!Kneel || !Body)
	{
		return false;
	}
	if (UOpenStanceFighterAnimInstance* Anim = Cast<UOpenStanceFighterAnimInstance>(Body->GetAnimInstance()))
	{
		Anim->ShowClip(Kneel, 0.0f, 0.15f);
	}
	FFallView& Fall = FallView[Index];
	Fall = FFallView();
	Fall.bKneeling = true;
	Fall.GetUp = Kneel;
	return true;
}

void UOpenStanceCombatDebugSubsystem::StartGetUp(int32 Index, const FOpenStanceFighterSim& Fighter, float SecondsLeft)
{
	USkeletalMeshComponent* Body = FighterBodies[Index];
	USceneComponent* Pivot = FighterPivots[Index];
	USkeletalMesh* Mesh = Body->GetSkeletalMeshAsset();
	FFallView& Fall = FallView[Index];

	// How the body lies: face up, face down, or on a side (and which).
	const FVector Pelvis = Body->GetBoneLocation(TEXT("pelvis"));
	const FVector Neck = Body->GetBoneLocation(TEXT("neck_01"));
	const FVector Lateral = (Body->GetBoneLocation(TEXT("clavicle_r")) - Body->GetBoneLocation(TEXT("clavicle_l"))).GetSafeNormal();
	const FVector Up = (Neck - Pelvis).GetSafeNormal();
	const FVector Front = FVector::CrossProduct(Lateral, Up).GetSafeNormal();
	const bool bRightLead = Fighter.State.Stance == EOpenStanceStance::RightLead;
	int32 Which = Front.Z > 0.55 ? 0 : Front.Z < -0.55 ? 1 : 2;
	const bool bMirror = Which == 2 ? Lateral.Z > 0.0 : bRightLead;   // on the left side: the mirrored side get-up
	UAnimSequenceBase* GetUp = GetUpClips[Which + (bMirror ? 3 : 0)];

	// The landed pose, held to blend from.
	const TArray<FTransform>& CS = Body->GetComponentSpaceTransforms();
	const FTransform OldC2W = Body->GetComponentTransform();
	const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();

	Body->SetSimulatePhysics(false);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->AttachToComponent(Pivot, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	Body->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator(0.0, -90.0, 0.0));
	Body->SetRelativeScale3D(FVector::OneVector);

	// Lay the get-up on the body: its lying pelvis on the landed pelvis, its pelvis-to-neck line along the landed one.
	const FVector2D Landed(Pelvis.X, Pelvis.Y);
	float Yaw = Pivot->GetComponentRotation().Yaw;
	if (UAnimSequence* Clip = Cast<UAnimSequence>(GetUp))
	{
		Pivot->SetWorldLocationAndRotation(FVector(Landed.X, Landed.Y, Origin.Z), FRotator(0.0, Yaw, 0.0));
		const FTransform C2W = Body->GetComponentTransform();
		const FVector ClipPelvis = C2W.TransformPosition(ClipBoneCS(Clip, Mesh, TEXT("pelvis"), 0.0f));
		const FVector ClipNeck = C2W.TransformPosition(ClipBoneCS(Clip, Mesh, TEXT("neck_01"), 0.0f));
		const FVector2D Want(Neck.X - Pelvis.X, Neck.Y - Pelvis.Y), Have(ClipNeck.X - ClipPelvis.X, ClipNeck.Y - ClipPelvis.Y);
		if (!Want.IsNearlyZero() && !Have.IsNearlyZero())
		{
			Yaw += FMath::RadiansToDegrees(FMath::Atan2(Want.Y, Want.X) - FMath::Atan2(Have.Y, Have.X));
		}
		Pivot->SetWorldLocationAndRotation(FVector(Landed.X, Landed.Y, Origin.Z), FRotator(0.0, Yaw, 0.0));
		const FVector Off = Body->GetComponentTransform().TransformPosition(ClipBoneCS(Clip, Mesh, TEXT("pelvis"), 0.0f)) - FVector(Landed.X, Landed.Y, 0.0);
		Pivot->AddWorldOffset(FVector(-Off.X, -Off.Y, 0.0));
	}
	const FTransform NewC2W = Body->GetComponentTransform();
	TArray<FTransform> Local;
	Local.SetNum(CS.Num());
	for (int32 Bone = 0; Bone < CS.Num(); ++Bone)
	{
		const int32 Parent = Ref.GetParentIndex(Bone);
		Local[Bone] = Parent == INDEX_NONE ? (CS[Bone] * OldC2W).GetRelativeTransform(NewC2W) : CS[Bone].GetRelativeTransform(CS[Parent]);
	}
	if (UOpenStanceFighterAnimInstance* Anim = Cast<UOpenStanceFighterAnimInstance>(Body->GetAnimInstance()))
	{
		Anim->SetPoseSnapshot(Local, 0.45f);
		Anim->ShowClip(GetUp, 0.0f, 0.0f);
	}
	// Lying where the ragdoll left it, its arms are clear of the protector: the push comes back on for the get-up.
	if (FighterIsInPieces(Body))
	{
		SetPiecesArmPush(Body, true);
	}
	// The fighter stands up where it fell.
	const FVector PivotAt = Pivot->GetComponentLocation();
	Sim.Fighters[Index].Motion.Position = FVector2D(PivotAt.X - Origin.X, PivotAt.Y - Origin.Y);

	Fall.bRagdoll = false;
	Fall.bGettingUp = GetUp != nullptr;
	Fall.GetUp = GetUp;
	Fall.StartYaw = Pivot->GetComponentRotation().Yaw;
	Fall.GetUpStart = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	Fall.GetUpRate = GetUp ? GetUp->GetPlayLength() / FMath::Max(SecondsLeft, 0.5f) : 1.0f;
}

void UOpenStanceCombatDebugSubsystem::EndFall(int32 Index)
{
	FFallView& Fall = FallView[Index];
	USkeletalMeshComponent* Body = FighterBodies.IsValidIndex(Index) ? FighterBodies[Index].Get() : nullptr;
	if (Fall.bRagdoll && Body)
	{
		Body->SetSimulatePhysics(false);
		Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Body->AttachToComponent(FighterPivots[Index], FAttachmentTransformRules::SnapToTargetNotIncludingScale);
		Body->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator(0.0, -90.0, 0.0));
		if (FighterIsInPieces(Body))
		{
			SetPiecesArmPush(Body, true);
		}
	}
	Fall = FFallView();
}

bool UOpenStanceCombatDebugSubsystem::UpdateFall(int32 Index, const FOpenStanceFighterSim& Fighter)
{
	FFallView& Fall = FallView[Index];
	const EOpenStanceCombatState State = Fighter.State.CombatState;
	const bool bDown = State == EOpenStanceCombatState::KnockedDown || State == EOpenStanceCombatState::Recovering;
	if (!bDown)
	{
		if (Fall.bRagdoll || Fall.bGettingUp || Fall.bKneeling)
		{
			EndFall(Index);   // up (or the round reset them): the normal view takes over
		}
		return false;
	}
	if (!Fall.bRagdoll && !Fall.bGettingUp && !Fall.bKneeling)
	{
		// The ragdoll is for a fall: a head kick, a hit taken in the air, or a failed landing. A body kick on the ground
		// folds the fighter onto a knee instead.
		const FOpenStanceFighterSim& Other = Sim.Fighters[1 - Index];
		const bool bBodyShot = Fighter.Machine.GetKnockdownCause() == EOpenStanceKnockdownCause::Hit
			&& !Fighter.Machine.WasKnockedDownAirborne() && Other.LastTarget != TEXT("Head");
		if (!(bBodyShot && StartKneel(Index, Fighter)) && !StartRagdoll(Index, Fighter))
		{
			return false;
		}
	}
	const FOpenStanceCombatTuning& Tuning = Fighter.Machine.Tuning;
	const float Total = Tuning.KnockdownSeconds + Tuning.GetUpSeconds;
	const float Elapsed = State == EOpenStanceCombatState::KnockedDown ? Fighter.Machine.GetStateElapsed() : Tuning.KnockdownSeconds + Fighter.Machine.GetStateElapsed();
	if (Fall.bKneeling && Fall.GetUp)
	{
		// Sink at the clip's own speed, hold (the hold keys stretched over the time down), rise so it ends as the match
		// stands the fighter up.
		const float Length = Fall.GetUp->GetPlayLength();
		const float RiseStart = FMath::Max(KneelDownSeconds + 0.2f, Total - (Length - KneelHoldSeconds));
		float T;
		if (Elapsed < KneelDownSeconds)
		{
			T = Elapsed;
		}
		else if (Elapsed < RiseStart)
		{
			T = KneelDownSeconds + (KneelHoldSeconds - KneelDownSeconds) * (Elapsed - KneelDownSeconds) / (RiseStart - KneelDownSeconds);
		}
		else
		{
			const float RiseLeft = FMath::Max(Total - RiseStart, 0.01f);
			T = KneelHoldSeconds + (Length - KneelHoldSeconds) * FMath::Min((Elapsed - RiseStart) / RiseLeft, 1.0f);
		}
		if (UOpenStanceFighterAnimInstance* Anim = Cast<UOpenStanceFighterAnimInstance>(FighterBodies[Index]->GetAnimInstance()))
		{
			Anim->ShowClip(Fall.GetUp, FMath::Min(T, Length), 0.15f);
		}
		return true;
	}
	if (Fall.bRagdoll)
	{
		// Down until the get-up has just time to finish as the match stands the fighter up (at least a moment on the mat).
		const float Length = GetUpClips[0] ? GetUpClips[0]->GetPlayLength() : 2.0f;
		if (Elapsed >= FMath::Max(1.2f, Total - Length))
		{
			StartGetUp(Index, Fighter, Total - Elapsed);
		}
		return true;
	}
	if (Fall.bGettingUp && Fall.GetUp)
	{
		USkeletalMeshComponent* Body = FighterBodies[Index];
		const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
		const float Length = Fall.GetUp->GetPlayLength();
		const float T = FMath::Min(static_cast<float>(Now - Fall.GetUpStart) * Fall.GetUpRate, Length);
		if (UOpenStanceFighterAnimInstance* Anim = Cast<UOpenStanceFighterAnimInstance>(Body->GetAnimInstance()))
		{
			Anim->ShowClip(Fall.GetUp, T, 0.0f);
		}
		// Rising, the fighter turns back to the opponent.
		const FVector2D Facing = Fighter.Motion.Facing;
		const float Want = FMath::RadiansToDegrees(FMath::Atan2(Facing.Y, Facing.X));
		const float Turn = Smooth01Fall((T / FMath::Max(Length, 0.01f) - 0.55f) / 0.45f);
		const float Yaw = Fall.StartYaw + FMath::FindDeltaAngleDegrees(Fall.StartYaw, Want) * Turn;
		FighterPivots[Index]->SetWorldRotation(FRotator(0.0, Yaw, 0.0));
		return true;
	}
	return true;
}

bool UOpenStanceCombatDebugSubsystem::GetKickTargets(int32 Index, FVector& OutHead, FVector& OutBody) const
{
	const USkeletalMeshComponent* Body = FighterBodies.IsValidIndex(Index) ? FighterBodies[Index].Get() : nullptr;
	if (!Body || !Body->GetSkeletalMeshAsset() || Body->GetBoneIndex(TEXT("head")) == INDEX_NONE || Body->GetBoneIndex(TEXT("spine_04")) == INDEX_NONE)
	{
		return false;
	}
	static const FName HeadSocket(TEXT("KickTarget_Head")), BodySocket(TEXT("KickTarget_Body"));
	const float H = Sim.Fighters[Index].Motion.HeightCm;
	if (Body->DoesSocketExist(HeadSocket))
	{
		OutHead = Body->GetSocketLocation(HeadSocket);
	}
	else
	{
		// The head bone pivots at the skull's base: the head's middle is a little up the neck-to-head line.
		const FVector Head = Body->GetBoneLocation(TEXT("head"));
		const FVector Neck = Body->GetBoneLocation(TEXT("neck_01"));
		OutHead = Head + (Head - Neck).GetSafeNormal() * (0.055f * H);
	}
	if (Body->DoesSocketExist(BodySocket))
	{
		OutBody = Body->GetSocketLocation(BodySocket);
	}
	else
	{
		const FVector2D Facing = Sim.Fighters[Index].Motion.Facing.GetSafeNormal();
		OutBody = Body->GetBoneLocation(TEXT("spine_04")) + FVector(Facing.X, Facing.Y, 0.0) * (Sim.Hits.TrunkRadiusFraction * H);
	}
	return true;
}

const TCHAR* UOpenStanceCombatDebugSubsystem::ReactionClipName(const FOpenStanceContact& Contact, const FOpenStanceFighterState& Defender,
	const FOpenStanceAttackRequest* Attack, bool bWasChambered, bool bWasSpinning)
{
	const bool bHead = Contact.Zone == EOpenStanceBodyZone::Head;
	const TCHAR* Name = nullptr;
	switch (Contact.Type)
	{
	case EOpenStanceContactType::Score:
	case EOpenStanceContactType::WeakImpact:
		if (Contact.Reaction == EOpenStanceReactionSeverity::Knockdown || Defender.CombatState == EOpenStanceCombatState::KnockedDown)
		{
			return nullptr;   // the fall plays (ragdoll or kneel)
		}
		if (Contact.Type == EOpenStanceContactType::WeakImpact)
		{
			Name = TEXT("Hit_Minor_Trunk");   // touched, not scored
		}
		else if (bWasSpinning)
		{
			Name = TEXT("Hit_DuringSpin");
		}
		else if (bWasChambered)
		{
			// Caught on one leg: knocked back by a heavy hit, rocked where it stands otherwise.
			Name = Contact.Reaction == EOpenStanceReactionSeverity::Heavy ? TEXT("Hit_Chambered_Back") : TEXT("Hit_Chambered");
		}
		else
		{
			switch (Contact.Reaction)
			{
			case EOpenStanceReactionSeverity::Minor: Name = bHead ? TEXT("Hit_Minor_Head") : TEXT("Hit_Minor_Trunk"); break;
			case EOpenStanceReactionSeverity::Heavy: Name = bHead ? TEXT("Hit_Heavy_Head") : TEXT("Hit_Heavy_Trunk"); break;
			default: Name = bHead ? TEXT("Hit_Head") : TEXT("Hit_Trunk"); break;
			}
		}
		break;
	case EOpenStanceContactType::KickBelowBelt:
		Name = TEXT("Hit_Groin");
		break;
	case EOpenStanceContactType::PunchToHead:
		Name = TEXT("Hit_Minor_Head");
		break;
	case EOpenStanceContactType::Blocked:
	{
		// The arm on the side the technique comes from: a kick with the attacker's right leg arrives on the defender's
		// left, so it is the lead arm's when the defender leads with the left. Straight techniques meet the lead arm.
		const EOpenStanceTechnique T = Contact.Technique;
		const bool bStraight = T == EOpenStanceTechnique::SideKick || T == EOpenStanceTechnique::Punch || T == EOpenStanceTechnique::Axe;
		const bool bLeftSide = Attack && Attack->Leg == EOpenStanceLegSide::Right;
		const bool bLead = bStraight || !Attack || bLeftSide == (Defender.Stance == EOpenStanceStance::LeftLead);
		Name = bHead ? (bLead ? TEXT("Block_Head_Lead") : TEXT("Block_Head_Rear")) : (bLead ? TEXT("Block_Body_Lead") : TEXT("Block_Body_Rear"));
		break;
	}
	case EOpenStanceContactType::Evaded:
		Name = TEXT("Evade_Sway");
		break;
	default:
		return nullptr;
	}
	return Name;
}

void UOpenStanceCombatDebugSubsystem::StartReaction(const FOpenStanceContact& Contact)
{
	const int32 Defender = Contact.Defender == EOpenStanceSide::Chung ? 0 : 1;
	const FOpenStanceFighterSim& D = Sim.Fighters[Defender];
	const bool bDefenceShowing = ReactionView[Defender].Defense >= 0
		&& (Contact.Type == EOpenStanceContactType::Blocked || Contact.Type == EOpenStanceContactType::Evaded);
	const TCHAR* Name = bDefenceShowing ? nullptr : ReactionClipName(Contact, D.State, Sim.Fighters[1 - Defender].Machine.GetCurrentAttack(),
		bWasChambered[Defender], bWasSpinning[Defender]);
	// Every contact, for checking a recording: where it landed (height as a share of the defender's), what plays, and the
	// defender's state and held defence (EOpenStanceCombatState, EOpenStanceGuarding). Type: 0 Score, then
	// EOpenStanceContactType's order; Zone: EOpenStanceBodyZone's order.
	UE_LOG(LogOpenStanceCombat, Display, TEXT("Contact: %d %s type %d zone %d %s at %.0f%% of height -> %s (state %d guarding %d)"), Defender,
		*Contact.Move.ToString(), static_cast<int32>(Contact.Type), static_cast<int32>(Contact.Zone), *UEnum::GetValueAsString(Contact.Reaction),
		100.0 * Contact.Point.Z / FMath::Max(D.GetBody().HeightCm, 1.0f), bDefenceShowing ? TEXT("the held defence") : Name ? Name : TEXT("none"),
		static_cast<int32>(D.State.CombatState), static_cast<int32>(D.Guarding));
	if (bDefenceShowing)
	{
		return;   // the defence held with LT took it and is already showing
	}
	const FReactionClipInfo* Info = Name ? FindReactionInfo(Name) : nullptr;
	UAnimSequenceBase* Clip = Info ? MotionClip(Name) : nullptr;   // held in MotionClips
	if (!Clip)
	{
		return;
	}
	FReactionView& View = ReactionView[Defender];
	View.Clip = Clip;
	View.Time = Info->Start;
	View.Peak = -1.0f;
	View.End = FMath::Min(Info->End, Clip->GetPlayLength());
	// The reactions are recorded right lead; the spin one starts left lead (the fighter is turned when it is hit).
	const bool bClipStartsRight = FCString::Strcmp(Name, TEXT("Hit_DuringSpin")) != 0;
	View.bMirror = (D.State.Stance == EOpenStanceStance::RightLead) != bClipStartsRight;
	View.Defense = -1;
}

UAnimSequenceBase* UOpenStanceCombatDebugSubsystem::PickReactionClip(int32 Index, const FOpenStanceFighterSim& Fighter, float& OutTime, float& OutBlend,
	bool& bOutMirror)
{
	FReactionView& View = ReactionView[Index];
	const UWorld* World = GetWorld();
	const float Delta = bCameraHeld || !World ? 0.0f : FMath::Min(World->GetDeltaSeconds(), 0.1f);
	const EOpenStanceCombatState State = Fighter.State.CombatState;
	const bool bRightLead = Fighter.State.Stance == EOpenStanceStance::RightLead;

	// A defence held with LT: its clip to the peak, held while LT is, then played out once released.
	if (State == EOpenStanceCombatState::ActiveDefense && Sim.Match.IsPlayLive())
	{
		const int32 Guarding = static_cast<int32>(Fighter.Guarding);
		if (Guarding >= 0 && Guarding < UE_ARRAY_COUNT(DefenseClipInfo) && View.Defense != Guarding)
		{
			const FReactionClipInfo& Info = DefenseClipInfo[Guarding];
			if (UAnimSequenceBase* Clip = MotionClip(Info.Name))   // held in MotionClips
			{
				View.Clip = Clip;
				View.Time = Info.Start;
				View.Peak = Info.Peak;
				View.End = FMath::Min(Info.End, Clip->GetPlayLength());
				View.bMirror = !bRightLead;
				View.Defense = Guarding;
				OutBlend = 0.08f;
				OutTime = View.Time;
				bOutMirror = View.bMirror;
				return View.Clip;
			}
		}
		if (View.Defense >= 0 && View.Clip)
		{
			// Up to its peak as fast as the match raises it (the clip's own rise took about 0.7 s, and the blocks the match
			// takes come from the limbs it shows): the high block in this fighter's raise time, the others in
			// DefenseRaiseSeconds. Then held, and played out at its own speed once released.
			const FReactionClipInfo& Info = DefenseClipInfo[View.Defense];
			const float Raise = FMath::Max(Fighter.Guarding == EOpenStanceGuarding::HighBlock ? Fighter.HighBlockRaiseSeconds : 0.0f, DefenseRaiseSeconds);
			const float Rate = View.Peak >= 0.0f ? FMath::Max(1.0f, (Info.Peak - Info.Start) / Raise) : 1.0f;
			View.Time = View.Peak >= 0.0f ? FMath::Min(View.Time + Delta * Rate, View.Peak) : View.Time + Delta;
			if (View.Time < View.End)
			{
				OutBlend = 0.0f;
				OutTime = View.Time;
				bOutMirror = View.bMirror;
				return View.Clip;
			}
		}
		return nullptr;
	}
	// Released: what was held plays out like a reaction, from where its clip comes back down through the held pose if it
	// goes on past it (released on the way up, as far before that as the rise was short of the peak).
	const int32 Released = View.Defense;
	View.Defense = -1;
	if (!View.Clip)
	{
		return nullptr;
	}
	if (Released >= 0 && Released < UE_ARRAY_COUNT(DefenseClipInfo))
	{
		const FReactionClipInfo& Info = DefenseClipInfo[Released];
		if (Info.Resume >= 0.0f && Info.Peak >= 0.0f && View.Time < Info.Resume)
		{
			View.Time = Info.Resume + FMath::Max(0.0f, Info.Peak - View.Time);
		}
	}

	// Moving, switching or knocked down ends it (a hit reaction or a stagger holds the fighter while it lasts).
	const bool bHeld = State == EOpenStanceCombatState::HitReaction || State == EOpenStanceCombatState::Staggered;
	const FOpenStanceMotionState& Motion = Fighter.Motion;
	const bool bMoving = Motion.Velocity.Size() > TravelMinSpeed || Motion.DashRemaining > 0.0f || Motion.bSwitching;
	if (State == EOpenStanceCombatState::KnockedDown || State == EOpenStanceCombatState::Recovering || (!bHeld && bMoving))
	{
		View.Clip = nullptr;
		return nullptr;
	}
	const bool bNew = View.Time <= 0.0f || ShownAnimation[Index] != (View.bMirror ? MirrorClip(View.Clip) : View.Clip);
	View.Time += Delta;
	if (View.Time >= View.End)
	{
		View.Clip = nullptr;
		return nullptr;
	}
	// A hit snaps in; it then plays on its own clock.
	OutBlend = bNew ? 0.06f : 0.0f;
	OutTime = View.Time;
	bOutMirror = View.bMirror;
	return View.Clip;
}

void UOpenStanceCombatDebugSubsystem::UpdateTechniqueTravel(int32 Index, const FVector& Base, const FOpenStanceFighterSim& Fighter,
	const FOpenStanceAttackRequest* Attack, bool bFlipped)
{
	// A captured back-leg or spinning kick carries the body forward in the clip itself: the hips go 40 to 63 cm toward
	// the opponent and the kicking leg lands in front. The match kept the fighter where the kick started, so the body ran
	// ahead of it (the foot went through the opponent) and slid back as the kick blended into the guard. Here the match
	// position follows the clip's hips while a captured technique shows (FOpenStanceMatchSim::MoveFighterWithTechnique,
	// which stops short of the clinch's contact range), and the mesh is held back by all the clip has carried them: the
	// hips go where the match goes. Unhindered that is the capture's own motion; close in, the hips stop at contact range
	// instead of running into the opponent. When the technique ends, the hold eases out over the blend into the guard,
	// whose hips are back over the feet, so they stay put. The ease follows the hips themselves, not a clock: it holds the
	// mesh back by what the clip still carries until the guard has blended in, then lets go of what little is left. On a
	// clock it ran a frame ahead of the pose (the pose is a frame behind), which at a low frame rate is the whole blend: the
	// hold was gone while the kick still had the hips half a metre forward, into the opponent (Tools/Unreal/check_techniques.py).
	USkeletalMeshComponent* Body = FighterBodies.IsValidIndex(Index) ? FighterBodies[Index].Get() : nullptr;
	if (!Body || !FighterPivots.IsValidIndex(Index))
	{
		return;
	}
	FTechniqueTravel& T = Travel[Index];
	// Not in the greybox proof (os.PlayProof): it replays recorded input and checks the positions of a match with no
	// bodies. The showcase plays through the same replay (bPlayingProof with bShowcase) and does travel.
	const bool bCaptured = Attack && !Attack->bFake && !bFlipped && !(bPlayingProof && !bShowcase)
		&& !Attack->Row.ResolveMontage(Attack->Leg, Attack->LegRole == EOpenStanceLegRole::Lead, false).IsNull();
	const int32 Serial = Fighter.Machine.GetAttackSerial();
	const UWorld* World = GetWorld();
	const float Delta = World ? World->GetDeltaSeconds() : 1.0f / 60.0f;

	// A technique that has ended (or a new one): what the match moved becomes an offset that follows the hips out.
	if (T.bActive && (!bCaptured || Serial != T.Serial))
	{
		T.ResidualStart = T.CurrentResidual() + T.Held;
		T.ResidualAge = 0.0f;
		T.Applied = FVector2D::ZeroVector;
		T.Held = FVector2D::ZeroVector;
		T.bActive = false;
		T.bFollowing = !T.ResidualStart.IsNearlyZero(0.01);
		T.Following = T.ResidualStart;
	}
	else
	{
		T.ResidualAge += Delta;
	}

	const FVector Pelvis = Body->GetBoneLocation(TEXT("pelvis"), EBoneSpaces::ComponentSpace);
	if (T.bFollowing)
	{
		// How far the clip still has the hips forward of where the technique started, along the hold: the hold matches it,
		// so the hips stay over the match position while the guard blends in (never more than the hold it started from).
		const FVector Carried = Body->GetComponentTransform().TransformVector(Pelvis - T.PelvisStart);
		const FVector2D Direction = T.ResidualStart.GetSafeNormal();
		const double Along = FMath::Clamp(FVector2D::DotProduct(FVector2D(Carried.X, Carried.Y), Direction), 0.0, T.ResidualStart.Size());
		T.Following = Direction * Along;
		// The guard is on screen and its blend has run (a guard in the other lead can leave the hips a few cm off where the
		// technique started): ease the rest out as before. A new technique does the same before it measures from its pose.
		const bool bGuardShown = !T.Clip.IsValid() || ShownAnimation[Index] != T.Clip.Get();
		if ((bGuardShown && T.ResidualAge >= BlendOutOfTechnique) || (bCaptured && Serial != T.Serial))
		{
			T.ResidualStart = T.Following;
			T.ResidualAge = 0.0f;
			T.bFollowing = false;
		}
	}
	if (bCaptured)
	{
		if (!T.bActive)
		{
			T.bActive = true;
			T.Serial = Serial;
			T.PelvisStart = Pelvis;   // the pose on screen as the technique starts: the guard it is thrown from
			T.Clip = nullptr;
		}
		if (ShownAnimation[Index])
		{
			T.Clip = ShownAnimation[Index];   // the clip on screen (a frame behind): the guard replaces it once it has ended
		}
		// How far the clip has carried the hips, in the match's plane (the pose is the one last evaluated: a frame behind).
		const FVector Carried = Body->GetComponentTransform().TransformVector(Pelvis - T.PelvisStart);
		const FVector2D Want(Carried.X, Carried.Y);
		T.Applied += Sim.MoveFighterWithTechnique(Index, Want - T.Applied);
		T.Held = Want;
	}

	const FVector2D Offset = T.Held + T.CurrentResidual();
	if (!Offset.IsNearlyZero(0.01))
	{
		FighterPivots[Index]->SetWorldLocation(Base - FVector(Offset.X, Offset.Y, 0.0));
	}
}

FVector2D UOpenStanceCombatDebugSubsystem::FTechniqueTravel::CurrentResidual() const
{
	if (bFollowing)
	{
		return Following;
	}
	// The same smoothstep and time as the clip's blend into the guard, so the hips stay put while both run.
	const float A = FMath::Clamp(ResidualAge / FMath::Max(BlendOutOfTechnique, 0.01f), 0.0f, 1.0f);
	return ResidualStart * (1.0f - A * A * (3.0f - 2.0f * A));
}

void UOpenStanceCombatDebugSubsystem::UpdateFighterMesh(int32 Index, const FVector& Base, const FQuat& BodyRotation, const FOpenStanceFighterSim& Fighter,
	const FOpenStanceAttackRequest* Attack, float Overall)
{
	if (!FighterBodies.IsValidIndex(Index) || !FighterPivots.IsValidIndex(Index))
	{
		return;
	}
	USkeletalMeshComponent* Body = FighterBodies[Index];
	if (UpdateFall(Index, Fighter))
	{
		ShownAnimation[Index] = nullptr;
		// Down, the fall drives the body: nothing from before the fall carries on (the guard's tuck and placed hands had
		// pulled a lying fighter's hands toward a face that was no longer there, switching cheeks every few frames, and the
		// technique the fall cut short played on once the fighter was up).
		PlayOut[Index] = FTechniquePlayOut();
		if (UOpenStanceFighterAnimInstance* Anim = Cast<UOpenStanceFighterAnimInstance>(Body->GetAnimInstance()))
		{
			Anim->SetGuardTuck(0.0f);
			Anim->ShowGuardLayer(nullptr, nullptr, 0.0f);
			Anim->SetKickReach(nullptr, false, 0.0f, 0.0f);
			Anim->SetKickContact(UOpenStanceFighterAnimInstance::FKickContact());
			Anim->SetPunchReach(nullptr, 0.0f, FVector::ZeroVector);
		}
		return;
	}
	FighterPivots[Index]->SetWorldLocationAndRotation(Base, BodyRotation);
	const bool bRightLead = Fighter.State.Stance == EOpenStanceStance::RightLead;
	// A technique clip (not the placeholder stance) was showing: the guard comes back in a little slower.
	// (The captured techniques are under /Animation/Mocap, the placeholders under /Moves.)
	const UAnimSequenceBase* Shown = ShownAnimation[Index];
	const bool bWasTechnique = Shown && !Shown->GetName().StartsWith(TEXT("AS_Placeholder_Stance"))
		&& (Shown->GetPathName().Contains(TEXT("/Moves/")) || (PlayOut[Index].Clip.Get() == Shown));

	UAnimSequenceBase* Clip = nullptr;
	float Time = 0.0f;
	float Blend = BlendStance;
	bool bMirror = false;
	bool bKick = false;
	if (Attack)
	{
		// The lead leg (the default throw; RT throws the back leg) plays the row's lead-leg capture where it has one. The
		// leg's role is the one it had when the attack started: a back-leg kick lands with the sides switched, and asking the
		// stance then swapped to the lead-leg capture halfway through the recovery.
		const bool bLeadLeg = Attack->LegRole == EOpenStanceLegRole::Lead;
		UAnimMontage* Montage = Attack->Row.ResolveMontage(Attack->Leg, bLeadLeg, true).LoadSynchronous();
		Clip = MontageClip(Montage);
		if (Clip)
		{
			// A feint only gets as far as the chamber.
			const float Fraction = Attack->bFake ? 0.5f * FMath::Clamp(Overall, 0.0f, 1.0f) : FMath::Clamp(Overall, 0.0f, 1.0f);
			Time = Fraction * Clip->GetPlayLength();
			// The placeholder clips are authored right-leg from a left-lead stance, so a left-leg throw plays them mirrored.
			// A row's captured montage for the throwing leg is already that leg's (AM_<Row>_Left is the capture's
			// mirror, Tools/Unreal/import_mocap_takes.py) and plays as it is.
			const bool bCapturedForLeg = !(Attack->Leg == EOpenStanceLegSide::Left ? Attack->Row.LeftLegMontage : Attack->Row.RightLegMontage).IsNull()
				|| !(Attack->Leg == EOpenStanceLegSide::Left ? Attack->Row.LeftLegLeadMontage : Attack->Row.RightLegLeadMontage).IsNull();
			bMirror = Attack->Leg == EOpenStanceLegSide::Left && !bCapturedForLeg;
			Blend = BlendIntoTechnique;
			bKick = Attack->Row.Limb == EOpenStanceStrikeLimb::FootGuard;
		}
	}
	if (Clip)
	{
		MotionView[Index].OneShot = nullptr;   // a technique cuts a step or switch short
		ReactionView[Index].Clip = nullptr;    // and a reaction (a minor hit does not stop it, GDD 8.10)
		ReactionView[Index].Defense = -1;
		PlayOut[Index].Clip = Clip;
		PlayOut[Index].Time = Time;
		PlayOut[Index].bMirror = bMirror;
		PlayOut[Index].bKick = bKick;
		PlayOut[Index].bPlaying = false;
		PlayOut[Index].Attack = *Attack;
	}
	// Footwork in play (the travel loops and the dash steps) keeps the guard's arms, as a kick does: the captured footwork
	// was moved in one guard and some takes carry the arms away from it (Strafe_Left held the rear arm out at the shoulder).
	// The side switch and the opening ceremony keep their captured arms.
	bool bFootwork = false;
	bool bGuardArms = false;   // the arms show the guard (its clip, or its layer over footwork or a kick): the elbows tuck
	bool bArmsRightLead = bRightLead;   // which lead the guard's arms show: the rear hand is the left one in right lead
	// A hit reaction, a block or evade, or a defence held with LT, before footwork and the guard.
	if (!Clip)
	{
		Clip = PickReactionClip(Index, Fighter, Time, Blend, bMirror);
		if (Clip)
		{
			MotionView[Index].OneShot = nullptr;
		}
	}
	// A technique a stop in play cut short (the knockdown it scored, the end of the round) plays on to its end, the kick
	// coming down and the fighter landing as captured, before the guard comes back. Anything else that shows ends it.
	bool bPlayingOut = false;
	if (Clip != PlayOut[Index].Clip.Get())
	{
		FTechniquePlayOut& Out = PlayOut[Index];
		UAnimSequenceBase* Cut = Out.Clip.Get();
		const bool bUnhurt = Fighter.State.CombatState == EOpenStanceCombatState::IdleMovement;
		if (!Clip && Cut && bUnhurt && (Out.bPlaying || !Sim.Match.IsPlayLive()) && Out.Time < Cut->GetPlayLength() - 0.02f)
		{
			const UWorld* World = GetWorld();
			Out.Time += bCameraHeld || !World ? 0.0f : FMath::Min(World->GetDeltaSeconds(), 0.1f);
			Out.bPlaying = true;
			Clip = Cut;
			Time = FMath::Min(Out.Time, Cut->GetPlayLength());
			bMirror = Out.bMirror;
			bKick = Out.bKick;
			Blend = 0.0f;
			bPlayingOut = true;
		}
		else
		{
			Out.Clip = nullptr;
			Out.bPlaying = false;
		}
	}
	if (!Clip)
	{
		Clip = PickMotionClip(Index, Fighter, Time, Blend, bMirror);
		// A guard change is captured with its own arm motion between the two guards: no guard's arms are laid over it.
		bFootwork = Clip && Sim.Match.IsPlayLive() && !Clip->GetName().Contains(TEXT("StanceSwitch")) && !Clip->GetName().Contains(TEXT("GuardChange"));
		if (Clip && bWasTechnique)
		{
			Blend = BlendOutOfTechnique;
		}
	}
	if (!Clip)
	{
		Clip = PickGuardClip(Index, Fighter, Time, Blend);
		bGuardArms = Clip != nullptr;
		// The captured guards are recorded right lead.
		bMirror = !bRightLead;
		if (bWasTechnique)
		{
			Blend = BlendOutOfTechnique;
		}
	}
	if (!Clip)
	{
		// No captured guard: the placeholder stance, authored left lead.
		Clip = StanceAnimation;
		const UWorld* World = GetWorld();
		Time = World && Clip ? FMath::Fmod(static_cast<float>(World->GetTimeSeconds()), FMath::Max(Clip->GetPlayLength(), 0.01f)) : 0.0f;
		bMirror = bRightLead;
	}
	if (!Clip)
	{
		return;
	}
	// The mirror cases play the clip's mirrored copy; only without one does the fighter fall back to a -1 scale across
	// its own left-right axis (the mesh's X).
	UAnimSequenceBase* Mirrored = bMirror ? MirrorClip(Clip) : nullptr;
	if (Mirrored)
	{
		Time = Time / FMath::Max(Clip->GetPlayLength(), 0.01f) * Mirrored->GetPlayLength();
		Clip = Mirrored;
	}
	const bool bFlipped = bMirror && !Mirrored;
	if (FighterIsInPieces(Body) && !FallView[Index].bRagdoll)
	{
		// The arm push cannot run under a negative scale: off while the fighter is flipped, back on when it is not.
		const bool bPushOn = UOpenStanceArmPush::IsArmPushOn(Body);
		if (bFlipped && bPushOn)
		{
			SetPiecesArmPush(Body, false);
			UE_LOG(LogOpenStanceCombat, Display, TEXT("FighterPiece %d ArmPush off while flipped (physics state %d)"), Index, Body->IsPhysicsStateCreated() ? 1 : 0);
		}
		Body->SetRelativeScale3D(FVector(bFlipped ? -1.0 : 1.0, 1.0, 1.0));
		if (!bFlipped && !bPushOn && CVarFighterArmPush.GetValueOnGameThread() != 0 && !ArmPushFailed.Contains(Body))
		{
			const FString Result = SetPiecesArmPush(Body, true);
			if (Result.StartsWith(TEXT("ERROR")) || Result.StartsWith(TEXT("arm push:")))
			{
				ArmPushFailed.Add(Body);
			}
			UE_LOG(LogOpenStanceCombat, Display, TEXT("FighterPiece %d ArmPush %s"), Index, *Result);
		}
	}
	else
	{
		Body->SetRelativeScale3D(FVector(bFlipped ? -1.0 : 1.0, 1.0, 1.0));
	}
	UpdateTechniqueTravel(Index, Base, Fighter, bPlayingOut ? &PlayOut[Index].Attack : Attack, bMirror && !Mirrored);
	if (UOpenStanceFighterAnimInstance* Anim = Cast<UOpenStanceFighterAnimInstance>(Body->GetAnimInstance()))
	{
		Anim->ShowClip(Clip, Time, Blend);
		// A kick reaches the height the match gives it from the defender's body, so a difference in height never makes it
		// miss or land in the wrong zone: a head kick the defender's real head, plus what this fighter's Flexibility allows
		// (FOpenStanceHitRegistry::HeadKickHeightCm), a body kick the defender's protector (TrunkKickHeightCm). The kicking
		// leg bends to it around the impact, which the clip (retimed to the row's phases) puts in the middle of the active
		// phase. Not for a feint.
		UAnimSequenceBase* ReachClip = nullptr;
		bool bReachLeft = false;
		float ReachImpact = 0.0f, ReachTarget = 0.0f;
		if (Attack && bKick && !Attack->bFake)
		{
			const FOpenStanceMoveRow& Row = Attack->Row;
			ReachClip = Clip;
			ReachImpact = Clip->GetPlayLength() * (Row.StartupSeconds + 0.5f * Row.ActiveSeconds) / FMath::Max(Row.GetTotalSeconds(), 0.01f);
			// Under a -1 scale (no mirrored clip) the skeleton's legs show the other way round.
			bReachLeft = (Attack->Leg == EOpenStanceLegSide::Left) != (bMirror && !Mirrored);
			const float KickHeight = Row.Target == EOpenStanceTarget::Head ? Fighter.HeadKickHeightCm : Fighter.TrunkKickHeightCm;
			ReachTarget = KickHeight / FMath::Max(static_cast<float>(FMath::Abs(Body->GetComponentScale().Z)), 0.01f);
		}
		// The contact stop: the opponent's protector (on their animated spine) and head ball, in this fighter's component
		// space, sized as hit registration sizes them (FOpenStanceHitTuning) with half the foot guard: the guard touches
		// the zone and scores, the leg never passes through or behind the body.
		UOpenStanceFighterAnimInstance::FKickContact Contact;
		const USkeletalMeshComponent* Opponent = FighterBodies.IsValidIndex(1 - Index) ? FighterBodies[1 - Index].Get() : nullptr;
		// The opponent's legs, kick or not: a kicking foot passes beside them below the belt, and no leg of this fighter's
		// goes into them (a kick's knee coming down, its blend back to the guard).
		if (Opponent && Opponent->IsVisible() && Opponent->GetBoneIndex(TEXT("thigh_l")) != INDEX_NONE)
		{
			const FTransform Me = Body->GetComponentTransform();
			const float Scale = FMath::Max(static_cast<float>(FMath::Abs(Me.GetScale3D().Z)), 0.01f);
			const float Height = Sim.Fighters[1 - Index].GetBody().HeightCm;
			static const FName LegBones[2][4] = { { TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l"), TEXT("ball_l") },
				{ TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r"), TEXT("ball_r") } };
			for (int32 Side = 0; Side < 2; ++Side)
			{
				for (int32 Bone = 0; Bone < 4; ++Bone)
				{
					Contact.Leg[Side][Bone] = Me.InverseTransformPosition(Opponent->GetBoneLocation(LegBones[Side][Bone]));
				}
			}
			Contact.ThighRadius = (0.05f * Height + 0.5f * Sim.Hits.FootGuardRadiusCm) / Scale;
			Contact.ShinRadius = (0.035f * Height + 0.5f * Sim.Hits.FootGuardRadiusCm) / Scale;
			// The dobok's trouser legs: a thigh's about 9% of the height out from its bone, a shin's 7%; the bare foot 3%.
			const float MyHeight = Fighter.GetBody().HeightCm;
			static constexpr float LegFraction[3] = { 0.09f, 0.07f, 0.03f };
			for (int32 Part = 0; Part < 3; ++Part)
			{
				Contact.LegRadius[Part] = LegFraction[Part] * Height / Scale;
				Contact.OwnLegRadius[Part] = LegFraction[Part] * MyHeight / Scale;
			}
			Contact.Opponent = Me.InverseTransformPosition(Opponent->GetBoneLocation(TEXT("pelvis")));
			Contact.bLegs = true;
		}
		if (ReachClip && Opponent && Opponent->IsVisible() && Opponent->GetBoneIndex(TEXT("spine_04")) != INDEX_NONE)
		{
			const FTransform Me = Body->GetComponentTransform();
			const float Scale = FMath::Max(static_cast<float>(FMath::Abs(Me.GetScale3D().Z)), 0.01f);
			const float Height = Sim.Fighters[1 - Index].GetBody().HeightCm;
			const FOpenStanceHitTuning& Hits = Sim.Hits;
			const FVector Spine = Opponent->GetBoneLocation(TEXT("spine_04"));
			const double Floor = Opponent->GetComponentLocation().Z;
			// The opponent's kick targets (their sockets): the head ball the foot stops on and aims at, the protector front
			// a body kick aims at.
			FVector HeadTarget, BodyTarget;
			GetKickTargets(1 - Index, HeadTarget, BodyTarget);
			Contact.TrunkAxis = Me.InverseTransformPosition(Spine);
			Contact.Head = Me.InverseTransformPosition(HeadTarget);
			Contact.BodyAim = Me.InverseTransformPosition(BodyTarget);
			Contact.AimRadius = 0.5f * Hits.FootGuardRadiusCm / Scale;
			Contact.TrunkRadius = (Hits.TrunkRadiusFraction * Height + 0.5f * Hits.FootGuardRadiusCm) / Scale;
			Contact.HeadRadius = (Hits.HeadRadiusFraction * Height + 0.5f * Hits.FootGuardRadiusCm) / Scale;
			Contact.BeltZ = Me.InverseTransformPosition(FVector(Spine.X, Spine.Y, Floor + Hits.BeltLineFraction * Height)).Z;
			Contact.HeadBottomZ = Me.InverseTransformPosition(FVector(Spine.X, Spine.Y, Floor + Hits.HeadBottomFraction * Height)).Z;
			Contact.bValid = true;
			// A head kick goes to the head target itself (where its head ball scores), plus what Flexibility allows over the
			// head's middle: the match's height for it is the head zone's middle by fractions, which a tall opponent's real
			// head sits well above.
			if (Attack->Row.Target == EOpenStanceTarget::Head)
			{
				const float Overshoot = FMath::Max(0.0f, Fighter.HeadKickHeightCm - 0.5f * (Hits.HeadBottomFraction + 1.0f) * Height);
				ReachTarget = Contact.Head.Z + Overshoot / Scale;
			}
		}
		// A technique playing out after a stop keeps the reach and contact it had, which ease out after the impact.
		if (!bPlayingOut)
		{
			Anim->SetKickReach(ReachClip, bReachLeft, ReachImpact, ReachTarget);
			Anim->SetKickContact(Contact);
		}
		// A punch goes to the opponent's protector front (their KickTarget_Body), whatever the difference in height: the
		// glove reaches it in the middle of the active phase. Not for a feint.
		{
			UAnimSequenceBase* PunchClip = nullptr;
			float PunchImpact = 0.0f;
			FVector PunchAim = FVector::ZeroVector;
			FVector HeadTarget, BodyTarget;
			if (Attack && !Attack->bFake && Attack->Row.Technique == EOpenStanceTechnique::Punch && Opponent && Opponent->IsVisible()
				&& GetKickTargets(1 - Index, HeadTarget, BodyTarget))
			{
				const FOpenStanceMoveRow& Row = Attack->Row;
				PunchClip = Clip;
				PunchImpact = Clip->GetPlayLength() * (Row.StartupSeconds + 0.5f * Row.ActiveSeconds) / FMath::Max(Row.GetTotalSeconds(), 0.01f);
				PunchAim = Body->GetComponentTransform().InverseTransformPosition(BodyTarget);
			}
			if (!bPlayingOut)
			{
				Anim->SetPunchReach(PunchClip, PunchImpact, PunchAim);
			}
		}
		// A kick is thrown from whatever guard the fighter holds, and holds it: the arms keep the guard loop (in the
		// fighter's stance) that would show without the kick, on its own clock, so they run on unbroken in and out.
		// Not with a -1 scale (no mirrored clip): the guard would be mirrored with the kick.
		if ((bKick || bFootwork) && !(bMirror && !Mirrored) && CVarGuardArmLayer.GetValueOnGameThread() != 0)
		{
			float GuardTime = 0.0f, GuardBlend = 0.0f;
			UAnimSequenceBase* Guard = PickGuardClip(Index, Fighter, GuardTime, GuardBlend);
			// The guard the kick was thrown from, all through it: a back-leg or spinning kick changes the stance when it
			// lands, and switching the layer to the other stance's guard then swung both arms across (60 cm in a frame).
			// Footwork holds the guard of the stance the fighter is in.
			bool bGuardRightLead = bRightLead;
			if (bKick)
			{
				const int32 Serial = Fighter.Machine.GetAttackSerial();
				if (LayerSerial[Index] != Serial)
				{
					LayerSerial[Index] = Serial;
					bLayerRightLead[Index] = bRightLead;
				}
				bGuardRightLead = bLayerRightLead[Index];
			}
			if (Guard && !bGuardRightLead)
			{
				// The captured guards are recorded right lead.
				UAnimSequenceBase* Left = MirrorClip(Guard);
				GuardTime = Left ? GuardTime / FMath::Max(Guard->GetPlayLength(), 0.01f) * Left->GetPlayLength() : GuardTime;
				Guard = Left;
			}
			Anim->ShowGuardLayer(Guard ? Clip : nullptr, Guard, GuardTime, bKick);
			bGuardArms |= Guard != nullptr;
			bArmsRightLead = bGuardRightLead;
		}
		// The Low guard's elbows come down and its rear hand off the hip (the capture rested it there). The other guards
		// show their captured arms: compared front on with the reference footage, the tuck raised the Cross guard's rear
		// elbow and stood the Mixed guard's high forearm up against the mouth. A punch, a reaction, a held defence or the
		// ceremony keeps its own arms.
		const bool bTuck = bGuardArms && Fighter.State.Guard == EOpenStanceGuard::Low;
		Anim->SetGuardTuck(bTuck ? 1.0f : 0.0f, bArmsRightLead ? 0 : 1);
	}
	ShownAnimation[Index] = Clip;
}

void UOpenStanceCombatDebugSubsystem::DestroyBodies()
{
	for (AActor* Actor : BodyActors)
	{
		if (IsValid(Actor))
		{
			Actor->Destroy();
		}
	}
	BodyActors.Reset();
	BodyParts.Reset();
	BodyMaterials.Reset();
	FighterPivots.Reset();
	FighterBodies.Reset();
	ShownAnimation[0] = ShownAnimation[1] = nullptr;
	if (IsValid(RefereeActor))
	{
		RefereeActor->Destroy();
	}
	RefereeActor = nullptr;
	RefereeBody = nullptr;
	RefereeShownClip = nullptr;
}

void UOpenStanceCombatDebugSubsystem::BuildReferee()
{
	UWorld* World = GetWorld();
	const FString Name = FOpenStanceReferee::GetRefereeName(Referee.GetRefereeIndex());
	const auto RefereeMesh = [&Name](const TCHAR* Part)
	{
		return LoadObject<USkeletalMesh>(nullptr, *FString::Printf(TEXT("/Game/Characters/Officials/Export/MH_Referee_%s_%s.MH_Referee_%s_%s"), *Name, Part, *Name, Part),
			nullptr, LOAD_NoWarn | LOAD_Quiet);
	};
	// The body and head apart, each in its own skin (Tools/Unreal/make_referee_materials.py); the merged _FullBody, which
	// has one material for both, only when they are missing.
	USkeletalMesh* HeadMesh = RefereeMesh(TEXT("Head"));
	USkeletalMesh* Mesh = HeadMesh ? RefereeMesh(TEXT("Body")) : nullptr;
	if (!Mesh)
	{
		HeadMesh = nullptr;
		Mesh = RefereeMesh(TEXT("FullBody"));
	}
	if (!World || !Mesh)
	{
		UE_LOG(LogTemp, Warning, TEXT("Greybox: referee %s unavailable; the match runs without one on the mat."), *Name);
		return;
	}
	RefereeActor = World->SpawnActor<AActor>();
	USceneComponent* Root = NewObject<USceneComponent>(RefereeActor, TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	RefereeActor->SetRootComponent(Root);
	Root->RegisterComponent();
	RefereeBody = NewObject<USkeletalMeshComponent>(RefereeActor, TEXT("RefereeBody"));
	RefereeBody->SetSkeletalMesh(Mesh);
	RefereeBody->SetupAttachment(Root);
	// The same skeleton and facing as the fighters: the mesh faces +Y, the actor's forward is +X.
	RefereeBody->SetRelativeRotation(FRotator(0.0, -90.0, 0.0));
	RefereeBody->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RefereeBody->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	// The fighters' anim instance: it crossfades from one clip to the next (and breathes). No protector, so it leaves
	// the arms as the clips have them.
	RefereeBody->SetAnimationMode(EAnimationMode::AnimationBlueprint);
	RefereeBody->SetAnimInstanceClass(UOpenStanceFighterAnimInstance::StaticClass());
	RefereeBody->RegisterComponent();
	if (HeadMesh)
	{
		// The head follows the body's pose by bone name (its face bones keep their rest pose).
		USkeletalMeshComponent* Head = NewObject<USkeletalMeshComponent>(RefereeActor, TEXT("RefereeHead"));
		Head->SetSkeletalMesh(HeadMesh);
		Head->SetupAttachment(RefereeBody);
		Head->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Head->RegisterComponent();
		Head->SetLeaderPoseComponent(RefereeBody);
		// Hair, eyebrows and facial hair: MetaHuman grooms, coloured per referee (Tools/Unreal/make_referee_grooms.py).
		// They ride the head bone rigidly (the bindings' transfer does not take on these newer heads; the bindings name
		// the grooms and keep them cooked), each fitted from the head it is authored on onto this head at its bind pose:
		// anchored between the eyes and scaled by the height from the eyes to the crown, relative to the head bone's
		// bind pose so the hair follows the face wherever the body's clips put the head. MetaHuman's grooms are
		// authored on one of two heads, named per referee and slot in DefaultGame.ini [OpenStance.RefereeGrooms]
		// (Tools/Unreal/make_referee_grooms.py): its older groom head, or MetaHuman Creator's default head.
		const FReferenceSkeleton& RefSkeleton = HeadMesh->GetRefSkeleton();
		const auto BindPose = [&RefSkeleton](const TCHAR* Bone)
		{
			const int32 Index = RefSkeleton.FindBoneIndex(Bone);
			return Index == INDEX_NONE ? FTransform::Identity : FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkeleton, Index);
		};
		const FVector Eyes = (BindPose(TEXT("FACIAL_L_Eye")).GetLocation() + BindPose(TEXT("FACIAL_R_Eye")).GetLocation()) * 0.5;
		const FBoxSphereBounds HeadBounds = HeadMesh->GetBounds();
		const double Crown = HeadBounds.Origin.Z + HeadBounds.BoxExtent.Z;
		const FTransform HeadBind = BindPose(TEXT("head"));
		const auto FitFor = [&](const TCHAR* Slot)
		{
			FString Space;
			const bool bLegacy = GConfig && GConfig->GetString(TEXT("OpenStance.RefereeGrooms"), *FString::Printf(TEXT("%s_%s"), *Name, Slot), Space, GGameIni)
				&& Space == TEXT("Legacy");
			// the authoring head's eye midpoint and crown (cm)
			const FVector GroomEyes = bLegacy ? FVector(0.0, 7.99, 149.01) : FVector(0.0, 9.3, 160.0);
			const double GroomCrown = bLegacy ? 159.9 : 171.6;
			const double Scale = FMath::Clamp((Crown - Eyes.Z) / (GroomCrown - GroomEyes.Z), 0.7, 1.4);
			return FTransform(FQuat::Identity, Eyes - GroomEyes * Scale, FVector(Scale)).GetRelativeTransform(HeadBind);
		};
		for (const TCHAR* Slot : { TEXT("Hair"), TEXT("Eyebrows"), TEXT("Mustache"), TEXT("Beard") })
		{
			const FString Base = FString::Printf(TEXT("/Game/Characters/Officials/Grooms/%s/"), *Name);
			const FString BindingName = FString::Printf(TEXT("GB_Referee_%s_%s"), *Name, Slot);
			UGroomBindingAsset* Binding = LoadObject<UGroomBindingAsset>(nullptr, *(Base + BindingName + TEXT(".") + BindingName), nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (!Binding || !Binding->GetGroom())
			{
				continue;
			}
			UGroomComponent* Groom = NewObject<UGroomComponent>(RefereeActor, FName(*FString::Printf(TEXT("Referee%s"), Slot)));
			Groom->SetGroomAsset(Binding->GetGroom());
			Groom->SetupAttachment(Head, TEXT("head"));
			Groom->SetRelativeTransform(FitFor(Slot));
			Groom->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			for (int32 Index = 0; Index < 4; ++Index)
			{
				const FString MaterialName = FString::Printf(TEXT("MI_Referee_%s_%s_%d"), *Name, Slot, Index);
				if (UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, *(Base + MaterialName + TEXT(".") + MaterialName), nullptr, LOAD_NoWarn | LOAD_Quiet))
				{
					Groom->SetMaterial(Index, Material);
				}
			}
			Groom->RegisterComponent();
		}
	}
	// The referee's outfit, each piece following the body's pose.
	for (const TCHAR* Piece : { TEXT("Shirt"), TEXT("Trousers"), TEXT("Shoes"), TEXT("Belt"), TEXT("Tie") })
	{
		USkeletalMesh* Garment = LoadObject<USkeletalMesh>(nullptr, *FString::Printf(TEXT("/Game/Characters/Officials/Outfits/%s/SK_Referee_%s.SK_Referee_%s"), *Name, Piece, Piece),
			nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Garment)
		{
			continue;
		}
		USkeletalMeshComponent* Part = NewObject<USkeletalMeshComponent>(RefereeActor, FName(*FString::Printf(TEXT("Referee%s"), Piece)));
		Part->SetSkeletalMesh(Garment);
		Part->SetupAttachment(RefereeBody);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->RegisterComponent();
		Part->SetLeaderPoseComponent(RefereeBody);
	}
	RefereeShownClip = nullptr;
	UE_LOG(LogTemp, Display, TEXT("Greybox: referee %s"), *Name);
}

void UOpenStanceCombatDebugSubsystem::UpdateReferee(float DeltaSeconds)
{
	Referee.Update(DeltaSeconds, Sim, PlayerIndex);
	for (const FOpenStanceRefereeCall& Call : Referee.GetNewCalls())
	{
		PlayRefereeVoice(Call);
	}
	if (!IsValid(RefereeActor) || !RefereeBody)
	{
		return;
	}
	const FVector2D Facing = Referee.GetFacing();
	RefereeActor->SetActorLocationAndRotation(ToWorld(Referee.GetPosition()), FRotator(0.0, FMath::RadiansToDegrees(FMath::Atan2(Facing.Y, Facing.X)), 0.0));

	// The gesture's clip; the mirrored copy when the arm on the named fighter's side is the left. Each referee has
	// their own set, built on their body (Tools/Blender/build_placeholder_referee.py --referee); the shared set is the
	// fallback. Idle is a breathing loop; a gesture moves into its pose once and holds it.
	static const TCHAR* PoseNames[] = { TEXT("Idle"), TEXT("Attention"), TEXT("Bow"), TEXT("Ready"), TEXT("Start"), TEXT("Separate"), TEXT("Stop"),
		TEXT("Point"), TEXT("Count"), TEXT("RaiseWinner") };
	const EOpenStanceRefereePose Pose = Referee.GetPose();
	const FString PoseName = FString::Printf(TEXT("%s%s"), PoseNames[static_cast<int32>(Pose)], Referee.IsGestureRight() ? TEXT("") : TEXT("_Mirror"));
	const FString RefereeName = FOpenStanceReferee::GetRefereeName(Referee.GetRefereeIndex());
	const FString Own = FString::Printf(TEXT("AS_Placeholder_Referee_%s_%s"), *RefereeName, *PoseName);
	const FString Shared = FString::Printf(TEXT("AS_Placeholder_Referee_%s"), *PoseName);
	UAnimSequenceBase* Sequence = LoadObject<UAnimSequenceBase>(nullptr, *FString::Printf(TEXT("/Game/Animation/Referee/Placeholder/%s/%s.%s"), *RefereeName, *Own, *Own),
		nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Sequence)
	{
		Sequence = LoadObject<UAnimSequenceBase>(nullptr, *FString::Printf(TEXT("/Game/Animation/Referee/Placeholder/%s.%s"), *Shared, *Shared), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
	const UWorld* RefereeWorld = GetWorld();
	const double Now = RefereeWorld ? RefereeWorld->GetTimeSeconds() : 0.0;
	if (Sequence && Sequence != RefereeShownClip)
	{
		RefereeShownClip = Sequence;
		RefereeClipStart = Now;
	}
	if (RefereeShownClip)
	{
		const float Length = FMath::Max(RefereeShownClip->GetPlayLength(), 0.01f);
		const float Elapsed = static_cast<float>(Now - RefereeClipStart);
		const float Time = Pose == EOpenStanceRefereePose::Idle ? FMath::Fmod(Elapsed, Length) : FMath::Min(Elapsed, Length);
		if (UOpenStanceFighterAnimInstance* Anim = Cast<UOpenStanceFighterAnimInstance>(RefereeBody->GetAnimInstance()))
		{
			Anim->ShowClip(RefereeShownClip, Time, 0.2f);
		}
	}
}

void UOpenStanceCombatDebugSubsystem::PlayRefereeVoice(const FOpenStanceRefereeCall& Call)
{
	// The selected referee's voice set (GDD 11.2, Audio Recording List): up to three takes of each line, <Cue>, <Cue>_2
	// and <Cue>_3, one picked at random and never the take this line played last.
	const FString Name = FOpenStanceReferee::GetRefereeName(Referee.GetRefereeIndex());
	const FString Cue = Call.Cue.ToString();
	const FString Path = FString::Printf(TEXT("/Game/Audio/Referee/%s/%s.%s"), *Name, *Cue, *Cue);
	TArray<USoundBase*, TInlineAllocator<3>> Takes;
	for (int32 Take = 1; Take <= 3; ++Take)
	{
		const FString Asset = Take == 1 ? Cue : FString::Printf(TEXT("%s_%d"), *Cue, Take);
		const FString TakePath = FString::Printf(TEXT("/Game/Audio/Referee/%s/%s.%s"), *Name, *Asset, *Asset);
		if (USoundBase* TakeSound = LoadObject<USoundBase>(nullptr, *TakePath, nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			Takes.Add(TakeSound);
		}
	}
	USoundBase* Sound = nullptr;
	if (Takes.Num() > 0)
	{
		int32& Last = LastRefereeTake.FindOrAdd(Call.Cue, INDEX_NONE);
		int32 Pick = FMath::RandHelper(Takes.Num());
		if (Takes.Num() > 1 && Pick == Last)
		{
			Pick = (Pick + 1 + FMath::RandHelper(Takes.Num() - 1)) % Takes.Num();
		}
		Last = Pick;
		Sound = Takes[Pick];
	}
	if (!Sound)
	{
		if (!MissingRefereeVoice.Contains(Call.Cue))
		{
			MissingRefereeVoice.Add(Call.Cue);
			UE_LOG(LogTemp, Verbose, TEXT("Greybox: no referee voice line %s yet; the subtitle carries the call."), *Path);
		}
		return;
	}
	// On the Referee Voice slider under Master (GDD 7.8), and in the venue's reverb, as every group but music is.
	if (FOpenStanceAudioMix::GetVolume(EOpenStanceVolumeGroup::RefereeVoice) > KINDA_SMALL_NUMBER)
	{
		FOpenStanceAudioMix::Play2D(this, Sound, EOpenStanceVolumeGroup::RefereeVoice);
	}
}

void UOpenStanceCombatDebugSubsystem::UpdateBodies()
{
	UWorld* World = GetWorld();
	if (!World || BodyParts.Num() != 2 * BodyPartCount)
	{
		return;
	}

	// A new contact flashes the defender white for a moment, and starts their reaction (by zone and severity, or the
	// block or evade that stopped it).
	for (; SeenContacts < Sim.Contacts.Num(); ++SeenContacts)
	{
		FlashUntil[Sim.Contacts[SeenContacts].Defender == EOpenStanceSide::Chung ? 0 : 1] = World->GetTimeSeconds() + 0.15;
		StartReaction(Sim.Contacts[SeenContacts]);
	}

	for (int32 Index = 0; Index < 2; ++Index)
	{
		const FOpenStanceFighterSim& F = Sim.Fighters[Index];
		const float H = F.Motion.HeightCm;
		const FOpenStanceAttackRequest* Attack = F.Machine.GetCurrentAttack();
		const EOpenStanceCombatState CombatState = F.State.CombatState;

		// How far through the technique the fighter is. Blend is the limb's reach, 0 resting to 1 fully extended; Overall is
		// the fraction of the whole animation; SpinFraction is how much of the body turn has happened.
		float Blend = 0.0f, Overall = 0.0f, SpinFraction = 0.0f;
		if (Attack && (CombatState == EOpenStanceCombatState::AttackStartup || CombatState == EOpenStanceCombatState::AttackActive || CombatState == EOpenStanceCombatState::AttackRecovery))
		{
			const FOpenStanceMoveRow& Row = Attack->Row;
			const float Total = FMath::Max(Row.StartupSeconds + Row.ActiveSeconds + Row.RecoverySeconds, 0.001f);
			const float Elapsed = F.Machine.GetStateElapsed();
			const float Reach = Attack->bFake ? 0.5f : 1.0f;
			if (CombatState == EOpenStanceCombatState::AttackStartup)
			{
				const float Progress = FMath::Clamp(Elapsed / FMath::Max(Row.StartupSeconds, 0.001f), 0.0f, 1.0f);
				Blend = 0.6f * Reach * Progress;
				Overall = Elapsed / Total;
				SpinFraction = 0.5f * Progress;
			}
			else if (CombatState == EOpenStanceCombatState::AttackActive)
			{
				const float Progress = FMath::Clamp(Elapsed / FMath::Max(Row.ActiveSeconds, 0.001f), 0.0f, 1.0f);
				Blend = Reach * (0.6f + 0.4f * Progress);
				Overall = (Row.StartupSeconds + Elapsed) / Total;
				SpinFraction = 0.5f + 0.5f * Progress;
			}
			else
			{
				const float Progress = FMath::Clamp(Elapsed / FMath::Max(Row.RecoverySeconds, 0.001f), 0.0f, 1.0f);
				Blend = Reach * (1.0f - Progress) * (Attack->bFake ? 0.5f : 1.0f);
				Overall = (Row.StartupSeconds + Row.ActiveSeconds + Elapsed) / Total;
				SpinFraction = 1.0f;
			}
		}

		// Spinning kicks turn the whole body round once, and jump kicks lift it off the ground, for the placeholder clips
		// only. A captured spin kick turns in the clip itself (the spin side kick about 190 degrees, the tornado 430), and a
		// captured jump kick leaves the floor in the clip (the pelvis rises 25 to 45 cm, the feet up to 73 cm): turning or
		// lifting the fighter as well spun it twice or threw it about twice as high. Captured means the montage that plays
		// for this throw (lead or back leg), the same choice the clip above makes.
		bool bCaptured = false;
		if (Attack)
		{
			bCaptured = !Attack->Row.ResolveMontage(Attack->Leg, Attack->LegRole == EOpenStanceLegRole::Lead, false).IsNull();
		}
		const float SpinDegrees = Attack && Attack->Row.bSpinning && !Attack->bFake && !bCaptured ? 360.0f * Smooth01(SpinFraction) : 0.0f;
		const float Lift = Attack && Attack->bJump && !bCaptured ? 0.26f * H * FMath::Sin(PI * FMath::Clamp(Overall, 0.0f, 1.0f)) : 0.0f;

		const FVector Facing0 = FVector(F.Motion.Facing.X, F.Motion.Facing.Y, 0.0).GetSafeNormal();
		const FVector TargetFacing = FQuat(FVector::UpVector, FMath::DegreesToRadians(SpinDegrees)).RotateVector(Facing0);
		const FVector TargetBase = ToWorld(F.Motion.Position, Lift);
		// What shows follows the simulation exactly, except where it would jump: a facing that turns more than
		// ShownTurnLimitDegrees or a place that moves more than ShownMoveLimitCm in a step (a spin cut short, the fighters
		// set back after a break or a get-up) catches up at that rate instead of snapping there in one frame.
		const UWorld* StepWorld = GetWorld();
		const float StepScale = FMath::Clamp((StepWorld ? StepWorld->GetDeltaSeconds() : 1.0f / 60.0f) * 60.0f, 0.25f, 4.0f);
		const float TargetYaw = FMath::RadiansToDegrees(FMath::Atan2(TargetFacing.Y, TargetFacing.X));
		if (!bShownInit[Index])
		{
			ShownYaw[Index] = TargetYaw;
			ShownBase[Index] = TargetBase;
			bShownInit[Index] = true;
		}
		const float YawStep = FMath::FindDeltaAngleDegrees(ShownYaw[Index], TargetYaw);
		const float YawLimit = ShownTurnLimitDegrees * StepScale;
		ShownYaw[Index] = FMath::UnwindDegrees(ShownYaw[Index] + FMath::Clamp(YawStep, -YawLimit, YawLimit));
		const FVector Move = TargetBase - ShownBase[Index];
		const float MoveLimit = ShownMoveLimitCm * StepScale;
		ShownBase[Index] = Move.Size() > MoveLimit ? ShownBase[Index] + Move.GetSafeNormal() * MoveLimit : TargetBase;
		const FVector Facing(FMath::Cos(FMath::DegreesToRadians(ShownYaw[Index])), FMath::Sin(FMath::DegreesToRadians(ShownYaw[Index])), 0.0);
		const FVector Right(-Facing.Y, Facing.X, 0.0);
		const FQuat BodyRotation = FRotationMatrix::MakeFromXY(Facing, Right).ToQuat();
		const FVector Base = ShownBase[Index];
		const FVector Up = FVector::UpVector;

		const float Bob = FMath::Sin(F.Motion.BouncePhase * 2.0f * PI) * 0.012f * H;
		const float Hop = F.Motion.bSwitching ? FMath::Sin(PI * F.Motion.SwitchBlend) * 0.05f * H : 0.0f;
		const FVector Hip = Base + Up * (0.49f * H + Bob);

		// The feet at rest: the lead foot forward and the back foot behind, on the sides the stance names.
		const bool bRightLead = F.State.Stance == EOpenStanceStance::RightLead;
		const float Forward = 0.14f * H, Lateral = 0.09f * H;
		FVector FootRight = Base + Facing * (bRightLead ? Forward : -Forward) + Right * Lateral + Up * (0.04f * H + Hop);
		FVector FootLeft = Base + Facing * (bRightLead ? -Forward : Forward) - Right * Lateral + Up * (0.04f * H + Hop);

		// The guard sets the fists' height.
		float GuardHeight = 0.70f;
		switch (F.State.Guard)
		{
		case EOpenStanceGuard::High: GuardHeight = 0.80f; break;
		case EOpenStanceGuard::Cross: GuardHeight = 0.72f; break;
		case EOpenStanceGuard::Mixed: GuardHeight = 0.68f; break;
		default: GuardHeight = 0.56f; break;
		}
		FVector FistRight = Base + Up * (GuardHeight * H) + Facing * (0.17f * H + (bRightLead ? 0.04f * H : 0.0f)) + Right * (0.07f * H);
		FVector FistLeft = Base + Up * (GuardHeight * H) + Facing * (0.17f * H + (bRightLead ? 0.0f : 0.04f * H)) - Right * (0.07f * H);

		// The throwing limb reaches for the trace's tip.
		if (Attack && Blend > 0.0f)
		{
			const FVector Tip = FOpenStanceHitRegistry::SyntheticTip(F.GetBody(), Facing0, Attack->Row, 1.0f, Sim.Hits, Attack->Leg,
				Attack->Row.Target == EOpenStanceTarget::Head ? F.HeadKickHeightCm : F.TrunkKickHeightCm) + Origin + Up * Lift;
			const bool bRightSide = Attack->Leg == EOpenStanceLegSide::Right;
			if (Attack->Row.Limb == EOpenStanceStrikeLimb::Glove)
			{
				FVector& Fist = bRightSide ? FistRight : FistLeft;
				Fist = FMath::Lerp(Fist, Tip, Smooth01(Blend));
			}
			else
			{
				FVector& Foot = bRightSide ? FootRight : FootLeft;
				Foot = FMath::Lerp(Foot, Tip, Smooth01(Blend));
			}
		}

		const auto Part = [this, Index](int32 Which) { return BodyParts[Index * BodyPartCount + Which].Get(); };
		const auto Limb = [](UStaticMeshComponent* Component, const FVector& From, const FVector& To, float Radius)
		{
			const FVector Along = To - From;
			const float Length = FMath::Max(static_cast<float>(Along.Size()), 1.0f);
			Component->SetWorldLocationAndRotation((From + To) * 0.5, FRotationMatrix::MakeFromZ(Along).ToQuat());
			Component->SetWorldScale3D(FVector(Radius * 2.0f / 100.0f, Radius * 2.0f / 100.0f, Length / 100.0f));
		};
		const auto Ball = [](UStaticMeshComponent* Component, const FVector& Centre, float Radius)
		{
			Component->SetWorldLocationAndRotation(Centre, FQuat::Identity);
			Component->SetWorldScale3D(FVector(Radius * 2.0f / 100.0f));
		};
		const auto Box = [&BodyRotation](UStaticMeshComponent* Component, const FVector& Centre, const FVector& Size)
		{
			Component->SetWorldLocationAndRotation(Centre, BodyRotation);
			Component->SetWorldScale3D(Size / 100.0f);
		};

		// The character fighter: the technique clip while attacking, otherwise the guard (UpdateFighterMesh picks the mirrors).
		const bool bAttacking = Attack && (CombatState == EOpenStanceCombatState::AttackStartup || CombatState == EOpenStanceCombatState::AttackActive
			|| CombatState == EOpenStanceCombatState::AttackRecovery);
		UpdateFighterMesh(Index, Base, BodyRotation, F, bAttacking ? Attack : nullptr, Overall);
		// How a hit next frame catches this fighter (StartReaction): on one leg in a kick's chamber, or mid-spin.
		bWasChambered[Index] = bAttacking && !Attack->bFake && Attack->Row.Limb == EOpenStanceStrikeLimb::FootGuard
			&& CombatState == EOpenStanceCombatState::AttackStartup;
		bWasSpinning[Index] = bAttacking && !Attack->bFake && (Attack->Row.bSpinning || Attack->Row.Technique == EOpenStanceTechnique::Tornado);

		const FVector HipLeft = Hip - Right * (0.055f * H), HipRight = Hip + Right * (0.055f * H);
		const FVector Shoulder = Hip + Up * (0.30f * H);
		Limb(Part(PartLegLeft), HipLeft, FootLeft, 0.055f * H);
		Limb(Part(PartLegRight), HipRight, FootRight, 0.055f * H);
		Ball(Part(PartFootLeft), FootLeft, 0.05f * H);
		Ball(Part(PartFootRight), FootRight, 0.05f * H);
		Box(Part(PartTorso), Hip + Up * (0.17f * H), FVector(0.11f * H, 0.22f * H, 0.31f * H));
		Box(Part(PartBelt), Hip + Up * (0.035f * H), FVector(0.125f * H, 0.235f * H, 0.03f * H));
		Ball(Part(PartHead), Hip + Up * (0.405f * H), 0.062f * H);
		Limb(Part(PartArmLeft), Shoulder - Right * (0.125f * H), FistLeft, 0.04f * H);
		Limb(Part(PartArmRight), Shoulder + Right * (0.125f * H), FistRight, 0.04f * H);
		Ball(Part(PartFistLeft), FistLeft, 0.05f * H);
		Ball(Part(PartFistRight), FistRight, 0.05f * H);

		// The hit flash: the defender's limbs and trunk go white while it lasts.
		const bool bFlash = World->GetTimeSeconds() < FlashUntil[Index];
		if (bFlash != bFlashing[Index])
		{
			bFlashing[Index] = bFlash;
			for (const int32 Which : { static_cast<int32>(PartTorso), static_cast<int32>(PartLegLeft), static_cast<int32>(PartLegRight), static_cast<int32>(PartArmLeft), static_cast<int32>(PartArmRight) })
			{
				if (UMaterialInstanceDynamic* Material = BodyMaterials[Index * BodyPartCount + Which].Get())
				{
					Material->SetVectorParameterValue(TEXT("Color"), bFlash ? FLinearColor::White : BodyColour(Index));
				}
			}
		}
	}
}

UOpenStanceMenuSubsystem* UOpenStanceCombatDebugSubsystem::GetMenu() const
{
	UWorld* World = GetWorld();
	ULocalPlayer* LocalPlayer = World ? World->GetFirstLocalPlayerFromController() : nullptr;
	return LocalPlayer ? LocalPlayer->GetSubsystem<UOpenStanceMenuSubsystem>() : nullptr;
}

bool UOpenStanceCombatDebugSubsystem::IsMenuMap() const
{
	return GetWorld() && UWorld::RemovePIEPrefix(GetWorld()->GetMapName()) == MenuMapName;
}

void UOpenStanceCombatDebugSubsystem::LinkMatchModel()
{
	// The Match screen's scoreboard, stamina bars, clock, penalties and referee call now show this match, and the pause menu
	// holds it. The model is told once per change; the HUD only reads it.
	UOpenStanceMenuSubsystem* Menu = GetMenu();
	if (!Menu)
	{
		bModelLinked = false;
		return;
	}
	FString Names[2] = { TEXT("Chung"), TEXT("Hong") };
	for (int32 Fighter = 0; Fighter < 2; ++Fighter)
	{
		FOpenStanceFighterProfile Profile;
		FString Key;
		const FOpenStanceFighterAppearance* Look = nullptr;
		if (ResolveFighter(Fighter, Profile, Key, Look))
		{
			Names[Fighter] = Profile.Name;
		}
	}
	const FString& ChungName = Names[0];
	const FString& HongName = Names[1];
	ModelSync.Begin(Sim, *Menu->GetMatchModel(), ChungName, HongName, GetMoveTable());
	bModelLinked = true;

	// The HUD is a widget of the level the menu was in; a new arena needs it built again.
	Menu->ReplaceScreen(EOpenStanceMenuScreen::Match);
}

bool UOpenStanceCombatDebugSubsystem::ResolveFighter(int32 Side, FOpenStanceFighterProfile& OutProfile, FString& OutKey,
	const FOpenStanceFighterAppearance*& OutLook)
{
	OutLook = nullptr;
	const UOpenStanceMenuSubsystem* Menu = GetMenu();
	const int32 Override = RosterOverride[Side];
	if (Override == CreatedFighter || (Override < 0 && Menu && Menu->GetSession().CreatedFighterSide == Side))
	{
		// The menu's created fighter (loaded from its save when the menu starts), else the save itself (a match started
		// with no menu, os.PlayShowcase chung=created), else the default look.
		if (Menu)
		{
			CreatedName = Menu->GetSession().CareerName;
			CreatedLook = Menu->GetSession().CareerAppearance;
		}
		else if (!OpenStanceCreatedFighter::Load(CreatedName, CreatedLook))
		{
			CreatedName = FOpenStanceMenuSession().CareerName;
			CreatedLook = FOpenStanceFighterAppearance();
		}
		OpenStanceCreatedFighter::Clamp(CreatedLook);
		OutProfile = OpenStanceCreatedFighter::MakeProfile(CreatedName, CreatedLook);
		OutKey = OpenStanceCreatedFighter::GetFaceKey(CreatedLook);
		OutLook = &CreatedLook;
		return !OutKey.IsEmpty();
	}
	const TArray<FOpenStanceFighterProfile>& Roster = OpenStanceMenuContent::GetRoster();
	const int32 RosterIndex = Override >= 0 ? Override
		: Menu ? (Side == 0 ? Menu->GetSession().ChungFighter : Menu->GetSession().HongFighter) : Side;
	if (!Roster.IsValidIndex(RosterIndex))
	{
		return false;
	}
	OutProfile = Roster[RosterIndex];
	OutKey = OpenStanceMenuContent::GetPortraitKey(OutProfile);
	return true;
}

void UOpenStanceCombatDebugSubsystem::HandleMatchRequested(const FOpenStanceMatchSetup& Setup)
{
	if (bGreybox)
	{
		// The pause menu's Restart: a fresh match in this arena.
		SetGreyboxActive(true);
		return;
	}
	if (!IsMenuMap())
	{
		return;
	}

	// From the menu level: travel to the chosen arena, where the match starts itself (OnWorldBeginPlay).
	const FString* Arena = Setup.Choices.Find(TEXT("Arena"));
	const FString Map = OpenStanceMenuContent::GetArenaMap(Arena ? *Arena : FString());
	UGameplayStatics::OpenLevel(this, FName(*(FString(TEXT("/Game/Maps/")) + Map)));
}

void UOpenStanceCombatDebugSubsystem::HandleLeaveMatch()
{
	if (IsMenuMap())
	{
		return;
	}

	// Back from an arena to the menu level, opening at the main menu rather than the title.
	if (UOpenStanceMenuSubsystem* Menu = GetMenu())
	{
		Menu->bReturnToMainOnLoad = true;
	}
	UGameplayStatics::OpenLevel(this, FName(*(FString(TEXT("/Game/Maps/")) + MenuMapName)));
}

void UOpenStanceCombatDebugSubsystem::SetDefaultPawnHidden(bool bHidden)
{
	// The engine's default pawn is a visible grey ball the sticks fly around. While the greybox runs the fighters are the
	// display and the sticks belong to Chung, so the pawn is hidden and ignores movement and look input.
	APlayerController* Controller = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (!Controller)
	{
		return;
	}
	if (APawn* Pawn = Controller->GetPawn())
	{
		Pawn->SetActorHiddenInGame(bHidden);
		Pawn->SetActorEnableCollision(!bHidden);
	}
	if (bHidden)
	{
		Controller->SetIgnoreMoveInput(true);
		Controller->SetIgnoreLookInput(true);
	}
	else
	{
		Controller->ResetIgnoreMoveInput();
		Controller->ResetIgnoreLookInput();
	}
}

FVector UOpenStanceCombatDebugSubsystem::FindArenaOrigin() const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return FVector::ZeroVector;
	}

	// Where the player is: the pawn the level spawned, else the level's PlayerStart, else the world origin.
	FVector Start = FVector::ZeroVector;
	AActor* Pawn = nullptr;
	if (const APlayerController* Controller = World->GetFirstPlayerController())
	{
		Pawn = Controller->GetPawn();
	}
	if (Pawn)
	{
		Start = Pawn->GetActorLocation();
	}
	else
	{
		for (TActorIterator<APlayerStart> PlayerStart(World); PlayerStart; ++PlayerStart)
		{
			Start = PlayerStart->GetActorLocation();
			break;
		}
	}

	// The centre of the painted mat at its surface (GDD 6.3): the PlayerStart is 3 m off it, at one end of the ring, and the
	// world origin is not always inside the room. A hall with several mats plays on the one nearest the player.
	FVector Mat;
	if (OpenStanceArenaMat::Find(World, Start, Mat))
	{
		return Mat;
	}

	// No mat: the first surface below the player. Starting a little above it keeps the trace inside the room; a trace from
	// high above would land on the roof.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(OpenStanceArenaFloor), false);
	if (Pawn)
	{
		Params.AddIgnoredActor(Pawn);
	}
	FHitResult Hit;
	if (World->LineTraceSingleByChannel(Hit, Start + FVector(0.0, 0.0, 50.0), Start - FVector(0.0, 0.0, 2000.0), ECC_Visibility, Params))
	{
		Start.Z = Hit.ImpactPoint.Z;
	}
	return Start;
}

const FOpenStanceCameraPreset& UOpenStanceCombatDebugSubsystem::GetCameraPreset() const
{
	const FOpenStanceCameraPreset* Preset = OpenStanceCameraPresets::Find(CameraPreset);
	return Preset ? *Preset : OpenStanceCameraPresets::Match();
}

bool UOpenStanceCombatDebugSubsystem::SetCameraPreset(FName Name, FString& OutMessage)
{
	if (const FOpenStanceCameraPreset* Preset = OpenStanceCameraPresets::Find(Name))
	{
		CameraPreset = Preset->Name;
		OutMessage = FString::Printf(TEXT("Camera: %s - %s"), *Preset->Name.ToString(), Preset->Use);
		return true;
	}
	OutMessage = TEXT("Usage: os.CameraPreset <Name>. Presets:");
	for (const FOpenStanceCameraPreset& Preset : OpenStanceCameraPresets::All())
	{
		OutMessage += FString::Printf(TEXT("\n  %s - %s"), *Preset.Name.ToString(), Preset.Use);
	}
	return false;
}

void UOpenStanceCombatDebugSubsystem::GetFollowCameraPose(FVector& OutPosition, FRotator& OutRotation) const
{
	// Placed from the fighter the controller drives, whichever side that is (os.PlayShowcase from=hong: from Hong).
	// (A shot on the midpoint stays on the far side from the referee, as the director keeps it.)
	const int32 From = GetCameraPreset().Anchor == EOpenStanceCameraAnchor::Midpoint ? PlayerIndex
		: ViewFromOverride >= 0 ? ViewFromOverride : PlayerIndex;
	const FOpenStanceFighterSim& Player = Sim.Fighters[From];
	const FOpenStanceFighterSim& Opponent = Sim.Fighters[1 - From];
	OpenStanceCameraPresets::Pose(GetCameraPreset(), ToWorld(Player.Motion.Position), ToWorld(Opponent.Motion.Position), OutPosition, OutRotation);
}

void UOpenStanceCombatDebugSubsystem::UpdateCamera(float DeltaTime)
{
	if (!Camera)
	{
		return;
	}
	if (bRefereeMode || bSpectatorMode)
	{
		DriveViewerCamera(DeltaTime);
		return;
	}
	if (CameraTwo)
	{
		// The screen splits only while the round is on (from shi-jak, through stops and breaks): the opening ceremony
		// and the final bow play on one full screen (user 2026-12-06: "only split when the match starts, not when they bow").
		const EOpenStanceMatchState State = Sim.Match.State;
		const bool bSplit = State == EOpenStanceMatchState::Running || State == EOpenStanceMatchState::Stopped
			|| State == EOpenStanceMatchState::RoundBreak;
		if (UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr)
		{
			if (Viewport->IsSplitscreenForceDisabled() == bSplit)
			{
				Viewport->SetForceDisableSplitscreen(!bSplit);
			}
		}
		Director.Tuning.AspectRatio = DirectorTwo.Tuning.AspectRatio = bSplit ? 8.0f / 9.0f : 16.0f / 9.0f;
		Director.Tuning.MaxFieldOfViewDeg = DirectorTwo.Tuning.MaxFieldOfViewDeg = bSplit ? 95.0f : 80.0f;
		// Player 2's half of the split screen: the same shots, framed from behind player 2's fighter.
		DriveCamera(CameraTwo, DirectorTwo, 1 - PlayerIndex, DeltaTime);
	}
	if (&GetCameraPreset() == &OpenStanceCameraPresets::Match())
	{
		// The showcase's from=hong records Hong's player's match camera.
		DriveCamera(Camera, Director, ViewFromOverride >= 0 ? ViewFromOverride : PlayerIndex, DeltaTime);
		return;
	}

	// os.CameraPreset previews another angle as it is.
	FVector Position;
	FRotator Rotation;
	GetFollowCameraPose(Position, Rotation);
	if (GetCameraPreset().Anchor == EOpenStanceCameraAnchor::OnFighter)
	{
		// An inspection close-up: locked to the viewed fighter (no lag, so frames line up with the other recordings),
		// with the opponent hidden so it never stands in the way.
		const int32 Viewed = ViewFromOverride >= 0 ? ViewFromOverride : PlayerIndex;
		for (int32 Index = 0; Index < 2; ++Index)
		{
			if (BodyActors.IsValidIndex(Index) && BodyActors[Index])
			{
				BodyActors[Index]->SetActorHiddenInGame(Index != Viewed);
			}
		}
		Camera->SetActorLocationAndRotation(Position, Rotation);
		if (UCameraComponent* Lens = Camera->FindComponentByClass<UCameraComponent>())
		{
			Lens->SetFieldOfView(GetCameraPreset().FieldOfViewDeg);
		}
		return;
	}
	Camera->SetActorLocationAndRotation(FMath::VInterpTo(Camera->GetActorLocation(), Position, DeltaTime, FollowCameraSpeed),
		FMath::RInterpTo(Camera->GetActorRotation(), Rotation, DeltaTime, FollowCameraSpeed));
	if (UCameraComponent* Lens = Camera->FindComponentByClass<UCameraComponent>())
	{
		Lens->SetFieldOfView(FMath::FInterpTo(Lens->FieldOfView, GetCameraPreset().FieldOfViewDeg, DeltaTime, FollowCameraSpeed));
	}
}

void UOpenStanceCombatDebugSubsystem::DriveCamera(AActor* CameraActor, FOpenStanceCameraDirector& CameraDirector, int32 FighterIndex, float DeltaTime)
{
	// The director picks the shot (combat, ceremony, break, a spin-score cut, results) and frames it. The referee stands
	// on the player's left of the line (FOpenStanceReferee::GetTarget), so the side-on shots go on the right of it, also
	// on player 2's camera.
	CameraDirector.RefereeSideOf = PlayerIndex;
	const FOpenStanceCameraFrame Frame = CameraDirector.Update(DeltaTime, Sim, FighterIndex, bCameraHeld);
	const FVector Position = Origin + Frame.Position;
	UCameraComponent* Lens = CameraActor->FindComponentByClass<UCameraComponent>();
	if (Frame.bCut)
	{
		CameraActor->SetActorLocationAndRotation(Position, Frame.Rotation);
		if (Lens)
		{
			Lens->SetFieldOfView(Frame.FieldOfViewDeg);
		}
		// Tell the renderer it is a cut: otherwise motion blur and temporal AA smear the whole frame across the jump.
		if (const UWorld* World = GetWorld())
		{
			for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
			{
				const APlayerController* Controller = It->Get();
				if (Controller && Controller->PlayerCameraManager && Controller->GetViewTarget() == CameraActor)
				{
					Controller->PlayerCameraManager->SetGameCameraCutThisFrame();
				}
			}
		}
		return;
	}
	CameraActor->SetActorLocationAndRotation(FMath::VInterpTo(CameraActor->GetActorLocation(), Position, DeltaTime, FollowCameraSpeed),
		FMath::RInterpTo(CameraActor->GetActorRotation(), Frame.Rotation, DeltaTime, FollowCameraSpeed));
	if (Lens)
	{
		Lens->SetFieldOfView(FMath::FInterpTo(Lens->FieldOfView, Frame.FieldOfViewDeg, DeltaTime, FollowCameraSpeed));
	}
}

void UOpenStanceCombatDebugSubsystem::SetShowInput(bool bOn)
{
	bShowInput = bOn;
	InputLog.Reset();
	HeldButtons.Reset();
}

void UOpenStanceCombatDebugSubsystem::UpdateInputLog()
{
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (!PC)
	{
		return;
	}
	for (const FPadButton& Button : GetPadButtons())
	{
		const FName Name(Button.Name);
		const bool bDown = PC->IsInputKeyDown(Button.Key);
		if (bDown == HeldButtons.Contains(Name))
		{
			continue;
		}
		if (bDown)
		{
			HeldButtons.Add(Name);
		}
		else
		{
			HeldButtons.Remove(Name);
		}
		InputLog.Add(FString::Printf(TEXT("%7.2f  %s %s"), GetWorld()->GetTimeSeconds(), Button.Name, bDown ? TEXT("pressed") : TEXT("released")));
		if (InputLog.Num() > InputLogLines)
		{
			InputLog.RemoveAt(0);
		}
	}
}

void UOpenStanceCombatDebugSubsystem::ShowLiveSticks(const FOpenStanceFighterControls& Controls) const
{
	if (!GEngine)
	{
		return;
	}
	// One line per stick under fixed keys, so each updates in place instead of stacking.
	const auto Name = [](const FVector2D& Stick)
	{
		switch (FOpenStanceSkillStickRecognizer::ToDirection(Stick, 0.6f))
		{
		case EOpenStanceStickDir::Up: return TEXT("UP");
		case EOpenStanceStickDir::Down: return TEXT("DOWN");
		case EOpenStanceStickDir::Left: return TEXT("LEFT");
		case EOpenStanceStickDir::Right: return TEXT("RIGHT");
		default: return TEXT("-");
		}
	};
	GEngine->AddOnScreenDebugMessage(9001, 0.1f, FColor::White, FString::Printf(TEXT("Right stick  x %+.2f  y %+.2f  = %s"), Controls.RightStick.X, Controls.RightStick.Y, Name(Controls.RightStick)));
#if !UE_BUILD_SHIPPING
	GEngine->AddOnScreenDebugMessage(9003, 0.1f, FColor::Cyan, FString::Printf(TEXT("Right stick Y inversion: %s  (View button flips it)"), CVarInvertRightStickY.GetValueOnGameThread() != 0 ? TEXT("ON") : TEXT("OFF")));
#endif
	GEngine->AddOnScreenDebugMessage(9002, 0.1f, FColor::White,FString::Printf(TEXT("Left stick   x %+.2f  y %+.2f  = %s"), Controls.LeftStick.X, Controls.LeftStick.Y, Name(Controls.LeftStick)));
}

void UOpenStanceCombatDebugSubsystem::HandleInvertToggle()
{
#if !UE_BUILD_SHIPPING
	// The View button flips the stick Y axes and remembers the choice, so a controller path that reports up as negative can be
	// corrected from the pad with no console command.
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	const bool bPressed = PC && PC->IsInputKeyDown(EKeys::Gamepad_Special_Left);
	if (bPressed && !bPrevInvertToggle)
	{
		const bool bInvert = CVarInvertRightStickY.GetValueOnGameThread() == 0;
		CVarInvertRightStickY->Set(bInvert ? 1 : 0, ECVF_SetByConsole);
		if (GConfig)
		{
			GConfig->SetBool(InvertConfigSection, InvertConfigKey, bInvert, GGameUserSettingsIni);
			GConfig->Flush(false, GGameUserSettingsIni);
		}
	}
	bPrevInvertToggle = bPressed;
#endif
}

void UOpenStanceCombatDebugSubsystem::PrintNewInputs()
{
	const FOpenStanceFighterSim& Chung = Sim.Fighters[PlayerIndex]; // the fighter the controller drives
	const int32 NewEvents = FMath::Min(Chung.InputEventCount - PrintedInputEvents, Chung.RecentInput.Num());
	PrintedInputEvents = Chung.InputEventCount;
	if (!GEngine)
	{
		return;
	}
	for (int32 Index = Chung.RecentInput.Num() - NewEvents; Index < Chung.RecentInput.Num(); ++Index)
	{
		const FOpenStanceInputEvent& Event = Chung.RecentInput[Index];
		const bool bFailed = Event.Type == EOpenStanceInputEventType::GestureRejected || Event.Type == EOpenStanceInputEventType::GestureExpired
			|| Event.Type == EOpenStanceInputEventType::GestureCancelled;
		const FColor Colour = bFailed ? FColor::Red : Event.Type == EOpenStanceInputEventType::Attack && !Event.bFake ? FColor::Green : FColor::Yellow;
		GEngine->AddOnScreenDebugMessage(-1, 3.0f, Colour, FOpenStanceCombatOverlay::DescribeInput(Event));
	}
}

void UOpenStanceCombatDebugSubsystem::SetInfiniteStamina(bool bOn)
{
	Sim.bInfiniteStamina = bOn;
	bCheatsUsed |= bOn;
}

void UOpenStanceCombatDebugSubsystem::SetScoreCheat(int32 Chung, int32 Hong)
{
	Sim.SetScore(Chung, Hong);
	bCheatsUsed = true;
}

void UOpenStanceCombatDebugSubsystem::SetClockCheat(float Seconds)
{
	Sim.SetClock(Seconds);
	bCheatsUsed = true;
}

bool UOpenStanceCombatDebugSubsystem::SetAIMode(const FString& Mode, FString& OutMessage)
{
	if (Mode.Equals(TEXT("idle"), ESearchCase::IgnoreCase))
	{
		AIMode = EOpenStanceAIMode::Idle;
	}
	else if (Mode.Equals(TEXT("block"), ESearchCase::IgnoreCase))
	{
		AIMode = EOpenStanceAIMode::Block;
	}
	else if (Mode.Equals(TEXT("mirror"), ESearchCase::IgnoreCase))
	{
		AIMode = EOpenStanceAIMode::Mirror;
	}
	else if (Mode.Equals(TEXT("normal"), ESearchCase::IgnoreCase))
	{
		AIMode = EOpenStanceAIMode::Normal;
	}
	else
	{
		OutMessage = TEXT("Usage: os.AIMode idle|block|mirror|normal");
		return false;
	}
	bCheatsUsed = true;
	if (bGreybox && !bTwoPlayers && !bRefereeMode && !bSpectatorMode && !bPlayingProof)
	{
		const int32 Opponent = 1 - PlayerIndex;
		const bool bWasAI = bAIFighter[Opponent];
		bAIFighter[Opponent] = AIMode == EOpenStanceAIMode::Normal;
		if (bAIFighter[Opponent] && !bWasAI)
		{
			AIFighters[Opponent].Reset();
		}
	}
	OutMessage = FString::Printf(TEXT("AI mode: %s"), *Mode.ToLower());
	return true;
}

bool UOpenStanceCombatDebugSubsystem::SetAIDifficulty(const FString& Difficulty, FString& OutMessage)
{
	if (Difficulty.IsEmpty())
	{
		ForcedAIDifficulty.Reset();
		OutMessage = TEXT("AI difficulty: the setup's, from the next match");
		return true;
	}
	EOpenStanceAIDifficulty Value;
	if (!FOpenStanceAIOpponent::ParseDifficulty(Difficulty, Value))
	{
		OutMessage = TEXT("Usage: os.AIDifficulty novice|normal|advanced|master (none: the setup's)");
		return false;
	}
	ForcedAIDifficulty = Value;
	bCheatsUsed = true;
	// The match running now changes level at once, keeping its style.
	for (int32 Fighter = 0; Fighter < 2; ++Fighter)
	{
		if (bAIFighter[Fighter])
		{
			AIFighters[Fighter] = FOpenStanceAIOpponent(Value, AIFighters[Fighter].GetStyle(), FMath::Rand());
			AIFighters[Fighter].SetMoveTable(GetMoveTable());
		}
	}
	OutMessage = FString::Printf(TEXT("AI difficulty: %s"), *FOpenStanceAIOpponent::DifficultyName(Value));
	return true;
}

bool UOpenStanceCombatDebugSubsystem::SetAIStyle(const FString& Style, FString& OutMessage)
{
	if (Style.IsEmpty())
	{
		ForcedAIStyle.Reset();
		OutMessage = TEXT("AI style: each fighter's own, from the next match");
		return true;
	}
	EOpenStanceAIStyle Value;
	if (!FOpenStanceAIOpponent::ParseStyle(Style, Value))
	{
		OutMessage = TEXT("Usage: os.AIStyle allrounder|counter|pressure|headkick|cutkick (none: the fighter's own)");
		return false;
	}
	ForcedAIStyle = Value;
	bCheatsUsed = true;
	for (int32 Fighter = 0; Fighter < 2; ++Fighter)
	{
		if (bAIFighter[Fighter])
		{
			AIFighters[Fighter] = FOpenStanceAIOpponent(AIFighters[Fighter].GetDifficulty(), Value, FMath::Rand());
			AIFighters[Fighter].SetMoveTable(GetMoveTable());
		}
	}
	OutMessage = FString::Printf(TEXT("AI style: %s"), *FOpenStanceAIOpponent::StyleName(Value));
	return true;
}

void UOpenStanceCombatDebugSubsystem::SetUpAIFighters()
{
	// Who the AI plays (GDD 3.1, 11.1): the other side of a one-player match (os.AIMode normal), and in Referee and
	// Spectator Mode each fighter no controller was chosen for. Never the scripted proof or showcase, or a player.
	bAIFighter[0] = bAIFighter[1] = false;
	if (bPlayingProof)
	{
		return;
	}
	if (bRefereeMode || bSpectatorMode)
	{
		for (int32 Fighter = 0; Fighter < 2; ++Fighter)
		{
			bAIFighter[Fighter] = FighterPadIds[Fighter] == INDEX_NONE;
		}
	}
	else if (!bTwoPlayers)
	{
		bAIFighter[1 - PlayerIndex] = AIMode == EOpenStanceAIMode::Normal;
	}
	// The level from the setup screen's AI Difficulty row (Normal if there is none), the style from each fighter's own.
	EOpenStanceAIDifficulty Difficulty = EOpenStanceAIDifficulty::Normal;
	if (const UOpenStanceMenuSubsystem* Menu = GetMenu())
	{
		// Keep the setup alive: BuildMatchSetup returns a copy, and a pointer into a temporary's map dangles (it crashed
		// every packaged arena while the editor build happened to survive it).
		const FOpenStanceMatchSetup Setup = Menu->BuildMatchSetup();
		if (const FString* Choice = Setup.Choices.Find(TEXT("Difficulty")))
		{
			FOpenStanceAIOpponent::ParseDifficulty(*Choice, Difficulty);
		}
	}
	if (ForcedAIDifficulty.IsSet())
	{
		Difficulty = ForcedAIDifficulty.GetValue();
	}
	for (int32 Fighter = 0; Fighter < 2; ++Fighter)
	{
		if (!bAIFighter[Fighter])
		{
			continue;
		}
		EOpenStanceAIStyle Style = EOpenStanceAIStyle::AllRounder;
		FOpenStanceFighterProfile Profile;
		FString Key;
		const FOpenStanceFighterAppearance* Look = nullptr;
		if (ResolveFighter(Fighter, Profile, Key, Look))
		{
			Style = FOpenStanceAIOpponent::FromFightingStyle(Look ? Look->Style : Profile.Style);
		}
		if (ForcedAIStyle.IsSet())
		{
			Style = ForcedAIStyle.GetValue();
		}
		AIFighters[Fighter] = FOpenStanceAIOpponent(Difficulty, Style, FMath::Rand());
		AIFighters[Fighter].SetMoveTable(GetMoveTable());
		UE_LOG(LogOpenStanceCombat, Display, TEXT("AI fighter: %s plays %s, %s"), Fighter == 0 ? TEXT("Chung") : TEXT("Hong"),
			*FOpenStanceAIOpponent::DifficultyName(Difficulty), *FOpenStanceAIOpponent::StyleName(Style));
	}
}

bool UOpenStanceCombatDebugSubsystem::RunProof()
{
	FOpenStanceMatchSim ProofSim;
	ProofSim.SetMoveTable(GetMoveTable());
	const TArray<FOpenStanceGreyboxProof::FStage> Stages = FOpenStanceGreyboxProof::Run(ProofSim);
	const FString Text = FOpenStanceGreyboxProof::Format(Stages, ProofSim);
	UE_LOG(LogOpenStanceCombat, Log, TEXT("%s"), *Text);
	FFileHelper::SaveStringToFile(Text, *(FPaths::ProjectLogDir() / TEXT("OpenStanceGreyboxProof.txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	return FOpenStanceGreyboxProof::AllPassed(Stages);
}

bool UOpenStanceCombatDebugSubsystem::PlayProof()
{
	// Record the script on a separate simulation first: the same input, step for step, then replays into the live match.
	FOpenStanceMatchSim Scratch;
	Scratch.SetMoveTable(GetMoveTable());
	const TArray<FOpenStanceGreyboxProof::FStage> Stages = FOpenStanceGreyboxProof::Run(Scratch, &ProofTrack);
	if (!FOpenStanceGreyboxProof::AllPassed(Stages) || ProofTrack.Chung.Num() == 0)
	{
		UE_LOG(LogOpenStanceCombat, Warning, TEXT("os.PlayProof: the scripted proof does not pass on its own (see os.RunProof)"));
		return false;
	}
	Sim.bInfiniteStamina = false;
	ProofResult.Reset();
	bPlayingProof = true;
	SetGreyboxActive(true);
	return true;
}

namespace
{
	/** The os.PlayShowcase script: Chung's controller input per 60 Hz step, with a caption where each part starts. */
	void BuildShowcaseTrack(FOpenStanceGreyboxProof::FTrack& Track)
	{
		Track = FOpenStanceGreyboxProof::FTrack();
		const FOpenStanceFighterControls Idle;
		const auto Hold = [&Track](float Seconds, const FOpenStanceFighterControls& Controls)
		{
			for (int32 Step = FMath::RoundToInt(Seconds * 60.0f); Step > 0; --Step)
			{
				Track.Chung.Add(Controls);
			}
		};
		const auto Caption = [&Track](const TCHAR* Text) { Track.Captions.Emplace(Track.Chung.Num(), Text); };
		const auto Stick = [](float X, float Y)
		{
			FOpenStanceFighterControls C;
			C.LeftStick = FVector2D(X, Y);
			return C;
		};
		const auto Dash = [](float X, float Y)
		{
			FOpenStanceFighterControls C;
			C.bB = true;
			C.LeftStick = FVector2D(X, Y);
			return C;
		};
		const auto Pad = [](EOpenStanceDPad D)
		{
			FOpenStanceFighterControls C;
			C.DPad = D;
			return C;
		};
		const auto Press = [&Hold, &Idle](const FOpenStanceFighterControls& C, float Then)
		{
			Hold(1.0f / 60.0f, C);
			Hold(Then, Idle);
		};
		FOpenStanceFighterControls Switch;
		Switch.bA = true;

		Caption(TEXT("Opening ceremony: charyeot, kyeongrye, joon-bi, into the guard on shi-jak"));
		Hold(4.3f, Idle);
		Caption(TEXT("High guard bounce"));
		Hold(1.2f, Idle);
		Caption(TEXT("Advance (left stick held forward)"));
		Hold(1.4f, Stick(0.0f, 1.0f));
		Hold(0.5f, Idle);
		Caption(TEXT("Retreat"));
		Hold(1.4f, Stick(0.0f, -1.0f));
		Hold(0.5f, Idle);
		Caption(TEXT("Strafe right, circling the opponent"));
		Hold(1.6f, Stick(1.0f, 0.0f));
		Hold(0.5f, Idle);
		Caption(TEXT("Strafe left"));
		Hold(1.6f, Stick(-1.0f, 0.0f));
		Hold(0.5f, Idle);
		Caption(TEXT("Dash forward (B): the captured step"));
		Press(Dash(0.0f, 0.0f), 1.3f);
		Caption(TEXT("Dash back"));
		Press(Dash(0.0f, -1.0f), 1.3f);
		Caption(TEXT("Dash to the side"));
		Press(Dash(1.0f, 0.0f), 1.3f);
		Caption(TEXT("Switch sides (A): right lead to left lead"));
		Press(Switch, 1.3f);
		Caption(TEXT("Advance and retreat in left lead (the mirrored captures)"));
		Hold(1.0f, Stick(0.0f, 1.0f));
		Hold(1.0f, Stick(0.0f, -1.0f));
		Hold(0.5f, Idle);
		Caption(TEXT("Switch back to right lead"));
		Press(Switch, 1.3f);
		Caption(TEXT("Guard change: High to Cross"));
		Press(Pad(EOpenStanceDPad::Left), 1.2f);
		Caption(TEXT("Guard change: Cross to Low"));
		Press(Pad(EOpenStanceDPad::Down), 1.2f);
		Caption(TEXT("Guard change: Low to Mixed"));
		Press(Pad(EOpenStanceDPad::Right), 1.2f);
		Caption(TEXT("Guard change: Mixed to Low"));
		Press(Pad(EOpenStanceDPad::Down), 1.4f);
		Caption(TEXT("Guard change: Low to Cross"));
		Press(Pad(EOpenStanceDPad::Left), 1.2f);
		Caption(TEXT("Guard change: Cross to High"));
		Press(Pad(EOpenStanceDPad::Up), 1.5f);
		// The captured kick (DT_MoveData Roundhouse_Trunk, AM_Roundhouse_Trunk_Left/_Right): RT + a flick of RS toward
		// the back leg, held three steps as a flick is.
		const auto BackLegRoundhouse = [&Hold, &Idle](float TowardBackLeg)
		{
			FOpenStanceFighterControls C;
			C.bRT = true;
			C.RightStick = FVector2D(TowardBackLeg, 0.0f);
			Hold(3.0f / 60.0f, C);
			FOpenStanceFighterControls Release;
			Release.bRT = true;
			Hold(2.0f / 60.0f, Release);
			Hold(1.6f, Idle);
		};
		Caption(TEXT("Back-leg roundhouse (RT + RS toward the back leg): the captured kick, left leg from right lead"));
		BackLegRoundhouse(-1.0f);
		Caption(TEXT("Switch to left lead"));
		Press(Switch, 1.3f);
		Caption(TEXT("Back-leg roundhouse from left lead: the right leg, as captured"));
		BackLegRoundhouse(1.0f);
		// The same kick from each of the other guards: the arms hold the guard through it.
		Caption(TEXT("Guard change: High to Cross"));
		Press(Pad(EOpenStanceDPad::Left), 1.2f);
		Caption(TEXT("Roundhouse from the Cross guard: the arms keep the guard"));
		BackLegRoundhouse(1.0f);
		Caption(TEXT("Guard change: Cross to Low"));
		Press(Pad(EOpenStanceDPad::Down), 1.2f);
		Caption(TEXT("Roundhouse from the Low guard"));
		BackLegRoundhouse(1.0f);
		Caption(TEXT("Guard change: Low to Mixed"));
		Press(Pad(EOpenStanceDPad::Right), 1.2f);
		Caption(TEXT("Roundhouse from the Mixed guard"));
		BackLegRoundhouse(1.0f);
	}
}

namespace
{
	/**
	 * os.PlayShowcase falls: head kicks reaching the opponent's head, then a knockdown on each fighter by a head kick and
	 * a body kick (the ragdoll falls from the hit, then the get-up from where it lies). Caption lines starting with '!'
	 * are actions, not shown: "!knockdown <fighter> <Head|Trunk>" knocks that fighter (0 Chung, 1 Hong) down as if hit
	 * there by the other.
	 */
	void BuildFallsTrack(FOpenStanceGreyboxProof::FTrack& Track)
	{
		Track = FOpenStanceGreyboxProof::FTrack();
		const FOpenStanceFighterControls Idle;
		const auto Hold = [&Track](float Seconds, const FOpenStanceFighterControls& Controls)
		{
			for (int32 Step = FMath::RoundToInt(Seconds * 60.0f); Step > 0; --Step)
			{
				Track.Chung.Add(Controls);
			}
		};
		const auto Caption = [&Track](const TCHAR* Text) { Track.Captions.Emplace(Track.Chung.Num(), Text); };
		const auto Kick = [&Hold, &Idle](float Stick, bool bHead, bool bBackLeg)
		{
			FOpenStanceFighterControls C;
			C.bRB = bHead;
			C.bRT = bBackLeg;
			C.RightStick = FVector2D(Stick, 0.0f);
			Hold(3.0f / 60.0f, C);
			FOpenStanceFighterControls Release;
			Release.bRB = bHead;
			Release.bRT = bBackLeg;
			Hold(2.0f / 60.0f, Release);
			Hold(1.8f, Idle);
		};
		FOpenStanceFighterControls Forward;
		Forward.LeftStick = FVector2D(0.0f, 1.0f);

		Caption(TEXT("Opening ceremony"));
		Hold(4.3f, Idle);
		Caption(TEXT("Close in"));
		Hold(0.9f, Forward);
		Hold(0.4f, Idle);
		Caption(TEXT("Lead-leg head roundhouse (RB + RS toward the lead leg): the foot reaches the opponent's head, Flexibility 70"));
		Kick(1.0f, true, false);
		Caption(TEXT("Back-leg head roundhouse (RB + RT + RS toward the back leg)"));
		Kick(-1.0f, true, true);
		Caption(TEXT("Hong knocked down by a head kick: the ragdoll falls from the hit, then gets up from where it lies"));
		Caption(TEXT("!knockdown 1 Head"));
		Hold(4.6f, Idle);
		Caption(TEXT("Chung knocked down by a body kick: no ragdoll, he folds onto a knee and gets up"));
		Caption(TEXT("!knockdown 0 Trunk"));
		Hold(4.6f, Idle);
		Caption(TEXT("Chung caught in the air: a jump kick hit mid-jump falls as a ragdoll"));
		FOpenStanceFighterControls JumpTap;
		JumpTap.bY = true;
		Hold(2.0f / 60.0f, JumpTap);
		Hold(2.0f / 60.0f, Idle);
		Kick(1.0f, false, false);
		Track.Captions.Emplace(Track.Chung.Num() - FMath::RoundToInt(1.8f * 60.0f) + 14, TEXT("!hit 0 Trunk"));   // mid-jump
		Hold(3.4f, Idle);
	}
}

bool UOpenStanceCombatDebugSubsystem::PlayShowcase(bool bQuitAfter, bool bFalls, bool bMatch)
{
	ShowcaseMatch.Reset();
	if (bMatch)
	{
		// A real two-fighter match: the director drives both pads (FOpenStanceShowcaseMatch); no fixed track
		ProofTrack = FOpenStanceGreyboxProof::FTrack();
		ShowcaseMatch = MakeShared<FOpenStanceShowcaseMatch>(static_cast<FOpenStanceShowcaseMatch::EScript>(ShowcaseScript));
		ShowcaseMatch->LogSink = [](const FString& Line) { UE_LOG(LogOpenStanceCombat, Display, TEXT("%s"), *Line); };
	}
	else if (bFalls)
	{
		BuildFallsTrack(ProofTrack);
	}
	else
	{
		BuildShowcaseTrack(ProofTrack);
	}
	Sim.bInfiniteStamina = true;
	ProofResult.Reset();
	bShowcase = true;
	ShowcaseWarmUpFrames = 0;
	bQuitAfterShowcase = bQuitAfter;
	ShowcaseQuitAt = 0.0;
	bPlayingProof = true;
	SetGreyboxActive(true);
	return true;
}

void UOpenStanceCombatDebugSubsystem::FinishProof()
{
	if (bShowcase)
	{
		bPlayingProof = false;
		bShowcase = false;
		ProofCaption.Reset();
		ProofResult = TEXT("Captured footwork, switch, guard changes and ceremony (Subject 2)");
		// World real time: the fixed step when recorded with -benchmark -fps.
		ProofResultUntil = (GetWorld() ? GetWorld()->GetRealTimeSeconds() : 0.0) + 3.0;
		if (bQuitAfterShowcase)
		{
			ShowcaseQuitAt = ProofResultUntil - 1.0;
		}
		UE_LOG(LogOpenStanceCombat, Display, TEXT("os.PlayShowcase finished"));
		return;
	}
	bPlayingProof = false;
	ProofCaption.Reset();
	const int32 Chung = Sim.Fighters[0].State.Score, Hong = Sim.Fighters[1].State.Score;
	const bool bPassed = Chung == FOpenStanceGreyboxProof::ExpectedChungScore && Hong == 0;
	ProofResult = FString::Printf(TEXT("Greybox Proof %s · Chung %d, Hong %d"), bPassed ? TEXT("Passed") : TEXT("Failed"), Chung, Hong);
	// World real time: wall-clock in play, the fixed step when a clip is recorded with -benchmark -fps.
	ProofResultUntil = (GetWorld() ? GetWorld()->GetRealTimeSeconds() : 0.0) + 8.0;
	UE_LOG(LogOpenStanceCombat, Display, TEXT("%s (live playback)"), *ProofResult);
}

void UOpenStanceCombatDebugSubsystem::DrawProofCaption(UCanvas* Canvas) const
{
	const bool bResult = !ProofResult.IsEmpty() && GetWorld() && GetWorld()->GetRealTimeSeconds() < ProofResultUntil;
	const FString& Text = bPlayingProof ? ProofCaption : (bResult ? ProofResult : ProofCaption);
	if (Text.IsEmpty() || !GEngine)
	{
		return;
	}
	// Above the HUD's score call at the bottom, clear of the scoreboard, large enough to read on video.
	UFont* Font = GEngine->GetLargeFont();
	const float Scale = FMath::Max(1.0f, Canvas->SizeY / 600.0f);
	float Width = 0.0f, Height = 0.0f;
	Canvas->StrLen(Font, Text, Width, Height);
	Width *= Scale;
	Height *= Scale;
	const FVector2D At((Canvas->SizeX - Width) * 0.5f, Canvas->SizeY * 0.71f);
	FCanvasTileItem Back(At - FVector2D(14.0f, 8.0f), FVector2D(Width + 28.0f, Height + 16.0f), FLinearColor(0.0f, 0.0f, 0.0f, 0.55f));
	Back.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Back);
	const FColor Colour = bPlayingProof ? FColor::White : (ProofResult.Contains(TEXT("Passed")) ? FColor(120, 230, 120) : FColor(255, 110, 110));
	FCanvasTextItem Item(At, FText::FromString(Text), Font, Colour);
	Item.Scale = FVector2D(Scale, Scale);
	Item.EnableShadow(FLinearColor::Black);
	Canvas->DrawItem(Item);
}

APlayerController* UOpenStanceCombatDebugSubsystem::GetFighterPad(int32 FighterIndex, bool bCreate)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}
	// The controller chosen for this fighter on the Versus screen; none and the fighter stands
	const int32 PadId = FighterIndex >= 0 && FighterIndex < 2 ? FighterPadIds[FighterIndex] : INDEX_NONE;
	if (PadId == INDEX_NONE)
	{
		return nullptr;
	}
	const ULocalPlayer* Official = World->GetFirstLocalPlayerFromController();
	APlayerController* Pad = nullptr;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* Controller = It->Get();
		const ULocalPlayer* Local = Controller ? Controller->GetLocalPlayer() : nullptr;
		if (Local && Local != Official && Local->GetControllerId() == PadId)
		{
			Pad = Controller;
			break;
		}
	}
	if (!Pad && bCreate)
	{
		// One full-screen view, the referee's or spectator's: the fighters' players have no view of their own.
		if (UGameViewportClient* Viewport = World->GetGameViewport())
		{
			Viewport->SetForceDisableSplitscreen(true);
		}
		Pad = UGameplayStatics::CreatePlayer(World, PadId, true);
		UE_LOG(LogOpenStanceCombat, Display, TEXT("Greybox: %s on controller %d %s"), FighterIndex == 0 ? TEXT("Chung") : TEXT("Hong"), PadId + 1,
			Pad ? TEXT("joined") : TEXT("could not be created"));
	}
	return Pad;
}

void UOpenStanceCombatDebugSubsystem::RemoveFighterPads()
{
	UWorld* World = GetWorld();
	for (int32 Index = 2; Index >= 1 && World; --Index)
	{
		// Player 2 in a 1P vs 2P match is RemovePlayerTwo's; these are only the fighters' pads of the referee and spectator.
		if (Index == 1 && bTwoPlayers)
		{
			continue;
		}
		if (APlayerController* Pad = UGameplayStatics::GetPlayerController(World, Index))
		{
			UGameplayStatics::RemovePlayer(Pad, true);
		}
	}
	// The official may have been on another controller; the menu is player 1's again (controller 0)
	if (ULocalPlayer* First = World ? World->GetFirstLocalPlayerFromController() : nullptr)
	{
		if (First->GetControllerId() != 0 && !bTwoPlayers)
		{
			First->SetControllerId(0);
		}
	}
	if (UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr)
	{
		Viewport->SetForceDisableSplitscreen(false);
	}
}

void UOpenStanceCombatDebugSubsystem::DevSetMatchMode(const FString& ModeName)
{
	if (UOpenStanceMenuSubsystem* Menu = GetMenu())
	{
		FOpenStanceMenuSession& Session = Menu->GetSession();
		Session.Mode = ModeName.Equals(TEXT("Referee"), ESearchCase::IgnoreCase) ? EOpenStanceMatchMode::Referee
			: ModeName.Equals(TEXT("Spectator"), ESearchCase::IgnoreCase) ? EOpenStanceMatchMode::Spectator : EOpenStanceMatchMode::Sparring;
		if (OpenStanceVersus::IsOfficialMode(Session))
		{
			// Without the Versus screen: player 1 officiates, controllers 2 and 3 play Chung and Hong
			Session.bSideChosen = false;
			Session.bPlayerTwoHere = Session.bPlayerThreeHere = true;
			Session.bPlayerTwoSideChosen = Session.bPlayerThreeSideChosen = true;
			Session.PlayerTwoSide = EOpenStanceSide::Chung;
			Session.PlayerThreeSide = EOpenStanceSide::Hong;
		}
	}
	SetGreyboxActive(false);
	SetGreyboxActive(true);
}

bool UOpenStanceCombatDebugSubsystem::DevRefereeCall(const FString& CallName, int32 FighterIndex)
{
	if (!bRefereeMode)
	{
		return false;
	}
	RefereeSelected = FMath::Clamp(FighterIndex, 0, 1);
	using C = EOpenStanceRefereeCommand;
	const FString Name = CallName.ToLower();
	if (Name == TEXT("charyeot") || Name == TEXT("kyeongrye") || Name == TEXT("bow")) { MakeRefereeCall(C::AttentionOrBow, CallName.ToUpper()); }
	else if (Name == TEXT("joonbi") || Name == TEXT("ready")) { MakeRefereeCall(C::Ready, TEXT("JOON-BI")); }
	else if (Name == TEXT("shijak") || Name == TEXT("kyesok") || Name == TEXT("start")) { MakeRefereeCall(C::StartOrContinue, CallName.ToUpper()); }
	else if (Name == TEXT("kalyeo") || Name == TEXT("break")) { MakeRefereeCall(C::Break, TEXT("KAL-YEO")); }
	else if (Name == TEXT("keuman") || Name == TEXT("stop")) { MakeRefereeCall(C::Stop, TEXT("KEU-MAN")); }
	else if (Name == TEXT("gamjeom")) { MakeRefereeCall(C::GamJeom, TEXT("GAM-JEOM"), FOpenStanceMatchSim::GetRefereeReasons()[0]); }
	else if (Name == TEXT("seung") || Name == TEXT("raise")) { MakeRefereeCall(C::RaiseHand, TEXT("SEUNG")); }
	else if (Name == TEXT("wheel")) { bReasonWheelOpen = !bReasonWheelOpen; }   // shows the gam-jeom wheel, for captures
	else { return false; }
	return true;
}

void UOpenStanceCombatDebugSubsystem::DevSetSpectatorCamera(int32 View)
{
	ViewerCamera = FMath::Clamp(View, 0, GetSpectatorCameraNames().Num() - 1);
}

const TArray<FString>& UOpenStanceCombatDebugSubsystem::GetSpectatorCameraNames()
{
	static const TArray<FString> Names = { TEXT("Match"), TEXT("Side-On"), TEXT("Referee's View"), TEXT("Overhead"), TEXT("Free") };
	return Names;
}

void UOpenStanceCombatDebugSubsystem::MakeRefereeCall(EOpenStanceRefereeCommand Command, const FString& Term, const FString& Reason)
{
	const bool bTook = Sim.RefereeCall(Command, RefereeSelected, Reason);
	LastRefereeCall = bTook ? Term : FString::Printf(TEXT("%s: not now"), *Term);
	const UWorld* World = GetWorld();
	LastRefereeCallTime = World ? World->GetTimeSeconds() : 0.0;
}

void UOpenStanceCombatDebugSubsystem::UpdateViewerInput(const FOpenStanceFighterControls& Viewer, float DeltaTime)
{
	const FOpenStanceFighterControls& Before = PrevViewer;
	const auto Pressed = [](bool bNow, bool bWas) { return bNow && !bWas; };
	constexpr float StickDead = 0.25f;
	const auto Dead = [StickDead](float Value) { return FMath::Abs(Value) < StickDead ? 0.0f : Value; };

	if (bRefereeMode)
	{
		// Walk (LS) in the camera's frame and turn (RS); RS picks the gam-jeom reason instead while X is held.
		FVector Forward = Camera ? Camera->GetActorForwardVector() : FVector::ForwardVector;
		FVector Right = Camera ? Camera->GetActorRightVector() : FVector::RightVector;
		Forward.Z = Right.Z = 0.0;
		Forward.Normalize();
		Right.Normalize();
		const FVector Move = Forward * Dead(Viewer.LeftStick.Y) + Right * Dead(Viewer.LeftStick.X);
		const float Turn = Viewer.bX ? 0.0f : Dead(Viewer.RightStick.X) * 120.0f;
		Referee.SetPlayerInput(FVector2D(Move.X, Move.Y), Turn);

		if (Pressed(Viewer.bLB, Before.bLB)) { RefereeSelected = 0; }
		if (Pressed(Viewer.bRB, Before.bRB)) { RefereeSelected = 1; }
		if (Pressed(Viewer.bA, Before.bA)) { MakeRefereeCall(EOpenStanceRefereeCommand::StartOrContinue, Sim.Match.State == EOpenStanceMatchState::Stopped ? TEXT("KYE-SOK") : TEXT("SHI-JAK")); }
		if (Pressed(Viewer.bB, Before.bB)) { MakeRefereeCall(EOpenStanceRefereeCommand::Break, TEXT("KAL-YEO")); }
		if (Pressed(Viewer.bY, Before.bY)) { MakeRefereeCall(EOpenStanceRefereeCommand::Stop, TEXT("KEU-MAN")); }
		if (Pressed(Viewer.bRT, Before.bRT))
		{
			MakeRefereeCall(EOpenStanceRefereeCommand::RaiseHand, RefereeSelected == 0 ? TEXT("CHUNG SEUNG") : TEXT("HONG SEUNG"));
		}
		if (Viewer.DPad == EOpenStanceDPad::Up && Before.DPad != EOpenStanceDPad::Up)
		{
			MakeRefereeCall(EOpenStanceRefereeCommand::AttentionOrBow, TEXT("CHARYEOT / KYEONGRYE"));
		}
		if (Viewer.DPad == EOpenStanceDPad::Down && Before.DPad != EOpenStanceDPad::Down)
		{
			MakeRefereeCall(EOpenStanceRefereeCommand::Ready, TEXT("JOON-BI"));
		}
		Sim.SetRefereeCounting(Viewer.bLT);

		// GAM-JEOM: hold X, point RS at a reason on the wheel (Up first, clockwise), release X to call it.
		if (Viewer.bX)
		{
			if (!bReasonWheelOpen)
			{
				bReasonWheelOpen = true;
				ReasonIndex = 0;
			}
			if (Viewer.RightStick.Size() > 0.5f)
			{
				const float Clockwise = FMath::RadiansToDegrees(FMath::Atan2(Viewer.RightStick.X, Viewer.RightStick.Y));
				ReasonIndex = (FMath::RoundToInt((Clockwise + 360.0f) / 45.0f)) % FOpenStanceMatchSim::GetRefereeReasons().Num();
			}
		}
		else if (bReasonWheelOpen)
		{
			bReasonWheelOpen = false;
			const FString& Reason = FOpenStanceMatchSim::GetRefereeReasons()[ReasonIndex];
			MakeRefereeCall(EOpenStanceRefereeCommand::GamJeom, FString::Printf(TEXT("GAM-JEOM, %s: %s"), RefereeSelected == 0 ? TEXT("Chung") : TEXT("Hong"), *Reason), Reason);
		}
		return;
	}

	// Spectator: LB and RB through the views, LT and RT zoom, RS orbits (or looks, in Free), LS moves the free camera,
	// X shows the other side of the mat, Y hides these prompts, A skips the break between rounds.
	const int32 Views = GetSpectatorCameraNames().Num();
	if (Pressed(Viewer.bLB, Before.bLB)) { ViewerCamera = (ViewerCamera + Views - 1) % Views; }
	if (Pressed(Viewer.bRB, Before.bRB)) { ViewerCamera = (ViewerCamera + 1) % Views; }
	if (Pressed(Viewer.bX, Before.bX)) { bViewerFlip = !bViewerFlip; ViewerOrbitDeg = 0.0f; }
	if (Pressed(Viewer.bY, Before.bY)) { bViewerPrompts = !bViewerPrompts; }
	if (Pressed(Viewer.bA, Before.bA)) { Sim.SkipBreak(); }
	const float ZoomRate = (Viewer.bRT ? 1.0f : 0.0f) - (Viewer.bLT ? 1.0f : 0.0f);
	ViewerZoom = FMath::Clamp(ViewerZoom * FMath::Exp(ZoomRate * 0.9f * DeltaTime), 0.5f, 2.5f);
	if (GetSpectatorCameraNames()[ViewerCamera] == TEXT("Free"))
	{
		FreeCameraRotation.Yaw += Dead(Viewer.RightStick.X) * 90.0f * DeltaTime;
		FreeCameraRotation.Pitch = FMath::Clamp(FreeCameraRotation.Pitch + Dead(Viewer.RightStick.Y) * 70.0f * DeltaTime, -80.0f, 60.0f);
		const FRotator YawOnly(0.0f, FreeCameraRotation.Yaw, 0.0f);
		FreeCameraPosition += (YawOnly.Vector() * Dead(Viewer.LeftStick.Y) + FRotationMatrix(YawOnly).GetUnitAxis(EAxis::Y) * Dead(Viewer.LeftStick.X)) * 400.0f * DeltaTime;
		if (Viewer.DPad == EOpenStanceDPad::Up) { FreeCameraPosition.Z += 200.0f * DeltaTime; }
		if (Viewer.DPad == EOpenStanceDPad::Down) { FreeCameraPosition.Z = FMath::Max(Origin.Z + 30.0f, FreeCameraPosition.Z - 200.0f * DeltaTime); }
	}
	else
	{
		ViewerOrbitDeg += Dead(Viewer.RightStick.X) * 90.0f * DeltaTime;
	}
}

void UOpenStanceCombatDebugSubsystem::DriveViewerCamera(float DeltaTime)
{
	// Referee Mode switches by default: side-on while the fighters exchange, over the referee's shoulder when play stops.
	const bool bLive = Sim.Match.State == EOpenStanceMatchState::Running && !Sim.IsInClinch();
	const FString View = !bRefereeMode ? GetSpectatorCameraNames()[ViewerCamera]
		: RefereeCameraMode == 1 ? TEXT("Third-Person") : RefereeCameraMode == 2 ? TEXT("Side-On")
		: bLive ? TEXT("Side-On") : TEXT("Third-Person");
	const bool bViewChanged = !ShownViewerView.IsEmpty() && View != ShownViewerView;
	ShownViewerView = View;
	if (View == TEXT("Match"))
	{
		DriveCamera(Camera, Director, 0, DeltaTime);   // the combat camera, from behind Chung
		return;
	}
	const FVector A = ToWorld(Sim.Fighters[0].Motion.Position);
	const FVector B = ToWorld(Sim.Fighters[1].Motion.Position);
	const FVector Mid = (A + B) * 0.5f + FVector(0.0, 0.0, 110.0);
	FVector Line = B - A;
	Line.Z = 0.0;
	Line = Line.IsNearlyZero() ? FVector::ForwardVector : Line.GetSafeNormal();
	const FVector Across = FVector::CrossProduct(FVector::UpVector, Line) * (bViewerFlip ? -1.0 : 1.0);
	const float Spread = static_cast<float>(FVector::Dist2D(A, B));

	FVector Position;
	FRotator Rotation;
	float FieldOfView = 55.0f;
	bool bSnap = false;
	if (View == TEXT("Side-On"))
	{
		const FVector Direction = Across.RotateAngleAxis(ViewerOrbitDeg, FVector::UpVector);
		const float Distance = FMath::Clamp(Spread * 1.1f + 320.0f, 380.0f, 900.0f) / ViewerZoom;
		Position = Mid + Direction * Distance + FVector(0.0, 0.0, 40.0);
		Rotation = (Mid - Position).Rotation();
	}
	else if (View == TEXT("Third-Person") || View == TEXT("Referee's View"))
	{
		const FVector Ref = ToWorld(Referee.GetPosition());
		FVector Forward(Referee.GetFacing().X, Referee.GetFacing().Y, 0.0);
		Forward = Forward.IsNearlyZero() ? FVector::ForwardVector : Forward.GetSafeNormal();
		if (View == TEXT("Third-Person"))
		{
			// A third-person camera centred behind the referee, high enough to see over them to the fighters (GDD 3.5).
			Position = Ref - Forward * (420.0f / ViewerZoom) + FVector(0.0, 0.0, 290.0);
			Rotation = (Ref + Forward * 260.0f + FVector(0.0, 0.0, 90.0) - Position).Rotation();
			FieldOfView = 65.0f;
		}
		else
		{
			// The referee's eyes, on the fighters.
			Position = Ref + FVector(0.0, 0.0, 168.0);
			Rotation = (Mid - Position).Rotation();
			FieldOfView = 55.0f / ViewerZoom;
		}
	}
	else if (View == TEXT("Overhead"))
	{
		FieldOfView = FMath::Clamp(75.0f / ViewerZoom, 30.0f, 90.0f);
		// Steeply down from under the ceiling (the venues' ceilings start at about 4.5 m), the zoom bringing it lower.
		Position = Mid + Across * 140.0f + FVector(0.0, 0.0, FMath::Clamp(230.0f + Spread * 0.3f, 240.0f, 320.0f) / FMath::Max(ViewerZoom, 1.0f));
		Rotation = (Mid - Position).Rotation();
	}
	else
	{
		Position = FreeCameraPosition;
		Rotation = FreeCameraRotation;
		FieldOfView = FMath::Clamp(60.0f / ViewerZoom, 20.0f, 100.0f);
		bSnap = true;
	}
	UCameraComponent* Lens = Camera->FindComponentByClass<UCameraComponent>();
	if (bSnap || bViewChanged)
	{
		// A new view is a cut, as a broadcast cuts to the referee at a stop.
		Camera->SetActorLocationAndRotation(Position, Rotation);
		if (Lens && bViewChanged)
		{
			Lens->SetFieldOfView(FieldOfView);
		}
	}
	else
	{
		Camera->SetActorLocationAndRotation(FMath::VInterpTo(Camera->GetActorLocation(), Position, DeltaTime, FollowCameraSpeed),
			FMath::RInterpTo(Camera->GetActorRotation(), Rotation, DeltaTime, FollowCameraSpeed));
	}
	if (Lens)
	{
		Lens->SetFieldOfView(FMath::FInterpTo(Lens->FieldOfView, FieldOfView, DeltaTime, FollowCameraSpeed));
	}
}

FString UOpenStanceCombatDebugSubsystem::BuildViewerPrompt() const
{
	if (bSpectatorMode)
	{
		if (!bViewerPrompts)
		{
			return FString();
		}
		const bool bFree = GetSpectatorCameraNames()[ViewerCamera] == TEXT("Free");
		FString Text = FString::Printf(TEXT("SPECTATOR  \u00b7  Camera: %s (LB / RB)\n%s"), *GetSpectatorCameraNames()[ViewerCamera],
			bFree ? TEXT("LS move   RS look   D-pad \u2191 / \u2193 height   LT / RT zoom   X other side   Y hide   A skip break")
				: TEXT("RS orbit   LT / RT zoom   X other side   Y hide   A skip break"));
		if (!bFighterPads)
		{
			Text += TEXT("\nNo controller on the fighters: the AI plays them");
		}
		return Text;
	}
	if (!bRefereeMode)
	{
		return FString();
	}

	// Referee: who is selected, what can be called now, and the last call.
	const FString Selected = RefereeSelected == 0 ? TEXT("CHUNG") : TEXT("HONG");
	FString Now;
	switch (Sim.Match.State)
	{
	case EOpenStanceMatchState::Ready:
		Now = TEXT("D-pad \u2191 CHARYEOT, KYEONGRYE   D-pad \u2193 JOON-BI   A SHI-JAK");
		break;
	case EOpenStanceMatchState::Running:
		Now = Sim.IsInClinch() ? TEXT("Clinch: B KAL-YEO") : TEXT("B KAL-YEO   Y KEU-MAN   Hold X GAM-JEOM");
		break;
	case EOpenStanceMatchState::Stopped:
		Now = Sim.IsCounting() ? FString::Printf(TEXT("Knockdown: hold LT to count (%d)   A KYE-SOK once up"), Sim.GetCount())
			: Sim.IsInClinch() ? FString(TEXT("Parting the fighters")) : FString(TEXT("A KYE-SOK   Hold X GAM-JEOM"));
		break;
	case EOpenStanceMatchState::RoundBreak:
		Now = TEXT("Round over: Y KEU-MAN   A next round");
		break;
	case EOpenStanceMatchState::Finished:
		Now = Sim.bHandRaised ? TEXT("D-pad \u2191 KYEONGRYE") : TEXT("Match over: Y KEU-MAN   RT raise the selected fighter's hand");
		break;
	default:
		break;
	}
	if (bReasonWheelOpen)
	{
		Now = FString::Printf(TEXT("GAM-JEOM to %s:  %s   (RS chooses, release X to call)"), *Selected, *FOpenStanceMatchSim::GetRefereeReasons()[ReasonIndex]);
	}
	FString Text = FString::Printf(TEXT("REFEREE  \u00b7  Selected: %s (LB Chung / RB Hong)\n%s\nLS walk   RS turn"), *Selected, *Now);
	const UWorld* World = GetWorld();
	if (!LastRefereeCall.IsEmpty() && World && World->GetTimeSeconds() - LastRefereeCallTime < 2.5)
	{
		Text += FString::Printf(TEXT("   \u00b7   You called: %s"), *LastRefereeCall);
	}
	return Text;
}

void UOpenStanceCombatDebugSubsystem::DrawViewerPrompts(UCanvas* Canvas) const
{
	if (!bRefereeMode || !bReasonWheelOpen)
	{
		return;
	}
	// The gam-jeom wheel: RS points at a reason, release X to call it on the selected fighter.
	UFont* Font = GEngine->GetMediumFont();
	const float Scale = FMath::Clamp(Canvas->SizeY / 720.0f, 0.8f, 2.0f);
	const TArray<FString>& Reasons = FOpenStanceMatchSim::GetRefereeReasons();
	const FVector2D Centre(Canvas->SizeX * 0.5f, Canvas->SizeY * 0.45f);
	const float Radius = 150.0f * Scale;
	for (int32 Index = 0; Index < Reasons.Num(); ++Index)
	{
		const float Angle = FMath::DegreesToRadians(45.0f * Index);
		const FVector2D At = Centre + FVector2D(FMath::Sin(Angle), -FMath::Cos(Angle)) * Radius;
		float Width = 0.0f, Height = 0.0f;
		Canvas->StrLen(Font, Reasons[Index], Width, Height);
		FCanvasTextItem Item(FVector2D(At.X - Width * Scale * 0.5f, At.Y - Height * Scale * 0.5f), FText::FromString(Reasons[Index]), Font,
			Index == ReasonIndex ? FColor(255, 214, 120) : FColor(200, 200, 200));
		Item.Scale = FVector2D(Scale, Scale);
		Item.EnableShadow(FLinearColor::Black);
		Canvas->DrawItem(Item);
	}
}

FOpenStanceFighterControls UOpenStanceCombatDebugSubsystem::PollController() const
{
	return PollPad(GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr);
}

bool UOpenStanceCombatDebugSubsystem::IsTwoPlayerMatch() const
{
	const UOpenStanceMenuSubsystem* Menu = GetMenu();
	if (Menu && Menu->GetSession().Mode == EOpenStanceMatchMode::Tournament)
	{
		// A Tournament pairing between the two local players in the bracket (GDD 3.1)
		return Menu->BuildMatchSetup().bTwoPlayers;
	}
	return Menu && Menu->GetSession().Mode == EOpenStanceMatchMode::Sparring
		&& Menu->GetChoiceIndex(EOpenStanceMenuScreen::Sparring, TEXT("Players"), 0) == 1;
}

APlayerController* UOpenStanceCombatDebugSubsystem::GetPlayerTwo(bool bCreate)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}
	APlayerController* Two = UGameplayStatics::GetPlayerController(World, 1);
	if (!Two && bCreate)
	{
		// The second local player takes the second pad. No split screen: one match camera for both (GDD 7.5).
		if (UGameViewportClient* Viewport = World->GetGameViewport())
		{
			Viewport->SetForceDisableSplitscreen(false);
		}
		Two = UGameplayStatics::CreatePlayer(World, 1, true);
		UE_LOG(LogOpenStanceCombat, Display, TEXT("Greybox: player 2 %s"), Two ? TEXT("joined on the second controller") : TEXT("could not be created"));
	}
	if (Two && CameraTwo)
	{
		Two->SetViewTarget(CameraTwo);
	}
	return Two;
}

void UOpenStanceCombatDebugSubsystem::RemovePlayerTwo()
{
	UWorld* World = GetWorld();
	if (APlayerController* Two = World ? UGameplayStatics::GetPlayerController(World, 1) : nullptr)
	{
		UGameplayStatics::RemovePlayer(Two, true);
	}
	bPrevPlayerTwoMenu = false;
}

void UOpenStanceCombatDebugSubsystem::HandleInputDeviceConnection(EInputDeviceConnectionState NewState, FPlatformUserId User, FInputDeviceId Device)
{
	if (!bGreybox || NewState != EInputDeviceConnectionState::Disconnected)
	{
		return;
	}
	// A player lost their pad: hold the match on the pause menu; play resumes when they reconnect and choose Resume.
	UE_LOG(LogOpenStanceCombat, Display, TEXT("Greybox: a controller disconnected (device %d); match paused"), Device.GetId());
	if (UOpenStanceMenuSubsystem* Menu = GetMenu())
	{
		if (!Menu->GetMatchModel()->IsPaused())
		{
			Menu->ShowPauseMenu();
		}
		Menu->GetMatchModel()->SetCall(TEXT("CONTROLLER"), TEXT("Reconnect the controller, then Resume"));
	}
}

FOpenStanceFighterControls UOpenStanceCombatDebugSubsystem::PollPad(const APlayerController* PC)
{
	FOpenStanceFighterControls C;
	if (!PC)
	{
		return C;
	}
	C.LeftStick = FVector2D(PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftX), PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftY));
	C.RightStick = FVector2D(PC->GetInputAnalogKeyState(EKeys::Gamepad_RightX), PC->GetInputAnalogKeyState(EKeys::Gamepad_RightY));
#if !UE_BUILD_SHIPPING
	if (CVarInvertRightStickY.GetValueOnGameThread() != 0)
	{
		C.RightStick.Y = -C.RightStick.Y;
	}
#endif
	C.bA = PC->IsInputKeyDown(EKeys::Gamepad_FaceButton_Bottom);
	C.bB = PC->IsInputKeyDown(EKeys::Gamepad_FaceButton_Right);
	C.bX = PC->IsInputKeyDown(EKeys::Gamepad_FaceButton_Left);
	C.bY = PC->IsInputKeyDown(EKeys::Gamepad_FaceButton_Top);
	C.bLB = PC->IsInputKeyDown(EKeys::Gamepad_LeftShoulder);
	C.bRB = PC->IsInputKeyDown(EKeys::Gamepad_RightShoulder);
	C.bLT = PC->IsInputKeyDown(EKeys::Gamepad_LeftTrigger);
	C.bRT = PC->IsInputKeyDown(EKeys::Gamepad_RightTrigger);
	if (PC->IsInputKeyDown(EKeys::Gamepad_DPad_Up)) { C.DPad = EOpenStanceDPad::Up; }
	else if (PC->IsInputKeyDown(EKeys::Gamepad_DPad_Left)) { C.DPad = EOpenStanceDPad::Left; }
	else if (PC->IsInputKeyDown(EKeys::Gamepad_DPad_Right)) { C.DPad = EOpenStanceDPad::Right; }
	else if (PC->IsInputKeyDown(EKeys::Gamepad_DPad_Down)) { C.DPad = EOpenStanceDPad::Down; }
	return C;
}

void UOpenStanceCombatDebugSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (bAutoStartPending && GetWorld()->GetFirstPlayerController())
	{
		bAutoStartPending = false;
		SetGreyboxActive(true);
	}
	if (bShowInput)
	{
		UpdateInputLog();
	}
	if (!bGreybox)
	{
		return;
	}
	if (bShowcase)
	{
		// The showcase's pose trace (Tools/Mocap/check_showcase_motion.py reads it): each fighter's key bones in world
		// space and the clip it shows, once a frame, for finding pops, holds and jitter in the recording.
		static const FName TraceBones[] = {TEXT("pelvis"), TEXT("head"), TEXT("hand_l"), TEXT("hand_r"), TEXT("lowerarm_l"),
			TEXT("lowerarm_r"), TEXT("foot_l"), TEXT("foot_r"), TEXT("calf_l"), TEXT("calf_r")};
		for (int32 Index = 0; Index < FighterBodies.Num(); ++Index)
		{
			const USkeletalMeshComponent* Body = FighterBodies[Index].Get();
			if (!Body)
			{
				continue;
			}
			FString Line = FString::Printf(TEXT("ShowcasePose %llu %d"), (unsigned long long)GFrameCounter, Index);
			for (const FName& Bone : TraceBones)
			{
				const FVector P = Body->GetSocketLocation(Bone);
				Line += FString::Printf(TEXT(" %.2f %.2f %.2f"), P.X, P.Y, P.Z);
			}
			Line += FString::Printf(TEXT(" %d %d"), Body->IsSimulatingPhysics() ? 1 : 0, ProofFrame);
			const UOpenStanceFighterAnimInstance* Fighter = Cast<UOpenStanceFighterAnimInstance>(Body->GetAnimInstance());
			const UAnimSequenceBase* Shown = Fighter ? Fighter->GetShownClip() : nullptr;
			Line += FString::Printf(TEXT(" %s %.2f %s"), Shown ? *Shown->GetName() : TEXT("-"), Fighter ? Fighter->GetBlendAlpha() : 1.0f,
				Body->GetRelativeScale3D().X < 0.0 ? TEXT("flipped") : TEXT("-"));
			// What the match says the fighter is doing, to check the clip against: stance, combat state, guard, a side
			// switch under way, and the facing (x y) the clip should be thrown along.
			if (Index == 0 || Index == 1)
			{
				const FOpenStanceFighterSim& F = Sim.Fighters[Index];
				Line += FString::Printf(TEXT(" %s %s %s %d %.3f %.3f"), F.State.Stance == EOpenStanceStance::RightLead ? TEXT("R") : TEXT("L"),
					*StaticEnum<EOpenStanceCombatState>()->GetNameStringByValue(static_cast<int64>(F.State.CombatState)),
					*StaticEnum<EOpenStanceGuard>()->GetNameStringByValue(static_cast<int64>(F.State.Guard)), F.Motion.bSwitching ? 1 : 0,
					F.Motion.Facing.X, F.Motion.Facing.Y);
				// The match position, and how far a technique's travel holds the mesh back from it (UpdateTechniqueTravel).
				const FVector2D Held = Travel[Index].Held + Travel[Index].CurrentResidual();
				Line += FString::Printf(TEXT(" %.1f %.1f %.1f %.1f"), F.Motion.Position.X, F.Motion.Position.Y, Held.X, Held.Y);
				// The shown clip's time, to find a moment of a clip in a recording.
				Line += FString::Printf(TEXT(" %.3f"), Fighter ? Fighter->GetShownTime() : 0.0f);
				// The shoulders and the middle knuckles, for the elbow's and the wrist's bend.
				static const FName ArmBones[] = {TEXT("upperarm_l"), TEXT("upperarm_r"), TEXT("middle_01_l"), TEXT("middle_01_r")};
				for (const FName& Bone : ArmBones)
				{
					const FVector P = Body->GetSocketLocation(Bone);
					Line += FString::Printf(TEXT(" %.2f %.2f %.2f"), P.X, P.Y, P.Z);
				}
			}
			UE_LOG(LogOpenStanceCombat, Display, TEXT("%s"), *Line);
		}
	}

	// The pause menu holds the match through the HUD's model: the simulation stops while it is paused.
	UOpenStanceMatchModel* Model = nullptr;
	if (bModelLinked)
	{
		if (UOpenStanceMenuSubsystem* Menu = GetMenu())
		{
			Model = Menu->GetMatchModel();
		}
	}
	const bool bHeld = Model && Model->IsPaused();
	bCameraHeld = bHeld;
	if (bHeld)
	{
		// The pad is working the pause menu: whatever is still pressed when it closes waits for its release.
		Sim.LockInput();
	}

	// A fixed step keeps the simulation the same whatever the frame rate, and slomo scales DeltaTime for free.
	Accumulator = bHeld ? 0.0f : Accumulator + FMath::Min(DeltaTime, 0.1f);
	FOpenStanceFighterControls PlayerControls = PollController();
	FOpenStanceFighterControls OpponentControls;
	if (bRefereeMode || bSpectatorMode)
	{
		// The official (local player 0, on the controller left in the middle of the Versus screen) officiates or watches; the fighters are on their chosen controllers, or stand.
		const FOpenStanceFighterControls Viewer = PlayerControls;
		if (!bHeld)
		{
			UpdateViewerInput(Viewer, DeltaTime);
		}
		PrevViewer = Viewer;
		PlayerControls = PollPad(GetFighterPad(0, false));
		OpponentControls = PollPad(GetFighterPad(1, false));
	}
	else if (bTwoPlayers)
	{
		// Player 2's own pad, through player 2's controller.
		const APlayerController* Two = GetPlayerTwo(false);
		OpponentControls = PollPad(Two);
		// Either player can pause: player 2's Menu button opens the same pause menu (player 1's is the match screen's).
		const bool bTwoMenu = Two && Two->IsInputKeyDown(EKeys::Gamepad_Special_Right);
		if (bTwoMenu && !bPrevPlayerTwoMenu && !bHeld)
		{
			if (UOpenStanceMenuSubsystem* Menu = GetMenu())
			{
				Menu->ShowPauseMenu();
			}
		}
		bPrevPlayerTwoMenu = bTwoMenu;
	}
	else if (AIMode == EOpenStanceAIMode::Mirror)
	{
		OpponentControls = PlayerControls;   // os.AIMode mirror: the opponent copies the player's controls
	}
	else
	{
		OpponentControls.bLT = AIMode == EOpenStanceAIMode::Block;
	}
	// A in the break between rounds skips it, once per press, from either player (GDD 8.2); in play A switches sides.
	// (In Referee Mode the referee's A starts the next round; in Spectator Mode the spectator's A skips the break.)
	const bool bSkipPressed = !bRefereeMode && !bSpectatorMode && (PlayerControls.bA || (bTwoPlayers && OpponentControls.bA));
	if (!bHeld && bSkipPressed && !bPrevSkipBreak)
	{
		Sim.SkipBreak();
	}
	bPrevSkipBreak = bSkipPressed;
	// Between rounds: once the stop has played (the referee's KEU-MAN gesture into the wide break shot), the match goes
	// to the pause menu, once per break. The break waits there; Resume lets it run on (A still skips it). Not in the
	// recorded showcase, the proof or the demo, which play themselves.
	if (Sim.Match.State != EOpenStanceMatchState::RoundBreak)
	{
		if (Sim.Match.State == EOpenStanceMatchState::Ready && Sim.Match.Round <= 1)
		{
			BreakPausedRound = 0;   // a new match
		}
	}
	else if (!bHeld && !bShowcase && !bPlayingProof && Model && !Model->bDemoMode && BreakPausedRound != Sim.Match.Round)
	{
		const UWorld* BreakWorld = GetWorld();
		const double BreakNow = BreakWorld ? BreakWorld->GetTimeSeconds() : 0.0;
		const bool bStopPlayed = Referee.GetPose() == EOpenStanceRefereePose::Stop && RefereeShownClip
			&& BreakNow - RefereeClipStart >= RefereeShownClip->GetPlayLength();
		const float BreakElapsed = Sim.RoundRules.BreakSeconds - Sim.GetPauseSecondsLeft();
		if (bStopPlayed || BreakElapsed >= BreakPauseMaxSeconds)
		{
			BreakPausedRound = Sim.Match.Round;
			if (UOpenStanceMenuSubsystem* Menu = GetMenu())
			{
				Menu->ShowPauseMenu();
			}
		}
	}
	// The deciding kick ends the proof: the result replaces the last stage's caption through the hold and on Results,
	// which can pause the simulation before the recorded track runs out.
	if (bPlayingProof && Sim.Fighters[0].State.CombatState == EOpenStanceCombatState::MatchFinished)
	{
		FinishProof();
	}
	if (bQuitAfterShowcase && ShowcaseQuitAt > 0.0 && GetWorld() && GetWorld()->GetRealTimeSeconds() >= ShowcaseQuitAt)
	{
		bQuitAfterShowcase = false;
		FPlatformMisc::RequestExit(false);
	}
	PushFighterPoses();
	if (bShowcase && bPlayingProof && ProofFrame == 0 && ShowcaseWarmUpFrames < 900)
	{
		// The showcase waits on its first frame until every material has its shaders and every texture its mips: run from
		// the editor, a material still compiling draws as the grey default checker (the doboks did, for seconds). The
		// encoder starts the video at the first caption, so these frames are left out.
		bool bReady = true;
#if WITH_EDITOR
		if (GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs() > 0)
		{
			GShaderCompilingManager->FinishAllCompilation();
			bReady = false;
		}
#endif
		if (IStreamingManager::Get().StreamAllResources(0.0f) > 0)
		{
			bReady = false;
		}
		++ShowcaseWarmUpFrames;
		if (!bReady || ShowcaseWarmUpFrames < 10)
		{
			Accumulator = 0.0f;
		}
	}
	while (Accumulator >= CombatDebugFixedStepSeconds)
	{
		// os.PlayProof: the recorded script drives Chung, one entry per step, and Hong stands still.
		if (bPlayingProof && ShowcaseMatch.IsValid())
		{
			// os.PlayShowcase match: both fighters from the director
			FOpenStanceFighterControls Both[2];
			const bool bMore = ShowcaseMatch->Step(Sim, Both);
			(PlayerIndex == 0 ? PlayerControls : OpponentControls) = Both[0];
			(PlayerIndex == 0 ? OpponentControls : PlayerControls) = Both[1];
			++ProofFrame;
			if (!bMore)
			{
				ShowcaseMatch.Reset();
				FinishProof();
			}
		}
		else if (bPlayingProof)
		{
			if (!ProofTrack.Chung.IsValidIndex(ProofFrame))
			{
				FinishProof();
			}
			else
			{
				for (const TPair<int32, FString>& Caption : ProofTrack.Captions)
				{
					if (Caption.Key == ProofFrame && (Caption.Value.StartsWith(TEXT("!knockdown")) || Caption.Value.StartsWith(TEXT("!hit"))))
					{
						// os.PlayShowcase falls: a hit on a fighter, as if the other's technique landed there ("!knockdown"
						// knocks down, "!hit" is a Normal hit, which knocks down a fighter caught in the air)
						TArray<FString> Parts;
						Caption.Value.ParseIntoArrayWS(Parts);
						const int32 Down = Parts.Num() > 1 ? FMath::Clamp(FCString::Atoi(*Parts[1]), 0, 1) : 1;
						Sim.Fighters[1 - Down].LastTarget = Parts.Num() > 2 ? Parts[2] : FString(TEXT("Trunk"));
						TArray<FOpenStanceCombatEvent> Events;
						Sim.Fighters[Down].Machine.ApplyHit(Caption.Value.StartsWith(TEXT("!hit")) ? EOpenStanceReactionSeverity::Normal
							: EOpenStanceReactionSeverity::Knockdown, Sim.Fighters[Down].State, Events);
						UE_CLOG(bShowcase, LogOpenStanceCombat, Display, TEXT("Showcase action: %s"), *Caption.Value);
						continue;
					}
					if (Caption.Key == ProofFrame)
					{
						ProofCaption = Caption.Value;
						// the frame number in the log's prefix lines the caption up with a -dumpmovie recording
						UE_CLOG(bShowcase, LogOpenStanceCombat, Display, TEXT("Showcase caption: %s"), *Caption.Value);
					}
				}
				PlayerControls = ProofTrack.Chung[ProofFrame++];
				OpponentControls = FOpenStanceFighterControls();
			}
		}
		// The AI fighters press their own controls each step, from what they can see of the match (GDD 16.7).
		for (int32 Fighter = 0; Fighter < 2; ++Fighter)
		{
			if (bAIFighter[Fighter] && !bPlayingProof && !bHeld)
			{
				(Fighter == PlayerIndex ? PlayerControls : OpponentControls) = AIFighters[Fighter].Step(Sim, Fighter, CombatDebugFixedStepSeconds);
			}
		}
		const FOpenStanceFighterControls& Chung = PlayerIndex == 0 ? PlayerControls : OpponentControls;
		const FOpenStanceFighterControls& Hong = PlayerIndex == 0 ? OpponentControls : PlayerControls;
		Sim.Step(CombatDebugFixedStepSeconds, Chung, Hong);
		Accumulator -= CombatDebugFixedStepSeconds;
	}
	if (Model)
	{
		// Referee Mode: the match is over for the HUD (and Results) once the referee has raised the winner's hand.
		if (!(bRefereeMode && Sim.Match.State == EOpenStanceMatchState::Finished && !Sim.bHandRaised))
		{
			ModelSync.Update(Sim, *Model);
		}
		Model->SetPrompt(BuildViewerPrompt());
	}
	UpdateCamera(DeltaTime);
	UpdateBodies();
	UpdateReferee(bCameraHeld ? 0.0f : DeltaTime);
	HandleInvertToggle();
	// The proof's input is in the side bar; Unreal's on-screen lines would sit on top of the HUD's video review panel.
	if (bPlayingProof || (!ProofResult.IsEmpty() && FPlatformTime::Seconds() < ProofResultUntil))
	{
		PrintedInputEvents = Sim.Fighters[PlayerIndex].InputEventCount;
	}
	else
	{
		PrintNewInputs();
		ShowLiveSticks(PlayerControls);
	}
	DrawWorld();
}

void UOpenStanceCombatDebugSubsystem::DrawWorld() const
{
#if ENABLE_DRAW_DEBUG
	UWorld* World = GetWorld();
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const FOpenStanceFighterSim& F = Sim.Fighters[Index];
		const FColor Colour = F.Side == EOpenStanceSide::Chung ? FColor(70, 120, 255) : FColor(235, 70, 70);
		const FOpenStanceFighterBody Body = F.GetBody();
		const float Radius = Sim.Movement.CapsuleRadiusCm;
		// The solid fighters are the display; the capsule and facing arrow are the hitbox view (os.ShowHitboxes).
		if (bShowHitboxes)
		{
			DrawDebugCapsule(World, ToWorld(F.Motion.Position, Body.HeightCm * 0.5f), Body.HeightCm * 0.5f, Radius, FQuat::Identity, Colour, false, 0.0f, 0, 1.5f);
		}
		const FVector Chest = ToWorld(F.Motion.Position, Body.HeightCm * 0.7f);
		if (bShowHitboxes)
		{
			DrawDebugDirectionalArrow(World, Chest, Chest + FVector(F.Motion.Facing.X, F.Motion.Facing.Y, 0.0) * 50.0f, 20.0f, Colour, false, 0.0f, 0, 1.5f);
		}

		if (!bShowHitboxes)
		{
			continue;
		}
		// Target zones on the fighter and the limb trace of its attack (os.ShowHitboxes).
		const EOpenStanceBodyZone Zones[] = { EOpenStanceBodyZone::Head, EOpenStanceBodyZone::Trunk, EOpenStanceBodyZone::BelowBelt };
		const FColor ZoneColours[] = { FColor::Yellow, FColor::Orange, FColor(150, 150, 150) };
		for (int32 Zone = 0; Zone < 3; ++Zone)
		{
			float Bottom, Top, ZoneRadius;
			FOpenStanceHitRegistry::GetZoneBounds(Body, Zones[Zone], Sim.Hits, Bottom, Top, ZoneRadius);
			DrawDebugCylinder(World, ToWorld(F.Motion.Position, Bottom), ToWorld(F.Motion.Position, Top), ZoneRadius, 16, ZoneColours[Zone], false, 0.0f, 0, 1.0f);
		}

		// The guard's arms and a leg check: what blocks a strike (os.ShowHitboxes).
		for (const FOpenStanceLimbCapsule& Limb : Body.Guard)
		{
			const FVector A = ToWorld(FVector2D(Limb.A.X, Limb.A.Y), static_cast<float>(Limb.A.Z));
			const FVector B = ToWorld(FVector2D(Limb.B.X, Limb.B.Y), static_cast<float>(Limb.B.Z));
			const FVector Axis = (B - A).GetSafeNormal();
			const float Half = static_cast<float>(FVector::Dist(A, B)) * 0.5f + Limb.Radius;
			DrawDebugCapsule(World, (A + B) * 0.5f, Half, Limb.Radius, FQuat::FindBetweenNormals(FVector::UpVector, Axis), FColor::Cyan, false, 0.0f, 0, 1.0f);
		}
		const FOpenStanceTraceDebug& Trace = F.Registry.GetLastTrace();
		if (Trace.bEvaluated)
		{
			DrawDebugLine(World, Origin + Trace.Start, Origin + Trace.End, Trace.ZoneHit != EOpenStanceBodyZone::None ? FColor::Green : FColor::White, false, 0.0f, 0, 3.0f);
		}
	}
#endif
}

void UOpenStanceCombatDebugSubsystem::DrawInputPanel(UCanvas* Canvas, APlayerController* Controller) const
{
	if (!Controller || Controller->GetWorld() != GetWorld())
	{
		return;
	}
	UFont* Font = GEngine->GetSmallFont();
	const float LineHeight = Font ? Font->GetMaxCharHeight() + 2.0f : 14.0f;

	TArray<FString> Held;
	for (const FPadButton& Button : GetPadButtons())
	{
		if (HeldButtons.Contains(FName(Button.Name)))
		{
			Held.Add(Button.Name);
		}
	}

	TArray<FString> Lines;
	Lines.Add(TEXT("CONTROLLER INPUT"));
	Lines.Add(FString::Printf(TEXT("LS  x %+.2f  y %+.2f"), Controller->GetInputAnalogKeyState(EKeys::Gamepad_LeftX), Controller->GetInputAnalogKeyState(EKeys::Gamepad_LeftY)));
	Lines.Add(FString::Printf(TEXT("RS  x %+.2f  y %+.2f"), Controller->GetInputAnalogKeyState(EKeys::Gamepad_RightX), Controller->GetInputAnalogKeyState(EKeys::Gamepad_RightY)));
	Lines.Add(FString::Printf(TEXT("LT  %.2f   RT  %.2f"), Controller->GetInputAnalogKeyState(EKeys::Gamepad_LeftTriggerAxis), Controller->GetInputAnalogKeyState(EKeys::Gamepad_RightTriggerAxis)));
	Lines.Add(FString::Printf(TEXT("Held: %s"), Held.Num() ? *FString::Join(Held, TEXT(" ")) : TEXT("-")));
	Lines.Add(TEXT(""));
	Lines.Append(InputLog);

	float Y = Canvas->SizeY * 0.03f;
	for (const FString& Line : Lines)
	{
		float Width = 0.0f, Height = 0.0f;
		Canvas->StrLen(Font, Line, Width, Height);
		FCanvasTextItem Item(FVector2D((Canvas->SizeX - Width) * 0.5f, Y), FText::FromString(Line), Font, FColor::White);
		Item.EnableShadow(FLinearColor::Black);
		Canvas->DrawItem(Item);
		Y += LineHeight;
	}
}

void UOpenStanceCombatDebugSubsystem::DrawGetUpPrompt(UCanvas* Canvas) const
{
	// A player knocked down under the count: tap A to get up before YEODEOL (GDD 8.10). A bar shows the time left on the
	// floor against the time left to the eighth count; each press shortens the first.
	// Both down (WT Article 18.1.6): the one count covers both, and each player has a prompt.
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const FOpenStanceFighterSim& Down = Sim.Fighters[Index];
		if (!Sim.IsCountedFighter(Index) || bAIFighter[Index] || Down.State.CombatState != EOpenStanceCombatState::KnockedDown)
		{
			continue;
		}
		UFont* Font = GEngine->GetLargeFont();
		const float Deadline = Sim.CountRules.CountTo * Sim.CountRules.SecondsPerCount;
		const float Counted = Sim.GetCount() * Sim.CountRules.SecondsPerCount;
		const float Left = Down.Machine.GetKnockdownLeft(Down.State) + Down.Machine.Tuning.GetUpSeconds;
		const FString Line = TEXT("TAP  A  TO GET UP");
		// Both players human: each prompt sits over its own half of the split screen.
		const bool bSplit = !bAIFighter[0] && !bAIFighter[1];
		const float CentreX = bSplit ? Canvas->SizeX * (Index == 0 ? 0.25f : 0.75f) : Canvas->SizeX * 0.5f;
		const float Y = Canvas->SizeY * 0.62f;
		float Width = 0.0f, Height = 0.0f;
		Canvas->StrLen(Font, Line, Width, Height);
		const float Scale = 1.6f;
		FCanvasTextItem Item(FVector2D(CentreX - Width * Scale * 0.5f, Y), FText::FromString(Line), Font, FColor::White);
		Item.Scale = FVector2D(Scale, Scale);
		Item.EnableShadow(FLinearColor::Black);
		Canvas->DrawItem(Item);
		// The bar: full width is the time to YEODEOL from the fall; white is the time left down, the marker the count now.
		const float BarWidth = FMath::Min(Canvas->SizeX * (bSplit ? 0.3f : 0.4f), 640.0f);
		const float BarX = CentreX - BarWidth * 0.5f;
		const float BarY = Y + Height * Scale + 10.0f;
		const float Span = FMath::Max(Deadline, 0.1f);
		const float Elapsed = Down.Machine.GetStateElapsed();
		const float UpAt = FMath::Clamp((Elapsed + Left) / Span, 0.0f, 1.0f);
		const float NowAt = FMath::Clamp(Elapsed / Span, 0.0f, 1.0f);
		const bool bMakesIt = Elapsed + Left < Span;
		FCanvasTileItem Back(FVector2D(BarX, BarY), FVector2D(BarWidth, 14.0f), FLinearColor(0.0f, 0.0f, 0.0f, 0.6f));
		Back.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Back);
		FCanvasTileItem Need(FVector2D(BarX + BarWidth * NowAt, BarY), FVector2D(BarWidth * FMath::Max(UpAt - NowAt, 0.0f), 14.0f),
			bMakesIt ? FLinearColor(0.4f, 0.9f, 0.4f, 0.9f) : FLinearColor(0.95f, 0.35f, 0.3f, 0.9f));
		Need.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Need);
		const FString Count = FString::Printf(TEXT("Count %d of %d"), FMath::RoundToInt(Counted / FMath::Max(Sim.CountRules.SecondsPerCount, 0.01f)), Sim.CountRules.CountTo);
		FCanvasTextItem CountItem(FVector2D(BarX, BarY + 18.0f), FText::FromString(Count), GEngine->GetSmallFont(), FColor::White);
		CountItem.EnableShadow(FLinearColor::Black);
		Canvas->DrawItem(CountItem);
	}
}

void UOpenStanceCombatDebugSubsystem::DrawOverlay(UCanvas* Canvas, APlayerController* Controller)
{
	if (bShowInput && Canvas && GEngine)
	{
		DrawInputPanel(Canvas, Controller);
	}
	if (bGreybox && Canvas && GEngine && (bRefereeMode || bSpectatorMode))
	{
		DrawViewerPrompts(Canvas);
	}
	if (bGreybox && Canvas)
	{
		DrawProofCaption(Canvas);
	}
	if (bGreybox && Canvas && GEngine && !bRefereeMode && !bSpectatorMode)
	{
		DrawGetUpPrompt(Canvas);
	}
	// Once the match is over the Results page is up; the bars would sit on top of it.
	const bool bMatchOver = Sim.Fighters[0].State.CombatState == EOpenStanceCombatState::MatchFinished;
	if (!bGreybox || !Canvas || (!bCombatDebug && !bTrainingDisplay) || !GEngine || bMatchOver)
	{
		return;
	}
	UFont* Font = GEngine->GetSmallFont();
	// Under the match HUD the bars start below its name plates and stamina, a little larger so they read on video.
	const float TextScale = bModelLinked ? 1.3f : 1.0f;
	const float LineHeight = (Font ? Font->GetMaxCharHeight() + 2.0f : 14.0f) * TextScale;

	// One bar per fighter at its own edge of the screen: Chung on the left, Hong on the right (GDD 7.6).
	for (int32 Index = 0; Index < 2; ++Index)
	{
		TArray<FString> Lines = FOpenStanceCombatOverlay::BuildLines(Sim, Index, !bCombatDebug);
		if (bCombatDebug && bAIFighter[Index])
		{
			Lines.Add(AIFighters[Index].Describe());
		}
		const FColor Colour = Index == 0 ? FColor(150, 190, 255) : FColor(255, 150, 150);
		float Y = Canvas->SizeY * (bModelLinked ? 0.38f : 0.15f);
		for (const FString& Line : Lines)
		{
			float Width = 0.0f, Height = 0.0f;
			Canvas->StrLen(Font, Line, Width, Height);
			Width *= TextScale;
			const float X = Index == 0 ? 20.0f : Canvas->SizeX - 20.0f - Width;
			FCanvasTextItem Item(FVector2D(X, Y), FText::FromString(Line), Font, Colour);
			Item.Scale = FVector2D(TextScale, TextScale);
			Item.EnableShadow(FLinearColor::Black);
			Canvas->DrawItem(Item);
			Y += LineHeight;
		}
	}
}

#if !UE_BUILD_SHIPPING
namespace
{
	UOpenStanceCombatDebugSubsystem* Find(UWorld* World)
	{
		return World ? World->GetSubsystem<UOpenStanceCombatDebugSubsystem>() : nullptr;
	}

	bool ParseFlag(const TArray<FString>& Args, bool& bOut)
	{
		if (Args.Num() < 1)
		{
			return false;
		}
		bOut = Args[0] != TEXT("0") && !Args[0].Equals(TEXT("false"), ESearchCase::IgnoreCase);
		return true;
	}

	FAutoConsoleCommandWithWorldAndArgs MatchModeCommand(TEXT("os.MatchMode"),
		TEXT("os.MatchMode Sparring|Referee|Spectator - restart the match in that mode (Referee and Spectator: fighters on controllers 2 and 3 unless the Versus screen chose others)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UOpenStanceCombatDebugSubsystem* Subsystem = Find(World); Subsystem && Args.Num() >= 1)
			{
				Subsystem->DevSetMatchMode(Args[0]);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs RefereeCallCommand(TEXT("os.RefereeCall"),
		TEXT("os.RefereeCall charyeot|kyeongrye|joonbi|shijak|kyesok|kalyeo|keuman|gamjeom|seung|wheel [0|1] - a Referee Mode call (fighter 0 Chung, 1 Hong)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UOpenStanceCombatDebugSubsystem* Subsystem = Find(World); Subsystem && Args.Num() >= 1)
			{
				Subsystem->DevRefereeCall(Args[0], Args.Num() >= 2 ? FCString::Atoi(*Args[1]) : 0);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs SpectatorCameraCommand(TEXT("os.SpectatorCamera"),
		TEXT("os.SpectatorCamera <0-4> - Spectator Mode view: Match, Side-On, Referee's View, Overhead, Free"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UOpenStanceCombatDebugSubsystem* Subsystem = Find(World); Subsystem && Args.Num() >= 1)
			{
				Subsystem->DevSetSpectatorCamera(FCString::Atoi(*Args[0]));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs GreyboxCommand(TEXT("os.Greybox"), TEXT("os.Greybox 0|1 - start or stop the Milestone 1 greybox match (player 1 is Chung)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			bool bOn = true;
			ParseFlag(Args, bOn);
			if (UOpenStanceCombatDebugSubsystem* Subsystem = Find(World))
			{
				Subsystem->SetGreyboxActive(bOn);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs InfiniteStaminaCommand(TEXT("os.InfiniteStamina"), TEXT("os.InfiniteStamina 0|1 - stamina never drains"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			bool bOn = false;
			if (UOpenStanceCombatDebugSubsystem* Subsystem = Find(World); Subsystem && ParseFlag(Args, bOn))
			{
				Subsystem->SetInfiniteStamina(bOn);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs SetScoreCommand(TEXT("os.SetScore"), TEXT("os.SetScore <Chung> <Hong> - sets the score"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UOpenStanceCombatDebugSubsystem* Subsystem = Find(World); Subsystem && Args.Num() >= 2)
			{
				Subsystem->SetScoreCheat(FCString::Atoi(*Args[0]), FCString::Atoi(*Args[1]));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs ThrowCommand(TEXT("os.Throw"),
		TEXT("os.Throw <MoveRow> [Left|Right] - the player's fighter throws that DT_MoveData row now (default the back leg), as if from the Skill Stick"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UOpenStanceCombatDebugSubsystem* Subsystem = Find(World); Subsystem && Args.Num() >= 1)
			{
				FOpenStanceMatchSim& Sim = Subsystem->GetSim();
				const int32 Index = Subsystem->GetPlayerIndex();
				EOpenStanceLegSide Leg = Sim.Fighters[Index].State.Stance == EOpenStanceStance::RightLead ? EOpenStanceLegSide::Left : EOpenStanceLegSide::Right;
				if (Args.Num() >= 2)
				{
					Leg = Args[1].Equals(TEXT("Left"), ESearchCase::IgnoreCase) ? EOpenStanceLegSide::Left : EOpenStanceLegSide::Right;
				}
				if (!Sim.ThrowMove(Index, FName(*Args[0]), Leg))
				{
					UE_LOG(LogTemp, Warning, TEXT("os.Throw: no move row %s"), *Args[0]);
				}
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs SetClockCommand(TEXT("os.SetClock"), TEXT("os.SetClock <seconds> - sets the round clock"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UOpenStanceCombatDebugSubsystem* Subsystem = Find(World); Subsystem && Args.Num() >= 1)
			{
				Subsystem->SetClockCheat(FCString::Atof(*Args[0]));
			}
		}));

	FAutoConsoleCommandWithWorld SkipBreakCommand(TEXT("os.SkipBreak"), TEXT("os.SkipBreak - ends the break between rounds now"),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UOpenStanceCombatDebugSubsystem* Subsystem = Find(World))
			{
				Subsystem->SkipBreak();
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs AIDifficultyCommand(TEXT("os.AIDifficulty"),
		TEXT("os.AIDifficulty novice|normal|advanced|master - the AI's level now and in later matches (no argument: the setup's)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UOpenStanceCombatDebugSubsystem* Subsystem = Find(World))
			{
				FString Message;
				Subsystem->SetAIDifficulty(Args.Num() ? Args[0] : FString(), Message);
				UE_LOG(LogOpenStanceCombat, Display, TEXT("%s"), *Message);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs AIStyleCommand(TEXT("os.AIStyle"),
		TEXT("os.AIStyle allrounder|counter|pressure|headkick|cutkick - the AI's fighting style (no argument: each fighter's own)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UOpenStanceCombatDebugSubsystem* Subsystem = Find(World))
			{
				FString Message;
				Subsystem->SetAIStyle(Args.Num() ? Args[0] : FString(), Message);
				UE_LOG(LogOpenStanceCombat, Display, TEXT("%s"), *Message);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs AIModeCommand(TEXT("os.AIMode"), TEXT("os.AIMode idle|block|mirror|normal - the opponent stands, holds the closed guard, copies player 1, or is the AI (the default)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UOpenStanceCombatDebugSubsystem* Subsystem = Find(World))
			{
				FString Message;
				Subsystem->SetAIMode(Args.Num() ? Args[0] : FString(), Message);
				UE_LOG(LogOpenStanceCombat, Display, TEXT("%s"), *Message);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CameraPresetCommand(TEXT("os.CameraPreset"),
		TEXT("os.CameraPreset <Name> - views the match from a camera preset (Match is the combat camera; the others are for replays). No name lists them"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UOpenStanceCombatDebugSubsystem* Subsystem = Find(World))
			{
				FString Message;
				Subsystem->SetCameraPreset(Args.Num() ? FName(*Args[0]) : FName(), Message);
				UE_LOG(LogOpenStanceCombat, Display, TEXT("%s"), *Message);
				if (GEngine)
				{
					GEngine->AddOnScreenDebugMessage(9010, 4.0f, FColor::Cyan, Message);
				}
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs ShowHitboxesCommand(TEXT("os.ShowHitboxes"), TEXT("os.ShowHitboxes 0|1 - draws limb traces and target zones"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			bool bOn = false;
			if (UOpenStanceCombatDebugSubsystem* Subsystem = Find(World); Subsystem && ParseFlag(Args, bOn))
			{
				Subsystem->SetShowHitboxes(bOn);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CombatDebugCommand(TEXT("os.CombatDebug"), TEXT("os.CombatDebug 0|1 - the combat debug overlay with input icons"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			bool bOn = false;
			if (UOpenStanceCombatDebugSubsystem* Subsystem = Find(World); Subsystem && ParseFlag(Args, bOn))
			{
				Subsystem->SetCombatDebug(bOn);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs ShowInputCommand(TEXT("os.ShowInput"), TEXT("os.ShowInput 0|1 - prints the live controller input (sticks, triggers, buttons) on screen; works without the greybox"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			bool bOn = true;
			ParseFlag(Args, bOn);
			if (UOpenStanceCombatDebugSubsystem* Subsystem = Find(World))
			{
				Subsystem->SetShowInput(bOn);
			}
			else
			{
				UE_LOG(LogOpenStanceCombat, Warning, TEXT("os.ShowInput needs a game world: run it while Play is active, from the in-game console."));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs TrainingDisplayCommand(TEXT("os.TrainingDisplay"), TEXT("os.TrainingDisplay 0|1 - the player-facing Training input display"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			bool bOn = false;
			if (UOpenStanceCombatDebugSubsystem* Subsystem = Find(World); Subsystem && ParseFlag(Args, bOn))
			{
				Subsystem->SetTrainingDisplay(bOn);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs RunProofCommand(TEXT("os.RunProof"), TEXT("os.RunProof - plays the scripted M1 greybox proof and writes Saved/Logs/OpenStanceGreyboxProof.txt"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UOpenStanceCombatDebugSubsystem* Subsystem = Find(World))
			{
				UE_LOG(LogOpenStanceCombat, Display, TEXT("Greybox proof %s"), Subsystem->RunProof() ? TEXT("PASSED") : TEXT("FAILED"));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs FightersCommand(TEXT("os.Fighters"),
		TEXT("os.Fighters [chung=<n>|created] [hong=<n>|created] - who fights from the next match start: roster fighters (OpenStanceMenuContent::GetRoster indices) or the saved Career fighter; no arguments goes back to the menu's picks"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UOpenStanceCombatDebugSubsystem* Subsystem = Find(World))
			{
				Subsystem->RosterOverride[0] = Subsystem->RosterOverride[1] = -1;
				for (const FString& Arg : Args)
				{
					FString Side, Value;
					if (Arg.Split(TEXT("="), &Side, &Value) && (Side == TEXT("chung") || Side == TEXT("hong")))
					{
						Subsystem->RosterOverride[Side == TEXT("chung") ? 0 : 1] = Value == TEXT("created") ? UOpenStanceCombatDebugSubsystem::CreatedFighter : FCString::Atoi(*Value);
					}
				}
				UE_LOG(LogOpenStanceCombat, Display, TEXT("os.Fighters: Chung %d, Hong %d (-1 menu, -2 created)"), Subsystem->RosterOverride[0], Subsystem->RosterOverride[1]);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs PlayShowcaseCommand(TEXT("os.PlayShowcase"),
		TEXT("os.PlayShowcase [match|guards|blocks|regress|falls] [split] [chung=<n>|created] [hong=<n>|created] [from=chung|hong] [quit] - plays the captured showcase in the live match; match is a two-fighter match through every technique; split plays it as 1P vs 2P on a split screen; chung/hong pick roster fighters (to try heights and builds) or the saved Career fighter; quit exits when it ends"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UOpenStanceCombatDebugSubsystem* Subsystem = Find(World))
			{
				Subsystem->RosterOverride[0] = Subsystem->RosterOverride[1] = -1;
				Subsystem->ViewFromOverride = Args.Contains(TEXT("from=hong")) ? 1 : Args.Contains(TEXT("from=chung")) ? 0 : -1;
				for (const FString& Arg : Args)
				{
					if (Arg.StartsWith(TEXT("chung=")) || Arg.StartsWith(TEXT("hong=")))
					{
						const FString Value = Arg.RightChop(Arg.Find(TEXT("=")) + 1);
						Subsystem->RosterOverride[Arg.StartsWith(TEXT("chung=")) ? 0 : 1] = Value == TEXT("created") ? UOpenStanceCombatDebugSubsystem::CreatedFighter : FCString::Atoi(*Value);
					}
				}
				const FOpenStanceShowcaseMatch::EScript Script = Args.Contains(TEXT("guards")) ? FOpenStanceShowcaseMatch::EScript::Guards
					: Args.Contains(TEXT("blocks")) ? FOpenStanceShowcaseMatch::EScript::Blocks
					: Args.Contains(TEXT("regress")) && Args.Contains(TEXT("mirror")) ? FOpenStanceShowcaseMatch::EScript::MirroredRegression
					: Args.Contains(TEXT("regress")) ? FOpenStanceShowcaseMatch::EScript::Regression : FOpenStanceShowcaseMatch::EScript::Match;
				Subsystem->ShowcaseScript = static_cast<uint8>(Script);
				Subsystem->bShowcaseSplit = Args.Contains(TEXT("split"));
				Subsystem->PlayShowcase(Args.Contains(TEXT("quit")), Args.Contains(TEXT("falls")),
					Args.Contains(TEXT("match")) || Script != FOpenStanceShowcaseMatch::EScript::Match);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs PlayProofCommand(TEXT("os.PlayProof"),
		TEXT("os.PlayProof - plays the scripted M1 greybox proof in the live match, on screen, with a caption per stage (for the proof video)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UOpenStanceCombatDebugSubsystem* Subsystem = Find(World))
			{
				Subsystem->PlayProof();
			}
		}));
}
#endif
