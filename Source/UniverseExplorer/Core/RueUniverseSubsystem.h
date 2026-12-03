#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Astronomy/RueGalacticFrame.h"
#include "Catalog/RueCatalog.h"
#include "Catalog/RueStarCatalog.h"
#include "Catalog/RueReliefMaps.h"
#include "Catalog/RueSurfaceMaps.h"
#include "Core/RueTimeScales.h"
#include "Simulation/RueEphemerisTable.h"
#include "Procedural/RueGalaxyModel.h"
#include "Procedural/RueGenerationProfile.h"
#include "RueUniverseSubsystem.generated.h"

/** One search hit; Parent disambiguates duplicate names (UX_SPECIFICATION.md "Search"). */
struct FRueSearchResult
{
	FRueObjectId Id;
	FString Name;
	FString ParentName;
	ERueObjectType ObjectType = ERueObjectType::Star;
	ERueClassification Classification = ERueClassification::Approximate;
	int32 Score = 0;
};

namespace Rue::Search
{
	/**
	 * Ranks catalog objects for a query (case-insensitive): exact ID 100; the ID ignoring spaces and punctuation 95
	 * ("HIP 677" finds hip.677, "M 31" m31, "NGC 6822" ngc6822); exact name 90; name prefix 70; ID prefix, also ignoring
	 * spaces and punctuation, 60; a word of the name 50, where a word starts after any character that is not a letter or
	 * digit ("NGC 6822" finds "Barnard's Galaxy (NGC 6822)"); tag 30. Ties break by name. Pure function.
	 * Catalog records carry no alias list: other names of an object ("Luna") are not found.
	 */
	UNIVERSEEXPLORER_API TArray<FRueSearchResult> Run(const FRueCatalog& Catalog, const FString& Query, int32 MaxResults = 10);
	/** Same ranking over several catalogs (M7: the star system and the galaxy catalog). */
	UNIVERSEEXPLORER_API TArray<FRueSearchResult> Run(TConstArrayView<const FRueCatalog*> Catalogs, const FString& Query, int32 MaxResults = 10);
	/** The stable ID a query spells, ignoring surrounding spaces and case (IDs are lower case); false when it spells none. */
	UNIVERSEEXPLORER_API bool ParseQueryId(const FString& Query, FRueObjectId& OutId);
	/**
	 * Adds objects that are in no catalog (procedural galaxy stars) to Results of Run: each of Extras (Id, Name, type and
	 * classification set) is scored by the rules of Run, matches not listed yet are added, and Results are ranked and
	 * capped as Run does.
	 */
	UNIVERSEEXPLORER_API void AddExtraObjects(TArray<FRueSearchResult>& Results, TConstArrayView<FRueSearchResult> Extras, const FString& Query, int32 MaxResults = 10);
}

namespace Rue::Galaxy
{
	/** Stable ID of the home galaxy record in the galaxy catalog (its centre defines the galactocentric frame). */
	inline constexpr const TCHAR* HomeGalaxyId = TEXT("milky-way");
}

/**
 * Owns the loaded universe catalog for the game session and resolves stable IDs.
 * Catalog truth lives here, never on Actors or meshes (SYSTEM_ARCHITECTURE.md).
 */
