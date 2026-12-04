using UnrealBuildTool;

public class MelchiorEditorTarget : TargetRules
{
	public MelchiorEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V5;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_6;
		ExtraModuleNames.Add("Melchior");
	}
}
