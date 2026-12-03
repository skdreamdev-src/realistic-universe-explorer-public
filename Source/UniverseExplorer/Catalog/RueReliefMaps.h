#pragma once

#include "CoreMinimal.h"
#include "Astronomy/RueCelestialTypes.h"
#include "Core/RueObjectId.h"

/**
 * Terrain relief of one body (M13, ADR-032): products of public-domain altimetry or stereo elevation
 * models, built offline by Tools/Data/build_relief.py. Two parts:
 *  - a slope map texture for shading (M_RueBody's ReliefMap; equirectangular, signed-square encoded);
 *  - an elevation grid (int16 metres above the model's datum) for the flight model's surface and the
 *    near-surface patch.
 * Elevations are relative to the model's datum (a reference sphere, or the Mars areoid) and are drawn on
 * the body's mean-radius sphere: surface radius = mean radius + elevation.
 */
struct FRueReliefMap
{
	FRueObjectId BodyId;
	/** Slope map texture, e.g. "/Game/Generated/Textures/T_Relief_Moon" (Tools/Unreal/import_textures.py). */
	FString NormalTexturePath;
	/** The derived slope image in the repository the texture was imported from. */
	FString NormalImagePath;
	/** Slope encoding range: slope = sign(c) c^2 MaxSlope with c = 2 v - 1 (the material's ReliefMaxSlope). */
	double MaxSlope = 0.0;
	/** Elevation grid file relative to the project folder; it must lie under Content/Data/ (staged with the game). */
	FString HeightGridPath;
	int32 GridWidth = 0;
	int32 GridHeight = 0;
	double LongitudeAtLeftEdgeDeg = -180.0;
	bool bEastToRight = true;
	/** Short name of the elevation model for the UI, e.g. "LRO LOLA altimetry". */
	FString Model;
	/** The model's datum, e.g. "sphere of radius 1737.4 km (LOLA reference surface)". */
	FString Datum;
	double DatumRadiusM = 0.0;
	/** Statistics of the grid recorded by the build; the loaded grid must reproduce them. */
	int32 MinHeightM = 0;
	int32 MaxHeightM = 0;
	double MeanHeightM = 0.0;
	ERueClassification Classification = ERueClassification::Observed;
	FString SourceName;
	FString SourceUrl;
	FString License;
	FString RetrievalDate;
	FString TransformationNotes;

	/** Elevations (m above the datum), row 0 at the north edge; empty until the grid is loaded. */
	TArray<int16> HeightsM;

	bool HasHeights() const { return GridWidth > 0 && GridHeight > 0 && HeightsM.Num() == GridWidth * GridHeight; }
	/** "/Game/Path/T_Name.T_Name": the object path LoadObject needs. */
	FString NormalTextureObjectPath() const;
};

namespace Rue::Relief
{
	inline constexpr const TCHAR* SchemaName = TEXT("rue.relief-maps");
	inline constexpr int32 SupportedSchemaVersion = 1;
	inline constexpr const TCHAR* TextureFolder = TEXT("/Game/Generated/Textures/");

	/** Strict parser (no grids are read): any invalid entry rejects the file (errors name the field). */
	UNIVERSEEXPLORER_API bool ParseJson(const FString& Text, TArray<FRueReliefMap>& OutMaps, TArray<FString>& OutErrors);

	/**
	 * Reads one map's elevation grid from ProjectDir / HeightGridPath. The file must have exactly
	 * GridWidth x GridHeight little-endian int16 values whose minimum, maximum and mean match the map's
	 * recorded statistics (a truncated, swapped or stale grid is rejected).
	 */
	UNIVERSEEXPLORER_API bool LoadHeightGrid(FRueReliefMap& Map, const FString& ProjectDir, FString& OutError);

	/** Parses the file and loads every grid; any failure rejects the whole file. */
	UNIVERSEEXPLORER_API bool LoadFile(const FString& Path, const FString& ProjectDir, TArray<FRueReliefMap>& OutMaps, TArray<FString>& OutErrors);

	/**
	 * Elevation (m above the datum) at a body-fixed direction (right-handed, +X at longitude 0, +Z north),
	 * bilinear between grid cell centres and wrapping in longitude. Beyond the centres of the first and last rows
	 * (the last half cell before a pole) it blends linearly to that row's mean, so each pole has a single height.
	 * 0 without a grid.
	 */
	UNIVERSEEXPLORER_API double SampleHeightM(const FRueReliefMap& Map, const FVector3d& BodyFixedDirection);

	/** The same at a planetocentric latitude and east longitude (deg). */
	UNIVERSEEXPLORER_API double SampleHeightAtM(const FRueReliefMap& Map, double LatitudeDeg, double EastLongitudeDeg);

	/** Body-fixed unit direction of a planetocentric latitude and east longitude (deg). */
	UNIVERSEEXPLORER_API FVector3d DirectionFromLatLon(double LatitudeDeg, double EastLongitudeDeg);
}
