#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Core/RueSimulationClock.h"
#include "RueSettings.generated.h"

/** Project settings for Realistic Universe Explorer (Config/DefaultGame.ini). */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "Universe Explorer"))
class UNIVERSEEXPLORER_API URueSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/** Catalog files loaded at startup, relative to the project Content directory, in load order. */
	UPROPERTY(config, EditAnywhere, Category = "Catalog")
	TArray<FString> StartupCatalogFiles;

	/** Catalogs of objects outside the star system (galaxies, nebulae, clusters with astrometry), relative to Content. M7. */
	UPROPERTY(config, EditAnywhere, Category = "Catalog")
	TArray<FString> GalaxyCatalogFiles;

	/** The real naked-eye sky (M8): a compact star catalog (schema rue.star-catalog), relative to Content. Empty = none. */
	UPROPERTY(config, EditAnywhere, Category = "Catalog")
	FString StarCatalogFile;

	/** Tabulated ephemerides (JPL Horizons) that replace a body's Kepler orbit inside their time span (M8), relative to Content. */
	UPROPERTY(config, EditAnywhere, Category = "Catalog")
	TArray<FString> EphemerisTableFiles;

	/** Global surface maps of solar-system bodies (M12), relative to Content. Bodies without one keep the procedural look. */
	UPROPERTY(config, EditAnywhere, Category = "Presentation")
	FString SurfaceMapFile = TEXT("Data/Imagery/surface_maps.json");

	/** Terrain relief of solar-system bodies (M13: slope maps and elevation grids), relative to Content. Bodies without one are smooth spheres. */
	UPROPERTY(config, EditAnywhere, Category = "Presentation")
	FString ReliefMapFile = TEXT("Data/Imagery/relief_maps.json");

	/** IERS leap-second table used to show UTC (M8), relative to Content. TDB is shown when it is missing. */
	UPROPERTY(config, EditAnywhere, Category = "Time")
	FString LeapSecondFile = TEXT("Data/Time/leap_seconds.json");

	/** Simulation time at scenario start and on reset, seconds since J2000.0 (TDB). */
	UPROPERTY(config, EditAnywhere, Category = "Time")
	double ScenarioStartSecondsSinceJ2000 = 0.0;

	/** Lowest supported time rate, simulated seconds per wall-clock second (negative = reverse). */
	UPROPERTY(config, EditAnywhere, Category = "Time")
	double MinTimeRate = -3155760000.0;

	/** Highest supported time rate, simulated seconds per wall-clock second. */
	UPROPERTY(config, EditAnywhere, Category = "Time")
	double MaxTimeRate = 3155760000.0;

	/** Draw the developer overlay (simulation time, selection, catalog status). */
	UPROPERTY(config, EditAnywhere, Category = "Developer")
	bool bShowDebugOverlay = true;

	FRueClockConfig MakeClockConfig() const;
};
