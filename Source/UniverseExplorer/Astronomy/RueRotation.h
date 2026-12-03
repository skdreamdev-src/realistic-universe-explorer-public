#pragma once

#include "CoreMinimal.h"
#include "Astronomy/RueCelestialBody.h"

/**
 * Body orientation from the IAU WGCCRE model: linear terms plus the periodic terms
 * (TIME_GRAVITY_AND_ROTATION.md). Body-fixed frame: +Z is the north pole (IAU convention: the pole
 * on the north side of the invariable plane), +X is the prime meridian. Positive rotation rate =
 * prograde about +Z. Outside the model's validity span (when given) the linear pole terms are held
 * at the span's edges, so the pole's mean direction stays where it is there; W and the periodic terms
 * keep running. IsWithinValidity reports such times.
 */
namespace Rue::Rotation
{
	/** Obliquity of the J2000 ecliptic used by JPL Horizons and the approximate elements (IAU 1976, 84381.448 arcsec). */
	inline constexpr double EclipticObliquityJ2000Rad = (84381.448 / 3600.0) * (UE_DOUBLE_PI / 180.0);

	/** Active rotation taking ICRF (equatorial J2000) coordinates to ecliptic-J2000 coordinates. */
	UNIVERSEEXPLORER_API FQuat4d IcrfToEclipticJ2000();

	/** Prime-meridian angle W(T), reduced to [0, 2 pi). */
	UNIVERSEEXPLORER_API double PrimeMeridianAngleRad(const FRueRotationElements& Rotation, double TimeSecondsSinceJ2000);

	/** Unit pole direction in ICRF coordinates. */
	UNIVERSEEXPLORER_API FVector3d PoleIcrf(const FRueRotationElements& Rotation, double TimeSecondsSinceJ2000);

	/** Rotation taking body-fixed coordinates to ICRF: Rz(alpha + 90 deg) * Rx(90 deg - delta) * Rz(W). */
	UNIVERSEEXPLORER_API FQuat4d BodyFixedToIcrf(const FRueRotationElements& Rotation, double TimeSecondsSinceJ2000);

	/** Rotation taking body-fixed coordinates to ecliptic-J2000 coordinates. */
	UNIVERSEEXPLORER_API FQuat4d BodyFixedToEclipticJ2000(const FRueRotationElements& Rotation, double TimeSecondsSinceJ2000);

	/**
	 * True when T lies inside the rotation model's validity span (or no span is given). Outside it the linear pole
	 * terms are held at the span's edges (the periodic terms keep running), so long-term precession of the pole is
	 * not modelled there and an axial tilt derived from the pole is approximate.
	 */
	UNIVERSEEXPLORER_API bool IsWithinValidity(const FRueRotationElements& Rotation, double TimeSecondsSinceJ2000);

	/** Sidereal rotation period, s (0 when the body does not rotate). */
	UNIVERSEEXPLORER_API double SiderealPeriodS(const FRueRotationElements& Rotation);

	/** Angle between the spin axis (+Z, or -Z for negative rotation rates) and an orbit normal (ecliptic). > 90 deg means retrograde. */
	UNIVERSEEXPLORER_API double ObliquityRad(const FRueRotationElements& Rotation, const FVector3d& OrbitNormalEcliptic, double TimeSecondsSinceJ2000);
}
