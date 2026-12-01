#pragma once

#include "CoreMinimal.h"

/**
 * Galactic coordinate frames (M7, COORDINATES_AND_SCALE.md "Galaxy frame", ADR-025).
 *
 * - ICRS: equatorial J2000 (the catalog frame of every sky position).
 * - Galactic (l, b): the IAU system realised by the Hipparcos ICRS -> Galactic rotation.
 * - Galactocentric: Sgr A* at the origin, +X from the Sun's projection towards the centre, +Z
 *   towards the north Galactic pole; the Sun at (-R0 cos(theta), 0, z_sun) with sin(theta) =
 *   z_sun / R0 (the convention of astropy's Galactocentric frame). The roll about the Sun-centre
 *   line is fixed by the Galactic north pole.
 *
 * Star-system frames (ecliptic J2000 axes, metres, the system's root star at the origin) are placed
 * in the galactocentric frame by their origin in parsecs; their axes are always ecliptic J2000.
 * All functions are pure double-precision maths.
 */
struct FRueAstrometry;

namespace Rue::Galactic
{
	/** Row-major 3x3 rotation (rows are the target axes expressed in the source frame). */
	struct FRueRotation3
	{
		FVector3d Rows[3] = { FVector3d(1, 0, 0), FVector3d(0, 1, 0), FVector3d(0, 0, 1) };

		FVector3d Apply(const FVector3d& V) const { return FVector3d(Rows[0].Dot(V), Rows[1].Dot(V), Rows[2].Dot(V)); }
		/** Inverse (transpose) applied to V. */
		FVector3d ApplyInverse(const FVector3d& V) const { return Rows[0] * V.X + Rows[1] * V.Y + Rows[2] * V.Z; }
		FRueRotation3 operator*(const FRueRotation3& Other) const;
	};

	/** Hipparcos ICRS -> Galactic rotation (ESA 1997, The Hipparcos and Tycho Catalogues, Vol. 1, Sect. 1.5.3). */
	UNIVERSEEXPLORER_API const FRueRotation3& IcrsToGalactic();

	/** Unit vector in ICRS for a right ascension and declination. */
	UNIVERSEEXPLORER_API FVector3d IcrsDirection(double RightAscensionRad, double DeclinationRad);

	/** Galactic longitude in [0, 2 pi) and latitude of a Galactic-frame direction. */
	UNIVERSEEXPLORER_API void GalacticLongitudeLatitude(const FVector3d& GalacticDirection, double& OutLongitudeRad, double& OutLatitudeRad);

	/** Right ascension in [0, 2 pi) and declination of an ICRS direction. */
	UNIVERSEEXPLORER_API void RightAscensionDeclination(const FVector3d& IcrsDirection, double& OutRightAscensionRad, double& OutDeclinationRad);

	/** Ecliptic J2000 -> ICRS rotation (inverse of the obliquity rotation in Rue::Rotation). */
	UNIVERSEEXPLORER_API FRueRotation3 EclipticToIcrs();

	/**
	 * M10: ICRS position (pc, from the Sun) of a star DeltaS seconds after its catalogue epoch, by linear
	 * space motion: the tangential velocity from the proper motion (mu_alpha* = mu_alpha cos delta, and
	 * mu_delta, rad/s) at the catalogue distance. Without a radial velocity the distance changes only
	 * through the tangential motion (second order); ESA 1997 Vol. 1 Sect. 1.5.5 gives the rigorous form.
	 */
	UNIVERSEEXPLORER_API FVector3d PropagateIcrsPc(double RightAscensionRad, double DeclinationRad, double DistancePc,
		double ProperMotionRaCosDecRadPerS, double ProperMotionDecRadPerS, double DeltaS);

	/** ICRS position (pc) of an astrometry block at a simulation time: propagated when it has a proper motion. */
	UNIVERSEEXPLORER_API FVector3d AstrometryIcrsPc(const ::FRueAstrometry& Astrometry, double SecondsSinceJ2000);
}

/**
 * The galactocentric frame for one set of solar parameters. Built once from the Galactic-centre
 * direction (Sgr A*), its distance R0 and the Sun's height z_sun.
 */
class UNIVERSEEXPLORER_API FRueGalacticFrame
{
public:
	/** Returns false (and leaves the frame invalid) for non-finite or out-of-range inputs. */
	bool Initialize(double CentreRightAscensionRad, double CentreDeclinationRad, double CentreDistancePc, double SunHeightPc, FString* OutError = nullptr);

	bool IsValid() const { return bValid; }
	double GetCentreDistancePc() const { return CentreDistancePc; }
	double GetSunHeightPc() const { return SunHeightPc; }

	/** The Sun (solar-system barycentre) in galactocentric parsecs. */
	FVector3d GetSunPositionPc() const { return SunPositionPc; }

	/** ICRS axes -> galactocentric axes (rotation only). */
	const Rue::Galactic::FRueRotation3& GetIcrsToGalactocentric() const { return IcrsToGalactocentric; }
	/** Ecliptic J2000 axes -> galactocentric axes (rotation only): the orientation of every star-system frame. */
	const Rue::Galactic::FRueRotation3& GetEclipticToGalactocentric() const { return EclipticToGalactocentric; }

	/** Galactocentric position (pc) of a point at RA/Dec and distance from the Sun. */
	FVector3d SkyToGalactocentricPc(double RightAscensionRad, double DeclinationRad, double DistancePc) const;

	/** A point given in a star-system frame (ecliptic axes, m, relative to the system origin) -> galactocentric pc. */
	FVector3d SystemToGalactocentricPc(const FVector3d& SystemOriginPc, const FVector3d& PointSystemM) const;
	/** Inverse of SystemToGalactocentricPc. */
	FVector3d GalactocentricPcToSystemM(const FVector3d& SystemOriginPc, const FVector3d& PointPc) const;

private:
	Rue::Galactic::FRueRotation3 IcrsToGalactocentric;
	Rue::Galactic::FRueRotation3 EclipticToGalactocentric;
	FVector3d SunPositionPc = FVector3d::ZeroVector;
	double CentreDistancePc = 0.0;
	double SunHeightPc = 0.0;
	bool bValid = false;
};
