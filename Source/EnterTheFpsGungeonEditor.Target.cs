using UnrealBuildTool;

public class EnterTheFpsGungeonEditorTarget : TargetRules
{
	public EnterTheFpsGungeonEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("EnterTheFpsGungeon");
	}
}
