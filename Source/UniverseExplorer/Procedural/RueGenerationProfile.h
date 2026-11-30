#pragma once

#include "CoreMinimal.h"

/**
 * Versioned generation profile (M6): the documented population assumptions a procedural star
 * system is drawn from. Stored as JSON ("rue.generation-profile", schema 1) in
 * Content/Data/Profiles/. Parsing is strict: any invalid value rejects the whole profile.
 */
struct FRueSpectralClassSpec
{
	FString Class;
	/** Fraction of stars (renormalised over all classes). */
	double Fraction = 0.0;
	double MassMinSolar = 0.0;
	double MassMaxSolar = 0.0;
	/** dN/dM ~ M^-ImfSlope within the class. */
	double ImfSlope = 2.3;
	FColor Color = FColor::White;
};

struct FRuePlanetClassSpec
{
	FString Class;
	double Fraction = 0.0;
	double MassMinEarth = 0.0;
	double MassMaxEarth = 0.0;
	/** Giants can have rings and moon systems around their equator. */
	bool bGiant = false;
	/** Catalog presentation style name (rocky, gas-giant, ice-giant, ...). */
	FString Style;
	FColor Color = FColor::White;
	FColor SecondaryColor = FColor::White;
	TOptional<FColor> AtmosphereColor;
	double AtmosphereStrength = 0.0;
	double RotationPeriodMinH = 10.0;
	double RotationPeriodMaxH = 100.0;
};

struct FRueGenerationProfile
{
	static constexpr int32 SupportedSchemaVersion = 1;

	FString ProfileId;
	int32 ProfileVersion = 1;
	FString Description;
	TArray<FString> Assumptions;

	TArray<FRueSpectralClassSpec> SpectralClasses;

	double PlanetCountMean = 3.0;
	int32 PlanetCountMax = 8;
	double InnerEdgeMinAu = 0.04;
	double InnerEdgeMaxAu = 0.4;
	double SpacingRatioMin = 1.4;
	double SpacingRatioMax = 2.4;
	double OuterLimitAu = 60.0;
	double SnowLineAu = 2.7;
	double MinSeparationMutualHill = 8.0;
	double EccentricitySigma = 0.05;
	double EccentricityMax = 0.3;
	double InclinationSigmaRad = 0.035;
	double ObliquitySigmaRad = 0.44;
	double RingProbabilityGiant = 0.3;
	TArray<FRuePlanetClassSpec> InnerClasses;
	TArray<FRuePlanetClassSpec> OuterClasses;

	double MoonMeanGiant = 2.0;
	double MoonProbabilityRocky = 0.3;
	int32 MoonMax = 4;

	/** Short, ID-safe key used in dataset IDs, e.g. "neighbourhood-v1". */
	FString Key() const;
};

namespace Rue::Procedural
{
	inline constexpr const TCHAR* ProfileSchemaName = TEXT("rue.generation-profile");

	/** Parses and validates a profile; fills OutErrors and returns false on any problem. Class fractions are renormalised. */
	UNIVERSEEXPLORER_API bool ParseProfileJson(const FString& Text, FRueGenerationProfile& OutProfile, TArray<FString>& OutErrors);

	/** Loads Content-relative "Data/Profiles/<file>". */
	UNIVERSEEXPLORER_API bool LoadProfileFile(const FString& Path, FRueGenerationProfile& OutProfile, TArray<FString>& OutErrors);

	/** Content-relative path of the default profile. */
	inline constexpr const TCHAR* DefaultProfilePath = TEXT("Data/Profiles/rue.profile.neighbourhood.json");
}