UCLASS()
class UNIVERSEEXPLORER_API URueUniverseSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Parses, validates and adds one catalog file. Diagnostics are logged and kept. Returns true if the dataset was added. */
	bool LoadCatalogFile(const FString& FilePath);

	const FRueCatalog& GetCatalog() const { return Catalog; }
	/** IERS leap seconds for UTC display (M8); invalid when the table failed to load. */
	const FRueLeapSecondTable& GetLeapSeconds() const { return LeapSeconds; }
	/** M12: the global surface map of a body, or null (presentation data: Data/Imagery/surface_maps.json). */
	const FRueSurfaceMap* FindSurfaceMap(const FRueObjectId& BodyId) const;
	const TArray<FRueSurfaceMap>& GetSurfaceMaps() const { return SurfaceMaps; }
	/** M13: the terrain relief of a body (slope map and loaded elevation grid), or null (Data/Imagery/relief_maps.json). */
	const FRueReliefMap* FindReliefMap(const FRueObjectId& BodyId) const;
	const TArray<FRueReliefMap>& GetReliefMaps() const { return ReliefMaps; }
	/** Tabulated ephemerides loaded at startup (M8); fixed for the game instance. */
	const TArray<FRueEphemerisTable>& GetEphemerisTables() const { return EphemerisTables; }
	/** The real naked-eye sky (Hipparcos, M8); invalid when not configured or rejected. */
	const FRueStarCatalog& GetStarCatalog() const { return StarCatalog; }
	const TArray<FRueCatalogDiagnostic>& GetDiagnostics() const { return Diagnostics; }
	int32 GetNumErrors() const;
	int32 GetNumWarnings() const;

	/**
	 * Resolves user input to an object: exact stable ID first, then exact case-insensitive name.
	 * Fails with a reason if nothing matches or a name is ambiguous.
	 */
	bool ResolveObject(const FString& IdOrName, FRueObjectId& OutId, FString* OutError = nullptr) const;

	/**
	 * The search box (UX_SPECIFICATION.md "Search"): Rue::Search::Run over the loaded system and the galaxy catalog, plus
	 * objects in no catalog:
	 * - the procedural galaxy star whose stable ID is the query (its cell is generated once, then cached);
	 * - the galaxy stars of ShownStars, the stars on screen with the names they are shown with (Id and Name set; entries
	 *   that are not galaxy stars are ignored). "PS-" names are not unique and stars are generated per cell, so names are
	 *   searched only there, and nothing is generated for them here;
	 * - the Sun while another system is loaded.
	 * A blank query finds nothing and looks nothing up.
	 */
	TArray<FRueSearchResult> SearchObjects(const FString& Query, TConstArrayView<FRueSearchResult> ShownStars, int32 MaxResults = 10) const;

	/** Absolute path for a path relative to the project Content directory. */
	static FString ResolveContentPath(const FString& ContentRelativePath);

	// --- Active star system (M6) ---

	/**
	 * Replaces the loaded system with the procedurally generated one for Seed (default profile).
	 * The generated catalog goes through the normal validating parser; on any problem the current
	 * catalog is left untouched.
	 */
	bool ActivateProceduralSystem(uint64 Seed, FString* OutError = nullptr);
	/** Restores the startup catalogs (the solar system). */
	bool ActivateStartupSystem();
	/** Loads a dataset by ID if needed: startup datasets reload the startup catalogs; procedural IDs are regenerated from their seed. */
	bool EnsureDatasetLoaded(const FRueObjectId& DatasetId, FString* OutError = nullptr);
	/**
	 * Makes an object available, switching systems when its ID identifies one (procedural IDs carry their seed; any other ID
	 * comes from the startup catalogs). A non-procedural ID the startup catalogs do not hold fails without switching.
	 */
	bool EnsureObjectLoaded(const FRueObjectId& ObjectId, FString* OutError = nullptr);

	/** Seed of the active procedural system; unset while the startup catalogs are loaded. */
	const TOptional<uint64>& GetActiveProceduralSeed() const { return ActiveSeed; }
	/** The generation profile (loaded on first use); nullptr if it failed to load. */
	const FRueGenerationProfile* GetGenerationProfile();

	// --- Galaxy scale (M7, ADR-025) ---

	/** Real galaxies, nebulae and clusters (never replaced when the star system changes). */
	const FRueCatalog& GetGalaxyCatalog() const { return GalaxyCatalog; }
	/** Galactocentric frame (invalid when the galaxy catalog or profile failed to load). */
	const FRueGalacticFrame& GetGalacticFrame() const { return GalacticFrame; }
	/** The procedural Milky Way, or nullptr when unavailable. */
	const FRueGalaxyModel* GetGalaxyModel() const { return GalaxyModel.IsValid() ? &GalaxyModel : nullptr; }

	/** Galactocentric position (pc) of the active system's origin: the Sun, or the visited galaxy star. */
	FVector3d GetActiveSystemOriginPc() const { return ActiveSystemOriginPc; }
	/** The galaxy star whose system is loaded, if the active system is one. */
	const TOptional<FRueGalaxyStar>& GetActiveGalaxyStar() const { return ActiveGalaxyStar; }
	/** Display name of the active system ("Solar System", "PS-..."). */
	const FString& GetActiveSystemName() const { return ActiveSystemName; }
	/** True when the active system is a standalone M6 system (not placed in the galaxy; shown at the Sun's position). */
	bool IsActiveSystemStandalone() const { return ActiveSeed.IsSet() && !ActiveGalaxyStar.IsSet(); }

	/** Active-system frame (m, ecliptic axes) <-> galactocentric (pc). */
	FVector3d SystemToGalactocentricPc(const FVector3d& PositionSystemM) const;
	FVector3d GalactocentricPcToSystemM(const FVector3d& PositionPc) const;

	/**
	 * Deep-sky objects and galaxy stars: position in the active system's frame (m) and the visual
	 * radius (m). False for unknown IDs and for bodies of the loaded system (use the simulation).
	 */
	bool LocateGalaxyObject(const FRueObjectId& Id, FVector3d& OutPositionSystemM, double& OutRadiusM) const;
	/** The world clock's simulation time (s from J2000 TDB; 0 without a world): proper motions run to it (M10). */
	double GetSimulationSecondsSinceJ2000() const;
	/** Record from the system catalog or the galaxy catalog. */
	const FRueCelestialBodyRecord* FindRecordAnywhere(const FRueObjectId& Id) const;
	/** Selectable without switching systems: a loaded system body, a deep-sky object or a galaxy star. */
	bool IsKnownObject(const FRueObjectId& Id) const;
	/** Regenerates (or returns the cached) galaxy star for an ID. */
	bool FindGalaxyStar(const FRueObjectId& Id, FRueGalaxyStar& OutStar) const;
	/** True when Id is a galaxy star or an object of a galaxy-star system (by its prefix). */
	bool IsGalaxyStarOrSystemId(const FRueObjectId& Id) const;

	/** Generates the system around a galaxy star and makes it the active system, placed at the star (M7). */
	bool ActivateGalaxyStarSystem(const FRueObjectId& StarId, FString* OutError = nullptr);

	/** The startup system's star ("sol"); locatable from anywhere, and selectable while another system is loaded. */
	const FRueObjectId& GetHomeStarId() const { return HomeStarId; }
	const FString& GetHomeStarName() const { return HomeStarName; }

