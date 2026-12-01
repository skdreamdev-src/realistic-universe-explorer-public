#pragma once

#include "CoreMinimal.h"
#include "Astronomy/RueCelestialTypes.h"
#include "Core/RueObjectId.h"

/**
 * A global surface map of one body (M12, ADR-031): public-domain NASA/USGS imagery, normalised offline
 * by Tools/Data/build_imagery.py to an equirectangular image (north up). Presentation data: it decides
 * how a body is drawn, never its physical properties.
 */
struct FRueSurfaceMap
{
	FRueObjectId BodyId;
	/** Texture asset path, e.g. "/Game/Generated/Textures/T_Map_Earth" (imported by Tools/Unreal/import_textures.py). */
	FString TexturePath;
	/** The derived image in the repository the texture was imported from. */
	FString ImagePath;
	/** East longitude of the image's left edge (deg) and the direction longitude increases to the right. */
	double LongitudeAtLeftEdgeDeg = -180.0;
	bool bEastToRight = true;
	/** The image already shows clouds (recorded for the data; mapped bodies never get the illustrative cloud shell). */
	bool bIncludesClouds = false;
	/** What the colours are, e.g. "true colour", "grey (luminance ...)". */
	FString Colour;
	ERueClassification Classification = ERueClassification::Observed;
	FString SourceName;
	FString SourceUrl;
	FString License;
	FString RetrievalDate;
	FString TransformationNotes;

	/** "/Game/Path/T_Name.T_Name": the object path LoadObject needs. */
	FString TextureObjectPath() const;
};

namespace Rue::SurfaceMaps
{
	inline constexpr const TCHAR* SchemaName = TEXT("rue.surface-maps");
	inline constexpr int32 SupportedSchemaVersion = 1;
	inline constexpr const TCHAR* TextureFolder = TEXT("/Game/Generated/Textures/");

	/** Strict parser: any invalid entry rejects the file (errors name the field). */
	UNIVERSEEXPLORER_API bool ParseJson(const FString& Text, TArray<FRueSurfaceMap>& OutMaps, TArray<FString>& OutErrors);
	UNIVERSEEXPLORER_API bool LoadFile(const FString& Path, TArray<FRueSurfaceMap>& OutMaps, TArray<FString>& OutErrors);

	/**
	 * Texture coordinates (0..1, V down from the north edge) of a body-fixed direction (right-handed, +X at
	 * longitude 0, +Z north). The same formula as M_RueBody's surface-map node (Tools/Unreal/create_materials.py).
	 */
	UNIVERSEEXPLORER_API FVector2d MapUv(const FRueSurfaceMap& Map, const FVector3d& BodyFixedDirection);
}
