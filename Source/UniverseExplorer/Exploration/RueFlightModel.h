#pragma once

#include "CoreMinimal.h"

/**
 * Spacecraft flight model (M5, RUE-016 landing prototype). Pure C++, deterministic for a given
 * sequence of steps, no Unreal physics (ORBITAL_MECHANICS.md).
 *
 * This is ASSISTED flight, not orbital mechanics: the requested speed scales with the distance to
 * the nearest surface (so the same controls work from 10 m to 10 au) and the velocity relaxes
 * towards it with a fixed response time. The ship state is expressed relative to a reference
 * body's centre (co-moving with that body), so accelerated simulation time does not leave the
 * ship behind. Surfaces are spheres of the body's mean radius, raised or lowered by the body's elevation
 * grid where it has one (M13 terrain relief: surface radius = mean radius + elevation above the datum).
 *
 * Axes: all vectors are ecliptic-J2000 domain axes (right-handed, metres). Ship axes: X forward,
 * Y left, Z up (right-handed). Inputs use X forward, Y right, Z up to match the keyboard mapping.
 */
enum class ERueShipPhase : uint8
{
	Flying,
	/** Landing autopilot: nulls horizontal velocity and descends at a rate proportional to height. */
	Landing,
	/** On the surface, attached to the body-fixed frame (turns with the body). */
	Landed
};

enum class ERueFlightEvent : uint8
{
	None,
	Touchdown,
	SurfaceContact,
	TookOff
};

struct FRueShipState
{
	/** Relative to the reference body's centre (m, m/s). */
	FVector3d PositionM = FVector3d(1.0e7, 0.0, 0.0);
	FVector3d VelocityMPerS = FVector3d::ZeroVector;
	/** Ship axes -> ecliptic. */
	FQuat4d Orientation = FQuat4d::Identity;
	ERueShipPhase Phase = ERueShipPhase::Flying;
	/** While landed: pose in the reference body's body-fixed frame. */
	FVector3d LandedBodyFixedM = FVector3d::ZeroVector;
	FQuat4d LandedBodyFixedOrientation = FQuat4d::Identity;
	/** Speed at the last touchdown (m/s), for reporting and tests. */
	double LastTouchdownSpeedMPerS = 0.0;
};

struct FRueReliefMap;

/** Reference body and surroundings for one step. */
struct FRueFlightBody
{
	double RadiusM = 1.0;
	/** M13: the body's terrain relief (its elevation grid must be loaded), or null for a smooth sphere. Not owned. */
	const FRueReliefMap* Relief = nullptr;
	/** Body-fixed -> ecliptic at the end of the step (identity when the body has no rotation model). */
	FQuat4d BodyToEcliptic = FQuat4d::Identity;
	/** Distance used to scale the assisted speed (nearest surface of any body); <= 0 means "use this body's altitude". */
	double SpeedReferenceDistanceM = -1.0;
};

struct FRueShipInput
{
	/** Requested translation in X forward, Y right, Z up; components in [-1, 1]. */
	FVector3d Translation = FVector3d::ZeroVector;
	/** Requested rotation: X roll right, Y pitch up, Z yaw right; components in [-1, 1]. */
	FVector3d Rotation = FVector3d::ZeroVector;
	bool bBoost = false;
	/** User speed setting (mouse wheel), clamped to [0.01, 100]. */
	double SpeedMultiplier = 1.0;
};

struct FRueFlightTuning
{
	/** Assisted cruise speed = this x distance to the nearest surface (1/s); near the reference body, the height of the gear above it. */
	double SpeedPerDistancePerS = 0.6;
	/** Low enough that a manual descent at the gear height (2 m/s) still counts as a touchdown. */
	double MinCruiseSpeedMPerS = 2.0;
	/** Presentation cap: 0.35 c, the design boards' ship specification (ADR-023/028); assisted flight is not a propulsion model. */
	double MaxCruiseSpeedMPerS = 0.35 * 299792458.0;
	double BoostFactor = 10.0;
	/** Velocity response time constant (s). */
	double ResponseTimeS = 0.6;
	/**
	 * Response time when slowing down (s). Shorter than ResponseTimeS so that a head-on approach is not underdamped: the
	 * target speed falls with the height above the gear (k = SpeedPerDistancePerS x multiplier x boost per second of it),
	 * and with a 0.6 s lag the ship overshot into the ground at hundreds of km/s (M15). In assisted flight the brake time is
	 * also at most 1 / (4 k), critical damping, and a step that closes on the surface closes at most half the height above
	 * the gear: flying straight at a surface touches down gently at every speed multiplier (0.01-100) and with boost, at
	 * 10-60 frames/s (simulated 4-144). The shorter brake time applies to every slowdown in assisted flight, not only near a
	 * surface: above a multiplier of 1.67, or with boost, releasing the controls stops the ship faster than at 1x (0.10 s at
	 * 4x, 0.042 s with boost, 0.004 s at 100x), and short of the surface when released on the way down (with 0.25 s a release
	 * at 4x or with boost still reached the ground). Known limit: an oblique approach at a gain where one frame covers the
	 * height above the gear (k x frame time about 1 or more, e.g. 10x with boost at 20 frames/s) can slide for one frame
	 * before it touches down.
	 */
	double BrakeTimeS = 0.25;
	double TurnRateRadPerS = 1.2;
	/** Height of the ship's reference point (the v003 mesh pivot) above the surface when landed: its pad soles are 3.36 m below it
	 * (Art/Manifests/SM_Spacecraft_Explorer_LOD0.json "landingClearanceM"; RUE.Assets.GeneratedMeshes keeps the two consistent). */
	double ClearanceM = 3.37;
	/** Landing autopilot: descent speed = height above the gear / this (s). */
	double DescentTimeConstantS = 4.0;
	double MinDescentSpeedMPerS = 1.5;
	double MaxDescentSpeedMPerS = 1.0e5;
	/** Landing autopilot is offered below this height (m); 0.5 x radius caps it for small bodies. */
	double MaxLandingStartHeightM = 200000.0;
	/** A surface contact slower than this counts as a touchdown (m/s). */
	double MaxTouchdownSpeedMPerS = 3.0;
	double TakeOffSpeedMPerS = 10.0;
};

