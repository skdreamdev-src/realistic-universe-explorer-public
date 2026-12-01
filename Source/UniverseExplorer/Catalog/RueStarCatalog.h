#pragma once

#include "CoreMinimal.h"

/** One star of a compact star catalog (schema "rue.star-catalog" v1). */
struct FRueCatalogStar
{
	int32 Hip = 0;
	/** ICRS at the catalog epoch (Hipparcos: J1991.25); IcrsPositionPcAt applies the proper motion. */
	double RightAscensionRad = 0.0;
	double DeclinationRad = 0.0;
	double ApparentMagnitudeV = 0.0;
	/** 1000 / parallax when the parallax is positive, else FallbackDistancePc (bDistanceFromParallax = false). */
	double DistancePc = 0.0;
	bool bDistanceFromParallax = false;
	TOptional<double> ParallaxErrorMas;
	TOptional<double> ColorIndexBV;
	/** M10 (schema v2): mu_alpha* = mu_alpha cos(delta) and mu_delta (rad/s); 0 when the catalogue has none. */
	double ProperMotionRaCosDecRadPerS = 0.0;
	double ProperMotionDecRadPerS = 0.0;
};

/**
 * The real naked-eye sky (M8, RUE-019; ADR-027): stars brighter than V = 6.5 from the Hipparcos
 * Catalogue (Content/Data/Catalogs/bright_stars.json, built by Tools/Data/build_m8_data.py). Rendered
 * as one instanced layer of the galaxy view anchored at the Sun; the procedural Milky Way leaves out
 * its own stars that would be this bright from the Sun (FRueGalaxyModel::IsReplacedByRealSky).
 */
class UNIVERSEEXPLORER_API FRueStarCatalog
{
public:
	/** Distance used when the catalog has no positive parallax: far enough that the view from the Solar System is right. */
	static constexpr double FallbackDistancePc = 1000.0;

	/**
	 * Strict parse: schema (v1: 7 columns; v2 adds pmRaCosDecMasPerYr and pmDecMasPerYr and needs
	 * positionEpochSecondsSinceJ2000), column order, finite values; RA in [0, 360), Dec in [-90, 90], V in [-2, 15].
	 */
	static bool ParseJson(const FString& Text, FRueStarCatalog& OutCatalog, FString* OutError = nullptr);
	bool LoadFile(const FString& Path, FString* OutError = nullptr);

	bool IsValid() const { return !Stars.IsEmpty(); }
	const TArray<FRueCatalogStar>& GetStars() const { return Stars; }
	const FString& GetCatalogId() const { return CatalogId; }
	const FString& GetSourceName() const { return SourceName; }
	double GetLimitingMagnitudeV() const { return LimitingMagnitudeV; }
	/** Epoch of the positions (s from J2000, TT); proper motions run from here. */
	double GetPositionEpochSecondsSinceJ2000() const { return PositionEpochSecondsSinceJ2000; }
	/** ICRS position (pc, from the Sun) of a star at a simulation time (linear space motion, M10). */
	FVector3d IcrsPositionPcAt(const FRueCatalogStar& Star, double SecondsSinceJ2000) const;

	/** V-band luminosity (Lsun) from the apparent magnitude and distance; M_V(Sun) = 4.83. */
	static double LuminositySolarV(double ApparentMagnitudeV, double DistancePc);
	/** Display colour from B-V (Ballesteros 2012 temperature, then a black-body colour); white when unknown. */
	static FLinearColor ColorFromBV(const TOptional<double>& ColorIndexBV);

private:
	TArray<FRueCatalogStar> Stars;
	FString CatalogId;
	FString SourceName;
	double LimitingMagnitudeV = 0.0;
	double PositionEpochSecondsSinceJ2000 = 0.0;
};