private:
	void LoadStartupCatalogs();
	void InitializeGalaxy();
	void SetActiveSystemAtSun(const FString& Name);

	FRueCatalog Catalog;
	TArray<FRueCatalogDiagnostic> Diagnostics;
	TArray<FRueObjectId> StartupDatasetIds;
	/** IDs of the startup catalogs' objects: EnsureObjectLoaded switches back to the solar system only for one of these. */
	TSet<FRueObjectId> StartupObjectIds;
	TOptional<FRueGenerationProfile> Profile;
	bool bProfileLoadAttempted = false;
	TOptional<uint64> ActiveSeed;

	FRueLeapSecondTable LeapSeconds;
	TArray<FRueSurfaceMap> SurfaceMaps;
	TArray<FRueReliefMap> ReliefMaps;
	TArray<FRueEphemerisTable> EphemerisTables;
	FRueStarCatalog StarCatalog;

	FRueCatalog GalaxyCatalog;
	FRueGalacticFrame GalacticFrame;
	FRueGalaxyModel GalaxyModel;
	FVector3d ActiveSystemOriginPc = FVector3d::ZeroVector;
	TOptional<FRueGalaxyStar> ActiveGalaxyStar;
	FString ActiveSystemName = TEXT("Solar System");
	FRueObjectId HomeStarId;
	FString HomeStarName;
	ERueClassification HomeStarClassification = ERueClassification::Observed;
	double HomeStarRadiusM = 6.957e8;
	/** Recently resolved galaxy stars (regenerating a cell costs up to a few thousand stars). */
	mutable TMap<FRueObjectId, FRueGalaxyStar> GalaxyStarCache;
};
