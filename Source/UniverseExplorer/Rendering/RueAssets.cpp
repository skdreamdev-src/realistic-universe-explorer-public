#include "Rendering/RueAssets.h"

#include "Engine/StaticMesh.h"
#include "UniverseExplorer.h"

UStaticMesh* Rue::Assets::LoadGeneratedMesh(const TCHAR* AssetName, const TCHAR* FallbackPath)
{
	if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *GeneratedMeshPath(AssetName)))
	{
		return Mesh;
	}
	UE_LOG(LogRue, Warning, TEXT("Generated mesh %s missing (run Tools/Unreal/import_assets.py); using %s"), AssetName, FallbackPath);
	return FallbackPath ? LoadObject<UStaticMesh>(nullptr, FallbackPath) : nullptr;
}
