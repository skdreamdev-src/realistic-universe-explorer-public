#pragma once

#include "CoreMinimal.h"
#include "Astronomy/RueOrbit.h"
#include "Catalog/RueCatalog.h"

/** Which model produced a body's parent-relative state (M8). */
enum class ERueStateSource : uint8
{
	/** No orbit (a root, or no model). */
	None,
	/** Two-body Kepler elements from the catalog. */
	Kepler,
	/** Selective N-body integration (gravity mode). */
	NBody,
	/** Interpolated from a tabulated ephemeris (JPL Horizons). */
	Table
};

/** A parent-relative state supplied by another model for one body (overrides its Kepler orbit). */
struct FRueStateOverride
{
	int32 Index = INDEX_NONE;
	FVector3d PositionRelativeToParentM = FVector3d::ZeroVector;
	FVector3d VelocityRelativeToParentMPerS = FVector3d::ZeroVector;
	ERueStateSource Source = ERueStateSource::NBody;
};

/** Simulation state of one body at one time. All vectors are in the ecliptic-J2000 frame (domain axes). */
struct FRueBodyState
{
	int32 ParentIndex = INDEX_NONE;
	FVector3d PositionRelativeToParentM = FVector3d::ZeroVector;
	FVector3d VelocityRelativeToParentMPerS = FVector3d::ZeroVector;
	/** Relative to the root of the body's hierarchy (the Sun for the solar system). */
	FVector3d PositionM = FVector3d::ZeroVector;
	FVector3d VelocityMPerS = FVector3d::ZeroVector;
	/** Body-fixed to ecliptic J2000 (identity when the body has no rotation model). */
	FQuat4d BodyToEcliptic = FQuat4d::Identity;

	bool bHasOrbit = false;
	/** False when the orbit could not be evaluated (invalid elements or no mean motion); the body is then placed at its parent. */
	bool bOrbitEvaluated = false;
	/** True when the time lies outside the source's stated validity interval (state is still computed). */
	bool bOutsideOrbitValidity = false;
	bool bHasRotation = false;
	ERueStateSource StateSource = ERueStateSource::None;
};

/**
 * Evaluates the catalog hierarchy at a time: Keplerian states relative to each parent, summed
 * down the tree in double precision, plus body orientation. Analytic and stateless per call, so
 * any time can be evaluated on demand without per-object ticking (SYSTEM_ARCHITECTURE.md).
 */
class FRueEphemeris
{
public:
	/** Indexes the catalog parents-first. Bodies whose parent is missing become roots (a warning is reported). */
	void Build(const FRueCatalog& Catalog, TArray<FString>* OutWarnings = nullptr);

	/** Evaluates every body; Overrides replace the parent-relative state of the listed bodies (children follow). */
	void Evaluate(double TimeSecondsSinceJ2000, TArray<FRueBodyState>& OutStates, TConstArrayView<FRueStateOverride> Overrides = {}) const;

	int32 Num() const { return Entries.Num(); }
	int32 FindIndex(const FRueObjectId& Id) const;
	const FRueCelestialBodyRecord& GetRecord(int32 Index) const { return *Entries[Index].Record; }
	int32 GetParentIndex(int32 Index) const { return Entries[Index].ParentIndex; }

	/** GM of the parent (m^3/s^2), 0 when unknown or a root. */
	double GetParentGravitationalParameter(int32 Index) const { return Entries[Index].ParentGravitationalParameterM3S2; }

	/** Depth in the hierarchy (roots = 0). */
	int32 GetDepth(int32 Index) const { return Entries[Index].Depth; }

	/** Index of the first star found among the roots, or INDEX_NONE. Used as the light source. */
	int32 GetPrimaryStarIndex() const { return PrimaryStarIndex; }

private:
	struct FEntry
	{
		const FRueCelestialBodyRecord* Record = nullptr;
		int32 ParentIndex = INDEX_NONE;
		int32 Depth = 0;
		double ParentGravitationalParameterM3S2 = 0.0;
	};

	TArray<FEntry> Entries;
	TMap<FRueObjectId, int32> IndexById;
	int32 PrimaryStarIndex = INDEX_NONE;
};
