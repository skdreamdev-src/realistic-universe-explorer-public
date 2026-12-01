#pragma once

#include "CoreMinimal.h"
#include "Astronomy/RueGalacticFrame.h"
#include "Simulation/RueEclipses.h"

/**
 * M10: where a solar eclipse is seen on the ground (ADR-029). Pure geometry on the same apparent Sun
 * and Moon positions as the eclipse finder, turned into Earth-fixed coordinates with IAU 1976
 * precession and Greenwich mean sidereal time (IAU 1982) at UT1. UT1 is taken as UTC from the
 * leap-second table (|UT1 - UTC| < 0.9 s, about 0.004 deg of longitude); nutation and polar motion are
 * neglected (< 20 arcsec). Earth is the WGS 84 ellipsoid.
 */
struct FRueEarthEllipsoid
{
	double EquatorialRadiusM = 6378137.0;
	double Flattening = 1.0 / 298.257223563;
};

struct FRueSolarEclipseGround
{
	/** False when the ground geometry could not be computed (no UT1 for the date, or no positions). */
	bool bValid = false;
	/** The shadow axis meets Earth at greatest eclipse: a total, annular or hybrid path. */
	bool bCentral = false;
	/** UT1 came from an estimated UTC (after the leap-second table's expiry). */
	bool bEstimatedUt1 = false;
	/** Greatest eclipse: geodetic latitude and east longitude (rad) of the axis point (central) or the point nearest the axis (partial). */
	double LatitudeRad = 0.0;
	double LongitudeRad = 0.0;
	/** The Sun's geometric altitude at that point (rad; 0 for a partial eclipse, whose point is on the horizon). */
	double SunAltitudeRad = 0.0;
	/** Shadow-axis distance from Earth's centre, Earth equatorial radii; positive when the axis passes north of the centre. */
	double Gamma = 0.0;
	/** Fraction of the Sun's diameter covered at that point; for a central phase, the Moon-to-Sun diameter ratio. */
	double Magnitude = 0.0;
	/** Central eclipses: duration of the central phase at the greatest-eclipse point (s) and the path width there (m). */
	double CentralDurationS = 0.0;
	double PathWidthM = 0.0;
	/** Central eclipses: the central line, one point per minute (TDB time, and the point geocentric in ecliptic J2000, m). */
	TArray<double> CentralLineTimes;
	TArray<FVector3d> CentralLineEclipticM;
	/** The same points as geodetic latitude (X) and east longitude (Y), rad. */
	TArray<FVector2d> CentralLineLatLonRad;
};

namespace Rue::EclipseGround
{
	/** UT1 (seconds since JD 2451545.0 UT1) for a TDB time; false when unknown. bOutEstimated marks an estimated UTC. */
	using FUt1 = TFunctionRef<bool(double TdbSecondsSinceJ2000, double& OutUt1SecondsSinceJ2000, bool& bOutEstimated)>;

	/** Greenwich mean sidereal time (rad, [0, 2 pi)) at UT1 (Meeus, Astronomical Algorithms, eq. 12.4). */
	UNIVERSEEXPLORER_API double GreenwichMeanSiderealTimeRad(double Ut1SecondsSinceJ2000);
	/** Mean equator and equinox of J2000 -> of date (IAU 1976 precession, Lieske et al. 1977); T in TT seconds since J2000. */
	UNIVERSEEXPLORER_API Rue::Galactic::FRueRotation3 PrecessionFromJ2000(double TtSecondsSinceJ2000);
	/** Ecliptic J2000 -> Earth-fixed (x to Greenwich, z to the pole of date). */
	UNIVERSEEXPLORER_API Rue::Galactic::FRueRotation3 EclipticToEarthFixed(double TtSecondsSinceJ2000, double Ut1SecondsSinceJ2000);

	/** Geodetic latitude and east longitude (rad) of a point on the ellipsoid's surface (Earth-fixed, m). */
	UNIVERSEEXPLORER_API void GeodeticFromEarthFixed(const FVector3d& SurfacePointM, const FRueEarthEllipsoid& Earth, double& OutLatitudeRad, double& OutLongitudeRad);
	/** Earth-fixed point (m) on the surface at a geodetic latitude and east longitude. */
	UNIVERSEEXPLORER_API FVector3d EarthFixedFromGeodetic(double LatitudeRad, double LongitudeRad, const FRueEarthEllipsoid& Earth);

	/**
	 * Ground circumstances of a solar eclipse found by Rue::Eclipses::Find (the same Positions):
	 * greatest-eclipse point, signed gamma, magnitude and Sun altitude there; for central eclipses also
	 * the central duration (contacts found by bisection to 0.01 s), the path width (the umbra's extent
	 * across the track at greatest eclipse) and the central line (one point per minute).
	 */
	UNIVERSEEXPLORER_API FRueSolarEclipseGround Compute(const FRueEclipse& Eclipse, Rue::Eclipses::FPositions Positions, FUt1 Ut1,
		const FRueEclipseBodies& Bodies = FRueEclipseBodies(), const FRueEarthEllipsoid& Earth = FRueEarthEllipsoid());
}
