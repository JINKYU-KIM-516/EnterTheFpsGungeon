using UnrealBuildTool;

public class EnterTheFpsGungeonTarget : TargetRules
{
	public EnterTheFpsGungeonTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("EnterTheFpsGungeon");
	}
}
