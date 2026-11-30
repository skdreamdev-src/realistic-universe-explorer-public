#pragma once

#include "CoreMinimal.h"
#include "EngineDefines.h"
#include "Core/RueObjectId.h"
#include "Astronomy/RueUnits.h"

/**
 * Rigid transform of a frame relative to its parent, in domain units (meters):
 *   P_parent = RotationToParent.RotateVector(P_child) + OriginInParentM
 */
struct FRueFrameTransform
{
	FVector3d OriginInParentM = FVector3d::ZeroVector;
	FQuat4d RotationToParent = FQuat4d::Identity;
};

/**
 * Hierarchy of double-precision coordinate frames (COORDINATES_AND_SCALE.md, RUE-004).
 *
 * Domain frames are right-handed and in meters. Conversions go through the lowest common
 * ancestor of the two frames, so a local relationship (surface to planet) never absorbs the
 * rounding of large offsets higher in the tree (planet to galaxy).
 * This is coordinate math only. Simulation code updates frame transforms over time.
 */
class FRueFrameGraph
{
public:
	bool AddRootFrame(const FRueObjectId& FrameId, FString* OutError = nullptr);

	/**
	 * Adds FrameId under an existing parent. Rejects duplicates, unknown parents, non-finite
	 * origins and rotations that are not unit quaternions (|q|^2 more than 1e-6 from 1).
	 * Accepted rotations are re-normalized in double precision.
	 */
	bool AddFrame(const FRueObjectId& FrameId, const FRueObjectId& ParentFrameId, const FRueFrameTransform& ToParent, FString* OutError = nullptr);

	/** Replaces the transform of an existing non-root frame. The parent never changes. */
	bool SetTransform(const FRueObjectId& FrameId, const FRueFrameTransform& ToParent, FString* OutError = nullptr);

	bool HasFrame(const FRueObjectId& FrameId) const { return Frames.Contains(FrameId); }
	int32 NumFrames() const { return Frames.Num(); }

	/** Transforms a point (meters) between frames. Returns false for unknown or disconnected frames or a non-finite point. */
	bool TransformPoint(const FRueObjectId& FromFrameId, const FRueObjectId& ToFrameId, const FVector3d& PointInFromM, FVector3d& OutPointInToM) const;

private:
	struct FFrameNode
	{
		TOptional<FRueObjectId> ParentId;
		FRueFrameTransform ToParent;
		int32 Depth = 0;
	};

	static bool ValidateAndNormalize(const FRueFrameTransform& In, FRueFrameTransform& Out, FString* OutError);

	TMap<FRueObjectId, FFrameNode> Frames;
};

enum class ERueRenderConversionResult : uint8
{
	Ok,
	/** A frame is unknown, or the point and origin frames are not connected. */
	UnknownFrame,
	NonFinite,
	/** Too far from the render origin for a local representation. Use an impostor or rebase the origin. */
	BeyondRenderRange
};

/** The domain point that maps to Unreal world (0,0,0): the camera-relative render origin. */
struct FRueRenderOrigin
{
	FRueObjectId FrameId;
	FVector3d PositionInFrameM = FVector3d::ZeroVector;
};

namespace Rue::Coordinates
{
	/** Largest accepted distance from the render origin, in Unreal units: half of UE's large-world extent. */
	inline constexpr double MaxRenderDistanceUU = UE_LARGE_WORLD_MAX * 0.5;

	/** Domain axes (right-handed, meters) to Unreal axes (left-handed, centimeters): X->X, Y->-Y, Z->Z (DECISIONS.md ADR-009). */
	inline FVector3d DomainMetersToUnrealUnits(const FVector3d& Meters)
	{
		return FVector3d(Meters.X, -Meters.Y, Meters.Z) * Rue::Units::UnrealUnitsPerMeter;
	}

	inline FVector3d UnrealUnitsToDomainMeters(const FVector3d& UnrealUnits)
	{
		return FVector3d(UnrealUnits.X, -UnrealUnits.Y, UnrealUnits.Z) / Rue::Units::UnrealUnitsPerMeter;
	}

	inline bool IsFinite(const FVector3d& V)
	{
		return FMath::IsFinite(V.X) && FMath::IsFinite(V.Y) && FMath::IsFinite(V.Z);
	}

	/**
	 * Converts a domain point into camera-relative Unreal render coordinates. This is the only
	 * place domain coordinates cross into render space. For best precision, give the origin in
	 * a frame close to the camera (e.g. the focused planet's frame), not the galaxy frame.
	 */
	ERueRenderConversionResult ToRenderSpace(const FRueFrameGraph& Graph, const FRueRenderOrigin& Origin,
		const FRueObjectId& PointFrameId, const FVector3d& PointM, FVector3d& OutRenderUU,
		double MaxDistanceUU = MaxRenderDistanceUU);
}
