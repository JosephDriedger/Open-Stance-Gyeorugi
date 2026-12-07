using UnrealBuildTool;

public class OpenStance : ModuleRules
{
	public OpenStance(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"AnimationCore",
			"PhysicsCore",   // the protector shell's grip on the arms (OpenStanceArmPush)   // two-bone IK: head kicks reach the match's height (OpenStanceFighterAnimInstance)
			"InputCore",
			"Slate",
			"SlateCore",
			"UMG",
			"DeveloperSettings",
			"ApplicationCore",
			"HairStrandsCore",   // the referees' hair and eyebrows (groom components)
		});
	}
}
