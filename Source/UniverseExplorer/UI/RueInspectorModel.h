#pragma once

#include "CoreMinimal.h"
#include "Simulation/RueEphemeris.h"

struct FRueInspectorRow
{
	FString Label;
	FString Value;
	/** Classification tag shown next to the value (e.g. "derived"), empty when not applicable. */
	FString Classification;
};

struct FRueInspectorSection
{
	FString Title;
	TArray<FRueInspectorRow> Rows;
};

/** Everything the object inspector shows, built from catalog truth and the current simulation state. */
struct FRueInspectorModel
{
	FString Title;
	FString Subtitle;
	TArray<FRueInspectorSection> Sections;
	/** Scientific caveats that must be visible (validity range, approximations, illustrative visuals). */
	TArray<FString> Notices;
};

struct FRueGalaxyStar;
struct FRueGalaxyProfile;

struct FRueSurfaceMap;
struct FRueReliefMap;

namespace Rue::Inspector
{
	/** Pure function: no world access, testable. Dataset may be null. */
	UNIVERSEEXPLORER_API FRueInspectorModel Build(const FRueEphemeris& Ephemeris, const TArray<FRueBodyState>& States, int32 Index,
		const FRueCatalogDataset* Dataset, double TimeSecondsSinceJ2000, const ::FRueSurfaceMap* SurfaceMap = nullptr,
		const ::FRueReliefMap* ReliefMap = nullptr);

	/**
	 * A deep-sky object of the galaxy catalog (M7): sourced position, distance, size and brightness,
	 * with the camera distance and the galactocentric position for context.
	 */
	UNIVERSEEXPLORER_API FRueInspectorModel BuildDeepSky(const FRueCelestialBodyRecord& Record, const FRueCatalogDataset* Dataset,
		double CameraDistanceM, const FVector3d& GalactocentricPc);

	/** A star of the procedural Milky Way (M7). bActive: its system is the loaded one. */
	UNIVERSEEXPLORER_API FRueInspectorModel BuildGalaxyStar(const FRueGalaxyStar& Star, const FRueGalaxyProfile& Galaxy, double CameraDistanceM,
		double DistanceFromSunPc, bool bActive);
}
