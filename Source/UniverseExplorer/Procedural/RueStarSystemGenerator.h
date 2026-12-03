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
	inline constexpr const TCHAR* GeneratorVersion = TEXT("1.2.0"); // 1.1.0 (M11): systems around red giants and white dwarfs (main-sequence systems unchanged apart from this string); 1.2.0: moons spin at the propagated mean motion (planet's GM only), so they stay synchronous

	/** Evolutionary stage of a generated star (M11). */
	enum class ERueStellarStage : uint8
	{
		MainSequence,
		Giant,
		WhiteDwarf
	};

	struct FRueGeneratedStar
	{
		FString SpectralClass;
		double MassSolar = 1.0;
		double LuminositySolar = 1.0;
		double RadiusSolar = 1.0;
		double TemperatureK = 5772.0;

		// --- Evolved stars (M11) ---
		ERueStellarStage Stage = ERueStellarStage::MainSequence;
		/** Zero-age main-sequence mass of the progenitor (Msun); 0 on the main sequence. Planets were laid out around it. */
		double InitialMassSolar = 0.0;
		/** White dwarfs: time since the star left the asymptotic giant branch (yr). */
		double CoolingAgeYears = 0.0;
		/** Planets of the progenitor's layout whose periapsis lay inside this distance were engulfed (au). */
		double ClearedWithinAu = 0.0;
		/** Surviving orbits widen by this factor (M_initial / M_final for white dwarfs: adiabatic mass loss); 1 otherwise. */
		double OrbitExpansionFactor = 1.0;

		bool IsEvolved() const { return Stage != ERueStellarStage::MainSequence; }
	};

	/** "main sequence", "red giant", "white dwarf". */
	UNIVERSEEXPLORER_API const TCHAR* StellarStageName(ERueStellarStage Stage);
	/**
	 * Index of the profile's spectral class whose zero-age main-sequence temperature range holds
	 * TemperatureK (the nearest class in log temperature outside them all); INDEX_NONE for an empty profile.
	 * Evolved stars take their class letter and colour from it.
	 */
	UNIVERSEEXPLORER_API int32 SpectralClassForTemperature(const FRueGenerationProfile& Profile, double TemperatureK);
	/** Colour of SpectralClassForTemperature (white for an empty profile). */
	UNIVERSEEXPLORER_API FColor StarColorForTemperature(const FRueGenerationProfile& Profile, double TemperatureK);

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
	 *
	 * Evolved stars (M11): planets are laid out around the main-sequence progenitor (InitialMassSolar);
	 * those whose periapsis lay inside ClearedWithinAu were engulfed and are left out, and the others'
	 * semi-major axes are multiplied by OrbitExpansionFactor. Survivors keep consecutive letters.
	 */
	UNIVERSEEXPLORER_API FRueGeneratedSystem GenerateSystemAroundStar(const FRueGenerationProfile& Profile, uint64 Seed, const FRueGeneratedStar& Star,
		const FRueObjectId& DatasetId, const FString& Name, const FString& Placement);

	/** "proc.<profile key>.s<16 hex digits>" */
	UNIVERSEEXPLORER_API FRueObjectId MakeDatasetId(const FRueGenerationProfile& Profile, uint64 Seed);
	/** Inverse of MakeDatasetId; false for any other ID. */
	UNIVERSEEXPLORER_API bool TryParseDatasetId(const FRueObjectId& DatasetId, FString& OutProfileKey, uint64& OutSeed);
	/** "PS-<seed in hex>", e.g. "PS-2A". */
	UNIVERSEEXPLORER_API FString SystemName(uint64 Seed);
	/**
	 * Seed text as a user types it (rue.System.Generate): ASCII decimal digits, or "0x" / "0X" followed by ASCII hex
	 * digits, for a value in [0, 2^64 - 1]. False (OutSeed unchanged) for anything else, including values that do not
	 * fit in 64 bits: they are rejected, never saturated.
	 */
	UNIVERSEEXPLORER_API bool TryParseSeed(const FString& Text, uint64& OutSeed);

	/** Zero-age main-sequence relations used by the generator (solar units). */
	UNIVERSEEXPLORER_API double MainSequenceLuminositySolar(double MassSolar);
	UNIVERSEEXPLORER_API double MainSequenceRadiusSolar(double MassSolar);
	/** Mean Chen & Kipping (2017) mass-radius relation (Earth units). */
	UNIVERSEEXPLORER_API double PlanetRadiusEarth(double MassEarth);
}
