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
		// M9: compile the project's automation tests into non-Shipping game builds, so a packaged
		// Development build can run the runtime scenarios (Tools/package.ps1 -Smoke). Shipping stays test-free.
		bForceCompileDevelopmentAutomationTests = Target.Configuration != UnrealTargetConfiguration.Shipping;
	}
}
