#pragma once

#include "CoreMinimal.h"
#include "Astronomy/RueCelestialBody.h"

/** Position and velocity in a reference frame (domain units: m, m/s). */
struct FRueStateVector
{
	FVector3d PositionM = FVector3d::ZeroVector;
	FVector3d VelocityMPerS = FVector3d::ZeroVector;
};

struct FRueKeplerSolution
{
	double EccentricAnomalyRad = 0.0;
	int32 Iterations = 0;
	bool bConverged = false;
};

/** Osculating elements at one instant, after the linear element rates have been applied. */
struct FRueInstantElements
{
	double SemiMajorAxisM = 0.0;
	double Eccentricity = 0.0;
	double InclinationRad = 0.0;
	double LongitudeOfAscendingNodeRad = 0.0;
	double ArgumentOfPeriapsisRad = 0.0;
	double MeanAnomalyRad = 0.0;
	double MeanMotionRadPerS = 0.0;
};

enum class ERueOrbitStatus : uint8
{
	Ok,
	/** Elements (possibly after applying rates) do not describe a bound ellipse. */
	InvalidElements,
	/** No explicit mean motion and no parent gravitational parameter to derive it. */
	NoMeanMotion
};

/**
 * Two-body Keplerian propagation (ORBITAL_MECHANICS.md, RUE-009).
 * Pure numerical code: no Actors and no Unreal world. Double precision throughout.
 */
namespace Rue::Orbit
{
	/**
	 * Solves Kepler's equation M = E - e sin E for the eccentric anomaly of a bound orbit
	 * (0 <= e < 1). Newton-Raphson with a Danby starter, plus a guaranteed bisection fallback.
	 * M is reduced to [-pi, pi]; the returned E lies in the same range.
	 */
	UNIVERSEEXPLORER_API FRueKeplerSolution SolveKepler(double MeanAnomalyRad, double Eccentricity);

	UNIVERSEEXPLORER_API bool ValidateElements(const FRueOrbitalElements& Elements, FString* OutError = nullptr);

	/** Explicit mean motion if present, else sqrt(GM / a^3) at epoch; 0 when neither is available. */
	UNIVERSEEXPLORER_API double ResolveMeanMotionRadPerS(const FRueOrbitalElements& Elements, double ParentGravitationalParameterM3S2);

	/**
	 * Elements at time T with the linear rates applied. The secular a, e and i rates are held at the edges of the stated
	 * validity span (widened to contain the epoch), while the node, the argument of periapsis and the mean anomaly keep
	 * their rates, so catalog orbits stay bound ellipses at any time; IsWithinValidity reports times outside the span.
	 * Without a span the rates apply at any time. Returns false if the elements do not form a bound ellipse.
	 */
	UNIVERSEEXPLORER_API bool ElementsAt(const FRueOrbitalElements& Elements, double ParentGravitationalParameterM3S2,
		double TimeSecondsSinceJ2000, FRueInstantElements& Out);

	/** State relative to the parent, in the elements' reference frame (ecliptic J2000). */
	UNIVERSEEXPLORER_API ERueOrbitStatus Propagate(const FRueOrbitalElements& Elements, double ParentGravitationalParameterM3S2,
		double TimeSecondsSinceJ2000, FRueStateVector& OutState);

	/** State from already-evaluated instant elements. */
	UNIVERSEEXPLORER_API FRueStateVector StateFromInstantElements(const FRueInstantElements& Instant);

	/** True when T lies inside the source's stated validity interval (or no interval is given). */
	UNIVERSEEXPLORER_API bool IsWithinValidity(const FRueOrbitalElements& Elements, double TimeSecondsSinceJ2000);

	/** Osculating ellipse at time T, sampled uniformly in eccentric anomaly (closed loop, NumPoints >= 8). */
	UNIVERSEEXPLORER_API bool SampleOrbitPath(const FRueOrbitalElements& Elements, double ParentGravitationalParameterM3S2,
		double TimeSecondsSinceJ2000, int32 NumPoints, TArray<FVector3d>& OutPointsM);

	/**
	 * Osculating ellipse at time T for drawing: a closed loop that starts and ends opposite the body
	 * (eccentric anomaly E0 + pi) and passes exactly through the body's current position, with
	 * geometrically refined samples around it (steps from 1e-7 of a revolution) on top of NumPoints
	 * uniform ones. Keeps the drawn line through the body when the camera is close to it.
	 * OutBodyIndex (optional) receives the index of the body's current position.
	 */
	UNIVERSEEXPLORER_API bool SampleOrbitPathAroundBody(const FRueOrbitalElements& Elements, double ParentGravitationalParameterM3S2,
		double TimeSecondsSinceJ2000, int32 NumPoints, TArray<FVector3d>& OutPointsM, int32* OutBodyIndex = nullptr);

	/** Unit normal of the orbital plane (direction of angular momentum). */
	UNIVERSEEXPLORER_API FVector3d OrbitNormal(double InclinationRad, double LongitudeOfAscendingNodeRad);

	inline double PeriodS(double MeanMotionRadPerS)
	{
		return MeanMotionRadPerS > 0.0 ? UE_DOUBLE_TWO_PI / MeanMotionRadPerS : 0.0;
	}
}
