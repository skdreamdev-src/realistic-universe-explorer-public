#pragma once

#include "CoreMinimal.h"
#include "Simulation/RueEphemeris.h"

class FRueEphemerisTable;

/**
 * Solar and lunar eclipses (M8 "events", ADR-026). Pure geometry on geocentric Sun and Moon
 * positions: no Actors, no world.
 *
 * Solar: the greatest eclipse is the instant the Moon's shadow axis passes closest to Earth's
 * centre; gamma is that distance in Earth equatorial radii. The type follows the shadow cones in the
 * fundamental plane (Meeus, Astronomical Algorithms, ch. 54 criteria: central if gamma < 0.9972, which
 * allows for Earth's flattening; total / annular / hybrid from the umbral radius u).
 * Lunar: the greatest eclipse is the instant the Moon's centre passes closest to the axis of Earth's
 * shadow; the umbra and penumbra are Earth's cones at the Moon's distance with Earth's radius enlarged
 * by 1/85 for the atmosphere (Danjon's rule, as in the NASA catalogue). Magnitudes are the fraction of
 * the Moon's diameter inside the shadow.
 */
enum class ERueEclipseKind : uint8
{
	Solar,
	Lunar
};

enum class ERueEclipseType : uint8
{
	Partial,
	Annular,
	Total,
	Hybrid,
	Penumbral
};

UNIVERSEEXPLORER_API const TCHAR* LexToString(ERueEclipseKind Kind);
UNIVERSEEXPLORER_API const TCHAR* LexToString(ERueEclipseType Type);

struct FRueEclipse
{
	ERueEclipseKind Kind = ERueEclipseKind::Solar;
	ERueEclipseType Type = ERueEclipseType::Partial;
	/** Greatest eclipse, TDB seconds since J2000.0. */
	double GreatestSecondsSinceJ2000 = 0.0;
	/** Solar: shadow-axis distance from Earth's centre; lunar: Moon centre from the shadow axis (Earth equatorial radii). */
	double Gamma = 0.0;
	/** Solar: Meeus u (umbral cone radius in the fundamental plane, Earth radii; negative = umbra reaches it). Lunar: umbral magnitude. */
	double Magnitude = 0.0;
	/** Lunar: penumbral magnitude. Solar: penumbral radius in the fundamental plane (Earth radii). */
	double PenumbralMagnitude = 0.0;
};

/** Radii (m) used by the geometry; defaults are the catalog's values (Sun IAU nominal, Earth equatorial, Moon mean). */
struct FRueEclipseBodies
{
	double SunRadiusM = 6.957e8;
	double EarthEquatorialRadiusM = 6.378137e6;
	double MoonRadiusM = 1.7374e6;
};

namespace Rue::Eclipses
{
	/** Geocentric Sun and Moon positions (ecliptic J2000, m) at a TDB time; false when unavailable. */
	using FPositions = TFunctionRef<bool(double TimeSecondsSinceJ2000, FVector3d& OutSunM, FVector3d& OutMoonM)>;

	/** Classifies the geometry at one instant; false when there is no eclipse of that kind. */
	UNIVERSEEXPLORER_API bool ClassifySolar(const FVector3d& SunM, const FVector3d& MoonM, const FRueEclipseBodies& Bodies, FRueEclipse& OutEclipse);
	UNIVERSEEXPLORER_API bool ClassifyLunar(const FVector3d& SunM, const FVector3d& MoonM, const FRueEclipseBodies& Bodies, FRueEclipse& OutEclipse);

	/**
	 * All eclipses with a greatest instant in [From, To], in time order. New and full moons are
	 * bracketed on a 1-day grid, then the greatest instant is refined to ~1 s by golden-section search.
	 * The grid is the whole days from J2000.0 TDB whatever From is, so every search that covers an
	 * eclipse finds the same greatest instant. Times where Positions fails are skipped.
	 */
	UNIVERSEEXPLORER_API TArray<FRueEclipse> Find(double FromSecondsSinceJ2000, double ToSecondsSinceJ2000, FPositions Positions,
		const FRueEclipseBodies& Bodies = FRueEclipseBodies());
}

/**
 * Eclipse predictions for the loaded catalog: the Moon from its tabulated ephemeris (JPL Horizons)
 * and Earth from its catalog orbit, as apparent positions (light-time: the Sun as it was ~499 s
 * earlier, the Moon ~1.3 s earlier; the observer's stellar aberration is common to both and
 * cancels). Predictions exist only inside the Moon table's span (1950-2050): the fitted Kepler Moon
 * errs by up to ~14,000 km, too much for eclipses. Independent of the gravity mode.
 */
class UNIVERSEEXPLORER_API FRueEclipseSource
{
public:
	/** Binds the table's body (the Moon), its centre (Earth, which needs a catalog orbit) and the root star; radii from the catalog. */
	bool Initialize(const FRueEphemeris& Ephemeris, const FRueEphemerisTable& MoonTable, FString* OutError = nullptr);
	bool IsValid() const { return Ephemeris != nullptr; }

	double GetValidFromSecondsSinceJ2000() const;
	double GetValidToSecondsSinceJ2000() const;
	const FRueEclipseBodies& GetBodies() const { return Bodies; }
	/** The planet (shadow receiver for solar eclipses) and its tabulated moon. */
	FRueObjectId GetPlanetId() const;
	FRueObjectId GetMoonId() const;

	/**
	 * Apparent geocentric Sun and Moon (ecliptic J2000, m); false outside the table, or when Earth's orbit cannot be
	 * evaluated. Only Earth's catalog orbit is propagated (F103): the root star sits at the origin and no overrides
	 * apply, so the Sun vector is exactly the one a whole-catalog FRueEphemeris::Evaluate gives, at a small fraction of
	 * its cost (it evaluated every orbit and rotation of the catalog, twice per call).
	 */
	bool GetApparentPositions(double TimeSecondsSinceJ2000, FVector3d& OutSunM, FVector3d& OutMoonM) const;

	/** Eclipses in [From, To] clipped to the valid span. */
	TArray<FRueEclipse> Find(double FromSecondsSinceJ2000, double ToSecondsSinceJ2000) const;

private:
	const FRueEphemeris* Ephemeris = nullptr;
	const FRueEphemerisTable* MoonTable = nullptr;
	int32 EarthIndex = INDEX_NONE;
	int32 MoonIndex = INDEX_NONE;
	FRueEclipseBodies Bodies;
};
