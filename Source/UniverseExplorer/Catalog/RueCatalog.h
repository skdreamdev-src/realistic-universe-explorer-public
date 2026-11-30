#pragma once

#include "CoreMinimal.h"
#include "Containers/IndirectArray.h"
#include "Astronomy/RueCelestialBody.h"
#include "Catalog/RueCatalogParser.h"

/**
 * In-memory catalog of validated datasets with stable-ID lookup.
 *
 * Datasets are heap-allocated, so returned pointers stay valid until Reset() or destruction,
 * including across later AddDataset() calls.
 */
class FRueCatalog
{
public:
	/**
	 * Adds a validated dataset atomically. If its dataset ID or any object ID is already loaded,
	 * nothing is added and errors are appended to OutDiagnostics.
	 */
	bool AddDataset(FRueCatalogDataset&& Dataset, TArray<FRueCatalogDiagnostic>& OutDiagnostics);

	void Reset();

	const FRueCelestialBodyRecord* FindById(const FRueObjectId& Id) const;

	/** Exact display-name match, ignoring case. Names are not unique, so all matches are returned in load order. */
	TArray<const FRueCelestialBodyRecord*> FindByName(const FString& Name) const;

	/** Direct children of ParentId, in load order. */
	TArray<const FRueCelestialBodyRecord*> GetChildren(const FRueObjectId& ParentId) const;

	const FRueCatalogDataset* FindDataset(const FRueObjectId& DatasetId) const;
	const FRueCatalogDataset* FindDatasetContaining(const FRueObjectId& ObjectId) const;

	int32 NumObjects() const { return ObjectIndex.Num(); }
	int32 NumDatasets() const { return Datasets.Num(); }

	/** All objects in load order. */
	TArray<const FRueCelestialBodyRecord*> GetAllObjects() const;

	/** Increments on every successful add or reset; lets caches detect catalog changes. */
	uint32 GetRevision() const { return Revision; }

private:
	struct FObjectLocation
	{
		int32 DatasetIndex = INDEX_NONE;
		int32 ObjectIndex = INDEX_NONE;
	};

	TIndirectArray<FRueCatalogDataset> Datasets;
	TMap<FRueObjectId, FObjectLocation> ObjectIndex;
	uint32 Revision = 0;
};
