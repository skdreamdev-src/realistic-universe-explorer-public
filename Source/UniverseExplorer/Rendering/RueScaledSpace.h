#pragma once

#include "CoreMinimal.h"

/**
 * Camera-relative "scaled space" placement (COORDINATES_AND_SCALE.md, ADR-016).
 *
 * The camera stays at the Unreal world origin. A body at camera-relative distance d is drawn at
 * distance D(d) along the same direction and scaled by s = D(d)/d:
 *   D(d) = d                      for d <= LinearRangeM
 *   D(d) = R (1 + ln(d / R))      beyond (R = LinearRangeM)
 * Because the scale is applied radially from the eye, every body keeps its true screen position and
 * true angular size; D is monotonic, so depth order is preserved. Nearby space (< 100,000 km) is
 * rendered at true scale, and the whole galaxy still fits within Unreal's float-safe range.
 */
namespace Rue::ScaledSpace
{
	/** Camera-relative range rendered at true scale (m). */
	inline constexpr double LinearRangeM = 1.0e8;

	struct FPlacement
	{
		/** Render position in Unreal world units (camera at the origin, Unreal axes). */
		FVector3d PositionUU = FVector3d::ZeroVector;
		/** Factor applied to object sizes: compressed distance / true distance (1 inside the linear range). */
		double SizeScale = 1.0;
		/** True camera distance (m). */
		double DistanceM = 0.0;
	};

	/** Monotonic, C1-continuous distance compression (m -> m). */
	UNIVERSEEXPLORER_API double CompressDistanceM(double DistanceM);

	/** Places a domain point given relative to the camera (ecliptic axes, m). */
	UNIVERSEEXPLORER_API FPlacement Place(const FVector3d& CameraRelativeDomainM);

	/** Radius in Unreal units for an object of RadiusM drawn at Placement. */
	inline double RenderRadiusUU(const FPlacement& Placement, double RadiusM)
	{
		return RadiusM * Placement.SizeScale * 100.0;
	}

	/** Converts a domain direction (ecliptic, right-handed) to an Unreal direction (left-handed). */
	inline FVector3d DomainDirectionToUnreal(const FVector3d& Direction)
	{
		return FVector3d(Direction.X, -Direction.Y, Direction.Z);
	}

	/** Converts a domain rotation (right-handed) to the equivalent Unreal rotation (Y mirrored). */
	inline FQuat4d DomainRotationToUnreal(const FQuat4d& Rotation)
	{
		return FQuat4d(-Rotation.X, Rotation.Y, -Rotation.Z, Rotation.W);
	}
}
