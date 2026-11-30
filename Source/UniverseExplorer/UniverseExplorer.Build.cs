using UnrealBuildTool;

public class UniverseExplorer : ModuleRules
{
	public UniverseExplorer(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// Each .cpp compiles on its own: file-local helpers in anonymous namespaces never collide when
		// unity batching changes, and missing includes are caught (include-what-you-use).
		bUseUnity = false;

		// Module-root-relative includes, e.g. #include "Core/RueObjectId.h".
		PublicIncludePaths.Add(ModuleDirectory);

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "DeveloperSettings", "InputCore", "EnhancedInput", "Slate", "SlateCore", "ProceduralMeshComponent" });

		// Catalog JSON parsing.
		PrivateDependencyModuleNames.AddRange(new string[] { "Json" });
	}
}
