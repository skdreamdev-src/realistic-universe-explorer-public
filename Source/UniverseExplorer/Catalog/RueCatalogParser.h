#pragma once

#include "CoreMinimal.h"
#include "Astronomy/RueCelestialBody.h"

enum class ERueDiagnosticSeverity : uint8
{
	/** Data is usable but something should be reviewed (e.g. an unrecognized field). */
	Warning,
	/** Data is rejected. A dataset with any error is never returned. */
	Error
};

struct FRueCatalogDiagnostic
{
	ERueDiagnosticSeverity Severity = ERueDiagnosticSeverity::Error;
	/** File path or caller-supplied label. */
	FString SourceLabel;
	/** Location inside the document, e.g. "$.objects[3].massKg". */
	FString JsonPath;
	FString Message;

	UNIVERSEEXPLORER_API FString ToString() const;
};

struct FRueCatalogParseResult
{
	/** Set only when there are no errors. */
	TOptional<FRueCatalogDataset> Dataset;
	TArray<FRueCatalogDiagnostic> Diagnostics;

	UNIVERSEEXPLORER_API int32 NumErrors() const;
	UNIVERSEEXPLORER_API int32 NumWarnings() const;
	bool HasErrors() const { return NumErrors() > 0; }
};

/**
 * Versioned JSON catalog reader and validator (RUE-002, RUE-003; DATA_DICTIONARY.md).
 *
 * Rules for schema v1:
 * - `schemaVersion` is required. Future versions are rejected; there is no silent best-effort read.
 * - IDs must be canonical (FRueObjectId) and unique within the dataset.
 * - `parentId` is required on every object: null for a root, otherwise an ID in the same dataset.
 *   Self-references and cycles are errors.
 * - Numeric fields must be finite JSON numbers. Absent or null means unknown, never zero.
 *   Physically impossible values are errors. Nothing is clamped.
 * - Unrecognized fields are warnings, because they may be typos of known fields.
 */
namespace Rue::Catalog
{
	/** Highest schema version this build reads. Version 1 files remain supported. Version 2 adds orbit, rotation, rings, radii, GM, presentation and generator blocks. */
	inline constexpr int32 SupportedSchemaVersion = 2;

	UNIVERSEEXPLORER_API FRueCatalogParseResult ParseDatasetJson(const FString& JsonText, const FString& SourceLabel);
	UNIVERSEEXPLORER_API FRueCatalogParseResult LoadDatasetFile(const FString& FilePath);
}
