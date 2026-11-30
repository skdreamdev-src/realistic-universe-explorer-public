using UnrealBuildTool;
using System.Collections.Generic;

public class UniverseExplorerTarget : TargetRules
{
	public UniverseExplorerTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V7;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
		ExtraModuleNames.Add("UniverseExplorer");
	}
}
