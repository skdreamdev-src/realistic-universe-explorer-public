#pragma once

#include "CoreMinimal.h"
#include "Core/RueObjectId.h"
#include "Procedural/RueGenerationProfile.h"

/**
 * Deterministic star-system generator (M6, RUE-013). Data first, rendering second: the output is
 * a schema-v2 catalog JSON document, loaded through the normal validating catalog parser, so
 * generated systems get exactly the same checks, simulation and presentation as real ones.
 *
 * Every object, block and dataset is classified "procedural" and carries provenance naming the
 * generator version, profile and seed. Names ("PS-2A b") and IDs ("proc.neighbourhood-v1.s...")
 * never resemble real catalogue designations.
 *
 * Same profile + seed + generator version => byte-identical JSON on the same build and platform.
 */
namespace Rue::Procedural
{
	inline constexpr const TCHAR* GeneratorName = TEXT("rue.starsystem");
	/** Bump on any change that alters output for an existing seed (the golden fixture test enforces this). */
	inline constexpr const TCHAR* GeneratorVersion = TEXT("1.0.0");

	struct FRueGeneratedStar
	{
		FString SpectralClass;
		double MassSolar = 1.0;
		double LuminositySolar = 1.0;
		double RadiusSolar = 1.0;
		double TemperatureK = 5772.0;
	};

	struct FRueGeneratedSystem
	{
		FRueObjectId DatasetId;
		FRueObjectId StarId;
		FString Name;
		uint64 Seed = 0;
		FRueGeneratedStar Star;
		int32 NumPlanets = 0;
		int32 NumMoons = 0;
		/** Schema-v2 catalog document. */
		FString Json;
	};

	/** The star alone (used for population statistics). */
	UNIVERSEEXPLORER_API FRueGeneratedStar GenerateStar(const FRueGenerationProfile& Profile, uint64 Seed);

	/** A main-sequence star of the given profile class and mass (the relations GenerateStar uses). */
	UNIVERSEEXPLORER_API FRueGeneratedStar MakeStar(const FRueGenerationProfile& Profile, int32 ClassIndex, double MassSolar);

	/** The whole system as catalog JSON. */
	UNIVERSEEXPLORER_API FRueGeneratedSystem GenerateSystem(const FRueGenerationProfile& Profile, uint64 Seed);

	/**
	 * The system around a star chosen elsewhere (M7: a star of the procedural galaxy). Planets and
	 * moons come from Seed exactly as in GenerateSystem; IDs start with DatasetId and Placement is
	 * recorded in the provenance and description.
	 */
	UNIVERSEEXPLORER_API FRueGeneratedSystem GenerateSystemAroundStar(const FRueGenerationProfile& Profile, uint64 Seed, const FRueGeneratedStar& Star,
		const FRueObjectId& DatasetId, const FString& Name, const FString& Placement);

	/** "proc.<profile key>.s<16 hex digits>" */
	UNIVERSEEXPLORER_API FRueObjectId MakeDatasetId(const FRueGenerationProfile& Profile, uint64 Seed);
	/** Inverse of MakeDatasetId; false for any other ID. */
	UNIVERSEEXPLORER_API bool TryParseDatasetId(const FRueObjectId& DatasetId, FString& OutProfileKey, uint64& OutSeed);
	/** "PS-<seed in hex>", e.g. "PS-2A". */
	UNIVERSEEXPLORER_API FString SystemName(uint64 Seed);

	/** Zero-age main-sequence relations used by the generator (solar units). */
	UNIVERSEEXPLORER_API double MainSequenceLuminositySolar(double MassSolar);
	UNIVERSEEXPLORER_API double MainSequenceRadiusSolar(double MassSolar);
	/** Mean Chen & Kipping (2017) mass-radius relation (Earth units). */
	UNIVERSEEXPLORER_API double PlanetRadiusEarth(double MassEarth);
}