namespace Rue::Flight
{
	/** Height of the ship's reference point above the reference body's surface below it (m): above the terrain where the body has relief. */
	UNIVERSEEXPLORER_API double AltitudeM(const FRueShipState& State, const FRueFlightBody& Body);

	/** Surface radius (m) below a body-fixed direction: the mean radius plus the relief elevation there (0 without relief). */
	UNIVERSEEXPLORER_API double SurfaceRadiusBodyFixedM(const FRueFlightBody& Body, const FVector3d& BodyFixedDirection);

	/** Surface radius (m) below a body-centred ecliptic position. */
	UNIVERSEEXPLORER_API double SurfaceRadiusM(const FRueFlightBody& Body, const FVector3d& PositionM);

	/** Assisted cruise speed for a reference distance (m/s), including boost and multiplier. */
	UNIVERSEEXPLORER_API double CruiseSpeedMPerS(double ReferenceDistanceM, const FRueShipInput& Input, const FRueFlightTuning& Tuning);

	/**
	 * Advances the ship by DeltaS seconds of wall time. Non-finite inputs are ignored (treated as zero). A touchdown (contact at
	 * MaxTouchdownSpeedMPerS or less, or under the autopilot) leaves the ship upright on its gear, attached to the body.
	 */
	UNIVERSEEXPLORER_API ERueFlightEvent Step(FRueShipState& State, const FRueShipInput& Input, const FRueFlightBody& Body, double DeltaS,
		const FRueFlightTuning& Tuning = FRueFlightTuning());

	/** Starts the landing autopilot. Fails (with a reason) when already landed or too high. */
	UNIVERSEEXPLORER_API bool BeginLanding(FRueShipState& State, const FRueFlightBody& Body, FString* OutReason = nullptr,
		const FRueFlightTuning& Tuning = FRueFlightTuning());

	/** Cancels the autopilot, or lifts off when landed. */
	UNIVERSEEXPLORER_API void TakeOff(FRueShipState& State, const FRueFlightBody& Body, const FRueFlightTuning& Tuning = FRueFlightTuning());

	/**
	 * Re-expresses the state relative to another reference body, keeping the absolute position and
	 * velocity: P' = P + (OldBody - NewBody), V' = V + (OldBodyVel - NewBodyVel). Landed ships are not rebased.
	 */
	UNIVERSEEXPLORER_API void Rebase(FRueShipState& State, const FVector3d& OldBodyPositionM, const FVector3d& OldBodyVelocityMPerS,
		const FVector3d& NewBodyPositionM, const FVector3d& NewBodyVelocityMPerS);

	/**
	 * Index of the dominant body (largest GM / d^2 at Position), with hysteresis: the current body is
	 * kept unless another exceeds its acceleration by HysteresisFactor. Bodies with GM <= 0 are skipped.
	 */
	UNIVERSEEXPLORER_API int32 SelectDominantBody(const FVector3d& PositionM, TConstArrayView<FVector3d> BodyPositionsM,
		TConstArrayView<double> GravitationalParametersM3S2, int32 CurrentIndex, double HysteresisFactor = 1.1);

	/** True when Point lies in the umbral cylinder of a sphere (no penumbra): behind it and within its radius of the Sun line. */
	UNIVERSEEXPLORER_API bool IsInShadow(const FVector3d& PointM, const FVector3d& BodyCentreM, double BodyRadiusM, const FVector3d& DirectionToSun);
}
