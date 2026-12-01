#pragma once

#include "CoreMinimal.h"

class UStaticMesh;

/**
 * Paths of generated content (Blender pipeline meshes, editor-Python materials).
 * Meshes are imported by Tools/Unreal/import_assets.py; Interchange places each glTF mesh at
 * /Game/Generated/Meshes/<Asset>/<Asset>/StaticMeshes/<Asset>.
 */
namespace Rue::Assets
{
	inline FString GeneratedMeshPath(const TCHAR* AssetName)
	{
		return FString::Printf(TEXT("/Game/Generated/Meshes/%s/%s/StaticMeshes/%s.%s"), AssetName, AssetName, AssetName, AssetName);
	}

	inline const TCHAR* PlanetSphereLod0 = TEXT("SM_Planet_Sphere_LOD0");
	inline const TCHAR* PlanetSphereLod1 = TEXT("SM_Planet_Sphere_LOD1");
	inline const TCHAR* PlanetRing = TEXT("SM_Planet_Ring_LOD0");
	inline const TCHAR* SpacecraftExplorer = TEXT("SM_Spacecraft_Explorer_LOD0");
	/** M8: the fictional orbital station (catalog objects of type spacecraft). */
	inline const TCHAR* SpaceStation = TEXT("SM_Space_Station_LOD0");
	inline const TCHAR* AsteroidLod0 = TEXT("SM_Asteroid_A_LOD0");
	inline const TCHAR* AsteroidLod1 = TEXT("SM_Asteroid_A_LOD1");
	/** M14: the EVA-suited astronaut and the pressurised rover shown beside the landed ship (pivots on the ground). */
	inline const TCHAR* Astronaut = TEXT("SM_Astronaut_LOD0");
	inline const TCHAR* Rover = TEXT("SM_Rover_LOD0");

	/** Loads a generated mesh; when missing, logs a warning and loads FallbackPath (an engine primitive) instead. */
	UStaticMesh* LoadGeneratedMesh(const TCHAR* AssetName, const TCHAR* FallbackPath);
}
