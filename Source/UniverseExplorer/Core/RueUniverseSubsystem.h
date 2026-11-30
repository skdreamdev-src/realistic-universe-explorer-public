#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Catalog/RueCatalog.h"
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
	 * Ranks catalog objects for a query (case-insensitive): exact ID 100, exact name 90, name prefix 70,
	 * ID prefix 60, word prefix within the name 50, tag 30. Ties break by name. Pure function.
	 */
	UNIVERSEEXPLORER_API TArray<FRueSearchResult> Run(const FRueCatalog& Catalog, const FString& Query, int32 MaxResults = 10);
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
	const TArray<FRueCatalogDiagnostic>& GetDiagnostics() const { return Diagnostics; }
	int32 GetNumErrors() const;
	int32 GetNumWarnings() const;

	/**
	 * Resolves user input to an object: exact stable ID first, then exact case-insensitive name.
	 * Fails with a reason if nothing matches or a name is ambiguous.
	 */
	bool ResolveObject(const FString& IdOrName, FRueObjectId& OutId, FString* OutError = nullptr) const;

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
	/** Makes an object available, switching systems when its ID identifies one (procedural IDs carry their seed). */
	bool EnsureObjectLoaded(const FRueObjectId& ObjectId, FString* OutError = nullptr);

	/** Seed of the active procedural system; unset while the startup catalogs are loaded. */
	const TOptional<uint64>& GetActiveProceduralSeed() const { return ActiveSeed; }
	/** The generation profile (loaded on first use); nullptr if it failed to load. */
	const FRueGenerationProfile* GetGenerationProfile();

private:
	void LoadStartupCatalogs();

	FRueCatalog Catalog;
	TArray<FRueCatalogDiagnostic> Diagnostics;
	TArray<FRueObjectId> StartupDatasetIds;
	TOptional<FRueGenerationProfile> Profile;
	bool bProfileLoadAttempted = false;
	TOptional<uint64> ActiveSeed;
};
