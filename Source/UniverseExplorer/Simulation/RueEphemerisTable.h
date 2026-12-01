#pragma once

#include "CoreMinimal.h"
#include "Core/RueObjectId.h"

/**
 * Tabulated ephemeris (M8, ADR-026): equally spaced positions and velocities of one body relative to
 * its centre, from JPL Horizons, interpolated with cubic Hermite polynomials (which use both the
 * position and the velocity at each end of the interval). Used for the Moon, whose fitted Kepler
 * model errs by up to ~14,000 km and is too coarse for eclipses; the table errs by ~5 km.
 * File schema "rue.ephemeris-table" v1 (Content/Data/Ephemerides, built by Tools/Data/build_m8_data.py).
 */
class UNIVERSEEXPLORER_API FRueEphemerisTable
{
public:
	static bool ParseJson(const FString& Text, FRueEphemerisTable& OutTable, FString* OutError = nullptr);
	bool LoadFile(const FString& Path, FString* OutError = nullptr);

	bool IsValid() const { return Samples.Num() >= 2; }
	const FRueObjectId& GetBody() const { return Body; }
	const FRueObjectId& GetCenter() const { return Center; }
	double GetStartSecondsSinceJ2000() const { return StartS; }
	double GetEndSecondsSinceJ2000() const { return StartS + StepS * (Samples.Num() - 1); }
	double GetStepS() const { return StepS; }
	int32 Num() const { return Samples.Num(); }
	const FString& GetSourceName() const { return SourceName; }

	bool IsInRange(double TimeSecondsSinceJ2000) const;

	/** Interpolated state relative to the centre (ecliptic J2000; m, m/s). False outside the table. */
	bool Evaluate(double TimeSecondsSinceJ2000, FVector3d& OutPositionM, FVector3d& OutVelocityMPerS) const;

private:
	struct FSample
	{
		FVector3d PositionM;
		FVector3d VelocityMPerS;
	};
	TArray<FSample> Samples;
	FRueObjectId Body;
	FRueObjectId Center;
	double StartS = 0.0;
	double StepS = 0.0;
	FString SourceName;
};
