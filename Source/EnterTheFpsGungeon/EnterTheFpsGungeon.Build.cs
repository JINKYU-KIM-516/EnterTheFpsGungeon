using UnrealBuildTool;

public class EnterTheFpsGungeon : ModuleRules
{
	public EnterTheFpsGungeon(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
			"AIModule",
			"ProceduralMeshComponent",
			"Slate",
			"SlateCore"
		});
	}
}
