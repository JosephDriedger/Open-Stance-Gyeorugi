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
